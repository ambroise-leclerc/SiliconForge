#pragma once

// What the command line asked for, and how the interface is then served: in the native window or to a browser.
//
// WebFront's application is one type with a window and another without, and compiling a unit that instantiates both
// took 6 GB (#393). Each is instantiated in a unit of its own (ServeWindow.cpp, ServeBrowser.cpp), behind the functions
// declared here; this header and main.cpp instantiate neither.

#include "Capabilities.hpp"
#include "SessionStart.hpp"
#include "SessionStore.hpp"
#include "Simulation.hpp"

#include <siliconforge/mcu/Registry.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

namespace siliconforge::app::launch {

/// Whether this build has an engine for a native window (WebFront's embeddedFrontendAvailable).
[[nodiscard]] bool hasWindowEngine();

/// Where the interface is displayed.
enum class Display { Window, Browser, None };

struct Options {
    std::string                  mcu{mcu::defaultName};
    std::optional<std::filesystem::path> firmware;
    bool                         headless{false};
    bool                         newWindow{false};
    bool                         welcome{true};  ///< --no-welcome: the window never opens on the welcome screen.
    bool                         help{false};
    bool                         explicitMcu{false};
    std::optional<std::filesystem::path> mcuFile;
    std::vector<std::filesystem::path>   mcuPaths;
    std::optional<std::string>   circuit;  ///< A built-in circuit name or a circuit file; the demonstration circuit by default.
    Display                      display{hasWindowEngine() ? Display::Window : Display::Browser};
    double                       duration{0};  ///< Simulated seconds for headless runs, 0 = until stopped.
    double                       speed{1.0};   ///< 0 = as fast as possible.
    std::string                  address{"127.0.0.1"};
    std::string                  port;  ///< Empty: WEBFRONT_PORT if set, else 9002 with a free port as fallback (WebFront 1.2).
    std::uint16_t                mcpPort{0};  ///< Of the MCP of the application; 0: a free port.
    std::optional<std::filesystem::path> ui;  ///< Served in front of the embedded interface (development).
    bool                         saas{false};  ///< Served to the public (ADR 0012): no window, no terminal, no agent, limits.
    std::optional<std::filesystem::path> workspace;  ///< The working directory of the editor, the bench and the terminal.
    std::optional<double>        maxSpeed;  ///< --saas: the fastest emulation a page may ask for.
    // --saas: where the sessions are kept and how many of them (ADR 0012, decisions 3 and 5).
    std::optional<std::filesystem::path> data;
    std::optional<std::size_t>   maxSessions;
    std::optional<std::size_t>   maxPending;
    std::optional<std::size_t>   maxStored;
    std::optional<double>        sessionDays;
    std::optional<double>        grace;  ///< Seconds.
    std::vector<std::string>     origins;  ///< --saas: the public origins of the pages, such as https://forge.example.org.
};

/// A test build driven by CTest (tests/ui) shows even the service in a window, where the specs run in its page. A
/// distribution build never does: WEBFRONT_JASMINE_TESTING is defined only on the targets of webfront_add_jasmine_test.
[[nodiscard]] inline bool driveByJasmine() {
#ifdef WEBFRONT_JASMINE_TESTING
    return std::getenv("WEBFRONT_JASMINE_CONFIG") != nullptr;
#else
    return false;
#endif
}

/// The agent terminal runs programs with the privileges of the user: WebFront allows it only on a literal loopback
/// address and for pages of the application's own origin.
[[nodiscard]] inline bool isLoopback(const std::string& address) {
    return address == "::1" || address.starts_with("127.");
}

/// The port the server will listen on when it is known before it binds: --port, else WEBFRONT_PORT. Empty when the
/// system chooses it (0) or when WebFront may fall back to a free port.
[[nodiscard]] inline std::string fixedPort(const Options& options) {
    auto port = options.port;
    if (port.empty())
        if (const auto* variable = std::getenv("WEBFRONT_PORT"))
            port = variable;
    return port.empty() || port == "0" || port.find_first_not_of("0123456789") != std::string::npos ? std::string{} : port;
}

/// The local address of the service, when it listens on the loopback interface (or on every interface): the browser
/// of the machine reaches it as http://localhost:<port>, an origin of its own that the pages are allowed from.
[[nodiscard]] inline std::optional<std::string> localhostOrigin(const Options& options) {
    const auto port = fixedPort(options);
    if (!options.saas || port.empty() || !(isLoopback(options.address) || options.address == "0.0.0.0" || options.address == "localhost"))
        return std::nullopt;
    return "http://localhost:" + port;
}

/// The name of what the application keeps between two launches: the placement of its window and its preferences.
constexpr std::string_view stateName = "siliconforge";

/// The folder of what the application keeps between two launches: empty for the user's state folder of the platform. A
/// run of the specs keeps its own in a folder of the run, removed at its end: a spec neither reads nor changes what
/// the person kept.
[[nodiscard]] inline const std::filesystem::path& stateFolder() {
    static const std::filesystem::path folder = [] {
        if (!driveByJasmine())
            return std::filesystem::path{};
        std::error_code code;
        const auto      base = std::filesystem::temp_directory_path(code);
        return code ? std::filesystem::path{} : base / std::format("siliconforge-specs-{:08x}", std::random_device{}());
    }();
    return folder;
}

/// The circuit of the command line: its description and the name the interface shows.
struct SelectedCircuit {
    nlohmann::json description;  ///< Null for a bare board.
    std::string    name;
};

/// What the session may do: everything on the workstation, the limits of ADR 0012 with --saas.
[[nodiscard]] inline Capabilities capabilities(const Options& options) {
    if (!options.saas) {
        auto all    = Capabilities::workstation();
        all.welcome = options.welcome && !options.firmware && !options.circuit && !options.explicitMcu && !options.mcuFile;
        return all;
    }
    auto limits = Capabilities::saas();
    if (options.maxSpeed)
        limits.maxSpeed = *options.maxSpeed;
    return limits;
}

/// The bounds of the sessions of the service, from the command line.
[[nodiscard]] inline HostLimits hostLimits(const Options& options) {
    HostLimits limits{.maxActive = options.maxSessions.value_or(std::max(1u, std::thread::hardware_concurrency()))};
    if (options.grace)
        limits.grace = std::chrono::seconds{static_cast<std::chrono::seconds::rep>(std::ceil(*options.grace))};
    return limits;
}

[[nodiscard]] inline session::StoreLimits storeLimits(const Options& options) {
    session::StoreLimits limits;
    if (options.maxPending)
        limits.maxPending = *options.maxPending;
    if (options.maxStored)
        limits.maxStored = *options.maxStored;
    if (options.sessionDays)
        limits.retention = std::chrono::hours{static_cast<std::chrono::hours::rep>(std::ceil(*options.sessionDays * 24))};
    return limits;
}

/// The native window, opened: the application that has it, behind its type.
class Window {
public:
    Window()                         = default;
    Window(const Window&)            = delete;
    Window& operator=(const Window&) = delete;
    virtual ~Window()                = default;

    /// Serves the interface in the window until it is closed. Returns the exit code of the program.
    virtual int serve(Simulation& simulation, const Options& options, const std::string& firmwareName, SelectedCircuit circuit,
                      const std::filesystem::path& workspace) = 0;
};

/// Opens the native window. Throws when it cannot: no engine in this build, or no graphical session (no DISPLAY or
/// WAYLAND_DISPLAY). Call it before any other thread exists: WebFront repairs the environment inherited from a Snap
/// terminal only while the process has a single thread.
[[nodiscard]] std::unique_ptr<Window> openWindow(const Options& options);

/// Serves the interface to a browser until the program is stopped. Returns the exit code of the program.
int serveInBrowser(Simulation& simulation, const Options& options, const std::string& firmwareName, SelectedCircuit circuit,
                   const std::filesystem::path& workspace);

/// Serve the sessions of the service (--saas) until the program is stopped, or until the window of a UI test closes.
int serveSessionsInWindow(const Options& options, session::Store& store, SessionStart start);
int serveSessionsInBrowser(const Options& options, session::Store& store, SessionStart start);

}  // namespace siliconforge::app::launch
