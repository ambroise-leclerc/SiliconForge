#pragma once

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <format>
#include <string>

/// What a session of SiliconForge may do (ADR 0012, decisions 1 and 2): the workstation has everything, the service
/// served by `siliconforge --saas` keeps the emulation and confines the rest. A function that a session lacks is not
/// registered at all, so that the page gets WebFront's "unknown function" error; the page reads these capabilities with
/// `sf.mode()` and hides what is not there.
namespace siliconforge::app {

struct Capabilities {
    /// "workstation" or "saas": what `sf.mode()` names.
    std::string mode{"workstation"};
    /// The agent terminal (`sf.terminal.*`, ADR 0009). WebFront still refuses it unless the page is allowed PTYs.
    bool terminal{true};
    /// The MCP server of the agent (`sf.agent.drive`, ADR 0011), served on a loopback address only.
    bool agent{true};
    /// The synthesis toolchain of the machine and the commands of a project (`sf.toolchain`, `sf.build`, ADR 0014
    /// decision 7): the service runs no command.
    bool build{true};
    /// Whether the first page is to greet the person (`sf.welcome`, #312): the application was started with nothing named.
    bool welcome{false};
    /// Largest JSON description the page may send (`sf.loadMcu`, `sf.loadCircuit`), in bytes, and largest circuit its edits
    /// may make, written compactly (a session saves it and reads it back under the same limit); 0 for no limit.
    std::size_t jsonLimit{0};
    /// Largest firmware the page may send (`sf.loadFirmware`), in bytes; 0 for no limit.
    std::size_t firmwareLimit{0};
    /// Bytes of the circuits each of the undo and redo histories keeps, the oldest forgotten beyond; 0 for the depth alone.
    std::size_t historyBytes{0};
    /// Fastest emulation `sf.setSpeed` accepts, as a factor of real time; 0 for no limit, "as fast as possible" included.
    double maxSpeed{0};
    /// Longest scenario `sf.bench.run` accepts, in simulated seconds; 0 for the limit of the bench itself (one hour).
    double benchSeconds{0};
    /// Pin changes, serial bytes and component states a run of the bench may record (it keeps them in memory); 0 for no limit.
    std::size_t benchEvents{0};
    /// Quota of the working directory that `sf.files.write` keeps to: total bytes and number of files; 0 for none.
    std::uintmax_t workspaceBytes{0};
    std::size_t    workspaceFiles{0};
    /// The files of a scenario (circuit, firmware) must stay inside the working directory.
    bool confined{false};

    /// The workstation: the project directory, every function, no limit.
    [[nodiscard]] static Capabilities workstation() { return {}; }

    /// The service (`--saas`): no terminal, no agent, uploads, speed and bench bounded, files kept in the session.
    [[nodiscard]] static Capabilities saas() {
        return {.mode           = "saas",
                .terminal       = false,
                .agent          = false,
                .build          = false,
                .jsonLimit      = 256 * 1024,
                .firmwareLimit  = 1024 * 1024,
                .historyBytes   = 4 * 1024 * 1024,
                .maxSpeed       = 1.0,
                .benchSeconds   = 60,
                .benchEvents    = 1'000'000,
                .workspaceBytes = 16 * 1024 * 1024,
                .workspaceFiles = 256,
                .confined       = true};
    }

    /// What `sf.mode()` returns. A limit of 0 is written null: there is none.
    [[nodiscard]] nlohmann::json toJson() const {
        const auto limit = [](auto value) { return value == 0 ? nlohmann::json(nullptr) : nlohmann::json(value); };
        return {{"mode", mode},
                {"terminal", terminal},
                {"agent", agent},
                {"build", build},
                {"jsonLimit", limit(jsonLimit)},
                {"firmwareLimit", limit(firmwareLimit)},
                {"historyBytes", limit(historyBytes)},
                {"maxSpeed", limit(maxSpeed)},
                {"benchSeconds", limit(benchSeconds)},
                {"benchEvents", limit(benchEvents)},
                {"workspaceBytes", limit(workspaceBytes)},
                {"workspaceFiles", limit(workspaceFiles)}};
    }
};

/// A size as people read it in a message: "256 KiB", "1 MiB", "1500 bytes".
[[nodiscard]] inline std::string byteSize(std::uintmax_t bytes) {
    if (bytes >= 1024 * 1024 && bytes % (1024 * 1024) == 0)
        return std::format("{} MiB", bytes / (1024 * 1024));
    if (bytes >= 1024 && bytes % 1024 == 0)
        return std::format("{} KiB", bytes / 1024);
    return std::format("{} bytes", bytes);
}

}  // namespace siliconforge::app
