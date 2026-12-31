#pragma once

#include "EmbeddedFirmware.hpp"

#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/scenario/Project.hpp>

#include <nlohmann/json.hpp>

#include <array>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// Starting a design for a board in a project directory that has no manifest (#384): the files that make a project the
/// window builds as it is (#346, #381) with the open toolchain. They are the blinking design shipped in designs/blink,
/// its constraints for the board, a manifest whose commands go from the source to the bitstream, and a .gitignore for
/// what the build writes.
namespace siliconforge::app::starter {

/// A board a design can be started for, and what the open toolchain calls the chip it carries: the part nextpnr places
/// for (`--device`) and its family (`--vopt family=`, and `-d` of gowin_pack). Checked with the OSS CAD Suite of
/// 2026-12-28: the blinking design is placed, routed and packed for both. `loader` is the name openFPGALoader has for
/// the board (`-b`), as its `--list-boards` gives it (v1.2.0 of that suite): the design was programmed in no board
/// where this was written, none being plugged in.
struct Board {
    std::string_view id;      ///< The board of the library (boards/<id>)
    std::string_view device;  ///< "GW1NSR-LV4CQN48PC6/I5"
    std::string_view family;  ///< "GW1NS-4"
    std::string_view loader;  ///< "tangnano4k"
};
inline constexpr std::array<Board, 2> boards{
    {{"tang-nano-4k", "GW1NSR-LV4CQN48PC6/I5", "GW1NS-4", "tangnano4k"}, {"tang-nano-9k", "GW1NR-LV9QN88PC6/I5", "GW1N-9C", "tangnano9k"}}};

[[nodiscard]] inline const Board* find(std::string_view id) {
    for (const auto& board : boards)
        if (board.id == id)
            return &board;
    return nullptr;
}

/// A file of a started project: its path from the directory, and its text.
struct File {
    std::string path;
    std::string content;
};

/// The language a started design is written in. VHDL goes through GHDL, which writes it as Verilog (`ghdl synth`), and
/// Yosys reads that: the same commands on every system. The Yosys plugin of GHDL would spare the file between them, but
/// no distribution has it for Windows.
enum class Language { Verilog, Vhdl };
inline constexpr std::array<std::string_view, 2> languages{"verilog", "vhdl"};
[[nodiscard]] inline std::optional<Language> languageOf(std::string_view name) {
    return name == "verilog" ? std::optional{Language::Verilog} : name == "vhdl" ? std::optional{Language::Vhdl} : std::nullopt;
}

/// The files of a design started for `board`, the manifest last: a project is one once everything else is there.
[[nodiscard]] inline std::vector<File> files(const Board& board, Language language = Language::Verilog) {
    const auto constraints = std::format("{}.cst", board.id);
    const bool vhdl        = language == Language::Vhdl;
    const std::string_view source = vhdl ? "rtl/blink.vhd" : "rtl/blink.v";
    // What Yosys reads: the source, or what GHDL makes of it.
    const std::string_view verilog = vhdl ? "build/blink.v" : source;
    auto                   build   = nlohmann::json::array();
    if (vhdl)
        build.push_back(std::format("ghdl synth --std=08 --out=verilog {} -e blink > {}", source, verilog));
    // What SiliconForge runs: the generic synthesis, memories kept as they are written. GHDL numbers the wires it adds
    // (n12): hidden, as those Yosys adds are, or the window would list them among the signals of the source.
    build.push_back(std::format("yosys -q -p \"read_verilog {}; {}hierarchy -check -top blink; proc; opt; memory -nomap; opt; write_json build/blink.json\"", verilog,
                                vhdl ? "rename -hide */w:n[0123456789]*; " : ""));
    // What the chip takes: the synthesis for it, and its report.
    build.push_back(std::format("yosys -q -p \"read_verilog {}; synth_gowin -top blink -json build/synth.json; tee -q -o build/usage.json stat -json\"", verilog));
    // Place and route at the 27 MHz of the crystal of the board, then the bitstream.
    build.push_back(std::format("nextpnr-himbaechel -q --json build/synth.json --write build/pnr.json --device {} --vopt family={} --vopt cst={} --freq 27 --report build/timing.json",
                                board.device, board.family, constraints));
    build.push_back(std::format("gowin_pack -d {} -o build/blink.fs build/pnr.json", board.family));
    const nlohmann::json manifest{
        {"formatVersion", siliconforge::project::formatVersion},
        {"environment", "fpga"},
        {"board", board.id},
        {"sources", {source}},
        {"top", "blink"},
        {"build", std::move(build)},
        // Into the chip of the board, until its power is cut (its SRAM); `-f` writes its flash, which it starts from.
        {"program", {std::format("openFPGALoader -b {} build/blink.fs", board.loader)}},
        {"design", "build/blink.json"},
        {"constraints", constraints},
        {"usage", "build/usage.json"},
        {"timing", "build/timing.json"}};
    return {{std::string{source}, std::string{embedded::design(vhdl ? "blink-vhdl/blink.vhd" : "blink/blink.v")}},
            {constraints, std::string{embedded::design(std::format("blink/{}", constraints))}},
            {".gitignore", "# What the build writes: the netlist, the reports and the bitstream. The reports name the sources by their path\n# on the machine that built them.\nbuild/\n"},
            {std::string{siliconforge::project::manifestName}, manifest.dump(2) + "\n"}};
}

/// What can be started, for the page: `[{board, name, chip, files: [paths], languages: {verilog: [paths], vhdl:
/// [paths]}}]`. `files` are those of the design in Verilog, the language a design is started in unless another is asked.
[[nodiscard]] inline nlohmann::json toJson() {
    auto listed = nlohmann::json::array();
    for (const auto& board : boards) {
        const auto* described = circuit::BoardLibrary::builtin().find(board.id);
        const auto  pathsOf   = [&](Language language) {
            auto paths = nlohmann::json::array();
            for (const auto& file : files(board, language))
                paths.push_back(file.path);
            return paths;
        };
        listed.push_back({{"board", board.id},
                          {"name", described ? described->value("name", std::string{board.id}) : std::string{board.id}},
                          {"chip", described && described->contains("mcu") && !described->at("mcu").empty() ? described->at("mcu").front() : nlohmann::json(nullptr)},
                          {"files", pathsOf(Language::Verilog)},
                          {"languages", {{"verilog", pathsOf(Language::Verilog)}, {"vhdl", pathsOf(Language::Vhdl)}}}});
    }
    return listed;
}

}  // namespace siliconforge::app::starter
