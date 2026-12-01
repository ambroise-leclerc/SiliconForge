// Transient electrical model (#136, ADR 0013): capacitors, inductors and first-order elements integrated by implicit
// Euler between the events of the circuit. Every expected value follows from the analytical solution of the circuit
// (an exponential, a ripple formula, a duty cycle), not from the model's own output.

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/mcu/Registry.hpp>
#include <siliconforge/testing/Bench.hpp>

#include "../support/AvrAssembler.hpp"
#include "../support/JsonChecks.hpp"

#include <webfront/testing/Bdd.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <string>
#include <utility>
#include <vector>

using namespace webfront::bdd;

using namespace siliconforge;
using namespace std::chrono_literals;
using siliconforge::test::AvrAssembler;
using Json = nlohmann::json;

namespace {
constexpr double clockHz = 16'000'000.0;

/// An ATmega328P at column 3 of a 30-column board: D2 is the bottom strip of column 6, D6 of column 14; A0 is the top
/// strip of column 8.
/// Vectors, not Json: a braced list of one Json is that Json for MSVC, not an array of it.
Json board(const std::vector<Json>& components, const std::vector<Json>& wires) {
    return {{"formatVersion", 1},
            {"name", "Transient"},
            {"board", {{"type", "breadboard"}, {"columns", 30}}},
            {"chip", {{"mcu", "atmega328p"}, {"column", 3}}},
            {"components", Json(components)},
            {"wires", Json(wires)}};
}

Json part(std::string id, std::string type, Json at, Json properties = Json::object()) {
    return {{"id", std::move(id)}, {"type", std::move(type)}, {"at", std::move(at)}, {"properties", std::move(properties)}};
}

Json wire(std::string from, std::string to) { return {{"from", std::move(from)}, {"to", std::move(to)}, {"color", "yellow"}}; }

/// A bench whose firmware only loops: the clock runs, no pin moves.
testing::Bench idleBench(Json description, const circuit::Library& library = circuit::Library::builtin()) {
    testing::Bench bench{mcu::create("atmega328p")};
    bench.attach(std::move(description), library);
    bench.load(AvrAssembler{}.rjmp(-1).image());
    return bench;
}

/// A resistor from the probe on D2 to the bottom strip of column 18, and `element` from there to the ground rail.
Json probeSeries(double resistance, Json element) {
    element["at"] = {{"a", "b18"}, {"b", "b20"}};
    return board({part("r", "resistor", {{"a", "a6"}, {"b", "a18"}}, {{"resistance", resistance}}), std::move(element)}, {wire("a20", "B-20")});
}

/// Runs the MCU for `seconds` and brings the circuit to that instant.
void runFor(testing::Bench& bench, double seconds) {
    bench.mcu().run(static_cast<Cycles>(std::llround(seconds * clockHz)));
    bench.circuit().update();
}

double capacitorVolts(testing::Bench& bench, std::string_view id = "c") { return bench.component(id).state("voltage"); }
}  // namespace

const Scenario anRcChargesAndDischargesAlongItsExponential{"An RC charges and discharges along its exponential", {"circuit", "transient"}, [] {
    given("10 kohm and 100 nF fed by a probe on D2 (tau = 1 ms)", [&] {
        auto bench = idleBench(probeSeries(10'000, part("c", "capacitor", {}, {{"capacitance", 100e-9}})));
        checkEqual(capacitorVolts(bench), 0.0);
        when("the probe applies 5 V", [&] {
            require(bench.circuit().force("D2", 5.0));
            then("the capacitor follows 5 (1 - exp(-t / tau)) within 2 %", [&] {
                double elapsed = 0;
                for (const double t : {0.5, 1.0, 2.0, 3.0}) {
                    runFor(bench, (t - elapsed) * 1e-3);
                    elapsed         = t;
                    const auto note = info("t = ", t, " tau");
                    checkEqual(capacitorVolts(bench), approx(5.0 * (1.0 - std::exp(-t))).epsilon(0.02));
                }
            });
            then("at one time constant it reaches 63.2 % of 5 V", [&] {
                runFor(bench, 1e-3);
                checkEqual(capacitorVolts(bench) / 5.0, approx(0.632).epsilon(0.02));
                checkEqual(bench.component("c").state("charge"), approx(100e-9 * capacitorVolts(bench)));
                check(bench.component("c").state("current") > 0.0);
            });
        });
        when("it is charged and the probe goes to 0 V", [&] {
            require(bench.circuit().force("D2", 5.0));
            runFor(bench, 20e-3);
            checkEqual(capacitorVolts(bench), approx(5.0).margin(1e-3));
            require(bench.circuit().force("D2", 0.0));
            then("it discharges to 36.8 % in one time constant, within 2 %", [&] {
                runFor(bench, 1e-3);
                checkEqual(capacitorVolts(bench) / 5.0, approx(0.368).epsilon(0.02));
                check(bench.component("c").state("current") < 0.0);
            });
        });
    });
}};

const Scenario theCurrentOfAnRlFollowsItsExponential{"The current of an RL follows its exponential", {"circuit", "transient"}, [] {
    given("1 kohm and 1 H (0.5 ohm winding) fed by a probe on D2", [&] {
        auto bench = idleBench(probeSeries(1000, part("l", "inductor", {}, {{"inductance", 1.0}, {"resistance", 0.5}})));
        const double total = 1000.5;
        const double tau   = 1.0 / total;
        const double steady = 5.0 / total;
        when("the probe applies 5 V", [&] {
            require(bench.circuit().force("D2", 5.0));
            then("the current is 5 / R (1 - exp(-t / tau)) within 2 %", [&] {
                double elapsed = 0;
                for (const double t : {0.5, 1.0, 2.0, 3.0}) {
                    runFor(bench, (t - elapsed) * tau);
                    elapsed    = t;
                    const auto note = info("t = ", t, " tau");
                    checkEqual(bench.component("l").state("current"), approx(steady * (1.0 - std::exp(-t))).epsilon(0.02));
                }
            });
            then("once settled, the inductor is its winding: the current is 5 / R and it drops 0.5 ohm of it", [&] {
                runFor(bench, 20 * tau);
                checkEqual(bench.component("l").state("current"), approx(steady).epsilon(1e-4));
                // At rest, less than 1 uA is left to move: at most 1 mV across 1 kohm.
                checkEqual(bench.component("l").state("voltage"), approx(0.5 * steady).margin(1e-3));
            });
        });
    });
}};

const Scenario aPwmThroughAnRcAveragesItsDutyCycle{"A 490 Hz PWM through an RC gives its average and the ripple of the formula", {"circuit", "transient"}, [] {
    given("a 0-5 V square wave at 490 Hz, 50 %, through an RC of ten periods", [&] {
        const double period = 1.0 / 490.0;
        const double tau    = 10.0 * period;
        // The node of the RC is wired to A0: what an oscilloscope probe there sees is a point per step of the model.
        auto bench = idleBench(board({part("gbf", "signal-generator", {{"output", "i18"}, {"common", "i20"}}),
                                      part("r", "resistor", {{"a", "g18"}, {"b", "g26"}}, {{"resistance", 10'000}}),
                                      part("c", "capacitor", {{"a", "h26"}, {"b", "h28"}}, {{"capacitance", tau / 10'000}})},
                                     {wire("h20", "T-20"), wire("j28", "T-28"), wire("i26", "i8")}));
        auto&                                  circuit = bench.circuit();
        std::vector<std::pair<Cycles, double>> points;
        bench.pin("A0").subscribeSignal([&](const Pin& changed, Cycles at) { points.emplace_back(at, changed.voltage(5.0)); });
        require(circuit.set("gbf", "waveform", 1));
        require(circuit.set("gbf", "frequency", 490));
        require(circuit.set("gbf", "amplitude", 2.5));
        require(circuit.set("gbf", "offset", 2.5));
        require(circuit.set("gbf", "enabled", 1));
        when("it has settled (ten time constants) and runs ten periods more", [&] {
            bench.mcu().run(static_cast<Cycles>(10 * tau * clockHz));
            const auto from = bench.mcu().cycles();
            bench.mcu().run(static_cast<Cycles>(10 * period * clockHz));
            const auto to = bench.mcu().cycles();
            // The trace between the points of the steps, as the oscilloscope draws it.
            std::vector<std::pair<Cycles, double>> window;
            for (const auto& point : points)
                if (point.first >= from && point.first <= to)
                    window.push_back(point);
            require(window.size() > 40);
            then("the average is 2.5 V within 2 %", [&] {
                double area = 0;
                for (std::size_t i = 1; i < window.size(); ++i)
                    area += (window[i].second + window[i - 1].second) / 2 * static_cast<double>(window[i].first - window[i - 1].first);
                checkEqual(area / static_cast<double>(window.back().first - window.front().first), approx(2.5).epsilon(0.02));
            });
            then("the ripple is 5 tanh(T / 4 tau) within 10 %", [&] {
                const auto [low, high] = std::ranges::minmax_element(window, {}, &std::pair<Cycles, double>::second);
                checkEqual(high->second - low->second, approx(5.0 * std::tanh(period / (4.0 * tau))).epsilon(0.10));
            });
            then("the model never rests: the wave keeps it moving", [&] {
                const auto before = circuit.scheduledSteps();
                runFor(bench, 10 * period);
                check(circuit.scheduledSteps() > before);
            });
        });
    });
}};

const Scenario capacitorsWithoutADcPathAreSolved{"Capacitors in series, a capacitive divider and a floating capacitor are solved", {"circuit", "transient"}, [] {
    // The probe on D2 is wired to the bottom strip of column 20; two capacitors go from there to ground through column 22.
    const auto divider = [](double top, double bottom) {
        return board({part("c1", "capacitor", {{"a", "b20"}, {"b", "b22"}}, {{"capacitance", top}}),
                      part("c2", "capacitor", {{"a", "c22"}, {"b", "c24"}}, {{"capacitance", bottom}}),
                      part("floating", "capacitor", {{"a", "h24"}, {"b", "h26"}}, {{"capacitance", 1e-6}})},
                     {wire("a6", "a20"), wire("a24", "B-24")});
    };
    given("two equal capacitors in series", [&] {
        auto bench = idleBench(divider(100e-9, 100e-9));
        require(bench.circuit().force("D2", 5.0));
        runFor(bench, 5e-3);
        then("the middle is at half the voltage and both hold 2.5 V", [&] {
            checkEqual(*bench.circuit().voltageAt("d22"), approx(2.5).epsilon(1e-3));
            checkEqual(capacitorVolts(bench, "c1"), approx(2.5).epsilon(1e-3));
            checkEqual(capacitorVolts(bench, "c2"), approx(2.5).epsilon(1e-3));
        });
        then("the capacitor between two floating nets holds nothing", [&] {
            checkEqual(capacitorVolts(bench, "floating"), approx(0.0).margin(1e-9));
            check(std::isfinite(*bench.circuit().voltageAt("j24")));
            check(bench.circuit().shorts().empty());
        });
    });
    given("100 nF over 300 nF", [&] {
        auto bench = idleBench(divider(100e-9, 300e-9));
        require(bench.circuit().force("D2", 5.0));
        runFor(bench, 5e-3);
        then("the middle divides by the capacitances: 5 C1 / (C1 + C2) = 1.25 V", [&] {
            checkEqual(*bench.circuit().voltageAt("d22"), approx(1.25).epsilon(1e-3));
            checkEqual(capacitorVolts(bench, "c1") + capacitorVolts(bench, "c2"), approx(5.0).epsilon(1e-3));
        });
        then("with no current left to flow, the model rests", [&] {
            const auto before = bench.circuit().scheduledSteps();
            runFor(bench, 5e-3);
            checkEqual(bench.circuit().scheduledSteps(), before);
        });
    });
}};

const Scenario theAdcReadsTheDutyCycleThroughAnRc{"A firmware reads the duty cycle of its PWM on the ADC through an RC", {"circuit", "transient", "adc"}, [] {
    // Timer0 phase-correct PWM on D6 (490 Hz, duty OCR0A / 255) through 10 kohm into 2.04 uF (ten periods), the node wired
    // to A0. The firmware sums 256 conversions and stores the rounded average at 0x100 (low, high), a counter at 0x102.
    const auto firmware = [](unsigned compare) {
        AvrAssembler program;
        program.eor(1, 1)
            .ldi(16, 0x40).out(0x0A, 16)            // DDRD: PD6 (OC0A) is an output
            .ldi(16, compare).out(0x27, 16)         // OCR0A
            .ldi(16, 0x81).out(0x24, 16)            // TCCR0A: COM0A1, WGM00 (phase-correct PWM)
            .ldi(16, 0x03).out(0x25, 16)            // TCCR0B: clk/64
            .ldi(16, 0x40).sts(0x7C, 16)            // ADMUX: AVcc reference, channel 0
            .eor(20, 20).eor(21, 21).eor(22, 22)    // loop: the sum
            .ldi(24, 0)                             // 256 conversions
            .ldi(16, 0xC7).sts(0x7A, 16)            // sample: ADEN, ADSC, clk/128
            .lds(16, 0x7A).sbrc(16, 6).rjmp(-4)     // wait: until ADSC clears
            .lds(17, 0x78).lds(18, 0x79)            // ADCL then ADCH
            .add(20, 17).adc(21, 18).adc(22, 1)
            .dec(24).brne(-16)                      // to sample
            .add(20, 20).adc(21, 1).adc(22, 1)      // sum / 256, rounded
            .sts(0x100, 21).sts(0x101, 22)
            .inc(25).sts(0x102, 25)
            .rjmp(-31);                             // to loop
        return program.image();
    };
    const double period = 510.0 * 64.0 / clockHz;
    const auto   circuitOf = [&] {
        return board({part("r", "resistor", {{"a", "a14"}, {"b", "a24"}}, {{"resistance", 10'000}}),
                      part("c", "capacitor", {{"a", "b24"}, {"b", "b26"}}, {{"capacitance", 10.0 * period / 10'000}})},
                     {wire("a26", "B-26"), wire("c24", "g8")});
    };
    for (const unsigned compare : {26u, 128u, 230u}) {
        given(std::format("OCR0A = {} ({:.1f} %)", compare, compare / 2.55), [&] {
            testing::Bench bench{mcu::create("atmega328p")};
            bench.attach(circuitOf());
            bench.load(firmware(compare));
            bench.runFor(300ms);
            then("the average read is the duty cycle times 1024, within 2 LSB", [&] {
                const auto memory = bench.mcu().readMemory(MemorySpace::Data, 0x100, 3);
                check(memory[2] > 0);  // At least one average was stored.
                const auto read = static_cast<double>(memory[0] | memory[1] << 8);
                checkEqual(read, approx(compare / 255.0 * 1024.0).margin(2.0));
            });
        });
    }
}};

const Scenario aSlowRampMakesOneEdgeAtTheThreshold{"A slow ramp on a digital input makes one edge, dated at its threshold", {"circuit", "transient"}, [] {
    given("a supply limited to 5 mA charging 10 uF wired to D2: 0 to 5 V in 10 ms", [&] {
        auto bench = idleBench(board({part("psu", "bench-supply", {{"positive", "i20"}, {"negative", "i22"}}),
                                      part("c", "capacitor", {{"a", "j20"}, {"b", "j22"}}, {{"capacitance", 10e-6}})},
                                     {wire("h22", "T-22"), wire("g20", "d6")}));
        auto& circuit = bench.circuit();
        require(circuit.set("psu", "currentLimit", 0.005));
        bench.runFor(1ms);
        checkEqual(bench.pin("D2").state(), PinState::Low);
        const auto start = bench.mcu().cycles();
        require(circuit.set("psu", "enabled", 1));
        when("the ramp goes to 5 V", [&] {
            bench.runFor(15ms);
            then("the supply ends in constant voltage at 5 V", [&] {
                checkEqual(capacitorVolts(bench), approx(5.0).margin(1e-3));
                checkEqual(bench.component("psu").state("mode"), 1.0);
            });
            then("D2 rose once, at the cycle the node reaches VIH = 0.6 Vcc", [&] {
                std::vector<Cycles> rising;
                for (const auto& transition : bench.transitions("D2"))
                    if (transition.state == PinState::High)
                        rising.push_back(transition.at);
                requireEqual(rising.size(), 1);
                // The node is the capacitor plus the drop of the current across its ESR.
                const double crossing = (0.6 * 5.0 - 0.05 * 0.005) * 10e-6 / 0.005;
                checkEqual(static_cast<double>(rising.front() - start), approx(crossing * clockHz).margin(1.0));
            });
        });
    });
}};

const Scenario anRcResetHoldsThePinLow{"An RC reset holds its pin low for the time it takes to reach VIH", {"circuit", "transient"}, [] {
    // The RESET pin of the ATmega328P is not emulated: the RC is wired to D2, an input as the reset input would be.
    given("10 kohm from the supply rail and 10 uF to ground on D2", [&] {
        auto bench = idleBench(board({part("r", "resistor", {{"a", "b20"}, {"b", "b24"}}, {{"resistance", 10'000}}),
                                      part("c", "capacitor", {{"a", "c20"}, {"b", "c22"}}, {{"capacitance", 10e-6}})},
                                     {wire("a6", "a20"), wire("a24", "B+24"), wire("a22", "B-22")}));
        const double expected = -0.1 * std::log(1.0 - 0.6);  // tau ln(1 / (1 - 0.6)): 91.6 ms
        const auto   released = [&](Cycles from) {
            bench.runFor(200ms);
            for (const auto& transition : bench.transitions("D2"))
                if (transition.at >= from && transition.state == PinState::High)
                    return static_cast<double>(transition.at - from) / clockHz;
            return -1.0;
        };
        then("after the start, the pin is low until tau ln(1 / 0.4)", [&] {
            checkEqual(bench.pin("D2").state(), PinState::Low);
            checkEqual(released(0), approx(expected).epsilon(0.01));
        });
        then("after a restart(), the capacitor is discharged and the pin is held low again as long", [&] {
            (void)released(0);
            checkEqual(bench.pin("D2").state(), PinState::High);
            const auto at = bench.mcu().cycles();
            bench.circuit().restart();
            checkEqual(capacitorVolts(bench), 0.0);
            checkEqual(bench.pin("D2").state(), PinState::Low);
            checkEqual(released(at), approx(expected).epsilon(0.01));
        });
    });
}};

const Scenario aDecouplingCapacitorCostsNothing{"A decoupling capacitor and a settled RC schedule no step", {"circuit", "transient", "rest"}, [] {
    given("the Arduino demo with 100 nF between its supply columns", [&] {
        auto description = circuit::builtinDescription("arduino-demo");
        description["components"].push_back(part("c-decoupling", "capacitor", {{"a", "c12"}, {"b", "c13"}}, {{"capacitance", 100e-9}}));
        testing::Bench bench{mcu::create("atmega328p")};
        bench.attach(description);
        const auto path = std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "demo.hex";
        if (!std::filesystem::exists(path))
            skip(path.string(), " is missing: build the firmware (see firmware/README.md)");
        bench.load(path);
        when("the demo runs for a second", [&] {
            bench.runFor(1s);
            then("no integration step was ever scheduled and the capacitor holds the supply", [&] {
                checkEqual(bench.circuit().scheduledSteps(), std::uint64_t{0});
                checkEqual(capacitorVolts(bench, "c-decoupling"), approx(5.0));
                check(bench.circuit().warnings().empty());
            });
        });
    });
    given("an RC charged from the probe on D2", [&] {
        auto bench = idleBench(probeSeries(10'000, part("c", "capacitor", {}, {{"capacitance", 100e-9}})));
        require(bench.circuit().force("D2", 5.0));
        when("it has settled", [&] {
            runFor(bench, 20e-3);
            const auto settled = bench.circuit().scheduledSteps();
            check(settled > 0);
            then("nothing is scheduled any more until an event", [&] {
                runFor(bench, 50e-3);
                checkEqual(bench.circuit().scheduledSteps(), settled);
                require(bench.circuit().force("D2", 0.0));
                runFor(bench, 1e-3);
                check(bench.circuit().scheduledSteps() > settled);
            });
        });
    });
}};

const Scenario theObserverSeesEveryStep{"The observer of the circuit is called at every step that changes a state", {"circuit", "transient"}, [] {
    given("an RC charging", [&] {
        auto              bench = idleBench(probeSeries(10'000, part("c", "capacitor", {}, {{"capacitance", 100e-9}})));
        std::vector<double> seen;
        bench.circuit().onChange([&](Cycles) { seen.push_back(capacitorVolts(bench)); });
        require(bench.circuit().force("D2", 5.0));
        bench.runFor(2ms);
        then("each call sees a higher voltage, about twenty per time constant", [&] {
            check(seen.size() >= 30);
            check(std::ranges::is_sorted(seen));
        });
    });
}};

const Scenario tooFastAnElementIsInstantaneous{"An element faster than the clock can step is solved in steady state, with a warning", {"circuit", "transient"}, [] {
    given("10 ohm and 1 nF (10 ns) on the probe of D2", [&] {
        auto bench = idleBench(probeSeries(10, part("c", "capacitor", {}, {{"capacitance", 1e-9}})));
        require(bench.circuit().force("D2", 5.0));
        then("the circuit warns, with the JSON Pointer of the component", [&] {
            requireEqual(bench.circuit().warnings().size(), 1);
            checkEqual(bench.circuit().warnings().front(), std::string{"/components/1: time constant 10 ns is below what this clock can step"});
            checkEqual(bench.circuit().view().at("warnings").size(), 1);
        });
        then("the capacitor follows its source at once (settled to 0.1 %), and nothing is stepped", [&] {
            checkEqual(capacitorVolts(bench), approx(5.0).epsilon(1e-3));
            const auto before = bench.circuit().scheduledSteps();
            runFor(bench, 1e-3);
            checkEqual(bench.circuit().scheduledSteps(), before);
        });
    });
}};

const Scenario aFirstOrderElementJoinsItsTarget{"A first-order element joins its target with its time constant", {"circuit", "transient"}, [] {
    circuit::Library library = circuit::Library::builtin();
    const auto       lag     = [&](std::string type, double timeConstant) {
        require(library.add({{"formatVersion", 1},
                             {"type", type},
                             {"name", "Lag"},
                             {"terminals", {{{"name", "a"}}, {{"name", "b"}}}},
                             {"properties", {{"timeConstant", {{"type", "number"}, {"unit", "s"}, {"default", timeConstant}, {"minimum", 1e-9}, {"maximum", 100}}}}},
                             {"footprint", {{"kind", "span"}, {"minimum", 1}, {"maximum", 3}}},
                             {"model", {{"elements", {{{"type", "first-order"}, {"between", {"a", "b"}}}}}}},
                             {"state", {{"target", {{"type", "number"}, {"default", 0}, {"interactive", true}}}, {"value", {{"type", "number"}, {"default", 0}}}}}}));
    };
    lag("lag", 0.01);
    lag("fast-lag", 1e-6);
    given("an element of 10 ms", [&] {
        auto bench = idleBench(board({part("lag", "lag", {{"a", "h24"}, {"b", "h26"}})}, {}), library);
        require(bench.circuit().set("lag", "target", 1.0));
        then("it reaches 1 - 1/e of its target in one time constant, and rests once there", [&] {
            runFor(bench, 0.01);
            checkEqual(bench.component("lag").state("value"), approx(1.0 - std::exp(-1.0)).epsilon(1e-4));
            runFor(bench, 0.2);
            const auto settled = bench.circuit().scheduledSteps();
            runFor(bench, 0.1);
            checkEqual(bench.circuit().scheduledSteps(), settled);
            checkEqual(bench.component("lag").state("value"), approx(1.0).margin(1e-3));
        });
    });
    given("an element of 1 us, below what 16 MHz can step", [&] {
        auto bench = idleBench(board({part("lag", "fast-lag", {{"a", "h24"}, {"b", "h26"}})}, {}), library);
        require(bench.circuit().set("lag", "target", 1.0));
        then("it is at its target at once, and the circuit says why", [&] {
            checkEqual(bench.component("lag").state("value"), 1.0);
            checkEqual(bench.circuit().warnings(), std::vector<std::string>{"/components/0: time constant 1 µs is below what this clock can step"});
        });
    });
}};

const Scenario theMemorySurvivesARebuiltModel{"What a capacitor holds survives a model rebuilt after an edit", {"circuit", "transient"}, [] {
    given("a charged RC, and the same circuit with a LED added elsewhere", [&] {
        auto description = probeSeries(10'000, part("c", "capacitor", {}, {{"capacitance", 100e-9}}));
        auto bench       = idleBench(description);
        require(bench.circuit().force("D2", 5.0));
        runFor(bench, 0.5e-3);
        const auto held    = capacitorVolts(bench);
        const auto carried = bench.circuit().memory();
        checkEqual(carried.at("c").at("type"), "capacitor");
        description["components"].push_back(part("led", "led", {{"anode", "h28"}, {"cathode", "h29"}}));
        when("the edited circuit replaces it and gets the memory back", [&] {
            bench.attach(description);
            checkEqual(capacitorVolts(bench), 0.0);
            bench.circuit().remember(carried);
            then("the capacitor holds what it held", [&] {
                checkEqual(capacitorVolts(bench), approx(held));
            });
        });
    });
}};

const Scenario anInductorHeldBySourcesStillBuildsItsCurrent{"An inductor held between two sources builds its current through its winding",
                                                            {"circuit", "transient"}, [] {
    given("10 mH with a 1 ohm winding, between the probe on D2 and the ground rail (tau = 10 ms)", [&] {
        auto bench = idleBench(board({part("l", "inductor", {{"a", "b20"}, {"b", "b22"}}, {{"inductance", 0.01}, {"resistance", 1.0}})},
                                     {wire("a6", "a20"), wire("a22", "B-22")}));
        require(bench.circuit().force("D2", 5.0));
        then("its current follows 5 / R (1 - exp(-t / tau)) within 2 %", [&] {
            runFor(bench, 0.01);
            checkEqual(bench.component("l").state("current"), approx(5.0 * (1.0 - std::exp(-1.0))).epsilon(0.02));
            runFor(bench, 0.2);
            checkEqual(bench.component("l").state("current"), approx(5.0).epsilon(1e-3));
        });
    });
}};

const Scenario seriesCapacitorsBehindAResistorChargeAsOne{"Two capacitors in series behind a resistor charge with their series capacitance",
                                                          {"circuit", "transient"}, [] {
    given("10 kohm from the probe on D2, then 200 nF and 200 nF in series to ground (tau = 10 kohm x 100 nF = 1 ms)", [&] {
        auto bench = idleBench(board({part("r", "resistor", {{"a", "a6"}, {"b", "a18"}}, {{"resistance", 10'000}}),
                                      part("c1", "capacitor", {{"a", "b18"}, {"b", "b20"}}, {{"capacitance", 200e-9}}),
                                      part("c2", "capacitor", {{"a", "c20"}, {"b", "c22"}}, {{"capacitance", 200e-9}})},
                                     {wire("a22", "B-22")}));
        require(bench.circuit().force("D2", 5.0));
        then("the chain follows 5 (1 - exp(-t / tau)) within 2 %, split in two", [&] {
            runFor(bench, 1e-3);
            const auto chain = capacitorVolts(bench, "c1") + capacitorVolts(bench, "c2");
            checkEqual(chain, approx(5.0 * (1.0 - std::exp(-1.0))).epsilon(0.02));
            checkEqual(capacitorVolts(bench, "c1"), approx(chain / 2).epsilon(1e-3));
        });
    });
}};

const Scenario anLcRingsDownToItsSteadyState{"An LC rings down to its steady state instead of stopping at a turning point", {"circuit", "transient"}, [] {
    given("10 mH (0.5 ohm winding) from the probe on D2 into 10 uF to ground", [&] {
        auto bench = idleBench(board({part("l", "inductor", {{"a", "b20"}, {"b", "b22"}}, {{"inductance", 0.01}, {"resistance", 0.5}}),
                                      part("c", "capacitor", {{"a", "c22"}, {"b", "c24"}}, {{"capacitance", 10e-6}})},
                                     {wire("a6", "a20"), wire("a24", "B-24")}));
        require(bench.circuit().force("D2", 5.0));
        then("the capacitor overshoots, then settles at 5 V with no current left, and the model rests", [&] {
            double highest = 0;
            for (int i = 0; i < 40; ++i) {
                runFor(bench, 0.1e-3);
                highest = std::max(highest, capacitorVolts(bench));
            }
            check(highest > 5.0);
            runFor(bench, 0.5);
            checkEqual(capacitorVolts(bench), approx(5.0).margin(1e-3));
            checkEqual(bench.component("l").state("current"), approx(0.0).margin(1e-5));
            const auto settled = bench.circuit().scheduledSteps();
            runFor(bench, 0.1);
            checkEqual(bench.circuit().scheduledSteps(), settled);
        });
    });
}};

const Scenario aVerySlowRcKeepsCharging{"A very slow RC keeps charging although each step barely moves it", {"circuit", "transient", "rest"}, [] {
    given("10 kohm and 1 F on the probe of D2 (tau = 10 000 s): 0.5 uV per step of 1 ms", [&] {
        auto bench = idleBench(probeSeries(10'000, part("c", "capacitor", {}, {{"capacitance", 1.0}})));
        require(bench.circuit().force("D2", 5.0));
        then("it does not rest far from its steady state", [&] {
            runFor(bench, 1.0);
            checkEqual(capacitorVolts(bench), approx(5.0 * (1.0 - std::exp(-1e-4))).epsilon(0.02));
            const auto before = bench.circuit().scheduledSteps();
            runFor(bench, 0.01);
            check(bench.circuit().scheduledSteps() > before);
        });
    });
}};

const Scenario slowSeriesCapacitorsKeepCharging{"Two slow capacitors in series keep charging although each step barely moves them", {"circuit", "transient", "rest"}, [] {
    given("10 kohm from the probe on D2, then 1 F and 1 F in series to ground (tau = 5 000 s)", [&] {
        auto bench = idleBench(board({part("r", "resistor", {{"a", "a6"}, {"b", "a18"}}, {{"resistance", 10'000}}),
                                      part("c1", "capacitor", {{"a", "b18"}, {"b", "b20"}}, {{"capacitance", 1.0}}),
                                      part("c2", "capacitor", {{"a", "c20"}, {"b", "c22"}}, {{"capacitance", 1.0}})},
                                     {wire("a22", "B-22")}));
        require(bench.circuit().force("D2", 5.0));
        then("they charge along the exponential and do not rest", [&] {
            runFor(bench, 1.0);
            checkEqual(capacitorVolts(bench, "c1") + capacitorVolts(bench, "c2"), approx(5.0 * (1.0 - std::exp(-1.0 / 5000))).epsilon(0.02));
            const auto before = bench.circuit().scheduledSteps();
            runFor(bench, 0.01);
            check(bench.circuit().scheduledSteps() > before);
        });
    });
}};
