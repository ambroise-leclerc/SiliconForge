// The board of a microcontroller beside the breadboard (#130, ADR 0013): the points of the Mega 2560 board against its
// package, the circuits without a breadboard, the jumper wires from a board, the place of the board.

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/mcu/Registry.hpp>
#include <siliconforge/testing/Bench.hpp>


#include <webfront/testing/Bdd.hpp>

#include <chrono>
#include <filesystem>
#include <map>
#include <set>
#include <string>

using namespace webfront::bdd;

using namespace siliconforge;
using namespace std::chrono_literals;
using Json = nlohmann::json;

namespace {
const std::filesystem::path firmwareDir{SILICONFORGE_FIRMWARE_DIR};

Json wire(std::string id, std::string from, std::string to) {
    return {{"id", std::move(id)}, {"from", std::move(from)}, {"to", std::move(to)}, {"color", "yellow"}};
}

/// A circuit with a Mega board and, when `breadboard`, a half breadboard beside it.
Json onTheMega(bool breadboard, Json components = Json::array(), Json wires = Json::array()) {
    Json description = {{"formatVersion", 1},
                        {"name", "Mega"},
                        {"chip", {{"mcu", "atmega2560"}, {"board", "mega2560"}}},
                        {"components", std::move(components)},
                        {"wires", std::move(wires)}};
    if (breadboard)
        description["board"] = {{"type", "breadboard"}, {"columns", 30}, {"layout", "half"}};
    return description;
}

/// The expected table: the silkscreen name of each connector and the port of the ATmega2560 behind it, from the
/// schematic of the board (not from the board file: this is the second source).
std::map<std::string, std::string> expectedPorts() {
    std::map<std::string, std::string> table;
    const char* digital[] = {"PE0", "PE1", "PE4", "PE5", "PG5", "PE3", "PH3", "PH4", "PH5", "PH6", "PB4", "PB5", "PB6", "PB7", "PJ1", "PJ0", "PH1", "PH0",
                             "PD3", "PD2", "PD1", "PD0", "PA0", "PA1", "PA2", "PA3", "PA4", "PA5", "PA6", "PA7", "PC7", "PC6", "PC5", "PC4", "PC3", "PC2",
                             "PC1", "PC0", "PD7", "PG2", "PG1", "PG0", "PL7", "PL6", "PL5", "PL4", "PL3", "PL2", "PL1", "PL0", "PB3", "PB2", "PB1", "PB0"};
    for (int i = 0; i < 54; ++i)
        table["D" + std::to_string(i)] = digital[i];
    for (int i = 0; i < 8; ++i) {
        table["A" + std::to_string(i)]     = "PF" + std::to_string(i);
        table["A" + std::to_string(8 + i)] = "PK" + std::to_string(i);
    }
    return table;
}
}  // namespace

const Scenario everyPointOfTheMegaIsWiredToItsPin{"Every point of the Mega 2560 board is wired to the right pin of the TQFP100", {"circuit", "board", "mega"}, [] {
    const auto* board = circuit::BoardLibrary::builtin().find("mega2560");
    require(board);
    const auto  package = mcu::builtinDescription("atmega2560").at("package");
    checkEqual(package.at("name"), "TQFP100");
    std::map<int, std::string> portOf;
    std::set<int>              pins;
    for (const auto& pin : package.at("pins")) {
        pins.insert(pin.at("n").get<int>());
        if (pin.contains("port") && pin.at("port").is_string())
            portOf[pin.at("n").get<int>()] = pin.at("port");
    }
    given("the points of the board", [&] {
        std::map<std::string, const Json*> byName;
        for (const auto& point : board->at("points"))
            byName[point.at("name")] = &point;
        then("the whole table of the board matches: the 54 digital and the 16 analog connectors reach their port", [&] {
            const auto table = expectedPorts();
            checkEqual(table.size(), 70U);
            for (const auto& [name, port] : table) {
                require(byName.contains(name));
                const auto& point = *byName.at(name);
                require(point.contains("pin"));
                require(portOf.contains(point.at("pin").get<int>()));
                checkEqual(portOf.at(point.at("pin").get<int>()), port);
            }
        });
        then("the connector names of the silkscreen are all there", [&] {
            for (const char* name : {"5V", "3V3", "GND", "VIN", "RESET", "AREF", "SDA", "SCL"})
                check(byName.contains(name));
        });
        then("SDA and SCL are the nodes of D20 and D21, and no other pin is on two points", [&] {
            checkEqual(byName.at("SDA")->at("sameAs"), "D20");
            checkEqual(byName.at("SCL")->at("sameAs"), "D21");
            std::map<int, int> count;
            for (const auto& point : board->at("points"))
                if (point.contains("pin"))
                    ++count[point.at("pin").get<int>()];
            for (const auto& [pin, times] : count) {
                check(pins.contains(pin));
                checkEqual(times, 1);
            }
        });
        then("RESET and AREF reach their pins, and the fixed potentials reach no port", [&] {
            checkEqual(byName.at("RESET")->at("pin"), 30);
            checkEqual(byName.at("AREF")->at("pin"), 98);
            for (const auto& point : board->at("points"))
                if (point.contains("net")) {
                    check(!point.contains("pin"));
                    check(!point.contains("sameAs"));
                }
        });
    });
}};

const Scenario aBoardAloneIsACircuit{"A circuit can be a board alone: it loads, formats and runs the firmware, the LED L blinks", {"circuit", "board", "mega", "firmware"}, [] {
    const auto path = firmwareDir / "blink_mega.hex";
    if (!std::filesystem::exists(path))
        skip(path.string(), " is missing: build the firmware (see firmware/README.md)");
    const auto description = onTheMega(false);
    given("a circuit of the Mega board only", [&] {
        check(circuit::validateCircuit(description).has_value());
        then("it is written and read back unchanged, with no breadboard and no column", [&] {
            const auto text = circuit::format(description);
            check(!text.contains("\"board\": {"));
            const auto read = circuit::parseDescription(text);
            require(read);
            checkEqual(*read, description);
        });
        then("the LED L follows D13 and nothing is on the breadboard", [&] {
            testing::Bench bench{mcu::create("atmega2560")};
            bench.attach(description);
            bench.load(path);
            bool on = false, off = false;
            for (int step = 0; step < 40 && !(on && off); ++step) {
                bench.runFor(50ms);
                const auto current = bench.component("board:led-l").state("current");
                on  = on || current > 0.5e-3;
                off = off || (on && current < 1e-6);
            }
            check(on);
            check(off);
            check(bench.circuit().voltageAt("@5V").value_or(0) > 4.9);
            check(bench.circuit().voltageAt("@3V3").value_or(0) > 3.2);
            checkEqual(bench.circuit().voltageAt("@GND").value_or(1), 0.0);
            check(bench.component("board:led-pwr").state("current") > 1e-3);
        });
    });
}};

const Scenario aWireLeavesAPointOfTheBoard{"A wire runs from a point of the board to a hole, the LED follows the pin", {"circuit", "board", "mega", "firmware"}, [] {
    const auto path = firmwareDir / "atmega2560_far.hex";
    if (!std::filesystem::exists(path))
        skip(path.string(), " is missing: build the firmware (see firmware/README.md)");
    const Json parts = Json::array({{{"id", "r-1"}, {"type", "resistor"}, {"at", {{"a", "c6"}, {"b", "c10"}}}, {"properties", {{"resistance", 220}}}},
                                    {{"id", "led-1"}, {"type", "led"}, {"at", {{"anode", "d10"}, {"cathode", "d11"}}}}});
    const Json wires = Json::array({wire("wire-1", "@D2", "a6"), wire("wire-2", "b11", "@GND")});
    const auto description = onTheMega(true, parts, wires);
    given("an LED and its resistor on the breadboard, wired from D2 and GND of the board", [&] {
        require(circuit::validateCircuit(description));
        testing::Bench bench{mcu::create("atmega2560")};
        bench.attach(description);
        bench.load(path);
        double most = 0;
        for (int step = 0; step < 40; ++step) {
            bench.runFor(1ms);
            most = std::max(most, bench.component("led-1").state("current"));
        }
        then("the LED lights from PE4 (D2)", [&] { check(most > 5e-3); });
        then("the board and the breadboard are the same nets by the wires", [&] {
            const auto high = bench.circuit().voltageAt("a6");
            require(high);
            const auto point = bench.circuit().voltageAt("@D2");
            require(point);
            checkEqual(*high, *point);
        });
    });
}};

const Scenario aConnectorTakesOneWire{"A connector of the board takes one wire, as a female header does, and the other rules of a wire to a board", {"circuit", "board", "mega"}, [] {
    const auto base = onTheMega(true, Json::array(), Json::array({wire("wire-1", "@D2", "a6")}));
    given("a first wire on D2", [&] {
        require(circuit::validateCircuit(base));
        then("a second wire on D2 is refused, naming the point", [&] {
            auto twice = base;
            twice["wires"].push_back(wire("wire-2", "@D2", "a9"));
            const auto refused = circuit::validateCircuit(twice);
            require(!refused);
            checkEqual(refused.error().path, "/wires/1/from");
            check(refused.error().message.contains("@D2"));
            check(refused.error().message.contains("one wire"));
        });
        then("the same through the edit that adds it, which leaves the circuit untouched", [&] {
            const auto edited = circuit::apply(base, Json::parse(R"({"op":"addWire","from":"a9","to":"@D2"})"));
            require(!edited);
            checkEqual(edited.error().error.path, "/wires/1/to");
        });
        then("the other connector of the same pin, SDA and D20, are two connectors", [&] {
            auto both = base;
            both["wires"].push_back(wire("wire-2", "@D20", "a9"));
            both["wires"].push_back(wire("wire-3", "@SDA", "a10"));
            check(circuit::validateCircuit(both).has_value());
        });
        then("a wire to a point that does not exist, or inside the board, is refused", [&] {
            auto unknown = base;
            unknown["wires"][0]["from"] = "@D99";
            checkEqual(circuit::validateCircuit(unknown).error().path, "/wires/0/from");
            auto inside = base;
            inside["wires"][0]["from"] = "@LED-L";
            checkEqual(circuit::validateCircuit(inside).error().path, "/wires/0/from");
        });
        then("a part is plugged in holes, not on the points of a board", [&] {
            auto part = base;
            part["components"].push_back({{"id", "led-1"}, {"type", "led"}, {"at", {{"anode", "@D3"}, {"cathode", "a12"}}}});
            checkEqual(circuit::validateCircuit(part).error().path, "/components/0/at/anode");
        });
        then("two points of the board are wired together", [&] {
            auto jumper = base;
            jumper["wires"].push_back(wire("wire-2", "@D3", "@D4"));
            check(circuit::validateCircuit(jumper).has_value());
        });
    });
    given("the length of a wire", [&] {
        then("it goes to 60 holes when an end is on a board, and stays at the length of a wire between two holes", [&] {
            auto far = onTheMega(true);
            far["board"]["columns"] = 120;
            far["board"].erase("layout");
            far["wires"].push_back(wire("wire-1", "@A15", "a60"));
            check(circuit::validateCircuit(far).has_value());
            far["wires"][0]["to"] = "a110";
            const auto refused = circuit::validateCircuit(far);
            require(!refused);
            checkEqual(refused.error().path, "/wires/0");
            check(refused.error().message.contains("60"));
        });
    });
}};

const Scenario theBoardLiesClearOfTheBreadboard{"The board has a place, which a setChip moves, and it never lies on the breadboard", {"circuit", "board", "mega"}, [] {
    const auto base = onTheMega(true, Json::array(), Json::array({wire("wire-1", "@D2", "a6"), wire("wire-2", "b11", "@GND")}));
    given("a board above the breadboard, at its default place", [&] {
        require(circuit::validateCircuit(base));
        const auto [x, y] = circuit::boardPosition(base);
        checkEqual(x, 0);
        checkEqual(y, -22);
        then("it moves to another free place, and its wires stay", [&] {
            const auto moved = circuit::apply(base, Json::parse(R"({"op":"setChip","at":[6,-30]})"));
            require(moved);
            checkEqual(moved->circuit.at("chip").at("at"), Json::parse("[6,-30]"));
            checkEqual(moved->circuit.at("wires"), base.at("wires"));
        });
        then("moving it onto the breadboard is refused, with the place", [&] {
            const auto onto = circuit::apply(base, Json::parse(R"({"op":"setChip","at":[2,-4]})"));
            require(!onto);
            checkEqual(onto.error().error.path, "/chip/at");
            const auto edge = circuit::apply(base, Json::parse(R"({"op":"setChip","at":[2,-20]})"));
            require(!edge);
            const auto beside = circuit::apply(base, Json::parse(R"({"op":"setChip","at":[40,0]})"));
            check(beside.has_value());
        });
        then("a board too far for its wires is refused when the wire is too long", [&] {
            const auto far = circuit::apply(base, Json::parse(R"({"op":"setChip","at":[0,-90]})"));
            require(!far);
            check(far.error().error.path.starts_with("/wires/"));
        });
        then("it has no column, and a plug-in board has no place", [&] {
            auto column = base;
            column["chip"]["column"] = 3;
            checkEqual(circuit::validateCircuit(column).error().path, "/chip/column");
            auto place = onTheMega(true);
            place["chip"]["board"] = Json{};
            place["chip"].erase("board");
            place["chip"]["mcu"]    = "atmega328p";
            place["chip"]["column"] = 3;
            place["chip"]["at"]     = Json::parse("[0,0]");
            checkEqual(circuit::validateCircuit(place).error().path, "/chip/at");
        });
    });
}};

const Scenario theMigratedDemoStillRuns{"The ATmega2560 demonstration is on the Mega board with a breadboard beside it, and every other circuit has its breadboard", {"circuit", "board", "mega"}, [] {
    const auto demo = circuit::builtinDescription("atmega2560-demo");
    given("the demonstration", [&] {
        check(circuit::validateCircuit(demo).has_value());
        checkEqual(demo.at("chip").at("board"), "mega2560");
        check(demo.contains("board"));
        then("its LED is wired from D2 and GND", [&] {
            std::set<std::string> ends;
            for (const auto& wire : demo.at("wires"))
                for (const auto* end : {"from", "to"})
                    ends.insert(wire.at(end));
            check(ends.contains("@D2"));
            check(ends.contains("@GND"));
        });
    });
    given("the circuits of the other targets", [&] {
        // The FPGA examples are on their Tang Nano board, beside a breadboard too (#343); every other chip is plugged in
        // its breadboard.
        const std::map<std::string, std::string> onABoard{{"fpga-blink", "tang-nano-4k"}, {"fpga-pwm", "tang-nano-4k"}, {"fpga-segments", "tang-nano-4k"}, {"fpga-clocks", "tang-nano-4k"}, {"fpga-hello", "tang-nano-4k"}, {"fpga-9k-blink", "tang-nano-9k"},
                                                          {"fpga-9k-counter", "tang-nano-9k"}};
        for (const auto& name : circuit::builtinNames()) {
            if (name == "atmega2560-demo")
                continue;
            const auto note        = info(name);
            const auto description = circuit::builtinDescription(name);
            check(description.contains("board"));
            const auto board = onABoard.find(name);
            checkEqual(circuit::hasStandaloneBoard(description), board != onABoard.end());
            if (board != onABoard.end())
                checkEqual(description.at("chip").at("board").get<std::string>(), board->second);
        }
    });
}};

const Scenario theStartersAreBuiltOnTheBreadboardBesideTheMega{"The starters are built on the breadboard, wired to @D13 and @GND of the board", {"circuit", "board", "mega", "firmware"}, [] {
    const auto package = mcu::builtinDescription("atmega2560").at("package");
    const auto empty   = circuit::empty("atmega2560", 30, "Starter", std::nullopt, "mega2560");
    require(empty);
    given("an empty circuit of the Mega board with a breadboard beside it", [&] {
        checkEqual(empty->at("chip").at("board"), "mega2560");
        check(!empty->at("chip").contains("column"));
        for (const auto& [id, starter] : circuit::builtinStarters()) {
            const auto note      = info(id);
            const auto operation = circuit::placeStarter(starter, *empty, package);
            require(operation);
            const auto edited = circuit::apply(*empty, *operation);
            require(edited);
            std::set<std::string> ends;
            for (const auto& wire : edited->circuit.at("wires"))
                for (const auto* end : {"from", "to"})
                    ends.insert(wire.at(end));
            check(ends.contains("@GND"));
            for (const auto& component : edited->circuit.at("components"))
                for (const auto& [terminal, hole] : component.at("at").items())
                    check(!hole.get<std::string>().starts_with("@"));
        }
    });
    given("the Blink starter and the firmware of the Mega", [&] {
        const auto path = firmwareDir / "blink_mega.hex";
        if (!std::filesystem::exists(path))
            skip(path.string(), " is missing: build the firmware (see firmware/README.md)");
        Json blink;
        for (const auto& [id, starter] : circuit::builtinStarters())
            if (id == "blink")
                blink = starter;
        const auto operation = circuit::placeStarter(blink, *empty, package);
        require(operation);
        const auto edited = circuit::apply(*empty, *operation);
        require(edited);
        testing::Bench bench{mcu::create("atmega2560")};
        bench.attach(edited->circuit);
        bench.load(path);
        double most = 0, mostL = 0;
        for (int step = 0; step < 40; ++step) {
            bench.runFor(50ms);
            most  = std::max(most, bench.component("led-d13").state("current"));
            mostL = std::max(mostL, bench.component("board:led-l").state("current"));
        }
        then("the LED of the starter lights with D13, as the LED L of the board does", [&] {
            check(most > 5e-3);
            check(mostL > 1e-3);
        });
    });
}};

const Scenario leavingTheBoardOfItsOwnPlugsTheChipBack{"Leaving a board of its own for the breadboard plugs the chip from column 1", {"circuit", "board", "mega"}, [] {
    const auto plain = circuit::empty("atmega2560", 120, "Back");
    require(plain);
    const auto onBoard = circuit::apply(*plain, {{"op", "setChip"}, {"board", "mega2560"}});
    require(onBoard);
    check(!onBoard->circuit.at("chip").contains("column"));
    const auto back = circuit::apply(onBoard->circuit, {{"op", "setChip"}, {"board", nullptr}});
    require(back);
    check(back->circuit.at("chip").at("column") == 1);
    check(!back->circuit.at("chip").contains("at"));
}};
