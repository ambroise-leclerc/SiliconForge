// The support of a circuit (#129, ADR 0013): the points of connection, the formats of breadboard, the setBoard operation and
// the boards that carry a chip (boards/).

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
using namespace std::chrono_literals;
using Json = nlohmann::json;

namespace {
const std::filesystem::path firmwareDir{SILICONFORGE_FIRMWARE_DIR};

Json support(Json board, Json components = Json::array(), Json wires = Json::array()) {
    return {{"formatVersion", 1},
            {"name", "Support"},
            {"board", std::move(board)},
            {"chip", {{"mcu", "atmega328p"}, {"column", 3}}},
            {"components", std::move(components)},
            {"wires", std::move(wires)}};
}

Json breadboard(unsigned columns, const char* layout = nullptr, const char* rails = nullptr) {
    Json board = {{"type", "breadboard"}, {"columns", columns}};
    if (layout)
        board["layout"] = layout;
    if (rails)
        board["rails"] = rails;
    return board;
}

Json wire(std::string id, std::string from, std::string to) {
    return {{"id", std::move(id)}, {"from", std::move(from)}, {"to", std::move(to)}, {"color", "yellow"}};
}

Json led(std::string id, std::string anode, std::string cathode) {
    return {{"id", std::move(id)}, {"type", "led"}, {"at", {{"anode", std::move(anode)}, {"cathode", std::move(cathode)}}}};
}
}  // namespace

const Scenario aPointIsAHoleOrAPointOfTheBoard{"A connection point is a hole of the breadboard or a point of the board of the chip", {"circuit", "board"}, [] {
    given("the two notations", [&] {
        const auto hole = circuit::parsePoint("e6");
        require(hole);
        check(!hole->isBoardPoint());
        checkEqual(hole->hole.row, 'e');
        checkEqual(hole->hole.column, 6U);
        const auto rail = circuit::parsePoint("T+12");
        require(rail);
        check(rail->hole.isRail());
        const auto point = circuit::parsePoint("@D13");
        require(point);
        check(point->isBoardPoint());
        checkEqual(point->board, "D13");
        check(circuit::parsePoint("@3V3").has_value());
    });
    given("what is neither", [&] {
        for (const auto* text : {"", "@", "@a b", "@abcdefghijklmnopq", "k6", "e0", "e1000", "T6", "@D13!"}) {
            const auto note = info(text);
            check(!circuit::parsePoint(text).has_value());
        }
    });
    given("a board point where the circuit has no board", [&] {
        const auto refused = circuit::validateCircuit(support(breadboard(30), Json::array({led("led-1", "@D13", "f20")})));
        require(!refused);
        checkEqual(refused.error().path, "/components/0/at/anode");
    });
}};

const Scenario aMiniBoardHasNoRails{"A mini board has 17 columns and no rails: a rail hole is refused with its pointer", {"circuit", "board"}, [] {
    given("a mini board", [&] {
        check(circuit::validateCircuit(support(breadboard(17, "mini"), Json::array({led("led-1", "a10", "a11")}))).has_value());
        const auto onRail = circuit::validateCircuit(support(breadboard(17, "mini"), Json::array(), Json::array({wire("w", "a10", "T+5")})));
        require(!onRail);
        checkEqual(onRail.error().path, "/wires/0/to");
        check(onRail.error().message.contains("no rail"));
        const auto tooLong = circuit::validateCircuit(support(breadboard(30, "mini")));
        require(!tooLong);
        checkEqual(tooLong.error().path, "/board/columns");
    });
    given("a half board and a board with only its top rail", [&] {
        check(circuit::validateCircuit(support(breadboard(30, "half"), Json::array(), Json::array({wire("w", "a10", "B-5")}))).has_value());
        check(circuit::validateCircuit(support(breadboard(40, nullptr, "top"), Json::array(), Json::array({wire("w", "a10", "T-5")}))).has_value());
        const auto bottom = circuit::validateCircuit(support(breadboard(40, nullptr, "top"), Json::array(), Json::array({wire("w", "a10", "B-5")})));
        require(!bottom);
        checkEqual(bottom.error().path, "/wires/0/to");
    });
    given("a circuit that says nothing about its format", [&] {
        const auto shape = circuit::boardShape(circuit::builtinDescription("arduino-demo").at("board"));
        checkEqual(shape.layout, "full");
        checkEqual(shape.rails, "both");
        check(!shape.railSplit);
    });
}};

const Scenario setBoardChangesTheFormat{"setBoard changes the format, and names every part and wire that no longer fits", {"circuit", "board", "edit"}, [] {
    const auto parts = Json::array({led("led-1", "a10", "a11"), led("led-2", "a25", "a26"), led("led-3", "a28", "a29")});
    const auto wires = Json::array({wire("wire-a", "a8", "B+8"), wire("wire-b", "b28", "T+27"), wire("wire-c", "a12", "a13")});
    given("a board of 30 columns with parts as far as column 29", [&] {
        const auto start = support(breadboard(30), parts, wires);
        require(circuit::validateCircuit(start));
        when("it becomes a half board: the same", [&] {
            const auto edited = circuit::apply(start, Json::parse(R"({"op":"setBoard","board":{"columns":30,"layout":"half"}})"));
            require(edited);
            checkEqual(edited->circuit.at("board").at("layout"), "half");
        });
        when("it shrinks to 17 columns, a mini board", [&] {
            const auto refused = circuit::apply(start, Json::parse(R"({"op":"setBoard","board":{"columns":17,"layout":"mini"}})"));
            require(!refused);
            checkEqual(refused.error().error.path, "/board");
            then("all the parts at fault are named, not the first one only", [&] {
                const auto message = refused.error().error.message;
                check(message.starts_with("4 parts do not fit"));
                for (const auto* id : {"led-2", "led-3", "wire-a", "wire-b"}) {
                    const auto note = info(id);
                    check(message.contains(id));
                }
                check(!message.contains("led-1") && !message.contains("wire-c"));
            });
        });
        when("a mini board is asked with another length", [&] {
            const auto refused = circuit::apply(support(breadboard(30)), Json::parse(R"({"op":"setBoard","board":{"columns":20,"layout":"mini"}})"));
            require(!refused);
            checkEqual(refused.error().error.path, "/board/columns");
        });
    });
    given("a circuit that nothing keeps from a longer board", [&] {
        const auto edited = circuit::apply(support(breadboard(30, "half")), Json::parse(R"({"op":"setBoard","board":{"columns":60,"railSplit":true}})"));
        require(edited);
        check(edited->circuit.at("board").at("railSplit").get<bool>());
        checkEqual(edited->circuit.at("board").at("columns"), 60);
    });
    given("a chip that the shrunk board would leave hanging", [&] {
        auto description = support(breadboard(30));
        description["chip"]["column"] = 9;  // Its legs go to column 22
        const auto refused = circuit::apply(description, Json::parse(R"({"op":"setBoard","board":{"columns":17,"layout":"mini"}})"));
        require(!refused);
        checkEqual(refused.error().error.path, "/chip/column");
        check(refused.error().error.message.contains("does not fit"));
        const auto moved = circuit::apply(description, Json::parse(R"({"op":"batch","operations":[
            {"op":"setChip","column":1},{"op":"setBoard","board":{"columns":17,"layout":"mini"}}]})"));
        check(moved.has_value());
    });
    given("a batch that moves a part and then shrinks the board", [&] {
        const auto edited = circuit::apply(support(breadboard(30), Json::array({led("led-1", "a25", "a26")})),
                                           Json::parse(R"({"op":"batch","operations":[
            {"op":"move","id":"led-1","holes":{"anode":"a10","cathode":"a11"}},
            {"op":"setBoard","board":{"columns":17,"layout":"mini"}}]})"));
        require(edited);
        checkEqual(edited->circuit.at("board").at("columns"), 17);
    });
}};

const Scenario theRailsOfALongBoardMayBeCut{"The rails of a long board are cut in the middle when railSplit says so", {"circuit", "board"}, [] {
    given("a board of 40 columns with cut rails, and a LED between the two halves of the supply rail and the ground rail", [&] {
        auto description = support(breadboard(40), Json::array({led("led-1", "a25", "a26")}),
                                   Json::array({wire("w1", "e25", "T+30"), wire("w2", "e26", "B-30"), wire("w3", "a5", "T+5")}));
        description["board"]["railSplit"] = true;
        auto created = circuit::Circuit::create(description);
        require(created);
        (*created)->update();
        then("both halves of a rail are at the potential of the rail", [&] {
            checkEqual(*(*created)->voltageAt("T+5"), 5.0);
            checkEqual(*(*created)->voltageAt("T+30"), 5.0);
            checkEqual(*(*created)->voltageAt("B-30"), 0.0);
        });
        then("and a LED across the cut rails lights", [&] { check((*created)->state("led-1", "current").value_or(0.0) > 0.001); });
        then("the cut makes four more nets, which the simulator holds at the potential of their rail all the same", [&] {
            auto whole = description;
            whole["board"].erase("railSplit");
            auto uncut = circuit::Circuit::create(whole);
            require(uncut);
            (*uncut)->update();
            checkEqual((*created)->facts().nets.size(), (*uncut)->facts().nets.size() + 4);
        });
    });
}};

const Scenario aBoardIsValidatedAgainstItsMicrocontroller{"A board whose pin is not in the package, or whose points collide, is refused with its pointer", {"circuit", "board"}, [] {
    const auto breakout = *circuit::BoardLibrary::builtin().find("breakout-soic14");
    given("the board of the library", [&] {
        check(circuit::validateBoard(breakout).has_value());
        checkEqual(breakout.at("points").size(), 14U);
    });
    given("a pin that the package does not have", [&] {
        auto board = breakout;
        board["points"][3]["pin"] = 20;
        const auto refused = circuit::validateBoard(board);
        require(!refused);
        checkEqual(refused.error().path, "/points/3/pin");
    });
    given("two points with the same name", [&] {
        auto board = breakout;
        board["points"][5]["name"] = "2";
        const auto refused = circuit::validateBoard(board);
        require(!refused);
        checkEqual(refused.error().path, "/points/5/name");
    });
    given("two points in the same place", [&] {
        auto board = breakout;
        board["points"][6]["at"] = Json::array({0, 0});
        const auto refused = circuit::validateBoard(board);
        require(!refused);
        checkEqual(refused.error().path, "/points/6/at");
    });
    given("a point beyond the size, and a microcontroller that does not exist", [&] {
        auto board = breakout;
        board["points"][1]["at"] = Json::array({9, 0});
        checkEqual(circuit::validateBoard(board).error().path, "/points/1/at");
        board = breakout;
        board["mcu"] = Json::array({"z80"});
        checkEqual(circuit::validateBoard(board).error().path, "/mcu/0");
    });
    given("a point with a pin and a net, a point off the rows of the legs, and a fixed net on a board that plugs in", [&] {
        auto both = breakout;
        both["points"][2]["net"] = "GND";
        checkEqual(circuit::validateBoard(both).error().path, "/points/2");
        auto off = breakout;
        off["points"][2]["at"] = Json::array({2, 1});
        checkEqual(circuit::validateBoard(off).error().path, "/points/2/at");
        auto fixed = breakout;
        fixed["points"][2].erase("pin");
        fixed["points"][2]["net"] = "GND";
        checkEqual(circuit::validateBoard(fixed).error().path, "/points/2/net");
    });
    given("a point that is neither a pin nor a net", [&] {
        auto board = breakout;
        board["points"][2].erase("pin");
        checkEqual(circuit::validateBoard(board).error().path, "/points/2");
    });
}};

const Scenario aChipOnABoardIsWiredByItsPoints{"An ATtiny424 on breakout-soic14 runs like the one on the implicit adapter", {"circuit", "board", "firmware"}, [] {
    const auto path = firmwareDir / "attiny424_tca.hex";
    if (!std::filesystem::exists(path))
        skip(path.string(), " is missing: build the firmware (see firmware/README.md)");
    const auto run = [&](Json description) {
        testing::Bench bench{mcu::create("attiny424")};
        bench.attach(std::move(description));
        bench.load(path);
        bench.runFor(10ms);
        return std::pair{bench.circuit().voltageAt("e19").value_or(-1.0), bench.component("led-pa7").state("current")};
    };
    given("the demonstration circuit of the ATtiny424", [&] {
        const auto plain = circuit::builtinDescription("attiny424-demo");
        auto       board = plain;
        board["chip"]["board"] = "breakout-soic14";
        require(circuit::validateCircuit(board));
        then("the board makes the same connections as the implicit adapter", [&] {
            const auto expected = run(plain), found = run(board);
            checkEqual(found.first, expected.first);
            checkEqual(found.second, expected.second);
        });
        then("a board that does not carry the chip is refused", [&] {
            auto other = support(breadboard(30));
            other["chip"]["board"] = "breakout-soic14";
            const auto refused = circuit::validateCircuit(other);
            require(!refused);
            checkEqual(refused.error().path, "/chip/board");
        });
        then("an unknown board is refused, and a board too wide for the breadboard", [&] {
            auto unknown = board;
            unknown["chip"]["board"] = "nowhere";
            checkEqual(circuit::validateCircuit(unknown).error().path, "/chip/board");
            auto wide = board;
            wide["chip"]["column"] = 29;
            checkEqual(circuit::validateCircuit(wide).error().path, "/chip/column");
        });
        then("setChip puts the chip on the board, or back on the breadboard", [&] {
            const auto on = circuit::apply(plain, Json::parse(R"({"op":"setChip","column":8,"board":"breakout-soic14"})"));
            require(on);
            checkEqual(on->circuit.at("chip").at("board"), "breakout-soic14");
            const auto off = circuit::apply(on->circuit, Json::parse(R"({"op":"setChip","column":8,"board":null})"));
            require(off);
            check(!off->circuit.at("chip").contains("board"));
        });
    });
}};

const Scenario aSavedCircuitKeepsItsSupport{"A circuit saved with its format of breadboard and its board reads back the same", {"circuit", "board", "file"}, [] {
    auto description = circuit::builtinDescription("attiny424-demo");
    description["chip"]["board"] = "breakout-soic14";
    description["board"]["railSplit"] = true;
    const auto text = circuit::format(description);
    const auto read = circuit::parseDescription(text);
    require(read);
    checkEqual(*read, description);
    checkEqual(circuit::format(*read), text);
    check(text.contains("\"railSplit\": true"));
    check(text.contains("\"board\": \"breakout-soic14\""));
}};
