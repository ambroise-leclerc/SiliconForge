#pragma once

// What the tools of the agent that build the circuit compute (#134, docs/AGENT-MCP.md): the circuit as a model reads it, the
// search of the catalog, the free places for a type, and the words of a refusal. Pure functions of a circuit description
// and, when there is one, of its electrical model: the bridge (WebBridge.hpp) holds the state and the lock.

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/circuit/Description.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace siliconforge::app::circuittools {

using Json = nlohmann::json;

/// Lower case, the accents of French folded: "Résistance" -> "resistance".
inline std::string fold(std::string_view text) {
    static const std::vector<std::pair<std::string_view, std::string_view>> accents{
        {"é", "e"}, {"è", "e"}, {"ê", "e"}, {"ë", "e"}, {"à", "a"}, {"â", "a"}, {"ä", "a"}, {"î", "i"}, {"ï", "i"}, {"ô", "o"}, {"ö", "o"},
        {"ù", "u"}, {"û", "u"}, {"ü", "u"}, {"ç", "c"}, {"É", "e"}, {"È", "e"}, {"À", "a"}};
    std::string result{text};
    for (const auto& [from, to] : accents)
        for (std::size_t at = result.find(from); at != std::string::npos; at = result.find(from, at))
            result.replace(at, from.size(), to);
    std::ranges::transform(result, result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

/// What a net carries, for a model: the MCU pin on it, else the rail ("5 V", "GND"), else null.
inline Json netLabel(const circuit::diagnostics::Facts& facts, int net) {
    if (net < 0 || static_cast<std::size_t>(net) >= facts.nets.size())
        return nullptr;
    const auto& found = facts.nets[static_cast<std::size_t>(net)];
    if (!found.pins.empty())
        return found.pins.front();
    if (found.supply && found.ground)
        return "5 V and GND (shorted)";
    if (found.supply)
        return "5 V";
    if (found.ground)
        return "GND";
    return nullptr;
}

/// The circuit in use as an agent reads it: its support, its chip, its parts and wires, and for every hole used the label
/// of its net. `model` is null for a circuit that is only a description (a bare board has no model).
inline Json get(const Json& description, const circuit::Circuit* model, unsigned revision) {
    Json result = {{"revision", revision},
                   {"name", description.value("name", std::string{})},
                   {"board", description.value("board", Json::object())},
                   {"chip", description.value("chip", Json::object())},
                   {"components", Json::array()},
                   {"wires", description.value("wires", Json::array())},
                   {"nets", Json::object()}};
    for (const auto& part : description.value("components", Json::array())) {
        Json entry = {{"id", part.value("id", std::string{})}, {"type", part.value("type", std::string{})}, {"at", part.value("at", Json::object())},
                      {"properties", part.value("properties", Json::object())}};
        if (part.contains("rotation"))
            entry["rotation"] = part.at("rotation");
        result["components"].push_back(std::move(entry));
    }
    if (!model)
        return result;
    const auto facts = model->facts();
    const auto label = [&](const std::string& hole, int net) { result["nets"][hole] = netLabel(facts, net); };
    for (const auto& part : facts.parts)
        for (const auto& terminal : part.terminals)
            label(terminal.hole, terminal.net);
    for (const auto& wire : facts.wires) {
        label(wire.from, wire.net);
        label(wire.to, wire.net);
    }
    for (const auto& pin : facts.pins)
        if (const auto hole = model->pinHole(pin.label))
            label(*hole, pin.net);
    return result;
}

/// The types of the catalog that match `query` (every word of it somewhere in the name, the type, the keywords, the
/// category or the description), best first; without a query, the categories and what they hold.
inline Json search(const Json& catalog, std::string_view query, std::string_view category, std::size_t limit) {
    if (fold(query).find_first_not_of(' ') == std::string::npos && category.empty()) {
        std::map<std::string, std::size_t> counts;
        for (const auto& entry : catalog.at("types")) {
            const auto path = entry.at("catalog").value("category", std::string{});
            ++counts[path.substr(0, path.find('/'))];
            if (path.contains('/'))
                ++counts[path];
        }
        Json categories = Json::array();
        for (const auto& item : catalog.at("categories")) {
            const auto id = item.at("id").get<std::string>();
            categories.push_back({{"id", id}, {"label", item.value("label", id)}, {"count", counts[id]}, {"description", item.value("description", std::string{})}});
            for (const auto& sub : item.value("subcategories", Json::array())) {
                const auto path = id + "/" + sub.at("id").get<std::string>();
                categories.push_back({{"id", path}, {"label", sub.value("label", path)}, {"count", counts[path]}});
            }
        }
        return {{"categories", std::move(categories)}, {"hint", "Call catalog_search with a query (\"led\", \"4k7\", \"button\") to get the types."}};
    }
    std::vector<std::string> words;
    {
        const auto text = fold(query);
        for (std::size_t from = 0; from < text.size();) {
            const auto end = text.find(' ', from);
            if (end > from)
                words.push_back(text.substr(from, end == std::string::npos ? std::string::npos : end - from));
            if (end == std::string::npos)
                break;
            from = end + 1;
        }
    }
    struct Hit {
        int         rank;
        std::size_t order;
        Json        entry;
    };
    std::vector<Hit> hits;
    std::size_t      order = 0;
    for (const auto& entry : catalog.at("types")) {
        ++order;
        const auto path = entry.at("catalog").value("category", std::string{});
        if (!category.empty() && path != category && !path.starts_with(std::string{category} + "/"))
            continue;
        const auto name = fold(entry.value("name", std::string{}) + " " + entry.value("type", std::string{}));
        std::string keywords;
        for (const auto& keyword : entry.at("catalog").value("keywords", Json::array()))
            keywords += fold(keyword.get<std::string>()) + " ";
        const auto rest = keywords + fold(path) + " " + fold(entry.value("description", std::string{}));
        int rank = 0;
        bool all = true;
        for (const auto& word : words) {
            if (name.contains(word))
                rank += 0;
            else if (keywords.contains(word))
                rank += 1;
            else if (rest.contains(word))
                rank += 2;
            else {
                all = false;
                break;
            }
        }
        if (!all)
            continue;
        Json properties = Json::object();
        for (const auto& [property, schema] : entry.at("properties").items()) {
            Json described = {{"type", schema.value("type", std::string{})}};
            for (const auto* key : {"unit", "default", "minimum", "maximum", "enum", "description"})
                if (schema.contains(key))
                    described[key] = schema.at(key);
            properties[property] = std::move(described);
        }
        Json terminals = Json::array();
        for (const auto& terminal : entry.at("terminals"))
            terminals.push_back(terminal.at("name"));
        hits.push_back({rank, order,
                        Json{{"type", entry.at("type")}, {"name", entry.at("name")}, {"description", entry.value("description", std::string{})}, {"category", path},
                             {"terminals", std::move(terminals)}, {"properties", std::move(properties)},
                             {"footprint", entry.value("footprint", Json::object())},
                             {"presets", entry.at("catalog").value("presets", Json::array())},
                             {"referencePlacement", entry.at("catalog").value("placement", Json::object())}}});
    }
    std::ranges::stable_sort(hits, [](const Hit& a, const Hit& b) { return a.rank < b.rank; });
    Json types = Json::array();
    for (std::size_t i = 0; i < hits.size() && i < limit; ++i)
        types.push_back(std::move(hits[i].entry));
    return {{"query", std::string{query}}, {"count", hits.size()}, {"types", std::move(types)}};
}

/// The strips (top: rows f-j, bottom: rows a-e, by column) where something already arrives: parts, wires, legs of the chip.
inline std::set<std::pair<bool, unsigned>> usedStrips(const Json& description, const circuit::Circuit* model) {
    std::set<std::pair<bool, unsigned>> used;
    const auto add = [&](const std::string& spec) {
        if (const auto hole = circuit::parseHole(spec); hole && !hole->isRail())
            used.insert({hole->row >= 'f', hole->column});
    };
    for (const auto& part : description.value("components", Json::array()))
        for (const auto& [terminal, spec] : part.value("at", Json::object()).items())
            add(spec.get<std::string>());
    for (const auto& wire : description.value("wires", Json::array())) {
        add(wire.value("from", std::string{}));
        add(wire.value("to", std::string{}));
    }
    if (model) {
        const auto facts = model->facts();
        for (std::size_t index = 0; index < facts.stripUsed.size(); ++index)
            if (facts.stripUsed[index]) {
                const bool top = index < facts.columns;
                used.insert({top, static_cast<unsigned>(top ? index : index - facts.columns) + 1});
            }
    }
    return used;
}

/// Up to `count` places for `entry` (a type of the catalog) that the circuit accepts and where nothing else arrives, the
/// nearest to `near` first: a hole ("h12") or an MCU pin ("D13"). The reference placement of the type is slid along the
/// board, on both sides of the channel; each candidate is tried with circuit::apply, so that circuit_edit accepts it.
inline Json findPlace(const Json& description, const circuit::Circuit* model, const Json& entry, std::string_view around, int rotation, std::size_t count = 5) {
    const auto placement = entry.at("catalog").value("placement", Json::object());
    if (!placement.is_object() || placement.empty())
        return {{"places", Json::array()}, {"note", "This type has no reference placement: place it by hand with circuit_edit."}};
    const unsigned columns = description.value("board", Json::object()).value("columns", 30u);
    unsigned       target  = columns / 2;
    bool           top     = true;
    std::string    nearHole;
    if (!around.empty()) {
        nearHole = std::string{around};
        if (!circuit::parseHole(around) && model)
            nearHole = around.starts_with('@') ? nearHole : model->pinHole(around).value_or("@" + std::string{around});  // A pin of a board beside it
        // A point of a board beside the breadboard ("@D13", or the pin of one): the places nearest to its column.
        if (nearHole.starts_with('@') && model) {
            const auto view  = model->view();
            const auto board = view.value("chipBoard", Json::object());
            for (const auto& point : board.value("points", Json::array()))
                // Only a board beside the breadboard has a place, and its internal points have none on it.
                if (board.contains("at") && point.contains("at") && "@" + point.value("name", std::string{}) == nearHole) {
                    const int column = board.at("at").at(0).get<int>() + point.at("at").at(0).get<int>();
                    // The half of the breadboard on the side of the point: it spans the rows 0 to 16, rails included.
                    const int row    = board.at("at").at(1).get<int>() + point.at("at").at(1).get<int>();
                    nearHole         = std::format("{}{}", row > 8 ? 'a' : 'j', std::clamp(column, 1, static_cast<int>(columns)));
                }
        }
        if (const auto hole = circuit::parseHole(nearHole)) {
            target = hole->column;
            top    = hole->isRail() ? hole->row == 'T' : hole->row >= 'f';
        } else {
            return {{"places", Json::array()}, {"note", std::format("\"{}\" is neither a hole nor a pin of the chip.", around)}};
        }
    }
    const auto used = usedStrips(description, model);
    struct Candidate {
        double score;
        Json   at;
    };
    std::vector<Candidate> candidates;
    unsigned firstColumn = 0, lastColumn = 0;
    bool     referenceTop = true;
    {
        bool any = false;
        for (const auto& [terminal, spec] : placement.items())
            if (const auto hole = circuit::parseHole(spec.get<std::string>())) {
                firstColumn = any ? std::min(firstColumn, hole->column) : hole->column;
                lastColumn  = any ? std::max(lastColumn, hole->column) : hole->column;
                if (!any)
                    referenceTop = hole->isRail() ? hole->row == 'T' : hole->row >= 'f';
                any = true;
            }
    }
    const auto mirror = [](char row) {
        constexpr std::string_view upper = "fghij", lower = "edcba";
        if (const auto at = upper.find(row); at != std::string_view::npos)
            return lower[at];
        if (const auto at = lower.find(row); at != std::string_view::npos)
            return upper[at];
        return row;
    };
    for (const bool mirrored : {false, true}) {
        for (int shift = -static_cast<int>(columns); shift <= static_cast<int>(columns); ++shift) {
            Json at = Json::object();
            bool fits = true, free = true;
            for (const auto& [terminal, spec] : placement.items()) {
                auto hole = circuit::parseHole(spec.get<std::string>());
                if (!hole) { fits = false; break; }
                const long column = static_cast<long>(hole->column) + shift;
                if (column < 1 || column > static_cast<long>(columns)) { fits = false; break; }
                const char row = mirrored && !hole->isRail() ? mirror(hole->row) : hole->row;
                at[terminal] = hole->isRail() ? std::format("{}{}{}", hole->row, hole->polarity, column) : std::format("{}{}", row, column);
                if (!hole->isRail() && used.contains({row >= 'f', static_cast<unsigned>(column)}))
                    free = false;
            }
            if (!fits || !free)
                continue;
            if (rotation) {
                // Turned, the holes are not the slid ones: the circuit turns a probe of the part, and its holes are the ones to offer.
                const Json probe = Json{{"op", "batch"}, {"operations", Json::array({Json{{"op", "add"}, {"id", "zz-probe"}, {"type", entry.at("type")}, {"at", at}},
                                                                                       Json{{"op", "rotate"}, {"ids", Json::array({"zz-probe"})}, {"quarterTurns", rotation / 90}}})}};
                const auto turned = circuit::apply(description, probe);
                if (!turned)
                    continue;
                at.clear();
                for (const auto& part : turned->circuit.at("components"))
                    if (part.value("id", std::string{}) == "zz-probe")
                        at = part.at("at");
                bool clear = !at.empty();
                for (const auto& [terminal, spec] : at.items())
                    if (const auto hole = circuit::parseHole(spec.get<std::string>()); hole && !hole->isRail() && used.contains({hole->row >= 'f', hole->column}))
                        clear = false;
                if (!clear)
                    continue;
            }
            Json operation = {{"op", "add"}, {"type", entry.at("type")}, {"at", at}};
            if (rotation)
                operation["rotation"] = rotation;
            if (!circuit::apply(description, operation))
                continue;
            const double middle = static_cast<double>(shift) + (static_cast<double>(firstColumn) + static_cast<double>(lastColumn)) / 2.0;
            const bool   landsOnTop = mirrored ? !referenceTop : referenceTop;
            candidates.push_back({std::abs(middle - static_cast<double>(target)) + (nearHole.empty() || landsOnTop == top ? 0.0 : 0.6), std::move(at)});
        }
    }
    std::ranges::stable_sort(candidates, [](const Candidate& a, const Candidate& b) { return a.score < b.score; });
    Json places = Json::array();
    for (std::size_t i = 0; i < candidates.size() && i < count; ++i) {
        Json place = {{"at", candidates[i].at}};
        if (rotation)
            place["rotation"] = rotation;
        places.push_back(std::move(place));
    }
    Json result = {{"type", entry.at("type")}, {"places", std::move(places)}};
    if (result.at("places").empty())
        result["note"] = "No free place for this type on this board: free some holes or use circuit_edit with other holes.";
    return result;
}

/// What a list of operations that was applied did: its words for the journal of the window ("Added led-1, r-1 and 2 wires;
/// removed 2 wires") and the parts and wires of the circuit it made or changed, by the ids they have now (":chip" for the
/// chip), which the board shows. `before` and `after` are the circuit around the edit.
struct Done {
    std::string summary;
    Json        touched = Json::array();
};
inline Done done(const Json& original, const Json& after, const Json& operations) {
    // The circuit before as apply() read it: a wire written without an id has one.
    const auto identified = circuit::apply(original, Json{{"op", "setName"}, {"name", original.value("name", std::string{})}});
    const Json& before     = identified ? identified->circuit : original;
    const auto idsOf = [](const Json& circuit, const char* list) {
        std::set<std::string> ids;
        for (const auto& entry : circuit.value(list, Json::array()))
            ids.insert(entry.value("id", std::string{}));
        return ids;
    };
    const auto wiresBefore = idsOf(before, "wires"), wiresAfter = idsOf(after, "wires"), partsAfter = idsOf(after, "components");
    // The verbs in the order of the sentence; for each, the parts it names and how many wires it counts. An id is followed
    // through the renames of the list, so that what is added and then removed by it is not said at all.
    // An id is a part or a wire as the list goes: one removed may be given to the other kind by a later operation.
    struct Named {
        std::string id;
        bool        wire;
        bool        operator==(const Named&) const = default;
    };
    struct Group {
        std::string_view   verb;
        std::vector<Named> ids;
    };
    std::vector<Group> groups{{"added", {}}, {"removed", {}}, {"moved", {}}, {"turned", {}}, {"set", {}}, {"renamed", {}}};
    std::vector<std::string> others;
    std::set<std::string>    wires = wiresBefore;
    // The ids in use as the list goes: an id not given is the one apply() gives then, even if the part is renamed later.
    std::set<std::string> taken = idsOf(before, "components");
    taken.insert(wiresBefore.begin(), wiresBefore.end());
    const auto entryOf = [&](const std::string& id) { return Named{id, wires.contains(id)}; };
    const auto note   = [&](std::size_t group, const std::string& id) {
        auto&      ids   = groups[group].ids;
        const auto entry = entryOf(id);
        if (std::ranges::find(ids, entry) == ids.end() && std::ranges::find(groups[0].ids, entry) == groups[0].ids.end())
            ids.push_back(entry);
    };
    const auto rename = [&](const std::string& from, const std::string& to) {
        const auto old = entryOf(from);
        for (std::size_t group = 0; group < groups.size(); ++group)
            if (group != 1)  // What was removed keeps the id it had
                std::ranges::replace(groups[group].ids, old, Named{to, old.wire});
        taken.erase(from);
        taken.insert(to);
        if (wires.erase(from))
            wires.insert(to);
    };
    const auto  walk = [&](const auto& self, const Json& operation) -> void {
        const auto name = operation.value("op", std::string{});
        const auto id   = operation.value("id", std::string{});
        if (name == "batch") {
            for (const auto& inner : operation.value("operations", Json::array()))
                self(self, inner);
        } else if (name == "add" || name == "addWire") {
            auto added = id;
            if (added.empty()) {
                const auto prefix = name == "add" ? operation.value("type", std::string{}) + "-" : std::string{"wire-"};
                for (std::size_t n = 1; added.empty(); ++n)
                    if (!taken.contains(prefix + std::to_string(n)))
                        added = prefix + std::to_string(n);
            }
            taken.insert(added);
            if (name == "addWire")
                wires.insert(added);
            groups[0].ids.push_back(entryOf(added));
        } else if (name == "remove") {
            for (const auto& gone : operation.value("ids", Json::array())) {
                const auto removed = gone.get<std::string>();
                const auto entry = entryOf(removed);
                taken.erase(removed);
                if (!std::erase(groups[0].ids, entry)) {  // Else added by this list: as if it had never been there
                    for (std::size_t group = 2; group < groups.size(); ++group)
                        std::erase(groups[group].ids, entry);
                    note(1, removed);
                }
                wires.erase(removed);
            }
        } else if (name == "move" || name == "setProperty" || name == "setView") {
            note(name == "move" ? 2 : 4, id);
        } else if (name == "rotate") {
            for (const auto& turned : operation.value("ids", Json::array()))
                note(3, turned.get<std::string>());
        } else if (name == "rename") {
            const auto to = operation.value("to", std::string{});
            rename(id, to);
            note(5, to);
        } else if (name == "setChip") {
            others.emplace_back("changed the chip");
        } else if (name == "setBoard") {
            others.emplace_back("changed the breadboard");
        } else if (name == "setName") {
            others.emplace_back("renamed the circuit");
        }
    };
    for (const auto& operation : operations)
        walk(walk, operation);

    Done                     result;
    std::vector<std::string> clauses;
    std::set<std::string>    touched;
    for (const auto& group : groups) {
        std::vector<std::string> named;
        std::size_t              counted = 0;
        for (const auto& [id, wire] : group.ids) {
            if (wire)
                ++counted;
            else
                named.push_back(id);
            if ((wire ? wiresAfter : partsAfter).contains(id) && touched.insert(id).second)
                result.touched.push_back(id);
        }
        if (counted)
            named.push_back(std::format("{} wire{}", counted, counted == 1 ? "" : "s"));
        if (named.empty())
            continue;
        std::string clause{group.verb};
        for (std::size_t i = 0; i < named.size(); ++i)
            clause += (i == 0 ? " " : i + 1 == named.size() ? " and " : ", ") + named[i];
        clauses.push_back(std::move(clause));
    }
    if (before.value("chip", Json::object()) != after.value("chip", Json::object()))
        result.touched.push_back(":chip");
    for (auto& other : others)
        if (std::ranges::find(clauses, other) == clauses.end())
            clauses.push_back(std::move(other));
    for (const auto& clause : clauses)
        result.summary += (result.summary.empty() ? "" : "; ") + clause;
    if (result.summary.empty())
        result.summary = "Edited the circuit";
    else
        result.summary[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(result.summary[0])));
    return result;
}

/// Why a list of operations was refused, for a model: the rank (from 1) of the operation at fault, the rule, the hole, and
/// what to call next. Each operation is tried alone on the circuit as the ones before it left it; when every one is fine on
/// its own, the refusal is the batch's, and the message is that of the rule broken by the whole.
inline std::string refusal(const Json& description, const Json& operations, const std::string& path, const std::string& message) {
    Json current = description;
    for (std::size_t rank = 0; rank < operations.size(); ++rank) {
        const auto& operation = operations[rank];
        auto        edited    = circuit::apply(current, operation);
        if (edited) {
            current = std::move(edited->circuit);
            continue;
        }
        const auto& [kind, error] = edited.error();
        std::string text = std::format("Operation {} ({}) refused, nothing was applied: {}: {}.", rank + 1, operation.value("op", std::string{"?"}), error.path, error.message);
        if (const auto at = error.message.find("already used: "); at != std::string::npos) {
            // Who holds the hole, as the circuit stands before the operation at fault.
            const auto taken = error.message.substr(at + std::string_view{"already used: "}.size());
            for (const auto& part : current.value("components", Json::array()))
                for (const auto& [terminal, hole] : part.value("at", Json::object()).items())
                    if (hole == taken)
                        text += std::format(" It holds the {} of {}.", terminal, part.value("id", std::string{}));
            for (const auto& wire : current.value("wires", Json::array()))
                if (wire.value("from", std::string{}) == taken || wire.value("to", std::string{}) == taken)
                    text += std::format(" It holds an end of {}.", wire.value("id", std::string{"a wire"}));
        }
        if (error.message.contains("already used"))
            text += " Call circuit_find_place for a free spot, or circuit_get to see what holds the hole.";
        else if (kind == circuit::EditError::Kind::UnknownComponent)
            text += " Call circuit_get to list the ids of the circuit.";
        else if (kind == circuit::EditError::Kind::UnknownType)
            text += " Call catalog_search to find the type.";
        else
            text += " Call circuit_get for the circuit as it is, and catalog_search for the terminals and properties of a type.";
        return text;
    }
    return path.empty() ? std::format("The operations are refused together, nothing was applied: {}.", message)
                        : std::format("The operations are refused together, nothing was applied: {}: {}.", path, message);
}

}  // namespace siliconforge::app::circuittools
