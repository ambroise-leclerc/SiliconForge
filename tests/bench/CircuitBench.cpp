// Speed of the electrical model (#136, docs/benchmarks/circuit-transient.json): an ATmega328P runs a firmware in a circuit
// for a few simulated seconds, and the emulated MHz are measured. The cases run interleaved, so that a slower moment of
// the machine is shared between them.
//
//   siliconforge_circuit_bench [--seconds <s>] [--rounds <n>] [--firmware <demo.hex>] [--require-realtime <case>]
//
// With --require-realtime, the exit status is 1 when the median of that case is below the 16 MHz of the clock.
//
// - demo: circuits/arduino-demo.json and the demonstration firmware (no element with memory);
// - seven-segment: circuits/seven-segment.json with its counter firmware (#137: the budget of the non-linear model);
// - decoupling: the same with 100 nF between the supply columns;
// - pwm: a Timer0 PWM at 490 Hz (50 %) on D6 through 10 kohm to A0; the firmware only loops, so that the time measured
//   is the emulation of the PWM and of the circuit;
// - rc-pwm: the same with 2.04 uF from A0 to ground (ten periods): the transient model never rests.
//
// "diagnose_us" is the time of one Circuit::diagnose() on the circuit of the case as it then is, and
// "diagnostics_percent" what that costs a connected page: one call at each frame, at most one every 33 ms
// (apps/siliconforge/WebBridge.hpp), during which the emulation waits (#128, target below 2 %).
//
// - faulty: the demonstration with a LED without its resistor and a loose input (two diagnostics and their corrections).
//
// A case whose components the binary does not know (a build from before #136) is reported as unsupported.

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/core/loader/ProgramImage.hpp>
#include <siliconforge/mcu/Registry.hpp>
#include <siliconforge/testing/Bench.hpp>

#include "../support/AvrAssembler.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <print>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace siliconforge;
using Json  = nlohmann::json;
using Clock = std::chrono::steady_clock;

struct Case {
    std::string  name;
    Json         circuit;
    ProgramImage firmware;
};

Json part(std::string id, std::string type, Json at, Json properties = Json::object()) {
    return {{"id", std::move(id)}, {"type", std::move(type)}, {"at", std::move(at)}, {"properties", std::move(properties)}};
}

Json pwmFilter(bool capacitor) {
    const double period  = 510.0 * 64.0 / 16e6;
    Json         circuit = {{"formatVersion", 1},
                            {"name", "RC on a PWM"},
                            {"board", {{"type", "breadboard"}, {"columns", 30}}},
                            {"chip", {{"mcu", "atmega328p"}, {"column", 3}}},
                            {"components", Json::array({part("r", "resistor", {{"a", "a14"}, {"b", "a24"}}, {{"resistance", 10'000}})})},
                            {"wires", {{{"from", "a26"}, {"to", "B-26"}, {"color", "black"}}, {{"from", "c24"}, {"to", "g8"}, {"color", "yellow"}}}}};
    if (capacitor)
        circuit["components"].push_back(part("c", "capacitor", {{"a", "b24"}, {"b", "b26"}}, {{"capacitance", 10.0 * period / 10'000}}));
    return circuit;
}

/// Timer0 phase-correct PWM on D6 at 490 Hz, 50 %, then an endless loop.
ProgramImage pwmFirmware() {
    test::AvrAssembler program;
    program.ldi(16, 0x40).out(0x0A, 16).ldi(16, 128).out(0x27, 16).ldi(16, 0x81).out(0x24, 16).ldi(16, 0x03).out(0x25, 16).rjmp(-1);
    return program.image();
}

struct Measure {
    double        mhz{0};
    std::uint64_t steps{0};  ///< Steps of the elements with memory scheduled during the measure.
    double        diagnoseMicros{0};  ///< One Circuit::diagnose().
    std::size_t   diagnostics{0};     ///< What it found.
};

/// The steps scheduled by a model, 0 for a model that has none (a build from before #136).
template <typename Model>
std::uint64_t stepsOf(Model& model) {
    if constexpr (requires { model.scheduledSteps(); })
        return model.scheduledSteps();
    else
        return 0;
}

std::optional<Measure> run(const Case& benchCase, double seconds) {
    if (!circuit::Circuit::create(benchCase.circuit))
        return std::nullopt;
    testing::Bench bench{mcu::create("atmega328p")};
    bench.attach(benchCase.circuit);
    bench.load(benchCase.firmware);
    bench.runFor(std::chrono::milliseconds{200});  // Settled: what is measured is the steady state.
    const auto cycles = static_cast<Cycles>(seconds * static_cast<double>(bench.mcu().clockHz()));
    const auto before = stepsOf(bench.circuit());
    const auto start  = Clock::now();
    bench.mcu().run(cycles);
    const auto elapsed = std::chrono::duration<double>(Clock::now() - start).count();
    Measure measure{static_cast<double>(cycles) / elapsed / 1e6, stepsOf(bench.circuit()) - before};
    constexpr int calls    = 100;
    const auto    diagnose = Clock::now();
    for (int call = 0; call < calls; ++call)
        measure.diagnostics = bench.circuit().diagnose().size();
    measure.diagnoseMicros = std::chrono::duration<double, std::micro>(Clock::now() - diagnose).count() / calls;
    return measure;
}

double median(std::vector<double> values) {
    std::ranges::sort(values);
    const auto middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2;
}
}  // namespace

int main(int argc, char** argv) {
    double                seconds  = 2.0;
    int                   rounds   = 5;
    std::filesystem::path firmware = SILICONFORGE_FIRMWARE_DIR "/demo.hex";
    std::string           realtime;
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string_view option = argv[i];
        if (option == "--seconds")
            seconds = std::atof(argv[i + 1]);
        else if (option == "--rounds")
            rounds = std::atoi(argv[i + 1]);
        else if (option == "--firmware")
            firmware = argv[i + 1];
        else if (option == "--require-realtime")
            realtime = argv[i + 1];
    }
    const auto demo = loadProgram(firmware);
    if (!demo) {
        std::println(stderr, "{}: {}", firmware.string(), demo.error().message);
        return 1;
    }
    auto decoupled = circuit::builtinDescription("arduino-demo");
    decoupled["components"].push_back(part("c-decoupling", "capacitor", {{"a", "c12"}, {"b", "c13"}}, {{"capacitance", 100e-9}}));
    const auto counter = loadProgram(std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "counter.hex");  // the example of circuits/seven-segment.json
    if (!counter) {
        std::println(stderr, "counter.hex: {}", counter.error().message);
        return 1;
    }
    // The demonstration circuit with two things to say, each with a correction to try on the circuit: the LED of D13
    // wired without its resistor, and a push-button on a pin that nothing drives.
    auto faulty = circuit::apply(circuit::builtinDescription("arduino-demo"),
                                 Json::parse(R"({"op":"batch","operations":[{"op":"remove","ids":["r-d13"]},{"op":"addWire","from":"j15","to":"j22"},
                                                 {"op":"add","type":"push-button","id":"loose","at":{"a":"h27","b":"h29"}},{"op":"addWire","from":"j27","to":"j10"}]})"));
    if (!faulty) {
        std::println(stderr, "faulty: {} {}", faulty.error().error.path, faulty.error().error.message);
        return 1;
    }
    const std::vector<Case> cases{{"demo", circuit::builtinDescription("arduino-demo"), *demo}, {"decoupling", decoupled, *demo},
                                  {"seven-segment", circuit::builtinDescription("seven-segment"), *counter},
                                  {"pwm", pwmFilter(false), pwmFirmware()},        {"rc-pwm", pwmFilter(true), pwmFirmware()},
                                  {"faulty", faulty->circuit, *demo}};

    std::map<std::string, std::vector<double>> mhz;
    std::map<std::string, std::uint64_t>       steps;
    std::map<std::string, std::vector<double>> micros;
    std::map<std::string, std::size_t>         found;
    std::vector<std::string>                   order;
    for (int round = 0; round < rounds; ++round)
        for (std::size_t k = 0; k < cases.size(); ++k) {
            const auto& benchCase = cases[round % 2 ? cases.size() - 1 - k : k];  // ABC CBA ABC...
            order.push_back(benchCase.name);
            if (const auto measure = run(benchCase, seconds)) {
                mhz[benchCase.name].push_back(measure->mhz);
                steps[benchCase.name] = measure->steps;
                micros[benchCase.name].push_back(measure->diagnoseMicros);
                found[benchCase.name] = measure->diagnostics;
            }
        }
    Json result = {{"seconds", seconds}, {"rounds", rounds}, {"order", order}, {"MHz", Json::object()}, {"median_MHz", Json::object()}};
    for (const auto& benchCase : cases) {
        if (!mhz.contains(benchCase.name)) {
            result["MHz"][benchCase.name] = "unsupported";
            continue;
        }
        result["MHz"][benchCase.name]        = mhz[benchCase.name];
        result["median_MHz"][benchCase.name] = median(mhz[benchCase.name]);
        result["realtime"][benchCase.name]   = median(mhz[benchCase.name]) / 16.0;
        result["scheduledSteps"][benchCase.name] = steps[benchCase.name];
        result["diagnostics"][benchCase.name]    = found[benchCase.name];
        result["diagnose_us"][benchCase.name]    = median(micros[benchCase.name]);
        result["diagnostics_percent"][benchCase.name] = median(micros[benchCase.name]) / 33'000.0 * 100.0;
    }
    std::println("{}", result.dump(2));
    if (!realtime.empty() && (!mhz.contains(realtime) || median(mhz[realtime]) < 16.0)) {
        std::println(stderr, "{} does not keep real time", realtime);
        return 1;
    }
}
