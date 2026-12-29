#include "common/JsonErrors.hpp"
#include <siliconforge/arch/fpga/Netlist.hpp>

#include <algorithm>
#include <limits>

namespace siliconforge::fpga {
namespace {
using detail::child;
using detail::fail;
/// The members keep the order of the file: the ports are listed as the source declares them.
using Json = nlohmann::ordered_json;

bool allBits(std::string_view text) {
    return !text.empty() && std::ranges::all_of(text, [](char c) { return c == '0' || c == '1' || c == 'x' || c == 'z'; });
}

const Json& member(const Json& object, const std::string& path, std::string_view key) {
    const auto found = object.find(std::string{key});
    if (found == object.end())
        fail(child(path, key), "Missing: " + std::string{key});
    return *found;
}

const Json& objectAt(const Json& object, const std::string& path, std::string_view key) {
    const auto& value = member(object, path, key);
    if (!value.is_object())
        fail(child(path, key), "An object is expected");
    return value;
}

/// The members of an optional object; nothing when it is absent.
template <typename Each>
void eachMember(const Json& object, const std::string& path, std::string_view key, Each each) {
    const auto found = object.find(std::string{key});
    if (found == object.end())
        return;
    const auto at = child(path, key);
    if (!found->is_object())
        fail(at, "An object is expected");
    for (const auto& [name, value] : found->items())
        each(name, value, child(at, name));
}

/// A value of `parameters` or `attributes`. Yosys writes a number as a string of bits, and a text as it is, with a
/// space added at its end when it would otherwise read as bits; `-compat-int` writes the 32-bit numbers as numbers.
Constant constant(const Json& value, const std::string& path) {
    Constant result;
    if (value.is_number_integer()) {
        const auto number = value.is_number_unsigned() ? value.get<u64>() : static_cast<u64>(value.get<std::int64_t>());
        const auto width  = value.is_number_unsigned() && number > std::numeric_limits<u32>::max() ? 64u : 32u;
        for (auto index = width; index-- > 0;)
            result.bits.push_back(((number >> index) & 1u) != 0 ? '1' : '0');
        return result;
    }
    if (!value.is_string())
        fail(path, "A string of bits, a text or an integer is expected");
    auto text = value.get<std::string>();
    if (allBits(text)) {
        result.bits = std::move(text);
        return result;
    }
    // "0101 " is the text "0101": the space Yosys added goes.
    const auto last = text.find_last_not_of(' ');
    if (!text.empty() && text.back() == ' ' && (last == std::string::npos || allBits(std::string_view{text}.substr(0, last + 1))))
        text.pop_back();
    result.text   = std::move(text);
    result.isText = true;
    return result;
}

Constants constants(const Json& object, const std::string& path, std::string_view key) {
    Constants result;
    eachMember(object, path, key, [&](const std::string& name, const Json& value, const std::string& at) { result.emplace(name, constant(value, at)); });
    return result;
}

std::vector<Bit> bits(const Json& object, const std::string& path, std::string_view key = "bits") {
    const auto& list = member(object, path, key);
    const auto  at   = child(path, key);
    if (!list.is_array())
        fail(at, "An array of bits is expected");
    std::vector<Bit> result;
    result.reserve(list.size());
    for (std::size_t index = 0; index < list.size(); ++index) {
        const auto& bit  = list[index];
        const auto  here = child(at, std::to_string(index));
        if (bit.is_number_unsigned()) {
            const auto net = bit.get<u64>();
            // Yosys numbers the nets from 2: 0 and 1 are the constants of other formats.
            if (net < 2 || net > std::numeric_limits<u32>::max())
                fail(here, "The number of a net is 2 or more: " + std::to_string(net));
            result.push_back({Bit::Kind::Net, static_cast<u32>(net)});
        } else if (bit.is_string()) {
            const auto text = bit.get<std::string>();
            if (text == "0")
                result.push_back({Bit::Kind::Zero, 0});
            else if (text == "1")
                result.push_back({Bit::Kind::One, 0});
            else if (text == "x")
                result.push_back({Bit::Kind::Undefined, 0});
            else if (text == "z")
                result.push_back({Bit::Kind::HighImpedance, 0});
            else
                fail(here, "A constant bit is \"0\", \"1\", \"x\" or \"z\": " + text);
        } else
            fail(here, "A bit is the number of a net or a constant");
    }
    return result;
}

Direction direction(const Json& value, const std::string& path) {
    if (value.is_string()) {
        const auto text = value.get<std::string>();
        if (text == "input")
            return Direction::Input;
        if (text == "output")
            return Direction::Output;
        if (text == "inout")
            return Direction::Inout;
    }
    fail(path, "A direction is \"input\", \"output\" or \"inout\"");
}

/// A flag Yosys writes as 0 or 1; absent, it is 0.
bool flag(const Json& object, const std::string& path, std::string_view key) {
    const auto found = object.find(std::string{key});
    if (found == object.end())
        return false;
    if (!found->is_number_integer() && !found->is_boolean())
        fail(child(path, key), "0 or 1 is expected");
    return found->is_boolean() ? found->get<bool>() : found->get<std::int64_t>() != 0;
}

int integer(const Json& object, const std::string& path, std::string_view key, int otherwise) {
    const auto found = object.find(std::string{key});
    if (found == object.end())
        return otherwise;
    if (!found->is_number_integer())
        fail(child(path, key), "An integer is expected");
    return found->get<int>();
}

Port port(const std::string& name, const Json& value, const std::string& path) {
    if (!value.is_object())
        fail(path, "An object is expected");
    Port result;
    result.name      = name;
    result.direction = direction(member(value, path, "direction"), child(path, "direction"));
    result.bits      = bits(value, path);
    result.isSigned  = flag(value, path, "signed");
    result.upto      = flag(value, path, "upto");
    result.offset    = integer(value, path, "offset", 0);
    return result;
}

Cell cell(const std::string& name, const Json& value, const std::string& path) {
    if (!value.is_object())
        fail(path, "An object is expected");
    Cell result;
    result.name = name;
    if (const auto& type = member(value, path, "type"); type.is_string() && !type.get_ref<const std::string&>().empty())
        result.type = type.get<std::string>();
    else
        fail(child(path, "type"), "The type of a cell is a name");
    result.hidden     = flag(value, path, "hide_name");
    result.parameters = constants(value, path, "parameters");
    result.attributes = constants(value, path, "attributes");
    std::map<std::string, Direction> directions;
    eachMember(value, path, "port_directions",
               [&](const std::string& portName, const Json& text, const std::string& at) { directions.emplace(portName, direction(text, at)); });
    const auto& connections = objectAt(value, path, "connections");
    for (const auto& [portName, list] : connections.items()) {
        Connection connection;
        connection.port = portName;
        connection.bits = bits(connections, child(path, "connections"), portName);
        if (const auto found = directions.find(portName); found != directions.end())
            connection.direction = found->second;
        result.connections.push_back(std::move(connection));
    }
    return result;
}

Signal signal(const std::string& name, const Json& value, const std::string& path) {
    if (!value.is_object())
        fail(path, "An object is expected");
    Signal result;
    result.name       = name;
    result.hidden     = flag(value, path, "hide_name");
    result.bits       = bits(value, path);
    result.attributes = constants(value, path, "attributes");
    result.offset     = integer(value, path, "offset", 0);
    result.upto       = flag(value, path, "upto");
    return result;
}

Memory memory(const std::string& name, const Json& value, const std::string& path) {
    if (!value.is_object())
        fail(path, "An object is expected");
    Memory result;
    result.name        = name;
    result.hidden      = flag(value, path, "hide_name");
    result.attributes  = constants(value, path, "attributes");
    result.startOffset = integer(value, path, "start_offset", 0);
    const auto count   = [&](std::string_view key) {
        const auto& number = member(value, path, key);
        if (!number.is_number_unsigned() || number.get<u64>() > std::numeric_limits<u32>::max())
            fail(child(path, key), "A count is expected");
        return number.get<u32>();
    };
    result.width = count("width");
    result.size  = count("size");
    return result;
}

Module readModule(const std::string& name, const Json& value, const std::string& path) {
    if (!value.is_object())
        fail(path, "An object is expected");
    Module result;
    result.name       = name;
    result.attributes = constants(value, path, "attributes");
    eachMember(value, path, "ports", [&](const std::string& n, const Json& v, const std::string& at) { result.ports.push_back(port(n, v, at)); });
    eachMember(value, path, "cells", [&](const std::string& n, const Json& v, const std::string& at) { result.cells.push_back(cell(n, v, at)); });
    eachMember(value, path, "memories", [&](const std::string& n, const Json& v, const std::string& at) { result.memories.push_back(memory(n, v, at)); });
    eachMember(value, path, "netnames", [&](const std::string& n, const Json& v, const std::string& at) { result.signals.push_back(signal(n, v, at)); });
    return result;
}

bool truthy(const Constants& attributes, std::string_view name) {
    const auto found = attributes.find(name);
    return found != attributes.end() && !found->second.isText && found->second.bits.find('1') != std::string::npos;
}
}  // namespace

std::optional<u64> Constant::number() const noexcept {
    if (isText)
        return std::nullopt;
    u64 value = 0;
    for (std::size_t index = 0; index < bits.size(); ++index) {
        if (!bit(index))
            continue;
        if (index >= 64)
            return std::nullopt;
        value |= u64{1} << index;
    }
    return value;
}

std::optional<std::size_t> Port::position(int index) const noexcept {
    // `[7:4]` lists its bits from 4 up; `[0:3]` lists them from 3 down.
    const auto width = static_cast<long long>(bits.size());
    const auto place = upto ? offset + width - 1 - index : static_cast<long long>(index) - offset;
    return place >= 0 && place < width ? std::optional{static_cast<std::size_t>(place)} : std::nullopt;
}

const Connection* Cell::connection(std::string_view port) const noexcept {
    const auto found = std::ranges::find(connections, port, &Connection::port);
    return found == connections.end() ? nullptr : &*found;
}

std::string_view Cell::source() const noexcept {
    const auto found = attributes.find("src");
    return found == attributes.end() ? std::string_view{} : std::string_view{found->second.text};
}

const Port* Module::port(std::string_view portName) const noexcept {
    const auto found = std::ranges::find(ports, portName, &Port::name);
    return found == ports.end() ? nullptr : &*found;
}

bool Module::isBlackbox() const noexcept {
    return truthy(attributes, "blackbox");
}

bool Module::isTop() const noexcept {
    return truthy(attributes, "top");
}

const Module* Netlist::module(std::string_view name) const noexcept {
    const auto found = std::ranges::find(modules, name, &Module::name);
    return found == modules.end() ? nullptr : &*found;
}

const Module* Netlist::top() const noexcept {
    if (const auto marked = std::ranges::find_if(modules, &Module::isTop); marked != modules.end())
        return &*marked;
    const Module* only = nullptr;
    for (const auto& candidate : modules) {
        if (candidate.isBlackbox())
            continue;
        if (only)
            return nullptr;
        only = &candidate;
    }
    return only;
}

std::expected<Netlist, DescriptionError> Netlist::parse(std::string_view json) {
    try {
        const auto document = Json::parse(json);
        if (!document.is_object())
            fail("", "A netlist is a JSON object");
        Netlist result;
        if (const auto creator = document.find("creator"); creator != document.end() && creator->is_string())
            result.creator = creator->get<std::string>();
        const std::string root;  // The path of the document: a name, so that the reference below outlives no temporary
        const auto&       modules = objectAt(document, root, "modules");
        for (const auto& [name, value] : modules.items())
            result.modules.push_back(readModule(name, value, child("/modules", name)));
        if (result.modules.empty())
            fail("/modules", "The netlist has no module");
        return result;
    } catch (const DescriptionError& error) {
        return std::unexpected{error};
    } catch (const Json::exception& error) {
        return std::unexpected{DescriptionError{"", error.what()}};
    }
}

}  // namespace siliconforge::fpga
