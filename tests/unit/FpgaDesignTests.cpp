// A netlist made runnable (ADR 0014, #325). The engine is checked against a reference: each design of tests/data/fpga
// was simulated by Icarus Verilog from its source, and the engine, given the netlist Yosys made of the same source and
// the same inputs, must read the same outputs after each change (tests/data/fpga/README.md).

#include <siliconforge/arch/fpga/Design.hpp>

#include <webfront/testing/Bdd.hpp>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

using namespace webfront::bdd;

using namespace siliconforge;
using fpga::Design;

namespace {
std::string dataFile(const std::string& name) {
    std::ifstream file{std::filesystem::path{SILICONFORGE_SOURCE_DIR} / "tests" / "data" / "fpga" / name, std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, {}};
}

std::vector<std::string> words(const std::string& line) {
    std::istringstream       stream{line};
    std::vector<std::string> result;
    for (std::string word; stream >> word;)
        result.push_back(word);
    return result;
}

Design designOf(const std::string& netlist) {
    auto built = Design::parse(dataFile(netlist));
    const auto note = info(built ? std::string{} : built.error().path + ": " + built.error().message);
    require(built);
    return std::move(*built);
}

/// Replays the trace of a design on one of its netlists. Returns the number of bits compared; a bit the reference gives
/// as undefined is not compared.
std::size_t replay(const std::string& netlist, const std::string& trace) {
    auto               design = designOf(netlist);
    std::istringstream lines{dataFile(trace)};
    std::string        line;
    std::optional<std::size_t> clock;
    std::vector<std::size_t>   inputs, outputs;
    const auto                 declared = [&](const std::string& word) {
        const auto port = design.findPort(word.substr(0, word.find(':')));
        require(port);
        checkEqual(design.ports()[*port].width, static_cast<u32>(std::stoul(word.substr(word.find(':') + 1))));
        return *port;
    };
    std::size_t compared = 0, step = 0, wrong = 0;
    std::string first;  // The first differences say where to look; the count says how far it goes
    while (std::getline(lines, line)) {
        const auto parts = words(line);
        if (parts.empty())
            continue;
        if (parts[0] == "clock") {
            if (parts.at(1) != "-")
                clock = design.findPort(parts[1]);
        } else if (parts[0] == "inputs") {
            for (std::size_t index = 1; index < parts.size(); ++index)
                inputs.push_back(declared(parts[index]));
        } else if (parts[0] == "outputs") {
            for (std::size_t index = 1; index < parts.size(); ++index)
                outputs.push_back(declared(parts[index]));
        } else if (parts[0] == ">") {
            ++step;
            require(parts.size() == inputs.size() + 1);
            for (std::size_t index = 0; index < inputs.size(); ++index) {
                const auto& bits = parts[index + 1];
                for (std::size_t bit = 0; bit < bits.size(); ++bit)
                    design.drive(inputs[index], static_cast<u32>(bit), bits[bits.size() - 1 - bit] == '1');
            }
        } else {
            // "A" after the inputs, "R" after the rising edge of the clock, "F" after its falling edge.
            if (parts[0] != "A") {
                require(clock.has_value());
                design.drive(*clock, 0, parts[0] == "R");
            }
            require(design.settle());
            require(parts.size() == outputs.size() + 1);
            for (std::size_t index = 0; index < outputs.size(); ++index) {
                const auto& bits = parts[index + 1];
                for (std::size_t bit = 0; bit < bits.size(); ++bit) {
                    const auto expected = bits[bits.size() - 1 - bit];
                    if (expected != '0' && expected != '1')
                        continue;
                    ++compared;
                    if (design.level(outputs[index], static_cast<u32>(bit)) == (expected == '1'))
                        continue;
                    if (++wrong <= 5)
                        first += netlist + ", step " + std::to_string(step) + " " + parts[0] + ": " + design.ports()[outputs[index]].name + "[" + std::to_string(bit) +
                                 "] reads " + (expected == '1' ? "0" : "1") + "; ";
                }
            }
        }
    }
    const auto note = info(first);
    checkEqual(wrong, std::size_t{0});
    return compared;
}

/// A netlist of one module "top", from its ports, cells and netnames as JSON members.
std::string netlist(const std::string& ports, const std::string& cells, const std::string& netnames = "") {
    return R"({"modules": {"top": {"ports": {)" + ports + R"(}, "cells": {)" + cells + R"(}, "netnames": {)" + netnames + "}}}}";
}

DescriptionError refusal(const std::string& text) {
    const auto built = Design::parse(text);
    require(!built);
    return built.error();
}
}  // namespace

/// A design shipped with the application (designs/<name>/<file>), built.
Design shipped(const std::string& file) {
    std::ifstream     stream{std::filesystem::path{SILICONFORGE_SOURCE_DIR} / "designs" / file, std::ios::binary};
    const std::string text{std::istreambuf_iterator<char>{stream}, {}};
    auto              built = Design::parse(text);
    const auto        note  = info(built ? std::string{} : file + built.error().path + ": " + built.error().message);
    require(built);
    return std::move(*built);
}

const Scenario aDesignWrittenInVhdlRunsAsItsVerilogTwin{"A design written in VHDL and synthesized by GHDL runs as its Verilog twin", {"fpga", "design", "vhdl"}, [] {
    // designs/blink-vhdl/blink.vhd says what designs/blink/blink.v says; its netlist was made by GHDL, which wrote it as
    // Verilog, then Yosys (GHDL 6.1.0 for Windows), the other by Yosys alone.
    auto verilog = shipped("blink/blink.json"), vhdl = shipped("blink-vhdl/blink.json");
    checkEqual(vhdl.name(), std::string_view{"blink"});
    require(vhdl.ports().size() == verilog.ports().size());
    for (const char* port : {"clk", "key", "led"}) {
        require(vhdl.findPort(port) && verilog.findPort(port));
        check(vhdl.ports()[*vhdl.findPort(port)].direction == verilog.ports()[*verilog.findPort(port)].direction);
        checkEqual(vhdl.ports()[*vhdl.findPort(port)].width, u32{1});
    }
    // The same registers, and the counter by its name: what the Design signals device lists.
    checkEqual(vhdl.statistics().registers, verilog.statistics().registers);
    checkEqual(vhdl.statistics().cells, verilog.statistics().cells);
    require(vhdl.findSignal("counter") && verilog.findSignal("counter"));
    checkEqual(vhdl.signals()[*vhdl.findSignal("counter")].width, u32{24});

    struct Side {
        Design&     design;
        std::size_t clk, key, led, counter;
    };
    Side sides[] = {{verilog, *verilog.findPort("clk"), *verilog.findPort("key"), *verilog.findPort("led"), *verilog.findSignal("counter")},
                    {vhdl, *vhdl.findPort("clk"), *vhdl.findPort("key"), *vhdl.findPort("led"), *vhdl.findSignal("counter")}};
    const auto edge = [&](bool key) {
        for (auto& side : sides) {
            side.design.drive(side.key, 0, key);
            side.design.drive(side.clk, 0, true);
            require(side.design.settle());
            side.design.drive(side.clk, 0, false);
            require(side.design.settle());
        }
    };
    for (auto& side : sides) {
        side.design.drive(side.key, 0, true);
        require(side.design.settle());
    }
    // Edge after edge, the two count alike; the key held holds both at zero.
    std::size_t differences = 0;
    for (int edges = 0; edges < 5000; ++edges) {
        edge(edges < 3000 || edges >= 3010);
        differences += sides[0].design.signalValue(sides[0].counter) != sides[1].design.signalValue(sides[1].counter) ? 1U : 0U;
        differences += sides[0].design.level(sides[0].led, 0) != sides[1].design.level(sides[1].led, 0) ? 1U : 0U;
    }
    checkEqual(differences, std::size_t{0});
    checkEqual(sides[1].design.signalValue(sides[1].counter), u64{5000 - 3010});
    // That the LED is the top bit of the counter is seen on the board: the example blinks in UI-FpgaProject.
}};

const Scenario aVhdlDesignAgreesWithTheReferenceOfItsTwin{"A design written in VHDL, through GHDL, behaves as the reference simulator says of its Verilog twin",
                                                          {"fpga", "design", "vhdl"},
                                                          [] {
    // vhdl_twin.vhd and vhdl_twin.v say the same thing: a memory written and read at the clock, a table, an entity
    // instantiated twice with a generic, a state machine reset without a clock, a signed comparison. Icarus Verilog
    // gave the trace from the Verilog; the netlist Yosys made of it replays it, and so do the two made of the VHDL: by
    // way of the Verilog GHDL writes (what a started design does), and by its Yosys plugin.
    check(replay("vhdl_twin.json", "vhdl_twin.trace") > 30000);
    check(replay("vhdl_twin.ghdl.json", "vhdl_twin.trace") > 30000);
    check(replay("vhdl_twin.plugin.json", "vhdl_twin.trace") > 30000);
    const auto viaGhdl = designOf("vhdl_twin.ghdl.json"), viaPlugin = designOf("vhdl_twin.plugin.json"), viaYosys = designOf("vhdl_twin.json");
    checkEqual(viaGhdl.name(), std::string_view{"vhdl_twin"});
    // The same memories, whatever wrote the netlist: the one that is written, of 16 words of 8 bits, and the table.
    for (const auto* design : {&viaGhdl, &viaPlugin, &viaYosys}) {
        const auto note = info(std::format("{} memories, {} memory bits, {} register bits", design->memories().size(), design->statistics().memoryBits,
                                           design->statistics().registers));
        checkEqual(design->memories().size(), std::size_t{2});
        check(std::ranges::any_of(design->memories(), [](const Design::Memory& memory) { return memory.size == 16 && memory.width == 8; }));
        // The table has eight words; the synthesis keeps six of their bits, the two others being the same in all.
        check(std::ranges::any_of(design->memories(), [](const Design::Memory& memory) { return memory.size == 8 && memory.width == 6; }));
    }
    checkEqual(viaGhdl.statistics().memoryBits, viaYosys.statistics().memoryBits);
    checkEqual(viaGhdl.statistics().registers, viaYosys.statistics().registers);
    // The instances of an entity keep their names, and their signals their path: what Design signals lists.
    check(viaGhdl.findSignal("first.count").has_value() && viaGhdl.findSignal("second.count").has_value());
    // In the netlist of Yosys the two instances are of modules it derived from one that has a parameter, and named
    // with a '$' as its own cells are ("$paramod\\stage\\STEP=..."): they are instantiated all the same.
    check(viaYosys.findSignal("first.count").has_value() && viaYosys.findSignal("second.count").has_value());
}};

const Scenario theOperatorsAgreeWithTheReference{"The operators of Verilog compute what the reference simulator computes", {"fpga", "design"}, [] {
    // 55 outputs, 200 draws of the inputs: arithmetic and comparisons of both signs, shifts, reductions, selections.
    check(replay("comb_ops.json", "comb_ops.trace") > 50000);
}};

const Scenario theRegistersAgreeWithTheReference{"The registers behave as the reference simulator says", {"fpga", "design"}, [] {
    // Enables, resets of both kinds, both edges, a ripple counter clocked by its own bits, a latch, a state machine.
    check(replay("registers.json", "registers.trace") > 50000);
    // Two ways to settle an edge, both replayed against the reference: in rounds when a register clocks another or is
    // reset without a clock (this design), in one pass when every clock is an input (the blinker, the memories).
    check(!designOf("registers.json").statistics().inputClocks);
    check(!designOf("alu.json").statistics().inputClocks);  // A reset without a clock
    check(designOf("blink.json").statistics().inputClocks);
    check(designOf("memories.json").statistics().inputClocks);
    check(designOf("wide.json").statistics().inputClocks);
}};

const Scenario valuesWiderThanAWord{"Values wider than a machine word are computed by pieces", {"fpga", "design"}, [] {
    check(replay("wide.json", "wide.trace") > 50000);
}};

const Scenario theMemoriesAgreeWithTheReference{"The memories behave as the reference simulator says", {"fpga", "design", "memory"}, [] {
    // Read at the clock or at once, written by one port or two, by bytes, a table, addresses that start at 4.
    check(replay("memories.json", "memories.trace") > 50000);
    auto design = designOf("memories.json");
    checkEqual(design.memories().size(), std::size_t{8});
    const auto rom = std::ranges::find(design.memories(), std::string{"rom"}, &Design::Memory::name);
    require(rom != design.memories().end());
    checkEqual(rom->width, u32{8});
    checkEqual(rom->size, u32{16});
    const auto romIndex = static_cast<std::size_t>(rom - design.memories().begin());
    checkEqual(design.memoryWord(romIndex, 2), u64{2 * 17 + 3});  // What the source gave it
    checkEqual(design.memoryWord(romIndex, 16), u64{3});          // Addresses are four bits wide: 16 is 0
    const auto shifted = std::ranges::find(design.memories(), std::string{"ram6"}, &Design::Memory::name);
    require(shifted != design.memories().end());
    checkEqual(shifted->offset, u64{4});
    const auto shiftedIndex = static_cast<std::size_t>(shifted - design.memories().begin());
    checkEqual(design.memoryWord(shiftedIndex, 4), u64{4 + 0x20});
    checkEqual(design.memoryWord(shiftedIndex, 3), u64{0});  // Below its first address
    checkEqual(design.statistics().memoryBits, std::size_t{16 * 8 * 5 + 8 * 16 + 8 * 8 + 8 * 8});
    // Declared [-4:3]: its first address reads -4 on four bits.
    const auto crossing = std::ranges::find(design.memories(), std::string{"ram7"}, &Design::Memory::name);
    require(crossing != design.memories().end());
    checkEqual(crossing->offset, u64{12});
    const auto crossingIndex = static_cast<std::size_t>(crossing - design.memories().begin());
    checkEqual(design.memoryWord(crossingIndex, 12), u64{0x40 - 4});
    checkEqual(design.memoryWord(crossingIndex, 3), u64{0x40 + 3});
    checkEqual(design.memoryWord(crossingIndex, 4), u64{0});  // Above its last address

    section("a reset gives a memory its initial content back", [&] {
        const auto clk = *design.findPort("clk"), we = *design.findPort("we"), waddr = *design.findPort("waddr"), wdata = *design.findPort("wdata");
        const auto ram1 = static_cast<std::size_t>(std::ranges::find(design.memories(), std::string{"ram1"}, &Design::Memory::name) - design.memories().begin());
        require(design.settle());
        design.set(we, 1);
        design.set(waddr, 5);
        design.set(wdata, 0xEE);
        design.drive(clk, 0, true);
        require(design.settle());
        checkEqual(design.memoryWord(ram1, 5), u64{0xEE});
        design.reset();
        checkEqual(design.memoryWord(ram1, 5), u64{5 * 3 + 1});
    });
}};

const Scenario oneSourceThreeNetlists{"One source mapped three ways gives one behaviour", {"fpga", "design"}, [] {
    const auto word = replay("alu.json", "alu.trace");
    check(word > 10000);
    section("mapped to the gates of Yosys", [&] { checkEqual(replay("alu.gates.json", "alu.trace"), word); });
    section("mapped to lookup tables", [&] { checkEqual(replay("alu.lut.json", "alu.trace"), word); });
}};

const Scenario aHierarchyIsInstantiated{"A hierarchy is instantiated: each instance has its own nets, named by its path", {"fpga", "design"}, [] {
    check(replay("hierarchy.json", "hierarchy.trace") > 300);
    auto design = designOf("hierarchy.json");
    checkEqual(design.name(), std::string_view{"hierarchy"});
    // Three instances of one module: each has its `sum`.
    const auto low = design.findSignal("low.sum"), high = design.findSignal("high.sum"), carry = design.findSignal("carry.sum");
    require(low && high && carry);
    check(!design.findSignal("sum"));
    const auto a = *design.findPort("a"), b = *design.findPort("b");
    design.set(a, 0b01);
    design.set(b, 0b10);
    require(design.settle());
    check(design.signalLevel(*low, 0));
    check(design.signalLevel(*high, 0));
    checkEqual(design.value(*design.findPort("y")), u64{0b011});
    // An output that is an input under another name, and one tied to a constant.
    const auto through = *design.findPort("through"), passed = *design.findPort("passed");
    design.drive(through, 0, true);
    require(design.settle());
    check(design.level(passed, 0));
    check(design.level(*design.findPort("tied"), 0));
    // Driving that output does not drive the input it is.
    design.drive(passed, 0, false);
    design.set(passed, 0);
    require(design.settle());
    check(design.level(through, 0));
    checkEqual(design.statistics().cells, std::size_t{7});  // Three half adders of two cells, and the OR of the top
}};

const Scenario aDesignStartsAndRestarts{"A design starts with the values of its source, and restarts with them", {"fpga", "design"}, [] {
    check(replay("blink.json", "blink.trace") > 200);
    auto       design = designOf("blink.json");
    const auto clk = *design.findPort("clk"), button = *design.findPort("button"), count = *design.findPort("count"), led = *design.findPort("led");
    checkEqual(design.statistics().registers, std::size_t{4});
    checkEqual(design.statistics().latches, std::size_t{0});
    checkEqual(design.statistics().undrivenBits, std::size_t{0});
    const auto tick = [&] {
        design.drive(clk, 0, true);
        require(design.settle());
        design.drive(clk, 0, false);
        require(design.settle());
    };
    design.drive(button, 0, true);
    require(design.settle());  // Power-on, the clock low
    for (int index = 0; index < 9; ++index)
        tick();
    checkEqual(design.value(count), u64{9});
    check(design.level(led, 0));  // The top bit of the counter
    checkEqual(design.signalValue(*design.findSignal("counter")), u64{9});

    section("driving an output changes nothing", [&] {
        design.drive(count, 0, false);
        require(design.settle());
        checkEqual(design.value(count), u64{9});
    });

    section("a watched port reports its changes, once", [&] {
        design.watch(led);
        check(!design.takeChange());
        tick();  // 10: the LED stays on
        check(!design.takeChange());
        for (int index = 0; index < 6; ++index)
            tick();  // 16 wraps to 0: the LED goes off
        check(design.takeChange());
        check(!design.takeChange());
        check(!design.level(led, 0));
    });

    section("a clock that is high at power-on clocks nothing", [&] {
        design.reset();
        check(!design.level(button, 0));  // The inputs read 0 again
        design.drive(button, 0, true);
        design.drive(clk, 0, true);  // The board holds the clock high when the design starts
        require(design.settle());
        checkEqual(design.value(count), u64{0});  // A level is no edge
        design.drive(clk, 0, false);
        require(design.settle());
        design.drive(clk, 0, true);
        require(design.settle());
        checkEqual(design.value(count), u64{1});
    });

    section("a watched port that restarts with another level has changed", [&] {
        design.watch(led);
        check(!design.takeChange());
        design.reset();
        require(design.settle());
        check(design.takeChange());  // It was on
        check(!design.level(led, 0));
    });
}};

const Scenario anEdgeNothingFollows{"An input found once knows the edges nothing follows", {"fpga", "design"}, [] {
    auto       design = designOf("blink.json");
    const auto clk = *design.findPort("clk"), button = *design.findPort("button"), count = *design.findPort("count");
    const auto clock = design.input(clk, 0), held = design.input(button, 0);
    check(static_cast<bool>(clock));
    check(!clock.quietRise);  // The counter is clocked on it
    check(clock.quietFall);   // And nothing is on the other edge
    check(!static_cast<bool>(design.input(count, 0)));  // An output is not driven
    check(!static_cast<bool>(design.input(clk, 1)));    // Nor a bit the port does not have
    check(!design.drive(design.input(count, 0), true));

    check(design.drive(held, true));  // The first settle is due
    require(design.settle());
    for (int edge = 1; edge <= 5; ++edge) {
        check(design.drive(clock, true));    // Something to settle
        check(!design.drive(clock, true));   // The same level again: nothing
        require(design.settle());
        checkEqual(design.value(count), static_cast<u64>(edge));
        check(!design.drive(clock, false));  // Nothing follows: no settle, and the next rising edge is still one
        check(!design.level(clk, 0));
    }

    section("a clock that clocks on both edges has none to skip", [&] {
        auto both = designOf("registers.json");
        const auto input = both.input(*both.findPort("clk"), 0);
        check(!input.quietRise);
        check(!input.quietFall);
    });

    section("an input a cell reads, or that a watched output is, is followed on both edges", [&] {
        auto hierarchy = designOf("hierarchy.json");
        check(!hierarchy.input(*hierarchy.findPort("a"), 0).quietRise);  // Read by an adder
        const auto through = *hierarchy.findPort("through");
        check(hierarchy.input(through, 0).quietRise);  // Only an output under another name: nothing to compute
        hierarchy.watch(*hierarchy.findPort("passed"));
        check(!hierarchy.input(through, 0).quietRise);  // Now someone looks at it
        check(!hierarchy.input(through, 0).quietFall);
    });

    section("a signal that resets registers without a clock is followed", [&] {
        auto registers = designOf("registers.json");
        const auto reset = registers.input(*registers.findPort("rst_n"), 0);
        check(!reset.quietRise);
        check(!reset.quietFall);
    });
}};

const Scenario onlyWhatChangedIsTakenAtAnEdge{"A register whose inputs did not change is left alone, and none that has something to take is", {"fpga", "design"}, [] {
    const auto built = [](const std::string& ports, const std::string& cells) {
        auto       design = Design::parse(netlist(ports, cells));
        const auto note   = info(design ? std::string{} : design.error().path + ": " + design.error().message);
        require(design);
        return std::move(*design);
    };
    const auto edge = [](Design& design, Design::Input clock) {
        if (design.drive(clock, true))
            require(design.settle());
        if (design.drive(clock, false))
            require(design.settle());
    };
    then("a bit only a register reads changes between two edges, and is taken at the next one", [&] {
        // Driven through its handle, a bit no cell follows asks for no settle(): the register still has to know.
        auto design = built(R"("clk": {"direction": "input", "bits": [2]}, "d": {"direction": "input", "bits": [3]}, "q": {"direction": "output", "bits": [4]})",
                            R"("r": {"type": "$dff", "parameters": {"CLK_POLARITY": 1, "WIDTH": 1}, "connections": {"CLK": [2], "D": [3], "Q": [4]}})");
        require(design.settle());
        const auto clock = design.input(*design.findPort("clk"), 0), data = design.input(*design.findPort("d"), 0);
        const auto q     = *design.findPort("q");
        edge(design, clock);
        edge(design, clock);
        check(!design.level(q, 0));
        check(!design.drive(data, true));  // Nothing follows it before the clock
        check(!design.level(q, 0));
        edge(design, clock);
        check(design.level(q, 0));
        edge(design, clock);
        check(design.level(q, 0));
        (void)design.drive(data, false);
        edge(design, clock);
        check(!design.level(q, 0));
    });
    then("a register reset without the clock takes its data again once the reset is over, though it did not change", [&] {
        auto design = built(R"("clk": {"direction": "input", "bits": [2]}, "rst": {"direction": "input", "bits": [5]}, "d": {"direction": "input", "bits": [3]},
                               "q": {"direction": "output", "bits": [4]})",
                            R"("r": {"type": "$adff", "parameters": {"CLK_POLARITY": 1, "ARST_POLARITY": 1, "ARST_VALUE": "0", "WIDTH": 1},
                               "connections": {"CLK": [2], "ARST": [5], "D": [3], "Q": [4]}})");
        require(design.settle());
        const auto clock = design.input(*design.findPort("clk"), 0);
        const auto rst = *design.findPort("rst"), q = *design.findPort("q");
        design.set(*design.findPort("d"), 1);
        edge(design, clock);
        edge(design, clock);
        check(design.level(q, 0));
        design.set(rst, 1);
        require(design.settle());
        check(!design.level(q, 0));  // At once
        design.set(rst, 0);
        require(design.settle());
        check(!design.level(q, 0));
        edge(design, clock);
        check(design.level(q, 0));
    });
    then("of two ports that write one word, the later one has the last word even when only the other changed", [&] {
        // Port 0 writes the data a, port 1 the data b, both in the word 0 at each edge; it is read at once.
        auto design = built(R"("clk": {"direction": "input", "bits": [2]}, "a": {"direction": "input", "bits": [3]}, "b": {"direction": "input", "bits": [4]},
                               "q": {"direction": "output", "bits": [5]})",
                            R"("m": {"type": "$mem_v2", "parameters": {"MEMID": "\\m", "SIZE": 2, "OFFSET": 0, "ABITS": 1, "WIDTH": 1, "INIT": "xx", "RD_PORTS": 1, "WR_PORTS": 2,
                               "RD_CLK_ENABLE": "0", "RD_CLK_POLARITY": "0", "RD_TRANSPARENCY_MASK": "00", "RD_COLLISION_X_MASK": "00", "RD_WIDE_CONTINUATION": "0",
                               "RD_CE_OVER_SRST": "0", "RD_ARST_VALUE": "0", "RD_SRST_VALUE": "0", "RD_INIT_VALUE": "x",
                               "WR_CLK_ENABLE": "11", "WR_CLK_POLARITY": "11", "WR_PRIORITY_MASK": "0010", "WR_WIDE_CONTINUATION": "00"},
                               "connections": {"RD_CLK": ["0"], "RD_EN": ["1"], "RD_ARST": ["0"], "RD_SRST": ["0"], "RD_ADDR": ["0"], "RD_DATA": [5],
                               "WR_CLK": [2, 2], "WR_EN": ["1", "1"], "WR_ADDR": ["0", "0"], "WR_DATA": [3, 4]}})");
        require(design.settle());
        const auto clock = design.input(*design.findPort("clk"), 0);
        const auto a = *design.findPort("a"), b = *design.findPort("b"), q = *design.findPort("q");
        design.set(b, 1);
        edge(design, clock);
        edge(design, clock);
        check(design.level(q, 0));
        for (const u64 other : {1, 0, 1, 0}) {
            design.set(a, other);
            edge(design, clock);
            check(design.level(q, 0));  // What b says
        }
        design.set(b, 0);
        design.set(a, 1);
        edge(design, clock);
        check(!design.level(q, 0));
    });
    then("with two clocks, each takes what is new for its own registers, and a port writes again over what the other clock wrote", [&] {
        // q1 follows d at each edge of c1, q2 follows q1 at each edge of c2; the word 0 is written with a by c1, with b by c2.
        auto design = built(R"("c1": {"direction": "input", "bits": [2]}, "c2": {"direction": "input", "bits": [3]}, "d": {"direction": "input", "bits": [4]},
                               "a": {"direction": "input", "bits": [5]}, "b": {"direction": "input", "bits": [6]},
                               "q1": {"direction": "output", "bits": [7]}, "q2": {"direction": "output", "bits": [8]}, "m": {"direction": "output", "bits": [9]})",
                            R"("r1": {"type": "$dff", "parameters": {"CLK_POLARITY": 1, "WIDTH": 1}, "connections": {"CLK": [2], "D": [4], "Q": [7]}},
                               "r2": {"type": "$dff", "parameters": {"CLK_POLARITY": 1, "WIDTH": 1}, "connections": {"CLK": [3], "D": [7], "Q": [8]}},
                               "m": {"type": "$mem_v2", "parameters": {"MEMID": "\\m", "SIZE": 2, "OFFSET": 0, "ABITS": 1, "WIDTH": 1, "INIT": "xx", "RD_PORTS": 1, "WR_PORTS": 2,
                               "RD_CLK_ENABLE": "0", "RD_CLK_POLARITY": "0", "RD_TRANSPARENCY_MASK": "00", "RD_COLLISION_X_MASK": "00", "RD_WIDE_CONTINUATION": "0",
                               "RD_CE_OVER_SRST": "0", "RD_ARST_VALUE": "0", "RD_SRST_VALUE": "0", "RD_INIT_VALUE": "x",
                               "WR_CLK_ENABLE": "11", "WR_CLK_POLARITY": "11", "WR_PRIORITY_MASK": "0010", "WR_WIDE_CONTINUATION": "00"},
                               "connections": {"RD_CLK": ["0"], "RD_EN": ["1"], "RD_ARST": ["0"], "RD_SRST": ["0"], "RD_ADDR": ["0"], "RD_DATA": [9],
                               "WR_CLK": [2, 3], "WR_EN": ["1", "1"], "WR_ADDR": ["0", "0"], "WR_DATA": [5, 6]}})");
        require(design.settle());
        const auto c1 = design.input(*design.findPort("c1"), 0), c2 = design.input(*design.findPort("c2"), 0);
        const auto q1 = *design.findPort("q1"), q2 = *design.findPort("q2"), m = *design.findPort("m");
        design.set(*design.findPort("d"), 1);
        edge(design, c2);
        check(!design.level(q1, 0) && !design.level(q2, 0));
        edge(design, c1);
        check(design.level(q1, 0) && !design.level(q2, 0));
        edge(design, c2);
        check(design.level(q2, 0));
        // Neither a nor b moves: each clock puts its own back, over what the other one wrote.
        design.set(*design.findPort("a"), 1);
        for (int round = 0; round < 3; ++round) {
            edge(design, c1);
            check(design.level(m, 0));
            edge(design, c2);
            check(!design.level(m, 0));
        }
    });
}};

const Scenario whatCannotRunIsRefused{"What cannot be run is refused, with the cell that is in the way", {"fpga", "design"}, [] {
    const std::string in = R"("a": {"direction": "input", "bits": [2]}, "y": {"direction": "output", "bits": [3]})";
    const auto        gate = [](const char* name, const char* type, const char* a, const char* b, const char* y) {
        return std::string{"\""} + name + R"(": {"type": ")" + type + R"(", "connections": {"A": [)" + a + R"(], "B": [)" + b + R"(], "Y": [)" + y + "]}}";
    };

    section("a combinational loop", [&] {
        const auto error = refusal(netlist(in, gate("first", "$_AND_", "2", "4", "3") + "," + gate("second", "$_OR_", "3", "2", "4")));
        checkEqual(error.path, std::string{"/modules/top"});
        check(error.message.find("loop") != std::string::npos);
    });
    section("a cell that reads its own output", [&] {
        const auto error = refusal(netlist(in, R"("self": {"type": "$_NOT_", "connections": {"A": [3], "Y": [3]}})"));
        checkEqual(error.path, std::string{"/modules/top"});
        check(error.message.find("loop") != std::string::npos);
    });
    section("a latch whose data is its own output", [&] {
        // Two bits that swap while the latch is open would never settle.
        const auto error = refusal(netlist(R"("en": {"direction": "input", "bits": [2]}, "q": {"direction": "output", "bits": [3, 4]})",
                                           R"("latch": {"type": "$dlatch", "parameters": {"EN_POLARITY": "1", "WIDTH": "10"}, "connections": {"EN": [2], "D": [4, 3], "Q": [3, 4]}})"));
        checkEqual(error.path, std::string{"/modules/top"});
        check(error.message.find("loop") != std::string::npos);
    });
    section("a net two cells drive", [&] {
        const auto error = refusal(netlist(in, gate("first", "$_AND_", "2", "2", "3") + "," + gate("second", "$_OR_", "2", "2", "3")));
        checkEqual(error.path, std::string{"/modules/top/cells/second"});
        check(error.message.find("two drivers") != std::string::npos);
    });
    section("a cell that drives an input of the top", [&] {
        checkEqual(refusal(netlist(in, gate("back", "$_AND_", "3", "3", "2"))).path, std::string{"/modules/top/cells/back"});
    });
    section("a type that is not modelled", [&] {
        const auto error = refusal(netlist(in, R"("ram": {"type": "$memrd", "connections": {"DATA": [3], "ADDR": [2]}})"));
        checkEqual(error.path, std::string{"/modules/top/cells/ram"});
        check(error.message.find("memory -nomap") != std::string::npos);  // What to do about it
        // A tristate buffer on a port of the top is modelled since #345, as a cell and as the gate it is mapped to:
        // the bit of the port is then one the design can release.
        for (const auto& text : {netlist(in, R"("t": {"type": "$tribuf", "connections": {"A": [2], "EN": [2], "Y": [3]}})"), netlist(in, R"("t": {"type": "$_TBUF_", "connections": {"A": [2], "E": [2], "Y": [3]}})")}) {
            const auto built = Design::parse(text);
            require(built);
            checkEqual(built->statistics().releasableBits, std::size_t{1});
        }
        check(!Design::parse(netlist(in, R"("f": {"type": "$_DFFSR_PPP_", "connections": {"C": [2], "S": [2], "R": [2], "D": [2], "Q": [3]}})")));
    });
    section("a slice that goes beyond its input", [&] {
        const auto slice = [&](const char* offset) {
            return netlist(in, std::string{R"("cut": {"type": "$slice", "parameters": {"OFFSET": ")"} + offset + R"("}, "connections": {"A": [2, 2], "Y": [3]}})");
        };
        check(Design::parse(slice("1")).has_value());
        checkEqual(refusal(slice("10")).path, std::string{"/modules/top/cells/cut"});
        // An offset that would wrap when the width is added to it.
        checkEqual(refusal(slice(std::string(64, '1').c_str())).path, std::string{"/modules/top/cells/cut"});
    });
    section("a memory the engine does not model", [&] {
        const auto memory = [&](const char* width, const char* clocked, const char* continuation) {
            return netlist(R"("clk": {"direction": "input", "bits": [2]}, "q": {"direction": "output", "bits": [3]})",
                           std::string{R"("ram": {"type": "$mem_v2", "parameters": {"WIDTH": ")"} + width + R"(", "SIZE": "100", "ABITS": "10", "OFFSET": "0", "INIT": "0000",
                               "RD_PORTS": "1", "RD_CLK_ENABLE": "0", "RD_CLK_POLARITY": "0", "RD_TRANSPARENCY_MASK": "0", "RD_WIDE_CONTINUATION": "0",
                               "RD_CE_OVER_SRST": "0", "RD_ARST_VALUE": "0", "RD_SRST_VALUE": "0", "RD_INIT_VALUE": "0",
                               "WR_PORTS": "1", "WR_CLK_ENABLE": ")" + clocked + R"(", "WR_CLK_POLARITY": "1", "WR_WIDE_CONTINUATION": ")" + continuation + R"("},
                             "connections": {"RD_ADDR": [2, 2], "RD_CLK": ["0"], "RD_EN": ["1"], "RD_SRST": ["0"], "RD_ARST": ["0"], "RD_DATA": [3],
                                             "WR_ADDR": [2, 2], "WR_DATA": [2], "WR_EN": [2], "WR_CLK": [2]}})");
        };
        check(Design::parse(memory("1", "1", "0")).has_value());
        checkEqual(refusal(memory("1", "0", "0")).path, std::string{"/modules/top/cells/ram"});  // Written without a clock
        check(!Design::parse(memory("1", "1", "1")));                                           // A wide port
        check(!Design::parse(memory("10", "1", "0")));                                          // Its ports are one bit wide, not two
        check(!Design::parse(memory(std::string(7, '0').insert(0, "1").c_str(), "1", "0")));     // Words of 128 bits
    });
    section("a primitive of a vendor, or a module the netlist does not have", [&] {
        const auto error = refusal(netlist(in, R"("osc": {"type": "OSC", "connections": {"OSCOUT": [3]}})"));
        checkEqual(error.path, std::string{"/modules/top/cells/osc"});
        check(error.message.find("OSC") != std::string::npos);
    });
    section("arithmetic wider than a word", [&] {
        std::string a, y;
        for (int bit = 0; bit < 65; ++bit) {
            a += (bit ? "," : "") + std::to_string(10 + bit);
            y += (bit ? "," : "") + std::to_string(100 + bit);
        }
        const auto error = refusal(netlist(R"("a": {"direction": "input", "bits": [)" + a + R"(]}, "y": {"direction": "output", "bits": [)" + y + "]}",
                                           R"("sum": {"type": "$add", "attributes": {"src": "top.v:3.5-3.10"}, "connections": {"A": [)" + a + R"(], "B": ["1"], "Y": [)" + y + "]}}"));
        checkEqual(error.path, std::string{"/modules/top/cells/sum"});
        check(error.message.find("64 bits") != std::string::npos);
        check(error.message.find("top.v:3.5-3.10") != std::string::npos);  // Where the source has it
    });
    section("a top that is not there, or that cannot be told", [&] {
        const auto parsed = fpga::Netlist::parse(netlist(in, ""));
        require(parsed);
        check(!Design::build(*parsed, "missing"));
        checkEqual(refusal(R"({"modules": {"a": {}, "b": {}}})").path, std::string{"/modules"});
        check(Design::parse(R"({"modules": {"a": {}, "b": {}}})", "b").has_value());
    });
    section("a netlist that is not one", [&] { checkEqual(refusal("{}").path, std::string{"/modules"}); });
}};

const Scenario whatIsNotDrivenReadsZero{"What nothing drives, and what is undefined, reads 0 and is counted", {"fpga", "design"}, [] {
    // y = a | floating, z = a ^ x
    auto built = Design::parse(netlist(R"("a": {"direction": "input", "bits": [2]}, "y": {"direction": "output", "bits": [3]}, "z": {"direction": "output", "bits": [5]})",
                                       R"("or": {"type": "$_OR_", "connections": {"A": [2], "B": [4], "Y": [3]}},
                                          "xor": {"type": "$_XOR_", "connections": {"A": [2], "B": ["x"], "Y": [5]}})",
                                       R"("floating": {"bits": [4]})"));
    require(built);
    checkEqual(built->statistics().undrivenBits, std::size_t{1});
    checkEqual(built->statistics().undefinedBits, std::size_t{1});
    built->drive(*built->findPort("a"), 0, true);
    require(built->settle());
    check(built->level(*built->findPort("y"), 0));
    check(built->level(*built->findPort("z"), 0));
    built->drive(*built->findPort("a"), 0, false);
    require(built->settle());
    check(!built->level(*built->findPort("y"), 0));
}};

const Scenario bitsOfOneCellThatFeedOneAnother{"A bit of a cell that comes back to another bit of the same cell is no loop", {"fpga", "design"}, [] {
    // y = ~{y[0] & b, a}: the bit 0 of the inverter reaches its bit 1 through a gate. No bit depends on itself.
    const std::string ports = R"("a": {"direction": "input", "bits": [2]}, "b": {"direction": "input", "bits": [3]}, "y": {"direction": "output", "bits": [4, 5]},
                                "z": {"direction": "output", "bits": [7, 8]})";
    auto built = Design::parse(netlist(ports, R"("not": {"type": "$not", "connections": {"A": [2, 6], "Y": [4, 5]}},
                                                 "and": {"type": "$_AND_", "connections": {"A": [4], "B": [3], "Y": [6]}},
                                                 "mux": {"type": "$mux", "connections": {"A": [2, 7], "B": [3, 3], "S": [2], "Y": [7, 8]}})"));
    const auto note = info(built ? std::string{} : built.error().message);
    require(built);
    const auto a = *built->findPort("a"), b = *built->findPort("b"), y = *built->findPort("y"), z = *built->findPort("z");
    for (u64 inputs = 0; inputs < 4; ++inputs) {
        const bool av = (inputs & 1) != 0, bv = (inputs & 2) != 0;
        built->drive(a, 0, av);
        built->drive(b, 0, bv);
        require(built->settle());
        const bool y0 = !av, y1 = !(y0 && bv);
        checkEqual(built->value(y), u64{y0} | u64{y1} << 1);
        // The multiplexer too: its bit 1 is its bit 0 when a is low.
        const bool z0 = av ? bv : av, z1 = av ? bv : z0;
        checkEqual(built->value(z), u64{z0} | u64{z1} << 1);
        // This netlist names no net: its ports are signals all the same, with what the ports read.
        const auto ys = built->findSignal("y"), as = built->findSignal("a");
        require(ys && as);
        checkEqual(built->signals()[*ys].width, u32{2});
        check(!built->signals()[*ys].hidden);
        checkEqual(built->signalValue(*ys), built->value(y));
        checkEqual(built->signalValue(*as), u64{av});
    }
    checkEqual(built->signals().size(), std::size_t{4});  // One per port, and no other
    checkEqual(built->ports()[y].signal, built->findSignal("y"));
    // A netlist that names the nets of a port: the port is that signal. One that gives its name to other nets leaves the
    // port without a signal, and the name is those other nets.
    {
        const std::string io = R"("a": {"direction": "input", "bits": [2]}, "y": {"direction": "output", "bits": [3]})";
        const std::string inverter = R"("not": {"type": "$not", "connections": {"A": [2], "Y": [3]}})";
        const auto withNames = [&](const std::string& names) { return Design::parse(netlist(io, inverter, names)); };
        auto same = withNames(R"("a": {"bits": [2]}, "y": {"bits": [3]})");
        require(same);
        checkEqual(same->signals().size(), std::size_t{2});
        checkEqual(same->ports()[*same->findPort("y")].signal, same->findSignal("y"));
        auto other = withNames(R"("a": {"bits": [2]}, "y": {"bits": [2]})");
        require(other);
        checkEqual(other->signals().size(), std::size_t{2});
        check(!other->ports()[*other->findPort("y")].signal);
        check(other->ports()[*other->findPort("a")].signal.has_value());
    }
    // A cycle that goes through one bit is still one.
    check(!Design::parse(netlist(ports, R"("not": {"type": "$not", "connections": {"A": [6, 2], "Y": [4, 5]}},
                                           "and": {"type": "$_AND_", "connections": {"A": [4], "B": [3], "Y": [6]}})")));
}};

const Scenario aResetReachesTheLogicBeforeTheClock{"A reset and a clock edge at one instant: the reset is seen by what is clocked", {"fpga", "design"}, [] {
    // first is set by the clock and cleared by rst, without a clock; second takes NOT first at each edge.
    auto built = Design::parse(netlist(R"("clk": {"direction": "input", "bits": [2]}, "rst": {"direction": "input", "bits": [3]},
                                          "first": {"direction": "output", "bits": [4]}, "second": {"direction": "output", "bits": [6]})",
                                       R"("r1": {"type": "$_DFF_PP0_", "connections": {"C": [2], "R": [3], "D": ["1"], "Q": [4]}},
                                          "not": {"type": "$_NOT_", "connections": {"A": [4], "Y": [5]}},
                                          "r2": {"type": "$_DFF_P_", "connections": {"C": [2], "D": [5], "Q": [6]}})"));
    require(built);
    auto&      design = *built;
    const auto clk = *design.findPort("clk"), rst = *design.findPort("rst"), first = *design.findPort("first"), second = *design.findPort("second");
    require(design.settle());
    for (int edge = 0; edge < 2; ++edge) {
        design.drive(clk, 0, true);
        require(design.settle());
        design.drive(clk, 0, false);
        require(design.settle());
    }
    check(design.level(first, 0));
    check(!design.level(second, 0));  // NOT first, taken at the second edge
    design.drive(rst, 0, true);
    design.drive(clk, 0, true);
    require(design.settle());
    check(!design.level(first, 0));
    check(design.level(second, 0));  // It took NOT first as the reset left it
}};

const Scenario aLatchStartsWithItsValue{"A latch starts with the value of its source, and keeps it while it is closed", {"fpga", "design"}, [] {
    auto built = Design::parse(netlist(R"("en": {"direction": "input", "bits": [2]}, "d": {"direction": "input", "bits": [3]}, "q": {"direction": "output", "bits": [4]})",
                                       R"("latch": {"type": "$_DLATCH_P_", "connections": {"E": [2], "D": [3], "Q": [4]}})",
                                       R"("q": {"bits": [4], "attributes": {"init": "1"}})"));
    require(built);
    const auto en = *built->findPort("en"), d = *built->findPort("d"), q = *built->findPort("q");
    checkEqual(built->statistics().latches, std::size_t{1});
    require(built->settle());
    check(built->level(q, 0));  // Closed: what it started with
    built->drive(en, 0, true);
    require(built->settle());
    check(!built->level(q, 0));  // Open: its data
    built->drive(d, 0, true);
    require(built->settle());
    built->drive(en, 0, false);
    built->drive(d, 0, false);
    require(built->settle());
    check(built->level(q, 0));  // Closed again: what it held
    built->reset();
    require(built->settle());
    check(built->level(q, 0));
}};

const Scenario aLongRippleSettles{"A long chain of registers, each clocked by the one before, settles", {"fpga", "design"}, [] {
    // 1500 stages that all fall together: the edge crosses one stage per round.
    constexpr int stages = 1500;
    std::string   cells;
    for (int stage = 0; stage < stages; ++stage) {
        const auto q = 10 + stage, clock = stage == 0 ? 2 : 10 + stage - 1, d = 2000 + stage;
        cells += (stage ? "," : "") + std::string{"\"n"} + std::to_string(stage) + R"(": {"type": "$_NOT_", "connections": {"A": [)" + std::to_string(q) + R"(], "Y": [)" +
                 std::to_string(d) + "]}}," + "\"f" + std::to_string(stage) + R"(": {"type": "$_DFF_N_", "connections": {"C": [)" + std::to_string(clock) + R"(], "D": [)" +
                 std::to_string(d) + R"(], "Q": [)" + std::to_string(q) + "]}}";
    }
    auto built = Design::parse(netlist(R"("clk": {"direction": "input", "bits": [2]}, "last": {"direction": "output", "bits": [)" + std::to_string(10 + stages - 1) + "]}", cells));
    require(built);
    const auto clk = *built->findPort("clk"), last = *built->findPort("last");
    built->drive(clk, 0, true);
    require(built->settle());
    // Every stage holds 0: the first falling edge sets the first, which does not fall. The second clears it: it falls,
    // and sets the next... After 2^k edges the stage k changes; the whole chain moves only when all were set.
    for (int edge = 0; edge < 2; ++edge) {
        built->drive(clk, 0, false);
        require(built->settle());
        built->drive(clk, 0, true);
        require(built->settle());
    }
    check(!built->level(last, 0));
    built->reset();
    // All set at once would need every stage to hold 1: start them so, through their initial values.
    std::string names;
    for (int stage = 0; stage < stages; ++stage)
        names += (stage ? "," : "") + std::string{"\"q"} + std::to_string(stage) + R"(": {"bits": [)" + std::to_string(10 + stage) + R"(], "attributes": {"init": "1"}})";
    auto set = Design::parse(netlist(R"("clk": {"direction": "input", "bits": [2]}, "last": {"direction": "output", "bits": [)" + std::to_string(10 + stages - 1) + "]}", cells, names));
    require(set);
    set->drive(clk, 0, true);
    require(set->settle());
    check(set->level(last, 0));
    set->drive(clk, 0, false);
    require(set->settle());  // The edge runs down the 1500 stages
    check(!set->level(last, 0));
}};

const Scenario aDesignThatOscillates{"A design that never settles says so", {"fpga", "design"}, [] {
    // Two registers on the two edges of one clock, which is high when they hold the same value: once `go` is high,
    // each edge makes the next.
    auto built = Design::parse(netlist(R"("go": {"direction": "input", "bits": [2]}, "q": {"direction": "output", "bits": [3]})",
                                       R"("same": {"type": "$_XNOR_", "connections": {"A": [3], "B": [4], "Y": [5]}},
                                          "clock": {"type": "$_AND_", "connections": {"A": [5], "B": [2], "Y": [6]}},
                                          "n1": {"type": "$_NOT_", "connections": {"A": [3], "Y": [7]}},
                                          "n2": {"type": "$_NOT_", "connections": {"A": [4], "Y": [8]}},
                                          "rise": {"type": "$_DFF_P_", "connections": {"C": [6], "D": [7], "Q": [3]}},
                                          "fall": {"type": "$_DFF_N_", "connections": {"C": [6], "D": [8], "Q": [4]}})"));
    require(built);
    check(built->settle());  // Held by `go`
    built->drive(*built->findPort("go"), 0, true);
    check(!built->settle());
}};
