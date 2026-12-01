// The text of a circuit as the editor saves it (#126): readable, and the same bytes for the same circuit.

#include "EmbeddedCircuits.hpp"
#include <siliconforge/circuit/Description.hpp>

#include <algorithm>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace siliconforge::circuit {
namespace {
using Json = nlohmann::json;

/// The longest line, in characters, that holds a component, a wire or a group of their members.
constexpr std::size_t lineWidth = 120;

/// The keys of the objects of a circuit, in the order of `schemas/circuit.schema.json`.
struct Schema {
    std::vector<std::string> root, board, chip, component, wire;
};

const Schema& schemaOrder() {
    static const Schema order = [] {
        const auto schema = nlohmann::ordered_json::parse(embedded::circuitSchema);
        const auto keys   = [](const nlohmann::ordered_json& object) {
            std::vector<std::string> names;
            for (const auto& [key, value] : object.at("properties").items())
                names.push_back(key);
            return names;
        };
        const auto& properties = schema.at("properties");
        return Schema{keys(schema), keys(properties.at("board")), keys(properties.at("chip")), keys(properties.at("components").at("items")),
                      keys(properties.at("wires").at("items"))};
    }();
    return order;
}

/// Characters of a UTF-8 text, as an editor counts its columns.
std::size_t width(std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

std::string quoted(const std::string& key) {
    return Json(key).dump(-1, ' ', false, Json::error_handler_t::replace);
}

/// The keys of `object`: those of `order` first, in that order, then the others in alphabetical order.
std::vector<std::string> keysOf(const Json& object, const std::vector<std::string>& order) {
    std::vector<std::string> keys;
    for (const auto& key : order)
        if (object.contains(key))
            keys.push_back(key);
    for (const auto& [key, value] : object.items())  // A JSON object of nlohmann keeps its keys sorted.
        if (std::ranges::find(order, key) == order.end())
            keys.push_back(key);
    return keys;
}

/// A value on one line, `{"a": 1, "b": [2, 3]}`; the keys of an object in `order`, then alphabetically.
std::string line(const Json& value, const std::vector<std::string>& order = {}) {
    if (value.is_object()) {
        std::string text = "{";
        for (const auto& key : keysOf(value, order))
            text += std::format("{}{}: {}", text.size() > 1 ? ", " : "", quoted(key), line(value.at(key)));
        return text + "}";
    }
    if (value.is_array()) {
        std::string text = "[";
        for (const auto& item : value)
            text += std::format("{}{}", text.size() > 1 ? ", " : "", line(item));
        return text + "]";
    }
    return value.dump(-1, ' ', false, Json::error_handler_t::replace);
}

/// The members of a component, each `"key": value` on one line: its terminals in the order its type declares them.
std::vector<std::string> componentMembers(const Json& component, const Library& library) {
    std::vector<std::string> terminals;
    if (const auto* type = library.find(component.value("type", std::string{})); type && type->contains("terminals"))
        for (const auto& terminal : type->at("terminals"))
            terminals.push_back(terminal.at("name").get<std::string>());
    std::vector<std::string> members;
    for (const auto& key : keysOf(component, schemaOrder().component))
        members.push_back(quoted(key) + ": " + line(component.at(key), key == "at" ? terminals : std::vector<std::string>{}));
    return members;
}

/// The members of the wire of rank `rank` (from 1), without the id a reading would give it again (`wire-<rank>`).
std::vector<std::string> wireMembers(const Json& wire, std::size_t rank) {
    std::vector<std::string> members;
    for (const auto& key : keysOf(wire, schemaOrder().wire))
        if (key != "id" || wire.at("id") != std::format("wire-{}", rank))
            members.push_back(quoted(key) + ": " + line(wire.at(key)));
    return members;
}

/// One entry of `components` or `wires`: on one line when it fits, otherwise its members on the lines below, as many
/// on each as fit.
void entry(std::string& text, const std::vector<std::string>& members, bool last) {
    const std::string indent{"    "}, inner{"      "}, comma{last ? "" : ","};
    std::string       joined;
    for (const auto& member : members)
        joined += (joined.empty() ? "" : ", ") + member;
    if (const auto single = indent + "{" + joined + "}" + comma; width(single) <= lineWidth) {
        text += single + "\n";
        return;
    }
    text += indent + "{\n";
    std::string current;
    for (std::size_t i = 0; i < members.size(); ++i) {
        const auto member = members[i] + (i + 1 < members.size() ? "," : "");
        if (current.empty())
            current = inner + member;
        else if (width(current) + 1 + width(member) <= lineWidth)
            current += " " + member;
        else {
            text += current + "\n";
            current = inner + member;
        }
    }
    text += current + "\n" + indent + "}" + comma + "\n";
}
}  // namespace

std::string format(const nlohmann::json& circuit, const Library& library) {
    const auto& order = schemaOrder();
    std::string text  = "{\n";
    const auto  keys  = keysOf(circuit, order.root);
    for (std::size_t k = 0; k < keys.size(); ++k) {
        const auto& key   = keys[k];
        const auto& value = circuit.at(key);
        const auto  comma = k + 1 < keys.size() ? "," : "";
        text += "  " + quoted(key) + ": ";
        if ((key == "components" || key == "wires") && value.is_array() && !value.empty()) {
            text += "[\n";
            for (std::size_t i = 0; i < value.size(); ++i)
                entry(text, key == "components" ? componentMembers(value[i], library) : wireMembers(value[i], i + 1), i + 1 == value.size());
            text += std::format("  ]{}\n", comma);
        } else {
            text += line(value, key == "board" ? order.board : key == "chip" ? order.chip : std::vector<std::string>{}) + comma + "\n";
        }
    }
    return text + "}\n";
}

}  // namespace siliconforge::circuit
