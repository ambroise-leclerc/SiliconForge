// siliconforge: runs a firmware on an emulated MCU, with a web interface (WebFront) or headless.

#include "Simulation.hpp"
#include "Capabilities.hpp"
#include "BenchCommand.hpp"
#include "Confinement.hpp"
#include "OpenWindow.hpp"
#include "SessionHost.hpp"
#include "Bridge.hpp"
#include "HostOf.hpp"

#include <EmbeddedUI.hpp>

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/mcu/Registry.hpp>

#include <webfront/WebFront.hpp>
#include <webfront/services/preferences/PreferencesService.hpp>
#include <webfront/services/window/WindowService.hpp>
#include <webfront/testing/Jasmine.hpp>

#include <algorithm>
#include <cctype>
#include <atomic>
#include <charconv>
#include <csignal>
#include <cmath>
#include <cstdlib>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iostream>
#include <sstream>
#include <thread>
#include <optional>
#include <print>
#include <random>
#include <string>
#include <string_view>
#include <vector>

using namespace siliconforge;

namespace {

/// The interface embedded in the executable, behind the directory of --ui when one is given (development).
using Filesystem = webfront::fs::DocumentRootFirstFSWith<app::EmbeddedUI>;
/// The application served to a browser, and the one shown in a native window.
using ServedApp = webfront::BasicWF<webfront::NetProvider, Filesystem>;
using WindowApp = webfront::BasicWFWithFrontend<webfront::NetProvider, Filesystem, webfront::detail::EmbeddedFrontendType>;

/// Where the interface is displayed.
enum class Display { Window, Browser, None };

struct Options {
    std::string                  mcu{mcu::defaultName};
    std::optional<std::filesystem::path> firmware;
    bool                         headless{false};
    bool                         newWindow{false};
    bool                         help{false};
    bool                         explicitMcu{false};
    std::optional<std::filesystem::path> mcuFile;
    std::vector<std::filesystem::path>   mcuPaths;
    std::optional<std::string>   circuit;  ///< A built-in circuit name or a circuit file; the demonstration circuit by default.
    Display                      display{webfront::embeddedFrontendAvailable ? Display::Window : Display::Browser};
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

/// Where the service keeps its sessions without --data: <data>/sessions/<id>/.
const std::filesystem::path defaultSaasData{".siliconforge"};
/// The port of the service when neither --port nor WEBFRONT_PORT gives one (ADR 0012, decision 4).
constexpr std::string_view defaultSaasPort{"8080"};

/// A test build driven by CTest (tests/ui) shows even the service in a window, where the specs run in its page. A
/// distribution build never does: WEBFRONT_JASMINE_TESTING is defined only on the targets of webfront_add_jasmine_test.
bool driveByJasmine() {
#ifdef WEBFRONT_JASMINE_TESTING
    return std::getenv("WEBFRONT_JASMINE_CONFIG") != nullptr;
#else
    return false;
#endif
}

void printUsage() {
    std::println(R"(Usage: siliconforge [options] [firmware.hex|firmware.elf]
       siliconforge bench run|check ...   Bench scenarios without a window: siliconforge bench --help

Runs a firmware on an emulated microcontroller and shows its interface in a window{}. A browser is an option: --browser
opens the same interface in the system browser, --no-browser only serves it, on http://<address>:<port>/.

Options:
  --mcu <name>        Microcontroller to emulate (default atmega328p)
  --mcu-file <file>   Load a JSON MCU description
  --mcu-path <dir>    Discover JSON MCU descriptions (repeatable)
  --circuit <c>       Circuit the chip is plugged in: a JSON file or a built-in name (default arduino-demo);
                      "none" for a bare board. The circuit chooses the microcontroller unless --mcu is given
  --headless          No interface: run, print the serial output on stdout and report the emulation speed
  --duration <s>      Simulated seconds to run in headless mode (default: until interrupted)
  --speed <factor>    1 = real time (default), 0 or "max" = as fast as possible
  --address <ip>      Address to listen on (default 127.0.0.1; 0.0.0.0 to serve other machines)
  --port <port>       HTTP port (default: $WEBFRONT_PORT if set, else 9002, or a free port if 9002 is taken;
                      a port given here or by WEBFRONT_PORT is never replaced; 0 for any free port)
  --mcp-port <port>   Port of the MCP server of the agent, on 127.0.0.1 (default: a free port; a port given here is
                      never replaced)
  --browser           Show the interface in the system browser instead of a window
  --no-browser        Serve the interface without opening a window or a browser
  --ui <directory>    Serve the interface files of this directory in front of those embedded in the executable
                      (development: `--ui ui` from the sources shows a change without rebuilding)
  --workspace <dir>   Working directory of the editor, the bench and the terminal (default: the current directory)
  --new-window        Open a window even from the terminal of a window, which is otherwise refused: the firmware
                      is loaded into the open one (MCP tool load_firmware)
  --saas              Serve the interface to the public (ADR 0012): no window, no agent terminal, no MCP server. Each
                      visit of / gets a session of its own at /s/<id>/, with its emulation and its working directory
                      (<data>/sessions/<id>/, 16 MiB, 256 files), seeded with the sources and the scenario of the
                      examples; whoever has the link drives the session. Uploads are bounded (256 KiB of JSON, 1 MiB of
                      firmware), and so are the speed and the scenarios (60 s simulated). The circuit, the
                      microcontroller and the firmware of the command line are those of every new session. A
                      session saves its state in its directory: once its emulation stopped, its link opens it again
                      from there, the microcontroller starting from a reset.
                      Port 8080 unless --port or WEBFRONT_PORT gives one
  --max-speed <factor> With --saas, the fastest emulation a page may ask for (default 1, real time)
  --data <dir>        With --saas, where the sessions are kept (default .siliconforge, created if needed)
  --max-sessions <n>  With --saas, emulations at once (default: the number of cores); beyond, "server full"
  --grace <seconds>   With --saas, how long a session without a page keeps its emulation (default 600), which is
                      then saved and stopped
  --max-pending <n>   With --saas, sessions handed out and never opened, kept in memory (default 1024)
  --max-stored-sessions <n>  With --saas, sessions kept on disk (default 10000); beyond, "server full"
  --session-days <d>  With --saas, a session unused for that many days is deleted (default 30)
  --origin <url>      With --saas, an origin the pages are served from, such as https://forge.example.org behind a
                      proxy (repeatable). http://localhost:<port> is accepted on a loopback address
  --help              This help

With --saas, the environment gives the options the command line does not (docs/SAAS.md): SILICONFORGE_ADDRESS,
SILICONFORGE_PORT, SILICONFORGE_DATA, SILICONFORGE_ORIGIN (separated by spaces or commas), SILICONFORGE_MAX_SESSIONS,
SILICONFORGE_GRACE, SILICONFORGE_MAX_PENDING, SILICONFORGE_MAX_STORED_SESSIONS, SILICONFORGE_SESSION_DAYS,
SILICONFORGE_MAX_SPEED and SILICONFORGE_UI.)",
                 webfront::embeddedFrontendAvailable ? "" : " (this build has no native window engine: the system browser)");
    std::print("Available microcontrollers:");
    for (auto name : mcu::available())
        std::print(" {}", name);
    std::println();
    std::print("Built-in circuits:");
    for (const auto& name : circuit::builtinNames())
        std::print(" {}", name);
    std::println();
}

std::optional<double> parseNumber(std::string_view text) {
    if (text == "max")
        return 0.0;
    double value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size() ? std::optional{value} : std::nullopt;
}

std::optional<Options> parseOptions(const std::vector<std::string>& arguments) {
    Options options;
    const auto size = arguments.size();
    for (std::size_t i = 0; i < size; ++i) {
        const std::string_view argument{arguments[i]};
        const auto             value = [&]() -> std::optional<std::string_view> {
            if (i + 1 >= size)
                return std::nullopt;
            return std::string_view{arguments[++i]};
        };
        if (argument == "--help" || argument == "-h") {
            options.help = true;
            continue;
        }
        if (argument == "--new-window") {
            options.newWindow = true;
        } else if (argument == "--headless") {
            options.headless = true;
        } else if (argument == "--mcp-port") {
            const auto    text = value();
            std::uint16_t port{};
            if (!text)
                return std::nullopt;
            const auto [end, error] = std::from_chars(text->data(), text->data() + text->size(), port);
            if (error != std::errc{} || end != text->data() + text->size()) {
                std::println(stderr, "--mcp-port takes a port, from 0 to 65535");
                return std::nullopt;
            }
            options.mcpPort = port;
        } else if (argument == "--browser") {
            options.display = Display::Browser;
        } else if (argument == "--no-browser") {
            options.display = Display::None;
        } else if (argument == "--saas") {
            options.saas = true;
        } else if (argument == "--workspace") {
            const auto text = value();
            if (!text || text->empty())
                return std::nullopt;
            options.workspace = std::filesystem::path{*text};
        } else if (argument == "--max-speed") {
            const auto text   = value();
            const auto number = text ? parseNumber(*text) : std::nullopt;
            if (!number || !std::isfinite(*number) || *number <= 0) {
                std::println(stderr, "--max-speed takes a finite factor above 0");
                return std::nullopt;
            }
            options.maxSpeed = *number;
        } else if (argument == "--data") {
            const auto text = value();
            if (!text || text->empty())
                return std::nullopt;
            options.data = std::filesystem::path{*text};
        } else if (argument == "--max-sessions" || argument == "--max-pending" || argument == "--max-stored-sessions") {
            const auto  text  = value();
            std::size_t count = 0;
            const auto  end   = text ? text->data() + text->size() : nullptr;
            if (!text || std::from_chars(text->data(), end, count).ptr != end || text->empty() || count == 0) {
                std::println(stderr, "{} takes a whole number above 0", argument);
                return std::nullopt;
            }
            (argument == "--max-sessions" ? options.maxSessions : argument == "--max-pending" ? options.maxPending : options.maxStored) = count;
        } else if (argument == "--session-days" || argument == "--grace") {
            const auto text   = value();
            const auto number = text && *text != "max" ? parseNumber(*text) : std::nullopt;
            // At most a year of grace and a century of retention: the dates of the store stay within their clock.
            const auto most = argument == "--grace" ? 365 * 86400.0 : 36500.0;
            if (!number || !std::isfinite(*number) || *number <= 0 || *number > most) {
                std::println(stderr, "{} takes a number above 0 and at most {}", argument, most);
                return std::nullopt;
            }
            (argument == "--grace" ? options.grace : options.sessionDays) = *number;
        } else if (argument == "--origin") {
            const auto text = value();
            if (!text || text->empty())
                return std::nullopt;
            options.origins.emplace_back(*text);
        } else if (argument == "--mcu" || argument == "--address" || argument == "--port" || argument == "--ui" || argument == "--mcu-file"
                   || argument == "--mcu-path" || argument == "--circuit") {
            const auto text = value();
            if (!text)
                return std::nullopt;
            if (argument == "--mcu") {
                options.mcu = *text;
                options.explicitMcu = true;
            } else if (argument == "--address")
                options.address = *text;
            else if (argument == "--port")
                options.port = *text;
            else if (argument == "--mcu-file")
                options.mcuFile = std::filesystem::path{*text};
            else if (argument == "--mcu-path")
                options.mcuPaths.emplace_back(*text);
            else if (argument == "--circuit")
                options.circuit = std::string{*text};
            else if (!text->empty())
                options.ui = std::filesystem::path{*text};
        } else if (argument == "--duration" || argument == "--speed") {
            const auto text   = value();
            const auto number = text ? parseNumber(*text) : std::nullopt;
            if (!number || *number < 0)
                return std::nullopt;
            (argument == "--duration" ? options.duration : options.speed) = *number;
        } else if (!argument.starts_with("--") && !options.firmware) {
            options.firmware = std::filesystem::path{argument};
        } else {
            std::println(stderr, "Unknown argument: {}", argument);
            return std::nullopt;
        }
    }
    if (options.saas) {
        if (options.headless) {
            std::println(stderr, "--saas serves the interface: it cannot be --headless");
            return std::nullopt;
        }
        if (options.workspace) {
            std::println(stderr, "--saas keeps each session in a directory of its own under --data, not in --workspace");
            return std::nullopt;
        }
        // A service has no window, and no browser to open on the server.
        options.display = driveByJasmine() ? Display::Window : Display::None;
        if (options.port.empty() && !std::getenv("WEBFRONT_PORT"))
            options.port = defaultSaasPort;
    } else if (options.maxSpeed || options.data || options.maxSessions || options.maxPending || options.maxStored || options.sessionDays
               || options.grace || !options.origins.empty()) {
        std::println(stderr, "--max-speed, --data, --max-sessions, --grace, --max-pending, --max-stored-sessions, --session-days and --origin apply to --saas");
        return std::nullopt;
    }
    return options;
}

/// The options of the service that the environment may give (docs/SAAS.md), and the variable of each.
struct EnvironmentOption {
    std::string_view variable;
    std::string_view option;
};
constexpr EnvironmentOption environmentOptions[]{
    {"SILICONFORGE_ADDRESS", "--address"},     {"SILICONFORGE_PORT", "--port"},
    {"SILICONFORGE_DATA", "--data"},           {"SILICONFORGE_ORIGIN", "--origin"},
    {"SILICONFORGE_MAX_SESSIONS", "--max-sessions"}, {"SILICONFORGE_GRACE", "--grace"},
    {"SILICONFORGE_MAX_PENDING", "--max-pending"},   {"SILICONFORGE_MAX_STORED_SESSIONS", "--max-stored-sessions"},
    {"SILICONFORGE_SESSION_DAYS", "--session-days"}, {"SILICONFORGE_MAX_SPEED", "--max-speed"},
    {"SILICONFORGE_UI", "--ui"},
};

/// The arguments of the command line, after those the environment gives to the service. A variable whose option is on the
/// command line is not read: the command line wins, for --origin too, which would otherwise add up. Each variable is
/// checked on its own, to name it when its value is refused.
std::optional<std::vector<std::string>> withEnvironment(int argc, char** argv) {
    std::vector<std::string> given(argv + 1, argv + argc);
    if (std::ranges::find(given, std::string_view{"--saas"}) == given.end())
        return given;  // The workstation takes its options from its command line only.
    std::vector<std::string> arguments;
    for (const auto& [variable, option] : environmentOptions) {
        const auto* text = std::getenv(std::string{variable}.c_str());
        if (!text || !*text || std::ranges::find(given, option) != given.end())
            continue;
        std::vector<std::string> values;
        if (option == "--origin") {  // A list: https://a.example https://b.example, or with commas.
            std::string_view rest{text};
            while (!rest.empty()) {
                const auto start = rest.find_first_not_of(" \t,");
                if (start == std::string_view::npos)
                    break;
                rest           = rest.substr(start);
                const auto end = std::min(rest.find_first_of(" \t,"), rest.size());
                values.emplace_back(rest.substr(0, end));
                rest = rest.substr(end);
            }
        } else
            values.emplace_back(text);
        for (const auto& value : values) {
            if (!parseOptions({"--saas", std::string{option}, value})) {
                std::println(stderr, "siliconforge: {}={} is refused", variable, text);
                return std::nullopt;
            }
            arguments.emplace_back(option);
            arguments.push_back(value);
        }
    }
    arguments.insert(arguments.end(), given.begin(), given.end());
    return arguments;
}

int runHeadless(Mcu& mcu, const Options& options) {
    if (auto* port = mcu.serial(0))
        port->onTransmit([](u8 byte, Cycles) {
            std::putchar(byte);
            std::fflush(stdout);
        });
    const auto start       = std::chrono::steady_clock::now();
    const auto sliceCycles = mcu.clockHz() / 100;
    const auto endCycles   = options.duration > 0 ? mcu.cyclesFor(std::chrono::duration<double>(options.duration)) : Cycles{0};
    auto       reason      = StopReason::BudgetReached;
    while (options.duration <= 0 || mcu.cycles() < endCycles) {
        const auto budget = options.duration > 0 ? std::min(sliceCycles, endCycles - mcu.cycles()) : sliceCycles;
        reason            = mcu.run(budget).reason;
        if (reason != StopReason::BudgetReached)
            break;
        if (options.speed > 0) {
            const auto simulated = std::chrono::duration<double>(static_cast<double>(mcu.cycles()) / static_cast<double>(mcu.clockHz()) / options.speed);
            std::this_thread::sleep_until(start + std::chrono::duration_cast<std::chrono::steady_clock::duration>(simulated));
        }
    }
    const auto wall      = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const auto simulated = static_cast<double>(mcu.cycles()) / static_cast<double>(mcu.clockHz());
    std::println(stderr, "\n[siliconforge] {} simulated s in {:.3f} s ({:.1f} MHz effective, x{:.1f} real time), stop: {}", simulated, wall,
                 static_cast<double>(mcu.cycles()) / wall / 1e6, simulated / wall, app::toString(reason));
    if (reason != StopReason::BudgetReached)
        std::println(stderr, "[siliconforge] PC = {:#06x} {}", mcu.programCounter(), mcu.symbolAt(mcu.programCounter()));
    return reason == StopReason::BudgetReached ? 0 : 2;
}

/// The agent terminal runs programs with the privileges of the user: WebFront allows it only on a literal loopback
/// address and for pages of the application's own origin.
bool isLoopback(const std::string& address) {
    return address == "::1" || address.starts_with("127.");
}

/// The port the server will listen on when it is known before it binds: --port, else WEBFRONT_PORT. Empty when the
/// system chooses it (0) or when WebFront may fall back to a free port.
std::string fixedPort(const Options& options) {
    auto port = options.port;
    if (port.empty())
        if (const auto* variable = std::getenv("WEBFRONT_PORT"))
            port = variable;
    return port.empty() || port == "0" || port.find_first_not_of("0123456789") != std::string::npos ? std::string{} : port;
}

/// The local address of the service, when it listens on the loopback interface (or on every interface): the browser
/// of the machine reaches it as http://localhost:<port>, an origin of its own that the pages are allowed from.
std::optional<std::string> localhostOrigin(const Options& options) {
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
const std::filesystem::path& stateFolder() {
    static const std::filesystem::path folder = [] {
        if (!driveByJasmine())
            return std::filesystem::path{};
        std::error_code code;
        const auto      base = std::filesystem::temp_directory_path(code);
        return code ? std::filesystem::path{} : base / std::format("siliconforge-specs-{:08x}", std::random_device{}());
    }();
    return folder;
}

webfront::WebFrontConfig webConfig(const Options& options) {
    webfront::WebFrontConfig config{.address = options.address, .port = options.port, .documentRoot = options.ui.value_or(std::filesystem::path{}),
                                    .window = {.title = "SiliconForge", .width = 1480, .height = 960}};
    // The window comes back where the person left it. Not under the specs, which measure the window they asked for.
    if (!options.saas && !driveByJasmine())
        config.window.rememberAs = std::string{stateName};
    if (isLoopback(options.address) && !options.saas) {  // The service has no terminal, even on a loopback address.
        config.allowPtyPages                    = true;
        config.contentPolicy.allowMissingOrigin = false;
    }
    if (options.saas) {
        // The identifier of a session is its only key: no page sends it to another site, and no cache keeps a page.
        config.contentPolicy.referrerPolicy   = "no-referrer";
        config.contentPolicy.noSniff          = true;
        config.contentPolicy.htmlCacheControl = "no-cache";
        // The pages open their WebSocket from the origin the browser sees: the public one behind a proxy, which
        // terminates TLS (ADR 0012, decision 7), or http://localhost:<port> on the machine itself.
        config.contentPolicy.bridgeAllowedOrigins = options.origins;
        if (const auto local = localhostOrigin(options))
            config.contentPolicy.bridgeAllowedOrigins.push_back(*local);
        // UI-SessionsShared opens a second page of a session in a frame. A distribution build refuses a framed page.
        if (driveByJasmine())
            config.contentPolicy.framedBridgePaths = {"/s/"};
    }
    return config;
}

/// The circuit of the command line: its description and the name the interface shows.
struct SelectedCircuit {
    nlohmann::json description;  ///< Null for a bare board.
    std::string    name;
};

/// Resolves --circuit. A missing option means the demonstration circuit. Returns nullopt after reporting an invalid
/// circuit with the JSON Pointer of its fault.
std::optional<SelectedCircuit> selectCircuit(const Options& options) {
    const auto wanted = options.circuit.value_or("arduino-demo");
    if (wanted == "none")
        return SelectedCircuit{};
    const auto names = circuit::builtinNames();
    if (std::ranges::find(names, wanted) != names.end())
        return SelectedCircuit{circuit::builtinDescription(wanted), wanted};
    auto loaded = circuit::loadDescription(wanted);
    if (!loaded) {
        std::println(stderr, "{}{}: {}", wanted, loaded.error().path, loaded.error().message);
        return std::nullopt;
    }
    return SelectedCircuit{std::move(*loaded), std::filesystem::path{wanted}.filename().string()};
}

/// What the session may do: everything on the workstation, the limits of ADR 0012 with --saas.
app::Capabilities capabilities(const Options& options) {
    if (!options.saas)
        return app::Capabilities::workstation();
    auto limits = app::Capabilities::saas();
    if (options.maxSpeed)
        limits.maxSpeed = *options.maxSpeed;
    return limits;
}

/// The working directory of the workstation: --workspace, else the current directory. Empty after reporting why it
/// cannot be used.
std::optional<std::filesystem::path> workspaceOf(const Options& options) {
    if (!options.workspace)
        return std::filesystem::current_path();
    const auto      directory = *options.workspace;
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error || !std::filesystem::is_directory(directory)) {
        std::println(stderr, "siliconforge: cannot use {} as the working directory{}", directory.string(), error ? ": " + error.message() : std::string{});
        return std::nullopt;
    }
    return std::filesystem::absolute(directory).lexically_normal();
}

/// The bounds of the sessions of the service, from the command line.
app::HostLimits hostLimits(const Options& options) {
    app::HostLimits limits{.maxActive = options.maxSessions.value_or(std::max(1u, std::thread::hardware_concurrency()))};
    if (options.grace)
        limits.grace = std::chrono::seconds{static_cast<std::chrono::seconds::rep>(std::ceil(*options.grace))};
    return limits;
}

app::session::StoreLimits storeLimits(const Options& options) {
    app::session::StoreLimits limits;
    if (options.maxPending)
        limits.maxPending = *options.maxPending;
    if (options.maxStored)
        limits.maxStored = *options.maxStored;
    if (options.sessionDays)
        limits.retention = std::chrono::hours{static_cast<std::chrono::hours::rep>(std::ceil(*options.sessionDays * 24))};
    return limits;
}

/// Set by SIGINT and SIGTERM (`systemctl stop`, Ctrl+C): the server stops, and the program ends as when its window closes.
std::atomic<bool> stopRequested{false};
static_assert(std::atomic<bool>::is_always_lock_free, "the flag is set by a signal handler");

void requestStop(int) {
    stopRequested.store(true);
}

/// Serves until SIGINT or SIGTERM. The server is stopped from a thread of its own, since a signal handler can only set
/// a flag; what serve() and serveSessions() do next (saving the sessions) then runs as usual.
template <typename App>
void runUntilStopped(App& web) {
    std::signal(SIGINT, requestStop);
    std::signal(SIGTERM, requestStop);
    std::jthread watcher{[&web](std::stop_token token) {
        while (!token.stop_requested() && !stopRequested.load())
            std::this_thread::sleep_for(std::chrono::milliseconds{100});
        if (!token.stop_requested())
            web.stop();
    }};
    web.run();
}

/// Serves the sessions of the service (--saas) until the program is stopped, or until the window of a UI test closes.
template <typename App>
int serveSessions(App& web, app::session::Store& store, app::SessionStart start, const Options& options) {
    int exitCode = 0;
    {
        app::SessionHost<App>         host{web, store, std::move(start), hostLimits(options)};
        webfront::testing::JasmineTest tests{web};  // Inert unless the build is a WebFront Jasmine test target.
        std::println("SiliconForge (SaaS): http://{}:{}/", localhostOrigin(options) ? "localhost" : options.address, web.port());
        for (const auto& origin : options.origins)
            std::println("Public origin: {}", origin);
        std::println("Sessions: {}, at most {} at once", store.root().string(), hostLimits(options).maxActive);
        std::fflush(stdout);  // A service writes to a journal, not a terminal: the address must not wait in a buffer.
        if (options.display == Display::None)
            runUntilStopped(web);
        else
            web.show("new/");  // A UI test: the window opens a session of its own.
        web.shutdown();  // The spaces of the sessions go before the server; the host is destroyed after it stopped.
        exitCode = tests.exitCode();
    }
    return exitCode;
}

/// The service: the options of the command line become what every new session starts with.
int runService(const Options& options, SelectedCircuit circuit, std::optional<ProgramImage> image, const std::string& firmwareName) {
    app::SessionStart start{.mcuName = std::nullopt, .mcuDescription = {}, .firmware = std::move(image), .firmwareBytes = {}, .firmwareName = firmwareName,
                            .circuit = std::move(circuit.description), .circuitName = std::move(circuit.name), .speed = options.speed,
                            .capabilities = capabilities(options)};
    if (options.firmware && start.firmware) {  // A session saves the firmware as it was given, HEX text or ELF image.
        std::ifstream stream{*options.firmware, std::ios::binary};
        start.firmwareBytes.assign(std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{});
    }
    if (options.mcuFile) {
        std::ifstream      stream{*options.mcuFile, std::ios::binary};
        std::ostringstream text;
        text << stream.rdbuf();
        start.mcuDescription = text.str();
    } else
        start.mcuName = options.mcu;
    try {
        (void)start.device();  // Every session makes its own: one that cannot be made is reported now.
    } catch (const std::exception& error) {
        std::println(stderr, "siliconforge: {}", error.what());
        return 1;
    }
    try {
        app::session::Store store{options.data.value_or(defaultSaasData) / "sessions", storeLimits(options)};
        if constexpr (webfront::embeddedFrontendAvailable) {
            if (options.display == Display::Window) {
                WindowApp window{webConfig(options)};
                return serveSessions(window, store, std::move(start), options);
            }
        }
        ServedApp web{webConfig(options)};
        return serveSessions(web, store, std::move(start), options);
    } catch (const std::exception& error) {
        std::println(stderr, "siliconforge: {}", error.what());
        return 1;
    }
}

/// Serves the interface until the window is closed or, without a window, until the program is stopped.
template <typename App>
int serve(App& web, app::Simulation& simulation, const Options& options, const std::string& firmwareName, SelectedCircuit circuit,
          const std::filesystem::path& workspace) {
    // The bridge is compiled once, for an application of any type (Bridge.hpp): the host stands for this one.
    app::HostOf<App> host{web};
    app::Bridge      bridge{host, simulation, firmwareName,
                            options.mcuFile ? std::nullopt : std::optional<std::string_view>{options.mcu},
                            std::move(circuit.description), std::move(circuit.name), workspace, capabilities(options),
                            options.mcpPort};
    webfront::testing::JasmineTest tests{web};  // Inert unless the build is a WebFront Jasmine test target.
    // The page of the native window sets its application menu (ui/menu.js) through the window service, which answers the
    // embedded view only: a page in a browser is refused and keeps its buttons.
    webfront::services::Window<App> windowService{web};
    // What the page finds again at the next window (theme, sizes of the panels, views: ui/prefs.js) is kept by the
    // application, for its window only: the storage of a page follows the port of its address. The service keeps nothing
    // for its sessions, whose pages have their browser's storage.
    std::optional<webfront::services::Preferences<App>> preferences;
    if (!options.saas)
        preferences.emplace(web, webfront::services::PreferencesOptions{.name = std::string{stateName}, .directory = stateFolder()});
    const auto limits = capabilities(options);
    // The file a menu entry opens (Open Firmware…, Open Circuit…, Open MCU Description…), chosen in a dialog of the
    // system: a native menu is no gesture in the page, which a file input needs. The view of the window only. The page
    // is told later with the name and the content of the file, as a file input gives them, or with an empty name when
    // the dialog is dismissed: siliconForge.onFileChosen(request, name, bytes, problem).
    web.cppFunction("sf.chooseFile", [&web, limits](typename App::UI caller, std::string kind, double request) -> webfront::ResultTask<void> {
        using webfront::frontend::FileDialog;
        if (!caller.isEmbeddedView())
            throw webfront::BridgeError("siliconforge.notInWindow", "A file dialog of the system opens from the native window only");
        FileDialog dialog{.kind = FileDialog::Kind::open};
        std::size_t limit = limits.jsonLimit;
        if (kind == "firmware") {
            dialog.title   = "Open Firmware";
            dialog.filters = {{"Firmware", {"hex", "ihx", "elf"}}};
            limit          = limits.firmwareLimit;
        } else if (kind == "circuit") {
            dialog.title   = "Open Circuit";
            dialog.filters = {{"Circuit", {"json"}}};
        } else if (kind == "mcu") {
            dialog.title   = "Open MCU Description";
            dialog.filters = {{"MCU description", {"json"}}};
        } else if (kind == "netlist") {  // The two files of a design for an FPGA, asked one after the other
            dialog.title   = "Open Design: Netlist";
            dialog.filters = {{"Netlist written by Yosys", {"json"}}};
            limit          = limits.firmwareLimit;
        } else if (kind == "constraints") {
            dialog.title   = "Open Design: Constraints";
            dialog.filters = {{"Constraints", {"cst"}}};
        } else {
            throw webfront::BridgeError("siliconforge.invalidArgument", "Unknown kind of file: " + kind);
        }
        const auto answer = [caller, request, limit](std::vector<std::filesystem::path> paths) {
            std::string               name, problem;
            std::vector<std::uint8_t> bytes;
            if (!paths.empty()) {
                try {
                    name = paths.front().filename().string();
                    std::error_code code;
                    const auto      size = std::filesystem::file_size(paths.front(), code);
                    if (code)
                        throw std::runtime_error("the file cannot be read");
                    if (limit && size > limit)
                        throw std::runtime_error(std::format("the file has {} bytes, more than the {} allowed", size, limit));
                    std::ifstream input(paths.front(), std::ios::binary);
                    if (!input)
                        throw std::runtime_error("the file cannot be opened");
                    bytes.resize(static_cast<std::size_t>(size));
                    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                    // The whole file, as its size said: a file cut short or grown meanwhile is not what was chosen.
                    if (static_cast<std::size_t>(input.gcount()) != bytes.size() || input.peek() != std::ifstream::traits_type::eof())
                        throw std::runtime_error("the file could not be read whole");
                } catch (const std::exception& error) {
                    problem = error.what();
                    bytes.clear();
                }
            }
            caller.jsFunction("siliconForge.onFileChosen")(request, name, bytes, problem);
        };
        // For the specs: a path that answers in place of the dialog, which no spec can choose in. One for a kind of file
        // (SILICONFORGE_TEST_CHOSEN_NETLIST) comes before the one for every kind.
        std::string specific = "SILICONFORGE_TEST_CHOSEN_" + kind;
        std::ranges::transform(specific, specific.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        for (const auto& variable : {specific, std::string{"SILICONFORGE_TEST_CHOSEN_FILE"}})
            if (const auto* chosen = std::getenv(variable.c_str()); chosen && *chosen) {
                answer({std::filesystem::path(chosen)});
                co_return;
            }
        co_await (web.uiExecutor().schedule() | webfront::networking::ex::then([caller, dialog = std::move(dialog), answer] {
            const auto window = caller.windowControl().get();
            if (!window || !(*window)->showFileDialog(dialog, answer))
                answer({});
        }));
    });
    // The "Export…" of the native window: a dialog of the system says where the circuit goes, and the application writes
    // it there. The page hands the text and a name to propose; the path stays here. The page is told later:
    // siliconForge.onFileSaved(request, name, problem), with an empty name when the dialog is dismissed.
    web.cppFunction("sf.saveFile", [&web, limits](typename App::UI caller, double request, std::string suggested, std::string text) -> webfront::ResultTask<void> {
        using webfront::frontend::FileDialog;
        if (!caller.isEmbeddedView())
            throw webfront::BridgeError("siliconforge.notInWindow", "A file dialog of the system opens from the native window only");
        if (limits.jsonLimit && text.size() > limits.jsonLimit)
            throw webfront::BridgeError("siliconforge.invalidArgument", "The circuit is too large to be written");
        FileDialog dialog{.kind = FileDialog::Kind::save, .title = "Export Circuit", .filters = {{"Circuit", {"json"}}}, .suggestedName = std::move(suggested)};
        if (!webfront::frontend::validFileDialog(dialog))
            throw webfront::BridgeError("siliconforge.invalidArgument", "This name cannot be proposed for the file");
        const auto answer = [caller, request, text = std::move(text)](std::vector<std::filesystem::path> paths) {
            std::string name, problem;
            if (!paths.empty()) {
                auto path = paths.front();
                if (!path.has_extension())
                    path += ".json";
                name = path.filename().string();
                std::ofstream output(path, std::ios::binary | std::ios::trunc);
                output << text;
                if (!output.flush())
                    problem = "the file could not be written";
            }
            caller.jsFunction("siliconForge.onFileSaved")(request, name, problem);
        };
        // For the specs: a path that answers in place of the dialog, which no spec can choose in. Without one, a spec has
        // no dialog at all: the page keeps its own way of handing the file.
        if (const auto* chosen = std::getenv("SILICONFORGE_TEST_SAVED_FILE"); chosen && *chosen) {
            answer({std::filesystem::path(chosen)});
            co_return;
        }
        if (driveByJasmine())
            throw webfront::BridgeError("siliconforge.notInWindow", "No dialog of the system under the specs");
        co_await (web.uiExecutor().schedule() | webfront::networking::ex::then([caller, dialog = std::move(dialog), answer] {
            const auto window = caller.windowControl().get();
            if (!window || !(*window)->showFileDialog(dialog, answer))
                answer({});
        }));
    });
    if (options.firmware)
        simulation.run();
    // In its window the application is not a page to open: the address is told where the interface is served to be opened
    // (a browser, another machine), or when the person chose the port (--port, WEBFRONT_PORT) or the address.
    const bool inWindow = std::same_as<App, WindowApp> && options.display == Display::Window;
    const char* const environmentPort = std::getenv("WEBFRONT_PORT");  // WebFront reads it when --port gives none
    if (!inWindow || !options.port.empty() || (environmentPort && *environmentPort) || options.address != "127.0.0.1")
        std::println("SiliconForge: http://{}:{}/", options.address == "0.0.0.0" ? "localhost" : options.address, web.port());
    if (const auto agent = bridge.agentUrl())
        std::println("MCP server of the agent: {} (Authorization: Bearer $SILICONFORGE_MCP_TOKEN in the terminal of the window)", *agent);
    std::fflush(stdout);  // A service writes to a journal, not a terminal: the address must not wait in a buffer.
    if (options.display == Display::None)
        runUntilStopped(web);
    else
        web.show("index.html");
    app::applicationmcp::shutdown(web);  // Always: the pin observers and test hooks must be gone before the bridge is destroyed.
    if (driveByJasmine() && !stateFolder().empty()) {
        std::error_code ignored;
        std::filesystem::remove_all(stateFolder(), ignored);
    }
    return tests.exitCode();
}

}  // namespace

int main(int argc, char** argv) {
    // `siliconforge --confine-exec <project> -- <program>...`: how the Shell of the terminal is confined on Linux (#173).
    if (argc >= 2 && std::string_view{argv[1]} == app::confinement::helperOption)
        return app::confinement::run(std::vector<std::string>(argv + 2, argv + argc));
    // `siliconforge bench ...`: the bench without a window (ADR 0010, #80), before anything of the interface starts.
    if (argc >= 2 && std::string_view{argv[1]} == "bench")
        return app::benchcommand::main(argc - 2, argv + 2);
    const auto arguments = withEnvironment(argc, argv);
    if (!arguments)
        return 1;
    auto options = parseOptions(*arguments);
    if (!options) {
        printUsage();
        return 1;
    }
    for (const auto& directory : options->mcuPaths)
        for (const auto& [path, error] : mcu::addPath(directory))
            std::println(stderr, "{}{}: {}", path.string(), error.path, error.message);
    if (options->help) {
        printUsage();
        return 0;
    }
    // From the terminal of a window, an interface of its own is not what is asked for (#169). The UI tests drive theirs.
    if (!options->headless && !options->saas && !options->newWindow && options->display != Display::None && !driveByJasmine()) {
        if (const auto open = app::openwindow::ofTerminal(std::getenv("SILICONFORGE_MCP_URL"), std::getenv("SILICONFORGE_MCP_TOKEN"),
                                                          app::openwindow::answers)) {
            std::println(stderr,
                         "siliconforge: this terminal belongs to a window that is already open ({}). Load the firmware there with the "
                         "load_firmware tool of its MCP server. To open another window all the same, pass --new-window.",
                         *open);
            return 1;
        }
    }
    auto selected = selectCircuit(*options);
    if (!selected)
        return 1;
    const bool circuitChoosesMcu = selected->description.is_object() && !options->explicitMcu && !options->mcuFile;
    if (circuitChoosesMcu)
        options->mcu = circuit::targetMcu(selected->description);  // The circuit chooses its chip.
    std::unique_ptr<Mcu> device;
    if (options->mcuFile) {
        if (options->explicitMcu)
            std::println(stderr, "Warning: --mcu-file overrides --mcu '{}'", options->mcu);
        auto result = mcu::load(*options->mcuFile);
        if (!result) {
            std::println(stderr, "{}{}: {}", options->mcuFile->string(), result.error().path, result.error().message);
            return 1;
        }
        device = std::move(*result);
    } else
        device = mcu::create(options->mcu);
    if (!device) {
        // Says where the name comes from and what could be chosen instead (#102).
        std::string known;
        for (const auto name : mcu::available())
            known += (known.empty() ? "" : ", ") + std::string{name};
        if (circuitChoosesMcu)
            std::println(stderr, "{}/chip/mcu: Unknown microcontroller '{}' (available: {})",
                         options->circuit.value_or("arduino-demo"), options->mcu, known);
        else
            std::println(stderr, "Unknown microcontroller '{}' (available: {})", options->mcu, known);
        printUsage();
        return 1;
    }
    std::string                 firmwareName;
    std::optional<ProgramImage> program;
    if (options->firmware) {
        auto image = loadProgram(*options->firmware);
        if (!image) {
            std::println(stderr, "{}: {}{}", options->firmware->string(), image.error().message,
                         image.error().line ? std::format(" (line {})", image.error().line) : std::string{});
            return 1;
        }
        try {
            device->load(*image);
        } catch (const std::exception& e) {
            std::println(stderr, "{}", e.what());
            return 1;
        }
        firmwareName = options->firmware->filename().string();
        program      = std::move(*image);
    } else if (options->headless) {
        std::println(stderr, "--headless needs a firmware");
        return 1;
    }

    if (options->headless) {
        // Without an interface the circuit still matters to the firmware: pull-downs, dividers and what its inputs read.
        std::unique_ptr<circuit::Circuit> wiring;
        if (options->circuit && selected->description.is_object()) {
            auto created = circuit::Circuit::create(selected->description);
            if (created) {
                if (auto attached = (*created)->attach(*device); !attached)
                    created = std::unexpected(attached.error());
            }
            if (!created) {
                std::println(stderr, "{}{}: {}", *options->circuit, created.error().path, created.error().message);
                return 1;
            }
            wiring = std::move(*created);
            for (auto& pin : device->pins())
                pin.subscribeDrive([&wiring](const Pin&, Cycles) { wiring->update(); });
        }
        return runHeadless(*device, *options);
    }

    if (options->saas)
        return runService(*options, std::move(*selected), std::move(program), firmwareName);
    const auto workspace = workspaceOf(*options);
    if (!workspace)
        return 1;
    try {
        // The native window comes first: the simulation starts its thread when it is built, and WebFront repairs the
        // environment inherited from a Snap terminal only while the process has a single thread.
        std::optional<WindowApp> window;
        if constexpr (webfront::embeddedFrontendAvailable) {
            if (options->display == Display::Window) {
                try {
                    window.emplace(webConfig(*options));
                } catch (const std::exception& error) {
                    // Typically no graphical session (no DISPLAY or WAYLAND_DISPLAY): fall back to the browser.
                    std::println(stderr, "siliconforge: no native window ({}), using the system browser", error.what());
                }
            }
        }
        app::Simulation simulation{std::move(device)};
        simulation.setSpeed(options->speed);
        if (window)
            return serve(*window, simulation, *options, firmwareName, std::move(*selected), *workspace);
        ServedApp web{webConfig(*options)};
        return serve(web, simulation, *options, firmwareName, std::move(*selected), *workspace);
    } catch (const std::exception& error) {
        std::println(stderr, "siliconforge: {}", error.what());
        return 1;
    }
}
