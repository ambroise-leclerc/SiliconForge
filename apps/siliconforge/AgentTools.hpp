#pragma once

#include <nlohmann/json.hpp>
#include <siliconforge/scenario/Scenario.hpp>

#include <webfront/BridgeError.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

/// The tools of the agent (ADR 0011, #76), as the window defines them: the agent client launched in the terminal acts on
/// the emulation the person sees, and each call shows in the window. WebFront's MCP of the application serves them
/// (ApplicationMcp.hpp).
namespace siliconforge::app::mcp {

/// A tool that could not act on its arguments: the agent reads the message as the result of its call (isError).
struct ToolError : webfront::BridgeError {
    explicit ToolError(const std::string& message) : webfront::BridgeError{"siliconforge.tool", message} {}
};

struct Tool {
    std::string    name;
    std::string    title;
    std::string    description;
    nlohmann::json inputSchema;
    /// The tool changes the emulation shown in the window: refused while the person keeps the controls.
    bool           changesEmulation{false};
    std::function<nlohmann::json(const nlohmann::json& arguments)> call{};
    /// In place of `call`, for a tool that waits (for the emulation, a scenario): it may block its thread for seconds, and
    /// gives up when `stopped` says so.
    std::function<nlohmann::json(const nlohmann::json& arguments, const std::function<bool()>& stopped)> wait{};
    /// The change a tool that only reads may also be asked to make, after `wait` or `call`, when `writesAllowed` says so
    /// (the load of bench_run). Such a tool stays callable while the person keeps the controls.
    std::function<nlohmann::json(const nlohmann::json& arguments, nlohmann::json result, bool writesAllowed)> finish{};
    /// `wait` runs scenarios: on the worker of the bench, one at a time, and a run queued there holds no other tool.
    bool onBench{false};
};

/// The longest evidence, report and trace together, that a result of bench_run carries: the MCP bounds a result, its
/// structured content and its text (applicationmcp::resultLimit), and escaping makes them longer than this.
inline constexpr std::size_t evidenceInResultLimit = 8 * 1024 * 1024;

/// What the journal says of a call refused because the person keeps the controls.
inline constexpr std::string_view controlsKept = "The person keeps the controls of the window: the tools that change the emulation are off "
                                                 "(\"Let the agent drive\" in the window). Read-only tools still answer.";

/// One call of a tool, as the window's journal shows it.
struct Activity {
    std::string    tool;
    nlohmann::json arguments;
    bool           ok{true};
    std::string    summary;  ///< The result or the error, shortened.
    nlohmann::json result;   ///< What the tool returned (null on an error).
};

/// Takes the report and the trace out of a result of bench_run longer than `limit`, and says where they are: the run
/// keeps them in its evidence. A serial output makes a report as long as the trace.
inline void boundEvidence(nlohmann::json& answer, std::size_t limit) {
    const auto size = [](const nlohmann::json& value) {
        return value.is_string() ? value.get_ref<const std::string&>().size()
                                 : value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).size();
    };
    if (!answer.contains("report") || !answer.contains("trace") || size(answer["report"]) + size(answer["trace"]) <= limit)
        return;
    answer["reportDigest"] = scenario::reportDigest(answer["report"]);
    answer.erase("report");
    answer.erase("trace");
    answer["evidenceOmitted"] = std::format("Too long for a result: report.json and trace.vcd are in .siliconforge/runs/{}",
                                            answer.value("run", std::string{}));
}

/// A result or an error as the journal shows it: at most 300 bytes, not cut in the middle of a UTF-8 sequence.
[[nodiscard]] inline std::string shorten(std::string text) {
    constexpr std::size_t limit = 300;
    if (text.size() > limit) {
        auto end = limit;
        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)  // Within a character: before it.
            --end;
        text.resize(end);
        text += "…";
    }
    return text;
}

/// The entry of the journal for a tool that answered `value`.
[[nodiscard]] inline Activity answered(std::string tool, nlohmann::json arguments, const nlohmann::json& value) {
    auto summary = shorten(value.is_string() ? value.get<std::string>()
                                             : value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    return {.tool = std::move(tool), .arguments = std::move(arguments), .ok = true, .summary = std::move(summary), .result = value};
}

/// The text of a result, as the model reads it. It may hold bytes that are not UTF-8 (the serial output of a firmware):
/// they are replaced.
[[nodiscard]] inline std::string resultText(const nlohmann::json& value) {
    return value.is_string() ? value.get<std::string>() : value.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
}

/// The arguments of a tool, read with the message the agent needs to fix its call.
inline const nlohmann::json& argument(const nlohmann::json& arguments, std::string_view name, nlohmann::json::value_t type) {
    const auto found = arguments.find(name);
    const auto fits  = found != arguments.end() &&
                      (found->type() == type || (type == nlohmann::json::value_t::number_float && found->is_number()));
    if (!fits)
        throw ToolError{std::format("The argument {} is missing or is not a {}", name,
                                    type == nlohmann::json::value_t::string ? "string" : type == nlohmann::json::value_t::boolean ? "boolean" : "number")};
    return *found;
}
inline std::string text(const nlohmann::json& arguments, std::string_view name) {
    return argument(arguments, name, nlohmann::json::value_t::string).get<std::string>();
}
inline double number(const nlohmann::json& arguments, std::string_view name) {
    return argument(arguments, name, nlohmann::json::value_t::number_float).get<double>();
}
/// An optional boolean argument, checked before the tool acts: a wrong type must not leave half of it done.
inline bool flag(const nlohmann::json& arguments, std::string_view name, bool absent) {
    return arguments.contains(name) ? argument(arguments, name, nlohmann::json::value_t::boolean).get<bool>() : absent;
}
/// An optional count (an integer of 0 or more).
inline std::size_t count(const nlohmann::json& arguments, std::string_view name, std::size_t absent) {
    const auto found = arguments.find(name);
    if (found == arguments.end())
        return absent;
    if (!found->is_number_unsigned() && !(found->is_number_integer() && found->get<std::int64_t>() >= 0))
        throw ToolError{std::format("The argument {} is an integer of 0 or more", name)};
    return found->get<std::size_t>();
}

/// Keep a complete UTF-8 character together when a bounded read cuts through it.
inline std::size_t serialChunkSize(std::string_view output, std::size_t start, std::size_t limit) {
    auto end = start + std::min(limit, output.size() - start);
    if (end == output.size()) return end - start;
    auto lead = end;
    while (lead > start && (static_cast<unsigned char>(output[lead]) & 0xc0) == 0x80) --lead;
    const auto byte = static_cast<unsigned char>(output[lead]);
    const std::size_t width = byte >= 0xc2 && byte <= 0xdf ? 2 : byte >= 0xe0 && byte <= 0xef ? 3 : byte >= 0xf0 && byte <= 0xf4 ? 4 : 1;
    if (lead < end && lead + width > end && lead + width <= output.size()) {
        bool continuation = true;
        for (auto i = lead + 1; i < lead + width; ++i)
            continuation &= (static_cast<unsigned char>(output[i]) & 0xc0) == 0x80;
        if (continuation) end = lead;
    }
    return end - start;
}

}  // namespace siliconforge::app::mcp
