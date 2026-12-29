// What the circuit says about itself (#128, ADR 0013): the seven rules of circuit/Diagnostics.hpp, each alone on the facts
// it reads, a case that triggers and a neighbouring one that does not; then on real circuits, with the corrections applied
// by circuit::apply, and the hold of 150 ms of simulated time.

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/mcu/Registry.hpp>
#include <siliconforge/testing/Bench.hpp>

#include "../support/AvrAssembler.hpp"

#include <webfront/testing/Bdd.hpp>

#include <filesystem>
#include <string>

using namespace webfront::bdd;

using namespace siliconforge;
using namespace std::chrono_literals;
using Json = nlohmann::json;
namespace dg = circuit::diagnostics;

namespace {
const std::filesystem::path firmwareDir{SILICONFORGE_FIRMWARE_DIR};

/// A net of the facts.
dg::Net net(bool rail = false, bool supply = false, std::vector<std::string> pins = {}, int connections = 2, bool driven = false) {
    dg::Net result;
    result.rail        = rail;
    result.supply      = rail && supply;
    result.ground      = rail && !supply;
    result.pins        = std::move(pins);
    result.pinsVia     = result.pins;
    result.supplyVia   = result.supply;
    result.groundVia   = result.ground;
    result.sourceHops  = !result.ground && (result.supply || !result.pins.empty()) ? 0 : dg::Net::unreachable;
    result.groundHops  = result.ground ? 0 : dg::Net::unreachable;
    result.connections = connections;
    result.driven      = driven || rail || !result.pins.empty();
    return result;
}

dg::Part led(std::string id, int anodeNet, int cathodeNet, double current = 0.0) {
    return {id, "led", {{"anode", "f1", anodeNet}, {"cathode", "f2", cathodeNet}}, current, 0.01, {}, {}};
}
dg::Part resistor(std::string id, int a, int b) {
    return {id, "resistor", {{"a", "h1", a}, {"b", "h5", b}}, 0.0, 0.0, {}, {}};
}

/// The first diagnostic of `rule`, or null.
const circuit::Diagnostic* named(const std::vector<circuit::Diagnostic>& found, const std::string& rule) {
    for (const auto& diagnostic : found)
        if (diagnostic.rule == rule)
            return &diagnostic;
    return nullptr;
}

/// The component of `circuit` whose id is `id`.
Json find(const Json& circuit, const std::string& id) {
    for (const auto& entry : circuit.at("components"))
        if (entry.value("id", "") == id)
            return entry;
    return nullptr;
}

std::unique_ptr<circuit::Circuit> build(Json description) {
    auto created = circuit::Circuit::create(std::move(description));
    if (!created)
        fail(created.error().path, ": ", created.error().message);
    return std::move(*created);
}
/// The demonstration circuit with the resistor of D13 replaced by a wire: the LED is wired straight to the pin.
Json bareLed() {
    auto edited = circuit::apply(circuit::builtinDescription("arduino-demo"),
                                 Json::parse(R"({"op":"batch","operations":[{"op":"remove","ids":["r-d13"]},{"op":"addWire","from":"j15","to":"j22"}]})"));
    require(edited);
    return edited->circuit;
}
}  // namespace

const Scenario aShortCircuitIsAnError{"A short between two sources is an error, a neighbouring circuit has none", {"circuit", "diagnostics"}, [] {
    dg::Facts facts;
    facts.shorts = {"j5: T+ (5 V) and D13 (0 V)"};
    const auto found = dg::shortCircuit(facts);
    require(found.size() == 1);
    checkEqual(found[0].rule, "short-circuit");
    checkEqual(found[0].severity, "error");
    check(found[0].message.contains("T+"));
    check(dg::shortCircuit(dg::Facts{}).empty());

    section("the two rails joined by a wire name that wire", [&] {
        dg::Facts rails;
        rails.nets = {net(true, true), net(false)};
        rails.nets[0].ground = true;
        rails.wires = {{"wire-4", "T+3", "T-3", 0}, {"wire-5", "j3", "j4", 1}, {"wire-6", "j3", "T+5", 0}};  // wire-6 is on the same net, but joins no two rails
        rails.shorts = {"Short circuit: the supply rail (5 V) and the ground rail (0 V) are connected together"};
        const auto joined = dg::shortCircuit(rails);
        require(joined.size() == 1);
        checkEqual(joined[0].components, std::vector<std::string>{"wire-4"});
        check(joined[0].message.contains("wire-4"));
    });
}};

const Scenario aLedWithoutAResistorIsAWarning{"A LED wired straight between a pin and a rail, or beyond twice its nominal current, is a warning", {"circuit", "diagnostics"}, [] {
    dg::Facts facts;
    facts.nets  = {net(false, false, {"D13"}), net(true, false), net(false), net(true, true)};
    facts.parts = {led("led-1", 0, 1)};
    require(dg::ledWithoutResistor(facts).size() == 1);
    checkEqual(dg::ledWithoutResistor(facts)[0].severity, "warning");

    section("the same LED with a resistor in series does not trigger", [&] {
        facts.nets  = {net(false, false, {"D13"}), net(false), net(true, false)};
        facts.parts = {resistor("r-1", 0, 1), led("led-1", 1, 2)};
        check(dg::ledWithoutResistor(facts).empty());
    });
    section("a LED beyond twice its nominal current triggers even with a resistor", [&] {
        facts.parts = {resistor("r-1", 0, 1), led("led-1", 1, 2, 0.18)};
        const auto found = dg::ledWithoutResistor(facts);
        require(found.size() == 1);
        check(found[0].message.contains("180 mA"));
        facts.parts = {resistor("r-1", 0, 1), led("led-1", 1, 2, 0.019)};
        check(dg::ledWithoutResistor(facts).empty());
    });
}};

const Scenario aLedTurnedRoundIsNoted{"A LED with its anode to the ground and its cathode to a pin never lights: info", {"circuit", "diagnostics"}, [] {
    dg::Facts facts;
    facts.nets  = {net(true, false), net(false, false, {"D13"})};
    facts.parts = {led("led-1", 0, 1)};
    require(dg::ledReversed(facts).size() == 1);
    checkEqual(dg::ledReversed(facts)[0].severity, "info");
    // Anode to the positive rail, cathode to the pin: a LED that lights when the pin is low, not a mistake.
    facts.nets  = {net(true, true), net(false, false, {"D13"})};
    check(dg::ledReversed(facts).empty());
    facts.nets  = {net(false, false, {"D13"}), net(true, false)};
    check(dg::ledReversed(facts).empty());
    // A resistor between the pin and the ground (a pull-down) puts each beyond a resistor of the other: the side of a
    // net is the nearer one. Anode on the pin, cathode on the ground: the right way.
    const auto beside = [](dg::Net base, int sourceHops, int groundHops) {
        base.pinsVia    = {"D13"};
        base.groundVia  = true;
        base.sourceHops = sourceHops;
        base.groundHops = groundHops;
        return base;
    };
    facts.nets = {beside(net(false, false, {"D13"}), 0, 1), beside(net(true, false), dg::Net::unreachable, 0)};
    check(dg::ledReversed(facts).empty());
    // The other way round, it is still seen: the anode on the ground, the cathode on the pin.
    facts.nets = {beside(net(true, false), dg::Net::unreachable, 0), beside(net(false, false, {"D13"}), 0, 1)};
    check(dg::ledReversed(facts).size() == 1);
    // ...and with a series resistor on the side of the ground: the anode is one resistor from the ground.
    facts.nets = {beside(net(), dg::Net::unreachable, 1), beside(net(false, false, {"D13"}), 0, 1)};
    check(dg::ledReversed(facts).size() == 1);
    // A pin plugged on the ground does not make the ground a source: the anode there, the cathode on another pin.
    facts.nets = {net(true, false, {"D2"}), net(false, false, {"D13"})};
    check(dg::ledReversed(facts).size() == 1);
}};

const Scenario aSolutionThatDidNotSettleIsWarned{"A solution that did not settle is a warning that names the components in cause", {"circuit", "diagnostics"}, [] {
    dg::Facts facts;
    check(dg::notConverged(facts).empty());
    facts.unconverged = {"d-1", "q-1"};
    const auto found  = dg::notConverged(facts);
    require(found.size() == 1);
    checkEqual(found[0].rule, "not-converged");
    checkEqual(found[0].severity, "warning");
    checkEqual(found[0].components, facts.unconverged);
}};

const Scenario aPinBeyondTwentyMilliampsIsWarned{"A pin that carries more than 20 mA is a warning, more than 40 mA an error", {"circuit", "diagnostics"}, [] {
    dg::Facts facts;
    facts.pins  = {{"D13", 0, true, false}};
    facts.nets  = {net(false, false, {"D13"})};
    auto first  = led("led-1", 0, 0, 0.015);
    first.pin   = "D13";
    auto second = led("led-2", 0, 0, 0.010);
    second.pin  = "D13";
    facts.parts = {first};
    check(dg::pinOvercurrent(facts).empty());
    facts.parts = {first, second};
    require(dg::pinOvercurrent(facts).size() == 1);
    checkEqual(dg::pinOvercurrent(facts)[0].severity, "warning");
    second.current = 0.030;
    facts.parts    = {first, second};
    checkEqual(dg::pinOvercurrent(facts)[0].severity, "error");
    facts.pins     = {{"D13", 0, true, false, 0.015}};  // Two LEDs in series: the pin carries what each does, not twice it
    first.current  = 0.015;
    second.current = 0.015;
    facts.parts    = {first, second};
    check(dg::pinOvercurrent(facts).empty());
    facts.pins = {{"D13", 0, false, false}};  // An input carries nothing
    check(dg::pinOvercurrent(facts).empty());
    facts.pins = {{"D13", 0, false, false, 0.05}};  // ... but the current of its protection diodes counts
    facts.parts.clear();
    facts.nets[0].holes = {"j4"};                    // and with no part to point at, a hole of the net anchors it on the board
    require(dg::pinOvercurrent(facts).size() == 1);
    checkEqual(dg::pinOvercurrent(facts)[0].severity, "error");
    checkEqual(dg::pinOvercurrent(facts)[0].holes, std::vector<std::string>{"j4"});
}};

const Scenario anInputNothingDrivesFloats{"An input with something wired to it and no source floats; a pull-up or a source settles it", {"circuit", "diagnostics"}, [] {
    dg::Facts facts;
    facts.columns = 30;
    facts.stripUsed.assign(60, 0);
    facts.pins  = {{"D2", 0, false, false}};
    facts.nets  = {net(false, false, {"D2"}, 2, false)};
    facts.nets[0].driven = false;
    facts.nets[0].holes  = {"j4"};
    facts.parts          = {{"button", "push-button", {{"a", "j4", 0}}, 0.0, 0.0, "D2", {}}};
    require(dg::floatingInput(facts).size() == 1);
    checkEqual(dg::floatingInput(facts)[0].severity, "info");

    section("a wire alone on the strip, no part, is still a floating input", [&] {
        auto wired = facts;
        wired.parts.clear();
        require(dg::floatingInput(wired).size() == 1);
    });
    section("a pull-up, a source, an output, or nothing wired to it do not trigger", [&] {
        auto pulled = facts;
        pulled.pins[0].pullUp = true;
        check(dg::floatingInput(pulled).empty());
        auto driven = facts;
        driven.nets[0].driven = true;
        check(dg::floatingInput(driven).empty());
        auto output = facts;
        output.pins[0].output = true;
        check(dg::floatingInput(output).empty());
        auto alone = facts;
        alone.nets[0].connections = 1;
        check(dg::floatingInput(alone).empty());
    });
}};

const Scenario aFloatingInputMattersWhenTheFirmwareReadsIt{"A floating input is noted once the firmware reads it, not before and not for a firmware that never does", {"circuit", "diagnostics"}, [] {
    // The demonstration circuit with a push-button between D2 (PD2) and nothing else.
    auto edited = circuit::apply(circuit::builtinDescription("arduino-demo"),
                                 Json::parse(R"({"op":"batch","operations":[{"op":"add","type":"push-button","id":"loose","at":{"a":"h27","b":"h29"}},
                                                 {"op":"addWire","from":"j27","to":"j10"}]})"));
    require(edited);
    const auto floating = [](testing::Bench& bench) {
        const auto found = bench.circuit().diagnose();
        return named(found, "floating-input") != nullptr;
    };
    const auto run = [&](test::AvrAssembler& program) {
        auto bench = std::make_unique<testing::Bench>(mcu::create("atmega328p"));
        bench->attach(edited->circuit);
        bench->load(program.image());
        bench->runFor(1ms);
        return bench;
    };

    section("with no firmware, nothing is known of the reads: it is noted", [&] {
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(edited->circuit);
        check(floating(bench));
    });
    section("a firmware that never reads the port", [&] {
        test::AvrAssembler program;
        program.rjmp(-1);
        check(!floating(*run(program)));
    });
    section("IN of PIND reads the pin; a reset forgets it until it is read again", [&] {
        test::AvrAssembler program;
        program.in(16, 0x09).rjmp(-1);
        auto bench = run(program);
        check(floating(*bench));
        bench->mcu().reset();
        check(!floating(*bench));
    });
    section("SBIS looks at its own bit only", [&] {
        test::AvrAssembler other;
        other.sbis(0x09, 3).rjmp(-1).rjmp(-2);
        check(!floating(*run(other)));
        test::AvrAssembler same;
        same.sbis(0x09, 2).rjmp(-1).rjmp(-2);
        check(floating(*run(same)));
    });
    section("writing to PINx toggles the output and reads nothing", [&] {
        test::AvrAssembler program;
        program.sbi(0x09, 2).rjmp(-1);
        check(!floating(*run(program)));
    });
    section("an SPI master watches its SS input, not an SS it drives", [&] {
        test::AvrAssembler input;
        input.ldi(16, 0x50).out(0x2C, 16).rjmp(-1);  // SPCR = SPE | MSTR
        check(!run(input)->mcu().pin("PB2")->ignoredByFirmware());
        test::AvrAssembler output;
        output.sbi(0x04, 2).ldi(16, 0x50).out(0x2C, 16).rjmp(-1);  // DDRB2: SS is driven
        check(run(output)->mcu().pin("PB2")->ignoredByFirmware());
    });
}};

const Scenario aTerminalAloneOnAStripIsNoted{"A terminal on a strip where nothing else arrives is noted", {"circuit", "diagnostics"}, [] {
    dg::Facts facts;
    facts.nets  = {net(false, false, {}, 1), net(false, false, {}, 2)};
    facts.parts = {resistor("r-1", 0, 1)};
    const auto found = dg::unconnectedTerminal(facts);
    require(found.size() == 1);
    checkEqual(found[0].holes, std::vector<std::string>{"h1"});
    facts.nets[0].connections = 2;
    check(dg::unconnectedTerminal(facts).empty());
    facts.nets[0].connections = 1;
    facts.nets[0].rail        = true;  // A part on a rail is connected to the supply
    check(dg::unconnectedTerminal(facts).empty());
}};

const Scenario aDipoleOnOneNetDoesNothing{"A dipole with both ends on the same net is noted", {"circuit", "diagnostics"}, [] {
    dg::Facts facts;
    facts.nets  = {net(false), net(false)};
    facts.parts = {resistor("r-1", 0, 0)};
    require(dg::bothEndsSameNet(facts).size() == 1);
    facts.parts = {resistor("r-1", 0, 1)};
    check(dg::bothEndsSameNet(facts).empty());
}};

const Scenario theDemonstrationCircuitsAreClean{"The circuits provided have no error and no warning", {"circuit", "diagnostics"}, [] {
    for (const auto& name : circuit::builtinNames()) {
        const auto note = info(name);
        // The chip of the circuit, of any family: a microcontroller, or the FPGA of fpga-blink.
        auto device = mcu::createDevice(circuit::builtinDescription(name).at("chip").at("mcu").get<std::string>());
        auto model  = build(circuit::builtinDescription(name));
        require(device != nullptr);
        require(model->attach(*device));
        for (const auto& diagnostic : model->diagnose()) {
            const auto what = info(diagnostic.rule + ": " + diagnostic.message);
            check(diagnostic.severity == "info");
        }
    }
}};

const Scenario theExamplesStayCleanWhileTheyRun{"The circuits provided have no error and no warning with their firmware running", {"circuit", "diagnostics"}, [] {
    const std::pair<const char*, const char*> examples[] = {
        {"arduino-demo", "demo"},          {"arduino-demo", "pwm"},                 {"seven-segment", "counter"},          {"led-buttons", "buttons"},
        {"rgb-fade", "rgb_fade"},          {"buzzer-melody", "buzzer_melody"},      {"tft-spi-demo", "tft_spi"},           {"lcd1602-demo", "lcd1602"},
        {"lcd1602-i2c-demo", "lcd1602_i2c"}, {"shift-register-chase", "shift_register_chase"}, {"servo-sweep", "servo_sweep"}, {"ws2812-rainbow", "ws2812_rainbow"},
        {"pwm-dac", "pwm_dac"},            {"transistor-switch", "transistor_switch"}, {"button-debounce", "button_debounce"}, {"night-light", "night_light"}, {"lm75-demo", "lm75_read"},
        {"thermostat", "thermostat"},      {"encoder-menu", "encoder"},       {"keypad-lock", "keypad"},         {"attiny424-demo", "attiny424_tca"},     {"atmega2560-demo", "blink_mega"},
    };
    for (const auto& [name, firmware] : examples) {
        const auto path = firmwareDir / (std::string{firmware} + ".hex");
        if (!std::filesystem::exists(path))
            continue;
        const auto note = info(std::string{name} + " + " + firmware);
        testing::Bench bench{mcu::create(circuit::builtinDescription(name).at("chip").at("mcu").get<std::string>())};
        bench.attach(circuit::builtinDescription(name));
        bench.load(std::filesystem::path{path});
        dg::Monitor monitor;
        // 2 s of emulation, looked at every 10 ms: what is shown is what held 150 ms.
        for (int step = 1; step <= 200; ++step) {
            bench.mcu().run(bench.mcu().clockHz() / 100);
            bench.circuit().update();
            monitor.update(bench.circuit().diagnose(), step * 0.01);
            for (const auto& diagnostic : monitor.shown()) {
                const auto what = info(diagnostic.rule + ": " + diagnostic.message);
                check(diagnostic.severity == "info");
            }
        }
    }
}};

const Scenario aDimmedLedSaysNothing{"A LED on a PWM output at 50 % with its resistor shows no diagnostic for 2 s", {"circuit", "diagnostics"}, [] {
    const auto path = firmwareDir / "pwm.hex";
    if (!std::filesystem::exists(path))
        skip(path.string(), " is missing: build the firmware (see firmware/README.md)");
    testing::Bench bench{mcu::create("atmega328p")};
    bench.attach(circuit::builtinDescription("arduino-demo"));
    bench.load(std::filesystem::path{path});
    dg::Monitor monitor;
    int         changes = 0;
    for (int step = 1; step <= 2000; ++step) {
        bench.mcu().run(bench.mcu().clockHz() / 1000 + 7);  // Not in step with the PWM
        bench.circuit().update();
        changes += monitor.update(bench.circuit().diagnose(), step * 0.001);
        for (const auto& diagnostic : monitor.shown())
            check(diagnostic.severity == "info");
    }
    check(changes <= 1);  // The infos of the circuit appear once, and nothing comes and goes
}};

const Scenario theCorrectionOfALedWithoutAResistor{"The correction of a LED without a resistor is an ordinary operation: the diagnostic goes, the LED still lights", {"circuit", "diagnostics"}, [] {
    const auto path = firmwareDir / "blink.hex";
    if (!std::filesystem::exists(path))
        skip(path.string(), " is missing: build the firmware (see firmware/README.md)");
    auto device = mcu::create("atmega328p");
    auto model  = build(bareLed());
    require(model->attach(*device));
    const auto found = model->diagnose();
    require(!found.empty());
    const auto* bare = named(found, "led-without-resistor");
    require(bare != nullptr);
    checkEqual(bare->components, std::vector<std::string>{"led-d13"});
    require(!bare->fix.is_null());
    checkEqual(bare->fix.at("label"), "Add a 220 Ω resistor");

    const auto fixed = circuit::apply(bareLed(), bare->fix.at("operation"));
    require(fixed);
    auto repaired = build(fixed->circuit);
    auto other    = mcu::create("atmega328p");
    require(repaired->attach(*other));
    check(named(repaired->diagnose(), "led-without-resistor") == nullptr);

    testing::Bench bench{mcu::create("atmega328p")};
    bench.attach(fixed->circuit);
    bench.load(path);
    bool lit = false;
    for (int i = 0; i < 20 && !lit; ++i) {
        bench.runFor(100ms);
        lit = bench.component("led-d13").state("brightness") > 0.5;
    }
    check(lit);
}};

const Scenario aLedTurnedRoundIsTurnedBack{"A LED turned round is reported with a correction that turns it back", {"circuit", "diagnostics"}, [] {
    auto edited = circuit::apply(circuit::builtinDescription("arduino-demo"),
                                 Json::parse(R"({"op":"move","id":"led-d13","holes":{"anode":"f23","cathode":"f22"}})"));
    require(edited);
    auto device = mcu::create("atmega328p");
    auto model  = build(edited->circuit);
    require(model->attach(*device));
    const auto found = model->diagnose();
    const auto* turned = named(found, "led-reversed");
    require(turned != nullptr);
    require(!turned->fix.is_null());
    const auto back = circuit::apply(edited->circuit, turned->fix.at("operation"));
    require(back);
    checkEqual(find(back->circuit, "led-d13").at("at"), find(circuit::builtinDescription("arduino-demo"), "led-d13").at("at"));
}};

const Scenario aDiagnosticMustHoldBeforeItIsShown{"A diagnostic is shown after 150 ms of simulated time, and goes with its cause", {"circuit", "diagnostics"}, [] {
    circuit::diagnostics::Monitor monitor;
    circuit::Diagnostic           flicker{"led-without-resistor", "warning", {"led-1"}, {"f1"}, "message", nullptr};
    check(!monitor.update({flicker}, 0.000));
    check(monitor.shown().empty());
    check(!monitor.update({flicker}, 0.100));
    check(monitor.update({flicker}, 0.160));
    require(monitor.shown().size() == 1);
    check(!monitor.update({flicker}, 0.500));
    // A diagnostic that goes away and comes back starts its hold again.
    check(monitor.update({}, 0.600));
    check(monitor.shown().empty());
    check(!monitor.update({flicker}, 0.700));
    check(monitor.update({flicker}, 0.860));
    // A short circuit is an alert: it shows as soon as it is found, then goes with its cause.
    circuit::Diagnostic alert{"short-circuit", "error", {}, {}, "Short circuit", nullptr};
    monitor.clear();
    check(monitor.update({alert}, 5.000));
    check(monitor.update({}, 5.010));
    // A PWM output (found for 2 ms in 4) never holds: the mean of what it shows is nothing.
    monitor.clear();
    bool shown = false;
    for (int i = 0; i < 200; ++i)
        shown = monitor.update(i % 2 ? std::vector<circuit::Diagnostic>{flicker} : std::vector<circuit::Diagnostic>{}, i * 0.002) || shown;
    check(!shown);
    check(monitor.shown().empty());
}};

const Scenario aPartCanIgnoreARule{"A part that ignores a rule (view.ignored) no longer hears about it", {"circuit", "diagnostics"}, [] {
    auto edited = circuit::apply(bareLed(), Json::parse(R"({"op":"setView","id":"led-d13","view":{"ignored":["led-without-resistor"]}})"));
    require(edited);
    auto device = mcu::create("atmega328p");
    auto model  = build(edited->circuit);
    require(model->attach(*device));
    check(named(model->diagnose(), "led-without-resistor") == nullptr);
}};

const Scenario aPartThatDissipatesTooMuchOverheats{"A part beyond the power of its package overheats", {"circuit", "diagnostics"}, [] {
    given("a 22 ohm resistor straight across 5 V (1.14 W)", [&] {
        const auto board = [](double ohms) {
            return Json{{"formatVersion", 1}, {"name", "Hot"}, {"board", {{"type", "breadboard"}, {"columns", 30}}},
                        {"chip", {{"mcu", "atmega328p"}, {"column", 3}}},
                        {"components", Json::array({{{"id", "r-1"}, {"type", "resistor"}, {"at", {{"a", "a20"}, {"b", "a24"}}}, {"properties", {{"resistance", ohms}}}}})},
                        {"wires", Json::array({{{"from", "T+20"}, {"to", "b20"}}, {{"from", "B-24"}, {"to", "b24"}}})}};
        };
        const auto diagnose = [&](double ohms) {
            testing::Bench bench{mcu::create("atmega328p")};
            bench.attach(board(ohms));
            bench.circuit().update();
            return bench.circuit().diagnose();
        };
        then("it says what it dissipates and what it stands", [&] {
            const auto found = diagnose(22);
            const auto* hot = named(found, "overheating");
            require(hot != nullptr);
            checkEqual(hot->components.front(), std::string{"r-1"});
            check(hot->message.contains("1.14 W"));
        });
        then("with 220 ohm (0.11 W) nothing is said", [&] { check(named(diagnose(220), "overheating") == nullptr); });
    });
}};

const Scenario aShortOfAPinShowsWhereToLook{"A short of an output points at the wires of its net", {"circuit", "diagnostics"}, [] {
    dg::Facts facts;
    facts.nets   = {net(false, false, {"D2"})};
    facts.pins   = {{"D2", 0, true, false, 0.1}};
    facts.wires  = {{"wire-1", "e5", "B-5", 0}};
    facts.shorts = {"Short circuit: output D2 (5 V) and the ground rail (0 V) are connected together; output D2 carries 0.2 A"};
    const auto found = dg::shortCircuit(facts);
    require(found.size() == 1u);
    checkEqual(found.front().components, std::vector<std::string>{"wire-1"});
    checkEqual(found.front().holes.size(), 2u);
}};

const Scenario theAdcFollowsTheDutyCycle{"The ADC of the PWM DAC follows the duty cycle within 2 counts, and the transistor keeps the pin under 5 mA", {"circuit", "components"}, [] {
    const auto dac = firmwareDir / "pwm_dac.hex", sw = firmwareDir / "transistor_switch.hex";
    if (!std::filesystem::exists(dac) || !std::filesystem::exists(sw))
        skip("the firmware is missing: build it (see firmware/README.md)");
    given("the PWM DAC run for three seconds", [&] {
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(circuit::builtinDescription("pwm-dac"));
        bench.load(dac);
        // (OCR0A + 1) / 256 of 5 V, on a converter of 1024 counts.
        bench.mcu().run(bench.mcu().clockHz() * 33 / 10);
        // What the firmware read and wrote on the serial port: (OCR0A + 1) / 256 of 5 V, on a converter of 1024 counts.
        const auto& output = bench.serial().output();
        const auto  note   = info(output);
        for (const auto& [duty, count] : {std::pair{"D=10 A=", 104}, std::pair{"D=50 A=", 512}, std::pair{"D=90 A=", 920}}) {
            const auto at = output.find(duty);
            require(at != std::string::npos);
            check(std::abs(std::stoi(output.substr(at + std::string_view{duty}.size(), 4)) - count) <= 2);
        }
    });
    given("the transistor switch with its 25 ohm load, the pin high", [&] {
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(circuit::builtinDescription("transistor-switch"));
        bench.load(sw);
        bench.mcu().run(bench.mcu().clockHz() / 10);
        bench.circuit().update();
        then("it saturates, the load takes 200 mA and the pin less than 5 mA", [&] {
            const auto at   = [&](const char* name) { return bench.circuit().state("q1", name).value_or(-1); };
            const auto note = info(std::format("collector {} A, vce {}, region {}, base {}", at("collectorCurrent"), at("vce"), at("region"), at("baseCurrent")));
            checkEqual(at("region"), 2.0);
            check(at("collectorCurrent") > 0.19);
            check(at("collectorCurrent") < 0.21);
            check(at("overheating") == 0.0);
            check(std::abs(bench.circuit().pinCurrent("D5")) < 0.005);
        });
    });
}};
