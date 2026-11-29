// siliconforge: runs a firmware on an emulated MCU, with a web interface (WebFront) or headless.

#include "Simulation.hpp"
#include "Capabilities.hpp"
#include "BenchCommand.hpp"
#include "Seed.hpp"
#include "WebBridge.hpp"

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/mcu/Registry.hpp>

#include <webfront/WebFront.hpp>
#include <webfront/testing/Jasmine.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <optional>
#include <print>
#include <string>
#include <string_view>

using namespace siliconforge;

namespace {

/// Where the interface is displayed.
enum class Display { Window, Browser, None };

struct Options {
    std::string                  mcu{mcu::defaultName};
    std::optional<std::filesystem::path> firmware;
    bool                         headless{false};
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
    std::filesystem::path        ui{SILICONFORGE_UI_DIR};
    bool                         saas{false};  ///< Served to the public (ADR 0012): no window, no terminal, no agent, limits.
    std::optional<std::filesystem::path> workspace;  ///< The working directory of the editor, the bench and the terminal.
    std::optional<double>        maxSpeed;  ///< --saas: the fastest emulation a page may ask for.
};

/// Where the files of the session go when --saas is given without --workspace.
const std::filesystem::path defaultSaasWorkspace{std::filesystem::path{".siliconforge"} / "workspace"};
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

Runs a firmware on an emulated microcontroller and shows its interface in a window{}. The interface is also served
on http://<address>:<port>/.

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
  --browser           Show the interface in the system browser instead of a window
  --no-browser        Serve the interface without opening a window or a browser
  --ui <directory>    Interface files (default: the ui/ directory of the sources)
  --workspace <dir>   Working directory of the editor, the bench and the terminal (default: the current directory;
                      with --saas, .siliconforge/workspace, created if needed)
  --saas              Serve the interface to the public (ADR 0012): no window, no agent terminal, no MCP server; the
                      editor and the bench stay in the working directory (16 MiB, 256 files), seeded with the sources
                      and the scenario of the examples when it is empty; uploads are bounded
                      (256 KiB of JSON, 1 MiB of firmware), and so are the speed and the scenarios (60 s simulated).
                      Port 8080 unless --port or WEBFRONT_PORT gives one
  --max-speed <factor> With --saas, the fastest emulation a page may ask for (default 1, real time)
  --help              This help)",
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

std::optional<Options> parseOptions(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument{argv[i]};
        const auto             value = [&]() -> std::optional<std::string_view> {
            if (i + 1 >= argc)
                return std::nullopt;
            return std::string_view{argv[++i]};
        };
        if (argument == "--help" || argument == "-h") {
            options.help = true;
            continue;
        }
        if (argument == "--headless") {
            options.headless = true;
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
            else
                options.ui = *text;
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
        // A service has no window, and no browser to open on the server.
        options.display = driveByJasmine() ? Display::Window : Display::None;
        if (options.port.empty() && !std::getenv("WEBFRONT_PORT"))
            options.port = defaultSaasPort;
    } else if (options.maxSpeed) {
        std::println(stderr, "--max-speed applies to --saas");
        return std::nullopt;
    }
    return options;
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

webfront::WebFrontConfig webConfig(const Options& options) {
    webfront::WebFrontConfig config{.address = options.address, .port = options.port, .documentRoot = options.ui,
                                    .window = {.title = "SiliconForge", .width = 1480, .height = 960}};
    if (isLoopback(options.address) && !options.saas) {  // The service has no terminal, even on a loopback address.
        config.allowPtyPages                    = true;
        config.contentPolicy.allowMissingOrigin = false;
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

/// The working directory of the session: --workspace, else the current directory, or with --saas a directory of its
/// own, created if needed. Empty after reporting why it cannot be used.
std::optional<std::filesystem::path> workspaceOf(const Options& options) {
    if (!options.workspace && !options.saas)
        return std::filesystem::current_path();
    const auto      directory = options.workspace.value_or(defaultSaasWorkspace);
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error || !std::filesystem::is_directory(directory)) {
        std::println(stderr, "siliconforge: cannot use {} as the working directory{}", directory.string(), error ? ": " + error.message() : std::string{});
        return std::nullopt;
    }
    if (options.saas) {  // A session cannot create files: an empty directory gets the sources and the scenario of the examples.
        if (auto filled = app::seed::fill(directory); !filled) {
            std::println(stderr, "siliconforge: {}", filled.error());
            return std::nullopt;
        }
    }
    return std::filesystem::absolute(directory).lexically_normal();
}

/// Serves the interface until the window is closed or, without a window, until the program is stopped.
template <typename App>
int serve(App& web, app::Simulation& simulation, const Options& options, const std::string& firmwareName, SelectedCircuit circuit,
          const std::filesystem::path& workspace) {
    app::WebBridge<App> bridge{web, simulation, firmwareName,
                               options.mcuFile ? std::nullopt : std::optional<std::string_view>{options.mcu},
                               std::move(circuit.description), std::move(circuit.name), options.address, workspace, capabilities(options)};
    webfront::testing::JasmineTest tests{web};  // Inert unless the build is a WebFront Jasmine test target.
    if (options.firmware)
        simulation.run();
    std::println("SiliconForge{}: http://{}:{}/", options.saas ? " (SaaS)" : "", options.address == "0.0.0.0" ? "localhost" : options.address, web.port());
    if (options.saas)
        std::println("Working directory of the session: {}", workspace.string());
    if (const auto agent = bridge.agentUrl())
        std::println("MCP server of the agent: {} (Authorization: Bearer $SILICONFORGE_MCP_TOKEN in the terminal of the window)", *agent);
    std::fflush(stdout);  // A service writes to a journal, not a terminal: the address must not wait in a buffer.
    if (options.display == Display::None)
        web.run();
    else
        web.show("index.html");
    web.shutdown();  // Always: the pin observers and test hooks must be gone before the bridge is destroyed.
    return tests.exitCode();
}

}  // namespace

int main(int argc, char** argv) {
    // `siliconforge bench ...`: the bench without a window (ADR 0010, #80), before anything of the interface starts.
    if (argc >= 2 && std::string_view{argv[1]} == "bench")
        return app::benchcommand::main(argc - 2, argv + 2);
    auto options = parseOptions(argc, argv);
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
    auto selected = selectCircuit(*options);
    if (!selected)
        return 1;
    if (selected->description.is_object() && !options->explicitMcu && !options->mcuFile)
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
        std::println(stderr, "Unknown microcontroller '{}'", options->mcu);
        printUsage();
        return 1;
    }
    std::string firmwareName;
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

    const auto workspace = workspaceOf(*options);
    if (!workspace)
        return 1;
    try {
        app::Simulation simulation{std::move(device)};
        simulation.setSpeed(options->speed);
        if constexpr (webfront::embeddedFrontendAvailable) {
            if (options->display == Display::Window) {
                std::optional<webfront::EmbeddedWebFront> window;
                try {
                    window.emplace(webConfig(*options));
                } catch (const std::exception& error) {
                    // Typically no graphical session (no DISPLAY or WAYLAND_DISPLAY): fall back to the browser.
                    std::println(stderr, "siliconforge: no native window ({}), using the system browser", error.what());
                }
                if (window) {
                    return serve(*window, simulation, *options, firmwareName, std::move(*selected), *workspace);
                }
            }
        }
        webfront::WebFront web{webConfig(*options)};
        return serve(web, simulation, *options, firmwareName, std::move(*selected), *workspace);
    } catch (const std::exception& error) {
        std::println(stderr, "siliconforge: {}", error.what());
        return 1;
    }
}
