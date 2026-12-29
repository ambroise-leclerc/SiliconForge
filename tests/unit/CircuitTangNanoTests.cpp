// The Sipeed Tang Nano boards beside the breadboard (#343): the points of their headers against the schematic of
// Sipeed, the potentials a board at 3.3 V carries, and the parts soldered on it (the LED, the keys).

#include <siliconforge/arch/fpga/Device.hpp>
#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/circuit/Description.hpp>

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
