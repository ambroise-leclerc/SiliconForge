// The first batch of discrete components (#131, ADR 0013): the capacitor and the inductor of the catalog with what a kit's
// parts say of themselves, the RGB LED with its independent channels, common cathode or common anode, and the buzzer that
// sounds when it is powered (active) or at the frequency of its signal (passive).

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/mcu/Registry.hpp>
#include <siliconforge/testing/Bench.hpp>

#include "../support/JsonChecks.hpp"

#include <webfront/testing/Bdd.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <string>

using namespace webfront::bdd;

using namespace siliconforge;
using namespace std::chrono_literals;
using Json = nlohmann::json;

namespace {
Json entryOf(const std::string& type) {
    for (const auto& entry : circuit::Library::builtin().catalog().at("types"))
        if (entry.at("type") == type)
            return entry;
    fail("No type ", type, " in the catalog");
    return nullptr;
}

/// An ATmega328P board where `parts` are placed and each `{pin, hole}` is wired from the strip of the leg of a pin to a hole.
/// The rails and the leg holes are found by attaching the chip: the leg of a pin is where the model says.
Json boardWith(const Json& operations, const std::vector<std::pair<std::string, std::string>>& wiredPins) {
    auto empty = circuit::empty("atmega328p", 40, "Batch one");
    require(empty);
    auto edited = circuit::apply(*empty, Json{{"op", "batch"}, {"operations", operations}});
    if (!edited)
        fail(edited.error().error.path, ": ", edited.error().error.message);
    auto device = mcu::create("atmega328p");
    auto model  = circuit::Circuit::create(edited->circuit);
    require(model);
    require((*model)->attach(*device));
    Json wires = Json::array();
    for (const auto& [pin, hole] : wiredPins) {
        const auto leg = (*model)->pinHole(pin);
        require(leg);
        wires.push_back(Json{{"op", "addWire"}, {"from", *leg}, {"to", hole}});
    }
    auto wired = circuit::apply(edited->circuit, Json{{"op", "batch"}, {"operations", wires}});
    if (!wired)
        fail(wired.error().error.path, ": ", wired.error().error.message);
    return wired->circuit;
}
}  // namespace

const Scenario theCapacitorCarriesWhatAKitSaysOfIt{"The capacitor has its kit variants: ceramic and electrolytic with their rating", {"circuit", "components"}, [] {
    const auto capacitor = entryOf("capacitor");
    const auto& presets  = capacitor.at("catalog").at("presets");
    const auto  preset   = [&](const std::string& label) -> Json {
        for (const auto& item : presets)
            if (item.at("label") == label)
                return item.at("properties");
        fail("No preset ", label);
        return nullptr;
    };
    checkEqual(preset("100 nF ceramic").at("capacitance"), 1e-7);
    checkEqual(preset("100 nF ceramic").at("polarized"), false);
    checkEqual(preset("10 µF electrolytic").at("capacitance"), 1e-5);
    checkEqual(preset("10 µF electrolytic").at("polarized"), true);
    checkEqual(preset("10 µF electrolytic").at("ratedVoltage"), 16);
    check(capacitor.at("properties").contains("ratedVoltage"));
    check(entryOf("inductor").at("catalog").at("presets").size() >= 3);
}};

const Scenario theChannelsOfAnRgbLedAreIndependent{"The three channels of an RGB LED light independently, common cathode and common anode", {"circuit", "components"}, [] {
    for (const bool anode : {false, true}) {
        const auto note = info(anode ? "common anode" : "common cathode");
        const auto rail = anode ? "T+37" : "T-37";
        // Each channel through its resistor, from the strip a pin is wired to: a LED straight on a source has nothing to limit it.
        const auto circuitDescription = boardWith(Json::array({
            Json{{"op", "add"}, {"id", "rgb"}, {"type", "rgb-led"}, {"at", {{"red", "f36"}, {"common", "f37"}, {"green", "f38"}, {"blue", "f39"}}},
                 {"properties", {{"common", anode ? "anode" : "cathode"}}}},
            Json{{"op", "add"}, {"type", "resistor"}, {"at", {{"a", "h32"}, {"b", "h36"}}}},
            Json{{"op", "add"}, {"type", "resistor"}, {"at", {{"a", "h33"}, {"b", "h38"}}}},
            Json{{"op", "add"}, {"type", "resistor"}, {"at", {{"a", "h34"}, {"b", "h39"}}}}}), {{"D3", "j32"}, {"D5", "j33"}, {"D6", "j34"}});
        auto edited = circuit::apply(circuitDescription, Json{{"op", "addWire"}, {"from", "j37"}, {"to", rail}});
        require(edited);
        auto device = mcu::create("atmega328p");
        auto model  = circuit::Circuit::create(edited->circuit);
        require(model);
        require((*model)->attach(*device));
        const auto level = [&](const char* channel) { return (*model)->state("rgb", std::string{channel} + ".brightness").value_or(-1.0); };
        // A channel lights when its lead is driven away from the common one: high with a common cathode, low with a common anode.
        const double on = anode ? 0.0 : 5.0, off = anode ? 5.0 : 0.0;
        for (const char* pin : {"D3", "D5", "D6"})
            require((*model)->force(pin, off));
        for (const auto* channel : {"red", "green", "blue"})
            check(level(channel) == approx(0.0).margin(1e-6));
        const std::vector<std::pair<const char*, const char*>> wired{{"D3", "red"}, {"D5", "green"}, {"D6", "blue"}};
        for (const auto& [pin, lit] : wired) {
            require((*model)->force(pin, on));
            for (const auto& [otherPin, channel] : wired) {
                const auto step = info(std::string{pin} + " drives, " + channel);
                if (std::string_view{channel} == lit)
                    check(level(channel) > 0.5);
                else
                    check(level(channel) == approx(0.0).margin(1e-6));
            }
            require((*model)->force(pin, off));
        }
    }
}};

const Scenario anActiveBuzzerSoundsWhenItIsPowered{"An active buzzer sounds as soon as it is powered above 3 V, and not below", {"circuit", "components"}, [] {
    const auto circuitDescription = boardWith(Json::array({
        Json{{"op", "add"}, {"id", "buzz"}, {"type", "buzzer"}, {"at", {{"plus", "f32"}, {"minus", "f35"}}}, {"properties", {{"kind", "active"}, {"resonance", 2700}}}}}),
        {{"D9", "j32"}});
    auto edited = circuit::apply(circuitDescription, Json{{"op", "addWire"}, {"from", "j35"}, {"to", "T-35"}});
    require(edited);
    auto device = mcu::create("atmega328p");
    auto model  = circuit::Circuit::create(edited->circuit);
    require(model);
    require((*model)->attach(*device));
    require((*model)->force("D9", 0.0));
    checkEqual((*model)->state("buzz", "sounding").value_or(-1), 0.0);
    require((*model)->force("D9", 2.0));
    checkEqual((*model)->state("buzz", "sounding").value_or(-1), 0.0);  // 2 V across a buzzer of 100 Ω: below its threshold
    require((*model)->force("D9", 5.0));
    checkEqual((*model)->state("buzz", "sounding").value_or(-1), 1.0);
    checkEqual((*model)->state("buzz", "frequency").value_or(-1), 2700.0);
    check((*model)->state("buzz", "level").value_or(0) > 0.5);
}};

const Scenario aPassiveBuzzerSoundsAtTheFrequencyOfItsSignal{"A passive buzzer sounds the frequency of the signal it is given, 440 Hz within 1 %, and stops with it", {"circuit", "components"}, [] {
    const auto circuitDescription = boardWith(Json::array({
        Json{{"op", "add"}, {"id", "buzz"}, {"type", "buzzer"}, {"at", {{"plus", "f32"}, {"minus", "f35"}}}, {"properties", {{"kind", "passive"}}}}}),
        {{"D9", "j32"}});
    auto edited = circuit::apply(circuitDescription, Json{{"op", "addWire"}, {"from", "j35"}, {"to", "T-35"}});
    require(edited);
    const auto path = std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "blink.hex";
    if (!std::filesystem::exists(path))
        skip(path.string(), " is missing: build the firmware (see firmware/README.md)");
    testing::Bench bench{mcu::create("atmega328p")};
    bench.attach(edited->circuit);
    bench.load(path);  // The clock runs: the edges of the signal are dated by it
    auto& model = bench.circuit();
    checkEqual(model.state("buzz", "sounding").value_or(-1), 0.0);
    // A square wave of 440 Hz made from the clock of the MCU: a half period is 1.13636 ms, 18182 cycles.
    for (int period = 0; period < 20; ++period) {
        require(model.force("D9", 5.0));
        bench.runFor(std::chrono::nanoseconds{1'136'364});
        require(model.force("D9", 0.0));
        bench.runFor(std::chrono::nanoseconds{1'136'364});
    }
    checkEqual(model.state("buzz", "sounding").value_or(-1), 1.0);
    check(model.state("buzz", "frequency").value_or(0) == approx(440.0).margin(4.4));
    // The signal stops: the buzzer goes quiet within 40 ms, with nothing else to tell it.
    bench.runFor(60ms);
    (void)model.frame();  // The frame is read as the page does: through the model, which notices the silence
    checkEqual(model.state("buzz", "sounding").value_or(-1), 0.0);
    checkEqual(model.state("buzz", "frequency").value_or(-1), 0.0);
}};

const Scenario theDiagnosticsKnowTheNewParts{"The diagnostics know the RGB LED per channel and the capacitor mounted backwards", {"circuit", "components", "diagnostics"}, [] {
    namespace dg = circuit::diagnostics;
    dg::Facts facts;
    facts.nets.resize(4);
    facts.nets[0].pins = facts.nets[0].pinsVia = {"D3"};
    facts.nets[1].rail = facts.nets[1].ground = facts.nets[1].groundVia = true;
    facts.nets[2].pins = facts.nets[2].pinsVia = {"D5"};
    facts.nets[3].connections = 2;
    dg::Part rgb{"rgb", "rgb-led", {{"red", "f1", 0}, {"common", "f2", 1}, {"green", "f3", 2}, {"blue", "f4", 3}}, 0, 0, {}, {}};
    facts.parts = {rgb};
    auto found = dg::ledWithoutResistor(facts);
    require(found.size() == 2);  // Red and green are wired straight to a pin; blue goes nowhere
    check(found[0].message.contains("The red channel"));
    check(found[1].message.contains("The green channel"));
    // A resistor on the red channel settles it.
    facts.parts.push_back({"r", "resistor", {{"a", "h1", 0}, {"b", "h5", 3}}, 0, 0, {}, {}});
    found = dg::ledWithoutResistor(facts);
    check(std::ranges::none_of(found, [](const circuit::Diagnostic& item) { return item.message.contains("The red channel"); }));

    dg::Facts caps;
    caps.nets.resize(2);
    dg::Part capacitor{"c", "capacitor", {{"a", "h1", 0}, {"b", "h3", 1}}, 0, 0, {}, {}, -3.3, true, 16};
    caps.parts = {capacitor};
    require(dg::capacitorStress(caps).size() == 1);
    checkEqual(dg::capacitorStress(caps)[0].rule, "capacitor-reversed");
    caps.parts[0].voltage = 3.3;
    check(dg::capacitorStress(caps).empty());
    caps.parts[0].voltage = 20.0;
    checkEqual(dg::capacitorStress(caps)[0].rule, "capacitor-overvoltage");
    caps.parts[0].polarized = false;
    caps.parts[0].voltage   = -3.3;
    check(dg::capacitorStress(caps).empty());
}};

const Scenario everyPresetGivesTheParametersOfItsName{"Every variant of the eight types gives the parameters of its name", {"circuit", "components", "catalog"}, [] {
    const std::pair<const char*, Json> expected[] = {
        {"capacitor", {{"100 nF ceramic", {{"capacitance", 1e-7}, {"polarized", false}, {"ratedVoltage", 50}}},
                       {"1 µF", {{"capacitance", 1e-6}, {"polarized", false}, {"ratedVoltage", 50}}},
                       {"10 µF electrolytic", {{"capacitance", 1e-5}, {"polarized", true}, {"ratedVoltage", 16}}},
                       {"100 µF electrolytic", {{"capacitance", 1e-4}, {"polarized", true}, {"ratedVoltage", 16}}}}},
        {"inductor", {{"100 µH", {{"inductance", 1e-4}}}, {"1 mH", {{"inductance", 1e-3}}}, {"10 mH", {{"inductance", 1e-2}}}}},
        {"diode", {{"1N4148-like", {{"kind", "silicon"}, {"forwardVoltage", 0.72}, {"nominalCurrent", 0.01}, {"breakdownVoltage", 0}}},
                   {"Schottky", {{"kind", "schottky"}, {"forwardVoltage", 0.3}, {"nominalCurrent", 0.01}, {"breakdownVoltage", 0}}},
                   {"3.3 V Zener", {{"kind", "zener"}, {"breakdownVoltage", 3.3}}},
                   {"5.1 V Zener", {{"kind", "zener"}, {"breakdownVoltage", 5.1}}}}},
        {"transistor-npn", {{"General purpose NPN", {{"gain", 100}}}}},
        {"transistor-pnp", {{"General purpose PNP", {{"gain", 100}}}}},
        {"mosfet-n", {{"Logic-level N-MOSFET", {{"threshold", 2.0}, {"onResistance", 0.33}}}}},
        {"rgb-led", {{"Common cathode", {{"common", "cathode"}, {"redForwardVoltage", 2.0}, {"greenForwardVoltage", 3.0}, {"blueForwardVoltage", 3.0}}},
                     {"Common anode", {{"common", "anode"}, {"redForwardVoltage", 2.0}, {"greenForwardVoltage", 3.0}, {"blueForwardVoltage", 3.0}}}}},
        {"buzzer", {{"Active buzzer", {{"kind", "active"}, {"resonance", 2700}}}, {"Passive buzzer", {{"kind", "passive"}, {"resonance", 2000}}}}},
    };
    for (const auto& [type, presets] : expected) {
        const auto note  = info(std::string{type});
        const auto entry = entryOf(type);
        Json       found = Json::object();
        for (const auto& item : entry.at("catalog").at("presets"))
            found[item.at("label").get<std::string>()] = item.at("properties");
        checkEqual(found.dump(), presets.dump());
        check(entry.at("catalog").at("category") != "uncategorized");
    }
}};

namespace {
/// A circuit of `parts` on a board with its two rails, solved as it stands.
std::unique_ptr<circuit::Circuit> built(const Json& parts, const Json& wires) {
    auto empty = circuit::empty("atmega328p", 40, "Parts");
    require(empty);
    Json operations = parts;
    for (const auto& wire : wires)
        operations.push_back(Json{{"op", "addWire"}, {"from", wire[0]}, {"to", wire[1]}});
    auto edited = circuit::apply(*empty, Json{{"op", "batch"}, {"operations", operations}});
    if (!edited)
        fail(edited.error().error.path, ": ", edited.error().error.message);
    auto model = circuit::Circuit::create(edited->circuit);
    require(model);
    (*model)->update();
    return std::move(*model);
}
Json part(const char* type, const char* id, Json at, Json properties = Json::object()) {
    return {{"op", "add"}, {"type", type}, {"id", id}, {"at", std::move(at)}, {"properties", std::move(properties)}};
}
}  // namespace

const Scenario aZenerRegulatesAndTellsItsStates{"A 3.3 V Zener holds its voltage as its current changes, and a diode tells that it conducts", {"circuit", "components"}, [] {
    for (const double ohms : {220.0, 470.0}) {
        const auto model = built(Json::array({part("resistor", "r", {{"a", "h32"}, {"b", "h36"}}, {{"resistance", ohms}}),
                                              part("diode", "z", {{"anode", "g39"}, {"cathode", "g36"}}, {{"kind", "zener"}, {"breakdownVoltage", 3.3}}),
                                              part("diode", "d", {{"anode", "d36"}, {"cathode", "d39"}})}),
                                 Json::array({Json{"j32", "T+32"}, Json{"j39", "T-39"}}));
        const auto note = info(std::format("{} ohms: {} V, {} A", ohms, model->state("z", "voltage").value_or(0), model->state("z", "current").value_or(0)));
        check(model->state("z", "voltage").value_or(0) == approx(-3.3).margin(0.15));
        checkEqual(model->state("z", "breakdown").value_or(-1), 1.0);
        checkEqual(model->state("z", "conducting").value_or(-1), 0.0);
        checkEqual(model->state("d", "conducting").value_or(-1), 0.0);  // The other leg of the board: d goes nowhere
    }
    const auto forward = built(Json::array({part("resistor", "r", {{"a", "h32"}, {"b", "h36"}}), part("diode", "d", {{"anode", "g36"}, {"cathode", "g39"}})}),
                               Json::array({Json{"j32", "T+32"}, Json{"j39", "T-39"}}));
    checkEqual(forward->state("d", "conducting").value_or(-1), 1.0);
    checkEqual(forward->state("d", "breakdown").value_or(-1), 0.0);
}};

const Scenario aCapacitorTellsItIsReversedOrOverRated{"A polarized capacitor mounted backwards says so, and any capacitor beyond its rating", {"circuit", "components"}, [] {
    const auto path = std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "blink.hex";
    if (!std::filesystem::exists(path))
        skip(path.string(), " is missing: build the firmware (see firmware/README.md)");
    // Charged through 220 ohms for 50 ms of the MCU clock: the capacitor starts empty and takes its time.
    const auto charged = [&](bool backwards, const Json& properties) {
        const auto model = built(Json::array({part("resistor", "r", {{"a", "h32"}, {"b", "h36"}}),
                                              part("capacitor", "c", backwards ? Json{{"a", "g39"}, {"b", "g36"}} : Json{{"a", "g36"}, {"b", "g39"}}, properties)}),
                                 Json::array({Json{"j32", "T+32"}, Json{"j39", "T-39"}}));
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(model->description());
        bench.load(path);
        bench.runFor(50ms);
        bench.circuit().update();
        return std::pair{bench.circuit().state("c", "reversed").value_or(-1), bench.circuit().state("c", "overvoltage").value_or(-1)};
    };
    const Json electrolytic{{"capacitance", 1e-5}, {"polarized", true}, {"ratedVoltage", 16}};
    checkEqual(charged(true, electrolytic).first, 1.0);
    checkEqual(charged(false, electrolytic).first, 0.0);
    checkEqual(charged(false, electrolytic).second, 0.0);
    checkEqual(charged(false, {{"capacitance", 1e-5}, {"ratedVoltage", 3}}).second, 1.0);
}};

const Scenario theTransistorsTellRegionPowerAndHeat{"The transistors of the catalog tell their region and power, overheat, and the diagnostics say so", {"circuit", "components", "diagnostics"}, [] {
    // A 10 ohm load between the supply and the collector or the drain; the base through 1 kohm, or the gate straight, on the supply.
    const auto  npn   = built(Json::array({part("transistor-npn", "q", {{"collector", "h36"}, {"base", "h37"}, {"emitter", "h38"}}),
                                           part("resistor", "load", {{"a", "g32"}, {"b", "g36"}}, {{"resistance", 10}}),
                                           part("resistor", "rb", {{"a", "i33"}, {"b", "i37"}}, {{"resistance", 47000}})}),
                              Json::array({Json{"j32", "T+32"}, Json{"j33", "T+33"}, Json{"j38", "T-38"}}));
    const auto  at    = [](const circuit::Circuit& model, const char* name) { return model.state("q", name).value_or(-1); };
    checkEqual(at(*npn, "region"), 1.0);
    check(at(*npn, "collectorCurrent") > 0.005);
    check(at(*npn, "power") == approx(at(*npn, "collectorCurrent") * (5.0 - 10 * at(*npn, "collectorCurrent"))).margin(0.001));
    checkEqual(at(*npn, "overheating"), 0.0);
    // 2.2 kohm: some 0.2 A with about 3 V left on the transistor, beyond the 0.5 W of its package.
    const auto hot = built(Json::array({part("transistor-npn", "q", {{"collector", "h36"}, {"base", "h37"}, {"emitter", "h38"}}),
                                        part("resistor", "load", {{"a", "g32"}, {"b", "g36"}}, {{"resistance", 10}}),
                                        part("resistor", "rb", {{"a", "i33"}, {"b", "i37"}}, {{"resistance", 2200}})}),
                           Json::array({Json{"j32", "T+32"}, Json{"j33", "T+33"}, Json{"j38", "T-38"}}));
    check(at(*hot, "power") > 0.5);
    checkEqual(at(*hot, "overheating"), 1.0);
    check(std::ranges::any_of(hot->diagnose(), [](const circuit::Diagnostic& item) { return item.rule == "overheating" && item.components == std::vector<std::string>{"q"}; }));
    // A PNP with its emitter on the supply, and its base to the ground.
    const auto pnp = built(Json::array({part("transistor-pnp", "q", {{"collector", "h36"}, {"base", "h37"}, {"emitter", "h38"}}),
                                        part("resistor", "load", {{"a", "g32"}, {"b", "g36"}}, {{"resistance", 220}}),
                                        part("resistor", "rb", {{"a", "i33"}, {"b", "i37"}}, {{"resistance", 1000}})}),
                           Json::array({Json{"j32", "T-32"}, Json{"j33", "T-33"}, Json{"j38", "T+38"}}));
    checkEqual(at(*pnp, "region"), 2.0);
    // The on resistance of the N-channel MOSFET is the one it has with 5 V on its gate.
    const auto mos = built(Json::array({part("mosfet-n", "q", {{"drain", "h36"}, {"gate", "h37"}, {"source", "h38"}}, {{"onResistance", 2.0}}),
                                        part("resistor", "load", {{"a", "g32"}, {"b", "g36"}}, {{"resistance", 1000}})}),
                           Json::array({Json{"j32", "T+32"}, Json{"j37", "T+37"}, Json{"j38", "T-38"}}));
    const double volts = at(*mos, "vds"), amperes = at(*mos, "drainCurrent");
    checkEqual(at(*mos, "region"), 1.0);
    check(volts / amperes == approx(2.0).margin(0.02));
    check(at(*mos, "power") == approx(volts * amperes).margin(1e-6));
}};

const Scenario anRgbLedOfTheFirstReleaseIsReadAsItIsNow{"An RGB LED saved with commonAnode and one forwardVoltage is read as common and a threshold per colour", {"circuit", "components"}, [] {
    const auto model = built(Json::array({part("rgb-led", "rgb", {{"red", "f36"}, {"common", "f37"}, {"green", "f38"}, {"blue", "f39"}},
                                               {{"commonAnode", true}, {"forwardVoltage", 2.4}})}),
                             Json::array());
    const auto properties = model->description().at("components").at(0).at("properties");
    checkEqual(properties.at("common"), "anode");
    checkEqual(properties.at("greenForwardVoltage"), 2.4);
    check(!properties.contains("commonAnode"));
    check(!properties.contains("forwardVoltage"));
}};

const Scenario theBuzzerHearsTheNoteATimerPlays{"A passive buzzer hears 440 Hz within 1 % from the square wave of a timer", {"circuit", "components"}, [] {
    const auto path = std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "buzzer_melody.hex";
    if (!std::filesystem::exists(path))
        skip(path.string(), " is missing: build the firmware (see firmware/README.md)");
    testing::Bench bench{mcu::create("atmega328p")};
    bench.attach(circuit::builtinDescription("buzzer-melody"));
    bench.load(path);
    bench.runFor(100ms);
    (void)bench.circuit().frame();
    check(bench.circuit().state("buzzer", "frequency").value_or(0) == approx(440.0).margin(4.4));
    // 300 ms later the second note: the window starts again with it, so no blend of the two is ever heard.
    bench.runFor(300ms);
    (void)bench.circuit().frame();
    check(bench.circuit().state("buzzer", "frequency").value_or(0) == approx(520.83).margin(5.2));
}};
