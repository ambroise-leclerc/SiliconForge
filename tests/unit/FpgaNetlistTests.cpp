// The netlist Yosys writes (`write_json`), read as it is (ADR 0014, #324). The netlists of tests/data/fpga come from
// Yosys itself: tests/data/fpga/README.md says how.

#include <siliconforge/arch/fpga/Netlist.hpp>

#include <webfront/testing/Bdd.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace webfront::bdd;

using namespace siliconforge;
using fpga::Bit;
using fpga::Direction;
using fpga::Netlist;

namespace {
std::string dataFile(const char* name) {
    std::ifstream file{std::filesystem::path{SILICONFORGE_SOURCE_DIR} / "tests" / "data" / "fpga" / name, std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, {}};
}

std::vector<Bit> nets(std::initializer_list<u32> numbers) {
    std::vector<Bit> bits;
    for (const auto number : numbers)
        bits.push_back({Bit::Kind::Net, number});
    return bits;
}

/// The error a text is refused with.
DescriptionError refusal(std::string_view text) {
    const auto parsed = Netlist::parse(text);
    require(!parsed);
    return parsed.error();
}
}  // namespace

const Scenario aNetlistOfYosysIsRead{"A netlist written by Yosys is read as it is", {"fpga", "netlist"}, [] {
    const auto parsed = Netlist::parse(dataFile("blink.json"));
    require(parsed);
    check(parsed->creator.starts_with("Yosys "));
    checkEqual(parsed->modules.size(), std::size_t{1});
    const auto* top = parsed->top();
    require(top != nullptr);
    checkEqual(top->name, std::string{"blink"});
    check(top->isTop());
    check(!top->isBlackbox());

    section("its ports keep the order of the source, their direction and their nets", [&] {
        std::vector<std::string> names;
        for (const auto& port : top->ports)
            names.push_back(port.name);
        check(names == std::vector<std::string>{"clk", "button", "led", "count"});
        const auto* count = top->port("count");
        require(count != nullptr);
        checkEqual(count->direction, Direction::Output);
        check(count->bits == nets({5, 6, 7, 4}));
        check(!count->isSigned);
        checkEqual(top->port("clk")->direction, Direction::Input);
        // The LED is the top bit of the counter: one net under two names.
        check(top->port("led")->bits == nets({4}));
        check(top->port("nothing") == nullptr);
    });

    section("its cells have their type, their parameters and their connections", [&] {
        checkEqual(top->cells.size(), std::size_t{2});
        const auto adder = std::ranges::find(top->cells, std::string{"$add"}, &fpga::Cell::type);
        require(adder != top->cells.end());
        check(adder->hidden);
        checkEqual(adder->parameters.at("A_WIDTH").number().value_or(0), u64{4});
        checkEqual(adder->parameters.at("B_WIDTH").number().value_or(0), u64{1});
        checkEqual(adder->parameters.at("A_SIGNED").number().value_or(1), u64{0});
        checkEqual(adder->source(), std::string_view{"blink.v:11.25-11.39"});
        const auto* b = adder->connection("B");
        require(b != nullptr);
        check(b->direction == Direction::Input);
        check(b->bits == std::vector<Bit>{{Bit::Kind::One, 0}});
        check(adder->connection("Y")->direction == Direction::Output);
        check(adder->connection("Y")->bits == nets({8, 9, 10, 11}));
        check(adder->connection("Q") == nullptr);

        const auto flop = std::ranges::find(top->cells, std::string{"$sdff"}, &fpga::Cell::type);
        require(flop != top->cells.end());
        // A value as wide as the register, not a 32-bit number.
        checkEqual(flop->parameters.at("SRST_VALUE").width(), std::size_t{4});
        checkEqual(flop->parameters.at("SRST_POLARITY").number().value_or(1), u64{0});
        check(flop->connection("Q")->bits == nets({5, 6, 7, 4}));
    });

    section("its signals carry the value a register starts with", [&] {
        const auto counter = std::ranges::find(top->signals, std::string{"counter"}, &fpga::Signal::name);
        require(counter != top->signals.end());
        check(!counter->hidden);
        check(counter->bits == nets({5, 6, 7, 4}));
        checkEqual(counter->attributes.at("init").bits, std::string{"0000"});
        const auto sum = std::ranges::find(top->signals, std::string{"$blink.v:11$add$3_Y"}, &fpga::Signal::name);
        require(sum != top->signals.end());
        check(sum->hidden);
    });
}};

const Scenario aNetlistKeepsItsHierarchy{"A netlist keeps its hierarchy: the cells of a module name the modules they are", {"fpga", "netlist"}, [] {
    const auto parsed = Netlist::parse(dataFile("hierarchy.json"));
    require(parsed);
    checkEqual(parsed->modules.size(), std::size_t{2});
    const auto* top = parsed->top();
    require(top != nullptr);
    checkEqual(top->name, std::string{"hierarchy"});
    const auto* half = parsed->module("half_adder");
    require(half != nullptr);
    check(!half->isTop());
    std::size_t instances = 0;
    for (const auto& cell : top->cells)
        if (cell.type == "half_adder") {
            ++instances;
            check(!cell.hidden);
            check(parsed->module(cell.type) == half);
            checkEqual(cell.connections.size(), std::size_t{4});
        }
    checkEqual(instances, std::size_t{3});
    // An output tied to a constant, and one that is an input under another name.
    check(top->port("tied")->bits == std::vector<Bit>{{Bit::Kind::One, 0}});
    check(top->port("passed")->bits == top->port("through")->bits);
}};

const Scenario theTopOfANetlist{"The top of a netlist is the module marked so, or the only one with a body", {"fpga", "netlist"}, [] {
    const auto one = Netlist::parse(R"({"modules": {"a": {"ports": {}, "cells": {}, "netnames": {}}}})");
    require(one);
    require(one->top() != nullptr);
    checkEqual(one->top()->name, std::string{"a"});

    const auto two = Netlist::parse(R"({"modules": {"a": {}, "b": {}}})");
    require(two);
    check(two->top() == nullptr);

    const auto marked = Netlist::parse(R"({"modules": {"a": {}, "b": {"attributes": {"top": "00000000000000000000000000000001"}}}})");
    require(marked);
    checkEqual(marked->top()->name, std::string{"b"});

    // A whitebox has a body: it can be the top.
    const auto whitebox = Netlist::parse(R"({"modules": {"w": {"attributes": {"whitebox": "00000000000000000000000000000001"}}}})");
    require(whitebox);
    check(!whitebox->modules.front().isBlackbox());
    require(whitebox->top() != nullptr);

    // A primitive of a vendor is declared without a body: it is never the top.
    const auto primitive = Netlist::parse(R"({"modules": {"OSC": {"attributes": {"blackbox": "00000000000000000000000000000001"}}, "b": {}}})");
    require(primitive);
    check(primitive->module("OSC")->isBlackbox());
    checkEqual(primitive->top()->name, std::string{"b"});
}};

const Scenario theValuesOfANetlist{"A parameter is a number of any width or a text", {"fpga", "netlist"}, [] {
    const auto parsed = Netlist::parse(R"({"modules": {"m": {"cells": {"c": {"type": "$lut", "connections": {"A": [2, "0", "1", "x", "z"]},
        "parameters": {"WIDE": "100000000000000000000000000000000000000000000000000000000000000000", "LUT": "1x10", "NAME": "ram",
                       "BITS_AS_TEXT": "0101 ", "SPACES": "  ", "INT": 12, "NEGATIVE": -1}}}}}})");
    require(parsed);
    const auto& cell = parsed->modules.front().cells.front();
    const auto& p    = cell.parameters;
    checkEqual(p.at("WIDE").width(), std::size_t{66});
    check(!p.at("WIDE").number());  // More than 64 bits hold
    check(p.at("WIDE").bit(65));
    check(!p.at("WIDE").bit(66));
    checkEqual(p.at("LUT").number().value_or(0), u64{0b1010});  // An undefined bit reads 0
    check(p.at("NAME").isText);
    checkEqual(p.at("NAME").text, std::string{"ram"});
    check(!p.at("NAME").number());
    // Yosys adds a space to a text that would read as bits, and to one that ends with spaces.
    check(p.at("BITS_AS_TEXT").isText);
    checkEqual(p.at("BITS_AS_TEXT").text, std::string{"0101"});
    checkEqual(p.at("SPACES").text, std::string{" "});
    checkEqual(p.at("INT").number().value_or(0), u64{12});
    checkEqual(p.at("INT").width(), std::size_t{32});
    checkEqual(p.at("NEGATIVE").number().value_or(0), u64{0xFFFFFFFF});
    using Kind = Bit::Kind;
    check(cell.connection("A")->bits == std::vector<Bit>{{Kind::Net, 2}, {Kind::Zero, 0}, {Kind::One, 0}, {Kind::Undefined, 0}, {Kind::HighImpedance, 0}});
    check(!cell.connection("A")->direction);
    check(cell.source().empty());
}};

const Scenario whatYosysWritesOfValuesAndMemories{"The texts, the ranges and the memories are read as Yosys writes them", {"fpga", "netlist"}, [] {
    const auto parsed = Netlist::parse(dataFile("values.json"));
    require(parsed);
    const auto& module = parsed->modules.front();

    section("a text that would read as bits has one space more, and no other text has", [&] {
        const auto text = [&](const char* name) { return module.attributes.at(name).text; };
        checkEqual(text("t1"), std::string{"hello "});  // Written as it is
        checkEqual(text("t2"), std::string{"0101"});
        checkEqual(text("t3"), std::string{"01 "});
        checkEqual(text("t4"), std::string{"  "});
        checkEqual(text("t5"), std::string{"x"});
        checkEqual(text("t6"), std::string{"plain"});
        check(module.attributes.at("t2").isText);
    });

    section("a signal keeps how the source indexes it", [&] {
        const auto offs = std::ranges::find(module.signals, std::string{"offs"}, &fpga::Signal::name);
        const auto up   = std::ranges::find(module.signals, std::string{"up"}, &fpga::Signal::name);
        require(offs != module.signals.end());
        require(up != module.signals.end());
        checkEqual(offs->offset, 4);  // wire [7:4]
        check(!offs->upto);
        checkEqual(up->offset, 0);  // wire [0:3]
        check(up->upto);
    });

    section("a memory is declared with its width and its size", [&] {
        checkEqual(module.memories.size(), std::size_t{1});
        const auto& mem = module.memories.front();
        checkEqual(mem.name, std::string{"mem"});
        checkEqual(mem.width, u32{8});
        checkEqual(mem.size, u32{16});
        checkEqual(mem.startOffset, 0);
        check(!mem.hidden);
    });
}};

const Scenario thePositionOfABitOfAPort{"A port says where the bit the source names is", {"fpga", "netlist"}, [] {
    const auto parsed = Netlist::parse(R"({"modules": {"m": {"ports": {
        "plain": {"direction": "input", "bits": [2, 3, 4, 5]},
        "high": {"direction": "input", "bits": [6, 7, 8, 9], "offset": 4},
        "up": {"direction": "input", "bits": [10, 11, 12, 13], "upto": 1},
        "up_high": {"direction": "input", "bits": [14, 15, 16, 17], "upto": 1, "offset": 4}}}}})");
    require(parsed);
    const auto& m = parsed->modules.front();
    check(m.port("plain")->position(0) == std::size_t{0});
    check(m.port("plain")->position(3) == std::size_t{3});
    check(!m.port("plain")->position(4));
    check(!m.port("plain")->position(-1));
    check(m.port("high")->position(4) == std::size_t{0});  // [7:4]
    check(m.port("high")->position(7) == std::size_t{3});
    check(!m.port("high")->position(3));
    check(m.port("up")->position(0) == std::size_t{3});  // [0:3]: the bit 3 is the least significant
    check(m.port("up")->position(3) == std::size_t{0});
    check(m.port("up_high")->position(4) == std::size_t{3});  // [4:7]
    check(m.port("up_high")->position(7) == std::size_t{0});
    check(!m.port("up_high")->position(8));
}};

const Scenario aMalformedNetlistIsLocated{"A malformed netlist is refused where it is wrong", {"fpga", "netlist"}, [] {
    checkEqual(refusal("not json").path, std::string{});
    checkEqual(refusal("[]").path, std::string{});
    checkEqual(refusal("{}").path, std::string{"/modules"});
    checkEqual(refusal(R"({"modules": {}})").path, std::string{"/modules"});
    checkEqual(refusal(R"({"modules": {"m": 1}})").path, std::string{"/modules/m"});
    checkEqual(refusal(R"({"modules": {"m": {"ports": {"p": {"bits": [2]}}}}})").path, std::string{"/modules/m/ports/p/direction"});
    checkEqual(refusal(R"({"modules": {"m": {"ports": {"p": {"direction": "sideways", "bits": [2]}}}}})").path, std::string{"/modules/m/ports/p/direction"});
    checkEqual(refusal(R"({"modules": {"m": {"ports": {"p": {"direction": "input"}}}}})").path, std::string{"/modules/m/ports/p/bits"});
    checkEqual(refusal(R"({"modules": {"m": {"ports": {"p": {"direction": "input", "bits": [2, 1]}}}}})").path, std::string{"/modules/m/ports/p/bits/1"});
    checkEqual(refusal(R"({"modules": {"m": {"ports": {"p": {"direction": "input", "bits": ["2"]}}}}})").path, std::string{"/modules/m/ports/p/bits/0"});
    checkEqual(refusal(R"({"modules": {"m": {"ports": {"p": {"direction": "input", "bits": [2.5]}}}}})").path, std::string{"/modules/m/ports/p/bits/0"});
    checkEqual(refusal(R"({"modules": {"m": {"cells": {"c": {"connections": {}}}}}})").path, std::string{"/modules/m/cells/c/type"});
    checkEqual(refusal(R"({"modules": {"m": {"cells": {"c": {"type": "$and"}}}}})").path, std::string{"/modules/m/cells/c/connections"});
    checkEqual(refusal(R"({"modules": {"m": {"cells": {"c": {"type": "$and", "connections": {"A": 2}}}}}})").path, std::string{"/modules/m/cells/c/connections/A"});
    checkEqual(refusal(R"({"modules": {"m": {"cells": {"c": {"type": "$and", "connections": {}, "parameters": {"W": [1]}}}}}})").path,
               std::string{"/modules/m/cells/c/parameters/W"});
    checkEqual(refusal(R"({"modules": {"m": {"cells": {"c": {"type": "$and", "connections": {}, "port_directions": {"A": "in"}}}}}})").path,
               std::string{"/modules/m/cells/c/port_directions/A"});
    checkEqual(refusal(R"({"modules": {"m": {"memories": {"ram": {"width": 8}}}}})").path, std::string{"/modules/m/memories/ram/size"});
    checkEqual(refusal(R"({"modules": {"m": {"netnames": {"n": {"bits": [2], "offset": "4"}}}}})").path, std::string{"/modules/m/netnames/n/offset"});
    checkEqual(refusal(R"({"modules": {"m": {"netnames": {"a/b": {"bits": "x"}}}}})").path, std::string{"/modules/m/netnames/a~1b/bits"});
    check(!refusal(R"({"modules": {"m": {"ports": {"p": {"direction": "input", "bits": [1]}}}}})").message.empty());
}};
