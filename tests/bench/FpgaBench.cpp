// The speed of the FPGA engine (#328, docs/benchmarks/fpga-engine.json): designs of tests/data/fpga on a GW1NSR-4C
// clocked at 27 MHz, in millions of clock periods simulated per second of the host.
//
//   siliconforge_fpga_bench [--seconds 0.2] [--rounds 5]
//
// blink: a 4-bit counter, its LED and three of its bits on pins. blink-quiet: the same with no output on a pin but the
// LED. registers, alu, memories: the designs of the differential tests, their clock on the oscillator, their inputs
// left as the pins hold them.
#include <siliconforge/arch/fpga/Device.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <print>
#include <string>
#include <string_view>
#include <vector>

using namespace siliconforge;

namespace {
std::string dataFile(const std::string& name) {
    std::ifstream file{std::filesystem::path{SILICONFORGE_SOURCE_DIR} / "tests" / "data" / "fpga" / name, std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, {}};
}

struct Case {
    std::string name, netlist, constraints;
};

/// Millions of clock periods a second, the best of `rounds` runs of `seconds` simulated seconds.
double measure(const Case& test, double seconds, int rounds) {
    auto chip   = fpga::create("gw1nsr-4c");
    auto design = fpga::Design::parse(dataFile(test.netlist));
    auto placed = fpga::Constraints::parseCst(test.constraints);
    if (!chip || !design || !placed || !chip->configure(std::move(*design), *placed) || !chip->setOscillator("45", 27'000'000)) {
        std::println(stderr, "{}: cannot be set up", test.name);
        std::exit(1);
    }
    const auto budget = static_cast<Cycles>(seconds * static_cast<double>(chip->clockHz()));
    double     best   = 0;
    for (int round = 0; round < rounds; ++round) {
        const auto start = std::chrono::steady_clock::now();
        chip->run(budget);
        const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        best               = std::max(best, static_cast<double>(budget) / 2 / elapsed / 1e6);
    }
    if (!chip->settled()) {
        std::println(stderr, "{}: the design did not settle", test.name);
        std::exit(1);
    }
    return best;
}
}  // namespace

/// The same clock on the design alone, without the chip: its input driven and settled at each edge. What the chip adds
/// (its pins, its oscillator, the events of the circuit) is the difference with measure().
double measureDesign(const std::string& netlist, double seconds, int rounds) {
    auto design = fpga::Design::parse(dataFile(netlist));
    if (!design) {
        std::println(stderr, "{}: cannot be built", netlist);
        std::exit(1);
    }
    const auto clock = design->input(*design->findPort("clk"), 0);
    if (const auto button = design->findPort("button"))
        design->set(*button, 1);
    (void)design->settle();
    const auto periods = static_cast<std::size_t>(seconds * 27e6);
    double     best    = 0;
    for (int round = 0; round < rounds; ++round) {
        const auto start = std::chrono::steady_clock::now();
        for (std::size_t period = 0; period < periods; ++period) {
            if (design->drive(clock, true))
                (void)design->settle();
            if (design->drive(clock, false))
                (void)design->settle();
        }
        const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        best               = std::max(best, static_cast<double>(periods) / elapsed / 1e6);
    }
    return best;
}

int main(int argc, char** argv) {
    double seconds = 0.2;
    int    rounds  = 5;
    for (int index = 1; index + 1 < argc; index += 2) {
        const std::string_view option{argv[index]};
        if (option == "--seconds")
            seconds = std::atof(argv[index + 1]);
        else if (option == "--rounds")
            rounds = std::atoi(argv[index + 1]);
    }
    const std::vector<Case> cases{
        {"blink", "blink.json", "IO_LOC \"clk\" 45; IO_LOC \"button\" 15; IO_PORT \"button\" PULL_MODE=UP; IO_LOC \"led\" 10; IO_LOC \"count[0]\" 13; IO_LOC \"count[1]\" 14; IO_LOC \"count[2]\" 16;"},
        {"blink-quiet", "blink.json", "IO_LOC \"clk\" 45; IO_LOC \"button\" 15; IO_PORT \"button\" PULL_MODE=UP; IO_LOC \"led\" 10;"},
        {"registers", "registers.json", "IO_LOC \"clk\" 45; IO_LOC \"rst_n\" 15; IO_PORT \"rst_n\" PULL_MODE=UP; IO_LOC \"en\" 14; IO_PORT \"en\" PULL_MODE=UP; IO_LOC \"state[0]\" 10;"},
        {"alu", "alu.json", "IO_LOC \"clk\" 45; IO_LOC \"rst_n\" 15; IO_PORT \"rst_n\" PULL_MODE=UP; IO_LOC \"en\" 14; IO_PORT \"en\" PULL_MODE=UP; IO_LOC \"flag\" 10;"},
        {"alu-gates", "alu.gates.json", "IO_LOC \"clk\" 45; IO_LOC \"rst_n\" 15; IO_PORT \"rst_n\" PULL_MODE=UP; IO_LOC \"en\" 14; IO_PORT \"en\" PULL_MODE=UP; IO_LOC \"flag\" 10;"},
        {"memories", "memories.json", "IO_LOC \"clk\" 45; IO_LOC \"we\" 15; IO_PORT \"we\" PULL_MODE=UP; IO_LOC \"re\" 14; IO_PORT \"re\" PULL_MODE=UP; IO_LOC \"read_first[0]\" 10;"},
    };
    std::print("{{");
    for (std::size_t index = 0; index < cases.size(); ++index)
        std::print("{}\"{}\": {:.1f}", index ? ", " : "", cases[index].name, measure(cases[index], seconds, rounds));
    // The chip alone: a clock on a pin no design uses. And the design alone, without the chip.
    std::print(", \"chip-alone\": {:.1f}", measure({"chip-alone", "blink.json", "IO_LOC \"led\" 10;"}, seconds, rounds));
    std::print(", \"design-alone\": {:.1f}", measureDesign("blink.json", seconds, rounds));
    std::println("}}");
}
