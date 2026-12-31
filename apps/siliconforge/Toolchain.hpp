#pragma once

#include "Process.hpp"
#include "Project.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// The synthesis toolchain installed on the workstation (ADR 0014, decision 7, #346): the application embeds no
/// compiler, it finds the programs of the open chain (OSS CAD Suite: Yosys, nextpnr, the Gowin packer, openFPGALoader,
/// Icarus Verilog, GHDL) and says which are missing.
///
/// A program is looked for in the PATH of the application. A suite that is unpacked but not activated is found by
/// SILICONFORGE_OSS_CAD_SUITE, the directory that holds its `bin`: its `bin` and `lib` then come first in the PATH the
/// commands of a project are run with, as the `environment` script of the suite would put them.
///
/// GHDL has a variable of its own, SILICONFORGE_GHDL, the directory of an unpacked release of it: the suite for Windows
/// does not have GHDL (#299). It comes after the suite, whose own GHDL, where it has one, is the one that runs.
namespace siliconforge::app::toolchain {

/// The directory of an unpacked OSS CAD Suite, for one that is not in the PATH.
inline constexpr std::string_view suiteVariable = "SILICONFORGE_OSS_CAD_SUITE";
/// The directory of an unpacked GHDL, for one that is neither in the PATH nor in the suite.
inline constexpr std::string_view ghdlVariable = "SILICONFORGE_GHDL";

struct Tool {
    std::string                          name;      ///< As it is run: "yosys"
    std::string                          role;      ///< What it is for, in a few words
    bool                                 needed{false};  ///< A design cannot be built without it
    std::optional<std::filesystem::path> path;
    std::string                          version;   ///< The first line it prints of itself, when it was asked
};

struct Toolchain {
    std::vector<Tool>                    tools;
    std::optional<std::filesystem::path> suite;        ///< The suite SILICONFORGE_OSS_CAD_SUITE names, when it is one
    std::string                          problem;      ///< What is wrong with one of the variables, when it names nothing usable
    std::map<std::string, std::string>   environment;  ///< What a command of a project is run with

    /// Whether a design can be synthesized: Yosys is there.
    [[nodiscard]] bool ready() const {
        for (const auto& tool : tools)
            if (tool.needed && !tool.path)
                return false;
        return true;
    }

    /// What sf.toolchain gives the page.
    [[nodiscard]] nlohmann::json toJson() const {
        nlohmann::json listed = nlohmann::json::array();
        for (const auto& tool : tools)
            listed.push_back({{"name", tool.name},
                              {"role", tool.role},
                              {"needed", tool.needed},
                              {"found", tool.path.has_value()},
                              {"path", tool.path ? nlohmann::json(project::detail::toUtf8(*tool.path)) : nlohmann::json(nullptr)},
                              {"version", tool.version}});
        return {{"ready", ready()},
                {"suite", suite ? nlohmann::json(project::detail::toUtf8(*suite)) : nlohmann::json(nullptr)},
                {"suiteVariable", suiteVariable},
                {"ghdlVariable", ghdlVariable},
                {"problem", problem.empty() ? nlohmann::json(nullptr) : nlohmann::json(problem)},
                {"tools", std::move(listed)}};
    }
};

/// Finds the chain from `environment` (that of the application by default). Yosys is asked its version, with a short
/// time limit: a program that does not answer is still found, without a version.
[[nodiscard]] inline Toolchain discover(std::map<std::string, std::string> environment = terminal::currentEnvironment()) {
    Toolchain found;
#if defined(_WIN32)
    constexpr char separator = ';';
#else
    constexpr char separator = ':';
#endif
    const auto putFirst = [&](std::string directories) {
        for (auto& [name, value] : environment)
            if (terminal::variableName(name) == "PATH") {
                value = std::move(directories) + separator + value;
                return;
            }
        environment["PATH"] = std::move(directories);
    };
    // GHDL before the suite, so that the suite ends up ahead of it: the libraries of a release of GHDL for Windows have
    // the names of some the programs of the suite load.
    if (const auto root = terminal::findVariable(environment, terminal::variableName(ghdlVariable)); root && !root->empty()) {
        const auto      directory = std::filesystem::path{*root};
        std::error_code error;
        if (std::filesystem::is_directory(directory / "bin", error))
            putFirst((directory / "bin").string());
        else
            found.problem = std::string{ghdlVariable} + " names " + *root + ", which has no bin directory: not an unpacked GHDL";
    }
    // A suite that is not activated: its programs first in the PATH, with the libraries they load beside them.
    if (const auto root = terminal::findVariable(environment, terminal::variableName(suiteVariable)); root && !root->empty()) {
        const auto      directory = std::filesystem::path{*root};
        std::error_code error;
        if (std::filesystem::is_directory(directory / "bin", error)) {
            found.suite = directory;
            putFirst((directory / "bin").string() + separator + (directory / "lib").string());
        } else {
            found.problem += (found.problem.empty() ? "" : ". ") + std::string{suiteVariable} + " names " + *root + ", which has no bin directory: not an unpacked OSS CAD Suite";
        }
    }
    const auto path = terminal::searchPath(environment);
    found.tools     = {{"yosys", "synthesis: the netlist a design is run from", true, {}, {}},
                       {"nextpnr-himbaechel", "place and route, for a real board", false, {}, {}},
                       {"gowin_pack", "the bitstream of a Gowin FPGA, for a real board", false, {}, {}},
                       {"openFPGALoader", "programs a real board", false, {}, {}},
                       {"iverilog", "Icarus Verilog: a reference simulation", false, {}, {}},
                       {"ghdl", "turns VHDL into the Verilog Yosys reads", false, {}, {}}};
    for (auto& tool : found.tools)
        tool.path = terminal::find(tool.name, path);
    // Run by its path, without a shell: nothing of the path is expanded, and no other `yosys` (one of the directory the
    // application was started in, which the command interpreter of Windows looks at first) is run in its place.
    if (auto& yosys = found.tools.front(); yosys.path) {
        const auto asked = process::run(*yosys.path, {"-V"}, {}, environment, std::chrono::seconds{10}, 4096);
        if (asked.started && !asked.timedOut && asked.exitCode == 0)
            yosys.version = asked.output.substr(0, asked.output.find_first_of("\r\n"));
    }
    found.environment = std::move(environment);
    return found;
}

}  // namespace siliconforge::app::toolchain
