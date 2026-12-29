#pragma once

#include <siliconforge/core/DescriptionError.hpp>
#include <siliconforge/core/Types.hpp>

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace siliconforge::fpga {

/// Where one bit of a port of a design goes on the package.
struct Constraint {
    enum class Pull : u8 { None, Up, Down };
    std::string port;         ///< The port of the top: "led"
    int         bit{0};       ///< Its bit, as the source indexes it: 3 for "led[3]", -1 for a port declared [-1:-4]
    bool        indexed{false};  ///< The constraint names a bit; otherwise the port is one bit wide
    std::string pin;          ///< The number of the pin ("10"), or its name ("IOT7A")
    Pull        pull{Pull::None};
    int         line{0};      ///< Where the file says so, from 1
};

/// The physical constraints of a design: the pin of each bit of its ports.
struct Constraints {
    std::vector<Constraint> pins;

    /// Reads a Gowin constraints file (.cst): `IO_LOC "led[0]" 10;` places a bit, `IO_PORT "led[0]" PULL_MODE=UP;` gives
    /// its pull. The other statements, and the other attributes of a port (its voltage standard, its drive), say
    /// nothing the simulation uses. An error is located by its line: "/3".
    [[nodiscard]] static std::expected<Constraints, DescriptionError> parseCst(std::string_view text);
};

}  // namespace siliconforge::fpga
