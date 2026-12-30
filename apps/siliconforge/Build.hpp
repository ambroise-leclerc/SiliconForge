#pragma once

#include "Toolchain.hpp"

#include <siliconforge/scenario/Project.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <map>
#include <optional>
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

    [[nodiscard]] bool ok() const noexcept { return result.started && !result.timedOut && !result.stopped && result.exitCode == 0; }
    [[nodiscard]] nlohmann::json toJson() const {
        return {{"command", command},
                {"started", result.started},
                {"timedOut", result.timedOut},
                {"stopped", result.stopped},
                {"exitCode", result.exitCode},
                {"seconds", std::round(seconds * 1000.0) / 1000.0},
                {"output", result.output},
                {"truncated", result.truncated}};
    }
};

struct Outcome {
    std::vector<Step>       steps;        ///< Those that ran: the build stops at the first that fails
    std::vector<Diagnostic> diagnostics;  ///< Of all of them, in their order

    bool                    halted{false};  ///< The build was asked to stop (run())

    /// The build was asked to stop: the command that was running was ended, and those after it did not run.
    [[nodiscard]] bool stopped() const noexcept { return halted; }
    /// Every command of the manifest ran, and ended well.
    [[nodiscard]] bool ok(std::size_t commands) const noexcept {
        return steps.size() == commands && std::ranges::all_of(steps, [](const Step& step) { return step.ok(); });
    }
};

/// The end of a UTF-8 text: at most its last `kept` bytes, from the start of a character (cutting inside one would
/// leave bytes that are no text).
[[nodiscard]] inline std::string tail(std::string text, std::size_t kept) {
    if (text.size() <= kept)
        return text;
    auto from = text.size() - kept;
    while (from < text.size() && (static_cast<unsigned char>(text[from]) & 0xC0) == 0x80)  // A continuation byte: not a start
        ++from;
    text.erase(0, from);
    return text;
}

/// What a design uses of a chip (#346), read from the report Yosys writes with `stat -json` once the design is
/// synthesized for the chip (`synth_gowin`): the cells of the whole design by type, and for a family that is known what
/// they take of each resource the description of the chip counts (`resources`: luts, registers, blockRams, plls).
///
/// It is what the synthesis says, before placement: an estimate of what the chip will hold, not what a bitstream uses.
struct Usage {
    struct Resource {
        std::string                  name;       ///< As the description of the chip names it: "luts", "registers"...
        std::uint64_t                used{0};
        std::optional<std::uint64_t> available;  ///< What the chip holds, when its description says it
    };
    std::map<std::string, std::uint64_t> cells;      ///< The cells of the whole design, by type
    std::vector<Resource>                resources;  ///< Empty for a family whose cells are not known

    [[nodiscard]] nlohmann::json toJson() const {
        auto counted = nlohmann::json::array();
        for (const auto& resource : resources)
            counted.push_back({{"name", resource.name},
                               {"used", resource.used},
                               {"available", resource.available ? nlohmann::json(*resource.available) : nlohmann::json(nullptr)},
                               {"over", resource.available && resource.used > *resource.available}});
        return {{"cells", cells}, {"resources", std::move(counted)}};
    }
};

namespace detail {
/// The resource of a Gowin chip a cell of `synth_gowin` takes one of, nothing for a cell that takes none of those
/// counted (a buffer, a constant, a multiplexer of the slice).
[[nodiscard]] inline std::optional<std::string_view> gowinResource(std::string_view cell) {
    // A lookup table of one to four inputs, and the adder of a slice, which takes the table of its slice.
    if (cell == "ALU" || (cell.size() == 4 && cell.starts_with("LUT") && cell[3] >= '1' && cell[3] <= '4'))
        return "luts";
    if (cell.starts_with("DFF") || cell.starts_with("DL"))  // Flip-flops (DFF, DFFE, DFFR, DFFCE...) and latches (DL, DLCE...)
        return "registers";
    static constexpr std::string_view memories[] = {"SP",  "SPX9",  "SDP",  "SDPX9",  "SDPB", "SDPX9B", "DP",   "DPX9",
                                                    "DPB", "DPX9B", "pROM", "pROMX9", "rSDP", "rSDPX9", "rROM", "rROMX9"};
    if (std::ranges::find(memories, cell) != std::ranges::end(memories))
        return "blockRams";
    if (cell == "rPLL" || cell == "PLLVR" || cell == "PLL")
        return "plls";
    return std::nullopt;
}
}  // namespace detail

/// Reads a report of `stat -json`. `family` is the family of the chip ("gowin.gw1ns-4"), `holds` the `resources` of
/// its description; both may be empty (a project that names no chip): the cells are then all there is to say.
[[nodiscard]] inline std::expected<Usage, std::string> usageOf(std::string_view report, std::string_view family, const nlohmann::json& holds) {
    const auto document = nlohmann::json::parse(report, nullptr, false);
    if (document.is_discarded() || !document.is_object())
        return std::unexpected{std::string{"Not a JSON document: the report Yosys writes with stat -json is expected"}};
    // The whole design, or its only module (a report of one module has no total in every version of Yosys).
    const nlohmann::json* counts = nullptr;
    if (const auto design = document.find("design"); design != document.end() && design->is_object() && design->contains("num_cells_by_type"))
        counts = &design->at("num_cells_by_type");
    else if (const auto modules = document.find("modules"); modules != document.end() && modules->is_object() && modules->size() == 1 &&
             modules->begin()->is_object() && modules->begin()->contains("num_cells_by_type"))
        counts = &modules->begin()->at("num_cells_by_type");
    if (!counts || !counts->is_object())
        return std::unexpected{std::string{"Not a report of Yosys stat -json: it has no count of cells by type (\"num_cells_by_type\")"}};
    Usage usage;
    for (const auto& [type, count] : counts->items()) {
        if (!count.is_number_unsigned())
            return std::unexpected{std::format("Not a report of Yosys stat -json: the count of {} is not a number", type)};
        usage.cells[type] = count.get<std::uint64_t>();
    }
    if (family.starts_with("gowin")) {
        for (const std::string_view name : {"luts", "registers", "blockRams", "plls"}) {
            Usage::Resource resource{std::string{name}, 0, std::nullopt};
            if (holds.is_object())  // Else nothing is said of what the chip holds
                if (const auto held = holds.find(std::string{name}); held != holds.end() && held->is_number_integer() && held->get<std::int64_t>() >= 0)
                    resource.available = held->get<std::uint64_t>();
            usage.resources.push_back(std::move(resource));
        }
        for (const auto& [type, count] : usage.cells)
            if (const auto taken = detail::gowinResource(type))
                std::ranges::find(usage.resources, *taken, &Usage::Resource::name)->used += count;
    }
    return usage;
}

/// What place and route says of a design (#381), read from the report nextpnr writes with `--report`: for each clock
/// the frequency the placed design reaches and the one that was asked for, and what the placed design takes of the
/// chip, by kind of cell, with what the chip has of it. The critical paths of the report are not read: they name the
/// sources by the path they had on the machine that ran the tools.
struct Timing {
    struct Clock {
        std::string           name;        ///< The net of the clock, as nextpnr names it
        double                achieved{0};  ///< MHz
        std::optional<double> constraint;  ///< MHz, when one was asked for (`--freq`, or a constraint of the design)
        [[nodiscard]] bool    met() const noexcept { return !constraint || achieved >= *constraint; }
    };
    std::vector<Clock>           clocks;  ///< By name
    std::vector<Usage::Resource> placed;  ///< The kinds of cells the design uses at least one of, by name

    [[nodiscard]] nlohmann::json toJson() const {
        auto timed = nlohmann::json::array(), taken = nlohmann::json::array();
        for (const auto& clock : clocks)
            timed.push_back({{"name", clock.name},
                             {"achieved", clock.achieved},
                             {"constraint", clock.constraint ? nlohmann::json(*clock.constraint) : nlohmann::json(nullptr)},
                             {"met", clock.met()}});
        for (const auto& resource : placed)
            taken.push_back({{"name", resource.name},
                             {"used", resource.used},
                             {"available", resource.available ? nlohmann::json(*resource.available) : nlohmann::json(nullptr)},
                             {"over", resource.available && resource.used > *resource.available}});
        return {{"clocks", std::move(timed)}, {"placed", std::move(taken)}};
    }
};

/// Reads a report of nextpnr (`--report`).
[[nodiscard]] inline std::expected<Timing, std::string> timingOf(std::string_view report) {
    const auto document = nlohmann::json::parse(report, nullptr, false);
    if (document.is_discarded() || !document.is_object())
        return std::unexpected{std::string{"Not a JSON document: the report nextpnr writes with --report is expected"}};
    const auto fmax = document.find("fmax"), utilization = document.find("utilization");
    if (fmax == document.end() || !fmax->is_object() || utilization == document.end() || !utilization->is_object())
        return std::unexpected{std::string{"Not a report of nextpnr --report: it has no \"fmax\" and \"utilization\""}};
    const auto positive = [](const nlohmann::json& value) { return value.is_number() && value.get<double>() >= 0 && std::isfinite(value.get<double>()); };
    Timing     timing;
    for (const auto& [name, clock] : fmax->items()) {
        if (!clock.is_object() || !clock.contains("achieved") || !positive(clock.at("achieved")))
            return std::unexpected{std::format("Not a report of nextpnr --report: the clock {} has no frequency (\"achieved\")", name)};
        Timing::Clock read{name, clock.at("achieved").get<double>(), std::nullopt};
        if (const auto constraint = clock.find("constraint"); constraint != clock.end() && positive(*constraint))
            read.constraint = constraint->get<double>();
        timing.clocks.push_back(std::move(read));
    }
    for (const auto& [name, count] : utilization->items()) {
        if (!count.is_object() || !count.contains("used") || !count.at("used").is_number_unsigned())
            return std::unexpected{std::format("Not a report of nextpnr --report: the count of {} is not a number (\"used\")", name)};
        if (count.at("used").get<std::uint64_t>() == 0)
            continue;
        Usage::Resource resource{name, count.at("used").get<std::uint64_t>(), std::nullopt};
        if (const auto available = count.find("available"); available != count.end() && available->is_number_unsigned())
            resource.available = available->get<std::uint64_t>();
        timing.placed.push_back(std::move(resource));
    }
    return timing;
}

/// Runs `commands` in `directory`, in their order, with the environment of the toolchain (the programs of a suite that
/// is not activated are then found by their name). Stops at the first that does not end well. `stop`, when given, is
/// asked before each command, and while one runs, whether the build is to stop: the command is then ended, with what
/// it started, and no other is run.
[[nodiscard]] inline Outcome run(const std::vector<std::string>& commands, const std::filesystem::path& directory, const std::map<std::string, std::string>& environment,
                                 std::chrono::milliseconds limit = maxCommandTime, const std::function<bool()>& stop = {}) {
    Outcome outcome;
    for (const auto& command : commands) {
        if (stop && stop()) {
            outcome.halted = true;
            break;
        }
        const auto began = std::chrono::steady_clock::now();
        Step       step{command, process::shell(command, directory, environment, limit, maxCommandOutput, stop), 0};
        step.seconds   = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        outcome.halted = step.result.stopped;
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
