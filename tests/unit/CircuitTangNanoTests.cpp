// The Sipeed Tang Nano boards beside the breadboard (#343): the points of their headers against the schematic of
// Sipeed, the potentials a board at 3.3 V carries, and the parts soldered on it (the LED, the keys).

#include <siliconforge/arch/fpga/Device.hpp>
#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/mcu/Registry.hpp>

#include <nlohmann/json.hpp>
#include <webfront/testing/Bdd.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace webfront::bdd;

using namespace siliconforge;
using Json = nlohmann::json;

namespace {
std::string sourceFile(const std::filesystem::path& relative) {
    std::ifstream file{std::filesystem::path{SILICONFORGE_SOURCE_DIR} / relative, std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, {}};
}

/// What a position of a header carries: a pin of the package, or a supply.
using Carried = std::variant<unsigned, const char*>;

/// The headers of the Tang Nano 4K as its schematic gives them (Tang_Nano_4K_3603_Schematic, P7 and P6, from
/// position 1 at the HDMI end): the second source, not the board file.
const std::vector<Carried> p7of4k{31U, 32U, 34U, 35U, 10U, 39U, 40U, 41U, 42U, 43U, 47U, 48U, 1U, 46U, 44U, "2V5", "3V3", 6U, 3U, 4U, 7U, 14U};
const std::vector<Carried> p6of4k{30U, 29U, 28U, 27U, 23U, 22U, 21U, 20U, 19U, 18U, 17U, 13U, 16U, 9U, 8U, 33U, 2U, "1V8", "GND", "GND", "5V", 15U};

/// Checks that the point of `board` at `column`, `row` carries `expected`.
void checkPoint(const Json& board, unsigned column, unsigned row, const Carried& expected) {
    const auto& points = board.at("points");
    const auto  point  = std::ranges::find_if(points, [&](const Json& candidate) { return candidate.contains("at") && candidate.at("at") == Json::array({column, row}); });
    require(point != points.end());
    if (const auto* pin = std::get_if<unsigned>(&expected)) {
        checkEqual(point->value("pin", 0U), *pin);
        checkEqual(point->at("name").get<std::string>(), std::to_string(*pin));  // Named as the pinout of Sipeed does
    } else {
        checkEqual(point->value("net", std::string{}), std::string{std::get<const char*>(expected)});
    }
}

/// A Tang Nano 4K alone, without a breadboard, with the oscillator of the board.
Json onTheTangNano4k() {
    return {{"formatVersion", 1},
            {"name", "Tang Nano 4K"},
            {"chip", {{"mcu", "gw1nsr-4c"}, {"board", "tang-nano-4k"}, {"oscillators", Json::array({{{"pin", 45}, {"hz", 27'000'000}}})}}},
            {"components", Json::array()},
            {"wires", Json::array()}};
}

/// The blinker of tests/data/fpga where a Tang Nano 4K has its parts: the clock on 45, the LED on 10, the key S2 on 15.
constexpr const char* blinkOn4k = R"(IO_LOC "clk" 45;
IO_LOC "button" 15;
IO_LOC "led" 10;
)";
}  // namespace

const Scenario everyPointOfTheTangNano4kIsWiredToItsPin{"Every point of the Tang Nano 4K is wired as its schematic says", {"circuit", "board", "fpga", "tang"}, [] {
    const auto* board = circuit::BoardLibrary::builtin().find("tang-nano-4k");
    require(board != nullptr);
    checkEqual(board->at("mount").get<std::string>(), std::string{"standalone"});
    check(board->at("mcu") == Json::array({"gw1nsr-4c"}));
    // The USB-C socket on the left: the position 22 of both headers is in the column 1, the position 1 in the column 22.
    for (unsigned position = 1; position <= 22; ++position) {
        checkPoint(*board, 23 - position, 1, p7of4k[position - 1]);
        checkPoint(*board, 23 - position, 9, p6of4k[position - 1]);
    }
    // 44 header pins and the node between the LED and its resistor.
    checkEqual(board->at("points").size(), std::size_t{45});
    then("each pin it names is an input-output or a configuration pin of the QFN48, never a supply", [&] {
        auto chip = fpga::create("gw1nsr-4c");
        require(chip != nullptr);
        const auto package = Json::parse(chip->chipJson());
        for (const auto& point : board->at("points")) {
            if (!point.contains("pin"))
                continue;
            const auto described = std::ranges::find_if(package.at("pins"), [&](const Json& pin) { return pin.at("n") == point.at("pin"); });
            require(described != package.at("pins").end());
            const auto note = info("pin " + std::to_string(point.at("pin").get<unsigned>()));
            check(described->at("port").is_string());
        }
    });
}};

const Scenario aBoardAtThreeVoltsThreeCarriesItsPotentials{"A board at 3.3 V has its 3V3 on the supply rail and its other potentials imposed", {"circuit", "board", "fpga", "tang"}, [] {
    const auto description = onTheTangNano4k();
    require(circuit::validateCircuit(description));
    check(circuit::chipSupplyVoltage(description) == approx(3.3));
    auto chip = fpga::create("gw1nsr-4c");
    require(chip != nullptr);
    auto model = circuit::Circuit::create(description, circuit::Library::builtin());
    require(model);
    require((*model)->attach(*chip));
    (*model)->update();
    check((*model)->supplyVoltage() == approx(3.3));
    check((*model)->voltageAt("@3V3").value_or(0) == approx(3.3));
    check((*model)->voltageAt("@5V").value_or(0) == approx(5.0));
    check((*model)->voltageAt("@2V5").value_or(0) == approx(2.5));
    check((*model)->voltageAt("@1V8").value_or(0) == approx(1.8));
    checkEqual((*model)->voltageAt("@GND").value_or(1), 0.0);
    checkEqual((*model)->voltageAt("@GND-2").value_or(1), 0.0);
    then("the same potentials beside a chip at 5 V keep their place: 5V is the rail, 3V3 is imposed", [&] {
        Json mega = {{"formatVersion", 1}, {"name", "Mega"}, {"chip", {{"mcu", "atmega2560"}, {"board", "mega2560"}}}, {"components", Json::array()}, {"wires", Json::array()}};
        check(circuit::chipSupplyVoltage(mega) == approx(5.0));
    });
}};

const Scenario thePartsOfTheTangNano4kFollowTheDesign{"The LED and the keys soldered on a Tang Nano 4K follow the design", {"circuit", "board", "fpga", "tang"}, [] {
    auto chip = fpga::create("gw1nsr-4c");
    require(chip != nullptr);
    auto design = fpga::Design::parse(sourceFile("tests/data/fpga/blink.json"));
    require(design);
    auto constraints = fpga::Constraints::parseCst(blinkOn4k);
    require(constraints);
    require(chip->configure(std::move(*design), *constraints));
    require(chip->setOscillator("45", 27'000'000));
    auto model = circuit::Circuit::create(onTheTangNano4k(), circuit::Library::builtin());
    require(model);
    auto& circuit = **model;
    require(circuit.attach(*chip));
    for (auto& pin : chip->pins())
        pin.subscribeDrive([&](const Pin&, Cycles) { circuit.update(); });
    circuit.update();

    given("the keys released", [&] {
        then("their pins are held at 1.8 V by the pull-ups of the board, and read high", [&] {
            check(circuit.voltageAt("@14").value_or(0) == approx(1.8));
            check(circuit.voltageAt("@15").value_or(0) == approx(1.8));
            check(chip->pin("IOB5A")->level());
        });
        then("the LED of pin 10 is lit while the pin is high, and dark while it is low", [&] {
            // The LED is the bit 3 of a 4-bit counter: high for 8 clock periods (16 cycles), then low for 8.
            bool lit = false, dark = false;
            for (int step = 0; step < 16 && !(lit && dark); ++step) {
                chip->run(4);
                const auto current = circuit.state("board:led", "current").value_or(0);
                const auto high    = chip->pin("IOT7A")->level();
                lit                = lit || (high && current > 1e-3);
                dark               = dark || (!high && current < 1e-6);
                check(high == (current > 1e-3));
            }
            check(lit);
            check(dark);
        });
    });
    given("the key S2 held down", [&] {
        require(circuit.set("board:s2", "pressed", 1));
        then("its pin is at ground, the counter is held at zero and the LED stays dark", [&] {
            check(circuit.voltageAt("@15").value_or(1) < 0.01);
            check(!chip->pin("IOB5A")->level());
            chip->run(64);
            check(!chip->pin("IOT7A")->level());
            check(circuit.state("board:led", "current").value_or(1) < 1e-6);
            check(circuit.voltageAt("@14").value_or(0) == approx(1.8));  // S1 is another key
        });
        then("released, the LED blinks again", [&] {
            require(circuit.set("board:s2", "pressed", 0));
            check(chip->pin("IOB5A")->level());
            bool lit = false;
            for (int step = 0; step < 16 && !lit; ++step) {
                chip->run(4);
                lit = chip->pin("IOT7A")->level() && circuit.state("board:led", "current").value_or(0) > 1e-3;
            }
            check(lit);
        });
    });
}};

const Scenario thePinsOfABankAreAtItsVoltage{"The pins of an I/O bank drive, are pulled up and read at the voltage the board gives the bank", {"circuit", "board", "fpga", "tang", "bank"}, [] {
    const auto* board = circuit::BoardLibrary::builtin().find("tang-nano-4k");
    require(board != nullptr);
    // The schematic of the Tang Nano 4K: VCCO2 at 2.5 V, VCCO3 at 1.8 V, the banks 0 and 1 at 3.3 V as the chip.
    check(board->at("banks") == Json({{"2", 2.5}, {"3", 1.8}}));

    auto chip = fpga::create("gw1nsr-4c");
    require(chip != nullptr);
    auto design = fpga::Design::parse(sourceFile("tests/data/fpga/blink.json"));
    require(design);
    // The clock and the LED where the board has them; the button on a free pin of the bank 3, pulled up by the chip;
    // two bits of the counter as outputs of the bank 3 (pin 16) and of the bank 1 (pin 39).
    auto constraints = fpga::Constraints::parseCst(R"(IO_LOC "clk" 45;
IO_LOC "led" 10;
IO_LOC "button" 13;
IO_PORT "button" PULL_MODE=UP;
IO_LOC "count[0]" 16;
IO_LOC "count[1]" 39;
)");
    require(constraints);
    require(chip->configure(std::move(*design), *constraints));
    require(chip->setOscillator("45", 27'000'000));
    auto model = circuit::Circuit::create(onTheTangNano4k(), circuit::Library::builtin());
    require(model);
    auto& circuit = **model;
    require(circuit.attach(*chip));
    for (auto& pin : chip->pins())
        pin.subscribeDrive([&](const Pin&, Cycles) { circuit.update(); });
    circuit.update();
    check(circuit.supplyVoltage() == approx(3.3));  // The chip, and the rail of the circuit

    then("an output of the bank 3 is high at 1.8 V, one of the bank 1 at 3.3 V", [&] {
        double high3 = 0, high1 = 0;
        for (int step = 0; step < 16; ++step) {
            chip->run(1);
            if (chip->pin("IOB6A")->level())
                high3 = std::max(high3, circuit.voltageAt("@16").value_or(0));
            if (chip->pin("IOT26A")->level())
                high1 = std::max(high1, circuit.voltageAt("@39").value_or(0));
        }
        check(high3 == approx(1.8));
        check(high1 == approx(3.3));
    });
    then("the pull-up of an input of the bank 3 holds it at 1.8 V", [&] {
        check(chip->pin("IOB4A")->hasPullUp());
        check(circuit.voltageAt("@13").value_or(0) == approx(1.8));
        check(chip->pin("IOB4A")->level());
    });
    then("1 V is a high level for an input of the bank 3, and a low one for an input of the bank 0", [&] {
        require(circuit.force("IOB4A", 1.0));  // The button, bank 3: above half of 1.8 V
        check(chip->pin("IOB4A")->level());
        require(circuit.force("IOB4A", 0.8));
        check(!chip->pin("IOB4A")->level());
        require(circuit.force("IOB4A", std::nullopt));
        check(chip->pin("IOB4A")->level());
        require(circuit.force("IOT5B", 1.0));  // The pin 9, bank 0, an input no port uses: below half of 3.3 V
        check(!chip->pin("IOT5B")->level());
        require(circuit.force("IOT5B", 1.8));
        check(chip->pin("IOT5B")->level());
    });
    then("a board cannot give a supply to a bank its chip does not have", [&] {
        auto wrong       = *board;
        wrong["id"]      = "wrong";
        wrong["banks"]   = {{"7", 1.8}};
        const auto fits  = circuit::validateBoard(wrong);
        require(!fits);
        checkEqual(fits.error().path, std::string{"/banks/7"});
    });
}};

const Scenario twoHighOutputsOfDifferentBanksAreNotAtTheSameLevel{"Two high outputs of banks at different voltages, wired together, fight each other", {"circuit", "board", "fpga", "tang", "bank"}, [] {
    auto chip = fpga::create("gw1nsr-4c");
    require(chip != nullptr);
    auto design = fpga::Design::parse(sourceFile("tests/data/fpga/blink.json"));
    require(design);
    auto constraints = fpga::Constraints::parseCst("IO_LOC \"clk\" 45;\nIO_LOC \"button\" 13;\nIO_PORT \"button\" PULL_MODE=UP;\nIO_LOC \"count[0]\" 16;\nIO_LOC \"count[1]\" 39;\n");
    require(constraints);
    require(chip->configure(std::move(*design), *constraints));
    require(chip->setOscillator("45", 27'000'000));
    auto description     = onTheTangNano4k();
    description["wires"] = Json::array({{{"id", "wire-1"}, {"from", "@16"}, {"to", "@39"}, {"color", "yellow"}}});
    require(circuit::validateCircuit(description));
    auto model = circuit::Circuit::create(description, circuit::Library::builtin());
    require(model);
    auto& circuit = **model;
    require(circuit.attach(*chip));
    for (auto& pin : chip->pins())
        pin.subscribeDrive([&](const Pin&, Cycles) { circuit.update(); });
    circuit.update();
    // The pin 16 is in the bank 3 (1.8 V), the pin 39 in the bank 1 (3.3 V): both high, the net is between the two, and
    // each of the 16 values of the counter is one of the four cases.
    bool bothHigh = false, bothLow = false;
    for (int step = 0; step < 32; ++step) {
        chip->run(1);
        const auto low   = chip->pin("IOB6A")->level(), high = chip->pin("IOT26A")->level();
        const auto volts = circuit.voltageAt("@16").value_or(-1);
        if (low && high) {
            bothHigh = true;
            check(volts > 1.9);
            check(volts < 3.2);
        } else if (!low && !high) {
            bothLow = true;
            check(volts == approx(0.0));
        }
    }
    check(bothHigh);
    check(bothLow);
}};

namespace {
/// The headers of the Tang Nano 9K as its schematic gives them (Tang_nano_9K_3674_schematics, J6 and J5, from
/// position 1 at the USB-C end): the second source, not the board file.
const std::vector<Carried> j6of9k{63U, 86U, 85U, 84U, 83U, 82U, 81U, 80U, 79U, 77U, 76U, 75U, 74U, 73U, 72U, 71U, 70U, "5V", 48U, 49U, 31U, 32U, "GND", "3V3"};
const std::vector<Carried> j5of9k{38U, 37U, 36U, 39U, 25U, 26U, 27U, 28U, 29U, 30U, 33U, 34U, 40U, 35U, 41U, 42U, 51U, 53U, 54U, 55U, 56U, 57U, 68U, 69U};

/// A Tang Nano 9K alone, without a breadboard, with the oscillator of the board.
Json onTheTangNano9k() {
    return {{"formatVersion", 1},
            {"name", "Tang Nano 9K"},
            {"chip", {{"mcu", "gw1nr-9"}, {"board", "tang-nano-9k"}, {"oscillators", Json::array({{{"pin", 52}, {"hz", 27'000'000}}})}}},
            {"components", Json::array()},
            {"wires", Json::array()}};
}
}  // namespace

const Scenario everyPointOfTheTangNano9kIsWiredToItsPin{"Every point of the Tang Nano 9K is wired as its schematic says", {"circuit", "board", "fpga", "tang"}, [] {
    const auto* board = circuit::BoardLibrary::builtin().find("tang-nano-9k");
    require(board != nullptr);
    checkEqual(board->at("mount").get<std::string>(), std::string{"standalone"});
    check(board->at("mcu") == Json::array({"gw1nr-9"}));
    check(board->at("banks") == Json({{"3", 1.8}}));  // The LEDs, the keys and the pins 79 to 86 of the upper header
    // The USB-C socket on the left: the position 1 of both headers is in the column 3, the position 24 in the column 26.
    for (unsigned position = 1; position <= 24; ++position) {
        checkPoint(*board, position + 2, 1, j6of9k[position - 1]);
        checkPoint(*board, position + 2, 10, j5of9k[position - 1]);
    }
    then("the LEDs and the keys are on pins that have no header position", [&] {
        for (const unsigned pin : {10U, 11U, 13U, 14U, 15U, 16U, 3U, 4U}) {
            const auto point = std::ranges::find_if(board->at("points"), [&](const Json& candidate) { return candidate.value("pin", 0U) == pin; });
            require(point != board->at("points").end());
            check(point->value("internal", false));
        }
        // 48 header pins, the 1.8 V of the bank, six LED pins and two key pins.
        checkEqual(board->at("points").size(), std::size_t{57});
    });
    then("a wire cannot start from a pin that has no connector", [&] {
        auto description     = onTheTangNano9k();
        description["wires"] = Json::array({{{"id", "wire-1"}, {"from", "@10"}, {"to", "@63"}, {"color", "yellow"}}});
        check(!circuit::validateCircuit(description));
    });
}};

const Scenario thePartsOfTheTangNano9kFollowTheDesign{"The LEDs of a Tang Nano 9K are lit by a low pin, and its keys pull their pin low", {"circuit", "board", "fpga", "tang"}, [] {
    auto chip = fpga::create("gw1nr-9");
    require(chip != nullptr);
    auto design = fpga::Design::parse(sourceFile("tests/data/fpga/blink.json"));
    require(design);
    // The clock on 52, the LED 1 on 10, the LED 2 on 11 (the bit 0 of the counter), the key S2 on 3.
    auto constraints = fpga::Constraints::parseCst("IO_LOC \"clk\" 52;\nIO_LOC \"led\" 10;\nIO_LOC \"count[0]\" 11;\nIO_LOC \"button\" 3;\n");
    require(constraints);
    require(chip->configure(std::move(*design), *constraints));
    require(chip->setOscillator("52", 27'000'000));
    auto description = onTheTangNano9k();
    require(circuit::validateCircuit(description));
    auto model = circuit::Circuit::create(description, circuit::Library::builtin());
    require(model);
    auto& circuit = **model;
    require(circuit.attach(*chip));
    for (auto& pin : chip->pins())
        pin.subscribeDrive([&](const Pin&, Cycles) { circuit.update(); });
    circuit.update();
    const auto package = Json::parse(chip->chipJson());
    const auto portOf  = [&](unsigned number) {
        const auto pin = std::ranges::find_if(package.at("pins"), [&](const Json& described) { return described.at("n") == number; });
        return pin->at("port").get<std::string>();
    };
    auto* led    = chip->pin(portOf(10));
    auto* button = chip->pin(portOf(3));
    require(led != nullptr && button != nullptr);

    then("the keys released are at 1.8 V and read high; the 3V3 of the header is the rail", [&] {
        check(circuit.voltageAt("@3V3").value_or(0) == approx(3.3));
        check(circuit.voltageAt("@5V").value_or(0) == approx(5.0));
        check(button->level());
        check(chip->pin(portOf(4))->level());
    });
    then("the LED 1 is lit while its pin is low, and dark while it is high at the 1.8 V of its bank", [&] {
        bool lit = false, dark = false;
        for (int step = 0; step < 16 && !(lit && dark); ++step) {
            chip->run(4);
            const auto current = circuit.state("board:led1", "current").value_or(0);
            const auto high    = led->level();
            lit                = lit || (!high && current > 1e-3);
            dark               = dark || (high && current < 1e-6);
            check(high != (current > 1e-3));
        }
        check(lit);
        check(dark);
        // A LED no port drives is dark: its pin floats, and no current flows.
        check(circuit.state("board:led6", "current").value_or(1) < 1e-6);
    });
    then("the key S2 held holds the counter at zero: the LED 1 stays lit, and the other key is not concerned", [&] {
        require(circuit.set("board:s2", "pressed", 1));
        check(!button->level());
        chip->run(64);
        check(!led->level());
        check(circuit.state("board:led1", "current").value_or(0) > 1e-3);
        check(circuit.state("board:led1", "brightness").value_or(0) > 0.5);
        check(chip->pin(portOf(4))->level());
        require(circuit.set("board:s2", "pressed", 0));
        check(button->level());
    });
}};

const Scenario theLedOfTheBlinkExampleIsNotSeenTurnedRound{"A LED beside the pull-down of the Tang Nano 4K is not reported turned round, unless it is", {"circuit", "board", "fpga", "tang", "diagnostics"}, [] {
    const auto reported = [](const Json& description) {
        auto chip  = fpga::create("gw1nsr-4c");
        auto model = circuit::Circuit::create(description, circuit::Library::builtin());
        require(chip != nullptr);
        require(model);
        require((*model)->attach(*chip));
        std::vector<std::string> rules;
        for (const auto& diagnostic : (*model)->diagnose())
            rules.push_back(diagnostic.rule);
        return rules;
    };
    // The example: the pin 10 of the board to a resistor and a LED on the breadboard, back to the GND of the board. On
    // the board, 1 kohm holds that pin low: the ground is one resistor away from the pin, and the pin from the ground.
    const auto example = circuit::builtinDescription("fpga-blink");
    check(reported(example).empty());  // Nothing at all: no LED turned round, no terminal left alone
    then("the same LED turned round is reported", [&] {
        const auto turned = circuit::apply(example, Json::parse(R"({"op":"move","id":"led","holes":{"anode":"d11","cathode":"d10"}})"));
        require(turned);
        const auto rules = reported(turned->circuit);
        check(std::ranges::find(rules, std::string{"led-reversed"}) != rules.end());
    });
    then("turned round with its resistor on the side of the ground, it is reported too", [&] {
        // The pin 10 straight to the cathode; the anode through the resistor to the GND of the board. The anode is one
        // resistor from the ground and two from the pin (through the pull-down of the board): on the side of the ground.
        auto other = example;
        other["components"] = Json::array({{{"id", "r-led"}, {"type", "resistor"}, {"at", {{"a", "c7"}, {"b", "c11"}}}, {"properties", {{"resistance", 150}}}},
                                           {{"id", "led"}, {"type", "led"}, {"at", {{"anode", "d7"}, {"cathode", "d6"}}}, {"properties", {{"color", "red"}}}}});
        other["wires"]      = Json::array({{{"from", "@10"}, {"to", "a6"}, {"color", "yellow"}}, {{"from", "b11"}, {"to", "@GND"}, {"color", "black"}}});
        const auto valid = circuit::validateCircuit(other);
        if (!valid)
            fail(valid.error().path, ": ", valid.error().message);
        const auto rules = reported(other);
        check(std::ranges::find(rules, std::string{"led-reversed"}) != rules.end());
    });
}};

const Scenario theCurrentsOfAnFpgaAreAddedUpByBank{"The currents of the pins of an FPGA are added up by I/O bank", {"circuit", "fpga"}, [] {
    // The LED of the example on the pin 10, of the bank 0; the key S2 on the pin 15, of the bank 3, fed at 1.8 V.
    auto model = circuit::Circuit::create(circuit::builtinDescription("fpga-blink"), circuit::Library::builtin());
    require(model);
    auto chip = fpga::create("gw1nsr-4c");
    require(chip != nullptr);
    // The pin 10 driven high all the time: a design that ties it to one.
    auto design = fpga::Design::parse(R"({"modules": {"top": {"ports": {"led": {"direction": "output", "bits": ["1"]}}, "cells": {}, "netnames": {}}}})");
    require(design);
    const auto placed = fpga::Constraints::parseCst("IO_LOC \"led\" 10;\n");
    require(placed);
    require(chip->configure(std::move(*design), *placed));
    require((*model)->attach(*chip));
    (*model)->update();
    const auto led = (*model)->pinCurrent("IOT7A");
    check(led > 0.001);  // The LED of the breadboard behind its 150 ohm, and the one of the board
    const auto sums = (*model)->portCurrents();
    require(sums.size() == 4);
    for (std::size_t bank = 0; bank < sums.size(); ++bank) {
        check(sums[bank].bank);
        checkEqual(sums[bank].port, std::to_string(bank));
    }
    checkEqual(sums[0].sourced, approx(led).epsilon(1e-9));
    checkEqual(sums[0].sunk, 0.0);
    for (std::size_t bank = 1; bank < sums.size(); ++bank)
        check(sums[bank].sourced < 1e-5 && sums[bank].sunk < 1e-5);
}};

const Scenario aPinOnTheGroundIsNoSource{"A LED with its anode on a ground that a pin is plugged on is still reported turned round", {"circuit", "diagnostics"}, [] {
    // An ATmega328P on a breadboard: D2 (the leg e6) wired to the ground rail, the anode of a LED on that rail too, its
    // cathode through a resistor and a wire to D3 (the leg e7).
    Json description = {{"formatVersion", 1},
                        {"name", "Turned"},
                        {"board", {{"type", "breadboard"}, {"columns", 30}}},
                        {"chip", {{"mcu", "atmega328p"}, {"column", 3}}},
                        {"components", Json::array({{{"id", "r-1"}, {"type", "resistor"}, {"at", {{"a", "c20"}, {"b", "c24"}}}, {"properties", {{"resistance", 220}}}},
                                                    {{"id", "led-1"}, {"type", "led"}, {"at", {{"anode", "b25"}, {"cathode", "b24"}}}}})},
                        {"wires", Json::array({{{"from", "a6"}, {"to", "B-6"}, {"color", "black"}}, {{"from", "a25"}, {"to", "B-25"}, {"color", "black"}}, {{"from", "b7"}, {"to", "a20"}, {"color", "yellow"}}})}};
    const auto valid = circuit::validateCircuit(description);
    if (!valid)
        fail(valid.error().path, ": ", valid.error().message);
    auto model = circuit::Circuit::create(description, circuit::Library::builtin());
    require(model);
    auto chip = mcu::createDevice("atmega328p");
    require(chip != nullptr);
    require((*model)->attach(*chip));
    bool found = false;
    for (const auto& diagnostic : (*model)->diagnose())
        found = found || diagnostic.rule == "led-reversed";
    check(found);
}};
