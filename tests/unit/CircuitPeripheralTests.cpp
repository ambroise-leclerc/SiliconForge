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
            bench.load(std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "blink_mega.hex");  // The coil needs time to pass
            level(bench, ser, activeLow);  // The level that does not energize
            bench.runFor(std::chrono::milliseconds{20});
            then("at rest COM is joined to NC", [&] {
                check(!(bench.component("k1").state("energized") > 0.5));
                check(bench.circuit().voltageAt("h7").value_or(0) > 4.0);
                check(bench.circuit().voltageAt("h6").value_or(5) < 1.0);
            });
            level(bench, ser, !activeLow);
            bench.runFor(std::chrono::microseconds{500});
            then("the current of the coil rises: half a millisecond later the contacts have not moved", [&] {
                check(!(bench.component("k1").state("energized") > 0.5));
                check(bench.component("k1").state("coil.current") > 0.005);
                check(bench.component("k1").state("coil.current") < 0.75 * 5.0 / 70.0);
            });
            bench.runFor(std::chrono::milliseconds{10});
            then("IN takes about a milliampere, the coil about 70 mA from VCC through the transistor", [&] {
                const double input = (activeLow ? 5.0 - bench.circuit().voltageAt("h3").value_or(0) : bench.circuit().voltageAt("h3").value_or(0)) / 3300.0;
                check(input > 0.0008 && input < 0.002);
                check(bench.component("k1").state("coil.current") > 0.060 && bench.component("k1").state("coil.current") < 0.0715);
                checkEqual(bench.component("k1").state("transistor.region"), 2.0);
            });
            then("the other level energizes it: COM is joined to NO", [&] {
                check(bench.component("k1").state("energized") > 0.5);
                check(bench.circuit().voltageAt("h6").value_or(0) > 4.0);
                check(bench.circuit().voltageAt("h7").value_or(5) < 1.0);
                checkEqual(bench.component("k1").state("clicks"), 1.0);
            });
            level(bench, ser, activeLow);
            bench.runFor(std::chrono::microseconds{300});
            then("released, the current goes on through the flyback diode and the contacts hold for a moment", [&] {
                check(bench.component("k1").state("energized") > 0.5);
                check(bench.component("k1").state("flyback.current") > 0.01);
                check(bench.component("k1").state("transistor.vce") < 7.0);  // No spike: the diode takes the current
            });
            bench.runFor(std::chrono::milliseconds{20});
            then("then they let go", [&] {
                check(!(bench.component("k1").state("energized") > 0.5));
                checkEqual(bench.component("k1").state("clicks"), 2.0);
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

namespace {
std::string messages(testing::Bench& bench) {
    std::string all;
    for (const auto& diagnostic : circuit::diagnostics::all(bench.circuit().facts()))
        all += diagnostic.rule + ": " + diagnostic.message + "\n";
    return all;
}
const std::filesystem::path hex(const char* name) { return std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / (std::string{name} + ".hex"); }
}  // namespace

const Scenario eightLedsWithoutResistorsShowOnTheOutputs{"Eight LEDs straight on the outputs of a 74HC595 show its output resistance and its limits", {"circuit", "peripheral", "595", "diagnostics"}, [] {
    const Json u1 = {{"id", "u1"}, {"type", "shift-register-74hc595"},
                     {"at", {{"qb", "f1"}, {"qc", "f2"}, {"qd", "f3"}, {"qe", "f4"}, {"qf", "f5"}, {"qg", "f6"}, {"qh", "f7"}, {"gnd", "f8"},
                             {"vcc", "e1"}, {"qa", "e2"}, {"ser", "e3"}, {"oe", "e4"}, {"rclk", "e5"}, {"srclk", "e6"}, {"srclr", "e7"}, {"qhs", "e8"}}}};
    Json parts = Json::array({u1});
    Json wires = Json::array({wire("@5V", "T+1"), wire("@GND", "T-1"), wire("a1", "T+2"), wire("j8", "T-8"), wire("a7", "T+7"),
                              wire("@D2", "a3"), wire("@D3", "a6"), wire("@D4", "a5"), wire("@D5", "a4")});
    // A LED on each output, its cathode to the ground rail.
    const char* outputs[] = {"a2", "j1", "j2", "j3", "j4", "j5", "j6", "j7"};
    for (int i = 0; i < 8; ++i) {
        const auto column = std::to_string(12 + 2 * i), next = std::to_string(13 + 2 * i);
        parts.push_back({{"id", "led" + std::to_string(i)}, {"type", "led"}, {"at", {{"anode", "h" + column}, {"cathode", "h" + next}}}});
        wires.push_back(wire(i == 0 ? "b2" : outputs[i], "i" + column));
        wires.push_back(wire("j" + next, "T-" + next));
    }
    const auto description = onTheMega(parts, wires);
    const auto valid = circuit::validateCircuit(description);
    checkEqual(valid ? std::string{} : valid.error().path + ": " + valid.error().message, std::string{});
    require(valid);
    given("all eight outputs high", [&] {
        testing::Bench bench{mcu::create("atmega2560")};
        bench.attach(description);
        level(bench, "PE3", false);  // OE
        for (int i = 0; i < 8; ++i)
            sendBit(bench, true);
        pulse(bench, rclk);
        const double current = bench.component("u1").state("q0.outputCurrent");
        then("an output gives what its 33 ohm and the LED let through, beyond 35 mA", [&] { check(current > 0.035 && current < 0.100); });
        then("a diagnostic names it", [&] { check(messages(bench).find("of u1 carries") != std::string::npos); });
        for (int i = 0; i < 8; ++i)
            sendBit(bench, false);
        pulse(bench, rclk);
        then("a low output sinks: 28 ohm to ground", [&] {
            checkEqual(bench.component("u1").state("rq0.resistance"), 28.0);
        });
        for (int i = 0; i < 8; ++i)
            sendBit(bench, true);
        pulse(bench, rclk);
        level(bench, "PE3", true);
        then("OE high leaves the outputs in high impedance: the LEDs go dark", [&] {
            check(bench.component("led0").brightness() < 0.05);
            check(std::abs(bench.component("u1").state("q0.outputCurrent")) < 1e-6);
        });
    });
}};

const Scenario aLowOutputOfA595SinksTheCurrentOfALed{"A LED from the 5 V rail into a low output of a 74HC595 lights: the output sinks", {"circuit", "peripheral", "595"}, [] {
    const Json parts = Json::array({
        {{"id", "u1"}, {"type", "shift-register-74hc595"},
         {"at", {{"qb", "f1"}, {"qc", "f2"}, {"qd", "f3"}, {"qe", "f4"}, {"qf", "f5"}, {"qg", "f6"}, {"qh", "f7"}, {"gnd", "f8"},
                 {"vcc", "e1"}, {"qa", "e2"}, {"ser", "e3"}, {"oe", "e4"}, {"rclk", "e5"}, {"srclk", "e6"}, {"srclr", "e7"}, {"qhs", "e8"}}}},
        {{"id", "r"}, {"type", "resistor"}, {"at", {{"a", "c2"}, {"b", "c12"}}}, {"properties", {{"resistance", 330}}}},
        {{"id", "led"}, {"type", "led"}, {"at", {{"anode", "d13"}, {"cathode", "d12"}}}},
    });
    const Json wires = Json::array({wire("@5V", "T+1"), wire("@GND", "T-1"), wire("a1", "T+2"), wire("j8", "T-8"), wire("a4", "T-4"), wire("a7", "T+7"),
                                    wire("a13", "T+13"), wire("@D2", "a3"), wire("@D3", "a6"), wire("@D4", "a5")});
    given("the register latched to zero", [&] {
        testing::Bench bench{mcu::create("atmega2560")};
        bench.attach(onTheMega(parts, wires));
        pulse(bench, rclk);
        then("the LED is lit and the output takes its current", [&] {
            check(bench.component("led").brightness() > 0.3);
            check(bench.component("u1").state("q0.outputCurrent") < -0.003);
        });
    });
}};

const Scenario eightWhiteLedsDrawTheirCurrentFromTheLabSupply{"A strip of eight LEDs at full white draws its current from the bench supply", {"circuit", "peripheral", "ws2812", "firmware"}, [] {
    auto description = circuit::builtinDescription("ws2812-rainbow");
    description["board"]["columns"] = 45;
    description["components"].push_back({{"id", "psu"}, {"type", "bench-supply"}, {"at", {{"positive", "g30"}, {"negative", "g32"}}}});
    for (auto& link : description["wires"])
        if (link.at("from") == "h23")
            link = wire("h23", "h30");  // The strip takes its 5 V from the supply instead of the rail
    description["wires"].push_back(wire("h32", "T-32"));
    given("the firmware that keeps every LED white", [&] {
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(description);
        bench.set("psu", "currentLimit", 1.0);
        bench.set("psu", "enabled", 1);
        bench.load(hex("ws2812_white"));
        bench.runFor(std::chrono::milliseconds{120});
        const double expected = 8 * 0.0366;  // 12 mA a colour and 0.6 mA of static current a LED
        then("the supply delivers 293 mA within 5 %", [&] {
            checkEqual(bench.component("strip").state("pixel7"), 16777215.0);
            check(std::abs(bench.component("psu").state("outputCurrent") - expected) < 0.05 * expected);
        });
    });
}};

const Scenario theThermometerIsReadToASixteenth{"The firmware reads the DS18B20 to 0.0625 degree with its CRC, and nothing without a pull-up", {"circuit", "peripheral", "1-wire", "firmware"}, [] {
    given("a thermostat at 21.4375 degrees, then -10.125", [&] {
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(circuit::builtinDescription("thermostat"));
        bench.set("sensor", "temperature", 21.4375);
        bench.load(hex("thermostat"));
        then("both are read in full", [&] {
            check(bench.waitForSerial("T=21.4375\r\n", std::chrono::seconds{3}));
            bench.set("sensor", "temperature", -10.125);
            check(bench.waitForSerial("T=-10.1250\r\n", std::chrono::seconds{3}));
        });
    });
    given("the same without its pull-up resistor", [&] {
        auto description = circuit::builtinDescription("thermostat");
        auto& parts = description.at("components");
        for (auto it = parts.begin(); it != parts.end(); ++it)
            if (it->at("id") == "pullup") {
                parts.erase(it);
                break;
            }
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(description);
        bench.load(hex("thermostat"));
        bench.runFor(std::chrono::seconds{3});
        then("the line stays low and no temperature is read", [&] {
            check(bench.serial().output().find("T=25") == std::string::npos);
        });
    });
}};

const Scenario theFirmwareReadsTwoLm75{"The firmware reads two LM75 on one bus, each its own temperature, and nothing through 1 Mohm pull-ups", {"circuit", "peripheral", "lm75", "firmware"}, [] {
    auto two = circuit::builtinDescription("lm75-demo");
    two["board"]["columns"] = 45;
    two["components"].push_back({{"id", "t2"}, {"type", "lm75"},
                                 {"at", {{"vcc", "g33"}, {"gnd", "g34"}, {"sda", "g35"}, {"scl", "g36"}, {"a0", "g37"}, {"a1", "g38"}, {"a2", "g39"}}}});
    for (const auto& [from, to] : {std::pair{"j33", "T+33"}, std::pair{"j34", "T-34"}, std::pair{"j22", "h35"}, std::pair{"j23", "h36"},
                                   std::pair{"j37", "T+37"}, std::pair{"j38", "T-38"}, std::pair{"j39", "T-39"}})
        two["wires"].push_back(wire(from, to));
    given("two sensors at 31.5 and -10 degrees, A0 of the second tied to VCC", [&] {
        const auto valid = circuit::validateCircuit(two);
        checkEqual(valid ? std::string{} : valid.error().path + ": " + valid.error().message, std::string{});
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(two);
        bench.set("t1", "temperature", 31.5);
        bench.set("t2", "temperature", -10);
        bench.load(hex("lm75_read"));
        bench.runFor(std::chrono::milliseconds{700});
        then("each is read at its own address", [&] {
            check(bench.serial().output().find("T=31.5\r\n") != std::string::npos);
            check(bench.serial().output().find("T1=-10.0\r\n") != std::string::npos);
        });
    });
    given("one sensor with pull-ups of 1 Mohm", [&] {
        auto description = circuit::builtinDescription("lm75-demo");
        for (auto& component : description.at("components"))
            if (component.at("type") == "resistor")
                component["properties"]["resistance"] = 1e6;
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(description);
        bench.load(hex("lm75_read"));
        bench.runFor(std::chrono::milliseconds{1200});
        then("the lines rise too slowly for 100 kHz: no temperature is read", [&] {
            check(bench.serial().output().find("T=25.0") == std::string::npos);
        });
    });
}};

const Scenario aServoOnAPinOverloadsIt{"A servo that moves or a white strip powered from a pin of the MCU puts it in overload", {"circuit", "peripheral", "servo", "diagnostics"}, [] {
    given("a servo whose VCC is D13, high with blink, given pulses of 2 ms", [&] {
        const auto description = onTheMega(Json::array({{{"id", "p1"}, {"type", "servo"}, {"at", {{"gnd", "f1"}, {"vcc", "f2"}, {"signal", "f3"}}}}}),
                                           Json::array({wire("@GND", "T-1"), wire("j1", "T-2"), wire("@D13", "j2"), wire("@D2", "j3")}));
        testing::Bench bench{mcu::create("atmega2560")};
        bench.attach(description);
        bench.load(hex("blink_mega"));
        bool        overloaded = false;
        std::string seen;
        for (int i = 0; i < 30; ++i) {
            level(bench, ser, true);
            bench.runFor(std::chrono::microseconds{2000});
            level(bench, ser, false);
            bench.runFor(std::chrono::microseconds{18000});
            seen += messages(bench);
            overloaded = overloaded || seen.find("pin-overcurrent") != std::string::npos;
        }
        then("the pin is said to carry more than it may", [&] { checkEqual(overloaded ? std::string{} : seen, std::string{}); });
    });
    given("a strip whose VCC is D7, high, kept white", [&] {
        auto description = circuit::builtinDescription("ws2812-rainbow");
        for (auto& link : description["wires"])
            if (link.at("from") == "h23")
                link = wire("b18", "h23");  // D7, pin 13 of the DIP whose pin 1 is at column 6
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(description);
        bench.load(hex("ws2812_white"));
        std::string seen;
        for (int i = 0; i < 40; ++i) {
            bench.runFor(std::chrono::milliseconds{5});
            seen += messages(bench);
        }
        then("the pin is said to carry more than it may", [&] { check(seen.find("pin-overcurrent") != std::string::npos); });
    });
}};
