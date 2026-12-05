// Inputs and sensors (#132, ADR 0013): the changeover slide switch, the DIP switches, the matrix keypad, the photoresistor and
// the NTC thermistor, tested at the level of the component on a board (the elements are those of the model).

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/mcu/Registry.hpp>
#include <siliconforge/testing/Bench.hpp>

#include "../support/JsonChecks.hpp"

#include <webfront/testing/Bdd.hpp>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <string>

using namespace webfront::bdd;

using namespace siliconforge;
using namespace std::chrono_literals;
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
    const std::vector<std::vector<std::string>> labels{{"1", "2", "3", "A"}, {"4", "5", "6", "B"}, {"7", "8", "9", "C"}, {"*", "0", "#", "D"}};
    for (unsigned r = 0; r < 4; ++r)
        for (unsigned c = 0; c < 4; ++c) {
            const auto what = info(std::format("{} (row {}, column {})", labels[r][c], r + 1, c + 1));
            const auto key  = model->choice("pad", "key", labels[r][c]);
            require(key);
            require(model->set("pad", "key", *key));
            for (unsigned row = 0; row < 4; ++row)
                check(volts(*model, std::format("g{}", 25 + row).c_str()) == approx(row == r ? 5.0 : 0.0).margin(1e-3));
            require(model->set("pad", "key", 0.0));
        }
    check(!model->choice("pad", "key", "Z"));
    checkEqual(model->choice("pad", "key", "").value_or(-1), 0.0);
    check(!model->set("pad", "key", 1.5));
    check(!model->set("pad", "key", 17.0));
}};

const Scenario aKeypadLayoutIsFourRowsOfFourKeys{"A keypad names its keys by its layout, and refuses one that is not four rows of four different keys", {"circuit", "components"}, [] {
    auto empty = circuit::empty("atmega328p", 60, "Layout");
    require(empty);
    Json at = Json::object();
    for (unsigned i = 1; i <= 4; ++i) {
        at[std::format("r{}", i)] = std::format("f{}", 24 + i);
        at[std::format("c{}", i)] = std::format("f{}", 28 + i);
    }
    for (const auto* layout : {"123A/456B/789C", "1111/456B/789C/*0#D", "123A456B789C*0#D"}) {
        const auto note   = info(layout);
        auto       edited = circuit::apply(*empty, add("keypad-4x4", at, "pad", {{"layout", layout}}));
        if (edited) {
            const auto model = circuit::Circuit::create(edited->circuit);
            require(!model);
            checkEqual(model.error().path, std::string{"/components/0/properties/layout"});
        }
    }
    auto edited = circuit::apply(*empty, add("keypad-4x4", at, "pad", {{"layout", "abcd/efgh/ijkl/mnop"}}));
    require(edited);
    auto model = circuit::Circuit::create(edited->circuit);
    require(model);
    checkEqual((*model)->choice("pad", "key", "f").value_or(0), 6.0);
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

namespace {
/// An ATmega328P with `components` on a breadboard of 30 columns: D2 on the strip of column 5 unless wired elsewhere.
Json onTheUno(Json components, Json wires) {
    return {{"formatVersion", 1}, {"name", "Inputs"}, {"board", {{"type", "breadboard"}, {"columns", 30}}}, {"chip", {{"mcu", "atmega328p"}, {"column", 6}}},
            {"components", std::move(components)}, {"wires", std::move(wires)}};
}
Json jumper(const char* from, const char* to) { return {{"from", from}, {"to", to}, {"color", "yellow"}}; }
const auto firmwareDirectory = std::filesystem::path{SILICONFORGE_FIRMWARE_DIR};

/// A push button between D2 (PD2, pin 4, column 9 below the chip) and the ground.
Json aButtonOnD2(double bounce) {
    return onTheUno(Json::array({{{"id", "button"}, {"type", "push-button"}, {"at", {{"a", "c24"}, {"b", "c26"}}}, {"properties", {{"bounce", bounce}}}}}),
                    Json::array({jumper("b12", "B+12"), jumper("a13", "B-13"), jumper("a9", "a24"), jumper("a26", "B-26")}));
}

/// Presses the button once on a bench running input_probe.hex: when D2 changed, in cycles after the press, and the report.
struct Press {
    std::vector<Cycles> changes;
    std::string         serial;
};
Press pressOnce(testing::Bench& bench) {
    bench.load(firmwareDirectory / "input_probe.hex");
    bench.runFor(20ms);
    const auto before = bench.serial().output().size();
    const auto seen   = bench.transitions("D2").size();
    const auto start  = bench.mcu().cycles();
    require(bench.circuit().set("button", "pressed", 1.0));
    bench.runFor(90ms);
    Press result;
    for (std::size_t i = seen; i < bench.transitions("D2").size(); ++i)
        result.changes.push_back(bench.transitions("D2")[i].at - start);
    result.serial = bench.serial().output().substr(before);
    return result;
}
}  // namespace

const Scenario aBouncingContactIsReproducible{"A button with 5 ms of bounce changes several times within them, the same from one run to the next; a firmware needs to debounce it", {"circuit", "components", "bounce"}, [] {
    testing::Bench bench{mcu::create("atmega328p")};
    bench.attach(aButtonOnD2(5));
    const auto first = pressOnce(bench);
    const auto info1 = info(first.serial);
    then("several edges come within the 5 ms, and the pin rests low", [&] {
        check(first.changes.size() >= 3);
        check(first.changes.back() <= bench.mcu().clockHz() / 200);
        check(bench.pin("D2").state() == PinState::Low);
    });
    then("a firmware that counts the edges counts more than one, with a debounce of 10 ms exactly one", [&] {
        const auto at = first.serial.find("edges ");
        require(at != std::string::npos);
        int raw = 0, debounced = 0;
        require(std::sscanf(first.serial.c_str() + at, "edges %d %d", &raw, &debounced) == 2);
        check(raw > 1);
        checkEqual(debounced, 1);
    });
    then("the same run again gives the same transitions to the cycle", [&] {
        require(bench.circuit().set("button", "pressed", 0.0));
        bench.runFor(20ms);
        require(bench.circuit().restore("button", "pressed", 0.0));
        testing::Bench again{mcu::create("atmega328p")};
        again.attach(aButtonOnD2(5));
        const auto second = pressOnce(again);
        check(second.changes == first.changes);
    });
}};

const Scenario aContactWithoutBounceChangesOnce{"Without bounce a press is one edge, as before", {"circuit", "components", "bounce"}, [] {
    testing::Bench bench{mcu::create("atmega328p")};
    bench.attach(aButtonOnD2(0));
    const auto press = pressOnce(bench);
    checkEqual(press.changes.size(), std::size_t{1});
    check(press.serial.find("edges 1 1") != std::string::npos);
}};

const Scenario anEncoderPlaysTheQuadrature{"Three detents play twelve transitions in the order of the quadrature, and three back in the reverse order", {"circuit", "components", "encoder"}, [] {
    // a and b pulled up to the supply through 10 kohm, common to the ground.
    const auto description = onTheUno(Json::array({{{"id", "knob"}, {"type", "rotary-encoder"},
                                                    {"at", {{"a", "c23"}, {"common", "c24"}, {"b", "c25"}, {"sw1", "c26"}, {"sw2", "c27"}}}},
                                                    {{"id", "ra"}, {"type", "resistor"}, {"at", {{"a", "h23"}, {"b", "h19"}}}, {"properties", {{"resistance", 10000}}}},
                                                    {{"id", "rb"}, {"type", "resistor"}, {"at", {{"a", "g25"}, {"b", "g21"}}}, {"properties", {{"resistance", 10000}}}}}),
                                      Json::array({jumper("b12", "B+12"), jumper("a13", "B-13"), jumper("a24", "B-24"), jumper("j19", "T+19"), jumper("j21", "T+21"), jumper("e23", "f23"), jumper("e25", "f25")}));
    testing::Bench bench{mcu::create("atmega328p")};
    bench.attach(description);
    // A closed contact holds its pull-up resistor to the ground: read from the voltages every 100 us.
    const auto closed = [&] { return std::pair{volts(bench.circuit(), "a23") < 2.5, volts(bench.circuit(), "a25") < 2.5}; };
    const auto play = [&](double steps) {
        std::vector<std::pair<bool, bool>> seen{closed()};
        std::vector<Cycles>                when_;
        require(bench.circuit().set("knob", "steps", steps));
        for (int i = 0; i < 200; ++i) {
            bench.runFor(100us);
            if (closed() != seen.back()) {
                seen.push_back(closed());
                when_.push_back(bench.mcu().cycles());
            }
        }
        for (std::size_t i = 1; i < when_.size(); ++i)
            check(std::abs(static_cast<double>(when_[i] - when_[i - 1]) - 16000.0) <= 1600.0);
        seen.erase(seen.begin());
        return seen;
    };
    bench.load(firmwareDirectory / "blink.hex");
    const std::vector<std::pair<bool, bool>> detent{{true, false}, {true, true}, {false, true}, {false, false}};
    std::vector<std::pair<bool, bool>>       forwards, backwards;
    for (int i = 0; i < 3; ++i)
        forwards.insert(forwards.end(), detent.begin(), detent.end());
    for (int i = 0; i < 3; ++i)
        backwards.insert(backwards.end(), {{false, true}, {true, true}, {true, false}, {false, false}});
    check(play(3) == forwards);
    check(play(0) == backwards);
    check(!bench.circuit().set("knob", "steps", 0.5));
}};

const Scenario aRestoreEndsTheTurnUnderWay{"An encoder restored in the middle of a turn starts the next one at once", {"circuit", "components", "encoder"}, [] {
    const auto description = onTheUno(Json::array({{{"id", "knob"}, {"type", "rotary-encoder"},
                                                    {"at", {{"a", "c23"}, {"common", "c24"}, {"b", "c25"}, {"sw1", "c26"}, {"sw2", "c27"}}},
                                                    {"properties", {{"transitionTime", 100}}}},
                                                   {{"id", "ra"}, {"type", "resistor"}, {"at", {{"a", "h23"}, {"b", "h19"}}}, {"properties", {{"resistance", 10000}}}}}),
                                      Json::array({jumper("b12", "B+12"), jumper("a13", "B-13"), jumper("a24", "B-24"), jumper("j19", "T+19"), jumper("e23", "f23")}));
    testing::Bench bench{mcu::create("atmega328p")};
    bench.attach(description);
    bench.load(firmwareDirectory / "blink.hex");
    require(bench.circuit().set("knob", "steps", 3.0));
    bench.runFor(1ms);
    require(bench.circuit().restore("knob", "steps", 0.0));
    check(volts(bench.circuit(), "a23") > 2.5);
    require(bench.circuit().set("knob", "steps", 1.0));
    bench.runFor(1ms);
    check(volts(bench.circuit(), "a23") < 2.5);
}};

const Scenario anInterruptDecoderCountsTheDetents{"A firmware that decodes the quadrature in an interrupt counts exactly +3 then -3, bounce or not", {"circuit", "components", "encoder"}, [] {
    for (const double bounce : {0.0, 0.5}) {
        const auto note        = info(std::format("bounce {} ms", bounce));
        auto       description = circuit::builtinDescription("encoder-menu");
        for (auto& component : description["components"])
            if (component["id"] == "encoder")
                component["properties"] = {{"bounce", bounce}};
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(description);
        bench.load(firmwareDirectory / "encoder.hex");
        require(bench.waitForSerial("value 0\r\n", 500ms));
        auto from = bench.serial().output().size();
        require(bench.circuit().set("encoder", "steps", 3.0));
        bench.runFor(50ms);
        checkEqual(bench.serial().output().substr(from), std::string{"value 1\r\nvalue 2\r\nvalue 3\r\n"});
        from = bench.serial().output().size();
        require(bench.circuit().set("encoder", "steps", 0.0));
        bench.runFor(50ms);
        checkEqual(bench.serial().output().substr(from), std::string{"value 2\r\nvalue 1\r\nvalue 0\r\n"});
    }
}};

const Scenario aThermistorWarmsWithItsTimeConstant{"A thermistor set from 20 to 80 degrees reaches 63 % of the step in its response time, and the ADC sees it rise", {"circuit", "components", "response"}, [] {
    // The thermistor from A0 (column 11 above the chip) to the supply, 10 kohm to the ground.
    const auto description = onTheUno(Json::array({{{"id", "ntc"}, {"type", "thermistor-ntc"}, {"at", {{"a", "h24"}, {"b", "h26"}}}, {"properties", {{"responseTime", 1.0}}}},
                                                   {{"id", "r"}, {"type", "resistor"}, {"at", {{"a", "i24"}, {"b", "i28"}}}, {"properties", {{"resistance", 10000}}}}}),
                                      Json::array({jumper("b12", "B+12"), jumper("a13", "B-13"), jumper("j26", "T+26"), jumper("j28", "T-28"), jumper("g24", "g11"),
                                                   jumper("i14", "T+14"), jumper("j12", "T-12")}));
    testing::Bench bench{mcu::create("atmega328p")};
    bench.attach(description);
    require(bench.circuit().restore("ntc", "temperature", 20.0));
    bench.load(firmwareDirectory / "input_probe.hex");
    bench.runFor(150ms);
    checkEqual(bench.component("ntc").state("sensed"), 20.0);
    const auto from = bench.serial().output().size();
    require(bench.circuit().set("ntc", "temperature", 80.0));
    check(bench.component("ntc").state("sensed") < 20.5);
    bench.runFor(1s);
    check(bench.component("ntc").state("sensed") == approx(20.0 + 60.0 * (1.0 - std::exp(-1.0))).margin(0.05 * 60.0 * (1.0 - std::exp(-1.0))));
    bench.runFor(1s);
    std::vector<int> samples;
    const auto       report = bench.serial().output().substr(from);
    for (auto at = report.find("adc "); at != std::string::npos; at = report.find("adc ", at + 1))
        samples.push_back(std::atoi(report.c_str() + at + 4));
    require(samples.size() > 10);
    check(std::ranges::is_sorted(samples));
    check(samples.back() - samples.front() > 100);
    check(samples[samples.size() / 4] > samples.front() + 20);
    check(samples[samples.size() / 4] < samples.back() - 20);
}};

const Scenario aSensorWithoutResponseTimeAnswersAtOnce{"A response time of 0 answers at once; a photoresistor is slower to the dark than to the light", {"circuit", "components", "response"}, [] {
    const auto description = onTheUno(Json::array({{{"id", "ntc"}, {"type", "thermistor-ntc"}, {"at", {{"a", "h24"}, {"b", "h26"}}}, {"properties", {{"responseTime", 0}}}},
                                                   {{"id", "ldr"}, {"type", "photoresistor"}, {"at", {{"a", "h28"}, {"b", "h30"}}}}}),
                                      Json::array({jumper("b12", "B+12"), jumper("a13", "B-13")}));
    testing::Bench bench{mcu::create("atmega328p")};
    bench.attach(description);
    bench.load(firmwareDirectory / "blink.hex");
    require(bench.circuit().set("ntc", "temperature", 80.0));
    check(bench.component("ntc").state("resistance") < 2000.0);
    checkEqual(bench.component("ntc").state("sensed"), 80.0);
    require(bench.circuit().restore("ldr", "light", 0.0));
    require(bench.circuit().set("ldr", "light", 1.0));
    bench.runFor(30ms);
    check(bench.component("ldr").state("sensed") == approx(1.0 - std::exp(-1.0)).margin(0.03));
    require(bench.circuit().restore("ldr", "light", 1.0));
    require(bench.circuit().set("ldr", "light", 0.0));
    bench.runFor(30ms);
    check(bench.component("ldr").state("sensed") == approx(std::exp(-0.1)).margin(0.03));
}};

const Scenario theScenariosOfTheInputExamplesStayClean{"The circuits of the encoder and of the code lock have no error or warning", {"circuit", "components", "diagnostics"}, [] {
    for (const auto& [name, firmware] : {std::pair{"encoder-menu", "encoder.hex"}, std::pair{"keypad-lock", "keypad.hex"}}) {
        const auto     note = info(name);
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(circuit::builtinDescription(name));
        bench.load(firmwareDirectory / firmware);
        bench.runFor(300ms);
        for (const auto& diagnostic : bench.circuit().diagnose()) {
            const auto what = info(diagnostic.rule + ": " + diagnostic.message);
            check(diagnostic.severity == "info");
        }
    }
}};
