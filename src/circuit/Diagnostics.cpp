#include <siliconforge/circuit/Diagnostics.hpp>

#include <siliconforge/circuit/Description.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <optional>
#include <ranges>
#include <set>

namespace siliconforge::circuit {

using Json = nlohmann::json;

Json Diagnostic::toJson() const {
    return Json{{"rule", rule}, {"severity", severity}, {"components", components}, {"holes", holes}, {"message", message}, {"fix", fix}};
}

std::string Diagnostic::key() const {
    std::string text = rule;
    for (const auto& id : components)
        text += "|" + id;
    for (const auto& hole : holes)
        text += "@" + hole;
    return text;
}

namespace diagnostics {
namespace {

std::string milliamps(double amps) {
    return std::format("{:.0f} mA", amps * 1000.0);
}

bool isDipole(const Part& part) {
    return part.terminals.size() == 2 && part.type != "wire";
}

bool inSeries(const Facts& facts, const Part& led) {
    // A resistor (or what stands for one) with a terminal on a net of the LED: its current is limited.
    for (const auto& other : facts.parts) {
        if (other.id == led.id || !(other.type == "resistor" || other.type == "potentiometer" || other.type == "variable-load"))
            continue;
        for (const auto& terminal : other.terminals)
            for (const auto& mine : led.terminals)
                // A rail is shared by everything that touches it: a resistor on the ground says nothing of this LED.
                if (terminal.net == mine.net && !facts.nets[static_cast<std::size_t>(mine.net)].rail)
                    return true;
    }
    return false;
}

// The strips ---------------------------------------------------------------------------------------------------------
struct Strip {
    bool     top{true};
    unsigned column{0};
};
std::optional<Strip> stripOf(std::string_view hole) {
    const auto parsed = parseHole(hole);
    if (!parsed || parsed->isRail())
        return std::nullopt;
    return Strip{parsed->row >= 'f', parsed->column};
}
std::string holeName(char row, unsigned column) {
    return std::format("{}{}", row, column);
}
bool free(const Facts& facts, Strip strip) {
    if (strip.column < 1 || strip.column > facts.columns)
        return false;
    const auto index = (strip.top ? 0u : facts.columns) + strip.column - 1;
    return index < facts.stripUsed.size() && !facts.stripUsed[index];
}
/// The edit that `operation` makes, if the circuit accepts it.
std::optional<Json> accepted(const Facts& facts, const Json& operation) {
    if (!apply(facts.description, operation))
        return std::nullopt;
    return std::optional<Json>{operation};
}
Json fixOf(std::string label, std::optional<Json> operation) {
    if (!operation)
        return nullptr;
    return Json{{"label", std::move(label)}, {"operation", std::move(*operation)}};
}

/// A resistor of `ohms` in series with `terminal` of a LED: the terminal moves to a free column near the other leg, and
/// the resistor joins its old strip to the new one. Null when the board has no such room.
Json seriesResistorFix(const Facts& facts, const Part& led, std::string_view terminal) {
    const auto* moving = led.terminal(terminal);
    const auto* other  = led.terminal(terminal == "anode" ? "cathode" : "anode");
    if (!moving || !other)
        return nullptr;
    const auto from = stripOf(moving->hole);
    const auto stay = stripOf(other->hole);
    const auto row  = parseHole(moving->hole);
    if (!from || !stay || !row)
        return nullptr;
    const auto label = std::format("Add a {:.0f} Ω resistor", seriesOhms);
    const std::string_view rows = from->top ? "hij" : "dcb";
    for (int distance = 1; distance <= 12; ++distance) {
        for (const int sign : {1, -1}) {
            const auto column = static_cast<long>(from->column) + sign * distance;
            if (column < 1)
                continue;
            const Strip next{from->top, static_cast<unsigned>(column)};
            if (distance < 2 || !free(facts, next))
                continue;
            for (const char oldRow : rows) {
                for (const char newRow : rows) {
                    auto operation = Json{{"op", "batch"}, {"operations", Json::array({
                        Json{{"op", "move"}, {"id", led.id}, {"holes", Json{{std::string{terminal}, holeName(row->row, next.column)}}}},
                        Json{{"op", "add"}, {"type", "resistor"}, {"at", Json{{"a", holeName(oldRow, from->column)}, {"b", holeName(newRow, next.column)}}},
                             {"properties", Json{{"resistance", seriesOhms}}}}})}};
                    if (const auto ok = accepted(facts, operation))
                        return fixOf(label, ok);
                }
            }
        }
    }
    return nullptr;
}

/// A resistor from a strip of the board to the ground rail on the same side, near its column.
Json pullDownFix(const Facts& facts, std::string_view hole) {
    const auto strip = stripOf(hole);
    if (!strip)
        return nullptr;
    const auto label = std::format("Add a {:.0f} kΩ resistor to the ground", pullDownOhms / 1000.0);
    const std::string_view rows = strip->top ? "hij" : "dcb";
    const auto rail = strip->top ? std::string{"T-"} : std::string{"B-"};
    for (int distance = 2; distance <= 12; ++distance) {
        for (const int sign : {1, -1}) {
            const auto column = static_cast<long>(strip->column) + sign * distance;
            if (column < 1 || column > static_cast<long>(facts.columns))
                continue;
            for (const char from : rows) {
                auto operation = Json{{"op", "add"}, {"type", "resistor"}, {"at", Json{{"a", holeName(from, strip->column)}, {"b", std::format("{}{}", rail, column)}}},
                                      {"properties", Json{{"resistance", pullDownOhms}}}};
                if (const auto ok = accepted(facts, operation))
                    return fixOf(label, ok);
            }
        }
    }
    return nullptr;
}

/// The LED turned round: its two legs exchanged.
Json reverseFix(const Facts& facts, const Part& led) {
    const auto* anode   = led.terminal("anode");
    const auto* cathode = led.terminal("cathode");
    if (!anode || !cathode)
        return nullptr;
    auto operation = Json{{"op", "move"}, {"id", led.id}, {"holes", Json{{"anode", cathode->hole}, {"cathode", anode->hole}}}};
    return fixOf("Turn the LED round", accepted(facts, operation));
}

}  // namespace

std::vector<Diagnostic> shortCircuit(const Facts& facts) {
    std::vector<Diagnostic> found;
    // The two rails joined: the wires of that net are the ones to look at.
    bool rails = false;
    for (std::size_t net = 0; net < facts.nets.size(); ++net) {
        if (!(facts.nets[net].supply && facts.nets[net].ground))
            continue;
        rails = true;
        Diagnostic diagnostic{"short-circuit", "error", {}, {}, "The supply rail and the ground rail are joined", nullptr};
        // The wires to blame: those that run from a positive rail to a negative one; when none does (a chain of wires), all of the net.
        const auto polarity = [](const std::string& hole) {
            const auto parsed = parseHole(hole);
            return parsed && parsed->isRail() ? parsed->polarity : '\0';
        };
        const auto direct = [&](const Wire& wire) { return (polarity(wire.from) == '+' && polarity(wire.to) == '-') || (polarity(wire.from) == '-' && polarity(wire.to) == '+'); };
        const bool anyDirect = std::ranges::any_of(facts.wires, [&](const Wire& wire) { return wire.net == static_cast<int>(net) && direct(wire); });
        for (const auto& wire : facts.wires)
            if (wire.net == static_cast<int>(net) && (!anyDirect || direct(wire))) {
                diagnostic.components.push_back(wire.id);
                diagnostic.holes.push_back(wire.from);
                diagnostic.holes.push_back(wire.to);
            }
        if (!diagnostic.components.empty())
            diagnostic.message += std::format(" by {}", diagnostic.components.front());
        diagnostic.message += ".";
        found.push_back(std::move(diagnostic));
    }
    for (const auto& text : facts.shorts) {
        if (rails && text.contains("the supply rail") && text.contains("the ground rail"))
            continue;
        Diagnostic diagnostic{"short-circuit", "error", {}, {}, text, nullptr};
        const auto add = [](std::vector<std::string>& list, const std::string& value) {
            if (std::ranges::find(list, value) == list.end())
                list.push_back(value);
        };
        // Where to look: the wires of the net of an output the text names, or the supply or generator it names.
        for (const auto& pin : facts.pins) {
            if (!text.contains("output " + pin.label + " ") || pin.net < 0)
                continue;
            for (const auto& wire : facts.wires)
                if (wire.net == pin.net) {
                    add(diagnostic.components, wire.id);
                    add(diagnostic.holes, wire.from);
                    add(diagnostic.holes, wire.to);
                }
            for (const auto& hole : facts.nets[static_cast<std::size_t>(pin.net)].holes)
                add(diagnostic.holes, hole);
        }
        for (const auto& part : facts.parts)
            if (text.contains("supply " + part.id + " ") || text.contains("generator " + part.id + " ")) {
                add(diagnostic.components, part.id);
                for (const auto& terminal : part.terminals)
                    add(diagnostic.holes, terminal.hole);
            }
        found.push_back(std::move(diagnostic));
    }
    return found;
}

std::vector<Diagnostic> ledWithoutResistor(const Facts& facts) {
    std::vector<Diagnostic> found;
    // An RGB LED is three LEDs on a common lead: each channel is looked at by itself, for its resistance.
    for (const auto& part : facts.parts) {
        if (part.type != "rgb-led")
            continue;
        const auto* common = part.terminal("common");
        if (!common)
            continue;
        const auto& shared = facts.nets[static_cast<std::size_t>(common->net)];
        for (const auto* name : {"red", "green", "blue"}) {
            const auto* channel = part.terminal(name);
            if (!channel)
                continue;
            const auto& lead = facts.nets[static_cast<std::size_t>(channel->net)];
            bool        series = false;
            for (const auto& other : facts.parts)
                if (other.id != part.id && (other.type == "resistor" || other.type == "potentiometer" || other.type == "variable-load"))
                    for (const auto& terminal : other.terminals)
                        // On the channel, or on the common lead that protects the three: a rail says nothing of this LED.
                        series = series || (terminal.net == channel->net && !lead.rail) || (terminal.net == common->net && !shared.rail);
            const bool bare = !series && ((!lead.pins.empty() && (shared.ground || shared.supply)) || (!shared.pins.empty() && (lead.ground || lead.supply))
                                          || (lead.supply && shared.ground) || (lead.ground && shared.supply));
            if (bare)
                found.push_back({"led-without-resistor", "warning", {part.id}, {channel->hole},
                                 std::format("The {} channel of {} is wired straight between a pin and a rail, without a series resistor.", name, part.id), nullptr});
        }
    }
    for (const auto& part : facts.parts) {
        if (part.type != "led" || part.terminals.size() != 2)
            continue;
        const auto& anode   = part.terminals[0];
        const auto& cathode = part.terminals[1];
        const bool  over    = part.nominalCurrent > 0 && part.current > ledOvercurrentFactor * part.nominalCurrent;
        const auto& a       = facts.nets[static_cast<std::size_t>(anode.net)];
        const auto& c       = facts.nets[static_cast<std::size_t>(cathode.net)];
        // An output of the MCU, or a positive rail, straight to a rail on the other side of the LED, nothing in between.
        const bool bare = !inSeries(facts, part) && ((!a.pins.empty() && (c.ground || c.supply)) || (!c.pins.empty() && (a.ground || a.supply))
                                                    || (a.supply && c.ground));
        if (!over && !bare)
            continue;
        const auto side = !a.pins.empty() || a.supply ? std::string_view{"anode"} : std::string_view{"cathode"};
        auto       text = over ? std::format("{} draws {} without a series resistor.", part.id, milliamps(part.current))
                               : std::format("{} is wired straight between a pin and a rail, without a series resistor.", part.id);
        found.push_back({"led-without-resistor", "warning", {part.id}, {side == "anode" ? anode.hole : cathode.hole}, std::move(text),
                         inSeries(facts, part) ? Json{nullptr} : seriesResistorFix(facts, part, side)});
    }
    return found;
}

std::vector<Diagnostic> ledReversed(const Facts& facts) {
    std::vector<Diagnostic> found;
    for (const auto& part : facts.parts) {
        if (part.type != "led" || part.terminals.size() != 2)
            continue;
        const auto& a = facts.nets[static_cast<std::size_t>(part.terminals[0].net)];
        const auto& c = facts.nets[static_cast<std::size_t>(part.terminals[1].net)];
        // The anode towards the ground and the cathode towards a pin or the positive rail (through resistors, which do not
        // change that): no current ever flows the way the LED lights.
        // Seen through the resistors on its way, which do not change the side the source is on.
        if (!(a.groundVia && (!c.pinsVia.empty() || c.supplyVia)))
            continue;
        // A resistor between a pin and the ground (the pull-down of the LED pin of a Tang Nano 4K, #343) puts each of the
        // two beyond a resistor of the other. The side a net is on is then the nearer one, counted in resistors (see
        // Net::sourceHops): the LED is turned round when its anode is nearer to the ground than to any source, and its
        // cathode nearer to a source than to the ground.
        if (a.groundHops >= a.sourceHops || c.sourceHops >= c.groundHops)
            continue;
        found.push_back({"led-reversed", "info", {part.id}, {part.terminals[0].hole, part.terminals[1].hole},
                         std::format("{} is turned round: its cathode is on the side of the source, so it never lights.", part.id), reverseFix(facts, part)});
    }
    return found;
}

std::vector<Diagnostic> pinOvercurrent(const Facts& facts) {
    std::vector<Diagnostic> found;
    for (const auto& pin : facts.pins) {
        double parts = 0;
        std::vector<std::string> who;
        std::vector<std::string> holes;
        for (const auto& part : facts.parts) {
            // Only the current of a LED or a diode goes through the pin: the `current` of a module is what its supply takes.
            if (!pin.output || (part.type != "led" && part.type != "diode") || part.pin != pin.label || part.current <= 0)  // An input gives nothing to what is wired to it: only its protection diodes carry a current.
                continue;
            parts += part.current;
            who.push_back(part.id);
            if (!part.terminals.empty())
                holes.push_back(part.terminals.front().hole);
        }
        // What the solution says the pin carries; the parts are only added up when it says nothing (parts in series carry the
        // same current, so their sum is not the current of the pin).
        const auto total = pin.output && pin.current > 0 ? pin.current : std::max(parts, pin.current);
        if (total <= pinWarningAmps)
            continue;
        const bool error = total > pinErrorAmps;
        if (holes.empty() && pin.net >= 0 && static_cast<std::size_t>(pin.net) < facts.nets.size() && !facts.nets[static_cast<std::size_t>(pin.net)].holes.empty())
            holes.push_back(facts.nets[static_cast<std::size_t>(pin.net)].holes.front());  // An anchor on the board for what carries the current but is no part.
        found.push_back({"pin-overcurrent", error ? "error" : "warning", who, holes,
                         std::format("{} carries {} (the limit of a pin is {}).", pin.label, milliamps(total), milliamps(error ? pinErrorAmps : pinWarningAmps)),
                         nullptr});
    }
    // The outputs of a part (a shift register) have the absolute maxima of its data sheet, as the pins of the MCU.
    for (const auto& part : facts.parts) {
        double sourced = 0, sunk = 0;
        std::string over;
        for (const auto& [name, amps] : part.outputs) {
            (amps > 0 ? sourced : sunk) += std::abs(amps);
            if (std::abs(amps) > part.outputLimit && over.empty())
                over = std::format("{} of {} carries {} (the limit of an output is {}).", name, part.id, milliamps(std::abs(amps)), milliamps(part.outputLimit));
        }
        if (over.empty() && std::max(sourced, sunk) > part.supplyLimit)
            over = std::format("The outputs of {} carry {} together (the limit through VCC or GND is {}).", part.id, milliamps(std::max(sourced, sunk)),
                               milliamps(part.supplyLimit));
        if (over.empty())
            continue;
        std::vector<std::string> holes;
        if (!part.terminals.empty())
            holes.push_back(part.terminals.front().hole);
        found.push_back({"pin-overcurrent", "error", {part.id}, std::move(holes), std::move(over), nullptr});
    }
    return found;
}

std::vector<Diagnostic> overheating(const Facts& facts) {
    std::vector<Diagnostic> found;
    for (const auto& part : facts.parts) {
        if (part.ratedPower <= 0 || part.power <= part.ratedPower)
            continue;
        std::vector<std::string> holes;
        for (const auto& terminal : part.terminals)
            holes.push_back(terminal.hole);
        found.push_back({"overheating", "warning", {part.id}, std::move(holes),
                         std::format("{} dissipates {:.2f} W, above the {:.2f} W its package stands.", part.id, part.power, part.ratedPower), nullptr});
    }
    return found;
}

std::vector<Diagnostic> notConverged(const Facts& facts) {
    std::vector<Diagnostic> found;
    if (facts.unconverged.empty())
        return found;
    std::string names;
    for (const auto& id : facts.unconverged)
        names += (names.empty() ? "" : ", ") + id;
    found.push_back({"not-converged", "warning", facts.unconverged, {},
                     std::format("The solution did not settle around {}: the last one is shown.", names), nullptr});
    return found;
}

std::vector<Diagnostic> floatingInput(const Facts& facts) {
    std::vector<Diagnostic> found;
    for (const auto& pin : facts.pins) {
        if (pin.output || pin.pullUp || pin.net < 0 || !pin.read)  // A floating input matters when the firmware reads it
            continue;
        const auto& net = facts.nets[static_cast<std::size_t>(pin.net)];
        // Something is wired to it (it is not a pin left alone), and no source reaches it.
        if (net.driven || net.rail || net.connections <= 1 || net.holes.empty())
            continue;
        std::vector<std::string> who;
        for (const auto& part : facts.parts)
            for (const auto& terminal : part.terminals)
                if (terminal.net == pin.net && std::ranges::find(who, part.id) == who.end())
                    who.push_back(part.id);
        // A crystal is wired to its pins on purpose: they are not inputs.
        if (!who.empty() && std::ranges::all_of(who, [&](const std::string& id) { return std::ranges::find(facts.parts, id, &Part::id)->type == "crystal"; }))
            continue;
        found.push_back({"floating-input", "info", who, {net.holes.front()},
                         std::format("{} is an input that nothing drives: it floats.", pin.label), pullDownFix(facts, net.holes.front())});
    }
    return found;
}

std::vector<Diagnostic> unconnectedTerminal(const Facts& facts) {
    std::vector<Diagnostic> found;
    for (const auto& part : facts.parts) {
        if (part.type == "wire")
            continue;
        for (const auto& terminal : part.terminals) {
            const auto& net = facts.nets[static_cast<std::size_t>(terminal.net)];
            if (net.rail || net.connections > 1)
                continue;
            found.push_back({"unconnected-terminal", "info", {part.id}, {terminal.hole},
                             std::format("{} of {} is on a strip where nothing else arrives.", terminal.name, part.id), nullptr});
        }
    }
    return found;
}

std::vector<Diagnostic> bothEndsSameNet(const Facts& facts) {
    std::vector<Diagnostic> found;
    for (const auto& part : facts.parts) {
        if (!isDipole(part) || part.terminals[0].net != part.terminals[1].net)
            continue;
        found.push_back({"both-ends-same-net", "info", {part.id}, {part.terminals[0].hole, part.terminals[1].hole},
                         std::format("Both ends of {} are on the same net: it does nothing.", part.id), nullptr});
    }
    return found;
}

std::vector<Diagnostic> capacitorStress(const Facts& facts) {
    std::vector<Diagnostic> found;
    for (const auto& part : facts.parts) {
        if (part.type != "capacitor" || part.terminals.size() != 2)
            continue;
        const auto holes = std::vector<std::string>{part.terminals[0].hole, part.terminals[1].hole};
        if (part.polarized && part.voltage < -reversedVolts)
            found.push_back({"capacitor-reversed", "warning", {part.id}, holes,
                             std::format("{} is polarized and mounted the wrong way round: it has {:.1f} V across it, reversed.", part.id, -part.voltage), nullptr});
        if (part.ratedVoltage > 0 && std::abs(part.voltage) > part.ratedVoltage)
            found.push_back({"capacitor-overvoltage", "warning", {part.id}, holes,
                             std::format("{} has {:.1f} V across it, above its rated {:.0f} V.", part.id, std::abs(part.voltage), part.ratedVoltage), nullptr});
    }
    return found;
}

std::vector<Diagnostic> all(const Facts& facts) {
    std::vector<Diagnostic> found;
    for (auto&& rule : {shortCircuit(facts), ledWithoutResistor(facts), ledReversed(facts), pinOvercurrent(facts), floatingInput(facts),
                        unconnectedTerminal(facts), bothEndsSameNet(facts), capacitorStress(facts), overheating(facts), notConverged(facts)})
        found.insert(found.end(), rule.begin(), rule.end());
    // What a part has asked to ignore (view.ignored of the component) is left out.
    std::erase_if(found, [&](const Diagnostic& diagnostic) {
        return std::ranges::any_of(diagnostic.components, [&](const std::string& id) {
            const auto part = std::ranges::find(facts.parts, id, &Part::id);
            return part != facts.parts.end() && std::ranges::find(part->ignored, diagnostic.rule) != part->ignored.end();
        });
    });
    const auto rank = [](const Diagnostic& diagnostic) { return diagnostic.severity == "error" ? 0 : diagnostic.severity == "warning" ? 1 : 2; };
    std::ranges::stable_sort(found, [&](const Diagnostic& a, const Diagnostic& b) { return rank(a) < rank(b); });
    return found;
}

bool Monitor::update(std::vector<Diagnostic> found, double seconds) {
    std::vector<Seen> next;
    for (auto& diagnostic : found) {
        const auto before = std::ranges::find_if(pending, [&](const Seen& seen) { return seen.diagnostic.key() == diagnostic.key(); });
        // The first time a diagnostic is seen it starts the clock; it keeps its date while it keeps being found.
        next.push_back({std::move(diagnostic), before == pending.end() ? seconds : before->since});
    }
    pending = std::move(next);
    std::vector<Diagnostic> now;
    for (const auto& seen : pending)
        // A short circuit is an alert and shows at once, however brief; the others must hold.
        if (seen.diagnostic.rule == "short-circuit" || seconds - seen.since >= holdSeconds)
            now.push_back(seen.diagnostic);
    if (now == visible)
        return false;
    visible = std::move(now);
    return true;
}

bool Monitor::settle(std::vector<Diagnostic> found) {
    pending.clear();
    for (const auto& diagnostic : found)
        pending.push_back({diagnostic, -holdSeconds});
    if (found == visible)
        return false;
    visible = std::move(found);
    return true;
}

Json Monitor::toJson() const {
    auto list = Json::array();
    for (const auto& diagnostic : visible)
        list.push_back(diagnostic.toJson());
    return list;
}

void Monitor::clear() {
    pending.clear();
    visible.clear();
}

}  // namespace diagnostics
}  // namespace siliconforge::circuit
