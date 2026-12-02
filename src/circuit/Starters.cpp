// The starters of the empty state (#126): small circuits described by the names of the pins they use, placed on the
// board of any chip that has those pins.

#include "EmbeddedCircuits.hpp"
#include <siliconforge/circuit/Description.hpp>

#include <algorithm>
#include <charconv>
#include <map>
#include <set>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace siliconforge::circuit {
namespace {
using Json = nlohmann::json;

/// A leg of the chip: its row (`f` above the channel, `e` below it) and its column on the board.
struct Leg {
    bool     top;
    unsigned column;
};

/// Whether the pin `described` of a package answers to `name`: its port ("PB5") or one of its labels ("D13", "A0:analog").
bool answers(const Json& described, std::string_view name) {
    if (described.contains("port") && described.at("port").is_string() && described.at("port").get<std::string>() == name)
        return true;
    if (described.contains("label") && described.at("label").is_string() && described.at("label").get<std::string>() == name)
        return true;
    if (described.contains("labels") && described.at("labels").is_array())
        for (const auto& label : described.at("labels")) {
            if (!label.is_string())
                continue;
            const auto& text = label.get_ref<const std::string&>();
            if (std::string_view{text}.substr(0, text.find(':')) == name)
                return true;
        }
    return false;
}

/// The row of a hole written for a leg above the channel, for a leg on the side `top`: below the channel, the rows mirror
/// (f and e, g and d, h and c, i and b, j and a) and so do the rails (T and B).
std::optional<std::string> mirrored(std::string_view row, bool top) {
    if (row.size() == 1 && row[0] >= 'f' && row[0] <= 'j')
        return std::string(1, top ? row[0] : static_cast<char>('a' + ('j' - row[0])));
    if (row == "T+" || row == "T-")
        return std::string{top ? 'T' : 'B', row[1]};
    return std::nullopt;
}

struct Placing {
    const Json&                      package;
    unsigned                         first;    ///< The column of the first leg of the chip.
    unsigned                         columns;  ///< Of the board.
    const std::map<std::string, unsigned>* legs{nullptr};  ///< A board of its own (#130): the column given to each pin, which it has no leg for.
};

/// A hole of a starter, "<pin>:<row>:<offset>" ("D13:h:7"), on the board: `offset` columns to the right of the leg of
/// `pin`, in `row` as seen from a leg above the channel. A rail hole that falls in a gap of the rail (every sixth
/// column, as the board is drawn) moves one column to the left.
std::expected<std::string, LoadError> place(const Json& text, const std::string& path, const Placing& placing) {
    if (!text.is_string())
        return std::unexpected(LoadError{path, "A hole of a starter is \"<pin>:<row>:<offset>\""});
    const auto& spec   = text.get_ref<const std::string&>();
    const auto  colon  = spec.find(':');
    const auto  second = colon == std::string::npos ? std::string::npos : spec.find(':', colon + 1);
    if (second == std::string::npos)
        return std::unexpected(LoadError{path, "A hole of a starter is \"<pin>:<row>:<offset>\", not " + spec});
    const auto pin = spec.substr(0, colon), row = spec.substr(colon + 1, second - colon - 1), offsetText = spec.substr(second + 1);
    int        offset = 0;
    if (const auto [end, error] = std::from_chars(offsetText.data(), offsetText.data() + offsetText.size(), offset);
        error != std::errc{} || end != offsetText.data() + offsetText.size())
        return std::unexpected(LoadError{path, "Not a column offset: " + offsetText});
    Leg leg{true, 0};
    if (placing.legs) {
        // A board of its own: the point of that name, to which the starter wires a place of its own on the breadboard.
        const auto found = placing.legs->find(pin);
        if (found == placing.legs->end())
            return std::unexpected(LoadError{path, "This board has no point " + pin});
        leg = {true, found->second};
    } else {
        const auto& pins  = placing.package.at("pins");
        const auto  count = static_cast<unsigned>(pins.size());
        const auto  found = std::ranges::find_if(pins, [&](const Json& described) { return answers(described, pin); });
        if (found == pins.end())
            return std::unexpected(LoadError{path, "This microcontroller has no pin " + pin});
        const auto number = found->at("n").get<unsigned>();
        leg = {number > count / 2, number > count / 2 ? placing.first + count - number : placing.first + number - 1};
    }
    const auto onRow  = mirrored(row, leg.top);
    if (!onRow)
        return std::unexpected(LoadError{path, "Not a row of a starter: " + row + " (f to j, T+ or T-)"});
    auto column = static_cast<long long>(leg.column) + offset;
    if (onRow->size() == 2 && (column - 1) % 6 == 5)
        --column;
    if (column < 1 || column > static_cast<long long>(placing.columns))
        return std::unexpected(LoadError{path, std::format("Column {} is beyond the board", column)});
    return *onRow + std::to_string(column);
}

/// The column of each pin that a starter names, when the chip is on a board of its own: the pins one after the other along
/// the breadboard, each with room for the holes the starter takes around it ("D13:h:-5" is five columns to its left).
void standaloneLegs(const Json& starter, unsigned columns, std::map<std::string, unsigned>& legs) {
    std::vector<std::string>              order;
    std::map<std::string, std::pair<int, int>> reach;  // Pin -> least and greatest offset
    const auto note = [&](const Json& text) {
        if (!text.is_string())
            return;
        const auto& spec   = text.get_ref<const std::string&>();
        const auto  colon  = spec.find(':');
        const auto  second = colon == std::string::npos ? std::string::npos : spec.find(':', colon + 1);
        if (second == std::string::npos)
            return;
        const auto pin = spec.substr(0, colon);
        int        offset = 0;
        const auto tail   = spec.substr(second + 1);
        if (std::from_chars(tail.data(), tail.data() + tail.size(), offset).ec != std::errc{})
            return;
        if (!reach.contains(pin))
            order.push_back(pin);
        auto& [least, greatest] = reach.try_emplace(pin, offset, offset).first->second;
        least                   = std::min(least, offset);
        greatest                = std::max(greatest, offset);
    };
    for (const auto& part : starter.at("components"))
        for (const auto& [terminal, hole] : part.at("at").items())
            note(hole);
    for (const auto& wire : starter.at("wires"))
        for (const auto* end : {"from", "to"})
            note(wire.at(end));
    // Each pin gets the first column from which what it takes lies on the breadboard, after the previous pin.
    int cursor = 2;
    for (const auto& pin : order) {
        const auto [least, greatest] = reach.at(pin);
        const int  column            = cursor - std::min(least, 0);
        legs[pin]                    = static_cast<unsigned>(std::clamp(column, 1, static_cast<int>(columns)));
        cursor                       = column + std::max(greatest, 0) + 3;
    }
}
}  // namespace

std::vector<std::pair<std::string, nlohmann::json>> builtinStarters() {
    std::vector<std::pair<std::string, Json>> starters;
    for (const auto& [id, text] : embedded::starters)
        starters.emplace_back(std::string{id}, Json::parse(text));
    std::ranges::stable_sort(starters, {}, [](const auto& starter) { return starter.second.value("rank", 0); });
    return starters;
}

std::expected<nlohmann::json, LoadError> placeStarter(const nlohmann::json& starter, const nlohmann::json& circuit, const nlohmann::json& package,
                                                      const Library& library) {
    try {
        if (!package.is_object() || !package.contains("pins") || !package.at("pins").is_array())
            return std::unexpected(LoadError{"/chip/mcu", "This microcontroller has no package description"});
        if (!circuit.at("components").empty() || !circuit.at("wires").empty())
            return std::unexpected(LoadError{"/components", "A starter is placed on an empty circuit"});
        std::map<std::string, unsigned> legs;
        if (hasStandaloneBoard(circuit)) {
            if (!circuit.contains("board"))
                return std::unexpected(LoadError{"/board", "A starter needs a breadboard beside the board"});
            standaloneLegs(starter, boardShapeOf(circuit).columns, legs);
        }
        const Placing placing{package, chipColumn(circuit), boardShapeOf(circuit).columns, legs.empty() ? nullptr : &legs};
        auto          operations = Json::array();
        const auto&   components = starter.at("components");
        for (std::size_t i = 0; i < components.size(); ++i) {
            const auto& part = components[i];
            Json        add  = {{"op", "add"}, {"id", part.at("id")}, {"type", part.at("type")}, {"at", Json::object()}};
            for (const auto& [terminal, hole] : part.at("at").items()) {
                auto placed = place(hole, std::format("/components/{}/at/{}", i, terminal), placing);
                if (!placed)
                    return std::unexpected(placed.error());
                add["at"][terminal] = *placed;
            }
            if (part.contains("properties"))
                add["properties"] = part.at("properties");
            operations.push_back(std::move(add));
        }
        const auto& wires = starter.at("wires");
        for (std::size_t i = 0; i < wires.size(); ++i) {
            Json wire = {{"op", "addWire"}};
            for (const auto* end : {"from", "to"}) {
                auto placed = place(wires[i].at(end), std::format("/wires/{}/{}", i, end), placing);
                if (!placed)
                    return std::unexpected(placed.error());
                wire[end] = *placed;
            }
            if (wires[i].contains("color"))
                wire["color"] = wires[i].at("color");
            operations.push_back(std::move(wire));
        }
        if (!legs.empty()) {
            // The starter is on the breadboard; the board is wired to it: each pin it uses, and the ground.
            std::string rail;
            for (const auto& [pin, column] : legs) {
                operations.push_back({{"op", "addWire"}, {"from", "@" + pin}, {"to", "j" + std::to_string(column)}, {"color", "orange"}});
            }
            for (const auto& wire : wires)
                for (const auto* end : {"from", "to"})
                    if (rail.empty())
                        if (auto placed = place(wire.at(end), "/wires", placing); placed && placed->starts_with("T-"))
                            rail = *placed;
            if (!rail.empty()) {
                // The ground of the board goes to the rail, one column beside the first hole of the starter on it.
                const auto base = std::stol(rail.substr(2));
                for (const long candidate : {base - 1, base + 1, base - 2, base + 2}) {
                    if (candidate < 1 || candidate > static_cast<long>(placing.columns) || (candidate - 1) % 6 == 5)
                        continue;
                    const auto spec = "T-" + std::to_string(candidate);
                    const bool used = std::ranges::any_of(operations, [&](const Json& operation) {
                        return operation.value("from", std::string{}) == spec || operation.value("to", std::string{}) == spec;
                    });
                    if (used)
                        continue;
                    operations.push_back({{"op", "addWire"}, {"from", "@GND"}, {"to", spec}, {"color", "black"}});
                    break;
                }
            }
        }
        Json batch = {{"op", "batch"}, {"operations", std::move(operations)}};
        if (auto edited = apply(circuit, batch, library); !edited)
            return std::unexpected(edited.error().error);
        return batch;
    } catch (const std::exception& e) {
        return std::unexpected(LoadError{"", std::string{"Not a starter: "} + e.what()});
    }
}

}  // namespace siliconforge::circuit
