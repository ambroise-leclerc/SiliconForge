// Edit operations of a circuit (circuit::apply, ADR 0013): each operation, its refusals with their JSON Pointer, the
// all-or-none batch, and the identifiers of the wires.

#include "../support/JsonChecks.hpp"

#include <webfront/testing/Bdd.hpp>
#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/mcu/Registry.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

using namespace webfront::bdd;

using namespace siliconforge;
using Json = nlohmann::json;
using Kind = circuit::EditError::Kind;

namespace {
const std::filesystem::path sourceDir{SILICONFORGE_SOURCE_DIR};

Json demo() {
    return circuit::builtinDescription("arduino-demo");
}

/// The component of `circuit` whose id is `id`, null when there is none.
Json find(const Json& circuit, const std::string& id) {
    for (const auto* list : {"components", "wires"})
        for (const auto& entry : circuit.at(list))
            if (entry.value("id", "") == id)
                return entry;
    return nullptr;
}

/// Applies `operation` to the demonstration circuit and expects a refusal of `kind` at `path`.
void expectRefusal(const Json& operation, Kind kind, const std::string& path, const std::string& rule = "") {
    const auto edited = circuit::apply(demo(), operation);
    require(!edited);
    checkEqual(edited.error().kind, kind);
    checkEqual(edited.error().error.path, path);
    if (!rule.empty()) {
        const auto note = info(edited.error().error.message);
        check(edited.error().error.message.contains(rule));
    }
}
}  // namespace

const Scenario addPlacesAComponent{"add places a component, named after its type when no id is given", {"circuit", "edit"}, [] {
    given("the demonstration circuit", [&] {
        when("a green LED is added on two free holes", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"add","type":"led","at":{"anode":"h26","cathode":"h27"},"properties":{"color":"green"}})"));
            require(edited);
            then("it is named led-1, keeps the properties given and nothing else", [&] {
                checkEqual(edited->created, std::vector<std::string>{"led-1"});
                const auto led = find(edited->circuit, "led-1");
                checkEqual(led.at("type"), "led");
                checkEqual(led.at("at"), Json{{"anode", "h26"}, {"cathode", "h27"}});
                checkEqual(led.at("properties"), Json{{"color", "green"}});
                checkEqual(edited->circuit.at("components").size(), 8);
            });
            then("a second one takes the next free number, and an explicit id is kept", [&] {
                const auto second = circuit::apply(edited->circuit, Json::parse(R"({"op":"add","type":"led","at":{"anode":"h28","cathode":"h29"}})"));
                require(second);
                checkEqual(second->created, std::vector<std::string>{"led-2"});
                const auto named = circuit::apply(edited->circuit, Json::parse(R"({"op":"add","id":"status","type":"led","at":{"anode":"h28","cathode":"h29"}})"));
                require(named);
                checkEqual(named->created, std::vector<std::string>{"status"});
            });
        });
        when("the type is unknown, a hole is taken, a property is out of bounds or the operation is malformed", [&] {
            then("each refusal names its JSON Pointer", [&] {
                expectRefusal(Json::parse(R"({"op":"add","type":"flux","at":{"a":"h26"}})"), Kind::UnknownType, "/type", "flux");
                expectRefusal(Json::parse(R"({"op":"add","type":"led","at":{"anode":"h22","cathode":"h23"}})"), Kind::Invalid, "/components/7/at/anode",
                              "Hole already used: h22");
                expectRefusal(Json::parse(R"({"op":"add","type":"led","at":{"anode":"h26","cathode":"h27"},"properties":{"forwardVoltage":9}})"), Kind::Invalid,
                              "/components/7/properties/forwardVoltage", "out of bounds");
                expectRefusal(Json::parse(R"({"op":"add","type":"led"})"), Kind::Invalid, "/at");
                expectRefusal(Json::parse(R"({"op":"add","type":"led","at":{"anode":"h26","cathode":"h27"},"id":"Bad id"})"), Kind::Invalid, "/id");
                expectRefusal(Json::parse(R"({"op":"add","id":"r-d13","type":"led","at":{"anode":"h26","cathode":"h27"}})"), Kind::Invalid, "/components/7/id",
                              "Duplicate");
            });
        });
    });
}};

const Scenario removeTakesComponentsAndWires{"remove takes components and wires away, and the other wires keep their ids", {"circuit", "edit"}, [] {
    given("the demonstration circuit, whose wires are numbered from 1", [&] {
        when("led-d13 and wire-2 are removed", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"remove","ids":["led-d13","wire-2"]})"));
            require(edited);
            then("they are gone, and wire-3 is still wire-3", [&] {
                checkEqual(find(edited->circuit, "led-d13"), nullptr);
                checkEqual(find(edited->circuit, "wire-2"), nullptr);
                checkEqual(edited->circuit.at("wires").size(), 10);
                checkEqual(edited->circuit.at("wires")[1].at("id"), "wire-3");
                checkEqual(edited->circuit.at("wires")[1].at("from"), "i14");
                check(edited->created.empty());
            });
        });
        when("an id is unknown or the list is malformed", [&] {
            then("the refusal names the id or the field", [&] {
                expectRefusal(Json::parse(R"({"op":"remove","ids":["led-d13","flux"]})"), Kind::UnknownComponent, "/ids/1", "flux");
                expectRefusal(Json::parse(R"({"op":"remove","ids":[]})"), Kind::Invalid, "/ids");
                expectRefusal(Json::parse(R"({"op":"remove","id":"led-d13"})"), Kind::Invalid, "/ids");
            });
        });
    });
}};

const Scenario moveChangesTerminals{"move changes the holes of terminals, as circuit::move does", {"circuit", "edit"}, [] {
    given("the demonstration circuit", [&] {
        when("one end of r-d13 and one end of wire-7 move", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"batch","operations":[
                {"op":"move","id":"r-d13","holes":{"b":"h20"}},
                {"op":"move","id":"wire-7","holes":{"from":"b10"}}]})"));
            require(edited);
            then("the other ends stay", [&] {
                checkEqual(find(edited->circuit, "r-d13").at("at"), Json{{"a", "h15"}, {"b", "h20"}});
                checkEqual(find(edited->circuit, "wire-7").at("from"), "b10");
                checkEqual(find(edited->circuit, "wire-7").at("to"), "b4");
            });
        });
        when("the id, a terminal or a hole is wrong, or the hole is taken", [&] {
            then("each refusal names its JSON Pointer", [&] {
                expectRefusal(Json::parse(R"({"op":"move","id":"flux","holes":{"a":"h1"}})"), Kind::UnknownComponent, "/id");
                expectRefusal(Json::parse(R"({"op":"move","id":"r-d13","holes":{"gate":"h1"}})"), Kind::Invalid, "/holes/gate", "Unknown terminal");
                expectRefusal(Json::parse(R"({"op":"move","id":"wire-1","holes":{"color":"h1"}})"), Kind::Invalid, "/holes/color", "Unknown terminal");
                expectRefusal(Json::parse(R"({"op":"move","id":"r-d13","holes":{"b":"zz"}})"), Kind::Invalid, "/holes/b");
                expectRefusal(Json::parse(R"({"op":"move","id":"wire-1","holes":{"from":"h22"}})"), Kind::Invalid, "/wires/0/from", "Hole already used: h22");
                expectRefusal(Json::parse(R"({"op":"move","id":"led-d13","holes":{"cathode":"f26"}})"), Kind::Invalid, "/components/2/at");
            });
        });
    });
}};

const Scenario setPropertyChangesAValue{"setProperty sets a property of a component, or the color of a wire", {"circuit", "edit"}, [] {
    given("the demonstration circuit", [&] {
        when("the resistance of r-d13 and the color of wire-1 change", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"batch","operations":[
                {"op":"setProperty","id":"r-d13","name":"resistance","value":4700},
                {"op":"setProperty","id":"wire-1","name":"color","value":"green"}]})"));
            require(edited);
            then("the values are in the circuit", [&] {
                checkEqual(find(edited->circuit, "r-d13").at("properties").at("resistance"), 4700);
                checkEqual(find(edited->circuit, "wire-1").at("color"), "green");
            });
        });
        when("the id or the property is unknown, the value out of bounds or of the wrong kind", [&] {
            then("each refusal names its JSON Pointer", [&] {
                expectRefusal(Json::parse(R"({"op":"setProperty","id":"flux","name":"resistance","value":1})"), Kind::UnknownComponent, "/id");
                expectRefusal(Json::parse(R"({"op":"setProperty","id":"r-d13","name":"gain","value":1})"), Kind::Invalid, "/name", "Unknown property");
                expectRefusal(Json::parse(R"({"op":"setProperty","id":"r-d13","name":"resistance","value":0})"), Kind::Invalid, "/components/1/properties/resistance",
                              "out of bounds");
                expectRefusal(Json::parse(R"({"op":"setProperty","id":"led-d13","name":"color","value":"pink"})"), Kind::Invalid, "/components/2/properties/color",
                              "allowed values");
                expectRefusal(Json::parse(R"({"op":"setProperty","id":"wire-1","name":"length","value":3})"), Kind::Invalid, "/name", "color");
                expectRefusal(Json::parse(R"({"op":"setProperty","id":"wire-1","name":"color","value":3})"), Kind::Invalid, "/value");
                expectRefusal(Json::parse(R"({"op":"setProperty","id":"r-d13","name":"resistance","value":{"ohms":1}})"), Kind::Invalid, "/value");
            });
        });
    });
}};

const Scenario addWireLinksTwoHoles{"addWire links two holes and names the wire", {"circuit", "edit"}, [] {
    given("the demonstration circuit, with eleven wires", [&] {
        when("a wire is added", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"addWire","from":"h28","to":"T-28","color":"black"})"));
            require(edited);
            then("it is wire-12, with its color", [&] {
                checkEqual(edited->created, std::vector<std::string>{"wire-12"});
                checkEqual(find(edited->circuit, "wire-12"), Json{{"id", "wire-12"}, {"from", "h28"}, {"to", "T-28"}, {"color", "black"}});
            });
            then("after wire-2 is removed, the next wire takes the free name wire-2, and wire-12 stays", [&] {
                const auto removed = circuit::apply(edited->circuit, Json::parse(R"({"op":"remove","ids":["wire-2"]})"));
                require(removed);
                const auto again = circuit::apply(removed->circuit, Json::parse(R"({"op":"addWire","from":"h26","to":"T-26"})"));
                require(again);
                checkEqual(again->created, std::vector<std::string>{"wire-2"});
                checkEqual(find(again->circuit, "wire-12").at("from"), "h28");
            });
        });
        when("a hole is taken, the wire too long, or an end malformed", [&] {
            then("each refusal names its JSON Pointer", [&] {
                expectRefusal(Json::parse(R"({"op":"addWire","from":"h22","to":"T-28"})"), Kind::Invalid, "/wires/11/from", "Hole already used: h22");
                expectRefusal(Json::parse(R"({"op":"addWire","from":"a1","to":"a28"})"), Kind::Invalid, "/wires/11", "longer than");
                expectRefusal(Json::parse(R"({"op":"addWire","from":"h28"})"), Kind::Invalid, "/to");
                expectRefusal(Json::parse(R"({"op":"addWire","from":"h28","to":"Z9"})"), Kind::Invalid, "/to");
            });
        });
    });
}};

const Scenario aBatchIsAllOrNone{"A batch is all or none, and validated on its final state only", {"circuit", "edit"}, [] {
    given("two resistors, r-d13 on h15-h22 and r-d6 on c17-c24", [&] {
        const auto swap = Json::parse(R"({"op":"batch","operations":[
            {"op":"move","id":"r-d13","holes":{"a":"c17","b":"c24"}},
            {"op":"move","id":"r-d6","holes":{"a":"h15","b":"h22"}}]})");
        when("they swap their holes in one batch", [&] {
            const auto edited = circuit::apply(demo(), swap);
            require(edited);
            then("each one is where the other was", [&] {
                checkEqual(find(edited->circuit, "r-d13").at("at"), Json{{"a", "c17"}, {"b", "c24"}});
                checkEqual(find(edited->circuit, "r-d6").at("at"), Json{{"a", "h15"}, {"b", "h22"}});
            });
        });
        when("they swap in two separate operations", [&] {
            then("the first one fails", [&] {
                expectRefusal(swap.at("operations")[0], Kind::Invalid, "/components/3/at/a", "Hole already used: c17");
            });
        });
        when("the third operation of a batch fails", [&] {
            const auto original = demo();
            const auto edited   = circuit::apply(original, Json::parse(R"({"op":"batch","operations":[
                {"op":"add","type":"led","at":{"anode":"h26","cathode":"h27"}},
                {"op":"addWire","from":"h28","to":"T-28"},
                {"op":"remove","ids":["flux"]}]})"));
            then("the refusal points in the batch, and nothing was created", [&] {
                require(!edited);
                checkEqual(edited.error().kind, Kind::UnknownComponent);
                checkEqual(edited.error().error.path, "/operations/2/ids/0");
                checkEqual(original, demo());
            });
        });
        when("a batch adds a component and wires it with the ids it created", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"batch","operations":[
                {"op":"add","type":"led","at":{"anode":"h26","cathode":"h27"}},
                {"op":"setProperty","id":"led-1","name":"color","value":"blue"},
                {"op":"addWire","from":"j27","to":"T-27"}]})"));
            require(edited);
            then("the ids come in order", [&] {
                checkEqual(edited->created, std::vector<std::string>{"led-1", "wire-12"});
                checkEqual(find(edited->circuit, "led-1").at("properties").at("color"), "blue");
            });
        });
    });
}};

const Scenario anUnknownOperationIsRefused{"An unknown or malformed operation is refused with its JSON Pointer, never thrown", {"circuit", "edit"}, [] {
    expectRefusal(Json::parse(R"({"op":"fly"})"), Kind::UnknownOperation, "/op", "fly");
    expectRefusal(Json::parse(R"({"id":"r-d13"})"), Kind::UnknownOperation, "/op");
    expectRefusal(Json::parse(R"({"op":"batch","operations":[{"op":"remove","ids":["xtal"]},{"op":"flip"}]})"), Kind::UnknownOperation, "/operations/1/op",
                  "flip");
    expectRefusal(Json::parse(R"({"op":"batch","operations":[{"op":"remove","ids":["xtal"]},{"op":"move","id":"r-d13"}]})"), Kind::Invalid,
                  "/operations/1/holes");
    expectRefusal(Json::parse(R"({"op":"move","id":"r-d13","holes":{"a":"h1"},"extra":1})"), Kind::Invalid, "/extra");
    expectRefusal(Json::parse(R"([1, 2])"), Kind::Invalid, "");
    const auto none = circuit::apply(nullptr, Json::parse(R"({"op":"remove","ids":["xtal"]})"));
    require(!none);
    checkEqual(none.error().kind, Kind::Invalid);
}};

const Scenario wiresKeepTheirIdentifiers{"Wires get identifiers when they are read, and keep them", {"circuit", "edit"}, [] {
    given("a circuit with a component named wire-1 and two wires without id", [&] {
        auto circuit                                       = demo();
        circuit.at("wires")                                = Json::array({circuit.at("wires")[0], circuit.at("wires")[1]});
        circuit.at("wires")[0].erase("id");
        circuit.at("wires")[1].erase("id");
        circuit.at("components")[0]["id"]                  = "wire-1";
        const auto parsed                                  = circuit::parseDescription(circuit.dump());
        require(parsed);
        then("every identifier is distinct, wire-1 is the component and the second wire stays wire-2", [&] {
            checkEqual(parsed->at("components")[0].at("type"), "crystal");
            checkEqual(parsed->at("wires")[0].at("id"), "wire-3");
            checkEqual(parsed->at("wires")[1].at("id"), "wire-2");
            const auto moved = circuit::move(*parsed, "wire-1", {{"a", "d16"}, {"b", "d17"}});
            require(moved);
            checkEqual(moved->at("components")[0].at("at").at("a"), "d16");
        });
    });
    given("two equal explicit identifiers", [&] {
        auto circuit                    = demo();
        circuit.at("wires")[3]["id"]    = "r-d13";
        const auto valid                = circuit::validateCircuit(circuit);
        require(!valid);
        checkEqual(valid.error().path, "/wires/3/id");
        circuit.at("wires")[3]["id"]    = "wire-1";
        const auto twice                = circuit::validateCircuit(circuit);
        require(!twice);
        checkEqual(twice.error().path, "/wires/3/id");
    });
    given("every committed circuit", [&] {
        then("it reads back as written, apart from the ids of its wires", [&] {
            for (const auto& name : circuit::builtinNames()) {
                const auto note = info(name);
                std::ifstream input{sourceDir / "circuits" / (name + ".json")};
                if (!input)
                    continue;  // Embedded from a file of the working copy that is not committed.
                const auto file   = Json::parse(std::string{std::istreambuf_iterator<char>{input}, {}});
                auto       loaded = circuit::loadDescription(sourceDir / "circuits" / (name + ".json"));
                require(loaded);
                for (std::size_t i = 0; i < loaded->at("wires").size(); ++i) {
                    checkEqual(loaded->at("wires")[i].at("id"), file.at("wires")[i].value("id", "wire-" + std::to_string(i + 1)));
                    loaded->at("wires")[i].erase("id");
                }
                checkEqual(*loaded, file);
                checkEqual(circuit::builtinDescription(name), *circuit::loadDescription(sourceDir / "circuits" / (name + ".json")));
            }
        });
    });
}};

const Scenario theArbitraryWaveOfAGeneratorCanBeCarried{"The arbitrary wave of a generator can be carried to the circuit rebuilt for an edit", {"circuit", "edit"}, [] {
    auto device  = mcu::create("atmega328p");
    auto first   = circuit::Circuit::create(circuit::builtinDescription("generator-demo"));
    require(first);
    require((*first)->attach(*device));
    const std::vector<double> samples{0.0, 1.0, 2.0, 3.0};
    checkEqual((*first)->programmed("gbf"), std::vector<double>{});
    require(!(*first)->program("gbf", samples, 0.01));
    checkEqual((*first)->programmed("gbf"), samples);
    checkEqual((*first)->programmed("r-d13"), std::vector<double>{});
    (*first)->detach();
    auto second = circuit::Circuit::create(circuit::builtinDescription("generator-demo"));
    require(second);
    require((*second)->attach(*device));
    checkEqual((*second)->programmed("gbf"), std::vector<double>{});
    require(!(*second)->program("gbf", (*first)->programmed("gbf"), *(*first)->state("gbf", "period")));
    checkEqual((*second)->programmed("gbf"), samples);
    checkEqual((*second)->state("gbf", "waveform"), 3.0);
}};

const Scenario setChipSlidesTheChip{"setChip slides the chip, and a leg may not land on a taken hole", {"circuit", "edit"}, [] {
    given("the demonstration circuit, its chip from column 6 to 19", [&] {
        when("the chip slides one column to the left", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"setChip","column":5})"));
            then("it is there, and the components stay", [&] {
                require(edited);
                checkEqual(edited->circuit.at("chip").at("column"), 5);
                checkEqual(find(edited->circuit, "r-d13").at("at"), find(demo(), "r-d13").at("at"));
            });
        });
        when("a leg would land on a lead, or the chip would leave the board", [&] {
            then("it is refused on /chip/column, naming the hole and what takes it", [&] {
                auto taken = demo();
                taken.at("components")[1]["at"] = {{"a", "f20"}, {"b", "f22"}};  // Next to the last leg of the chip, D13 moved.
                taken.at("components")[2]["at"] = {{"anode", "g22"}, {"cathode", "g23"}};
                require(circuit::validateCircuit(taken));
                const auto refused = circuit::apply(taken, Json::parse(R"({"op":"setChip","column":7})"));
                require(!refused);
                checkEqual(refused.error().error.path, "/chip/column");
                check(refused.error().error.message.contains("f20, taken by r-d13"));
                expectRefusal(Json::parse(R"({"op":"setChip","column":20})"), Kind::Invalid, "/chip/column", "does not fit");
                expectRefusal(Json::parse(R"({"op":"setChip","column":0})"), Kind::Invalid, "/column");
            });
        });
    });
}};

const Scenario setViewKeepsDrawingHints{"setView keeps where the user left a display plate, in the circuit", {"circuit", "edit"}, [] {
    given("the demonstration circuit, whose LED is drawn with an offset", [&] {
        when("an offset is set on r-d13, and the one of led-d13 is removed", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"batch","operations":[
                {"op":"setView","id":"r-d13","view":{"offset":[0,120]}},
                {"op":"setView","id":"led-d13","view":{"offset":null}}]})"));
            require(edited);
            then("the first is there, and the second has no view left", [&] {
                checkEqual(find(edited->circuit, "r-d13").at("view"), Json{{"offset", {0, 120}}});
                check(!find(edited->circuit, "led-d13").contains("view"));
            });
        });
        when("the id is unknown or the view empty", [&] {
            then("it is refused", [&] {
                expectRefusal(Json::parse(R"({"op":"setView","id":"flux","view":{"offset":[0,1]}})"), Kind::UnknownComponent, "/id");
                expectRefusal(Json::parse(R"({"op":"setView","id":"r-d13","view":{}})"), Kind::Invalid, "/view");
            });
        });
    });
}};

const Scenario rotateTurnsPartsByQuarterTurns{"rotate turns parts by quarter turns, and refuses what would leave the board or land on a taken hole", {"circuit", "edit"}, [] {
    given("the demonstration circuit", [&] {
        when("a wire turns four times by a quarter turn around its first end", [&] {
            auto circuit = demo();
            std::vector<Json> seen;
            for (int turn = 0; turn < 4; ++turn) {
                auto edited = circuit::apply(circuit, Json::parse(R"({"op":"rotate","ids":["wire-10"],"quarterTurns":1})"));
                require(edited);
                circuit = std::move(edited->circuit);
                seen.push_back(find(circuit, "wire-10"));
            }
            then("it went through the four directions and came back to its holes", [&] {
                // From j4 to T+4, one row up: then east, south, west, and up again.
                checkEqual(seen[0].at("to"), "j5");
                checkEqual(seen[1].at("to"), "i4");
                checkEqual(seen[2].at("to"), "j3");
                checkEqual(seen[3].at("to"), "T+4");
                checkEqual(find(circuit, "wire-10"), find(demo(), "wire-10"));
            });
        });
        when("the potentiometer, a fixed footprint, turns by a quarter turn around its first terminal", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"rotate","ids":["pot-a0"],"quarterTurns":1})"));
            then("its terminals go down the column and it records its rotation", [&] {
                require(edited);
                checkEqual(find(edited->circuit, "pot-a0").at("at"), Json{{"a", "g2"}, {"wiper", "f2"}, {"b", "e2"}});
                checkEqual(find(edited->circuit, "pot-a0").at("rotation"), 90);
                const auto back = circuit::apply(edited->circuit, Json::parse(R"({"op":"rotate","ids":["pot-a0"],"quarterTurns":-1})"));
                require(back);
                checkEqual(find(back->circuit, "pot-a0"), find(demo(), "pot-a0"));
            });
        });
        when("a turn leaves the board, lands on a taken hole, or the part may not turn", [&] {
            then("each refusal names its JSON Pointer", [&] {
                expectRefusal(Json::parse(R"({"op":"rotate","ids":["pot-a0"],"quarterTurns":2})"), Kind::Invalid, "/ids/0", "off the board");
                expectRefusal(Json::parse(R"({"op":"rotate","ids":["r-d13"],"quarterTurns":1})"), Kind::Invalid, "/ids/0", "half turns only");
                expectRefusal(Json::parse(R"({"op":"rotate","ids":["flux"],"quarterTurns":1})"), Kind::UnknownComponent, "/ids/0");
                expectRefusal(Json::parse(R"({"op":"rotate","ids":["r-d13"],"quarterTurns":4})"), Kind::Invalid, "/quarterTurns");
                expectRefusal(Json::parse(R"({"op":"rotate","ids":["pot-a0","pot-a0"],"quarterTurns":1})"), Kind::Invalid, "/ids");
                // Half a turn around h15 brings the other end of r-d13 to h8, which is free.
                const auto half = circuit::apply(demo(), Json::parse(R"({"op":"rotate","ids":["r-d13"],"quarterTurns":2})"));
                require(half);
                checkEqual(find(half->circuit, "r-d13").at("at"), Json{{"a", "h15"}, {"b", "h8"}});
                auto taken                      = demo();
                taken.at("components")[5]["at"] = {{"a", "e4"}, {"b", "e2"}};  // The button where the potentiometer would turn
                require(circuit::validateCircuit(taken));
                const auto refused = circuit::apply(taken, Json::parse(R"({"op":"rotate","ids":["pot-a0"],"quarterTurns":1})"));
                require(!refused);
                checkEqual(refused.error().error.path, "/components/6/at/b");
                check(refused.error().error.message.contains("Hole already used"));
            });
        });
        when("a display, which may not turn, is given a rotation", [&] {
            then("the circuit is refused on that rotation", [&] {
                auto circuit = circuit::builtinDescription("seven-segment");
                circuit.at("components")[1]["rotation"] = 90;
                const auto valid = circuit::validateCircuit(circuit);
                require(!valid);
                checkEqual(valid.error().path, "/components/1/rotation");
                auto dipole                             = demo();
                dipole.at("components")[1]["rotation"]  = 90;
                checkEqual(circuit::validateCircuit(dipole).error().path, "/components/1/rotation");
            });
        });
        when("a group turns", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"rotate","ids":["led-d13","wire-5"],"quarterTurns":2})"));
            then("it turns around its centre, rounded to a hole", [&] {
                require(edited);
                // led-d13 f22-f23 and wire-5 j23-T-23: centre column 23, row h (rounded); half a turn swaps the sides.
                checkEqual(find(edited->circuit, "led-d13").at("at"), Json{{"anode", "j24"}, {"cathode", "j23"}});
            });
        });
    });
}};

const Scenario renameChangesTheIdOfAPart{"rename changes the id of a component or a wire, never to one that is taken", {"circuit", "edit"}, [] {
    given("the demonstration circuit", [&] {
        when("led-d13 is renamed status-led", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"rename","id":"led-d13","to":"status-led"})"));
            require(edited);
            then("the LED keeps its place, type and properties under its new id, and the old one is gone", [&] {
                auto expected  = find(demo(), "led-d13");
                expected["id"] = "status-led";
                checkEqual(find(edited->circuit, "status-led"), expected);
                checkEqual(find(edited->circuit, "led-d13"), Json(nullptr));
                checkEqual(edited->circuit.at("components").size(), demo().at("components").size());
                checkEqual(edited->created, std::vector<std::string>{});
                checkEqual(edited->renamed, std::map<std::string, std::string>{{"led-d13", "status-led"}});
            });
        });
        when("a batch renames a part twice, and another one there and back", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"batch","operations":[
                {"op":"rename","id":"r-d13","to":"r-1"}, {"op":"rename","id":"r-1","to":"r-led"},
                {"op":"rename","id":"r-d6","to":"r-2"}, {"op":"rename","id":"r-2","to":"r-d6"}]})"));
            require(edited);
            then("only the first is renamed, from its first id to its last", [&] {
                checkEqual(edited->renamed, std::map<std::string, std::string>{{"r-d13", "r-led"}});
            });
        });
        when("a batch removes a part, adds another under its id and renames the new one", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"batch","operations":[{"op":"remove","ids":["r-d13"]},
                {"op":"add","id":"r-d13","type":"resistor","at":{"a":"h15","b":"h22"}}, {"op":"rename","id":"r-d13","to":"r-new"}]})"));
            require(edited);
            then("nothing is renamed: the new part is not the one removed", [&] {
                checkEqual(edited->renamed, std::map<std::string, std::string>{});
            });
        });
        when("a batch adds a part and renames it", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"batch","operations":[
                {"op":"add","type":"led","at":{"anode":"h26","cathode":"h27"}}, {"op":"rename","id":"led-1","to":"status-led"}]})"));
            require(edited);
            then("it is created under its last id, and renamed from nothing", [&] {
                checkEqual(edited->created, std::vector<std::string>{"status-led"});
                checkEqual(edited->renamed, std::map<std::string, std::string>{});
            });
        });
        when("a batch renames a part, removes it, adds another under that id and renames the new one", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"batch","operations":[
                {"op":"rename","id":"r-d13","to":"r-1"}, {"op":"remove","ids":["r-1"]},
                {"op":"add","id":"r-1","type":"resistor","at":{"a":"h15","b":"h22"}}, {"op":"rename","id":"r-1","to":"r-2"}]})"));
            require(edited);
            then("the new part is not taken for the one removed", [&] {
                checkEqual(edited->renamed, std::map<std::string, std::string>{});
            });
        });
        when("a wire is renamed, then set in the same batch under its new id", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"batch","operations":[
                {"op":"rename","id":"wire-2","to":"ground"},
                {"op":"setProperty","id":"ground","name":"color","value":"blue"}]})"));
            require(edited);
            then("the wire carries both", [&] {
                const auto wire = find(edited->circuit, "ground");
                checkEqual(wire.at("from"), "a13");
                checkEqual(wire.at("color"), "blue");
            });
        });
        when("a part is renamed to its own id", [&] {
            const auto edited = circuit::apply(demo(), Json::parse(R"({"op":"rename","id":"r-d13","to":"r-d13"})"));
            then("nothing changes", [&] {
                require(edited);
                checkEqual(edited->circuit, demo());
            });
        });
        when("the new id is taken by a component or a wire, malformed, or the part unknown", [&] {
            then("it is refused, located in the operation", [&] {
                expectRefusal(Json::parse(R"({"op":"rename","id":"led-d13","to":"r-d13"})"), Kind::Invalid, "/to", "The id r-d13 is taken");
                expectRefusal(Json::parse(R"({"op":"rename","id":"led-d13","to":"wire-3"})"), Kind::Invalid, "/to", "taken");
                expectRefusal(Json::parse(R"({"op":"rename","id":"led-d13","to":"Status LED"})"), Kind::Invalid, "/to");
                expectRefusal(Json::parse(R"({"op":"rename","id":"led-d13"})"), Kind::Invalid, "/to");
                expectRefusal(Json::parse(R"({"op":"rename","id":"flux","to":"capacitor"})"), Kind::UnknownComponent, "/id");
            });
        });
    });
}};

const Scenario anEmptyCircuitHoldsTheChipAlone{"An empty circuit holds the chip alone, centred on a board long enough for it", {"circuit", "edit"}, [] {
    for (const auto* mcu : {"atmega328p", "attiny424", "atmega2560"}) {
        const auto note    = info(mcu);
        const auto circuit = circuit::empty(mcu, 60);
        require(circuit);
        check(circuit::validateCircuit(*circuit).has_value());
        check(circuit->at("components").empty());
        check(circuit->at("wires").empty());
        checkEqual(circuit->at("chip").at("mcu"), mcu);
        checkEqual(circuit->at("name"), "Untitled circuit");
    }
    checkEqual(circuit::empty("atmega328p", 30)->at("chip").at("column"), 9);  // 14 legs a side, 8 free columns before
    const auto short_ = circuit::empty("atmega2560", 30);
    require(!short_);
    checkEqual(short_.error().path, "/board/columns");
    checkEqual(circuit::empty("no-such-mcu", 30).error().path, "/chip/mcu");
    // A chip described by the user, with the package it has.
    const auto byUser = circuit::empty("my-chip", 30, "Mine", 28);
    require(byUser);
    checkEqual(byUser->at("chip").at("mcu"), "my-chip");
    checkEqual(byUser->at("chip").at("column"), 9);
    // A first edit starts from it.
    const auto edited = circuit::apply(*circuit::empty("atmega328p", 30, "Blink"), Json::parse(R"({"op":"add","type":"led","at":{"anode":"h26","cathode":"h27"}})"));
    require(edited);
    checkEqual(edited->circuit.at("name"), "Blink");
}};
