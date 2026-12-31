#include "common/JsonErrors.hpp"
#include <siliconforge/arch/fpga/Design.hpp>

#include <algorithm>
#include <bit>
#include <limits>
#include <unordered_map>
#include <utility>

namespace siliconforge::fpga {
namespace {
using detail::child;
using detail::fail;

constexpr u32 noNode    = std::numeric_limits<u32>::max();
constexpr u32 constZero = 0;  ///< The net every 0 of the netlist is
constexpr u32 constOne  = 1;
constexpr u32 undefinedNet = 2;  ///< The net every x and z of the netlist is: it reads 0, and is counted

constexpr u64 maskOf(std::size_t width) noexcept {
    return width >= 64 ? ~u64{0} : (u64{1} << width) - 1;
}

constexpr u64 signExtend(u64 value, unsigned width) noexcept {
    if (width == 0 || width >= 64)
        return value;
    const auto sign = u64{1} << (width - 1);
    return ((value & maskOf(width)) ^ sign) - sign;
}

/// The cells of Yosys that hold no logic: scopes, messages, properties to prove.
bool isAnnotation(std::string_view type) {
    static constexpr std::string_view names[]{"$scopeinfo", "$print",   "$check",    "$assert",   "$assume", "$cover",
                                              "$live",      "$fair",    "$specify2", "$specify3", "$specrule"};
    return std::ranges::find(names, type) != std::end(names);
}
}  // namespace

/// Makes a Design of a netlist: instantiates the hierarchy over one set of nets, gives each cell output its words, turns
/// each cell into nodes and registers, then orders the nodes.
class Builder {
public:
    Builder(const Netlist& netlist, Design& design, const Netlist* primitives, std::span<const std::string> clockPrimitives)
        : netlist(netlist), primitives(primitives), clockPrimitives(clockPrimitives), design(design) {}

    void build(std::string_view topName) {
        const auto* top = topName.empty() ? netlist.top() : netlist.module(topName);
        if (!top)
            fail("/modules", topName.empty() ? "Several modules could be the top: name one" : "No such module: " + std::string{topName});
        if (top->isBlackbox())
            fail(child("/modules", top->name), "The top has no body");
        design.topName = top->name;
        parent         = {constZero, constOne, undefinedNet};
        design.slots   = {0b10};  // The constants
        slotNode       = {noNode};
        design.inputSlot.assign(1, 0);

        std::unordered_map<u32, u32> bound;
        instantiate(*top, "", bound, 0);
        inputs(*top, bound);
        for (auto& one : generated)
            generatorOutputs(one);
        findSplits();
        for (auto& cell : cells)
            outputs(cell);
        for (auto& cell : cells)
            compile(cell);
        design.stats.cells = cells.size();
        ports(*top, bound);
        names();
        order();
        initialValues();
        design.watched.assign(design.slots.size(), 0);
        design.inputSlot.resize(design.slots.size(), 0);
        generators();
    }

private:
    using Source = Design::Source;
    using Op     = Design::Op;
    using Nets   = std::vector<u32>;

    /// A cell of Yosys in its instance: its connections are nets of the whole design.
    struct Flat {
        const Cell*                           cell;
        std::string                           path;     ///< "uart.tx.$add$12"
        std::string                           pointer;  ///< JSON Pointer of the cell in the netlist
        std::vector<std::pair<std::string_view, Nets>> connections;
        std::vector<u32>                      outSlots; ///< One word per 64 bits of its output, or per bit when it is split
        bool                                  split{false};  ///< Its bits are ordered one by one: see findSplits()
    };
    struct Named {
        std::string name;
        bool        hidden;
        Nets        nets;
    };
    /// A clock primitive in its instance: see Design::Generator.
    struct Generated {
        const Cell*                                    cell;
        std::string                                    path;
        std::string                                    pointer;
        std::vector<std::pair<std::string_view, Nets>> connections;
    };

    // Nets ----------------------------------------------------------------------------------------------------------
    u32 newNet() {
        parent.push_back(static_cast<u32>(parent.size()));
        return static_cast<u32>(parent.size() - 1);
    }
    u32 root(u32 net) {
        while (parent[net] != net) {
            parent[net] = parent[parent[net]];
            net         = parent[net];
        }
        return net;
    }
    /// Two nets are one: an output of a module that is one of its inputs, or a constant.
    void unite(u32 a, u32 b, const std::string& pointer) {
        a = root(a);
        b = root(b);
        if (a == b || a == undefinedNet || b == undefinedNet)
            return;
        if (a > b)
            std::swap(a, b);
        if (b == constOne)  // Then a is the constant 0
            fail(pointer, "0 and 1 are tied together");
        parent[b] = a;  // A constant, the smallest numbers, stays the root
    }
    u32 net(const Bit& bit, std::unordered_map<u32, u32>& bound) {
        switch (bit.kind) {
            case Bit::Kind::Zero: return constZero;
            case Bit::Kind::One: return constOne;
            case Bit::Kind::Net: {
                const auto [found, added] = bound.try_emplace(bit.net, 0);
                if (added)
                    found->second = newNet();
                return found->second;
            }
            default: return undefinedNet;
        }
    }

    // Hierarchy -----------------------------------------------------------------------------------------------------
    void instantiate(const Module& module, const std::string& prefix, std::unordered_map<u32, u32>& bound, int depth) {
        const auto at = child("/modules", module.name);
        if (depth > 64)
            fail(at, "The modules instantiate one another without end");
        for (const auto& signal : module.signals) {
            Named named{prefix + signal.name, signal.hidden, {}};
            for (const auto& bit : signal.bits)
                named.nets.push_back(net(bit, bound));
            if (const auto init = signal.attributes.find("init"); init != signal.attributes.end() && !init->second.isText)
                for (std::size_t index = 0; index < named.nets.size() && index < init->second.width(); ++index)
                    if (const auto value = init->second.bits[init->second.width() - 1 - index]; value == '0' || value == '1')
                        initial.emplace_back(named.nets[index], value == '1');
            signalNames.push_back(std::move(named));
        }
        for (const auto& cell : module.cells) {
            const auto pointer = child(child(at, "cells"), cell.name);
            if (isAnnotation(cell.type))
                continue;
            // A cell of Yosys has a name that starts with '$'. So has a module Yosys derived from one that has
            // parameters ("$paramod\\stage\\STEP=..."): that one is a module of the netlist, and is instantiated as one.
            if (cell.type.starts_with('$') && !netlist.module(cell.type)) {
                Flat flat{&cell, prefix + cell.name, pointer, {}, {}};
                for (const auto& connection : cell.connections) {
                    Nets nets;
                    for (const auto& bit : connection.bits)
                        nets.push_back(net(bit, bound));
                    flat.connections.emplace_back(connection.port, std::move(nets));
                }
                cells.push_back(std::move(flat));
                continue;
            }
            const auto* inner = netlist.module(cell.type);
            // A module the netlist only declares (a primitive read with `read_verilog -lib`), or does not have at all:
            // the primitive of that name, when the vendor of the chip models it (#344).
            if (!inner || inner->isBlackbox())
                inner = primitives ? primitives->module(cell.type) : nullptr;
            if ((!inner || inner->isBlackbox()) && std::ranges::find(clockPrimitives, cell.type) != clockPrimitives.end()) {
                Generated one{&cell, prefix + cell.name, pointer, {}};
                for (const auto& connection : cell.connections) {
                    Nets nets;
                    for (const auto& bit : connection.bits)
                        nets.push_back(net(bit, bound));
                    one.connections.emplace_back(connection.port, std::move(nets));
                }
                generated.push_back(std::move(one));
                continue;
            }
            if (!inner || inner->isBlackbox()) {
                std::string has;
                for (const auto& name : clockPrimitives)
                    has += (has.empty() ? " (this chip makes its clocks with " : " and ") + name;
                fail(pointer, "Not a module of the netlist, and not a primitive that is modelled: " + cell.type + has + (has.empty() ? "" : ")"));
            }
            std::unordered_map<u32, u32> innerBound;
            for (const auto& connection : cell.connections) {
                const auto* port = inner->port(connection.port);
                const auto  here = child(child(pointer, "connections"), connection.port);
                if (!port)
                    fail(here, "The module " + inner->name + " has no port " + connection.port);
                if (port->bits.size() != connection.bits.size())
                    fail(here, "The port is " + std::to_string(port->bits.size()) + " bits wide, its connection " + std::to_string(connection.bits.size()));
                for (std::size_t index = 0; index < port->bits.size(); ++index) {
                    const auto  outer = net(connection.bits[index], bound);
                    const auto& bit   = port->bits[index];
                    if (!bit.isNet()) {
                        // An output the module ties to a constant.
                        if (bit.kind == Bit::Kind::Zero || bit.kind == Bit::Kind::One)
                            unite(outer, bit.kind == Bit::Kind::One ? constOne : constZero, here);
                        continue;
                    }
                    const auto [found, added] = innerBound.try_emplace(bit.net, outer);
                    if (!added)
                        unite(found->second, outer, here);  // One net of the module under two ports
                }
            }
            instantiate(*inner, prefix + cell.name + ".", innerBound, depth + 1);
        }
    }

    // Words ---------------------------------------------------------------------------------------------------------
    u32 newSlot(u64 value = 0) {
        design.slots.push_back(value);
        slotNode.push_back(noNode);
        return static_cast<u32>(design.slots.size() - 1);
    }
    /// Gives the nets words to live in, 64 a word; a net that has one already has two drivers.
    std::vector<u32> allocate(const Nets& nets, const std::string& pointer, std::size_t per = 64) {
        std::vector<u32> result;
        for (std::size_t index = 0; index < nets.size(); ++index) {
            if (index % per == 0)
                result.push_back(newSlot());
            const auto net = root(nets[index]);
            if (net == constZero || net == constOne || net == undefinedNet)
                continue;  // An output left unconnected in the netlist
            if (!driver.try_emplace(net, Source{result.back(), static_cast<u8>(index % per)}).second)
                fail(pointer, "A net has two drivers");
        }
        return result;
    }
    Source source(u32 net) {
        net = root(net);
        if (net == constZero)
            return {0, 0};
        if (net == constOne)
            return {0, 1};
        if (net == undefinedNet) {
            ++design.stats.undefinedBits;
            return {0, 0};
        }
        if (const auto found = driver.find(net); found != driver.end())
            return found->second;
        ++design.stats.undrivenBits;
        return {0, 0};
    }
    /// A bit a node or a register reads: what writes its word comes first.
    Source reads(u32 net) {
        const auto result = source(net);
        if (result.slot != 0)
            dependencies.push_back(result.slot);
        return result;
    }
    Design::Operand operand(std::span<const u32> nets) {
        Design::Operand result;
        result.first = static_cast<u32>(design.pieces.size());
        for (std::size_t index = 0; index < nets.size(); ++index) {
            const auto bit = reads(nets[index]);
            if (bit.slot == 0) {
                result.constant |= u64{bit.bit} << index;
                continue;
            }
            // The next bit of the same word extends the piece.
            if (result.count > 0) {
                auto&      last   = design.pieces.back();
                const auto length = static_cast<unsigned>(std::popcount(last.mask));
                if (last.slot == bit.slot && last.from + length == bit.bit && last.to + length == index) {
                    last.mask = maskOf(length + 1);
                    continue;
                }
            }
            design.pieces.push_back({1, bit.slot, bit.bit, static_cast<u8>(index)});
            ++result.count;
        }
        return result;
    }

    // Cells ---------------------------------------------------------------------------------------------------------
    static const Nets* find(const Flat& flat, std::string_view port) {
        for (const auto& [name, nets] : flat.connections)
            if (name == port)
                return &nets;
        return nullptr;
    }
    static const Nets& port(const Flat& flat, std::string_view name) {
        if (const auto* nets = find(flat, name))
            return *nets;
        fail(child(child(flat.pointer, "connections"), name), "The cell " + flat.cell->type + " has no connection " + std::string{name});
    }
    static u64 parameter(const Flat& flat, std::string_view name, u64 otherwise) {
        const auto found = flat.cell->parameters.find(name);
        if (found == flat.cell->parameters.end())
            return otherwise;
        const auto number = found->second.number();
        if (!number)
            fail(child(child(flat.pointer, "parameters"), name), "A number of at most 64 bits is expected");
        return *number;
    }
    static bool isSet(const Flat& flat, std::string_view name) { return parameter(flat, name, 0) != 0; }
    /// The bits [from, from + width) of a parameter as wide as a register.
    static u64 slice(const Flat& flat, std::string_view name, std::size_t from, std::size_t width) {
        const auto found = flat.cell->parameters.find(name);
        if (found == flat.cell->parameters.end() || found->second.isText)
            return 0;
        u64 value = 0;
        for (std::size_t index = 0; index < width; ++index)
            if (found->second.bit(from + index))
                value |= u64{1} << index;
        return value;
    }
    [[noreturn]] static void unsupported(const Flat& flat, const std::string& what) {
        fail(flat.pointer, what + ": " + flat.path + (flat.cell->source().empty() ? "" : " (" + std::string{flat.cell->source()} + ")"));
    }

    /// The name of the port a cell writes, and whether it keeps a state.
    static std::string_view outputOf(std::string_view type) {
        if (type == "$mem_v2")
            return "RD_DATA";
        if (type.starts_with("$_DFF") || type.starts_with("$_SDFF") || type.starts_with("$_DLATCH"))
            return "Q";
        static constexpr std::string_view stateful[]{"$dff", "$dffe", "$adff", "$adffe", "$sdff", "$sdffe", "$sdffce", "$dlatch"};
        return std::ranges::find(stateful, type) != std::end(stateful) ? "Q" : "Y";
    }

    void outputs(Flat& flat) {
        // A cell that has neither the output of the cells modelled here is one that is not: a memory, a tristate buffer.
        const auto& type = flat.cell->type;
        const auto* nets = find(flat, outputOf(type));
        if (type == "$mem_v2") {
            // One word per read port; a memory that is only written has none.
            if (const auto width = parameter(flat, "WIDTH", 0); width == 0 || width > 64)
                unsupported(flat, "A memory has words of 1 to 64 bits");
            flat.outSlots = allocate(nets ? *nets : Nets{}, flat.pointer, per(flat));
            return;
        }
        if (type.starts_with("$mem"))
            unsupported(flat, "The accesses of a memory are not collected (run `memory -nomap` in Yosys)");
        if (type == "$tribuf" || type == "$_TBUF_") {
            // On a bidirectional port its net is the input the pin is read by, and it writes no word. On an output it
            // writes what the design reads of that output: the level it drives, 0 when it releases (see tribuf()).
            if (!nets || nets->empty())
                return;
            const auto read = static_cast<std::size_t>(std::ranges::count_if(*nets, [&](u32 one) { return driver.contains(root(one)); }));
            // One buffer over bits of both kinds would write some of its bits and not the others: refused, rather
            // than read as nothing the bits of the output.
            if (read != 0 && read != nets->size())
                unsupported(flat, "A tristate buffer drives bits of a bidirectional port and bits of an output: one buffer for each");
            if (read == 0)
                flat.outSlots = allocate(*nets, flat.pointer, per(flat));
            return;
        }
        if (!nets || nets->empty())
            unsupported(flat, "Cell type not supported: " + type);
        flat.outSlots = allocate(*nets, flat.pointer, per(flat));
    }

    /// The bits of an output that share a word.
    static std::size_t per(const Flat& flat) {
        if (flat.cell->type == "$mem_v2")
            return static_cast<std::size_t>(parameter(flat, "WIDTH", 64));
        return flat.split ? 1 : 64;
    }
    static bool        isLatch(std::string_view type) { return type == "$dlatch" || type.starts_with("$_DLATCH"); }

    /// A cell that works bit by bit is one node per word, and a node is ordered as a whole: when a bit of its output
    /// comes back to another bit of its input through other cells, the words go round though no bit does. Such cells
    /// are found here, before any word is given: those that are in a cycle of cells get one word per bit, and their bits
    /// are then ordered one by one. A cycle that remains after that is a real one.
    void findSplits() {
        constexpr auto                 none  = std::numeric_limits<u32>::max();
        const auto                     count = static_cast<u32>(cells.size());
        const auto                     combinational = [](const Flat& flat) { return outputOf(flat.cell->type) == "Y" || isLatch(flat.cell->type); };
        std::unordered_map<u32, u32>   writer;  // The cell that drives a net
        for (u32 index = 0; index < count; ++index)
            if (combinational(cells[index]))
                if (const auto* nets = find(cells[index], outputOf(cells[index].cell->type)))
                    for (const auto net : *nets)
                        writer.emplace(root(net), index);
        std::vector<std::vector<u32>> readers(count);
        for (u32 index = 0; index < count; ++index) {
            if (!combinational(cells[index]))
                continue;  // A register reads at an edge
            const auto output = outputOf(cells[index].cell->type);
            for (const auto& [name, nets] : cells[index].connections)
                if (name != output)
                    for (const auto net : nets)
                        if (const auto found = writer.find(root(net)); found != writer.end())
                            readers[found->second].push_back(index);
        }
        // The strongly connected components of the cells (Tarjan), without recursion: a design can be deep.
        std::vector<u32>                         order(count, none), low(count, 0), stack;
        std::vector<u8>                          stacked(count, 0);
        std::vector<std::pair<u32, std::size_t>> frames;
        u32                                      next = 0;
        const auto enter = [&](u32 cell) {
            order[cell] = low[cell] = next++;
            stack.push_back(cell);
            stacked[cell] = 1;
            frames.emplace_back(cell, 0);
        };
        static constexpr std::string_view bitwise[]{"$not", "$pos", "$buf", "$and", "$or", "$xor", "$xnor", "$mux", "$pmux", "$concat", "$slice"};
        for (u32 start = 0; start < count; ++start) {
            if (order[start] != none)
                continue;
            enter(start);
            while (!frames.empty()) {
                const auto cell = frames.back().first;
                if (frames.back().second < readers[cell].size()) {
                    const auto to = readers[cell][frames.back().second++];
                    if (order[to] == none)
                        enter(to);
                    else if (stacked[to])
                        low[cell] = std::min(low[cell], order[to]);
                    continue;
                }
                frames.pop_back();
                if (!frames.empty())
                    low[frames.back().first] = std::min(low[frames.back().first], low[cell]);
                if (low[cell] != order[cell])
                    continue;
                std::vector<u32> component;
                for (u32 member = none; member != cell;) {
                    member = stack.back();
                    stack.pop_back();
                    stacked[member] = 0;
                    component.push_back(member);
                }
                if (component.size() == 1 && std::ranges::find(readers[cell], cell) == readers[cell].end())
                    continue;  // Not in a cycle
                for (const auto member : component)
                    if (std::ranges::find(bitwise, std::string_view{cells[member].cell->type}) != std::end(bitwise))
                        cells[member].split = true;
            }
        }
    }

    void inputs(const Module& top, std::unordered_map<u32, u32>& bound) {
        for (const auto& declared : top.ports) {
            if (declared.direction == Direction::Output)
                continue;
            Nets nets;
            for (const auto& bit : declared.bits)
                nets.push_back(net(bit, bound));
            for (const auto slot : allocate(nets, child(child(child("/modules", top.name), "ports"), declared.name))) {
                design.inputSlot.resize(design.slots.size(), 0);
                design.inputSlot[slot] = 1;
            }
        }
    }

    // Clock primitives ----------------------------------------------------------------------------------------------
    static bool isGeneratorOutput(std::string_view port) {
        static constexpr std::string_view outputs[]{"OSCOUT", "CLKOUT", "CLKOUTP", "CLKOUTD", "CLKOUTD3", "LOCK"};
        return std::ranges::find(outputs, port) != std::end(outputs);
    }
    /// The outputs of a clock primitive are written by the owner of the design, as its input ports are.
    void generatorOutputs(const Generated& one) {
        Design::Generator made{one.cell->type, one.path, one.cell->parameters};
        for (const auto& [name, nets] : one.connections) {
            // Left unconnected, or tied to a constant that means the same.
            if (!isGeneratorOutput(name) || nets.empty() || root(nets.front()) <= undefinedNet)
                continue;
            const auto at = child(child(one.pointer, "connections"), name);
            if (nets.size() != 1)
                fail(at, "This output is one bit wide");
            const auto slot = allocate(nets, at).front();
            design.inputSlot.resize(design.slots.size(), 0);
            design.inputSlot[slot] = 1;
            made.outputs.push_back({std::string{name}, Design::Input{slot, 1}});
        }
        design.generatorList.push_back(std::move(made));
    }
    /// What the clock primitives are given, once every net has its word. The owner looks at it after each settle(): an
    /// edge of a reset is followed though no cell reads it.
    void generators() {
        for (std::size_t index = 0; index < generated.size(); ++index)
            for (const auto& [name, nets] : generated[index].connections) {
                if (isGeneratorOutput(name) || nets.empty())
                    continue;
                Design::Generator::Given given{std::string{name}, {}};
                for (const auto net : nets) {
                    const auto from = source(net);
                    given.bits.push_back({from.slot, from.bit});
                    if (from.slot != 0 && name != "CLKIN")
                        design.watched[from.slot] = 1;
                }
                design.generatorList[index].inputs.push_back(std::move(given));
            }
    }

    Design::Node& node(Op op, u32 out, u64 mask) {
        Design::Node result;
        result.op   = op;
        result.out  = out;
        result.mask = mask;
        design.nodes.push_back(result);
        return design.nodes.back();
    }
    /// Ends the node begun by node(): what it read is what it depends on.
    void done() {
        nodeReads.push_back(std::move(dependencies));
        dependencies.clear();
        slotNode[design.nodes.back().out] = static_cast<u32>(design.nodes.size() - 1);
    }

    /// `nets` at `width`: cut, or extended by its sign or by zeros.
    Nets extend(const Nets& nets, std::size_t width, bool isSigned) {
        Nets result{nets.begin(), nets.begin() + static_cast<std::ptrdiff_t>(std::min(width, nets.size()))};
        const auto fill = isSigned && !nets.empty() ? nets.back() : constZero;
        result.resize(width, fill);
        return result;
    }
    /// The bits of `nets` that go in the word `index`, of `size` bits.
    static std::span<const u32> chunk(const Nets& nets, std::size_t index, std::size_t size = 64) {
        const auto from = index * size;
        return std::span{nets}.subspan(from, std::min<std::size_t>(size, nets.size() - from));
    }
    void requireNarrow(const Flat& flat, std::initializer_list<const Nets*> ports) {
        for (const auto* nets : ports)
            if (nets->size() > 64)
                unsupported(flat, "A " + flat.cell->type + " wider than 64 bits is not supported");
    }

    /// A cell that works bit by bit, at any width: one node per word of its output.
    void bitwise(const Flat& flat, Op op, std::initializer_list<Nets> operands) {
        const auto& y = port(flat, "Y");
        for (std::size_t index = 0; index < flat.outSlots.size(); ++index) {
            auto& made         = node(op, flat.outSlots[index], maskOf(chunk(y, index, per(flat)).size()));
            Design::Operand* to[]{&made.a, &made.b, &made.c, &made.d};
            std::size_t      n = 0;
            for (const auto& nets : operands)
                *to[n++] = operand(chunk(nets, index, per(flat)));
            done();
        }
    }

    /// One bit that says whether any bit of `nets` is set (`all` false) or whether all are (`all` true), in a word of
    /// its own when `nets` is wider than a word.
    u32 reduce(const Nets& nets, bool all) {
        if (nets.size() <= 64) {
            const auto slot = newSlot();
            auto&      made = node(all ? Op::ReduceAnd : Op::ReduceOr, slot, 1);
            made.aWidth     = static_cast<u8>(nets.size());
            made.a          = operand(nets);
            done();
            return slot;
        }
        Nets parts;
        for (std::size_t index = 0; index * 64 < nets.size(); ++index) {
            const auto part = chunk(nets, index);
            parts.push_back(temporary(reduce(Nets{part.begin(), part.end()}, all)));
        }
        return reduce(parts, all);
    }
    /// A net for the bit 0 of a word that no net of the netlist names.
    u32 temporary(u32 slot) {
        const auto net = newNet();
        driver.emplace(net, Source{slot, 0});
        return net;
    }
    /// `nets` as one bit: itself when it is one bit, "any bit set" otherwise.
    Nets truth(const Nets& nets) { return nets.size() == 1 ? nets : Nets{temporary(reduce(nets, false))}; }

    void compile(Flat& flat) {
        const auto& type = flat.cell->type;
        if (type == "$_TBUF_")
            return tribuf(flat);
        if (type.starts_with("$_"))
            return gate(flat);
        const auto out = flat.outSlots.empty() ? 0 : flat.outSlots.front();
        const auto get = [&](std::string_view name) -> const Nets& { return port(flat, name); };

        if (type == "$mem_v2")
            return memory(flat);
        if (type == "$tribuf")
            return tribuf(flat);
        if (type == "$dlatch")
            return latch(flat, isSet(flat, "EN_POLARITY"));
        if (outputOf(type) == "Q")
            return registers(flat);

        const auto& y = get("Y");
        const auto aSigned = isSet(flat, "A_SIGNED"), bSigned = isSet(flat, "B_SIGNED");

        if (type == "$not" || type == "$pos" || type == "$buf")
            return bitwise(flat, type == "$not" ? Op::Not : Op::Buf, {extend(get("A"), y.size(), aSigned)});
        if (type == "$and" || type == "$or" || type == "$xor" || type == "$xnor") {
            const auto op = type == "$and" ? Op::And : type == "$or" ? Op::Or : type == "$xor" ? Op::Xor : Op::Xnor;
            return bitwise(flat, op, {extend(get("A"), y.size(), aSigned && bSigned), extend(get("B"), y.size(), aSigned && bSigned)});
        }
        if (type == "$mux") {
            const auto& s = get("S");
            if (s.size() != 1)
                unsupported(flat, "The choice of a $mux is one bit");
            const auto a = extend(get("A"), y.size(), false), b = extend(get("B"), y.size(), false);
            for (std::size_t index = 0; index < flat.outSlots.size(); ++index) {
                auto& made  = node(Op::Mux, flat.outSlots[index], maskOf(chunk(y, index, per(flat)).size()));
                made.a      = operand(chunk(a, index, per(flat)));
                made.b      = operand(chunk(b, index, per(flat)));
                made.select = reads(s.front());
                done();
            }
            return;
        }
        if (type == "$pmux") {
            const auto& s = get("S");
            const auto& b = get("B");
            const auto  a = extend(get("A"), y.size(), false);
            if (b.size() != y.size() * s.size())
                unsupported(flat, "The choices of a $pmux are as wide as its output, one per bit of its selection");
            for (std::size_t index = 0; index < flat.outSlots.size(); ++index) {
                const auto width = chunk(y, index, per(flat)).size();
                auto&      made  = node(Op::Pmux, flat.outSlots[index], maskOf(width));
                made.a           = operand(chunk(a, index, per(flat)));
                made.extra       = static_cast<u32>(design.choices.size());
                made.extraCount  = static_cast<u32>(s.size());
                for (std::size_t choice = 0; choice < s.size(); ++choice) {
                    const auto from = choice * y.size() + index * per(flat);
                    design.choices.push_back({reads(s[choice]), operand(std::span{b}.subspan(from, width))});
                }
                done();
            }
            return;
        }
        if (type == "$bmux") {
            const auto& a = get("A");
            const auto& s = get("S");
            if (s.size() > 16 || a.size() != (y.size() << s.size()))
                unsupported(flat, "A $bmux chooses among 2^S values as wide as its output, S of 16 bits at most");
            for (std::size_t index = 0; index < flat.outSlots.size(); ++index) {
                const auto width = chunk(y, index).size();
                auto&      made  = node(Op::Bmux, flat.outSlots[index], maskOf(width));
                made.b           = operand(s);
                made.extra       = static_cast<u32>(design.choices.size());
                made.extraCount  = u32{1} << s.size();
                for (std::size_t choice = 0; choice < (std::size_t{1} << s.size()); ++choice)
                    design.choices.push_back({{}, operand(std::span{a}.subspan(choice * y.size() + index * 64, width))});
                done();
            }
            return;
        }
        if (type == "$concat") {
            auto all = get("A");
            all.insert(all.end(), get("B").begin(), get("B").end());
            return bitwise(flat, Op::Buf, {extend(all, y.size(), false)});
        }
        if (type == "$slice") {
            const auto& a      = get("A");
            const auto  offset = parameter(flat, "OFFSET", 0);
            if (offset > a.size() || y.size() > a.size() - offset)
                unsupported(flat, "The slice goes beyond its input");
            return bitwise(flat, Op::Buf, {Nets{a.begin() + static_cast<std::ptrdiff_t>(offset), a.begin() + static_cast<std::ptrdiff_t>(offset + y.size())}});
        }
        if (type == "$lut") {
            const auto& a = get("A");
            if (a.size() > 16 || y.size() != 1)
                unsupported(flat, "A $lut has 16 inputs at most and one output");
            auto& made      = node(Op::Lut, out, 1);
            made.a          = operand(a);
            made.extra      = static_cast<u32>(design.tables.size());
            const auto size = std::size_t{1} << a.size();
            for (std::size_t from = 0; from < size; from += 64)
                design.tables.push_back(slice(flat, "LUT", from, std::min<std::size_t>(64, size - from)));
            done();
            return;
        }

        // Everything below writes one word.
        if (type == "$reduce_and" || type == "$reduce_or" || type == "$reduce_bool" || type == "$logic_not" || type == "$reduce_xor" || type == "$reduce_xnor") {
            requireNarrow(flat, {&y});
            const auto& a = get("A");
            if (type == "$reduce_xor" || type == "$reduce_xnor") {
                requireNarrow(flat, {&a});
                auto& made  = node(type == "$reduce_xor" ? Op::ReduceXor : Op::ReduceXnor, out, 1);
                made.a      = operand(a);
                made.aWidth = static_cast<u8>(a.size());
                return done();
            }
            const auto all = type == "$reduce_and";
            if (a.size() <= 64) {
                auto& made  = node(all ? Op::ReduceAnd : type == "$logic_not" ? Op::LogicNot : Op::ReduceOr, out, 1);
                made.a      = operand(a);
                made.aWidth = static_cast<u8>(a.size());
                return done();
            }
            const auto bit  = Nets{temporary(reduce(a, all))};
            auto&      made = node(type == "$logic_not" ? Op::LogicNot : Op::Buf, out, 1);
            made.a          = operand(bit);
            return done();
        }
        if (type == "$logic_and" || type == "$logic_or") {
            requireNarrow(flat, {&y});
            // Up to a word, "any bit set" is read from the operand itself.
            const auto a = get("A").size() <= 64 ? get("A") : truth(get("A")), b = get("B").size() <= 64 ? get("B") : truth(get("B"));
            auto&      made = node(type == "$logic_and" ? Op::LogicAnd : Op::LogicOr, out, 1);
            made.a          = operand(a);
            made.b          = operand(b);
            return done();
        }
        if (type == "$eq" || type == "$ne" || type == "$eqx" || type == "$nex") {
            // Equal at any width: no bit of the difference is set.
            requireNarrow(flat, {&y});
            const auto width = std::max(get("A").size(), get("B").size());
            const auto a = extend(get("A"), width, aSigned && bSigned), b = extend(get("B"), width, aSigned && bSigned);
            const auto equal = type == "$eq" || type == "$eqx";
            if (width <= 64) {
                auto& made = node(equal ? Op::Eq : Op::Ne, out, 1);
                made.a     = operand(a);
                made.b     = operand(b);
                return done();
            }
            Nets differences;
            for (std::size_t index = 0; index * 64 < width; ++index) {
                const auto slot = newSlot();
                auto&      made = node(Op::Xor, slot, maskOf(chunk(a, index).size()));
                made.a          = operand(chunk(a, index));
                made.b          = operand(chunk(b, index));
                done();
                for (std::size_t bit = 0; bit < chunk(a, index).size(); ++bit) {
                    const auto net = newNet();
                    driver.emplace(net, Source{slot, static_cast<u8>(bit)});
                    differences.push_back(net);
                }
            }
            const auto any  = Nets{temporary(reduce(differences, false))};
            auto&      made = node(equal ? Op::LogicNot : Op::Buf, out, 1);
            made.a          = operand(any);
            return done();
        }

        struct Arithmetic {
            std::string_view type;
            Op               op;
            bool             binary;
        };
        static constexpr Arithmetic table[]{
            {"$neg", Op::Neg, false},    {"$add", Op::Add, true},           {"$sub", Op::Sub, true},           {"$mul", Op::Mul, true},
            {"$div", Op::Div, true},     {"$mod", Op::Mod, true},           {"$divfloor", Op::DivFloor, true}, {"$modfloor", Op::ModFloor, true},
            {"$shl", Op::Shl, true},     {"$sshl", Op::Shl, true},          {"$shr", Op::Shr, true},           {"$sshr", Op::Sshr, true},
            {"$shift", Op::Shift, true}, {"$shiftx", Op::Shift, true},      {"$lt", Op::Lt, true},             {"$le", Op::Le, true},
            {"$ge", Op::Ge, true},       {"$gt", Op::Gt, true},
        };
        const auto found = std::ranges::find(table, std::string_view{type}, &Arithmetic::type);
        if (found == std::end(table))
            unsupported(flat, "Cell type not supported: " + type);
        const auto& a = get("A");
        const Nets  none;
        const auto& b = found->binary ? get("B") : none;
        requireNarrow(flat, {&a, &b, &y});
        const auto shift = found->op == Op::Shl || found->op == Op::Shr || found->op == Op::Sshr || found->op == Op::Shift;
        auto&      made  = node(found->op, out, maskOf(y.size()));
        made.a           = operand(a);
        made.b           = operand(b);
        made.aWidth      = static_cast<u8>(a.size());
        made.bWidth      = static_cast<u8>(b.size());
        // A shift extends its data by its own sign and reads its amount as it is declared; the others are signed when
        // both operands are. An undefined bit shifted in by $shiftx reads 0: its data is never extended.
        made.aSigned    = type == "$shiftx" ? false : shift || !found->binary ? aSigned : aSigned && bSigned;
        made.bSigned    = shift ? (found->op == Op::Shift && bSigned) : aSigned && bSigned;
        made.signedOp   = aSigned && bSigned;
        made.shiftWidth = static_cast<u8>(std::max(a.size(), y.size()));
        done();
    }

    // Registers -----------------------------------------------------------------------------------------------------
    struct Controls {
        bool   clockPolarity{true};
        u32    clock{constZero};
        bool   hasEnable{false}, enablePolarity{true};
        u32    enable{constZero};
        bool   hasSyncReset{false}, syncResetPolarity{true}, enableOverReset{false};
        u32    syncReset{constZero};
        bool   hasAsyncReset{false}, asyncResetPolarity{true};
        u32    asyncReset{constZero};
    };
    static u32 one(const Flat& flat, std::string_view name) {
        const auto& nets = port(flat, name);
        if (nets.size() != 1)
            unsupported(flat, "The port " + std::string{name} + " is one bit");
        return nets.front();
    }
    /// The registers of a cell: one per word. `resetValue(from, width)` gives the bits of its reset value.
    template <typename ResetValue>
    void makeRegisters(const Flat& flat, const Controls& controls, ResetValue resetValue) {
        const auto& d = port(flat, "D");
        const auto& q = port(flat, "Q");
        if (d.size() != q.size())
            unsupported(flat, "The data of a register is as wide as its output");
        for (std::size_t index = 0; index < flat.outSlots.size(); ++index) {
            const auto        width = chunk(q, index).size();
            Design::Register made;
            made.q    = flat.outSlots[index];
            made.mask = maskOf(width);
            made.d    = operand(chunk(d, index));
            if (controls.hasEnable) {
                made.hasEnable      = true;
                made.enablePolarity = controls.enablePolarity;
                made.enable         = reads(controls.enable);
            }
            if (controls.hasSyncReset) {
                made.hasSyncReset      = true;
                made.syncResetPolarity = controls.syncResetPolarity;
                made.enableOverReset   = controls.enableOverReset;
                made.syncReset         = reads(controls.syncReset);
                made.syncResetValue    = resetValue(index * 64, width);
            }
            if (controls.hasAsyncReset) {
                made.hasAsyncReset      = true;
                made.asyncResetPolarity = controls.asyncResetPolarity;
                made.asyncReset         = reads(controls.asyncReset);
                made.asyncResetValue    = resetValue(index * 64, width);
            }
            const auto clock = reads(controls.clock);
            place(made, clock, controls.clockPolarity, width);
        }
    }
    Design::ClockDomain& domainOf(Source clock) {
        auto domain = std::ranges::find(design.clockDomains, clock, &Design::ClockDomain::clock);
        if (domain == design.clockDomains.end())
            domain = design.clockDomains.insert(domain, Design::ClockDomain{clock, false, {}, {}, {}, {}, {}, {}});
        return *domain;
    }
    /// Adds a register of `width` bits to the design: to its clock, and to the signal that resets it without one.
    void place(const Design::Register& made, Source clock, bool clockPolarity, std::size_t width) {
        dependencies.clear();  // A register reads at the edge: it orders nothing
        const auto id = static_cast<u32>(design.registers.size());
        design.registers.push_back(made);
        registerSlot.emplace(made.q, id);
        design.stats.registers += width;
        auto& domain = domainOf(clock);
        (clockPolarity ? domain.rising : domain.falling).push_back(id);
        if (made.hasAsyncReset) {
            auto async = std::ranges::find_if(design.asyncDomains, [&](const auto& candidate) {
                return candidate.signal == made.asyncReset && candidate.polarity == made.asyncResetPolarity;
            });
            if (async == design.asyncDomains.end())
                async = design.asyncDomains.insert(async, Design::AsyncDomain{made.asyncReset, made.asyncResetPolarity, {}});
            async->registers.push_back(id);
        }
    }

    /// A memory Yosys collected in one cell: its content, its read ports (clocked, or at once) and its write ports.
    void memory(const Flat& flat) {
        const auto width = parameter(flat, "WIDTH", 0), size = parameter(flat, "SIZE", 0), offset = parameter(flat, "OFFSET", 0);
        const auto abits = parameter(flat, "ABITS", 0), readPorts = parameter(flat, "RD_PORTS", 0), writePorts = parameter(flat, "WR_PORTS", 0);
        if (size == 0 || size > (u64{1} << 24))
            unsupported(flat, "A memory has 1 to 16 777 216 words");
        if (abits == 0 || abits > 32 || readPorts > 1024 || writePorts > 1024)
            unsupported(flat, "A memory has addresses of 1 to 32 bits, and at most 1024 ports of each kind");
        for (u64 index = 0; index < std::max(readPorts, writePorts); ++index)
            if (slice(flat, "RD_WIDE_CONTINUATION", index, 1) != 0 || slice(flat, "WR_WIDE_CONTINUATION", index, 1) != 0)
                unsupported(flat, "A port of a memory wider than its words is not supported");
        const auto bits = [&](std::string_view name, u64 expected) -> const Nets& {
            const auto& nets = port(flat, name);
            if (nets.size() != expected)
                unsupported(flat, "The port " + std::string{name} + " of this memory is " + std::to_string(expected) + " bits wide");
            return nets;
        };
        const auto& readAddress  = bits("RD_ADDR", readPorts * abits);
        const auto& readClock    = bits("RD_CLK", readPorts);
        const auto& readEnable   = bits("RD_EN", readPorts);
        const auto& readReset    = bits("RD_SRST", readPorts);
        const auto& readClear    = bits("RD_ARST", readPorts);
        const auto& writeAddress = bits("WR_ADDR", writePorts * abits);
        const auto& writeData    = bits("WR_DATA", writePorts * width);
        const auto& writeEnable  = bits("WR_EN", writePorts * width);
        const auto& writeClock   = bits("WR_CLK", writePorts);
        (void)bits("RD_DATA", readPorts * width);

        const auto id = static_cast<u32>(design.memoryList.size());
        // "\\ram" is how Yosys writes the name the source gave; the cell has it too, with the path of its instance.
        design.memoryList.push_back({flat.path, static_cast<u32>(width), static_cast<u32>(size), offset & maskOf(abits), static_cast<u32>(abits)});
        std::vector<u64> words(size);
        for (u64 word = 0; word < size; ++word)
            words[word] = slice(flat, "INIT", word * width, width);  // An undefined bit reads 0
        design.memoryInitial.push_back(words);
        design.memoryWords.push_back(std::move(words));
        design.memoryReaders.emplace_back();
        design.stats.memoryBits += size * width;

        const auto part       = [](const Nets& nets, u64 index, u64 length) { return std::span{nets}.subspan(index * length, length); };
        const auto firstWrite = static_cast<u32>(design.memoryWrites.size());
        for (u64 index = 0; index < writePorts; ++index) {
            if (slice(flat, "WR_CLK_ENABLE", index, 1) == 0)
                unsupported(flat, "A memory written without a clock is not supported");
            design.memoryWrites.push_back({id, operand(part(writeAddress, index, abits)), operand(part(writeData, index, width)), operand(part(writeEnable, index, width))});
            const auto clock = reads(writeClock[index]);
            dependencies.clear();  // A write happens at the edge: it orders nothing
            auto& domain = domainOf(clock);
            (slice(flat, "WR_CLK_POLARITY", index, 1) != 0 ? domain.risingWrites : domain.fallingWrites).push_back(firstWrite + static_cast<u32>(index));
        }
        for (u64 index = 0; index < readPorts; ++index) {
            const auto address = part(readAddress, index, abits);
            if (slice(flat, "RD_CLK_ENABLE", index, 1) == 0) {
                // Read at once: a node, which the writes of the memory make dirty.
                auto& made = node(Op::MemoryRead, flat.outSlots[index], maskOf(width));
                made.a     = operand(address);
                made.extra = id;
                done();
                continue;
            }
            Design::Register made;
            made.q                 = flat.outSlots[index];
            made.mask              = maskOf(width);
            made.memory            = id;
            made.address           = operand(address);
            made.initial           = slice(flat, "RD_INIT_VALUE", index * width, width);
            made.hasEnable         = true;
            made.enable            = reads(readEnable[index]);
            made.hasSyncReset      = true;
            made.syncReset         = reads(readReset[index]);
            made.syncResetValue    = slice(flat, "RD_SRST_VALUE", index * width, width);
            made.enableOverReset   = slice(flat, "RD_CE_OVER_SRST", index, 1) != 0;
            // A reset that is tied low is none: no signal to watch at each round.
            if (root(readClear[index]) != constZero) {
                made.hasAsyncReset   = true;
                made.asyncReset      = reads(readClear[index]);
                made.asyncResetValue = slice(flat, "RD_ARST_VALUE", index * width, width);
            }
            made.transparentFirst = static_cast<u32>(design.transparent.size());
            for (u64 write = 0; write < writePorts; ++write)
                if (slice(flat, "RD_TRANSPARENCY_MASK", index * writePorts + write, 1) != 0)
                    design.transparent.push_back(firstWrite + static_cast<u32>(write));
            made.transparentCount = static_cast<u32>(design.transparent.size()) - made.transparentFirst;
            const auto clock      = reads(readClock[index]);
            place(made, clock, slice(flat, "RD_CLK_POLARITY", index, 1) != 0, width);
        }
    }
    void registers(const Flat& flat) {
        const auto& type = flat.cell->type;
        Controls    controls;
        controls.clockPolarity = isSet(flat, "CLK_POLARITY");
        controls.clock         = one(flat, "CLK");
        if (type == "$dffe" || type == "$adffe" || type == "$sdffe" || type == "$sdffce") {
            controls.hasEnable      = true;
            controls.enablePolarity = isSet(flat, "EN_POLARITY");
            controls.enable         = one(flat, "EN");
        }
        if (type == "$sdff" || type == "$sdffe" || type == "$sdffce") {
            controls.hasSyncReset      = true;
            controls.syncResetPolarity = isSet(flat, "SRST_POLARITY");
            controls.syncReset         = one(flat, "SRST");
            controls.enableOverReset   = type == "$sdffce";
        }
        if (type == "$adff" || type == "$adffe") {
            controls.hasAsyncReset      = true;
            controls.asyncResetPolarity = isSet(flat, "ARST_POLARITY");
            controls.asyncReset         = one(flat, "ARST");
        }
        const auto name = controls.hasAsyncReset ? "ARST_VALUE" : "SRST_VALUE";
        makeRegisters(flat, controls, [&](std::size_t from, std::size_t width) { return slice(flat, name, from, width); });
    }
    void latch(const Flat& flat, bool polarity) {
        const auto& d = port(flat, "D");
        const auto& q = port(flat, "Q");
        if (d.size() != q.size())
            unsupported(flat, "The data of a latch is as wide as its output");
        const auto enable = one(flat, flat.cell->type.starts_with("$_") ? "E" : "EN");
        for (std::size_t index = 0; index < flat.outSlots.size(); ++index) {
            const auto width = chunk(q, index).size();
            auto&      made  = node(Op::Latch, flat.outSlots[index], maskOf(width));
            made.a           = operand(chunk(d, index));
            made.select      = reads(enable);
            made.polarity    = polarity;
            design.latchInitial.emplace_back(made.out, 0);
            design.stats.latches += width;
            done();
        }
    }

    /// The gates of Yosys, one bit each: "$_AND_", "$_DFFE_PN0P_"…
    void gate(const Flat& flat) {
        const auto& type = flat.cell->type;
        if (port(flat, outputOf(type)).size() != 1)
            unsupported(flat, "The output of a gate is one bit");
        struct Gate {
            std::string_view type;
            Op               op;
            int              inputs;
        };
        static constexpr Gate gates[]{
            {"$_BUF_", Op::Buf, 1},     {"$_NOT_", Op::Not, 1},   {"$_AND_", Op::And, 2},   {"$_NAND_", Op::Nand, 2},     {"$_OR_", Op::Or, 2},
            {"$_NOR_", Op::Nor, 2},     {"$_XOR_", Op::Xor, 2},   {"$_XNOR_", Op::Xnor, 2}, {"$_ANDNOT_", Op::AndNot, 2}, {"$_ORNOT_", Op::OrNot, 2},
            {"$_AOI3_", Op::Aoi3, 3},   {"$_OAI3_", Op::Oai3, 3}, {"$_AOI4_", Op::Aoi4, 4}, {"$_OAI4_", Op::Oai4, 4},
        };
        if (const auto found = std::ranges::find(gates, std::string_view{type}, &Gate::type); found != std::end(gates)) {
            static constexpr std::string_view names[]{"A", "B", "C", "D"};
            auto&                             made = node(found->op, flat.outSlots.front(), 1);
            Design::Operand*                  to[]{&made.a, &made.b, &made.c, &made.d};
            for (int index = 0; index < found->inputs; ++index)
                *to[index] = operand(Nets{one(flat, names[index])});
            return done();
        }
        if (type == "$_MUX_" || type == "$_NMUX_") {
            auto& made  = node(type == "$_MUX_" ? Op::Mux : Op::Nmux, flat.outSlots.front(), 1);
            made.a      = operand(Nets{one(flat, "A")});
            made.b      = operand(Nets{one(flat, "B")});
            made.select = reads(one(flat, "S"));
            return done();
        }
        // "$_DFF_P_", "$_DFFE_PN_", "$_DFF_PN0_", "$_DFFE_PN0P_", "$_SDFF_PN0_", "$_SDFFE_PN0P_", "$_SDFFCE_PN0P_", "$_DLATCH_P_":
        // the letters after the name are the polarities of the clock, of the reset and of the enable, and the reset value.
        const auto end  = type.rfind('_');
        const auto from = type.rfind('_', end - 1);
        if (end == std::string::npos || from == std::string::npos || from < 2)
            unsupported(flat, "Cell type not supported: " + type);
        const auto family = std::string_view{type}.substr(2, from - 2);
        const auto code   = std::string_view{type}.substr(from + 1, end - from - 1);
        const auto letter = [&](std::size_t index) {
            if (index >= code.size() || (code[index] != 'P' && code[index] != 'N'))
                unsupported(flat, "Cell type not supported: " + type);
            return code[index] == 'P';
        };
        if (family == "DLATCH" && code.size() == 1)
            return latch(flat, letter(0));
        Controls controls;
        bool     resetValue = false;
        const auto reset    = [&](bool asynchronous) {
            if (code.size() < 3 || (code[2] != '0' && code[2] != '1'))
                unsupported(flat, "Cell type not supported: " + type);
            resetValue = code[2] == '1';
            if (asynchronous) {
                controls.hasAsyncReset      = true;
                controls.asyncResetPolarity = letter(1);
                controls.asyncReset         = one(flat, "R");
            } else {
                controls.hasSyncReset      = true;
                controls.syncResetPolarity = letter(1);
                controls.syncReset         = one(flat, "R");
            }
        };
        const auto enable = [&](std::size_t index) {
            controls.hasEnable      = true;
            controls.enablePolarity = letter(index);
            controls.enable         = one(flat, "E");
        };
        if (family == "DFF" && code.size() == 1) {
        } else if (family == "DFFE" && code.size() == 2)
            enable(1);
        else if (family == "DFF" && code.size() == 3)
            reset(true);
        else if (family == "DFFE" && code.size() == 4) {
            reset(true);
            enable(3);
        } else if (family == "SDFF" && code.size() == 3)
            reset(false);
        else if ((family == "SDFFE" || family == "SDFFCE") && code.size() == 4) {
            reset(false);
            enable(3);
            controls.enableOverReset = family == "SDFFCE";
        } else
            unsupported(flat, "Cell type not supported: " + type);
        controls.clockPolarity = letter(0);
        controls.clock         = one(flat, "C");
        makeRegisters(flat, controls, [&](std::size_t, std::size_t) { return u64{resetValue}; });
    }

    // Tristate buffers ----------------------------------------------------------------------------------------------
    /// The output of a tristate buffer is a pin, which the owner of the design drives or releases: what it is given
    /// and what enables it are remembered for the bit of the port its output is (ports()). On an output port, the
    /// design itself may read that output: it reads what is driven, and 0 when the pin is released.
    void tribuf(const Flat& flat) {
        const auto& a  = port(flat, "A");
        const auto& en = port(flat, flat.cell->type == "$_TBUF_" ? "E" : "EN");  // The gate Yosys maps it to names it E
        const auto& y  = port(flat, "Y");
        if (en.size() != 1 || a.size() != y.size())
            unsupported(flat, "A tristate buffer has one enable, and an input as wide as its output");
        for (std::size_t index = 0; index < y.size(); ++index)
            buffers.push_back({root(y[index]), source(a[index]), source(en.front()), &flat, false, !flat.outSlots.empty()});
        if (!flat.outSlots.empty())
            bitwise(flat, Op::And, {a, Nets(y.size(), en.front())});
    }
    /// Gives each tristate buffer the bit of the port it drives: a bidirectional port first, else an output that
    /// nothing else drives. One that drives no port, or a bit another buffer drives, is refused.
    void tristatePorts(const Module& top, std::unordered_map<u32, u32>& bound) {
        for (auto& buffer : buffers) {
            for (const bool bidirectional : {true, false}) {
                for (std::size_t index = 0; index < top.ports.size() && !buffer.placed; ++index) {
                    const auto& declared = top.ports[index];
                    if (declared.direction != (bidirectional ? Direction::Inout : Direction::Output))
                        continue;
                    for (std::size_t position = 0; position < declared.bits.size(); ++position) {
                        const auto where = root(net(declared.bits[position], bound));
                        // An output that another cell drives is not this buffer's; one that this buffer writes is.
                        if (where != buffer.net || (!bidirectional && driver.contains(where) && !buffer.written))
                            continue;
                        auto& bits = design.portTristates[index];
                        bits.resize(declared.bits.size(), 0);
                        if (bits[position] != 0)
                            unsupported(*buffer.cell, "Two tristate buffers drive the same bit of the port " + declared.name);
                        design.tristates.push_back({buffer.value, buffer.enable});
                        bits[position] = static_cast<u32>(design.tristates.size());
                        ++design.stats.releasableBits;
                        buffer.placed = true;
                        break;
                    }
                }
            }
            if (!buffer.placed)
                unsupported(*buffer.cell, "A tristate buffer drives a pin: its output is a port of the top, bidirectional or output (high impedance has no meaning inside the design)");
        }
    }

    // Names ---------------------------------------------------------------------------------------------------------
    Design::Bits bitsOf(const Nets& nets) {
        const auto undriven = design.stats.undrivenBits, undefined = design.stats.undefinedBits;
        Design::Bits result;
        for (const auto net : nets)
            result.bits.push_back(source(net));
        // A name of a net nothing drives is not a bit read by the design.
        design.stats.undrivenBits  = undriven;
        design.stats.undefinedBits = undefined;
        return result;
    }
    void ports(const Module& top, std::unordered_map<u32, u32>& bound) {
        for (const auto& declared : top.ports) {
            Nets nets;
            for (const auto& bit : declared.bits)
                nets.push_back(net(bit, bound));
            design.portList.push_back({declared.name, declared.direction, static_cast<u32>(nets.size()), declared.isSigned, declared.offset, declared.upto, {}});
            design.portBits.push_back(bitsOf(nets));
            portNets.push_back(std::move(nets));
        }
        design.portTristates.assign(design.portList.size(), {});
        tristatePorts(top, bound);
    }
    void names() {
        for (const auto& named : signalNames) {
            design.signalList.push_back({named.name, static_cast<u32>(named.nets.size()), named.hidden});
            design.signalBits.push_back(bitsOf(named.nets));
        }
        // A port is the signal of its name on its very nets: what a pin does is followed as the signals inside are.
        // Yosys names the nets of every port; a netlist written otherwise may not, and the port is then a signal all
        // the same. One that gives the name of a port to other nets leaves that port without a signal: a name is one
        // signal.
        for (std::size_t port = 0; port < design.portList.size(); ++port) {
            const auto named = std::ranges::find(signalNames, design.portList[port].name, &Named::name);
            if (named == signalNames.end()) {
                design.portList[port].signal = design.signalList.size();
                design.signalList.push_back({design.portList[port].name, design.portList[port].width, false});
                design.signalBits.push_back(design.portBits[port]);
            } else if (named->nets == portNets[port]) {
                design.portList[port].signal = static_cast<std::size_t>(named - signalNames.begin());
            }
        }
    }
    void initialValues() {
        for (const auto& [net, value] : initial) {
            const auto found = driver.find(root(net));
            if (found == driver.end())
                continue;
            if (!value)
                continue;
            if (const auto owner = registerSlot.find(found->second.slot); owner != registerSlot.end())
                design.registers[owner->second].initial |= u64{1} << found->second.bit;
            else if (const auto latch = std::ranges::find(design.latchInitial, found->second.slot, &std::pair<u32, u64>::first); latch != design.latchInitial.end())
                latch->second |= u64{1} << found->second.bit;
        }
    }

    // Order ---------------------------------------------------------------------------------------------------------
    /// Sorts the nodes so that each comes after those that write what it reads, and lists who reads each word.
    void order() {
        const auto count = design.nodes.size();
        std::vector<std::vector<u32>> readers(design.slots.size());
        std::vector<u32>              waiting(count, 0);
        for (u32 index = 0; index < count; ++index) {
            auto& reads = nodeReads[index];
            std::ranges::sort(reads);
            reads.erase(std::unique(reads.begin(), reads.end()), reads.end());
            for (const auto slot : reads) {
                readers[slot].push_back(index);
                // A cell that reads what it writes waits for itself, and is a loop: so is a latch whose data is its own
                // output, which goes round while it is open. (A latch keeps its value without reading it as an operand.)
                if (slotNode[slot] != noNode)
                    ++waiting[index];
            }
        }
        std::vector<u32> sorted, ready;
        sorted.reserve(count);
        for (u32 index = 0; index < count; ++index)
            if (waiting[index] == 0)
                ready.push_back(index);
        while (!ready.empty()) {
            const auto index = ready.back();
            ready.pop_back();
            sorted.push_back(index);
            for (const auto reader : readers[design.nodes[index].out])
                if (reader != index && --waiting[reader] == 0)
                    ready.push_back(reader);
        }
        if (sorted.size() != count)
            fail("/modules/" + design.topName, "The design has a combinational loop: an output of a cell reaches one of its inputs through no register");

        std::vector<u32> position(count);
        for (u32 place = 0; place < count; ++place)
            position[sorted[place]] = place;
        std::vector<Design::Node> placed(count);
        for (u32 index = 0; index < count; ++index)
            placed[position[index]] = design.nodes[index];
        design.nodes = std::move(placed);
        design.readersOf.assign(design.slots.size(), {});
        for (std::size_t slot = 0; slot < readers.size(); ++slot) {
            design.readersOf[slot].fanFirst = static_cast<u32>(design.fanout.size());
            for (const auto reader : readers[slot])
                design.fanout.push_back(position[reader]);
            std::sort(design.fanout.begin() + design.readersOf[slot].fanFirst, design.fanout.end());
            design.readersOf[slot].fanCount = static_cast<u32>(readers[slot].size());
        }
        design.dirty.assign(count, 0);
        for (u32 index = 0; index < count; ++index)
            if (design.nodes[index].op == Op::MemoryRead)
                design.memoryReaders[design.nodes[index].extra].push_back(index);
    }

    const Netlist&                   netlist;
    const Netlist*                   primitives;     ///< The primitives of the vendor of the chip, when it has some
    std::span<const std::string> clockPrimitives;  ///< The cells that make clocks: see Design::Generator
    std::vector<Generated>       generated;
    Design&                          design;
    std::vector<u32>                 parent;         ///< Union of the nets that are one
    std::vector<u32>                 slotNode;       ///< The node that writes each word, or none
    /// A bit of the output of a tristate buffer: its net, what it is given and what enables it.
    struct Buffer {
        u32         net{0};
        Source      value{};
        Source      enable{};
        const Flat* cell{nullptr};
        bool        placed{false};
        bool        written{false};  ///< The buffer writes its net itself: an output the design reads (see outputs())
    };
    std::vector<Buffer>              buffers;
    std::vector<Flat>                cells;
    std::vector<Named>               signalNames;
    std::vector<Nets>                portNets;  ///< The nets of each port of the top, as those of the names are
    std::vector<std::pair<u32, bool>> initial;       ///< The `init` of the signals, bit by bit
    std::unordered_map<u32, Source>  driver;         ///< Where the root of a net lives
    std::unordered_map<u32, u32>     registerSlot;   ///< The register that owns a word
    std::vector<u32>                 dependencies;   ///< The words read since the last node
    std::vector<std::vector<u32>>    nodeReads;
};

std::expected<Design, DescriptionError> Design::build(const Netlist& netlist, std::string_view top, const Netlist* primitives,
                                                      std::span<const std::string> clockPrimitives) {
    try {
        Design design;
        Builder{netlist, design, primitives, clockPrimitives}.build(top);
        design.followRegisters();
        design.reset();
        return design;
    } catch (const DescriptionError& error) {
        return std::unexpected{error};
    }
}

std::expected<Design, DescriptionError> Design::parse(std::string_view json, std::string_view top, const Netlist* primitives, std::span<const std::string> clockPrimitives) {
    return Netlist::parse(json).and_then([&](const Netlist& netlist) { return build(netlist, top, primitives, clockPrimitives); });
}

std::optional<Design::PortBit> Design::portOf(Net net) const noexcept {
    if (constant(net) || !inputSlot[net.slot])
        return std::nullopt;
    for (std::size_t port = 0; port < portList.size(); ++port)
        if (portList[port].direction != Direction::Output)
            for (std::size_t index = 0; index < portBits[port].bits.size(); ++index)
                if (portBits[port].bits[index] == Source{net.slot, net.bit})
                    return PortBit{port, static_cast<u32>(index)};
    return std::nullopt;
}

std::optional<Design::GeneratorOutput> Design::generatorOf(Net net) const noexcept {
    for (std::size_t index = 0; index < generatorList.size(); ++index)
        for (std::size_t output = 0; output < generatorList[index].outputs.size(); ++output)
            if (generatorList[index].outputs[output].input.slot == net.slot)
                return GeneratorOutput{index, output};
    return std::nullopt;
}

std::optional<std::size_t> Design::findPort(std::string_view name) const noexcept {
    const auto found = std::ranges::find(portList, name, &Port::name);
    return found == portList.end() ? std::nullopt : std::optional{static_cast<std::size_t>(found - portList.begin())};
}

std::optional<std::size_t> Design::findSignal(std::string_view name) const noexcept {
    const auto found = std::ranges::find(signalList, name, &Signal::name);
    return found == signalList.end() ? std::nullopt : std::optional{static_cast<std::size_t>(found - signalList.begin())};
}

std::optional<u32> Design::position(std::size_t port, int index) const noexcept {
    if (port >= portList.size())
        return std::nullopt;
    // `[7:4]` lists its bits from 4 up; `[0:3]` lists them from 3 down.
    const auto& declared = portList[port];
    const auto  width    = static_cast<long long>(declared.width);
    const auto  place    = declared.upto ? declared.offset + width - 1 - index : static_cast<long long>(index) - declared.offset;
    return place >= 0 && place < width ? std::optional{static_cast<u32>(place)} : std::nullopt;
}

u64 Design::read(const Operand& operand) const noexcept {
    auto        value = operand.constant;
    const auto* piece = pieces.data() + operand.first;
    // Most operands are bits of one word: no loop for them.
    if (operand.count == 1)
        return value | (((slots[piece->slot] >> piece->from) & piece->mask) << piece->to);
    for (u32 index = 0; index < operand.count; ++index, ++piece)
        value |= ((slots[piece->slot] >> piece->from) & piece->mask) << piece->to;
    return value;
}

u64 Design::read(const Bits& bits) const noexcept {
    u64 value = 0;
    for (std::size_t index = 0; index < bits.bits.size() && index < 64; ++index)
        value |= u64{bit(bits.bits[index])} << index;
    return value;
}

bool Design::write(u32 slot, u64 value) noexcept {
    if (slots[slot] == value)
        return false;
    slots[slot] = value;
    if (watched[slot])
        changed = true;
    markDue(slot);
    // Through locals: a write to a byte of `dirty` could be one to any member, which would all be read again.
    const auto& reads  = readersOf[slot];
    const auto* reader = fanout.data() + reads.fanFirst;
    const auto* last   = reader + reads.fanCount;
    auto* const marks  = dirty.data();
    auto        from = dirtyFrom, to = dirtyTo;
    for (; reader != last; ++reader) {
        marks[*reader] = 1;
        from           = std::min(from, *reader);
        to             = std::max(to, *reader + 1);
    }
    dirtyFrom = from;
    dirtyTo   = to;
    return true;
}

void Design::drive(std::size_t port, u32 index, bool level) noexcept {
    if (port >= portBits.size() || index >= portBits[port].bits.size())
        return;
    // An output that is an input under another name lives in the word of that input: the direction tells them apart.
    const auto source = portBits[port].bits[index];
    if (portList[port].direction == Direction::Output || !inputSlot[source.slot])
        return;
    const auto mask = u64{1} << source.bit;
    (void)write(source.slot, level ? slots[source.slot] | mask : slots[source.slot] & ~mask);
}

void Design::set(std::size_t port, u64 value) noexcept {
    if (port >= portBits.size())
        return;
    for (u32 index = 0; index < portBits[port].bits.size() && index < 64; ++index)
        drive(port, index, ((value >> index) & 1u) != 0);
}

bool Design::level(std::size_t port, u32 index) const noexcept {
    return port < portBits.size() && index < portBits[port].bits.size() && bit(portBits[port].bits[index]);
}

u64 Design::value(std::size_t port) const noexcept {
    return port < portBits.size() ? read(portBits[port]) : 0;
}

bool Design::releasable(std::size_t port, u32 index) const noexcept {
    return port < portTristates.size() && index < portTristates[port].size() && portTristates[port][index] != 0;
}

bool Design::drives(std::size_t port, u32 index) const noexcept {
    return !releasable(port, index) || bit(tristates[portTristates[port][index] - 1].enable);
}

bool Design::driven(std::size_t port, u32 index) const noexcept {
    return releasable(port, index) ? bit(tristates[portTristates[port][index] - 1].value) : level(port, index);
}

bool Design::signalLevel(std::size_t signal, u32 index) const noexcept {
    return signal < signalBits.size() && index < signalBits[signal].bits.size() && bit(signalBits[signal].bits[index]);
}

u64 Design::signalValue(std::size_t signal) const noexcept {
    return signal < signalBits.size() ? read(signalBits[signal]) : 0;
}

void Design::watch(std::size_t port) {
    if (port < portBits.size())
        for (u32 index = 0; index < portBits[port].bits.size(); ++index)
            watch(port, index);
}

void Design::watch(std::size_t port, u32 index) {
    if (port >= portBits.size() || index >= portBits[port].bits.size())
        return;
    const auto follow = [&](Source source) {
        if (source.slot == 0)
            return;  // A constant never changes
        watched[source.slot] = 1;
        watchedBits.push_back(source);
        watchedLevels.push_back(bit(source));
    };
    follow(portBits[port].bits[index]);
    // A releasable bit changes with what its buffer is given, and with what enables it.
    if (releasable(port, index)) {
        follow(tristates[portTristates[port][index] - 1].value);
        follow(tristates[portTristates[port][index] - 1].enable);
    }
}

Design::Input Design::input(std::size_t port, u32 index) const noexcept {
    Input result;
    if (port >= portBits.size() || index >= portBits[port].bits.size())
        return result;
    const auto source = portBits[port].bits[index];
    if (portList[port].direction == Direction::Output || !inputSlot[source.slot])
        return result;
    result.slot = source.slot;
    result.mask = u64{1} << source.bit;
    findQuiet(result);
    return result;
}

void Design::findQuiet(Input& result) const noexcept {
    const Source source{result.slot, static_cast<u8>(std::countr_zero(result.mask))};
    // An edge is followed when a cell reads the word of this bit, when a port that is watched is this bit, when it
    // resets registers without a clock, or when it clocks something on that edge. A register that only takes this bit
    // as its data reads it when its own clock says so: nothing to do when the bit changes.
    bool followed = readersOf[source.slot].fanCount != 0 || watched[source.slot] != 0;
    for (const auto& domain : asyncDomains)
        followed = followed || domain.signal == source;
    bool rise = followed, fall = followed;
    for (std::size_t domain = 0; domain < clockDomains.size(); ++domain) {
        if (clockDomains[domain].clock != source)
            continue;
        result.domain = static_cast<u32>(domain);
        rise          = rise || !clockDomains[domain].rising.empty() || !clockDomains[domain].risingWrites.empty();
        fall          = fall || !clockDomains[domain].falling.empty() || !clockDomains[domain].fallingWrites.empty();
    }
    result.quietRise = !rise;
    result.quietFall = !fall;
}

bool Design::takeChange() noexcept {
    // A word that was written may hold other bits than the watched ones: the bits themselves tell.
    if (!std::exchange(changed, false))
        return false;
    bool differs = false;
    for (std::size_t index = 0; index < watchedBits.size(); ++index)
        if (const auto now = bit(watchedBits[index]); now != (watchedLevels[index] != 0)) {
            watchedLevels[index] = now;
            differs              = true;
        }
    return differs;
}

u64 Design::evaluate(const Node& node) const noexcept {
    const auto raw = read(node.a);
    switch (node.op) {
        case Op::Buf: return raw;
        case Op::Not: return ~raw;
        case Op::And: return raw & read(node.b);
        case Op::Or: return raw | read(node.b);
        case Op::Xor: return raw ^ read(node.b);
        case Op::Xnor: return ~(raw ^ read(node.b));
        case Op::Nand: return ~(raw & read(node.b));
        case Op::Nor: return ~(raw | read(node.b));
        case Op::AndNot: return raw & ~read(node.b);
        case Op::OrNot: return raw | ~read(node.b);
        case Op::Mux: return bit(node.select) ? read(node.b) : raw;
        case Op::Nmux: return ~(bit(node.select) ? read(node.b) : raw);
        case Op::Aoi3: return ~((raw & read(node.b)) | read(node.c));
        case Op::Oai3: return ~((raw | read(node.b)) & read(node.c));
        case Op::Aoi4: return ~((raw & read(node.b)) | (read(node.c) & read(node.d)));
        case Op::Oai4: return ~((raw | read(node.b)) & (read(node.c) | read(node.d)));
        case Op::Pmux: {
            const auto* choice = choices.data() + node.extra;
            for (u32 index = 0; index < node.extraCount; ++index, ++choice)
                if (bit(choice->select))
                    return read(choice->value);
            return raw;
        }
        case Op::Bmux: return read(choices[node.extra + read(node.b)].value);
        case Op::Lut: return (tables[node.extra + raw / 64] >> (raw % 64)) & 1u;
        case Op::ReduceAnd: return raw == maskOf(node.aWidth);
        case Op::ReduceOr: return raw != 0;
        case Op::ReduceXor: return static_cast<u64>(std::popcount(raw)) & 1u;
        case Op::ReduceXnor: return (static_cast<u64>(std::popcount(raw)) & 1u) ^ 1u;
        case Op::LogicNot: return raw == 0;
        case Op::LogicAnd: return raw != 0 && read(node.b) != 0;
        case Op::LogicOr: return raw != 0 || read(node.b) != 0;
        case Op::Eq: return raw == read(node.b);
        case Op::Ne: return raw != read(node.b);
        // A counter is an addition: not behind the operators that are seldom met.
        case Op::Add:
            if (!node.aSigned && !node.bSigned)
                return raw + read(node.b);
            break;
        case Op::Latch: return bit(node.select) == node.polarity ? raw : slots[node.out];
        case Op::MemoryRead: return memoryWord(node.extra, raw);
        default: break;
    }
    const auto a      = node.aSigned ? signExtend(raw, node.aWidth) : raw;
    const auto rawB   = read(node.b);
    const auto b      = node.bSigned ? signExtend(rawB, node.bWidth) : rawB;
    const auto sa     = static_cast<std::int64_t>(a);
    const auto sb     = static_cast<std::int64_t>(b);
    const auto shr    = [&](u64 amount) { return amount >= 64 ? 0 : (a & maskOf(node.shiftWidth)) >> amount; };
    switch (node.op) {
        case Op::Neg: return u64{0} - a;
        case Op::Add: return a + b;
        case Op::Sub: return a - b;
        case Op::Mul: return a * b;
        case Op::Lt: return node.signedOp ? sa < sb : a < b;
        case Op::Le: return node.signedOp ? sa <= sb : a <= b;
        case Op::Ge: return node.signedOp ? sa >= sb : a >= b;
        case Op::Gt: return node.signedOp ? sa > sb : a > b;
        case Op::Shl: return b >= 64 ? 0 : a << b;
        case Op::Shr: return shr(b);
        case Op::Sshr:
            if (!node.aSigned)
                return shr(b);
            return static_cast<u64>(sa >> std::min<u64>(b, 63));
        case Op::Shift:
            if (node.bSigned && sb < 0) {
                const auto amount = u64{0} - b;
                return amount >= 64 ? 0 : a << amount;
            }
            return shr(b);
        case Op::Div:
        case Op::Mod:
        case Op::DivFloor:
        case Op::ModFloor: {
            // A division by zero is undefined: it reads 0.
            if (b == 0)
                return 0;
            if (!node.signedOp)
                return node.op == Op::Div || node.op == Op::DivFloor ? a / b : a % b;
            // The quotient of the most negative number by -1 does not fit: it wraps, and nothing remains.
            if (sa == std::numeric_limits<std::int64_t>::min() && sb == -1)
                return node.op == Op::Div || node.op == Op::DivFloor ? a : 0;
            auto quotient = sa / sb, remainder = sa % sb;
            if ((node.op == Op::DivFloor || node.op == Op::ModFloor) && remainder != 0 && ((remainder < 0) != (sb < 0))) {
                --quotient;
                remainder += sb;
            }
            return static_cast<u64>(node.op == Op::Div || node.op == Op::DivFloor ? quotient : remainder);
        }
        default: return 0;
    }
}

u64 Design::memoryWord(std::size_t memory, u64 address) const noexcept {
    if (memory >= memoryList.size())
        return 0;
    // Addresses count modulo their width: below the first one, the difference wraps beyond the size.
    const auto index = (address - memoryList[memory].offset) & maskOf(memoryList[memory].addressBits);
    return index < memoryList[memory].size ? memoryWords[memory][index] : 0;
}

u64 Design::sampleMemory(const Register& port) const noexcept {
    const auto address = read(port.address);
    auto       value   = memoryWord(port.memory, address);
    // A write at this address at this edge shows in what is read, for the ports that are transparent to it.
    for (u32 index = 0; index < port.transparentCount; ++index) {
        const auto& write = memoryWrites[transparent[port.transparentFirst + index]];
        if (read(write.address) != address)
            continue;
        const auto enable = read(write.enable);
        value             = (value & ~enable) | (read(write.data) & enable);
    }
    return value;
}

void Design::propagate() noexcept {
    while (dirtyFrom < dirtyTo) {
        const auto index = dirtyFrom++;
        if (!dirty[index])
            continue;
        dirty[index]     = 0;
        const auto& node = nodes[index];
        // What reads this word comes later in the order.
        (void)write(node.out, evaluate(node) & node.mask);
    }
    dirtyFrom = static_cast<u32>(nodes.size());
    dirtyTo   = 0;
}

void Design::reset() {
    std::ranges::fill(slots, 0);
    slots[0] = 0b10;
    for (const auto& one : registers)
        slots[one.q] = one.initial;
    for (const auto& [slot, value] : latchInitial)
        slots[slot] = value;
    memoryWords = memoryInitial;
    sampled.resize(registers.size());
    triggered.reserve(registers.size());
    std::ranges::fill(due, ~u64{0});  // Everything takes its data at its first edge
    std::ranges::fill(dirty, u8{1});
    dirtyFrom  = 0;
    dirtyTo    = static_cast<u32>(nodes.size());
    poweringOn = true;
    changed    = !watchedBits.empty();
}

bool Design::settle() {
    return settle(!std::exchange(poweringOn, false));
}

u64 Design::sample(const Register& one) const noexcept {
    const auto current = slots[one.q];
    const auto enabled = !one.hasEnable || bit(one.enable) == one.enablePolarity;
    if (one.hasAsyncReset && bit(one.asyncReset) == one.asyncResetPolarity)
        return current;
    if (one.hasSyncReset && bit(one.syncReset) == one.syncResetPolarity && (enabled || !one.enableOverReset))
        return one.syncResetValue;
    if (!enabled)
        return current;
    return (one.memory == noMemory ? read(one.d) : sampleMemory(one)) & one.mask;
}

void Design::commitWrites() noexcept {
    // In the order of the ports: of two that write one word, the later one has the last word.
    for (const auto& pending : sampledWrites) {
        const auto index = (pending.address - memoryList[pending.memory].offset) & maskOf(memoryList[pending.memory].addressBits);
        if (index >= memoryList[pending.memory].size)
            continue;
        auto&      word = memoryWords[pending.memory][index];
        const auto next = (word & ~pending.enable) | (pending.data & pending.enable);
        if (next == word)
            continue;
        word = next;
        for (const auto& mark : memoryDue[pending.memory])
            due[mark.word] |= mark.mask;
        for (const auto reader : memoryReaders[pending.memory]) {
            dirty[reader] = 1;
            dirtyFrom     = std::min(dirtyFrom, reader);
            dirtyTo       = std::max(dirtyTo, reader + 1);
        }
    }
}

/// Finds what each word is read by among what is clocked: see `due`.
void Design::followRegisters() {
    memoryDue.assign(memoryList.size(), {});
    dueMarks.clear();
    due.clear();
    // A design where a register makes a clock, or a reset, settles in rounds: nothing there asks what is due.
    const auto isInput = [&](const Source& source) { return source.slot == 0 || inputSlot[source.slot] != 0; };
    onePass = std::ranges::all_of(clockDomains, [&](const ClockDomain& domain) { return isInput(domain.clock); }) &&
              std::ranges::all_of(asyncDomains, [&](const AsyncDomain& domain) { return isInput(domain.signal); });
    // One pass settles a design whose clocks are inputs and that no signal resets without a clock (settleInputClocks).
    stats.inputClocks = asyncDomains.empty() && std::ranges::all_of(clockDomains, [&](const ClockDomain& domain) { return domain.clock.slot == 0 || inputSlot[domain.clock.slot] != 0; });
    if (!onePass)
        return;
    const auto bits = registers.size() + memoryWrites.size();
    due.assign((bits + 63) / 64, 0);
    std::vector<std::vector<DueMark>> readers(slots.size());
    const auto add = [](std::vector<DueMark>& marks, std::size_t id) {
        const auto word = static_cast<u32>(id / 64);
        const auto same = std::ranges::find(marks, word, &DueMark::word);
        if (same != marks.end())
            same->mask |= u64{1} << (id % 64);
        else
            marks.push_back({word, u64{1} << (id % 64)});
    };
    const auto reads = [&](const Operand& operand, std::size_t id) {
        for (u32 piece = 0; piece < operand.count; ++piece)
            add(readers[pieces[operand.first + piece].slot], id);
    };
    for (std::size_t id = 0; id < registers.size(); ++id) {
        const auto& one = registers[id];
        if (one.hasEnable)
            add(readers[one.enable.slot], id);
        if (one.hasSyncReset)
            add(readers[one.syncReset.slot], id);
        if (one.memory == noMemory) {
            reads(one.d, id);
            continue;
        }
        reads(one.address, id);
        add(memoryDue[one.memory], id);
        for (u32 index = 0; index < one.transparentCount; ++index) {
            const auto& port = memoryWrites[transparent[one.transparentFirst + index]];
            reads(port.address, id);
            reads(port.data, id);
            reads(port.enable, id);
        }
    }
    // The write ports of a memory go together: of two that write one word, the later one has the last word, so it must
    // write again when the other one does.
    for (const auto& port : memoryWrites)
        for (std::size_t other = 0; other < memoryWrites.size(); ++other) {
            if (memoryWrites[other].memory != port.memory)
                continue;
            reads(port.address, registers.size() + other);
            reads(port.data, registers.size() + other);
            reads(port.enable, registers.size() + other);
            add(memoryDue[port.memory], registers.size() + other);
        }
    for (std::size_t slot = 0; slot < readers.size(); ++slot) {
        readersOf[slot].dueFirst = static_cast<u32>(dueMarks.size());
        readersOf[slot].dueCount = static_cast<u32>(readers[slot].size());
        dueMarks.insert(dueMarks.end(), readers[slot].begin(), readers[slot].end());
    }
    const auto maskOfIds = [&](std::vector<u64>& mask, const std::vector<u32>& clocked, const std::vector<u32>& writes) {
        mask.assign(due.size(), 0);
        for (const std::size_t id : clocked)
            mask[id / 64] |= u64{1} << (id % 64);
        for (const std::size_t port : writes)
            mask[(registers.size() + port) / 64] |= u64{1} << ((registers.size() + port) % 64);
    };
    for (auto& domain : clockDomains) {
        maskOfIds(domain.risingDue, domain.rising, domain.risingWrites);
        maskOfIds(domain.fallingDue, domain.falling, domain.fallingWrites);
    }
}

/// Settles a design whose clocks are inputs, once its inputs are propagated, while nothing resets it without a clock.
/// Only what reads a word written since its last edge takes its data: the rest would take what it has (see `due`). What
/// the registers show after the edges makes no other edge, the clocks and the resets being inputs: one pass.
void Design::settleInputClocks(bool clocked) {
    // Every register takes its data, and every write port its address, before any register shows its new value,
    // whatever its clock: several may have an edge at one instant.
    bool any = false;
    for (auto& domain : clockDomains) {
        const auto now = bit(domain.clock);
        if (now == domain.last)
            continue;
        domain.last = now;
        if (!clocked)
            continue;
        if (!any) {
            any = true;
            triggered.clear();  // Shared with the general path, which leaves its own list there
            sampledWrites.clear();
        }
        const auto& edge = now ? domain.risingDue : domain.fallingDue;
        for (std::size_t word = 0; word < due.size(); ++word) {
            auto pending = due[word] & edge[word];
            due[word] &= ~pending;
            for (; pending != 0; pending &= pending - 1) {
                const auto id = word * 64 + static_cast<std::size_t>(std::countr_zero(pending));
                if (id < registers.size()) {
                    sampled[triggered.size()] = sample(registers[id]);
                    triggered.push_back(static_cast<u32>(id));
                } else {
                    const auto& port = memoryWrites[id - registers.size()];
                    sampledWrites.push_back({port.memory, read(port.address), read(port.data), read(port.enable)});
                }
            }
        }
    }
    if (!any)
        return;
    for (std::size_t index = 0; index < triggered.size(); ++index)
        (void)write(registers[triggered[index]].q, sampled[index]);
    if (!sampledWrites.empty())
        commitWrites();
    if (dirtyFrom < dirtyTo)
        propagate();
}

bool Design::settle(bool clocked) {
    if (onePass) {
        if (dirtyFrom < dirtyTo)
            propagate();
        if (std::ranges::none_of(asyncDomains, [&](const AsyncDomain& domain) { return bit(domain.signal) == domain.polarity; })) {
            settleInputClocks(clocked);
            return true;
        }
        // A reset holds registers at a value that is not the one their inputs give: each takes its data again at the
        // first edge after it.
        std::ranges::fill(due, ~u64{0});
    }
    // A design that settles does so in a few rounds: one per register a clock crosses on its way to another, so a
    // ripple counter takes as many as it has stages. Beyond a few rounds per register, it goes round.
    const auto rounds = 64 + 4 * registers.size();
    for (std::size_t round = 0; round < rounds; ++round) {
        propagate();
        bool moved = false;
        for (const auto& domain : asyncDomains) {
            if (bit(domain.signal) != domain.polarity)
                continue;
            for (const auto id : domain.registers)
                moved |= write(registers[id].q, registers[id].asyncResetValue);
        }
        // What a reset changed reaches the logic before any register is clocked: one that takes its data at this
        // instant takes it from the registers as they are reset.
        if (moved)
            continue;
        triggered.clear();
        triggeredWrites.clear();
        for (auto& domain : clockDomains) {
            const auto now = bit(domain.clock);
            if (now == domain.last)
                continue;
            domain.last = now;
            if (!clocked)
                continue;
            const auto& edge = now ? domain.rising : domain.falling;
            triggered.insert(triggered.end(), edge.begin(), edge.end());
            const auto& writes = now ? domain.risingWrites : domain.fallingWrites;
            triggeredWrites.insert(triggeredWrites.end(), writes.begin(), writes.end());
        }
        // Every register clocked in this round takes its data before any of them shows its new value.
        for (std::size_t index = 0; index < triggered.size(); ++index)
            sampled[index] = sample(registers[triggered[index]]);
        // The writes take their address and their data at the same instant: a read at this edge saw the word before.
        sampledWrites.clear();
        for (const auto id : triggeredWrites) {
            const auto& write = memoryWrites[id];
            sampledWrites.push_back({write.memory, read(write.address), read(write.data), read(write.enable)});
        }
        for (std::size_t index = 0; index < triggered.size(); ++index)
            moved |= write(registers[triggered[index]].q, sampled[index]);
        commitWrites();
        if (!moved && dirtyFrom >= dirtyTo)
            return true;
    }
    return false;
}

}  // namespace siliconforge::fpga
