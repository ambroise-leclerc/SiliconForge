#include "common/JsonErrors.hpp"
#include "EmbeddedCircuits.hpp"
#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/mcu/Description.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>

namespace siliconforge::circuit {
namespace {
using detail::child;
using detail::fail;
using detail::Json;

std::string at(const std::string& path, std::size_t index) {
    return path + "/" + std::to_string(index);
}

std::expected<void, LoadError> checkSchema(const nlohmann::json_schema::json_validator& validator, const Json& document) {
    detail::SchemaErrors errors;
    validator.validate(document, errors);
    if (errors.first)
        return std::unexpected(*errors.first);
    return {};
}

std::set<std::string> terminalNames(const Json& component) {
    std::set<std::string> names;
    for (const auto& terminal : component.at("terminals"))
        names.insert(terminal.at("name").get<std::string>());
    return names;
}

/// What an electrical element needs from its component: terminal count, numeric properties and one state entry.
struct ElementRule {
    std::size_t                   terminals;
    std::vector<std::string_view> properties;
    std::string_view              state;
    std::string_view              stateType;
    /// More state entries the model reads or writes, as (name, type).
    std::vector<std::pair<std::string_view, std::string_view>> more{};
};

ElementRule ruleFor(std::string_view type) {
    if (type == "resistor")
        return {2, {"resistance"}, "", ""};
    if (type == "led")
        return {
            2,
            {"forwardVoltage", "nominalCurrent"},
            "brightness",
            "number"
        };
    if (type == "diode")
        return {2, {"forwardVoltage", "nominalCurrent", "breakdownVoltage"}, "current", "number", {{"voltage", "number"}}};
    if (type == "bjt")
        return {3, {"gain", "reverseGain", "saturationCurrent"}, "collectorCurrent", "number", {{"baseCurrent", "number"}, {"vce", "number"}, {"region", "number"}}};
    if (type == "mosfet")
        return {3, {"threshold"}, "drainCurrent", "number", {{"vgs", "number"}, {"vds", "number"}, {"region", "number"}}};
    if (type == "switch")
        return {2, {}, "pressed", "boolean"};
    if (type == "potentiometer")
        return {3, {"resistance"}, "position", "number"};
    if (type == "supply")
        return {2, {}, "voltage", "number", {{"currentLimit", "number"}, {"enabled", "boolean"}, {"outputVoltage", "number"}, {"outputCurrent", "number"}, {"mode", "number"}}};
    if (type == "generator")
        return {2, {}, "setpoint", "number", {{"waveform", "number"}, {"frequency", "number"}, {"amplitude", "number"}, {"offset", "number"}, {"duty", "number"}, {"period", "number"}, {"sampleCount", "number"}, {"currentLimit", "number"}, {"enabled", "boolean"}, {"outputVoltage", "number"}, {"outputCurrent", "number"}, {"mode", "number"}}};
    if (type == "meter")
        return {2, {}, "voltage", "number"};
    if (type == "tft-spi")
        return {8, {}, "revision", "number"};
    if (type == "tft-parallel")
        return {15, {}, "revision", "number"};
    if (type == "hd44780")
        return {16, {"columns", "rows"}, "revision", "number"};
    if (type == "hd44780-i2c")
        return {4, {"columns", "rows", "address"}, "revision", "number", {{"trimmer", "number"}}};
    // The peripherals that speak a protocol (#133): the element is the decoder, the rest of the model (supplies, switches, a
    // load) is what it drives, in the state entries it writes.
    if (type == "shift-register-74hc595")
        return {7, {}, "", ""};
    if (type == "servo")
        return {3, {"speed"}, "", ""};
    if (type == "relay-module" || type == "relay-coil")
        return {3, {}, "", ""};
    if (type == "ws2812-strip")
        return {3, {"count"}, "", ""};
    if (type == "ds18b20")
        return {3, {"busCapacitance", "serial"}, "", ""};
    if (type == "lm75")
        return {7, {"busCapacitance"}, "", ""};
    if (type == "variable-resistor")
        return {2, {}, "resistance", "number", {{"voltage", "number"}, {"current", "number"}}};
    if (type == "capacitor")
        return {2, {"capacitance", "esr"}, "voltage", "number", {{"current", "number"}, {"charge", "number"}}};
    if (type == "inductor")
        return {2, {"inductance", "resistance"}, "current", "number", {{"voltage", "number"}}};
    if (type == "photoresistor")
        return {2, {"darkResistance", "lightResistance"}, "light", "number", {{"resistance", "number"}}};
    if (type == "thermistor")
        return {2, {"nominalResistance", "beta"}, "temperature", "number", {{"resistance", "number"}}};
    if (type == "encoder")
        return {3, {"detents", "transitionTime"}, "steps", "number"};
    if (type == "buzzer")
        return {2, {"resistance", "resonance"}, "frequency", "number", {{"sounding", "boolean"}, {"level", "number"}}};
    if (type == "first-order")
        return {2, {"timeConstant"}, "value", "number", {{"target", "number"}}};
    return {2, {}, "", ""};  // wire
}

void checkProperties(const Json& component) {
    for (const auto& [name, property] : component.at("properties").items()) {
        const auto path = child("/properties", name);
        if (property.at("type") == "number") {
            const auto value = property.at("default").get<double>();
            if (property.contains("minimum") && property.contains("maximum") && property.at("minimum").get<double>() > property.at("maximum").get<double>())
                fail(path + "/minimum", "Minimum is above maximum");
            if ((property.contains("minimum") && value < property.at("minimum").get<double>())
                || (property.contains("maximum") && value > property.at("maximum").get<double>()))
                fail(path + "/default", "Default value is out of bounds");
        } else if (property.at("type") == "string" && property.contains("enum")) {
            const auto& values = property.at("enum");
            if (std::ranges::find(values, property.at("default")) == values.end())
                fail(path + "/default", "Default value is not one of the allowed values");
        }
    }
}

void checkFootprint(const Json& component, const std::set<std::string>& terminals) {
    const auto&       footprint = component.at("footprint");
    const std::string kind      = footprint.at("kind");
    if (kind == "free" && footprint.contains("maximum") && terminals.size() != 2)
        fail("/footprint/maximum", "A maximum length needs exactly two terminals");
    if (kind == "span") {
        if (terminals.size() != 2)
            fail("/footprint/kind", "A span footprint needs exactly two terminals");
        if (footprint.at("minimum").get<unsigned>() > footprint.at("maximum").get<unsigned>())
            fail("/footprint/minimum", "Minimum is above maximum");
    } else if (kind == "fixed") {
        const auto&                   offsets = footprint.at("offsets");
        std::set<std::pair<int, int>> used;
        for (const auto& [name, offset] : offsets.items()) {
            if (!terminals.contains(name))
                fail(child("/footprint/offsets", name), "Unknown terminal: " + name);
            if (!used.emplace(offset[0].get<int>(), offset[1].get<int>()).second)
                fail(child("/footprint/offsets", name), "Two terminals share the same hole");
        }
        for (const auto& name : terminals)
            if (!offsets.contains(name))
                fail("/footprint/offsets", "Missing terminal: " + name);
    }
}

/// A character LCD decodes its wires by name, and shows at most the 80 characters of the DDRAM of its controller, on one
/// row or two (four on a module with two controllers, which this model does not have).
/// With an I2C backpack, the four pins of the backpack and the address of its PCF8574 (0x20-0x27) or PCF8574A (0x38-0x3F).
void checkCharacterDisplay(const Json& component, const std::string& type, const Json& between, const std::string& path) {
    const bool            i2c = type == "hd44780-i2c";
    std::set<std::string> expected = i2c ? std::set<std::string>{"gnd", "vcc", "sda", "scl"} : std::set<std::string>{"vss", "vdd", "v0", "rs", "rw", "e", "a", "k"};
    for (unsigned bit = 0; !i2c && bit < 8; ++bit)
        expected.insert("d" + std::to_string(bit));
    for (const auto& name : between)
        expected.erase(name.get<std::string>());
    if (!expected.empty())
        fail(path + "/between", "A " + type + " needs the terminal '" + *expected.begin() + "'");
    const auto& properties = component.at("properties");
    if (i2c) {
        const auto address = properties.at("address").at("default").get<double>();
        const bool plain = address >= 0x20 && address <= 0x27, a = address >= 0x38 && address <= 0x3F;
        if ((!plain && !a) || address != static_cast<double>(static_cast<int>(address)))
            fail("/properties/address/default", "A PCF8574 answers 0x20 to 0x27 (32 to 39), a PCF8574A 0x38 to 0x3F (56 to 63)");
    }
    const auto  columns    = properties.at("columns").at("default").get<double>();
    const auto  rows       = properties.at("rows").at("default").get<double>();
    if (rows != 1 && rows != 2)
        fail("/properties/rows/default", "A " + type + " shows one row or two");
    if (columns < 1 || columns > (rows == 1 ? 80 : 40) || columns != static_cast<double>(static_cast<int>(columns)))
        fail("/properties/columns/default", "A " + type + " shows up to 40 columns on two rows, 80 on one");
}

/// A display decodes its wires by name and builds the controller its `controller` property names: the terminals must be
/// those names, and the property a string that can only name a modelled controller.
void checkDisplay(const Json& component, const std::string& type, const Json& between, const std::string& path) {
    if (type == "hd44780" || type == "hd44780-i2c") {
        checkCharacterDisplay(component, type, between, path);
        return;
    }
    std::set<std::string> expected{"cs", "reset", "vcc", "gnd"};
    if (type == "tft-spi")
        expected.insert({"dc", "sdi", "sck", "led"});
    else {
        expected.insert({"rs", "wr", "rd"});
        for (unsigned bit = 0; bit < 8; ++bit)
            expected.insert("d" + std::to_string(bit));
    }
    for (const auto& name : between)
        expected.erase(name.get<std::string>());
    if (!expected.empty())
        fail(path + "/between", "A " + type + " needs the terminal '" + *expected.begin() + "'");
    const auto& properties = component.at("properties");
    if (!properties.contains("controller") || properties.at("controller").at("type") != "string" || !properties.at("controller").contains("enum"))
        fail(path + "/type", "A " + type + " needs the string property 'controller', with the controllers it may name as its enum");
    for (const auto& name : properties.at("controller").at("enum"))
        if (name != "ili9341" && name != "ili9481")
            fail("/properties/controller/enum", "Unknown display controller: " + name.get<std::string>() + " (ili9341 or ili9481)");
}

void checkModel(const Json& component, const std::set<std::string>& terminals) {
    const auto&           elements   = component.at("model").at("elements");
    const auto&           properties = component.at("properties");
    const auto&           state      = component.at("state");
    std::set<std::string> names;
    for (std::size_t i = 0; i < elements.size(); ++i) {
        const auto&       element = elements[i];
        const auto        path    = at("/model/elements", i);
        const std::string type    = element.at("type");
        const auto        rule    = ruleFor(type);
        const auto&       between = element.at("between");
        if (between.size() != rule.terminals)
            fail(path + "/between", "A " + type + " connects " + std::to_string(rule.terminals) + " terminals");
        std::set<std::string> connected;
        const auto            nodes = component.at("model").value("nodes", Json::array());
        // A private node named as a terminal would take its place in the model and leave the terminal unconnected.
        std::set<std::string> privates;
        for (std::size_t k = 0; k < nodes.size(); ++k)
            if (const std::string node = nodes[k]; terminals.contains(node) || !privates.insert(node).second)
                fail(at("/model/nodes", k), "A private node needs a name of its own: " + node);
        for (std::size_t k = 0; k < between.size(); ++k) {
            const std::string terminal = between[k];
            if (!terminals.contains(terminal) && std::ranges::find(nodes, Json(terminal)) == nodes.end())
                fail(at(path + "/between", k), "Unknown terminal: " + terminal);
            if (!connected.insert(terminal).second)
                fail(at(path + "/between", k), "Terminal used twice by the same element");
        }
        const std::string name = element.value("name", "");
        if (name.empty() && elements.size() > 1)
            fail(path + "/name", "Elements of a multi-element model must be named");
        if (!names.insert(name).second)
            fail(path + "/name", "Duplicate element name");
        for (const auto property : rule.properties)
            if (!(element.contains("values") && element.at("values").contains(property))
                && (!properties.contains(property) || properties.at(std::string(property)).at("type") != "number"))
                fail(path + "/type", "A " + type + " needs the numeric property '" + std::string(property) + "'");
        if (element.contains("swapWhen")) {
            const std::string property = element.at("swapWhen");
            if (type != "led")
                fail(path + "/swapWhen", "Only a led can be reversed");
            const auto named = properties.contains(property) ? properties.at(property) : Json::object();
            const auto kind  = named.value("type", std::string{});
            if (kind != "boolean"
                && !(kind == "string" && named.contains("enum") && std::find(named.at("enum").begin(), named.at("enum").end(), Json("anode")) != named.at("enum").end()))
                fail(path + "/swapWhen", "A reversed led needs the boolean property '" + property + "', or a choice with the value 'anode'");
        }
        if (type == "mosfet" && !(properties.contains("transconductance") && properties.at("transconductance").at("type") == "number")
            && !(properties.contains("onResistance") && properties.at("onResistance").at("type") == "number"))
            fail(path + "/type", "A mosfet needs the numeric property 'transconductance' or 'onResistance'");
        if (element.contains("polarity")) {
            const std::string polarity = element.at("polarity");
            if (!(type == "bjt" && (polarity == "npn" || polarity == "pnp")) && !(type == "mosfet" && (polarity == "n" || polarity == "p")))
                fail(path + "/polarity", "Only a bjt (npn, pnp) or a mosfet (n, p) has a polarity");
        }
        if (element.contains("state") && type != "switch")
            fail(path + "/state", "Only a switch names its state");
        if (element.contains("invert") && type != "switch")
            fail(path + "/invert", "Only a switch can be inverted");
        if (element.contains("equals") && type != "switch")
            fail(path + "/equals", "Only a switch is closed by one value of its state");
        if (!rule.state.empty()) {
            // A switch may name its state in full (a DIP switch has one per lever); the others keep <name>.<state>.
            // An encoder is the one of its component: its steps are "steps".
            const auto key = element.contains("state") ? element.at("state").get<std::string>() : name.empty() || type == "encoder" ? std::string(rule.state) : name + "." + std::string(rule.state);
            // A switch closed by one value of its state (a key of a keypad) reads a number.
            const auto wanted = element.contains("equals") ? std::string("number") : std::string(rule.stateType);
            if (!state.contains(key) || state.at(key).at("type") != wanted)
                fail(path + "/type", "A " + type + " needs the " + std::string(rule.stateType) + " state '" + key + "'");
        }
        if (type == "tft-spi" || type == "tft-parallel" || type == "hd44780" || type == "hd44780-i2c")
            checkDisplay(component, type, between, path);
        if (type == "variable-resistor") {
            // The resistance divides: it must be above zero in every value the state can take.
            const auto  key   = name.empty() ? std::string("resistance") : name + ".resistance";
            const auto& entry = state.at(key);
            if (!entry.contains("minimum") || entry.at("minimum").get<double>() <= 0.0)
                fail(path + "/type", "The state '" + key + "' of a variable-resistor needs a minimum above zero");
            if (!entry.contains("default") || entry.at("default").get<double>() <= 0.0)
                fail(path + "/type", "The state '" + key + "' of a variable-resistor needs a default above zero");
        }
        // What an element with memory divides by: above zero, as a fixed value or in every value the property can take.
        for (const auto* divisor : {"capacitance", "inductance", "timeConstant"}) {
            if (std::ranges::find(rule.properties, std::string_view{divisor}) == rule.properties.end())
                continue;
            if (element.contains("values") && element.at("values").contains(divisor)) {
                if (element.at("values").at(divisor).get<double>() <= 0.0)  // The value the element takes, whatever the property says
                    fail(path + "/values/" + divisor, "The " + std::string(divisor) + " of a " + type + " must be above zero");
            } else if (!properties.at(divisor).contains("minimum") || properties.at(divisor).at("minimum").get<double>() <= 0.0)
                fail(path + "/type", "The property '" + std::string(divisor) + "' of a " + type + " needs a minimum above zero");
        }
        for (const auto& [extra, extraType] : rule.more) {
            const auto key = name.empty() ? std::string(extra) : name + "." + std::string(extra);
            if (!state.contains(key) || state.at(key).at("type") != std::string(extraType))
                fail(path + "/type", "A " + type + " needs the " + std::string(extraType) + " state '" + key + "'");
        }
    }
}

void checkState(const Json& component) {
    for (const auto& [name, entry] : component.at("state").items()) {
        const auto        path = child("/state", name);
        const std::string type = entry.at("type");
        if (entry.contains("choices")) {
            const std::string property = entry.at("choices");
            if (type != "number" || !component.at("properties").contains(property) || component.at("properties").at(property).at("type") != "string")
                fail(path + "/choices", "The choices of a number state are the characters of the string property '" + property + "'");
        }
        if (entry.contains("minimum") && entry.contains("maximum") && entry.at("minimum").get<double>() > entry.at("maximum").get<double>())
            fail(path + "/minimum", "Minimum is above maximum");
        if (!entry.contains("default"))
            continue;
        const auto& value = entry.at("default");
        if ((type == "number" && !value.is_number()) || (type == "boolean" && !value.is_boolean()) || type == "bytes")
            fail(path + "/default", "Default value does not match the state type");
        if (type == "number"
            && ((entry.contains("minimum") && value.get<double>() < entry.at("minimum").get<double>())
                || (entry.contains("maximum") && value.get<double>() > entry.at("maximum").get<double>())))
            fail(path + "/default", "Default value is out of bounds");
    }
}

/// Row index from the top of the board, so that row offsets of a fixed footprint can be compared.
int rowIndex(char row) {
    return 'j' - row;
}

/// The hole of a circuit, checked against the board. The schema already checked the syntax.
Hole holeAt(const Json& value, const std::string& path, const BoardShape& shape, const Json& circuit) {
    const auto text  = value.get<std::string>();
    const auto point = parsePoint(text);
    if (!point)
        fail(path, "Invalid hole: " + text);
    auto hole = point->hole;
    if (point->isBoardPoint()) {
        if (hasStandaloneBoard(circuit))
            fail(path, "A point of the board is wired, not plugged in: " + text);
        const auto resolved = resolve(circuit, text);
        if (!resolved)
            fail(path, "Unknown point of the board of the chip: " + text);
        hole = *resolved;
    }
    if (hole.column > shape.columns)
        fail(path, "Hole is outside the board: " + text);
    if (!shape.contains(hole))
        fail(path, "The board has no rail there: " + text);
    return hole;
}

/// The shape of a board that no circuit may have: a length that is not its format's, rails that the format does not allow.
void checkShape(const Json& board, const BoardShape& shape, const std::string& path) {
    if (shape.layout == "half" && shape.columns != 30)
        fail(path + "/columns", "A half board has 30 columns, not " + std::to_string(shape.columns));
    if (shape.layout == "mini" && shape.columns != 17)
        fail(path + "/columns", "A mini board has 17 columns, not " + std::to_string(shape.columns));
    if (shape.layout != "full" && board.contains("rails") && shape.rails != (shape.layout == "mini" ? "none" : "both"))
        fail(path + "/rails", "Only a full board chooses its rails");
    if (shape.railSplit && (shape.layout != "full" || shape.rails == "none"))
        fail(path + "/railSplit", "Only a full board with rails can have them cut in the middle");
}

/// Two ends further apart than the maximum length of a free footprint (a jumper wire) are refused.
void checkLength(const Json& footprint, const Hole& first, const Hole& second, const std::string& path) {
    if (!footprint.contains("maximum"))
        return;
    const auto length  = distance(first, second);
    const auto maximum = footprint.at("maximum").get<double>();
    if (length > maximum + 1e-9)
        fail(path, std::format("The ends are {:.1f} holes apart, longer than the {:g} holes of this component", length, maximum));
}

/// (dx, dy) turned by `quarterTurns` quarter turns clockwise, rows counted downwards: east goes south.
std::pair<int, int> turned(int dx, int dy, int quarterTurns) {
    for (int turn = 0; turn < ((quarterTurns % 4) + 4) % 4; ++turn)
        std::tie(dx, dy) = std::pair{-dy, dx};
    return {dx, dy};
}

void checkPlacement(const Json& description, const std::map<std::string, Hole>& holes, const std::string& path, int rotation = 0) {
    const auto&       footprint = description.at("footprint");
    const std::string kind      = footprint.at("kind");
    if (kind == "free") {
        if (holes.size() == 2)
            checkLength(footprint, holes.begin()->second, std::next(holes.begin())->second, path);
        return;
    }
    for (const auto& [terminal, hole] : holes)
        if (hole.isRail())
            fail(child(path, terminal), "This component cannot be plugged in a power rail");
    if (kind == "span") {
        const auto& first  = holes.begin()->second;
        const auto& second = std::next(holes.begin())->second;
        const auto  span   = static_cast<unsigned>(std::abs(static_cast<int>(first.column) - static_cast<int>(second.column)));
        if (first.row != second.row)
            fail(path, "The two terminals must be in the same row");
        if (span < footprint.at("minimum").get<unsigned>() || span > footprint.at("maximum").get<unsigned>())
            fail(path, "The terminals are " + std::to_string(span) + " holes apart, outside the footprint of this component");
        return;
    }
    // Fixed: every terminal sits at its offset from the first one, as described or mirrored along the row, then turned by
    // the rotation of the part.
    const auto& offsets   = footprint.at("offsets");
    const auto  reference = offsets.begin();
    const auto& origin    = holes.at(reference.key());
    for (const int direction : {1, -1}) {
        const bool matches = std::ranges::all_of(holes, [&](const auto& placed) {
            const auto& offset   = offsets.at(placed.first);
            const auto [dx, dy] = turned((offset[0].template get<int>() - reference.value()[0].template get<int>()) * direction,
                                         offset[1].template get<int>() - reference.value()[1].template get<int>(), rotation / 90);
            return static_cast<int>(placed.second.column) - static_cast<int>(origin.column) == dx && rowIndex(placed.second.row) - rowIndex(origin.row) == dy;
        });
        if (matches)
            return;
    }
    fail(path, "The terminals do not match the footprint of this component");
}

void checkValues(const Json& description, const Json& component, const std::string& path) {
    if (!component.contains("properties"))
        return;
    const auto& known = description.at("properties");
    for (const auto& [name, value] : component.at("properties").items()) {
        const auto valuePath = child(path + "/properties", name);
        if (!known.contains(name))
            fail(valuePath, "Unknown property: " + name);
        const auto&       property = known.at(name);
        const std::string type     = property.at("type");
        if ((type == "number" && !value.is_number()) || (type == "string" && !value.is_string()) || (type == "boolean" && !value.is_boolean()))
            fail(valuePath, "The property '" + name + "' is a " + type);
        if (type == "number"
            && ((property.contains("minimum") && value.get<double>() < property.at("minimum").get<double>())
                || (property.contains("maximum") && value.get<double>() > property.at("maximum").get<double>())))
            fail(valuePath, "Value is out of bounds");
        if (type == "string" && property.contains("enum") && std::ranges::find(property.at("enum"), value) == property.at("enum").end())
            fail(valuePath, "Value is not one of the allowed values");
    }
}

/// The category of the types without a catalog entry; not a category of components/catalog.json.
constexpr std::string_view uncategorized = "uncategorized";

/// components/catalog.json, validated by schemas/catalog.schema.json, and every category a component may name, in the
/// order of the catalog: "passives", "passives/resistors"... An invalid embedded catalog throws
/// std::logic_error on first use, as an invalid built-in component does.
struct Categories {
    Json                     document;
    std::vector<std::string> paths;
};

const Categories& categories() {
    static const Categories loaded = [] {
        static const nlohmann::json_schema::json_validator validator{Json::parse(embedded::catalogSchema)};
        Categories result{Json::parse(embedded::catalog), {}};
        if (auto valid = checkSchema(validator, result.document); !valid)
            throw std::logic_error("Invalid components/catalog.json at " + valid.error().path + ": " + valid.error().message);
        for (const auto& category : result.document.at("categories")) {
            const std::string id = category.at("id");
            result.paths.push_back(id);
            if (category.contains("subcategories"))
                for (const auto& subcategory : category.at("subcategories"))
                    result.paths.push_back(id + "/" + subcategory.at("id").get<std::string>());
        }
        for (auto path = result.paths.begin(); path != result.paths.end(); ++path)
            if (*path == uncategorized || std::find(std::next(path), result.paths.end(), *path) != result.paths.end())
                throw std::logic_error("Invalid components/catalog.json: category '" + *path + "' is reserved or listed twice");
        return result;
    }();
    return loaded;
}

/// The catalog entry: a known category, a reference placement of every terminal within the footprint, and presets that
/// only set declared properties to allowed values.
void checkCatalog(const Json& component, const std::set<std::string>& terminals) {
    if (!component.contains("catalog"))
        return;
    const auto&       catalog  = component.at("catalog");
    const std::string category = catalog.at("category");
    if (std::ranges::find(categories().paths, category) == categories().paths.end())
        fail("/catalog/category", "Unknown category: " + category + " (see components/catalog.json)");
    if (catalog.contains("placement")) {
        std::map<std::string, Hole> holes;
        std::set<Hole>              used;
        for (const auto& [terminal, text] : catalog.at("placement").items()) {
            const auto path = child("/catalog/placement", terminal);
            if (!terminals.contains(terminal))
                fail(path, "Unknown terminal: " + terminal);
            const auto hole = parseHole(text.get<std::string>());
            if (!hole)
                fail(path, "Invalid hole: " + text.get<std::string>());
            if (!used.insert(*hole).second)
                fail(path, "Hole already used: " + text.get<std::string>());
            holes.emplace(terminal, *hole);
        }
        for (const auto& terminal : terminals)
            if (!holes.contains(terminal))
                fail("/catalog/placement", "Missing terminal: " + terminal);
        checkPlacement(component, holes, "/catalog/placement");
    }
    if (catalog.contains("presets"))
        for (std::size_t i = 0; i < catalog.at("presets").size(); ++i)
            checkValues(component, catalog.at("presets")[i], at("/catalog/presets", i));
}

std::expected<Json, LoadError> readFile(const std::filesystem::path& path, std::string_view what) {
    std::ifstream input{path};
    if (!input)
        return std::unexpected(LoadError{"", "Cannot open " + std::string(what) + ": " + path.string()});
    try {
        return Json::parse(std::string{std::istreambuf_iterator<char>{input}, {}});
    } catch (const std::exception& e) {
        return std::unexpected(LoadError{"", e.what()});
    }
}
}  // namespace

std::optional<Hole> parseHole(std::string_view text) {
    Hole hole{};
    if (text.size() >= 3 && (text[0] == 'T' || text[0] == 'B') && (text[1] == '+' || text[1] == '-')) {
        hole.row      = text[0];
        hole.polarity = text[1];
        text.remove_prefix(2);
    } else if (text.size() >= 2 && text[0] >= 'a' && text[0] <= 'j') {
        hole.row = text[0];
        text.remove_prefix(1);
    } else {
        return std::nullopt;
    }
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), hole.column);
    if (error != std::errc{} || end != text.data() + text.size() || text[0] == '0' || hole.column == 0 || text.size() > 3)
        return std::nullopt;
    return hole;
}

std::optional<Point> parsePoint(std::string_view text) {
    if (text.empty() || text.front() != '@') {
        if (const auto hole = parseHole(text))
            return Point{*hole, {}};
        return std::nullopt;
    }
    text.remove_prefix(1);
    const auto allowed = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '_' || c == '-'; };
    if (text.empty() || text.size() > 16 || !std::ranges::all_of(text, allowed))
        return std::nullopt;
    return Point{Hole{}, std::string{text}};
}

bool BoardShape::hasRails(char side) const noexcept {
    return rails == "both" || (rails == "top" && side == 'T') || (rails == "bottom" && side == 'B');
}

bool BoardShape::contains(const Hole& hole) const noexcept {
    if (hole.column == 0 || hole.column > columns)
        return false;
    return !hole.isRail() || hasRails(hole.row);
}

BoardShape boardShape(const Json& board) {
    BoardShape shape;
    shape.layout    = board.value("layout", std::string{"full"});
    shape.columns   = board.value("columns", 30U);
    shape.rails     = board.value("rails", shape.layout == "mini" ? std::string{"none"} : std::string{"both"});
    shape.railSplit = board.value("railSplit", false);
    return shape;
}

std::optional<Hole> resolve(const Json& circuit, std::string_view text) {
    const auto point = parsePoint(text);
    if (!point)
        return std::nullopt;
    if (!point->isBoardPoint())
        return point->hole;
    const auto& chip = circuit.at("chip");
    if (!chip.contains("board"))
        return std::nullopt;
    const auto* board = BoardLibrary::builtin().find(chip.at("board").get<std::string>());
    if (!board || board->at("mount") != "plug-in")
        return std::nullopt;
    for (const auto& described : board->at("points"))
        if (described.at("name") == point->board)
            return Hole{described.at("at").at(1).get<int>() == 0 ? 'e' : 'f', 0, chipColumn(circuit) + described.at("at").at(0).get<unsigned>()};
    return std::nullopt;
}

BoardShape boardShapeOf(const Json& circuit) {
    if (circuit.contains("board"))
        return boardShape(circuit.at("board"));
    BoardShape none;
    none.layout  = "none";
    none.columns = 0;
    none.rails   = "none";
    return none;
}

const Json* chipBoardOf(const Json& circuit) {
    if (!circuit.contains("chip") || !circuit.at("chip").contains("board"))
        return nullptr;
    return BoardLibrary::builtin().find(circuit.at("chip").at("board").get<std::string>());
}

bool hasStandaloneBoard(const Json& circuit) {
    const auto* board = chipBoardOf(circuit);
    return board && board->at("mount") == "standalone";
}

unsigned chipColumn(const Json& circuit) {
    return circuit.at("chip").value("column", 1U);
}

std::pair<int, int> boardPosition(const Json& circuit) {
    if (circuit.at("chip").contains("at"))
        return {circuit.at("chip").at("at").at(0).get<int>(), circuit.at("chip").at("at").at(1).get<int>()};
    const auto* board = chipBoardOf(circuit);
    // No breadboard: the corner of the circuit. Else above it, one pitch clear of its top rail (at y = 0).
    return {0, circuit.contains("board") && board ? -(board->at("size").at(1).get<int>() + 1) : 0};
}

namespace {
/// Vertical position in hole pitches, as on a real board: the rails are one pitch apart and two pitches from the
/// strips, and the central channel is two pitches wide.
int holeRow(const Hole& hole) {
    if (hole.isRail())
        return hole.row == 'T' ? (hole.polarity == '-' ? 0 : 1) : (hole.polarity == '+' ? 15 : 16);
    return hole.row >= 'f' ? 3 + ('j' - hole.row) : 9 + ('e' - hole.row);
}
}  // namespace

std::optional<std::pair<double, double>> pointPosition(const Json& circuit, std::string_view text) {
    const auto point = parsePoint(text);
    if (!point)
        return std::nullopt;
    if (!point->isBoardPoint())
        return std::pair{static_cast<double>(point->hole.column), static_cast<double>(holeRow(point->hole))};
    const auto* board = chipBoardOf(circuit);
    if (!board)
        return std::nullopt;
    if (board->at("mount") == "plug-in") {
        const auto hole = resolve(circuit, text);
        return hole ? std::optional{std::pair{static_cast<double>(hole->column), static_cast<double>(holeRow(*hole))}} : std::nullopt;
    }
    const auto [x, y] = boardPosition(circuit);
    for (const auto& described : board->at("points"))
        if (described.at("name") == point->board && described.contains("at"))
            return std::pair{static_cast<double>(x + described.at("at").at(0).get<int>()), static_cast<double>(y + described.at("at").at(1).get<int>())};
    return std::nullopt;
}

double distance(const Hole& a, const Hole& b) {
    const auto dx = static_cast<double>(a.column) - static_cast<double>(b.column);
    const auto dy = static_cast<double>(holeRow(a) - holeRow(b));
    return std::hypot(dx, dy);
}

std::expected<void, LoadError> validateComponent(const Json& component) {
    try {
        static const nlohmann::json_schema::json_validator validator{Json::parse(embedded::componentSchema)};
        if (auto result = checkSchema(validator, component); !result)
            return result;
        std::set<std::string> terminals;
        for (std::size_t i = 0; i < component.at("terminals").size(); ++i)
            if (!terminals.insert(component.at("terminals")[i].at("name").get<std::string>()).second)
                fail(at("/terminals", i) + "/name", "Duplicate terminal name");
        checkProperties(component);
        checkFootprint(component, terminals);
        checkModel(component, terminals);
        checkState(component);
        checkCatalog(component, terminals);
        return {};
    } catch (const LoadError& e) {
        return std::unexpected(e);
    } catch (const std::exception& e) {
        return std::unexpected(LoadError{"", e.what()});
    }
}

std::expected<void, LoadError> validateCircuit(const Json& circuit, const Library& library) {
    try {
        static const nlohmann::json_schema::json_validator validator{Json::parse(embedded::circuitSchema)};
        if (auto result = checkSchema(validator, circuit); !result)
            return result;
        const auto shape   = boardShapeOf(circuit);
        const auto columns = shape.columns;
        if (circuit.contains("board"))
            checkShape(circuit.at("board"), shape, "/board");
        bool standalone = false;
        if (circuit.at("chip").contains("board")) {
            const std::string id    = circuit.at("chip").at("board");
            const auto*       board = BoardLibrary::builtin().find(id);
            if (!board)
                fail("/chip/board", "Unknown board: " + id);
            const auto  mcus = board->at("mcu");
            const auto  mcu  = targetMcu(circuit);
            if (std::ranges::find(mcus, Json(mcu)) == mcus.end())
                fail("/chip/board", "The board " + id + " does not carry the " + mcu);
            standalone = board->at("mount") == "standalone";
            if (!standalone && circuit.at("chip").contains("column")
                && chipColumn(circuit) + board->at("size").at(0).get<unsigned>() - 1 > columns)
                fail("/chip/column", "The board " + id + " does not fit on the board from column " + std::to_string(chipColumn(circuit)));
            if (standalone && circuit.at("chip").contains("column"))
                fail("/chip/column", "The board " + id + " stands beside the breadboard: it has a place (chip.at), not a column");
            if (standalone) {
                // It lies clear of the breadboard, which spans the columns 0 to columns + 1 and the rows 0 to 16 (the rails).
                const auto [x, y] = boardPosition(circuit);
                const auto width = board->at("size").at(0).get<int>(), height = board->at("size").at(1).get<int>();
                if (circuit.contains("board") && x < static_cast<int>(columns) + 1 && x + width > 0 && y < 17 && y + height > -1)
                    fail("/chip/at", "The board " + id + " would lie on the breadboard");
            }
        }
        if (!standalone && circuit.at("chip").contains("at"))
            fail("/chip/at", "Only a standalone board has a place");
        if (!standalone && !circuit.at("chip").contains("column"))
            fail("/chip/column", "The chip is plugged in the breadboard at a column");
        if (!standalone && !circuit.contains("board"))
            fail("/board", "A circuit has a breadboard, unless its chip is on a standalone board");
        if (!standalone && chipColumn(circuit) > columns)
            fail("/chip/column", "The chip is outside the board");

        std::set<std::string> ids;
        std::set<std::string> connectors;  // The points of a standalone board that a wire is on
        std::set<Hole>        used;
        const auto            occupy = [&](const Hole& hole, const Json& text, const std::string& path) {
            if (!used.insert(hole).second)
                fail(path, "Hole already used: " + text.get<std::string>());
        };
        for (std::size_t i = 0; i < circuit.at("components").size(); ++i) {
            const auto& component = circuit.at("components")[i];
            const auto  path      = at("/components", i);
            if (!ids.insert(component.at("id").get<std::string>()).second)
                fail(path + "/id", "Duplicate component id: " + component.at("id").get<std::string>());
            const std::string type        = component.at("type");
            const auto*       description = library.find(type);
            if (!description)
                fail(path + "/type", "Unknown component type: " + type);
            const auto                  terminals = terminalNames(*description);
            std::map<std::string, Hole> holes;
            for (const auto& [terminal, hole] : component.at("at").items()) {
                const auto holePath = child(path + "/at", terminal);
                if (!terminals.contains(terminal))
                    fail(holePath, "Unknown terminal: " + terminal);
                holes.emplace(terminal, holeAt(hole, holePath, shape, circuit));
            }
            for (const auto& terminal : terminals)
                if (!holes.contains(terminal))
                    fail(path + "/at", "Missing terminal: " + terminal);
            const auto rotation = component.value("rotation", 0);
            if (rotation != 0 && description->at("footprint").at("kind") != "fixed")
                fail(path + "/rotation", "Only a part with a fixed footprint turns; a dipole is turned by its holes");
            if (rotation != 0 && !description->at("footprint").value("rotatable", true))
                fail(path + "/rotation", "A " + type + " does not turn: it stays in its row");
            checkPlacement(*description, holes, path + "/at", rotation);
            for (const auto& [terminal, hole] : holes)
                occupy(hole, component.at("at").at(terminal), child(path + "/at", terminal));
            checkValues(*description, component, path);
        }
        for (std::size_t i = 0; i < circuit.at("wires").size(); ++i) {
            const auto& wire = circuit.at("wires")[i];
            const auto  path = at("/wires", i);
            // Components and wires share one set of identifiers (ADR 0013, decision 4).
            if (wire.contains("id") && !ids.insert(wire.at("id").get<std::string>()).second)
                fail(path + "/id", "Duplicate id: " + wire.at("id").get<std::string>());
            bool onBoard = false;
            for (const auto* end : {"from", "to"}) {
                const auto text  = wire.at(end).get<std::string>();
                const auto where = path + "/" + end;
                if (standalone && text.starts_with('@')) {
                    // A point of a standalone board is a female connector: one wire only, and no part.
                    const auto name = text.substr(1);
                    const auto& points = chipBoardOf(circuit)->at("points");
                    const auto  found  = std::ranges::find_if(points, [&](const Json& candidate) { return candidate.at("name") == name; });
                    if (found == points.end())
                        fail(where, "Unknown point of the board of the chip: " + text);
                    if (found->value("internal", false))
                        fail(where, "The point " + text + " is inside the board: no connector to wire");
                    if (!connectors.insert(name).second)
                        fail(where, "The point " + text + " takes one wire, like the female connector it is: it is already wired");
                    onBoard = true;
                } else {
                    occupy(holeAt(wire.at(end), where, shape, circuit), wire.at(end), where);
                }
            }
            if (const auto* type = library.find("wire")) {
                if (onBoard) {
                    const auto from = *pointPosition(circuit, wire.at("from").get<std::string>());
                    const auto to   = *pointPosition(circuit, wire.at("to").get<std::string>());
                    const auto length = std::hypot(from.first - to.first, from.second - to.second);
                    if (length > maximumBoardWire + 1e-9)
                        fail(path, std::format("The ends are {:.1f} holes apart, longer than the {:g} holes of a wire to a board", length, maximumBoardWire));
                } else {
                    checkLength(type->at("footprint"), holeAt(wire.at("from"), path + "/from", shape, circuit), holeAt(wire.at("to"), path + "/to", shape, circuit), path);
                }
            }
        }
        return {};
    } catch (const LoadError& e) {
        return std::unexpected(e);
    } catch (const std::exception& e) {
        return std::unexpected(LoadError{"", e.what()});
    }
}

const Library& Library::builtin() {
    static const Library library = [] {
        Library result;
        for (const auto text : embedded::components)
            if (auto added = result.add(Json::parse(text)); !added)
                throw std::logic_error("Invalid built-in component at " + added.error().path + ": " + added.error().message);
        for (const auto& [type, script] : embedded::renderers)
            result.setRenderer(type, std::string{script});
        return result;
    }();
    return library;
}

std::expected<void, LoadError> Library::add(Json component) {
    if (auto result = validateComponent(component); !result)
        return result;
    std::string type = component.at("type");
    if (components.contains(type))
        return std::unexpected(LoadError{"/type", "Component type already defined: " + type});
    components.emplace(std::move(type), std::move(component));
    return {};
}

std::expected<void, LoadError> Library::addFile(const std::filesystem::path& path) {
    auto component = readFile(path, "component description");
    if (!component)
        return std::unexpected(component.error());
    return add(std::move(*component));
}

const Json* Library::find(std::string_view type) const noexcept {
    const auto found = components.find(type);
    return found == components.end() ? nullptr : &found->second;
}

std::string_view Library::renderer(std::string_view type) const noexcept {
    const auto found = renderers.find(type);
    return found == renderers.end() ? std::string_view{} : std::string_view{found->second};
}

void Library::setRenderer(std::string_view type, std::string script) {
    renderers.insert_or_assign(std::string{type}, std::move(script));
}

std::vector<std::string> Library::types() const {
    std::vector<std::string> names;
    for (const auto& [type, description] : components)
        names.push_back(type);
    return names;
}

Json Library::catalog() const {
    const auto& order = categories().paths;
    struct Entry {
        std::size_t rank;  // Of its category in the catalog, the size of the catalog when uncategorized
        std::string name;
        Json        description;
    };
    std::vector<Entry> entries;
    for (const auto& [type, component] : components) {
        auto catalogEntry = component.contains("catalog") ? component.at("catalog") : Json{{"category", uncategorized}};
        const auto rank   = static_cast<std::size_t>(std::ranges::find(order, catalogEntry.at("category").get<std::string>()) - order.begin());
        std::string name  = component.at("name");
        entries.push_back({rank, name,
                           Json{{"type", type},
                                {"name", name},
                                {"description", component.value("description", "")},
                                {"catalog", std::move(catalogEntry)},
                                {"terminals", component.at("terminals")},
                                {"properties", component.at("properties")},
                                {"footprint", component.at("footprint")},
                                {"state", component.contains("state") ? component.at("state") : Json::object()}}});
    }
    std::ranges::sort(entries, [](const Entry& a, const Entry& b) { return std::tie(a.rank, a.name) < std::tie(b.rank, b.name); });
    auto listed = categories().document.at("categories");
    auto sorted = Json::array();
    for (auto& entry : entries)
        sorted.push_back(std::move(entry.description));
    if (!entries.empty() && entries.back().rank == order.size())
        listed.push_back({
            {"id", uncategorized},
            {"label", "Uncategorized"},
            {"description", "Types whose component.json has no catalog entry."}
        });
    return {
        {"categories", std::move(listed)},
        {"types", std::move(sorted)}
    };
}

std::string targetMcu(const Json& circuit) {
    return circuit.at("chip").value("mcu", std::string{mcu::defaultName});
}

double chipSupplyVoltage(const Json& circuit) {
    try {
        return mcu::builtinDescription(targetMcu(circuit)).value("supplyVoltage", 5.0);
    } catch (const std::exception&) {
        return 5.0;
    }
}

std::expected<Json, LoadError> parseDescription(std::string_view text, const Library& library) {
    try {
        auto circuit = Json::parse(text);
        if (auto result = validateCircuit(circuit, library); !result)
            return std::unexpected(result.error());
        identifyWires(circuit);
        return circuit;
    } catch (const std::exception& e) {
        return std::unexpected(LoadError{"", e.what()});
    }
}

std::expected<Json, LoadError> loadDescription(const std::filesystem::path& path, const Library& library) {
    auto circuit = readFile(path, "circuit description");
    if (!circuit)
        return circuit;
    if (auto result = validateCircuit(*circuit, library); !result)
        return std::unexpected(result.error());
    identifyWires(*circuit);
    return circuit;
}

void identifyWires(Json& circuit) {
    if (!circuit.is_object() || !circuit.contains("wires") || !circuit.at("wires").is_array())
        return;
    std::set<std::string> taken;
    const auto            reserve = [&](const Json& entries) {
        for (const auto& entry : entries)
            if (entry.is_object() && entry.contains("id") && entry.at("id").is_string())
                taken.insert(entry.at("id").get<std::string>());
    };
    if (circuit.contains("components") && circuit.at("components").is_array())
        reserve(circuit.at("components"));
    auto& wires = circuit.at("wires");
    reserve(wires);
    auto next = wires.size() + 1;  // A wire whose rank is taken goes past every rank, not to shift the wires after it.
    for (std::size_t i = 0; i < wires.size(); ++i) {
        auto& wire = wires[i];
        if (!wire.is_object() || wire.contains("id"))
            continue;
        auto name = "wire-" + std::to_string(i + 1);
        if (taken.contains(name)) {
            while (taken.contains("wire-" + std::to_string(next)))
                ++next;
            name = "wire-" + std::to_string(next);
        }
        taken.insert(name);
        wire["id"] = std::move(name);
    }
}

namespace {
/// Thrown by the operations, caught by apply().
struct EditFailure {
    EditError error;
};

[[noreturn]] void refuse(EditError::Kind kind, std::string path, std::string message) {
    throw EditFailure{
        {kind, {std::move(path), std::move(message)}}
    };
}

std::set<std::string> takenIds(const Json& circuit) {
    std::set<std::string> taken;
    for (const auto* list : {"components", "wires"})
        for (const auto& entry : circuit.at(list))
            if (entry.contains("id"))
                taken.insert(entry.at("id").get<std::string>());
    return taken;
}

/// `<prefix><n>` with the smallest n from 1 that no component or wire uses.
std::string freeId(const Json& circuit, const std::string& prefix) {
    const auto taken = takenIds(circuit);
    for (std::size_t n = 1;; ++n)
        if (auto id = prefix + std::to_string(n); !taken.contains(id))
            return id;
}

Json* findIn(Json& list, const std::string& id) {
    for (auto& entry : list)
        if (entry.contains("id") && entry.at("id") == id)
            return &entry;
    return nullptr;
}

/// What the operations of one apply() share.
struct EditContext {
    const Library&           library;
    std::vector<std::string> created;           ///< The ids given to what was added, in order.
    std::map<std::string, std::string> renamed;  ///< Id before apply() -> id now, for the parts renamed.
    std::set<std::string>              added;    ///< The ids now of the parts this apply() added: they were not before.
    bool                     chipMoved = false;  ///< A setChip: the legs are checked on the final circuit.
};

/// What an operation does to the circuit, without validating it: apply() validates the final state.
using Operation = void (*)(Json& circuit, const Json& operation, const std::string& path, EditContext& context);

void addComponent(Json& circuit, const Json& operation, const std::string& path, EditContext& context) {
    const std::string type = operation.at("type");
    if (!context.library.find(type))
        refuse(EditError::Kind::UnknownType, path + "/type", "Unknown component type: " + type);
    auto id        = operation.contains("id") ? operation.at("id").get<std::string>() : freeId(circuit, type + "-");
    Json component = {
        {"id",   id                },
        {"type", type              },
        {"at",   operation.at("at")}
    };
    for (const auto* optional : {"properties", "view", "rotation"})
        if (operation.contains(optional))
            component[optional] = operation.at(optional);
    if (component.value("rotation", 0) == 0)
        component.erase("rotation");
    circuit.at("components").push_back(std::move(component));
    context.added.insert(id);
    context.created.push_back(std::move(id));
}

void removeParts(Json& circuit, const Json& operation, const std::string& path, EditContext& context) {
    std::set<std::string> ids;
    const auto&           listed = operation.at("ids");
    for (std::size_t k = 0; k < listed.size(); ++k) {
        const std::string id = listed[k];
        if (!findIn(circuit.at("components"), id) && !findIn(circuit.at("wires"), id))
            refuse(EditError::Kind::UnknownComponent, at(path + "/ids", k), "Unknown component: " + id);
        ids.insert(id);
    }
    // A part renamed then removed is gone: a part added later under its id is another one.
    std::erase_if(context.renamed, [&](const auto& pair) { return ids.contains(pair.second); });
    std::erase_if(context.added, [&](const auto& removed) { return ids.contains(removed); });
    for (const auto* list : {"components", "wires"}) {
        auto& entries = circuit.at(list);
        Json  kept    = Json::array();
        for (auto& entry : entries)
            if (!ids.contains(entry.at("id").get<std::string>()))
                kept.push_back(std::move(entry));
        entries = std::move(kept);
    }
}

void moveTerminals(Json& circuit, const Json& operation, const std::string& path, EditContext&) {
    const std::string id     = operation.at("id");
    Json*             placed = nullptr;
    bool              wire   = false;
    if (auto* component = findIn(circuit.at("components"), id))
        placed = &component->at("at");
    else if ((placed = findIn(circuit.at("wires"), id)))
        wire = true;
    if (!placed)
        refuse(EditError::Kind::UnknownComponent, path + "/id", "Unknown component: " + id);
    for (const auto& [terminal, hole] : operation.at("holes").items()) {
        const bool known = wire ? terminal == "from" || terminal == "to" : placed->contains(terminal);
        if (!known)
            refuse(EditError::Kind::Invalid, child(path + "/holes", terminal), "Unknown terminal: " + terminal);
        (*placed)[terminal] = hole;
    }
}

/// The rows of the board from top to bottom, power rails included: a quarter turn counts rows as it counts columns.
constexpr std::array<std::string_view, 14> boardRows{"T-", "T+", "j", "i", "h", "g", "f", "e", "d", "c", "b", "a", "B+", "B-"};

int rowPosition(const Hole& hole) {
    const std::string name = hole.isRail() ? std::string{hole.row, hole.polarity} : std::string{hole.row};
    return static_cast<int>(std::ranges::find(boardRows, name) - boardRows.begin());
}

void rotateParts(Json& circuit, const Json& operation, const std::string& path, EditContext& context) {
    const auto quarterTurns = operation.at("quarterTurns").get<int>();
    const auto& ids         = operation.at("ids");
    // Each part, with its terminals in the order of its type (a dipole turns around its first one).
    struct Part {
        Json*                                   entry;
        const Json*                             description;  // Null for a wire
        std::vector<std::pair<std::string, Hole>> terminals;
        std::string                             path;
    };
    std::vector<Part> parts;
    for (std::size_t k = 0; k < ids.size(); ++k) {
        const std::string id = ids[k];
        Part              part{nullptr, nullptr, {}, at(path + "/ids", k)};
        if ((part.entry = findIn(circuit.at("components"), id))) {
            part.description = context.library.find(part.entry->at("type").get<std::string>());
            for (const auto& terminal : part.description->at("terminals"))
                if (const auto name = terminal.at("name").get<std::string>(); part.entry->at("at").contains(name))
                    if (const auto hole = parseHole(part.entry->at("at").at(name).get<std::string>()))
                        part.terminals.emplace_back(name, *hole);
        } else if ((part.entry = findIn(circuit.at("wires"), id))) {
            for (const auto* end : {"from", "to"})
                if (const auto hole = parseHole(part.entry->at(end).get<std::string>()))
                    part.terminals.emplace_back(end, *hole);
        } else {
            refuse(EditError::Kind::UnknownComponent, part.path, "Unknown component: " + id);
        }
        if (part.description) {
            const auto&       footprint = part.description->at("footprint");
            const std::string name      = part.description->at("name");
            if (footprint.at("kind") == "span" && quarterTurns % 2 != 0)
                refuse(EditError::Kind::Invalid, part.path, "A " + name + " stays in its row: it turns by half turns only");
            if (footprint.at("kind") == "fixed" && !footprint.value("rotatable", true))
                refuse(EditError::Kind::Invalid, part.path, "A " + name + " does not turn: it stays in its row");
        }
        parts.push_back(std::move(part));
    }
    // The pivot: the first terminal of a single part, the centre of a group rounded to a hole.
    int pivotColumn = 0, pivotRow = 0;
    if (parts.size() == 1 && !parts.front().terminals.empty()) {
        pivotColumn = static_cast<int>(parts.front().terminals.front().second.column);
        pivotRow    = rowPosition(parts.front().terminals.front().second);
    } else {
        double columns = 0, rows = 0, count = 0;
        for (const auto& part : parts)
            for (const auto& [name, hole] : part.terminals) {
                columns += hole.column;
                rows += rowPosition(hole);
                ++count;
            }
        pivotColumn = static_cast<int>(std::lround(columns / std::max(count, 1.0)));
        pivotRow    = static_cast<int>(std::lround(rows / std::max(count, 1.0)));
    }
    const auto boardColumns = static_cast<int>(boardShapeOf(circuit).columns);
    for (auto& part : parts) {
        for (const auto& [name, hole] : part.terminals) {
            const auto [dx, dy] = turned(static_cast<int>(hole.column) - pivotColumn, rowPosition(hole) - pivotRow, quarterTurns);
            const auto column   = pivotColumn + dx;
            const auto row      = pivotRow + dy;
            if (column < 1 || column > boardColumns || row < 0 || row >= static_cast<int>(boardRows.size()))
                refuse(EditError::Kind::Invalid, part.path, "Turning " + part.entry->at("id").get<std::string>() + " would take " + name + " off the board");
            const auto spec = std::string{boardRows[static_cast<std::size_t>(row)]} + std::to_string(column);
            if (part.description)
                part.entry->at("at")[name] = spec;
            else
                (*part.entry)[name] = spec;
        }
        if (part.description && part.description->at("footprint").at("kind") == "fixed") {
            const auto rotation = ((part.entry->value("rotation", 0) + 90 * quarterTurns) % 360 + 360) % 360;
            if (rotation == 0)
                part.entry->erase("rotation");
            else
                (*part.entry)["rotation"] = rotation;
        }
    }
}

void setProperty(Json& circuit, const Json& operation, const std::string& path, EditContext& context) {
    const std::string id    = operation.at("id");
    const std::string name  = operation.at("name");
    const auto&       value = operation.at("value");
    if (auto* component = findIn(circuit.at("components"), id)) {
        const auto* description = context.library.find(component->at("type").get<std::string>());
        if (!description || !description->at("properties").contains(name))
            refuse(EditError::Kind::Invalid, path + "/name", "Unknown property: " + name);
        (*component)["properties"][name] = value;
        return;
    }
    auto* wire = findIn(circuit.at("wires"), id);
    if (!wire)
        refuse(EditError::Kind::UnknownComponent, path + "/id", "Unknown component: " + id);
    if (name != "color")
        refuse(EditError::Kind::Invalid, path + "/name", "A wire has only the property 'color'");
    if (!value.is_string() || value.get<std::string>().empty())
        refuse(EditError::Kind::Invalid, path + "/value", "The color of a wire is a name such as \"red\"");
    (*wire)["color"] = value;
}

void addWire(Json& circuit, const Json& operation, const std::string&, EditContext& context) {
    auto id   = operation.contains("id") ? operation.at("id").get<std::string>() : freeId(circuit, "wire-");
    Json wire = {
        {"id",   id                  },
        {"from", operation.at("from")},
        {"to",   operation.at("to")  }
    };
    for (const auto* optional : {"color", "view"})
        if (operation.contains(optional))
            wire[optional] = operation.at(optional);
    circuit.at("wires").push_back(std::move(wire));
    context.added.insert(id);
    context.created.push_back(std::move(id));
}

void setView(Json& circuit, const Json& operation, const std::string& path, EditContext&) {
    const std::string id    = operation.at("id");
    Json*             entry = findIn(circuit.at("components"), id);
    if (!entry)
        entry = findIn(circuit.at("wires"), id);
    if (!entry)
        refuse(EditError::Kind::UnknownComponent, path + "/id", "Unknown component: " + id);
    auto& view = (*entry)["view"];
    if (!view.is_object())
        view = Json::object();
    for (const auto& [key, value] : operation.at("view").items())
        if (value.is_null())
            view.erase(key);
        else
            view[key] = value;
    if (view.empty())
        entry->erase("view");
}

/// Changes the id of a component or a wire. Nothing else in a circuit refers to an id (the terminals name holes), so
/// nothing else changes; the bench scenarios and the agent, which name components by id, must use the new one.
void renamePart(Json& circuit, const Json& operation, const std::string& path, EditContext& context) {
    const std::string id = operation.at("id");
    const std::string to = operation.at("to");
    Json*             entry = findIn(circuit.at("components"), id);
    if (!entry)
        entry = findIn(circuit.at("wires"), id);
    if (!entry)
        refuse(EditError::Kind::UnknownComponent, path + "/id", "Unknown component: " + id);
    if (to != id && takenIds(circuit).contains(to))
        refuse(EditError::Kind::Invalid, path + "/to", "The id " + to + " is taken");
    (*entry)["id"] = to;
    if (context.added.erase(id)) {  // A part added by this batch: it has no settings from before to keep
        context.added.insert(to);
        std::ranges::replace(context.created, id, to);  // The id it is created under is its last one
        return;
    }
    auto origin = std::ranges::find_if(context.renamed, [&](const auto& pair) { return pair.second == id; });
    const auto first = origin == context.renamed.end() ? id : origin->first;
    if (origin != context.renamed.end())
        context.renamed.erase(origin);
    if (first != to)
        context.renamed.emplace(first, to);
}

void setChip(Json& circuit, const Json& operation, const std::string&, EditContext& context) {
    if (operation.contains("column"))
        circuit.at("chip")["column"] = operation.at("column");
    if (operation.contains("at"))
        circuit.at("chip")["at"] = operation.at("at");
    if (operation.contains("board")) {
        if (operation.at("board").is_null())
            circuit.at("chip").erase("board");
        else
            circuit.at("chip")["board"] = operation.at("board");
        // A board of the other kind has the other placement: the column of a plug-in board, the place of a standalone one.
        if (!operation.contains("column") && hasStandaloneBoard(circuit))
            circuit.at("chip").erase("column");
        if (!operation.contains("at") && !hasStandaloneBoard(circuit))
            circuit.at("chip").erase("at");
        // Leaving a board of its own for the breadboard: the chip is plugged from the first column unless the operation says where.
        if (!operation.contains("column") && !hasStandaloneBoard(circuit) && !circuit.at("chip").contains("column"))
            circuit.at("chip")["column"] = 1;
    }
    context.chipMoved = true;
}

/// Changes the format or the length of the breadboard. Every part and wire with a point that the new board does not have
/// is named in the refusal, not only the first one.
void setBoard(Json& circuit, const Json& operation, const std::string&, EditContext& context) {
    context.chipMoved = true;  // A board that shrinks under the chip is refused as a chip that slides off it
    Json board = operation.at("board");
    board["type"] = "breadboard";
    const auto shape = boardShape(board);
    try {
        checkShape(board, shape, "/board");
    } catch (const LoadError& e) {
        refuse(EditError::Kind::Invalid, e.path, e.message);
    }
    std::vector<std::string> misfits;
    const auto               fits = [&](const Json& text) {
        const auto hole = resolve(circuit, text.get<std::string>());
        return !hole || shape.contains(*hole);  // An unknown point is the business of the validation that follows
    };
    for (const auto& component : circuit.at("components"))
        for (const auto& [terminal, text] : component.at("at").items())
            if (!fits(text)) {
                misfits.push_back(component.at("id"));
                break;
            }
    for (const auto& wire : circuit.at("wires"))
        if (!fits(wire.at("from")) || !fits(wire.at("to")))
            misfits.push_back(wire.at("id"));
    if (!misfits.empty()) {
        std::string list;
        for (const auto& id : misfits)
            list += (list.empty() ? "" : ", ") + id;
        refuse(EditError::Kind::Invalid, "/board",
               std::format("{} {} not fit: {}", misfits.size(), misfits.size() == 1 ? "part does" : "parts do", list));
    }
    circuit["board"] = std::move(board);
}

/// Changes the name of the circuit (#126): what the interface shows, and the name a saved file is given first.
void setName(Json& circuit, const Json& operation, const std::string&, EditContext&) {
    circuit["name"] = operation.at("name");
}

/// After a setChip, for a chip of the catalog: see checkChipPlacement. A chip described by the user is checked by the bridge,
/// which knows its package.
void checkChipLegs(const Json& circuit) {
    std::size_t count = 0;
    try {
        count = mcu::builtinDescription(targetMcu(circuit)).at("package").at("pins").size();
    } catch (const std::exception&) {
        return;
    }
    if (auto placed = checkChipPlacement(circuit, count); !placed)
        refuse(EditError::Kind::Invalid, placed.error().path, placed.error().message);
}

void edit(Json& circuit, const Json& operation, const std::string& path, EditContext& context);

void applyBatch(Json& circuit, const Json& operation, const std::string& path, EditContext& context) {
    const auto& operations = operation.at("operations");
    for (std::size_t i = 0; i < operations.size(); ++i)
        edit(circuit, operations[i], at(path + "/operations", i), context);
}

/// The operations by name. setBoard (ADR 0013) comes with its story: an entry here and a
/// definition in schemas/circuit-operation.schema.json.
const std::map<std::string, Operation, std::less<>>& operations() {
    static const std::map<std::string, Operation, std::less<>> table{
        {"add",         addComponent },
        {"remove",      removeParts  },
        {"move",        moveTerminals},
        {"rotate",      rotateParts  },
        {"setProperty", setProperty  },
        {"setView",     setView      },
        {"rename",      renamePart   },
        {"addWire",     addWire      },
        {"setChip",     setChip      },
        {"setBoard",    setBoard     },
        {"setName",     setName      },
        {"batch",       applyBatch   }
    };
    return table;
}

void edit(Json& circuit, const Json& operation, const std::string& path, EditContext& context) {
    operations().at(operation.at("op").get<std::string>())(circuit, operation, path, context);
}

/// Keeps the first schema error of an operation, located at the property at fault ("/holes/b", not "/holes").
struct OperationErrors : nlohmann::json_schema::error_handler {
    std::optional<LoadError> first;
    void                     error(const Json::json_pointer& pointer, const Json&, const std::string& message) override {
        if (first)
            return;
        auto path = pointer.to_string();
        for (const std::string prefix : {"required property '", "validation failed for additional property '"})
            if (message.starts_with(prefix))
                path = child(path, message.substr(prefix.size(), message.find('\'', prefix.size()) - prefix.size()));
        first = LoadError{path, message};
    }
};

/// One validator per operation, from its definition in schemas/circuit-operation.schema.json. A batch is checked here
/// for its own fields only: its operations are checked one by one, so that an error is located in the one at fault.
const nlohmann::json_schema::json_validator& validatorFor(const std::string& name) {
    static const auto validators = [] {
        const auto schema = Json::parse(embedded::operationSchema);
        std::map<std::string, nlohmann::json_schema::json_validator, std::less<>> result;
        for (const auto& [operation, run] : operations()) {
            Json definition = {
                {"definitions", schema.at("definitions")},
                {"$ref", "#/definitions/" + operation}
            };
            if (operation == "batch")
                definition["definitions"]["batch"]["properties"]["operations"]["items"] = Json::object();
            result.emplace(operation, nlohmann::json_schema::json_validator{definition});
        }
        return result;
    }();
    return validators.find(name)->second;
}

/// Refuses an unknown or malformed operation, batches included, with the JSON Pointer of the fault in it.
void checkOperation(const Json& operation, const std::string& path) {
    if (!operation.is_object())
        refuse(EditError::Kind::Invalid, path, "An operation is an object such as {\"op\": \"move\", ...}");
    if (!operation.contains("op") || !operation.at("op").is_string())
        refuse(EditError::Kind::UnknownOperation, path + "/op", "An operation names what it does in \"op\"");
    const std::string name = operation.at("op");
    if (!operations().contains(name))
        refuse(EditError::Kind::UnknownOperation, path + "/op", "Unknown operation: " + name);
    OperationErrors errors;
    validatorFor(name).validate(operation, errors);
    if (errors.first)
        refuse(EditError::Kind::Invalid, path + errors.first->path, errors.first->message);
    if (name == "batch")
        for (std::size_t i = 0; i < operation.at("operations").size(); ++i)
            checkOperation(operation.at("operations")[i], at(path + "/operations", i));
}
}  // namespace

std::expected<void, LoadError> checkChipPlacement(const Json& circuit, std::size_t pins) {
    if (hasStandaloneBoard(circuit))
        return {};  // No leg in a hole: the points of the board are not on the breadboard
    const auto first   = chipColumn(circuit);
    const auto columns = boardShapeOf(circuit).columns;
    // The holes under the chip: its two rows of legs, or the points of the board that carries it.
    std::set<Hole> legs;
    unsigned       last = first + static_cast<unsigned>(pins / 2) - 1;
    if (circuit.at("chip").contains("board")) {
        const auto* board = BoardLibrary::builtin().find(circuit.at("chip").at("board").get<std::string>());
        if (!board)
            return std::unexpected(LoadError{"/chip/board", "Unknown board: " + circuit.at("chip").at("board").get<std::string>()});
        last = first + board->at("size").at(0).get<unsigned>() - 1;
        if (board->at("mount") == "plug-in")
            for (const auto& point : board->at("points"))
                legs.insert(Hole{point.at("at").at(1).get<int>() == 0 ? 'e' : 'f', 0, first + point.at("at").at(0).get<unsigned>()});
    } else {
        for (unsigned column = first; column <= last; ++column)
            legs.insert(Hole{'e', 0, column}), legs.insert(Hole{'f', 0, column});
    }
    if (last > columns)
        return std::unexpected(LoadError{"/chip/column", std::format("A {}-pin package does not fit on the board from column {}", pins, first)});
    const auto onLeg = [&](const Json& text) {
        const auto hole = resolve(circuit, text.get<std::string>());
        return hole && legs.contains(*hole);
    };
    for (const auto& component : circuit.at("components"))
        for (const auto& [terminal, hole] : component.at("at").items())
            if (onLeg(hole))
                return std::unexpected(LoadError{"/chip/column", "A leg of the chip would go in " + hole.get<std::string>() + ", taken by " + component.at("id").get<std::string>()});
    for (const auto& wire : circuit.at("wires"))
        for (const auto* end : {"from", "to"})
            if (onLeg(wire.at(end)))
                return std::unexpected(LoadError{"/chip/column", "A leg of the chip would go in " + wire.at(end).get<std::string>() + ", taken by " + wire.value("id", std::string{"a wire"})});
    return {};
}

std::expected<Edited, EditError> apply(Json circuit, const Json& operation, const Library& library) {
    try {
        checkOperation(operation, "");
        if (!circuit.is_object() || !circuit.contains("components") || !circuit.contains("wires"))
            return std::unexpected(EditError{
                EditError::Kind::Invalid,
                {"", "There is no circuit to edit"}
            });
        identifyWires(circuit);
        EditContext context{library, {}, {}, {}};
        edit(circuit, operation, "", context);
        if (auto valid = validateCircuit(circuit, library); !valid)
            return std::unexpected(EditError{EditError::Kind::Invalid, valid.error()});
        if (context.chipMoved)
            checkChipLegs(circuit);
        return Edited{std::move(circuit), std::move(context.created), std::move(context.renamed)};
    } catch (const EditFailure& failure) {
        return std::unexpected(failure.error);
    } catch (const std::exception& e) {
        return std::unexpected(EditError{
            EditError::Kind::Invalid,
            {"", e.what()}
        });
    }
}

std::expected<Json, MoveError> move(Json circuit, std::string_view id, const Json& holes, const Library& library) {
    if (!holes.is_object() || holes.empty())
        return std::unexpected(MoveError{
            MoveError::Kind::Invalid,
            {"", "The holes are an object mapping terminals to holes"}
        });
    auto edited = apply(std::move(circuit), {{"op", "move"}, {"id", std::string(id)}, {"holes", holes}}, library);
    if (!edited) {
        const auto unknown = edited.error().kind == EditError::Kind::UnknownComponent;
        return std::unexpected(MoveError{unknown ? MoveError::Kind::UnknownComponent : MoveError::Kind::Invalid, edited.error().error});
    }
    return std::move(edited->circuit);
}

std::expected<Json, LoadError> empty(std::string_view mcu, unsigned columns, std::string_view name, std::optional<std::size_t> package, std::string_view carrier) {
    if (const auto* board = carrier.empty() ? nullptr : BoardLibrary::builtin().find(carrier); board && board->at("mount") == "standalone") {
        Json circuit = {{"formatVersion", 1},
                        {"name", name.empty() ? std::string{"Untitled circuit"} : std::string(name)},
                        {"chip", {{"mcu", std::string(mcu)}, {"board", std::string(carrier)}}},
                        {"components", Json::array()},
                        {"wires", Json::array()}};
        if (columns > 0)
            circuit["board"] = {{"type", "breadboard"}, {"columns", columns}};
        if (auto valid = validateCircuit(circuit); !valid)
            return std::unexpected(valid.error());
        return circuit;
    }
    std::size_t pins = package.value_or(0);
    if (!package) {
        try {
            pins = mcu::builtinDescription(mcu).at("package").at("pins").size();
        } catch (const std::exception&) {
            return std::unexpected(LoadError{"/chip/mcu", "Unknown MCU: " + std::string(mcu)});
        }
    }
    const auto half = static_cast<unsigned>(pins / 2);
    if (columns < half || columns > 512)
        return std::unexpected(LoadError{"/board/columns", std::format("A {}-pin package needs a board of {} to 512 columns, not {}", pins, half, columns)});
    Json circuit = {
        {"formatVersion", 1},
        {"name", name.empty() ? std::string{"Untitled circuit"} : std::string(name)},
        {"board", {{"type", "breadboard"}, {"columns", columns}}},
        {"chip", {{"mcu", std::string(mcu)}, {"column", (columns - half) / 2 + 1}}},
        {"components", Json::array()},
        {"wires", Json::array()}
    };
    if (auto valid = validateCircuit(circuit); !valid)
        return std::unexpected(valid.error());
    return circuit;
}

Json builtinDescription(std::string_view name) {
    for (const auto& [circuit, text] : embedded::circuits)
        if (circuit == name) {
            auto description = Json::parse(text);
            identifyWires(description);
            return description;
        }
    throw std::invalid_argument("Unknown built-in circuit");
}

std::vector<std::string> builtinNames() {
    std::vector<std::string> names;
    for (const auto& [circuit, text] : embedded::circuits)
        names.emplace_back(circuit);
    return names;
}


// The boards (#129) -------------------------------------------------------------------------------------------------

namespace {
const nlohmann::json_schema::json_validator& boardValidator() {
    static const nlohmann::json_schema::json_validator validator{Json::parse(embedded::boardSchema)};
    return validator;
}
}  // namespace

std::expected<void, LoadError> validateBoard(const Json& board) {
    try {
        if (auto result = checkSchema(boardValidator(), board); !result)
            return result;
        const auto mounts = board.at("mount").get<std::string>();
        const auto width  = board.at("size").at(0).get<int>(), height = board.at("size").at(1).get<int>();
        // The pins of every microcontroller that the board carries must be in its package.
        std::vector<std::set<int>> packages;
        std::vector<std::set<int>> banks;  // The I/O banks of each of them, for those whose pins say theirs
        for (std::size_t m = 0; m < board.at("mcu").size(); ++m) {
            std::set<int> numbers, groups;
            try {
                for (const auto& pin : mcu::builtinDescription(board.at("mcu")[m].get<std::string>()).at("package").at("pins")) {
                    numbers.insert(pin.at("n").get<int>());
                    if (pin.contains("bank") && pin.at("bank").is_number_integer())
                        groups.insert(pin.at("bank").get<int>());
                }
            } catch (const std::exception&) {
                fail(at("/mcu", m), "Unknown microcontroller: " + board.at("mcu")[m].get<std::string>());
            }
            packages.push_back(std::move(numbers));
            banks.push_back(std::move(groups));
        }
        // The supply the board gives a bank is that of a bank every chip it carries has.
        if (board.contains("banks"))
            for (const auto& [bank, volts] : board.at("banks").items())
                for (std::size_t m = 0; m < banks.size(); ++m)
                    if (!banks[m].contains(std::stoi(bank)))
                        fail(child("/banks", bank), "The " + board.at("mcu")[m].get<std::string>() + " has no I/O bank " + bank);
        std::set<std::string>            names;
        std::set<std::pair<int, int>>    places;
        std::set<int>                    pinsUsed;
        for (std::size_t i = 0; i < board.at("points").size(); ++i) {
            const auto& point = board.at("points")[i];
            const auto  path  = at("/points", i);
            if (!names.insert(point.at("name").get<std::string>()).second)
                fail(path + "/name", "Duplicate point name: " + point.at("name").get<std::string>());
            // A node of the parts soldered on the board: no connector, so no place. It is a node of its own, a pin of the
            // package that reaches no connector (the LEDs of a Tang Nano 9K) or a supply of the board (their 1.8 V).
            const bool internal = point.value("internal", false);
            if (internal) {
                if (point.contains("at") || point.contains("sameAs") || (point.contains("pin") && point.contains("net")))
                    fail(path, "An internal point has no place: it is a node of the parts soldered on the board, a pin without a connector or a supply of the board");
                if (mounts != "standalone")
                    fail(path + "/internal", "Only a standalone board has parts soldered on it");
            } else {
                if (!point.contains("at"))
                    fail(path + "/at", "A point has a place on the board");
                const auto x = point.at("at").at(0).get<int>(), y = point.at("at").at(1).get<int>();
                if (x >= width || y >= height)
                    fail(path + "/at", "The point is outside the size of the board");
                if (mounts == "plug-in" && y != 0 && y != 2)
                    fail(path + "/at", "A point of a plug-in board is on the row of the legs of the chip: y is 0 (row e) or 2 (row f)");
                if (!places.insert({x, y}).second)
                    fail(path + "/at", "Two points at the same place");
                if (static_cast<int>(point.contains("pin")) + static_cast<int>(point.contains("net")) + static_cast<int>(point.contains("sameAs")) != 1)
                    fail(path, "A point is a pin of the package, a fixed net or the same node as another point, one of the three");
            }
            if (point.contains("sameAs")) {
                const auto target = point.at("sameAs").get<std::string>();
                const auto other  = std::ranges::find_if(board.at("points"), [&](const Json& candidate) { return candidate.at("name") == target; });
                if (other == board.at("points").end() || target == point.at("name").get<std::string>() || other->contains("sameAs") || other->value("internal", false))
                    fail(path + "/sameAs", "The point " + target + " does not exist or is not a pin or a net of its own");
            }
            if (mounts == "plug-in" && (point.contains("net") || point.contains("sameAs")))
                fail(path + (point.contains("net") ? "/net" : "/sameAs"), "A point of a plug-in board is a pin of the package: a fixed net is for a board of its own");
            if (point.contains("pin")) {
                const auto pin = point.at("pin").get<int>();
                if (!pinsUsed.insert(pin).second)
                    fail(path + "/pin", "Pin " + std::to_string(pin) + " is on two points");
                for (std::size_t m = 0; m < packages.size(); ++m)
                    if (!packages[m].contains(pin))
                        fail(path + "/pin", "Pin " + std::to_string(pin) + " is not in the package of the " + board.at("mcu")[m].get<std::string>());
            }
        }
        // The parts soldered on the board: known types, terminals on points of the board.
        if (board.contains("components")) {
            if (mounts != "standalone")
                fail("/components", "Only a standalone board has parts soldered on it");
            for (std::size_t i = 0; i < board.at("components").size(); ++i) {
                const auto& part = board.at("components")[i];
                const auto  path = at("/components", i);
                if (!part.is_object() || !part.contains("id") || !part.contains("type") || !part.contains("at") || !part.at("at").is_object())
                    fail(path, "A part has an id, a type and its terminals in `at`");
                if (!Library::builtin().find(part.at("type").get<std::string>()))
                    fail(path + "/type", "Unknown component type: " + part.at("type").get<std::string>());
                for (const auto& [terminal, text] : part.at("at").items()) {
                    const auto point = text.is_string() ? parsePoint(text.get<std::string>()) : std::nullopt;
                    if (!point || !point->isBoardPoint()
                        || std::ranges::none_of(board.at("points"), [&](const Json& candidate) { return candidate.at("name") == point->board; }))
                        fail(child(path + "/at", terminal), "A terminal is on a point of the board: @name");
                }
            }
        }
        return {};
    } catch (const LoadError& e) {
        return std::unexpected(e);
    } catch (const std::exception& e) {
        return std::unexpected(LoadError{"", e.what()});
    }
}

const BoardLibrary& BoardLibrary::builtin() {
    static const BoardLibrary library = [] {
        BoardLibrary result;
        for (const auto text : embedded::boards)
            if (auto added = result.add(Json::parse(text)); !added)
                throw std::logic_error("Invalid built-in board at " + added.error().path + ": " + added.error().message);
        for (const auto& [id, script] : embedded::boardRenderers)
            result.setRenderer(id, std::string{script});
        return result;
    }();
    return library;
}

std::expected<void, LoadError> BoardLibrary::add(Json board) {
    if (auto result = validateBoard(board); !result)
        return result;
    std::string id = board.at("id");
    if (boards.contains(id))
        return std::unexpected(LoadError{"/id", "Board already defined: " + id});
    boards.emplace(std::move(id), std::move(board));
    return {};
}

const Json* BoardLibrary::find(std::string_view id) const noexcept {
    const auto found = boards.find(id);
    return found == boards.end() ? nullptr : &found->second;
}

std::vector<std::string> BoardLibrary::ids() const {
    std::vector<std::string> names;
    for (const auto& [id, board] : boards)
        names.push_back(id);
    return names;
}

Json BoardLibrary::catalog(std::string_view mcu) const {
    auto listed = Json::array();
    for (const auto& [id, board] : boards) {
        if (!mcu.empty() && std::ranges::find(board.at("mcu"), Json(std::string{mcu})) == board.at("mcu").end())
            continue;
        listed.push_back({{"id", id},
                          {"name", board.at("name")},
                          {"description", board.value("description", "")},
                          {"mcu", board.at("mcu")},
                          {"mount", board.at("mount")},
                          {"size", board.at("size")},
                          {"points", board.at("points")},
                          {"catalog", board.contains("catalog") ? board.at("catalog") : Json::object()}});
    }
    return listed;
}

std::string_view BoardLibrary::renderer(std::string_view id) const noexcept {
    const auto found = renderers.find(id);
    return found == renderers.end() ? std::string_view{} : std::string_view{found->second};
}

void BoardLibrary::setRenderer(std::string_view id, std::string script) {
    renderers.insert_or_assign(std::string{id}, std::move(script));
}

}  // namespace siliconforge::circuit
