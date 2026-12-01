// Starting from nothing and saving (#126): the empty circuit of each chip, the text of a saved circuit, the name of a
// circuit, and the starters of the empty state placed by the names of their pins.

#include "../support/JsonChecks.hpp"

#include <webfront/testing/Bdd.hpp>
#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/mcu/Registry.hpp>
#include <siliconforge/mcu/Description.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

using namespace webfront::bdd;

using namespace siliconforge;
using Json = nlohmann::json;

namespace {
const std::filesystem::path sourceDir{SILICONFORGE_SOURCE_DIR};

/// The text of a file of the sources, with "\n" line ends whatever the checkout made of them.
std::string readText(const std::filesystem::path& path) {
    std::ifstream in{path, std::ios::binary};
    std::string   text{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    std::erase(text, '\r');
    return text;
}

/// The package of a chip of the catalog, as Mcu::chipJson gives it.
Json packageOf(const std::string& mcu) {
    return mcu::builtinDescription(mcu).at("package");
}

Json starter(const std::string& id) {
    for (const auto& [name, description] : circuit::builtinStarters())
        if (name == id)
            return description;
    return nullptr;
}

/// The circuit a starter builds on the empty circuit of `mcu`, on a board of `columns` columns.
Json built(const std::string& id, const std::string& mcu, unsigned columns) {
    const auto empty     = circuit::empty(mcu, columns, "Starter");
    const auto operation = circuit::placeStarter(starter(id), *empty, packageOf(mcu));
    require(operation);
    const auto edited = circuit::apply(*empty, *operation);
    require(edited);
    return edited->circuit;
}

Json part(const Json& circuit, const std::string& id) {
    for (const auto& entry : circuit.at("components"))
        if (entry.at("id") == id)
            return entry;
    return nullptr;
}
}  // namespace

const Scenario anEmptyCircuitIsValidForEveryChip{"An empty circuit is valid for each chip of the catalog, and a board too short for its package is refused",
                                                 {"circuit", "file"}, [] {
    for (const auto* mcu : {"atmega328p", "attiny424", "atmega2560"}) {
        const auto note    = info(mcu);
        const auto circuit = circuit::empty(mcu, 60, "Untitled circuit");
        require(circuit);
        check(circuit::validateCircuit(*circuit).has_value());
        checkEqual(circuit->at("components").size(), 0U);
        checkEqual(circuit->at("wires").size(), 0U);
        // The chip is centred: as many free columns on each side, give or take one.
        const auto pins  = mcu::builtinDescription(mcu).at("package").at("pins").size();
        const auto first = circuit->at("chip").at("column").get<unsigned>();
        const auto after = 60U - (first - 1U) - static_cast<unsigned>(pins / 2);
        check(first - 1U == after || first == after);
    }
    const auto refused = circuit::empty("atmega2560", 49);
    require(!refused);
    checkEqual(refused.error().path, "/board/columns");
    check(refused.error().message.contains("50 to 512"));
}};

const Scenario theEditorSavesInTheStyleOfTheCircuitsOfTheRepository{"The editor saves a circuit in the style of the circuits of circuits/, and reads each of them back the same",
                                                                    {"circuit", "file"}, [] {
    // These were written by hand in that style before the editor existed: their text is what it saves for them.
    for (const auto* name : {"arduino-demo", "attiny424-demo", "atmega2560-demo", "led-buttons"}) {
        const auto note = info(name);
        checkEqual(circuit::format(circuit::builtinDescription(name)), readText(sourceDir / "circuits" / (std::string{name} + ".json")));
    }
    for (const auto& name : circuit::builtinNames()) {
        const auto note = info(name);
        const auto text = circuit::format(circuit::builtinDescription(name));
        const auto read = circuit::parseDescription(text);
        require(read);
        checkEqual(*read, circuit::builtinDescription(name));
        checkEqual(circuit::format(*read), text);
    }
}};

const Scenario aSavedCircuitReadsBackTheSame{"A saved circuit reads back the same, and saving it again does not change a byte", {"circuit", "file"}, [] {
    given("a circuit edited by every operation that adds something: parts, wires with and without ids", [&] {
        auto circuit = built("blink", "atmega328p", 30);
        circuit      = circuit::apply(circuit, Json::parse(R"({"op":"batch","operations":[
            {"op":"add","type":"potentiometer","at":{"a":"b2","wiper":"b3","b":"b4"},"properties":{"resistance":4700}},
            {"op":"addWire","id":"supply","from":"a2","to":"B+2","color":"red"},
            {"op":"setView","id":"led-d13","view":{"offset":[16,-40]}},
            {"op":"setName","name":"Blink, été"}]})")).value().circuit;
        const auto text = circuit::format(circuit);
        then("it is valid and holds the same circuit", [&] {
            const auto read = circuit::parseDescription(text);
            require(read);
            checkEqual(*read, circuit);
            checkEqual(read->at("name"), "Blink, été");
        });
        then("saving what was read gives the same bytes", [&] {
            checkEqual(circuit::format(*circuit::parseDescription(text)), text);
        });
        then("two spaces, the keys in the order of the schema, a part per line, no wire id that reading gives again", [&] {
            const auto at = [&](std::string_view what) { return text.find(what); };
            check(text.starts_with("{\n  \"formatVersion\": 1,\n  \"name\": \"Blink, été\",\n  \"board\": {\"type\": \"breadboard\", \"columns\": 30},\n"));
            check(at("\"chip\"") < at("\"components\"") && at("\"components\"") < at("\"wires\""));
            check(text.contains(R"(    {"id": "r-d13", "type": "resistor", "at": {"a": "h18", "b": "h25"}, "properties": {"resistance": 220}},)"));
            check(text.contains(R"("at": {"a": "b2", "wiper": "b3", "b": "b4"})"));  // The terminals in the order of the type
            check(text.contains(R"({"from": "j26", "to": "T-26", "color": "black"},)"));
            check(text.contains(R"({"id": "supply", "from": "a2", "to": "B+2", "color": "red"})"));
            check(text.ends_with("  ]\n}\n"));
        });
        then("a line holds 120 characters at most, a part too long for one line spreading over several", [&] {
            std::istringstream lines{text};
            for (std::string line; std::getline(lines, line);) {
                const auto characters = std::ranges::count_if(line, [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; });
                check(characters <= 120);
            }
        });
    });
}};

const Scenario aSavedFileOfTheEditorIsInTheRepository{"tests/data/saved-blink.json is what the editor saves for the Blink starter", {"circuit", "file"}, [] {
    // `siliconforge --circuit` reads that file in McuCliTests.cmake: a file saved by the editor runs from the command line.
    auto circuit    = built("blink", "atmega328p", 30);
    circuit["name"] = "Blink";
    checkEqual(circuit::format(circuit), readText(sourceDir / "tests" / "data" / "saved-blink.json"));
}};

const Scenario setNameRenamesTheCircuit{"setName changes the name of the circuit, and refuses an empty one", {"circuit", "edit"}, [] {
    const auto edited = circuit::apply(*circuit::empty("atmega328p", 30), Json::parse(R"({"op":"setName","name":"Night light"})"));
    require(edited);
    checkEqual(edited->circuit.at("name"), "Night light");
    for (const auto* name : {R"("")", R"("   ")"}) {
        const auto refused = circuit::apply(*circuit::empty("atmega328p", 30), Json::parse(std::string{R"({"op":"setName","name":)"} + name + "}"));
        require(!refused);
        checkEqual(refused.error().error.path, "/name");
    }
}};

const Scenario theStartersArePlacedByTheNamesOfTheirPins{"The starters are placed by the names of their pins, on the side of the chip each pin is on",
                                                         {"circuit", "file"}, [] {
    given("the ATmega328P on boards of 30 and 60 columns", [&] {
        then("the three starters come in their order", [&] {
            std::vector<std::string> ids;
            for (const auto& [id, description] : circuit::builtinStarters())
                ids.push_back(id);
            checkEqual(ids, std::vector<std::string>{"blink", "button-led", "analog-knob"});
        });
        for (const unsigned columns : {30U, 60U}) {
            const auto note  = info(std::to_string(columns) + " columns");
            const auto first = circuit::empty("atmega328p", columns)->at("chip").at("column").get<unsigned>();
            const auto hole  = [&](char row, int offset) { return std::string(1, row) + std::to_string(static_cast<int>(first) + offset); };
            then("Blink puts the resistor on the strip of D13 (pin 19, above the channel) and the LED after it", [&] {
                const auto circuit = built("blink", "atmega328p", columns);
                checkEqual(part(circuit, "r-d13").at("at"), Json{{"a", hole('h', 9)}, {"b", hole('h', 16)}});
                checkEqual(part(circuit, "led-d13").at("at"), Json{{"anode", hole('f', 16)}, {"cathode", hole('f', 17)}});
                checkEqual(circuit.at("wires")[0].at("to"), "T-" + std::to_string(first + 17));
            });
            then("Button + LED mirrors the rows for D2 (pin 4, below the channel)", [&] {
                const auto circuit = built("button-led", "atmega328p", columns);
                checkEqual(part(circuit, "button-d2").at("at"), Json{{"a", hole('c', 3 - 5)}, {"b", hole('c', 3 - 7)}});
                checkEqual(circuit.at("wires")[0].at("from"), hole('b', 3));
                checkEqual(circuit.at("wires")[1].at("to").get<std::string>().substr(0, 2), "B-");
            });
            then("Analog knob puts the potentiometer left of the chip, its wiper wired to A0", [&] {
                const auto circuit = built("analog-knob", "atmega328p", columns);
                checkEqual(part(circuit, "pot-a0").at("at").at("wiper"), hole('g', 5 - 10));
                checkEqual(circuit.at("wires")[0].at("from"), hole('i', 5));
            });
        }
    });
    given("the ATtiny424 and the ATmega2560, which have no pin named D13, D2, D9 or A0", [&] {
        for (const auto* mcu : {"attiny424", "atmega2560"})
            for (const auto& [id, description] : circuit::builtinStarters()) {
                const auto note    = info(std::string{mcu} + " " + id);
                const auto refused = circuit::placeStarter(description, *circuit::empty(mcu, 60), packageOf(mcu));
                require(!refused);
                checkEqual(refused.error().path, "/components/0/at/a");
                check(refused.error().message.starts_with("This microcontroller has no pin "));
            }
    });
    given("a board too short for a starter, or a circuit that has parts", [&] {
        const auto shortBoard = circuit::placeStarter(starter("blink"), *circuit::empty("atmega328p", 20), packageOf("atmega328p"));
        require(!shortBoard);
        check(shortBoard.error().message.contains("beyond the board"));
        const auto used = circuit::placeStarter(starter("blink"), built("analog-knob", "atmega328p", 30), packageOf("atmega328p"));
        require(!used);
        checkEqual(used.error().path, "/components");
    });
}};
