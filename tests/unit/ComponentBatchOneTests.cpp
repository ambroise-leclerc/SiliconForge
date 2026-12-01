// The first batch of discrete components (#131, ADR 0013): the capacitor and the inductor of the catalog with what a kit's
// parts say of themselves, the RGB LED with its independent channels, common cathode or common anode, and the buzzer that
// sounds when it is powered (active) or at the frequency of its signal (passive).

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/mcu/Registry.hpp>
#include <siliconforge/testing/Bench.hpp>

#include "../support/JsonChecks.hpp"

#include <webfront/testing/Bdd.hpp>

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
                 {"properties", {{"commonAnode", anode}}}},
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
