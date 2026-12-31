#pragma once

#include <siliconforge/arch/fpga/Netlist.hpp>

#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace siliconforge::fpga {

/// A netlist made runnable (ADR 0014, #325): its hierarchy instantiated, its cells ordered so that each is evaluated
/// after what it reads, its registers grouped by the signal that clocks them.
///
/// The simulation has two states: a bit is 0 or 1. An undefined or high impedance bit of the netlist reads 0, and so
/// does a net nothing drives; statistics() counts them. A register starts with the value the source gave it (`init`),
/// 0 otherwise.
///
/// High impedance exists at the ports of the top, where a pin is (#345): a tristate buffer (`$tribuf`) whose output is
/// a bit of a port drives that bit or releases it. Inside the design the bit of a bidirectional port is an input: what
/// the pin shows, driven by the design or by the circuit; the bit of an output reads what the design drives, and 0
/// when it is released. A tristate buffer anywhere else is refused.
///
/// Nothing here knows time: the owner drives the inputs, calls settle(), and reads the outputs. A clock is an input
/// like another, and a register takes its data when settle() sees the edge of its clock.
class Design {
public:
    struct Port {
        std::string name;
        Direction   direction{Direction::Input};
        u32         width{0};
        bool        isSigned{false};
        int         offset{0};    ///< The index of its least significant bit in the source (`[7:4]` has 4)
        bool        upto{false};  ///< Declared `[low:high]` in the source
        /// The signal that is this port, among signals(): the one of its name on its very nets. A netlist that gives
        /// its name to other nets leaves the port without one.
        std::optional<std::size_t> signal{};
    };
    /// A name of the source, or of Yosys, anywhere in the hierarchy: "uart.tx.counter".
    struct Signal {
        std::string name;
        u32         width{0};
        bool        hidden{false};  ///< Named by Yosys
    };
    /// A memory of the design: "fifo.store", `size` words of `width` bits from the address `offset`. Addresses are
    /// `addressBits` wide, and count modulo that width: a memory declared [-4:3] starts at the address that reads -4.
    struct Memory {
        std::string name;
        u32         width{0};
        u32         size{0};
        u64         offset{0};
        u32         addressBits{0};
    };
    struct Statistics {
        std::size_t cells{0};          ///< Cells of the netlist, the instances of modules left out
        std::size_t registers{0};      ///< Bits of the edge-triggered registers
        std::size_t latches{0};        ///< Bits of the level-sensitive latches
        std::size_t memoryBits{0};     ///< Bits of the memories
        std::size_t undrivenBits{0};   ///< Bits read that nothing drives: they read 0
        std::size_t undefinedBits{0};  ///< Bits read that the netlist gives as x or z: they read 0
        std::size_t releasableBits{0}; ///< Bits of the ports that a tristate buffer drives or releases
        /// Every clock is an input of the design and no signal resets a register without a clock: an edge is then
        /// settled in one pass, since what the registers show after it cannot make another edge.
        bool        inputClocks{false};
    };

    /// Builds the design of the module `top`, or of the top of the netlist when none is named. What cannot be run is
    /// refused with the JSON Pointer of its cell: a type that is not modelled, a combinational loop, a net two cells
    /// drive, arithmetic wider than 64 bits.
    /// `primitives` is the netlist of the primitives of a vendor (see fpga::primitives()): a cell whose type is a module
    /// the netlist does not define, or only declares, is one of those when the vendor has it.
    /// `clockPrimitives` names those the chip makes clocks with (its oscillator, its PLL): see generators().
    [[nodiscard]] static std::expected<Design, DescriptionError> build(const Netlist& netlist, std::string_view top = {}, const Netlist* primitives = nullptr,
                                                                       std::span<const std::string> clockPrimitives = {});
    /// Reads the text of a netlist, then builds its design.
    [[nodiscard]] static std::expected<Design, DescriptionError> parse(std::string_view json, std::string_view top = {}, const Netlist* primitives = nullptr,
                                                                       std::span<const std::string> clockPrimitives = {});

    [[nodiscard]] std::string_view           name() const noexcept { return topName; }
    [[nodiscard]] std::span<const Port>      ports() const noexcept { return portList; }
    [[nodiscard]] std::span<const Signal>    signals() const noexcept { return signalList; }
    [[nodiscard]] std::span<const Memory>    memories() const noexcept { return memoryList; }
    /// The word of a memory at an address; 0 outside the memory.
    [[nodiscard]] u64 memoryWord(std::size_t memory, u64 address) const noexcept;
    [[nodiscard]] std::optional<std::size_t> findPort(std::string_view name) const noexcept;
    [[nodiscard]] std::optional<std::size_t> findSignal(std::string_view name) const noexcept;
    [[nodiscard]] const Statistics&          statistics() const noexcept { return stats; }
    /// The bit of a port that the source calls `[index]`, as drive() and level() count them; nothing when it has none.
    [[nodiscard]] std::optional<u32> position(std::size_t port, int index) const noexcept;

    /// Applies a level to one bit of an input port. Nothing propagates before settle(). A bit of an output is ignored.
    void drive(std::size_t port, u32 bit, bool level) noexcept;

    /// One bit of an input port, found once: what a caller that drives it at every clock edge keeps (#328). It also
    /// knows the edges nothing follows: the falling edge of a clock that only clocks registers on its rising one.
    /// Ask for it after the ports are watched: a watched bit follows every edge.
    struct Input {
        u32  slot{0};
        u64  mask{0};  ///< 0 for a bit that cannot be driven
        u32  domain{0xFFFFFFFF};  ///< The clock domain it clocks, when it is a clock
        bool quietRise{false}, quietFall{false};
        explicit operator bool() const noexcept { return mask != 0; }
    };
    [[nodiscard]] Input input(std::size_t port, u32 bit) const noexcept;

    /// A bit the owner reads.
    struct Net {
        u32 slot{0};
        u8  bit{0};
        friend bool operator==(const Net&, const Net&) = default;
    };
    /// A cell that makes clocks: the oscillator of the chip, a PLL (#344). The design knows no time, so it does not run
    /// it: its outputs are inputs of the design, which the owner drives through their handles, and what it is given is
    /// read by the owner once the design has settled.
    struct Generator {
        struct Output {
            std::string name;
            Input       input;
        };
        struct Given {
            std::string      name;
            std::vector<Net> bits;  ///< Least significant first
        };
        std::string         type;  ///< "PLLVR"
        std::string         path;  ///< "video.pll"
        Constants           parameters{};
        std::vector<Output> outputs{};  ///< Those that are connected, of one bit each
        std::vector<Given>  inputs{};

        [[nodiscard]] const Given* given(std::string_view port) const noexcept {
            for (const auto& one : inputs)
                if (one.name == port)
                    return &one;
            return nullptr;
        }
    };
    [[nodiscard]] std::span<const Generator> generators() const noexcept { return generatorList; }
    [[nodiscard]] bool                       level(Net net) const noexcept { return bit({net.slot, net.bit}); }
    /// A constant of the netlist, or a net nothing drives: it never changes.
    [[nodiscard]] static bool constant(Net net) noexcept { return net.slot == 0; }
    /// Where a net comes from, when it is as it is a bit of an input port of the top.
    struct PortBit {
        std::size_t port{0};
        u32         bit{0};
    };
    [[nodiscard]] std::optional<PortBit> portOf(Net net) const noexcept;
    /// Where a net comes from, when it is as it is an output of a generator.
    struct GeneratorOutput {
        std::size_t generator{0};
        std::size_t output{0};
    };
    [[nodiscard]] std::optional<GeneratorOutput> generatorOf(Net net) const noexcept;
    /// Finds again the edges of an input nothing follows.
    void findQuiet(Input& input) const noexcept;
    /// Applies a level through its handle. True when settle() has something to do; false when the level is the one the
    /// bit had, or when nothing follows this edge: the design is then as settled as it was.
    bool drive(const Input& input, bool level) noexcept {
        const auto value = level ? slots[input.slot] | input.mask : slots[input.slot] & ~input.mask;
        if (value == slots[input.slot])
            return false;
        if (level ? input.quietRise : input.quietFall) {
            slots[input.slot] = value;
            markDue(input.slot);  // No cell reads it; a register may, when its own clock says so
            if (input.domain != 0xFFFFFFFF)
                clockDomains[input.domain].last = level;
            return poweringOn;  // The first settle() is still due
        }
        (void)write(input.slot, value);
        return true;
    }
    /// Applies a value to an input port, its low 64 bits when it is wider.
    void set(std::size_t port, u64 value) noexcept;
    [[nodiscard]] bool level(std::size_t port, u32 bit) const noexcept;
    /// The value of a port, its low 64 bits when it is wider.
    [[nodiscard]] u64  value(std::size_t port) const noexcept;
    /// Whether the design can release this bit of a port: a tristate buffer drives it.
    [[nodiscard]] bool releasable(std::size_t port, u32 bit) const noexcept;
    /// Whether the design drives this bit now: always, but for a releasable bit whose buffer is disabled.
    [[nodiscard]] bool drives(std::size_t port, u32 bit) const noexcept;
    /// The level the design gives the bit when it drives it: what its buffer is given for a releasable bit (level() is
    /// then what the pin shows, for a bidirectional port), level() for any other.
    [[nodiscard]] bool driven(std::size_t port, u32 bit) const noexcept;
    [[nodiscard]] bool signalLevel(std::size_t signal, u32 bit) const noexcept;
    [[nodiscard]] u64  signalValue(std::size_t signal) const noexcept;

    /// From now on, a change of this port is reported by takeChange().
    void watch(std::size_t port);
    /// From now on, a change of this bit of a port is reported by takeChange().
    void watch(std::size_t port, u32 bit);
    /// True when a bit of a watched port is not what it was at the last call (or when it began to be watched).
    [[nodiscard]] bool takeChange() noexcept;

    /// Power-on: the registers take their initial values and the inputs read 0. Nothing is computed yet: the owner
    /// drives the inputs as the board holds them, then calls settle(). That first settle() clocks no register: the level
    /// a clock has at power-on is not an edge. A design just built is in this state.
    void reset();
    /// Propagates what was driven: the combinational cells, then the registers whose clock has an edge, until nothing
    /// changes. False when the design does not settle (it oscillates): its state is then of no use.
    bool settle();

private:
    friend class Builder;

    /// Where a bit lives: a bit of a 64-bit word. The word 0 holds the constants: its bit 0 reads 0, its bit 1 reads 1.
    struct Source {
        u32 slot{0};
        u8  bit{0};
        friend bool operator==(const Source&, const Source&) = default;
    };
    /// Consecutive bits of one word, placed in the value of an operand.
    struct Piece {
        u64 mask;
        u32 slot;
        u8  from;
        u8  to;
    };
    /// What a cell reads: constants and pieces, at most 64 bits.
    struct Operand {
        u64 constant{0};
        u32 first{0};
        u32 count{0};
    };
    enum class Op : u8 {
        Buf, Not, And, Or, Xor, Xnor, Nand, Nor, AndNot, OrNot, Mux, Nmux, Aoi3, Oai3, Aoi4, Oai4, Pmux, Bmux, Lut,
        ReduceAnd, ReduceOr, ReduceXor, ReduceXnor, LogicNot, LogicAnd, LogicOr,
        Neg, Add, Sub, Mul, Div, Mod, DivFloor, ModFloor, Shl, Shr, Sshr, Shift, Lt, Le, Eq, Ne, Ge, Gt,
        Latch,
        MemoryRead,
    };
    /// A combinational cell, or a part of one: it writes one word.
    struct Node {
        Op      op{Op::Buf};
        bool    aSigned{false};   ///< A is sign-extended to 64 bits before the operation
        bool    bSigned{false};
        bool    signedOp{false};  ///< The comparison or the division is signed
        bool    polarity{true};   ///< Latch: the level of its enable that lets the data through
        u8      aWidth{0};
        u8      bWidth{0};
        u8      shiftWidth{0};    ///< Shr and Shift: the width the logical shift works on
        Operand a, b, c, d;
        Source  select;           ///< Mux: the choice; Latch: the enable
        u32     out{0};
        u32     extra{0};         ///< Pmux and Bmux: the first of their choices; Lut: the first word of its table; MemoryRead: its memory
        u32     extraCount{0};
        u64     mask{0};
        u32     fanFirst{0};      ///< The nodes that read `out`
        u32     fanCount{0};
    };
    struct Choice {
        Source  select;
        Operand value;
    };
    /// At most 64 bits of an edge-triggered register.
    struct Register {
        u32     q{0};
        u64     mask{0};
        u64     initial{0};
        Operand d;
        bool    hasEnable{false}, enablePolarity{true};
        Source  enable;
        bool    hasSyncReset{false}, syncResetPolarity{true}, enableOverReset{false};
        Source  syncReset;
        u64     syncResetValue{0};
        bool    hasAsyncReset{false}, asyncResetPolarity{true};
        Source  asyncReset;
        u64     asyncResetValue{0};
        /// A read port of a memory that is clocked: its data is the word at `address`, and what the write ports listed
        /// in `transparent` write there at the same edge.
        u32     memory{noMemory};
        Operand address;
        u32     transparentFirst{0}, transparentCount{0};
    };
    static constexpr u32 noMemory = 0xFFFFFFFF;
    /// A write port of a memory: at its edge, the bits of `enable` take those of `data` in the word at `address`.
    struct MemoryWrite {
        u32     memory{0};
        Operand address, data, enable;
    };
    struct PendingWrite {
        u32 memory;
        u64 address, data, enable;
    };
    struct ClockDomain {
        Source           clock;
        bool             last{false};
        std::vector<u32> rising, falling;  ///< Registers
        std::vector<u32> risingWrites, fallingWrites;  ///< Write ports of memories
        std::vector<u64> risingDue, fallingDue;        ///< Which bits of `due` each edge clocks
    };
    /// What reads a word: nodes, in `fanout`, and what is clocked, in `dueMarks`. Together, for a write to find both.
    struct SlotReaders {
        u32 fanFirst{0}, fanCount{0}, dueFirst{0}, dueCount{0};
    };
    /// Bits of a word of `due`: some of what is clocked (registers, then write ports of memories).
    struct DueMark {
        u32 word{0};
        u64 mask{0};
    };
    /// The registers one signal resets, whatever the clock.
    struct AsyncDomain {
        Source           signal;
        bool             polarity{true};
        std::vector<u32> registers;
    };
    struct Bits {
        std::vector<Source> bits;
    };

    [[nodiscard]] bool bit(Source source) const noexcept { return ((slots[source.slot] >> source.bit) & 1u) != 0; }
    [[nodiscard]] u64  read(const Operand& operand) const noexcept;
    [[nodiscard]] u64  read(const Bits& bits) const noexcept;
    [[nodiscard]] u64  evaluate(const Node& node) const noexcept;
    [[nodiscard]] u64  sampleMemory(const Register& port) const noexcept;
    bool               write(u32 slot, u64 value) noexcept;
    void               propagate() noexcept;
    bool               settle(bool clocked);
    void               settleInputClocks(bool clocked);
    void               followRegisters();
    /// What is clocked and reads this word has something new to take at its next edge.
    void markDue(u32 slot) noexcept {
        for (u32 index = readersOf[slot].dueFirst, last = index + readersOf[slot].dueCount; index != last; ++index)
            due[dueMarks[index].word] |= dueMarks[index].mask;
    }
    [[nodiscard]] u64  sample(const Register& one) const noexcept;
    void               commitWrites() noexcept;

    /// A bit of a port behind a tristate buffer: what the buffer is given, and what enables it.
    struct Tristate {
        Source value{};
        Source enable{};
    };

    std::string         topName;
    std::vector<Port>   portList;
    std::vector<Bits>   portBits;
    std::vector<Tristate>         tristates;
    std::vector<std::vector<u32>> portTristates;  ///< Per port, when it has a releasable bit: per bit, 1 + its index in `tristates`, 0 for none
    std::vector<Signal> signalList;
    std::vector<Bits>   signalBits;
    std::vector<Generator> generatorList;
    Statistics          stats;

    std::vector<u64>         slots;
    std::vector<u8>          inputSlot;   ///< 1 for the words an input port writes
    std::vector<u8>          watched;     ///< 1 for the words a watched port reads
    std::vector<SlotReaders> readersOf;   ///< Per word
    std::vector<u32>         fanout;
    std::vector<Piece>       pieces;
    std::vector<Node>        nodes;       ///< In evaluation order
    std::vector<Choice>      choices;
    std::vector<u64>         tables;
    std::vector<Register>    registers;
    std::vector<Memory>           memoryList;
    std::vector<std::vector<u64>> memoryWords, memoryInitial;
    std::vector<std::vector<u32>> memoryReaders;  ///< The nodes that read each memory at once
    std::vector<MemoryWrite>      memoryWrites;
    std::vector<u32>              transparent;    ///< Write ports, by read port
    std::vector<u32>              triggeredWrites;
    std::vector<PendingWrite>     sampledWrites;
    std::vector<std::pair<u32, u64>> latchInitial;  ///< The word of each latch, and the value it starts with
    std::vector<ClockDomain> clockDomains;
    std::vector<AsyncDomain> asyncDomains;
    std::vector<u8>          dirty;       ///< Per node
    u32                      dirtyFrom{0}, dirtyTo{0};
    bool                     changed{false};  ///< A word a watched port reads was written
    bool                     poweringOn{true};
    bool                     onePass{false};  ///< The clocks are inputs, and so are the signals that reset without one: see settle()
    std::vector<Source>      watchedBits;
    std::vector<u8>          watchedLevels;   ///< What takeChange() last saw of them
    std::vector<u32>         triggered;   ///< Scratch of settle()
    /// The registers and the write ports that read a word written since their last edge: the
    /// others would take what they have (#297). A bit each, the registers first.
    std::vector<u64>                  due;
    std::vector<DueMark>              dueMarks;
    std::vector<std::vector<DueMark>> memoryDue;  ///< Per memory: what a word of it that changes makes due
    std::vector<u64>         sampled;
};

}  // namespace siliconforge::fpga
