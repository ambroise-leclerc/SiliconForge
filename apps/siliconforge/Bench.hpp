#pragma once

#include "Project.hpp"

#include <nlohmann/json.hpp>
#include <siliconforge/scenario/Scenario.hpp>

#include <algorithm>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

/// The bench of the window (ADR 0010, #60): the same engine and the same evidence as `siliconforge bench`, on the
/// scenarios and runs of the working directory. The page names a scenario or a run from the lists below and never
/// gives a path, so that an interface served to other machines cannot read or write elsewhere.
namespace siliconforge::app::bench {

/// Where the scenarios of the project are looked for, relative to the working directory.
inline const std::filesystem::path scenarioDirectory{"scenarios"};
/// Where the runs of the project are kept, relative to the working directory: what the command line writes by default.
inline const std::filesystem::path runDirectory{std::filesystem::path{".siliconforge"} / "runs"};

/// The working directory of the bench and what its scenarios may do (ADR 0012). An empty root is the current
/// directory, as for the command line; a session of the service gives its own directory, with bounds whose root is
/// that directory, so that a scenario reads no file outside it and runs for a bounded simulated time, and the quota
/// of that directory, which the evidence of a run keeps to.
struct Workspace {
    std::filesystem::path root;
    scenario::Bounds      bounds;
    project::Quota        quota;
    /// Held from the check of the quota to the evidence kept, when there is a quota: see project::Project::publication.
    std::mutex*           publication = nullptr;
};

/// Why a bench call was refused; `code` is one of the codes of WebBridge's error_code.
struct Refusal {
    std::string_view code;
    std::string      message;
};

/// A file name as the page may give it: one path component, no directory.
[[nodiscard]] inline bool plainName(std::string_view name) {
    return !name.empty() && name != "." && name != ".." && name.find_first_of("/\\") == std::string_view::npos;
}

/// True when `path`, relative to `root` (the working directory when empty), and each directory above it that exists
/// are what they seem: no link anywhere on the way. A link could lead the bench outside the project; the files of the
/// evidence are refused as links by the library, at the open itself.
[[nodiscard]] inline bool withoutLinks(const std::filesystem::path& path, const std::filesystem::path& root = {}) {
    std::filesystem::path walked = root;
    for (const auto& part : path) {
        walked /= part;
        std::error_code error;
        const auto      status = std::filesystem::symlink_status(walked, error);
        if (std::filesystem::is_symlink(status))
            return false;
    }
    return true;
}

/// Names the scenarios (`scenarios/*.json`) and the runs that hold a report, sorted.
[[nodiscard]] inline nlohmann::json list(const Workspace& workspace = {}) {
    const auto&    root      = workspace.root;
    auto           scenarios = nlohmann::json::array();
    auto           runs      = nlohmann::json::array();
    std::error_code error;
    std::vector<std::filesystem::path> files;
    if (withoutLinks(scenarioDirectory, root))
        for (std::filesystem::directory_iterator it{root / scenarioDirectory, error}, end; !error && it != end; it.increment(error))
            if (it->path().extension() == ".json" && std::filesystem::is_regular_file(it->symlink_status(error)))
                files.push_back(it->path());
    std::ranges::sort(files);
    for (const auto& file : files)
        scenarios.push_back(file.filename().string());
    std::vector<std::filesystem::path> directories;
    error.clear();
    if (withoutLinks(runDirectory, root))
        for (std::filesystem::directory_iterator it{root / runDirectory, error}, end; !error && it != end; it.increment(error))
            if (std::filesystem::is_directory(it->symlink_status(error)))
                directories.push_back(it->path());
    std::ranges::sort(directories);
    for (const auto& directory : directories) {
        const auto text = scenario::readReport(directory);  // Not the trace: a listing must stay cheap.
        if (!text)
            continue;
        const auto report = nlohmann::json::parse(*text, nullptr, false);
        runs.push_back({{"name", directory.filename().string()}, {"scenario", report.value("scenario", "")}, {"verdict", report.value("verdict", "")}});
    }
    return {{"scenarios", std::move(scenarios)}, {"runs", std::move(runs)}};
}

/// The evidence of a run as the page reads it: the report as the file holds it, and the trace.
[[nodiscard]] inline nlohmann::json describe(std::string_view name, const scenario::Evidence& evidence) {
    return {{"run", name},
            {"directory", (runDirectory / name).generic_string()},
            {"report", nlohmann::json::parse(evidence.report)},
            {"trace", evidence.trace ? nlohmann::json(*evidence.trace) : nlohmann::json(nullptr)}};
}

/// Opens the evidence kept for a run, whoever ran it.
[[nodiscard]] inline std::expected<nlohmann::json, Refusal> open(std::string_view name, const Workspace& workspace = {}) {
    if (!plainName(name) || !withoutLinks(runDirectory / name, workspace.root))
        return std::unexpected(Refusal{"siliconforge.unknownRun", std::string{"Unknown run: "} + std::string{name}});
    auto evidence = scenario::readEvidence(workspace.root / runDirectory / name);
    if (!evidence)
        return std::unexpected(Refusal{"siliconforge.unknownRun", evidence.error()});
    return describe(name, *evidence);
}

/// Runs a scenario of the project and keeps its evidence where the command line does, replacing the run of the same
/// scenario. `previous` is the report that was there before, `identical` whether this run reproduced it byte for byte:
/// the same inputs on the same engine give the same report, so a difference is a change of inputs or of behavior.
[[nodiscard]] inline std::expected<nlohmann::json, Refusal> run(std::string_view file, const Workspace& workspace = {}) {
    const std::filesystem::path path = scenarioDirectory / std::string{file};
    const auto&                 root = workspace.root;
    std::error_code error;
    if (!plainName(file) || !withoutLinks(path, root) || !std::filesystem::is_regular_file(root / path, error))
        return std::unexpected(Refusal{"siliconforge.unknownScenario", std::string{"Unknown scenario: "} + std::string{file}});
    const auto evidence  = scenario::defaultEvidenceDirectory(path);
    const auto directory = root / evidence;
    if (!withoutLinks(evidence, root))
        return std::unexpected(Refusal{"siliconforge.evidenceNotKept", evidence.generic_string() + " is or goes through a link: the evidence stays inside the project"});
    const auto before = scenario::readReport(directory);
    // Read here and prepared from its text, so that the report names the scenario relative to the working directory,
    // as the command line run from that directory does.
    std::ifstream stream{root / path, std::ios::binary};
    std::string   text;
    if (stream.is_open())
        text.assign(std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{});
    const auto report = !stream.is_open() || stream.bad() ? scenario::run(std::unexpected(scenario::Problem{scenario::Problem::Cause::Unreadable, {}, {},
                                                                                         "Cannot read the scenario " + path.string(), {}}))
                                        : scenario::run(scenario::Scenario::prepare(text, root / scenarioDirectory, path.generic_string(), workspace.bounds));
    // A cancelled run is not a result: the evidence of the run before stays.
    if (workspace.bounds.cancelled && workspace.bounds.cancelled())
        return std::unexpected(Refusal{"siliconforge.cancelled", "The run was cancelled: its evidence was not kept"});
    std::unique_lock<std::mutex> published;
    if (workspace.quota.limited()) {
        if (workspace.publication)
            published = std::unique_lock{*workspace.publication};
        // The evidence replaces report.json and trace.vcd of the previous run of the scenario (or removes the trace),
        // and leaves whatever else its directory holds. The report is measured as keepEvidence writes it, with room for
        // the digest of the trace it adds.
        const auto& quota = workspace.quota;
        auto        now   = project::usage(root.empty() ? std::filesystem::path{"."} : root);
        for (const auto* name : {"report.json", "trace.vcd"}) {
            std::error_code ignored;
            if (std::filesystem::is_regular_file(std::filesystem::symlink_status(directory / name, ignored))) {
                now.bytes -= std::min(now.bytes, std::filesystem::file_size(directory / name, ignored));
                now.files -= std::min<std::size_t>(now.files, 1);
            }
        }
        const auto bytes = now.bytes + report.trace.size() + 256 +
                           scenario::toJson(report, report.trace.empty() ? "" : "trace.vcd").dump(2, ' ', false, nlohmann::json::error_handler_t::replace).size();
        const auto files = now.files + (report.trace.empty() ? 1 : 2);
        if ((quota.bytes != 0 && bytes > quota.bytes) || (quota.files != 0 && files > quota.files))
            return std::unexpected(Refusal{project::code::overQuota,
                                           std::format("The evidence of {} would bring the working directory to {} bytes in {} files, beyond its quota of {} bytes "
                                                       "and {} files: it was not kept",
                                                       std::string{file}, bytes, files, quota.bytes, quota.files)});
    }
    const auto kept = scenario::keepEvidence(report, directory);
    if (!kept)
        return std::unexpected(Refusal{"siliconforge.evidenceNotKept", kept.error()});
    // What was just written, not read back: another client may be replacing it, and the result must be this run.
    auto result = describe(directory.filename().string(),
                           scenario::Evidence{*kept, report.trace.empty() ? std::nullopt : std::optional<std::string>{report.trace}});
    result["exitCode"]  = scenario::exitCode(report.verdict);
    result["previous"]  = before ? nlohmann::json::parse(*before) : nlohmann::json(nullptr);
    result["identical"] = before && *before == *kept;
    return result;
}

}  // namespace siliconforge::app::bench
