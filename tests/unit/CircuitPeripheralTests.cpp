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

const Scenario aRelayModuleChangesOver{"A relay module changes over COM between NC and NO when IN energizes it, active low or active high", {"circuit", "peripheral", "relay"}, [] {
    const Json parts = Json::array({
        {{"id", "k1"}, {"type", "relay-module"}, {"at", {{"gnd", "f1"}, {"vcc", "f2"}, {"in", "f3"}, {"com", "f5"}, {"no", "f6"}, {"nc", "f7"}}}},
        {{"id", "r-no"}, {"type", "resistor"}, {"at", {{"a", "h6"}, {"b", "h12"}}}, {"properties", {{"resistance", 1000}}}},
        {{"id", "r-nc"}, {"type", "resistor"}, {"at", {{"a", "h7"}, {"b", "h13"}}}, {"properties", {{"resistance", 1000}}}},
    });
    const Json wires = Json::array({wire("@5V", "T+1"), wire("@GND", "T-1"), wire("j2", "T+2"), wire("j1", "T-2"), wire("j5", "T+5"), wire("j12", "T-12"),
                                    wire("j13", "T-13"), wire("@D2", "j3")});
    for (const bool activeLow : {true, false}) {
        auto description = onTheMega(parts, wires);
        description["components"][0]["properties"] = {{"activeLow", activeLow}};
        given(std::string{"an active-"} + (activeLow ? "low" : "high") + " relay on the supply, its COM at 5 V and NO and NC each to ground through 1 kohm", [&] {
            const auto valid = circuit::validateCircuit(description);
            checkEqual(valid ? std::string{} : valid.error().path + ": " + valid.error().message, std::string{});
            require(valid);
            testing::Bench bench{mcu::create("atmega2560")};
            bench.attach(description);
            level(bench, ser, activeLow);  // The level that does not energize
            then("at rest COM is joined to NC", [&] {
                check(!(bench.component("k1").state("energized") > 0.5));
                check(bench.circuit().voltageAt("h7").value_or(0) > 4.0);
                check(bench.circuit().voltageAt("h6").value_or(5) < 1.0);
            });
            level(bench, ser, !activeLow);
            then("the other level energizes it: COM is joined to NO", [&] {
                check(bench.component("k1").state("energized") > 0.5);
                check(bench.circuit().voltageAt("h6").value_or(0) > 4.0);
                check(bench.circuit().voltageAt("h7").value_or(5) < 1.0);
                checkEqual(bench.component("k1").state("clicks"), 1.0);
            });
        });
    }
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

const Scenario aRestartOfTheMcuBringsTheDevicesBack{"After the MCU restarts, the 1-Wire sensor of the thermostat works again from its first instant", {"circuit", "peripheral", "restart", "firmware"}, [] {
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

const Scenario twoShiftRegistersChainedThroughTheirCarry{"Two 74HC595 chained by QH' hold the 16 bits sent in a circuit, through the rounds of the solver", {"circuit", "peripheral", "595", "chain"}, [] {
    const auto at = [](int first) {
        return Json{{"qb", "f" + std::to_string(first)}, {"qc", "f" + std::to_string(first + 1)}, {"qd", "f" + std::to_string(first + 2)}, {"qe", "f" + std::to_string(first + 3)},
                    {"qf", "f" + std::to_string(first + 4)}, {"qg", "f" + std::to_string(first + 5)}, {"qh", "f" + std::to_string(first + 6)}, {"gnd", "f" + std::to_string(first + 7)},
                    {"vcc", "e" + std::to_string(first)}, {"qa", "e" + std::to_string(first + 1)}, {"ser", "e" + std::to_string(first + 2)}, {"oe", "e" + std::to_string(first + 3)},
                    {"rclk", "e" + std::to_string(first + 4)}, {"srclk", "e" + std::to_string(first + 5)}, {"srclr", "e" + std::to_string(first + 6)}, {"qhs", "e" + std::to_string(first + 7)}};
    };
    const Json parts = Json::array({{{"id", "u1"}, {"type", "shift-register-74hc595"}, {"at", at(1)}}, {{"id", "u2"}, {"type", "shift-register-74hc595"}, {"at", at(11)}}});
    const Json wires = Json::array({wire("@5V", "T+1"), wire("@GND", "T-1"), wire("a1", "T+2"), wire("a11", "T+12"), wire("j8", "T-8"), wire("j18", "T-18"),
                                    wire("a4", "T-4"), wire("a14", "T-14"), wire("a7", "T+7"), wire("a17", "T+17"), wire("a8", "a13"), wire("@D2", "a3"),
                                    wire("@D3", "a6"), wire("b6", "a16"), wire("@D4", "a5"), wire("b5", "a15")});
    const auto description = onTheMega(parts, wires);
    const auto valid       = circuit::validateCircuit(description);
    checkEqual(valid ? std::string{} : valid.error().path + ": " + valid.error().message, std::string{});
    require(valid);
    given("two registers on the same clocks, the carry of the first on the data of the second", [&] {
        testing::Bench bench{mcu::create("atmega2560")};
        bench.attach(description);
        // 0xA53C, most significant bit first: the first byte ends in the second register
        for (int bit = 15; bit >= 0; --bit)
            sendBit(bench, (0xA53Cu >> bit) & 1u);
        pulse(bench, rclk);
        then("the first register holds the last byte and the second the first one", [&] {
            checkEqual(bench.component("u1").state("outputs"), 0x3C * 1.0);
            checkEqual(bench.component("u2").state("outputs"), 0xA5 * 1.0);
        });
    });
}};

const Scenario twoLm75OnTheSameBusAnswerAtTheirOwnAddress{"Two LM75 on one I2C bus, one with A0 tied to VCC, answer at 0x48 and 0x49", {"circuit", "peripheral", "lm75"}, [] {
    const Json parts = Json::array({
        {{"id", "t1"}, {"type", "lm75"}, {"at", {{"vcc", "f2"}, {"gnd", "f3"}, {"sda", "f4"}, {"scl", "f5"}, {"a0", "f6"}, {"a1", "f7"}, {"a2", "f8"}}}},
        {{"id", "t2"}, {"type", "lm75"}, {"at", {{"vcc", "f12"}, {"gnd", "f13"}, {"sda", "f14"}, {"scl", "f15"}, {"a0", "f16"}, {"a1", "f17"}, {"a2", "f18"}}}},
    });
    const Json wires = Json::array({wire("@5V", "T+1"), wire("@GND", "T-1"), wire("j2", "T+2"), wire("j12", "T+12"), wire("j3", "T-3"), wire("j13", "T-13"),
                                    wire("j6", "T-6"), wire("j7", "T-7"), wire("j8", "T-8"), wire("j16", "T+16"), wire("j17", "T-17"), wire("j18", "T-18"),
                                    wire("j4", "j14"), wire("j5", "j15"), wire("@D2", "h4"), wire("@D3", "h5")});
    const auto description = onTheMega(parts, wires);
    const auto valid       = circuit::validateCircuit(description);
    checkEqual(valid ? std::string{} : valid.error().path + ": " + valid.error().message, std::string{});
    require(valid);
    given("a master that writes the address 0x49, bit by bit, and reads the acknowledge", [&] {
        testing::Bench bench{mcu::create("atmega2560")};
        bench.attach(description);
        const auto sda = [&](bool high) { level(bench, "PE4", high); };
        const auto scl = [&](bool high) { level(bench, "PE5", high); };
        sda(true);
        scl(true);
        sda(false);  // START
        scl(false);
        const unsigned byte = 0x49u << 1;  // Write
        for (int bit = 7; bit >= 0; --bit) {
            sda((byte >> bit) & 1u);
            scl(true);
            scl(false);
        }
        sda(true);  // The master lets go of SDA for the acknowledge
        scl(true);
        scl(false);
        sda(false);
        scl(true);
        sda(true);  // STOP
        then("only the sensor with A0 high answered", [&] {
            checkEqual(bench.component("t1").state("transfers"), 0.0);
            checkEqual(bench.component("t2").state("transfers"), 1.0);
            checkEqual(bench.component("t2").state("address"), 73.0);
            checkEqual(bench.component("t1").state("address"), 72.0);
        });
    });
}};
