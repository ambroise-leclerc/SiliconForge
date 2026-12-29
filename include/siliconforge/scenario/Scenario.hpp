#pragma once

#include <nlohmann/json.hpp>
#include <siliconforge/core/Pin.hpp>
#include <siliconforge/core/Types.hpp>

#include <cstddef>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// Bench scenarios (ADR 0010): a versioned file references a circuit and a firmware (or the design of an FPGA), fixes the initial state, then
/// orders stimuli, bounded waits and measurements. The command line (`siliconforge bench`) and the window run them
/// through this engine, so both produce the same report from the same inputs.
namespace siliconforge::scenario {

/// The scenario format this engine reads (`formatVersion`).
inline constexpr int formatVersion = 1;

/// Version of the engine, recorded in every report.
[[nodiscard]] std::string_view engineVersion() noexcept;

/// One input of a run, identified by the SHA-256 of its bytes.
struct Input {
    std::string role;  ///< "scenario", "circuit", then "firmware", or "netlist" and "constraints" for a design.
    std::string path;  ///< As given: on the command line for the scenario, in the scenario for the others.
    std::string sha256;
};

/// Why a scenario cannot run on this bench. Found before the run starts, except a step scheduled before the time
/// the previous steps need at least.
struct Problem {
    enum class Cause {
        Unreadable,  ///< A file cannot be read, or is not JSON.
        Version,     ///< Unknown `formatVersion`.
        Schema,      ///< The scenario breaks schemas/scenario.schema.json or one of its rules.
        Wiring,      ///< The circuit is invalid or does not fit the chip.
        Resource,    ///< Something the scenario refers to is missing: MCU, firmware, component, state, pin, port.
        Capacity,    ///< A request is beyond what the bench can do or measure.
        Schedule,    ///< A step is scheduled before the previous steps can have finished.
    };
    Cause       cause;
    std::string file;  ///< The file at fault, as the scenario names it; empty for the scenario itself.
    std::string path;  ///< JSON Pointer in that file, empty for a whole-file problem.
    std::string message;
    /// The inputs read before the problem was found, so that a refusal identifies what produced it.
    std::vector<Input> inputs;
};
[[nodiscard]] std::string_view toString(Problem::Cause cause) noexcept;

/// What a run concluded. The command line exits with its exitCode().
enum class Verdict {
    Pass,          ///< Every wait was satisfied in time and every measurement met its expectation.
    Fail,          ///< A measurement missed its expectation, a wait reached its timeout, or the MCU stopped.
    Incompatible,  ///< The scenario cannot run on this bench: see Report::problem.
};
[[nodiscard]] std::string_view toString(Verdict verdict) noexcept;
/// 0 pass, 1 fail, 2 incompatible bench.
[[nodiscard]] int exitCode(Verdict verdict) noexcept;

/// A measurement on the edges captured during its window, with the unit of its quantity.
struct Measurement {
    std::string           id;
    std::string           label;
    std::string           pin;
    std::string           quantity;  ///< "dutyCycle" (%), "frequency" (Hz) or "period" (s).
    std::string           unit;
    std::optional<double> value;     ///< nullopt when the window does not allow the measurement; see `detail`.
    Cycles                from{0};
    Cycles                to{0};
    unsigned              risingEdges{0};
    std::optional<double> minimum;  ///< Expected bounds, when the scenario gives them.
    std::optional<double> maximum;
    bool                  passed{true};
    std::string           detail;
};

/// A screen compared with what a scenario expects at the time of the step: the pixels of a TFT module with a picture, or
/// the rows of a character LCD with text.
struct ScreenCheck {
    std::string component;
    std::string label;
    std::string image;  ///< The expected picture, as the scenario names it; empty for a text check.
    std::vector<std::string> text;   ///< A text check: the rows expected, one per row of the display.
    std::vector<std::string> shown;  ///< A text check: the rows shown, without their trailing spaces.
    unsigned    width{0}, height{0};  ///< Pixels, or characters for a text check.
    std::size_t differing{0};  ///< Pixels of another colour (compared as the controller stores them: 5-6-5 or 6-6-6 bits), or rows of other text.
    std::size_t tolerance{0};  ///< Pixels allowed to differ.
    std::size_t firstX{0}, firstY{0};  ///< The first pixel that differs; for a text check, the first character (column, row).
    Cycles      at{0};          ///< When the step is scheduled.
    Cycles      observedAt{0};  ///< When the screen was read: the end of the instruction under way at `at`, a few cycles later at most.
    bool        passed{true};
};

/// A logged change of a pin: the cycle and the state it took.
struct PinChange {
    Cycles   at;
    PinState state;
};

/// Measures `result.quantity` ("dutyCycle", "frequency" or "period") over the closed window [result.from, result.to],
/// in cycles, from the changes of a pin in time order and its state before the first of them, with the rules of a
/// scenario measurement (docs/BANC.md, « Mesures »). Sets `unit`, `risingEdges`, and `value` or, when the window does
/// not allow it, `detail`. The window and the expectation are not checked here.
void measurePin(Measurement& result, const std::vector<PinChange>& changes, PinState initial, u64 clockHz);

/// What one step did.
struct StepRecord {
    enum class Outcome { Done, Failed, Skipped };
    std::size_t index{0};
    std::string kind;  ///< "wait", "set", "waitFor", "measure" or "screen".
    std::string label;
    Outcome     outcome{Outcome::Skipped};
    /// On the scheduled timeline: `at`, or the end of the previous step. A run is not delayed by the cycles the core
    /// spends finishing an instruction past a target.
    Cycles start{0};
    /// Also on the timeline: start + duration for wait and measure, the cycle a waitFor condition was met or its
    /// deadline, start for set.
    Cycles end{0};
    /// set: the instruction boundary where the stimulus took effect, the first at or after `start`.
    std::optional<Cycles> applied;
    std::string           detail;
};
[[nodiscard]] std::string_view toString(StepRecord::Outcome outcome) noexcept;

/// Everything a run leaves: verdict, inputs, measurements, steps and the trace, even when an assertion failed.
struct Report {
    Verdict                  verdict{Verdict::Incompatible};
    std::optional<Problem>   problem;
    std::string              name;
    std::vector<Input>       inputs;
    std::string              mcu;
    u64                      clockHz{0};
    Cycles                   duration{0};
    std::vector<StepRecord>  steps;
    std::vector<Measurement> measurements;
    std::vector<ScreenCheck> screens;  ///< The comparisons of the `screen` steps.
    std::vector<std::string> serial;  ///< The bytes the MCU transmitted on each serial port, as they are: not text.
    std::string              trace;   ///< Value Change Dump of every pin, one time unit per clock cycle; empty when nothing ran.
};

/// The report as JSON (`formatVersion` 1). `traceFile` is recorded as the place of the trace, when it was saved.
[[nodiscard]] nlohmann::json toJson(const Report& report, std::string_view traceFile = {});

/// Where a scenario may read its files and how long it may run: what a session of the service is given (ADR 0012).
/// By default, anywhere, and each duration within the bench's own limit of an hour.
struct Bounds {
    /// When set, the circuit, the firmware and the images must be under it: relative paths that stay there once
    /// normalized (`../circuits/...` from scenarios/ does), and no link on the way from it.
    std::optional<std::filesystem::path> root;
    /// When set, simulated seconds the steps may need at most, all together: every wait and measurement window, every
    /// timeout reached.
    std::optional<double> maxSeconds;
    /// When set, pin changes, serial bytes and states of watched components a run may record at most: the run keeps them all in memory for its
    /// measurements and its trace. Beyond, the run is stopped and the step under way fails.
    std::optional<std::size_t> maxEvents;
    /// When set, asked every few tens of milliseconds of simulated time: once true, the run is stopped and the step
    /// under way fails.
    std::function<bool()> cancelled{};
};

/// A scenario checked against the bench: circuit, MCU and firmware loaded, every reference resolved, every request
/// within capacity. run() executes it once; prepare it again for another run.
class Scenario {
public:
    /// Reads and checks a scenario file. Its circuit and firmware paths are relative to its directory.
    [[nodiscard]] static std::expected<std::unique_ptr<Scenario>, Problem> prepare(const std::filesystem::path& file);
    /// The same from scenario text, with `directory` for the relative paths and `name` for the report, within `bounds`.
    [[nodiscard]] static std::expected<std::unique_ptr<Scenario>, Problem>
    prepare(std::string_view text, const std::filesystem::path& directory, std::string name, const Bounds& bounds = {});

    ~Scenario();
    Scenario(const Scenario&)            = delete;
    Scenario& operator=(const Scenario&) = delete;

    [[nodiscard]] const std::string& name() const noexcept;

    /// A fresh MCU in a fresh circuit with the initial state, then the steps in order: each run starts from the same
    /// state, so two runs give the same report.
    [[nodiscard]] Report run();

    struct State;  ///< Implementation.

private:
    Scenario();
    std::unique_ptr<State> state;
};

/// prepare() then run(); a problem gives an Incompatible report that names it.
[[nodiscard]] Report run(const std::filesystem::path& file);
/// Runs a scenario prepared by the caller, or gives the Incompatible report of the problem that prevented it.
[[nodiscard]] Report run(std::expected<std::unique_ptr<Scenario>, Problem> prepared);

/// The SHA-256 of a report as JSON, whatever its spacing: it names a run among the runs of a scenario, the report naming
/// the digests of its inputs and of its trace.
[[nodiscard]] std::string reportDigest(const nlohmann::json& report);

/// Where a run of `file` keeps its evidence unless told otherwise: `.siliconforge/runs/<file name>` in the working
/// directory. The command line and the window share it, so each finds the other's runs.
[[nodiscard]] std::filesystem::path defaultEvidenceDirectory(const std::filesystem::path& file);

/// Keeps the evidence of a run in `directory`: `report.json` and, when the run produced one, `trace.vcd`. Each file
/// replaces its predecessor by a rename after both were written whole, so a failed write leaves the earlier evidence
/// as it was; the report names the SHA-256 of its trace, which readEvidence checks. A trace the report does not name
/// is removed. Returns the text of the report, byte for byte what was written, or the reason it could not be kept.
[[nodiscard]] std::expected<std::string, std::string> keepEvidence(const Report& report, const std::filesystem::path& directory);

/// What an earlier run left in a directory.
struct Evidence {
    std::string                report;  ///< Text of report.json.
    std::optional<std::string> trace;   ///< Text of trace.vcd, when the run kept one.
};

/// Keeps an already serialized report and its trace with the same publication rules as keepEvidence(Report).
[[nodiscard]] std::expected<std::string, std::string> keepEvidence(const Evidence& evidence, const std::filesystem::path& directory);

/// Reads only the report kept in `directory`, validated as the report of a bench run: what a listing needs, without
/// the trace, which can be large.
[[nodiscard]] std::expected<std::string, std::string> readReport(const std::filesystem::path& directory);

/// Reads the evidence kept in `directory`, or says why it cannot be read as the evidence of a run. The trace is
/// returned only when it is the one the report names; while a run replaces its evidence the read is repeated for up to
/// half a second, then fails rather than return a report with another run's trace.
[[nodiscard]] std::expected<Evidence, std::string> readEvidence(const std::filesystem::path& directory);

}  // namespace siliconforge::scenario
