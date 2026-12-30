#pragma once

#include "Starter.hpp"

#include <siliconforge/core/Types.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <string>
#include <string_view>
#include <vector>

/// A project for Gowin EDA, the tools of the maker of the chip, written from a project of SiliconForge (#301): the same
/// sources, the same constraints of pins, and the clocks of the board as constraints of time. The project file lists
/// them where they are, so that the two chains build from one set of files.
///
/// The format is the one of the projects Sipeed publishes for these boards (github.com/sipeed/TangNano-4K-example and
/// TangNano-9K-example, read on 2026-12-30): a `.gprj` in XML that names the part and the files with their kind, and a
/// `.sdc` with one `create_clock` per clock. What is written here was compared with those files; it was not opened in
/// Gowin EDA, which is not installed where this was written.
namespace siliconforge::app::gowin {

/// What Gowin EDA calls the chip of a board: its series, and the device it places for. The part number is the one the
/// open toolchain is given (starter::Board::device).
struct Part {
    std::string_view board;   ///< The board of the library (boards/<id>)
    std::string_view series;  ///< "GW1NSR-4C"
    std::string_view device;  ///< "gw1nsr4c-000"
};
inline constexpr std::array<Part, 2> parts{{{"tang-nano-4k", "GW1NSR-4C", "gw1nsr4c-000"}, {"tang-nano-9k", "GW1NR-9C", "gw1nr9c-004"}}};

[[nodiscard]] inline const Part* find(std::string_view board) {
    for (const auto& part : parts)
        if (part.board == board)
            return &part;
    return nullptr;
}

/// The kind Gowin EDA gives a file, from its extension: "file.verilog", "file.vhdl", "file.cst", "file.sdc"; empty for
/// a file it has no kind for (a generator, a note), which a project does not list. SystemVerilog is "file.verilog"
/// too: the public projects that build with Gowin EDA list their .sv files so (github.com/nand2mario/nestang, read on
/// 2026-12-30), and another kind makes it leave the file out without a word.
[[nodiscard]] inline std::string_view kindOf(std::string_view path) {
    const auto dot = path.find_last_of("./\\");
    if (dot == std::string_view::npos || path[dot] != '.')
        return {};
    std::string extension{path.substr(dot + 1)};
    std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension == "v" || extension == "sv" || extension == "vh" || extension == "svh")
        return "file.verilog";
    if (extension == "vhd" || extension == "vhdl")
        return "file.vhdl";
    if (extension == "cst")
        return "file.cst";
    if (extension == "sdc")
        return "file.sdc";
    return {};
}

/// A text as the value of an XML attribute.
[[nodiscard]] inline std::string escaped(std::string_view text) {
    std::string result;
    for (const char c : text)
        switch (c) {
            case '&': result += "&amp;"; break;
            case '<': result += "&lt;"; break;
            case '>': result += "&gt;"; break;
            case '"': result += "&quot;"; break;
            case '\'': result += "&apos;"; break;
            default: result += c;
        }
    return result;
}

/// The project file (.gprj) for `part`, placed for `partNumber`, that lists `files` in that order: their paths from
/// the directory of the project file, with '/'. Each must have a kind (kindOf).
[[nodiscard]] inline std::string projectFile(const Part& part, std::string_view partNumber, const std::vector<std::string>& files) {
    std::string text = "<?xml version=\"1\" encoding=\"UTF-8\"?>\n<!DOCTYPE gowin-fpga-project>\n<Project>\n    <Template>FPGA</Template>\n    <Version>5</Version>\n";
    text += std::format("    <Device name=\"{}\" pn=\"{}\">{}</Device>\n    <FileList>\n", escaped(part.series), escaped(partNumber), escaped(part.device));
    for (const auto& file : files)
        text += std::format("        <File path=\"{}\" type=\"{}\" enable=\"1\"/>\n", escaped(file), kindOf(file));
    text += "    </FileList>\n</Project>\n";
    return text;
}

/// A clock of the board that reaches a port of the design.
struct Clock {
    std::string port;  ///< As the constraints of pins name it: "clk", "clocks[1]"
    u64         hz{0};
    unsigned    pin{0};
};

/// The constraints of time (.sdc): one clock per port a clock of the board reaches, with its period in nanoseconds to
/// the picosecond and a waveform that is high for its first half. The comment starts with "//", as the ones Gowin EDA
/// writes at the head of its own .sdc files do (hdmi.sdc of the examples of Sipeed), not with the "#" of Tcl.
[[nodiscard]] inline std::string timingFile(const std::vector<Clock>& clocks) {
    std::string text = "// The clocks of the board, written by SiliconForge for Gowin EDA.\n";
    for (const auto& clock : clocks) {
        const double period = 1e9 / static_cast<double>(clock.hz);
        // A name of a clock has no bracket: "clocks[1]" is the clock clocks_1.
        std::string name = clock.port;
        std::ranges::replace(name, '[', '_');
        std::erase(name, ']');
        text += std::format("create_clock -name {} -period {:.3f} -waveform {{0 {:.3f}}} [get_ports {{{}}}]\n", name, period, period / 2, clock.port);
    }
    return text;
}

}  // namespace siliconforge::app::gowin
