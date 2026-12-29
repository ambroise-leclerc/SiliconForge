#pragma once

#include <siliconforge/core/DescriptionError.hpp>
#include <siliconforge/core/Types.hpp>

#include <expected>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace siliconforge::fpga {

/// One bit of a port, of a connection or of a named signal: a net of its module, numbered by Yosys from 2, or a constant.
struct Bit {
    enum class Kind : u8 { Net, Zero, One, Undefined, HighImpedance };
    Kind kind{Kind::Zero};
    u32  net{0};  ///< The number of the net in its module, when kind is Net.

    [[nodiscard]] bool isNet() const noexcept { return kind == Kind::Net; }
    friend bool        operator==(const Bit&, const Bit&) = default;
};

enum class Direction : u8 { Input, Output, Inout };

/// The value of a parameter or of an attribute: bits (a number, of any width) or text.
struct Constant {
    std::string bits;  ///< '0', '1', 'x' or 'z', most significant first; empty for a text.
    std::string text;  ///< The text, when the value is not a number.
    bool        isText{false};

    [[nodiscard]] std::size_t width() const noexcept { return bits.size(); }
    /// The bit `index`, counted from the least significant; false beyond the width and for 'x' and 'z'.
    [[nodiscard]] bool bit(std::size_t index) const noexcept { return index < bits.size() && bits[bits.size() - 1 - index] == '1'; }
    /// The number, when it is one that 64 bits hold ('x' and 'z' read 0).
    [[nodiscard]] std::optional<u64> number() const noexcept;
};
using Constants = std::map<std::string, Constant, std::less<>>;

struct Port {
    std::string      name;
    Direction        direction{Direction::Input};
    std::vector<Bit> bits;  ///< Least significant first.
    bool             isSigned{false};
    int              offset{0};    ///< The index of the least significant bit in the source (`[7:4]` has 4).
    bool             upto{false};  ///< Declared `[low:high]` in the source.

    /// The position in `bits` of the bit the source calls `[index]`, when it has one.
    [[nodiscard]] std::optional<std::size_t> position(int index) const noexcept;
};

struct Connection {
    std::string              port;
    std::optional<Direction> direction;  ///< Known for the cells of Yosys and of the modules of the netlist.
    std::vector<Bit>         bits;
};

struct Cell {
    std::string             name;
    std::string             type;  ///< "$add", "$_DFF_P_", or the name of a module.
    bool                    hidden{false};  ///< Named by Yosys, not by the source.
    Constants               parameters;
    Constants               attributes;
    std::vector<Connection> connections;

    [[nodiscard]] const Connection* connection(std::string_view port) const noexcept;
    /// Where the source declares it ("blink.v:12.3-12.18"), or empty.
    [[nodiscard]] std::string_view source() const noexcept;
};

/// A name the source, or Yosys, gave to nets: a wire, a register, a port.
struct Signal {
    std::string      name;
    bool             hidden{false};
    std::vector<Bit> bits;
    Constants        attributes;  ///< `init` holds the value a register starts with.
    int              offset{0};    ///< As for a port: the index of its least significant bit in the source.
    bool             upto{false};
};

/// A memory the source declares (`reg [7:0] mem [0:15]`), before Yosys collects its accesses into one cell.
struct Memory {
    std::string name;
    bool        hidden{false};
    u32         width{0};  ///< Bits of a word
    u32         size{0};   ///< Words
    int         startOffset{0};  ///< The address of its first word
    Constants   attributes;
};

struct Module {
    std::string         name;
    Constants           attributes;
    std::vector<Port>   ports;
    std::vector<Cell>   cells;
    std::vector<Signal> signals;
    std::vector<Memory> memories;

    [[nodiscard]] const Port* port(std::string_view name) const noexcept;
    /// Declared without a body: a primitive of a vendor, a module left to another tool. A whitebox has a body, which
    /// synthesis leaves as it is: it is a module like another here.
    [[nodiscard]] bool isBlackbox() const noexcept;
    [[nodiscard]] bool isTop() const noexcept;
};

/// A netlist written by Yosys (`write_json`), as it is: nothing is flattened or interpreted here (ADR 0014, #324).
struct Netlist {
    std::string         creator;  ///< "Yosys 0.48 (git sha1 ...)".
    std::vector<Module> modules;

    [[nodiscard]] const Module* module(std::string_view name) const noexcept;
    /// The module Yosys marked as the top; otherwise the only one that has a body, or null when several do.
    [[nodiscard]] const Module* top() const noexcept;

    /// Reads the text of a netlist. What is wrong is located by its JSON Pointer.
    [[nodiscard]] static std::expected<Netlist, DescriptionError> parse(std::string_view json);
};

}  // namespace siliconforge::fpga
