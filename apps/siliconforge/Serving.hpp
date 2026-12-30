#pragma once

// How the interface is served by a WebFront application, whatever its type: included by the unit of each type
// (ServeWindow.cpp, ServeBrowser.cpp) and by nothing else, see Launch.hpp.

#include "ApplicationMcp.hpp"
#include "Bridge.hpp"
#include "HostOf.hpp"
#include "Launch.hpp"
#include "SessionHost.hpp"

#include <EmbeddedUI.hpp>

#include <webfront/WebFront.hpp>
#include <webfront/services/preferences/PreferencesService.hpp>
#include <webfront/services/window/WindowService.hpp>
#include <webfront/testing/Jasmine.hpp>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace siliconforge::app::launch {

/// The interface embedded in the executable, behind the directory of --ui when one is given (development).
using Filesystem = webfront::fs::DocumentRootFirstFSWith<EmbeddedUI>;

[[nodiscard]] inline webfront::WebFrontConfig webConfig(const Options& options) {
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

/// Set by SIGINT and SIGTERM (`systemctl stop`, Ctrl+C): the server stops, and the program ends as when its window closes.
inline std::atomic<bool> stopRequested{false};
static_assert(std::atomic<bool>::is_always_lock_free, "the flag is set by a signal handler");

inline void requestStop(int) {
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
int serveSessions(App& web, session::Store& store, SessionStart start, const Options& options) {
    int exitCode = 0;
    {
        SessionHost<App>         host{web, store, std::move(start), hostLimits(options)};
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

/// Serves the interface until the window is closed or, without a window, until the program is stopped.
/// `hasWindow`: the application has the native window, and shows the interface in it.
template <typename App>
int serve(App& web, Simulation& simulation, const Options& options, const std::string& firmwareName, SelectedCircuit circuit,
          const std::filesystem::path& workspace, bool hasWindow) {
    // The bridge is compiled once, for an application of any type (Bridge.hpp): the host stands for this one.
    HostOf<App> host{web};
    Bridge      bridge{host, simulation, firmwareName,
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
    const bool inWindow = hasWindow && options.display == Display::Window;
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
    applicationmcp::shutdown(web);  // Always: the pin observers and test hooks must be gone before the bridge is destroyed.
    if (driveByJasmine() && !stateFolder().empty()) {
        std::error_code ignored;
        std::filesystem::remove_all(stateFolder(), ignored);
    }
    return tests.exitCode();
}

}  // namespace siliconforge::app::launch
