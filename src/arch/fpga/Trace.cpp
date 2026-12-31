#include <siliconforge/arch/fpga/Trace.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <optional>

namespace siliconforge::fpga {
namespace {
/// The identifier of a variable in a VCD: printable characters, the shortest first.
std::string code(std::size_t index) {
    std::string result;
    do {
        result.push_back(static_cast<char>('!' + index % 94));
        index /= 94;
    } while (index != 0);
    return result;
}

/// An instant in picoseconds: whole seconds exactly, the rest rounded. 64 bits hold half a year of them.
u64 picoseconds(Cycles cycles, double within, u64 clockHz) {
    constexpr u64 perSecond = 1'000'000'000'000;
    if (clockHz == 0)
        return cycles;
    return cycles / clockHz * perSecond + static_cast<u64>(std::llround((static_cast<double>(cycles % clockHz) + within) * 1e12 / static_cast<double>(clockHz)));
}

/// A name a VCD accepts: no blank.
std::string identifier(std::string_view name) {
    std::string result{name};
    std::ranges::replace_if(result, [](unsigned char c) { return c <= ' '; }, '_');
    return result;
}

/// The signals of one scope, and the scopes under it, by name.
struct Scope {
    std::vector<std::size_t>     variables;  ///< Indices of the followed signals
    std::map<std::string, Scope> scopes;
};
}  // namespace

bool Trace::add(const Design& design, std::string_view signal) {
    const auto index = design.findSignal(signal);
    if (!index || std::ranges::any_of(followed, [&](const Followed& known) { return known.signal == *index; }))
        return false;
    followed.push_back({*index, std::string{signal}, design.signals()[*index].width, {}});
    return true;
}

void Trace::addAll(const Design& design, bool hidden) {
    for (const auto& signal : design.signals())
        if (hidden || !signal.hidden)
            (void)add(design, signal.name);
}

namespace {

/// Whether going from `before` to `after` is the change a trigger waits for. A signal that had no value yet (the first
/// sample of a capture) triggers nothing.
bool fires(const Trace::Trigger& trigger, std::string_view before, std::string_view after) {
    if (before.empty())
        return false;
    const auto zero = [](std::string_view bits) { return bits.find('1') == std::string_view::npos; };
    if (trigger.edge == Trace::Edge::rising)
        return zero(before) && !zero(after);
    if (trigger.edge == Trace::Edge::falling)
        return !zero(before) && zero(after);
    if (trigger.edge == Trace::Edge::equals)
        return after == trigger.value;  // From another value: sample() comes here only for a change
    return true;  // Any change: sample() records nothing else
}

}  // namespace

bool Trace::arm(std::optional<std::size_t> index, Edge edge, std::string_view value) {
    if (index && *index >= followed.size())
        return false;
    // A value is as wide as its signal, and made of its two states.
    if (index && edge == Edge::equals && (value.size() != followed[*index].width || value.find_first_not_of("01") != std::string_view::npos))
        return false;
    armed = index ? std::optional{Trigger{*index, edge, edge == Edge::equals ? std::string{value} : std::string{}}} : std::nullopt;
    caught.reset();
    stopAt = std::numeric_limits<u64>::max();
    return true;
}

void Trace::sample(const Design& design, Cycles at, double within) {
    std::string value;
    for (std::size_t index = 0; index < followed.size(); ++index) {
        auto& one = followed[index];
        value.assign(one.width, '0');
        for (u32 bit = 0; bit < one.width; ++bit)
            if (design.signalLevel(one.signal, bit))
                value[one.width - 1 - bit] = '1';
        // What the signal was at the sample before, recorded or not: a capture held by its trigger records nothing, and
        // still sees its signals, so that a trigger armed again waits for a change that comes after it.
        const bool changed = !one.seen.empty() && one.seen != value;
        const bool fired   = changed && armed && !caught && armed->signal == index && fires(*armed, one.seen, value);
        one.seen = value;
        // Held, and as much recorded after the change as is kept: what it holds stays what happened around it. The
        // signals that change later in the sample it stops in are not recorded either, or the limit would let the
        // change itself go. The change a trigger is held on is recorded even when the signal comes back, in the first
        // sample after a stop, to the value last recorded: it went elsewhere meanwhile, unrecorded.
        if (stopped() || (value == one.value && !fired))
            continue;
        one.value = value;
        recorded.push_back({at, static_cast<u32>(index), value, within});
        one.changed = dropped + recorded.size();
        if (fired) {
            // As much is kept after the change as before it: half of what the capture holds. One without a limit goes on.
            caught = Hit{at, next() - 1, within};
            stopAt = most != 0 ? next() + most / 2 : std::numeric_limits<u64>::max();
        }
    }
    while (most != 0 && recorded.size() > most) {
        // The change that goes is what its signal is worth until the next one held.
        followed[recorded.front().followed].before = std::move(recorded.front().value);
        recorded.pop_front();
        ++dropped;
    }
}

void Trace::clear() noexcept {
    recorded.clear();
    dropped = 0;
    ++capture;
    caught.reset();  // The trigger stays armed: it waits for its change in the capture that starts
    stopAt = std::numeric_limits<u64>::max();
    for (auto& one : followed) {
        one.value.clear();
        one.seen.clear();
        one.before.clear();
        one.changed = 0;
    }
}

std::vector<std::string> Trace::valuesBefore(u64 number) const {
    std::vector<std::string> values(followed.size());
    std::vector<char>        sought(followed.size(), 0);
    std::size_t              left = 0;
    for (std::size_t index = 0; index < followed.size(); ++index) {
        const auto& one = followed[index];
        if (one.changed <= number)
            values[index] = one.changed <= dropped ? one.before : one.value;  // Its last change is before `number`, or gone
        else {
            sought[index] = 1;
            ++left;
        }
    }
    // The others changed since: their value then is that of their last change before `number`, read back from there.
    for (auto count = number <= dropped ? u64{0} : std::min<u64>(number - dropped, recorded.size()); count != 0 && left != 0; --count) {
        const auto& change = recorded[static_cast<std::size_t>(count - 1)];
        if (sought[change.followed] != 0) {
            values[change.followed] = change.value;
            sought[change.followed] = 0;
            --left;
        }
    }
    for (std::size_t index = 0; index < followed.size(); ++index)
        if (sought[index] != 0)
            values[index] = followed[index].before;  // No change held before `number`
    return values;
}

void Trace::limit(std::size_t held) {
    most = held;
    while (most != 0 && recorded.size() > most) {
        // The change that goes is what its signal is worth until the next one held.
        followed[recorded.front().followed].before = std::move(recorded.front().value);
        recorded.pop_front();
        ++dropped;
    }
}

std::string Trace::vcd(u64 clockHz) const {
    // The scopes follow the path of the signals: "uart.tx.counter" is `counter` in `tx` in `uart`.
    Scope                    top;
    std::vector<std::string> local(followed.size());  // The name of each signal in its scope
    for (std::size_t index = 0; index < followed.size(); ++index) {
        auto*            scope = &top;
        std::string_view path  = followed[index].name;
        // A name Yosys gave can hold dots of its own ("$add$top.v:3$1"): only the path of the instances is cut.
        while (!path.starts_with('$')) {
            const auto dot = path.find('.');
            if (dot == std::string_view::npos)
                break;
            scope = &scope->scopes[std::string{path.substr(0, dot)}];
            path.remove_prefix(dot + 1);
        }
        scope->variables.push_back(index);
        local[index] = identifier(path);
    }
    std::string out = "$version SiliconForge $end\n$timescale 1 ps $end\n";
    const auto  write = [&](const auto& self, const Scope& scope, std::string_view name) -> void {
        out += std::format("$scope module {} $end\n", identifier(name));
        for (const auto index : scope.variables) {
            const auto& one = followed[index];
            out += one.width == 1 ? std::format("$var wire 1 {} {} $end\n", code(index), local[index])
                                  : std::format("$var wire {} {} {} [{}:0] $end\n", one.width, code(index), local[index], one.width - 1);
        }
        for (const auto& [inner, child] : scope.scopes)
            self(self, child, inner);
        out += "$upscope $end\n";
    };
    write(write, top, "top");
    out += "$enddefinitions $end\n";
    std::optional<u64> now;
    const auto         write1 = [&](std::string_view value, std::size_t index) {
        out += value.size() == 1 ? std::format("{}{}\n", value, code(index)) : std::format("b{} {}\n", value, code(index));
    };
    // The limit let older changes go: the signals start from the values they had then, at the instant of the oldest held.
    if (dropped != 0 && !recorded.empty()) {
        now = picoseconds(recorded.front().at, recorded.front().within, clockHz);
        out += std::format("#{}\n", *now);
        for (std::size_t index = 0; index < followed.size(); ++index)
            if (!followed[index].before.empty())
                write1(followed[index].before, index);
    }
    for (const auto& change : recorded) {
        if (const auto at = picoseconds(change.at, change.within, clockHz); now != at) {
            now = at;
            out += std::format("#{}\n", at);
        }
        write1(change.value, change.followed);
    }
    return out;
}

}  // namespace siliconforge::fpga
