// Inputs and sensors (#132, ADR 0013): the changeover slide switch, the DIP switches, the matrix keypad, the photoresistor and
// the NTC thermistor, tested at the level of the component on a board (the elements are those of the model).

#include <siliconforge/circuit/Circuit.hpp>

#include "../support/JsonChecks.hpp"

#include <webfront/testing/Bdd.hpp>

#include <cmath>
#include <format>
#include <string>

using namespace webfront::bdd;

using namespace siliconforge;
using Json = nlohmann::json;

namespace {
std::unique_ptr<circuit::Circuit> boardWith(const Json& operations) {
    auto empty = circuit::empty("atmega328p", 60, "Batch two");
    require(empty);
    auto edited = circuit::apply(*empty, Json{{"op", "batch"}, {"operations", operations}});
    if (!edited)
        fail(edited.error().error.path, ": ", edited.error().error.message);
    auto model = circuit::Circuit::create(edited->circuit);
    if (!model)
        fail(model.error().path, ": ", model.error().message);
    return std::move(*model);
}
Json add(std::string type, Json at, std::string id = {}, Json properties = nullptr) {
    Json operation = {{"op", "add"}, {"type", std::move(type)}, {"at", std::move(at)}};
    if (!id.empty())
        operation["id"] = std::move(id);
    if (!properties.is_null())
        operation["properties"] = std::move(properties);
    return operation;
}
Json wire(std::string from, std::string to) { return Json{{"op", "addWire"}, {"from", std::move(from)}, {"to", std::move(to)}}; }
Json resistor(std::string a, std::string b, double ohms = 1000) { return add("resistor", {{"a", std::move(a)}, {"b", std::move(b)}}, {}, {{"resistance", ohms}}); }
double volts(const circuit::Circuit& model, const char* hole) { return model.voltageAt(hole).value_or(-99.0); }
}  // namespace

const Scenario aSlideSwitchJoinsTheCommonLeadToTheRightSide{"A slide switch joins its common lead to a or to b, one at a time", {"circuit", "components"}, [] {
    // The common lead on the supply; each side loaded to the ground: the side the lead is joined to is at 5 V.
    auto model = boardWith(Json::array({
        add("slide-switch", {{"a", "f30"}, {"common", "f31"}, {"b", "f32"}}, "sw"),
        wire("j31", "T+31"), resistor("h30", "h34"), resistor("h32", "h36"), wire("j34", "T-34"), wire("j36", "T-36")}));
    checkEqual(model->state("sw", "position").value_or(-1), 0.0);
    check(volts(*model, "f30") == approx(5.0).margin(1e-3));
    check(volts(*model, "f32") == approx(0.0).margin(1e-3));
    require(model->set("sw", "position", 1.0));
    check(volts(*model, "f30") == approx(0.0).margin(1e-3));
    check(volts(*model, "f32") == approx(5.0).margin(1e-3));
    require(model->set("sw", "position", 0.0));
    check(volts(*model, "f30") == approx(5.0).margin(1e-3));
}};

const Scenario theLeversOfADipSwitchAreIndependent{"Each lever of a DIP switch is independent of the others, for 2, 4 and 8 levers", {"circuit", "components"}, [] {
    for (const unsigned n : {2u, 4u, 8u}) {
        const auto note = info(std::format("dip-switch-{}", n));
        Json at = Json::object(), operations = Json::array();
        for (unsigned i = 1; i <= n; ++i) {
            at[std::format("a{}", i)] = std::format("f{}", 24 + i);
            at[std::format("b{}", i)] = std::format("e{}", 24 + i);
        }
        operations.push_back(add(std::format("dip-switch-{}", n), at, "dip"));
        for (unsigned i = 1; i <= n; ++i) {
            operations.push_back(wire(std::format("j{}", 24 + i), std::format("T+{}", 24 + i)));  // a on the supply
            operations.push_back(resistor(std::format("a{}", 24 + i), std::format("a{}", 34 + i)));  // b loaded to the ground
            operations.push_back(wire(std::format("e{}", 34 + i), std::format("B-{}", 34 + i)));
        }
        auto model = boardWith(operations);
        for (unsigned lever = 1; lever <= n; ++lever) {
            for (unsigned i = 1; i <= n; ++i)
                check(volts(*model, std::format("e{}", 24 + i).c_str()) == approx(0.0).margin(1e-3));
            require(model->set("dip", std::format("on{}", lever), 1.0));
            for (unsigned i = 1; i <= n; ++i) {
                const auto what = info(std::format("lever {} on, strip {}", lever, i));
                check(volts(*model, std::format("e{}", 24 + i).c_str()) == approx(i == lever ? 5.0 : 0.0).margin(1e-3));
            }
            require(model->set("dip", std::format("on{}", lever), 0.0));
        }
    }
}};

const Scenario aKeypadJoinsTheRightRowToTheRightColumn{"Each key of the keypad joins its row to its column and nothing else", {"circuit", "components"}, [] {
    // The columns on the supply, each row loaded to the ground: a row is at 5 V while a key of it is held.
    Json at = Json::object(), operations = Json::array();
    for (unsigned i = 1; i <= 4; ++i) {
        at[std::format("r{}", i)] = std::format("f{}", 24 + i);
        at[std::format("c{}", i)] = std::format("f{}", 28 + i);
    }
    operations.push_back(add("keypad-4x4", at, "pad"));
    for (unsigned i = 1; i <= 4; ++i) {
        operations.push_back(wire(std::format("j{}", 28 + i), std::format("T+{}", 28 + i)));
        operations.push_back(resistor(std::format("g{}", 24 + i), std::format("g{}", 34 + i)));
        operations.push_back(wire(std::format("j{}", 34 + i), std::format("T-{}", 34 + i)));
    }
    auto model = boardWith(operations);
    const std::vector<std::vector<std::string>> labels{{"key1", "key2", "key3", "keyA"}, {"key4", "key5", "key6", "keyB"}, {"key7", "key8", "key9", "keyC"}, {"keyStar", "key0", "keyHash", "keyD"}};
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 4; ++c) {
            const auto what = info(std::format("{} (row {}, column {})", labels[r][c], r + 1, c + 1));
            require(model->set("pad", labels[r][c], 1.0));
            for (unsigned row = 0; row < 4; ++row)
                check(volts(*model, std::format("g{}", 25 + row).c_str()) == approx(row == r ? 5.0 : 0.0).margin(1e-3));
            require(model->set("pad", labels[r][c], 0.0));
        }
}};

const Scenario aPhotoresistorAndAThermistorFollowTheirLaws{"A photoresistor and an NTC thermistor give the expected resistance at three points of their range, to 1 %", {"circuit", "components"}, [] {
    // Each one in a divider with 10 kΩ to the supply: the voltage tells the resistance.
    auto model = boardWith(Json::array({
        add("photoresistor", {{"a", "g30"}, {"b", "g31"}}, "ldr", {{"darkResistance", 1e6}, {"lightResistance", 1e3}}),
        add("thermistor-ntc", {{"a", "g34"}, {"b", "g35"}}, "ntc"),
        add("resistor", {{"a", "h30"}, {"b", "h32"}}, "r1", {{"resistance", 10000}}), wire("j32", "T+32"), wire("j31", "T-31"),
        add("resistor", {{"a", "h34"}, {"b", "h36"}}, "r2", {{"resistance", 10000}}), wire("j36", "T+36"), wire("j35", "T-35")}));
    const auto resistance = [&](double volts_) { return 10000.0 * volts_ / (5.0 - volts_); };
    for (const double light : {0.0, 0.5, 1.0}) {
        require(model->set("ldr", "light", light));
        const auto expected = 1e6 * std::pow(1e3 / 1e6, light);
        const auto note     = info(std::format("light {}", light));
        check(model->state("ldr", "resistance").value_or(0) == approx(expected).epsilon(0.01));
        check(resistance(volts(*model, "g30")) == approx(expected).epsilon(0.01));
    }
    for (const double celsius : {-20.0, 25.0, 85.0}) {
        require(model->set("ntc", "temperature", celsius));
        const auto expected = 10000.0 * std::exp(3950.0 * (1.0 / (celsius + 273.15) - 1.0 / 298.15));
        const auto note     = info(std::format("{} degrees", celsius));
        check(model->state("ntc", "resistance").value_or(0) == approx(expected).epsilon(0.01));
        check(resistance(volts(*model, "g34")) == approx(expected).epsilon(0.01));
    }
    check(model->state("ntc", "resistance").value_or(0) < 10000.0);  // Hot: below the nominal value
}};
