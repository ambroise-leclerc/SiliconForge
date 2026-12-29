#pragma once

#include "Toolchain.hpp"

#include <siliconforge/scenario/Project.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

/// Building a project (ADR 0014, decision 7, #346): the commands of its manifest are run in its directory, one after
/// the other, until one fails; what they print is kept, and the messages of the tools that name a place in a source
/// (Yosys, Icarus Verilog, GHDL) are read as diagnostics the editor can show.
///
/// A manifest comes with the project: a project that was cloned names commands its author chose. They are run only
/// once the person has seen them: the caller gives back, as its approval, the very commands it was shown.
namespace siliconforge::app::build {

/// A command may run this long, and this much of what it prints is kept.
inline constexpr std::chrono::minutes maxCommandTime{10};
inline constexpr std::size_t          maxCommandOutput = 1024 * 1024;

/// A message of a tool about a place of a source file.
struct Diagnostic {
    std::string file;      ///< As the tool names it: relative to the directory of the project when the command was
    int         line{0};   ///< From 1; 0 when the message names no line
    int         column{0}; ///< From 1; 0 when the tool gives none
    std::string severity;  ///< "error" or "warning"
    std::string message;

    [[nodiscard]] nlohmann::json toJson() const {
        return {{"file", file}, {"line", line}, {"column", column}, {"severity", severity}, {"message", message}};
    }
};

/// The messages of `output` that are errors or warnings, in their order. Read from what the tools print:
///   rtl/top.v:12: ERROR: syntax error, unexpected ';'        (Yosys)
///   rtl/top.v:4: Warning: Identifier `\c' is implicitly declared.
///   ERROR: Module `\sub' referenced in module `\top' ...     (no place)
///   rtl/top.v:2: syntax error                                (Icarus Verilog)
///   rtl/top.v:5: error: Unknown module type: sub
///   rtl/top.vhd:12:5: error: ...                             (a column: GHDL, a C compiler)
///   rtl/top.vhd:12:5: no declaration for "clk"               (GHDL: an error is what it does not call otherwise)
///   rtl/top.vhd:14:9:warning: ...                            (no blank after the place)
[[nodiscard]] inline std::vector<Diagnostic> diagnosticsOf(std::string_view output) {
    std::vector<Diagnostic> found;
    // What a message begins with, once its place is read, and what it then is.
    struct Kind {
        std::string_view prefix;
        std::string_view severity;
        bool             kept;  ///< The prefix is part of the message ("syntax error")
    };
    static constexpr Kind kinds[] = {{"ERROR:", "error", false},     {"Error:", "error", false},   {"error:", "error", false},
                                     {"Warning:", "warning", false}, {"warning:", "warning", false}, {"syntax error", "error", true}};
    // What follows a place and is no diagnostic: a remark attached to the one before.
    static constexpr std::string_view remarks[] = {"note:", "Note:", "info:", "Info:"};
    const auto                        trimmed   = [](std::string_view text) {
        while (!text.empty() && text.front() == ' ')
            text.remove_prefix(1);
        return text;
    };
    const auto            kindOf  = [](std::string_view text) -> const Kind* {
        for (const auto& kind : kinds)
            if (text.starts_with(kind.prefix))
                return &kind;
        return nullptr;
    };
    const auto number = [](std::string_view text) {
        int value = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc{} && end == text.data() + text.size() && value > 0 ? value : 0;
    };
    while (!output.empty()) {
        const auto end  = output.find('\n');
        auto       line = output.substr(0, end);
        output          = end == std::string_view::npos ? std::string_view{} : output.substr(end + 1);
        if (!line.empty() && line.back() == '\r')
            line.remove_suffix(1);
        if (const auto* kind = kindOf(line); kind && !kind->kept) {  // A message without a place
            found.push_back({{}, 0, 0, std::string{kind->severity}, std::string{trimmed(line.substr(kind->prefix.size()))}});
            continue;
        }
        // <file>:<line>: or <file>:<line>:<column>: then the message. The file may hold a colon of its own (a drive):
        // the place is the first ":<digits>:" that a message follows.
        for (std::size_t colon = line.find(':'); colon != std::string_view::npos; colon = line.find(':', colon + 1)) {
            const auto next = line.find(':', colon + 1);
            if (next == std::string_view::npos)
                break;
            const auto at = number(line.substr(colon + 1, next - colon - 1));
            if (at == 0)
                continue;
            auto rest   = line.substr(next + 1);
            int  column = 0;
            if (const auto third = rest.find(':'); third != std::string_view::npos && number(rest.substr(0, third)) != 0) {
                column = number(rest.substr(0, third));
                rest.remove_prefix(third + 1);
            }
            rest = trimmed(rest);
            if (colon == 0 || rest.empty())
                continue;
            if (const auto* kind = kindOf(rest)) {
                found.push_back({std::string{line.substr(0, colon)}, at, column, std::string{kind->severity},
                                 std::string{kind->kept ? rest : trimmed(rest.substr(kind->prefix.size()))}});
                break;
            }
            // A place with its column and a message that is called nothing: an error, as GHDL prints them. A remark
            // is left out. Without a column the line may be anything (a time, a progress), and is left out too.
            if (column != 0 && std::ranges::none_of(remarks, [&](std::string_view remark) { return rest.starts_with(remark); })) {
                found.push_back({std::string{line.substr(0, colon)}, at, column, "error", std::string{rest}});
                break;
            }
        }
    }
    return found;
}

/// One command of the build, as it ran.
struct Step {
    std::string     command;
    process::Result result;
    double          seconds{0};

    [[nodiscard]] bool ok() const noexcept { return result.started && !result.timedOut && result.exitCode == 0; }
    [[nodiscard]] nlohmann::json toJson() const {
        return {{"command", command},
                {"started", result.started},
                {"timedOut", result.timedOut},
                {"exitCode", result.exitCode},
                {"seconds", std::round(seconds * 1000.0) / 1000.0},
                {"output", result.output},
                {"truncated", result.truncated}};
    }
};

struct Outcome {
    std::vector<Step>       steps;        ///< Those that ran: the build stops at the first that fails
    std::vector<Diagnostic> diagnostics;  ///< Of all of them, in their order

    /// Every command of the manifest ran, and ended well.
    [[nodiscard]] bool ok(std::size_t commands) const noexcept {
        return steps.size() == commands && std::ranges::all_of(steps, [](const Step& step) { return step.ok(); });
    }
};

/// Runs `commands` in `directory`, in their order, with the environment of the toolchain (the programs of a suite that
/// is not activated are then found by their name). Stops at the first that does not end well.
[[nodiscard]] inline Outcome run(const std::vector<std::string>& commands, const std::filesystem::path& directory, const std::map<std::string, std::string>& environment,
                                 std::chrono::milliseconds limit = maxCommandTime) {
    Outcome outcome;
    for (const auto& command : commands) {
        const auto began = std::chrono::steady_clock::now();
        Step       step{command, process::shell(command, directory, environment, limit, maxCommandOutput), 0};
        step.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        for (auto& diagnostic : diagnosticsOf(step.result.output))
            outcome.diagnostics.push_back(std::move(diagnostic));
        const bool ok = step.ok();
        outcome.steps.push_back(std::move(step));
        if (!ok)
            break;
    }
    return outcome;
}

}  // namespace siliconforge::app::build
