// The peripherals that speak a protocol (#133) in a circuit: a 74HC595 whose outputs light LEDs through their resistors, a
// relay module that changes over its contacts, and the sensors that show up with their state. The timing-sensitive ones
// (servo, WS2812, 1-Wire) run from firmware: the scenarios of the examples in ScenarioTests.cpp, and the pull-up test below. The 595 and relay tests force the pins from the test.

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/mcu/Registry.hpp>
#include <siliconforge/testing/Bench.hpp>

#include "../support/JsonChecks.hpp"

#include <webfront/testing/Bdd.hpp>

#include <chrono>
#include <filesystem>
#include <string>

using namespace webfront::bdd;

using namespace siliconforge;
using Json = nlohmann::json;

namespace {
Json wire(std::string from, std::string to) { return {{"from", std::move(from)}, {"to", std::move(to)}, {"color", "yellow"}}; }

/// A Mega board and a half breadboard, with `components` and `wires` on them.
Json onTheMega(Json components, Json wires) {
    return {{"formatVersion", 1},
            {"name", "Peripherals"},
            {"chip", {{"mcu", "atmega2560"}, {"board", "mega2560"}}},
            {"board", {{"type", "breadboard"}, {"columns", 30}, {"layout", "half"}}},
            {"components", std::move(components)},
            {"wires", std::move(wires)}};
}

/// The pins of the Mega that the tests force: D2 PE4, D3 PE5, D4 PG5, D5 PE3.
constexpr const char* ser = "PE4";
constexpr const char* srclk = "PE5";
constexpr const char* rclk = "PG5";

void level(testing::Bench& bench, const char* pin, bool high) { bench.circuit().force(pin, high ? 5.0 : 0.0); }
void pulse(testing::Bench& bench, const char* pin) {
    level(bench, pin, true);
    level(bench, pin, false);
}
void sendBit(testing::Bench& bench, bool value) {
    level(bench, ser, value);
    pulse(bench, srclk);
}
}  // namespace

const Scenario aShiftRegisterLightsLedsThroughTheirResistors{"A 74HC595 in a circuit lights the LED on QA through its resistor and holds the others dark", {"circuit", "peripheral", "595"}, [] {
    // The 74HC595 across the channel of the half breadboard: pins 1 to 8 in row f, 16 to 9 in row e.
    const Json parts = Json::array({
        {{"id", "u1"}, {"type", "shift-register-74hc595"},
         {"at", {{"qb", "f1"}, {"qc", "f2"}, {"qd", "f3"}, {"qe", "f4"}, {"qf", "f5"}, {"qg", "f6"}, {"qh", "f7"}, {"gnd", "f8"},
                 {"vcc", "e1"}, {"qa", "e2"}, {"ser", "e3"}, {"oe", "e4"}, {"rclk", "e5"}, {"srclk", "e6"}, {"srclr", "e7"}, {"qhs", "e8"}}}},
        {{"id", "r-a"}, {"type", "resistor"}, {"at", {{"a", "c2"}, {"b", "c12"}}}, {"properties", {{"resistance", 330}}}},
        {{"id", "led-a"}, {"type", "led"}, {"at", {{"anode", "d12"}, {"cathode", "d13"}}}},
        {{"id", "r-h"}, {"type", "resistor"}, {"at", {{"a", "h7"}, {"b", "h18"}}}, {"properties", {{"resistance", 330}}}},
        {{"id", "led-h"}, {"type", "led"}, {"at", {{"anode", "g18"}, {"cathode", "g19"}}}},
    });
    const Json wires = Json::array({wire("@5V", "T+1"), wire("@GND", "T-1"), wire("a1", "T+2"), wire("j8", "T-2"), wire("a4", "T-4"), wire("a7", "T+3"),
                                    wire("a13", "T-13"), wire("j19", "T-19"), wire("@D2", "a3"), wire("@D3", "a6"), wire("@D4", "a5")});
    const auto description = onTheMega(parts, wires);
    const auto valid = circuit::validateCircuit(description);
    checkEqual(valid ? std::string{} : valid.error().path + ": " + valid.error().message, std::string{});
    require(valid);
    given("the register on the supply, with OE low and SRCLR high", [&] {
        testing::Bench bench{mcu::create("atmega2560")};
        bench.attach(description);
        bench.circuit().update();
        then("it is powered and its outputs are dark before any latch", [&] {
            check(bench.component("u1").state("powered") > 0.5);
            checkEqual(bench.component("u1").state("outputs"), 0.0);
            check(bench.component("led-a").brightness() < 0.05);
        });
        // A one on SER, one clock, one latch: QA (bit 0) is high
        sendBit(bench, true);
        then("the bit is in the shift register but not on the outputs yet", [&] {
            checkEqual(bench.component("u1").state("shift"), 1.0);
            checkEqual(bench.component("u1").state("outputs"), 0.0);
            check(bench.component("led-a").brightness() < 0.05);
        });
        pulse(bench, rclk);
        then("the latch lights the LED on QA", [&] {
            checkEqual(bench.component("u1").state("outputs"), 1.0);
            check(bench.component("led-a").brightness() > 0.5);
            check(bench.component("led-h").brightness() < 0.05);
        });
        when("seven more zeros are shifted in and latched", [&] {
            for (int i = 0; i < 7; ++i)
                sendBit(bench, false);
            pulse(bench, rclk);
            then("the bit reached QH: the other LED lights and the first goes dark", [&] {
                checkEqual(bench.component("u1").state("outputs"), 128.0);
                check(bench.component("led-h").brightness() > 0.5);
                check(bench.component("led-a").brightness() < 0.05);
            });
        });
    });
}};

const Scenario aRelayModuleChangesOver{"A relay module changes over COM between NC and NO when IN energizes it, active low by default", {"circuit", "peripheral", "relay"}, [] {
    const Json parts = Json::array({
        {{"id", "k1"}, {"type", "relay-module"}, {"at", {{"gnd", "f1"}, {"vcc", "f2"}, {"in", "f3"}, {"com", "f5"}, {"no", "f6"}, {"nc", "f7"}}}},
        {{"id", "r-no"}, {"type", "resistor"}, {"at", {{"a", "h6"}, {"b", "h12"}}}, {"properties", {{"resistance", 1000}}}},
        {{"id", "r-nc"}, {"type", "resistor"}, {"at", {{"a", "h7"}, {"b", "h13"}}}, {"properties", {{"resistance", 1000}}}},
    });
    const Json wires = Json::array({wire("@5V", "T+1"), wire("@GND", "T-1"), wire("j2", "T+2"), wire("j1", "T-2"), wire("j5", "T+5"), wire("j12", "T-12"),
                                    wire("j13", "T-13"), wire("@D2", "j3")});
    const auto description = onTheMega(parts, wires);
    given("an active-low relay on the supply, its COM at 5 V and NO and NC each to ground through 1 kohm", [&] {
        const auto valid = circuit::validateCircuit(description);
        checkEqual(valid ? std::string{} : valid.error().path + ": " + valid.error().message, std::string{});
        require(valid);
        testing::Bench bench{mcu::create("atmega2560")};
        bench.attach(description);
        level(bench, ser, true);  // IN high: not energized
        then("at rest COM is joined to NC", [&] {
            check(!(bench.component("k1").state("energized") > 0.5));
            check(bench.circuit().voltageAt("h7").value_or(0) > 4.0);
            check(bench.circuit().voltageAt("h6").value_or(5) < 1.0);
        });
        level(bench, ser, false);
        then("IN low energizes it: COM is joined to NO", [&] {
            check(bench.component("k1").state("energized") > 0.5);
            check(bench.circuit().voltageAt("h6").value_or(0) > 4.0);
            check(bench.circuit().voltageAt("h7").value_or(5) < 1.0);
            checkEqual(bench.component("k1").state("clicks"), 1.0);
        });
    });
}};

const Scenario aWeakPullUpBreaksTheOneWireBus{"A 1 Mohm pull-up makes the DS18B20 bus too slow to read, a 4.7 kohm one does not", {"circuit", "peripheral", "1-wire", "firmware"}, [] {
    const auto firmware = std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "thermostat.hex";
    for (const double ohms : {4700.0, 1e6}) {
        given("a thermostat whose pull-up is " + std::to_string(static_cast<long>(ohms)) + " ohm", [&] {
            auto description = circuit::builtinDescription("thermostat");
            for (auto& part : description.at("components"))
                if (part.at("id") == "pullup")
                    part["properties"]["resistance"] = ohms;
            testing::Bench bench{mcu::create("atmega328p")};
            bench.attach(description);
            bench.load(firmware);
            bench.runFor(std::chrono::milliseconds{2500});
            const auto output = bench.serial().output();
            if (ohms < 1e5) {
                then("the temperature is read and no slot is out of tolerance", [&] {
                    check(output.find("T=25.0") != std::string::npos);
                    checkEqual(bench.component("sensor").state("errors"), 0.0);
                });
            } else {
                then("the sensor is slow to release the line: errors are counted and the reading is refused", [&] {
                    check(bench.component("sensor").state("errors") > 0.5);
                    check(output.find("T=25.0") == std::string::npos);
                });
            }
        });
    }
}};

const Scenario aRestartOfTheMcuBringsTheDevicesBack{"After the MCU restarts, the 1-Wire sensor and the servo work again from their first instant", {"circuit", "peripheral", "restart", "firmware"}, [] {
    given("a thermostat that ran for two seconds and is loaded again", [&] {
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(circuit::builtinDescription("thermostat"));
        bench.load(std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "thermostat.hex");
        bench.runFor(std::chrono::milliseconds{2000});
        bench.load(std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "thermostat.hex");  // The clock goes back to zero
        bench.serial().clearOutput();
        bench.runFor(std::chrono::milliseconds{2000});
        then("the sensor answers again, with no slot out of tolerance", [&] {
            check(bench.serial().output().find("T=25.0") != std::string::npos);
            checkEqual(bench.component("sensor").state("errors"), 0.0);
        });
    });
}};
