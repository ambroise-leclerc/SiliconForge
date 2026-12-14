// The tools of the window on the MCP of the application (#245): a real application serves them on its own port and token,
// beside the server of Mcp.hpp, and a client over HTTP gets the same tools and the same results from both.

#include "../../apps/siliconforge/McpClient.hpp"
#include "../../apps/siliconforge/WebBridge.hpp"

#include <webfront/testing/Bdd.hpp>
#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/mcu/Registry.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <condition_variable>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace webfront::bdd;
using namespace siliconforge;
using Json = nlohmann::json;

namespace {

struct Directory {
    Directory() : path{std::filesystem::temp_directory_path() / std::format("siliconforge-mcp-{:x}", std::random_device{}())} {
        std::filesystem::create_directories(path);
    }
    ~Directory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
    Directory(const Directory&)            = delete;
    Directory& operator=(const Directory&) = delete;
    std::filesystem::path path;
};

webfront::WebFrontConfig loopback() {
    webfront::WebFrontConfig config{.address = "127.0.0.1", .port = "0"};
    config.allowPtyPages                    = true;  // As the workstation: it is what serves the agent.
    config.contentPolicy.allowMissingOrigin = false;
    return config;
}

/// The window of a workstation without a page: its application serving, and the bridge with its two MCP servers.
static_assert(app::mcpclient::answerTimeout > app::applicationmcp::callTimeout);

/// The windows of these tests draw their token: one the developer's environment chose is for their own windows.
const bool drawnToken = [] {
    for (const auto* name : {"SILICONFORGE_MCP_TOKEN", "SILICONFORGE_MCP_URL"})
#if defined(_WIN32)
        _putenv_s(name, "");
#else
        unsetenv(name);
#endif
    return true;
}();

struct Window {
    explicit Window(const std::filesystem::path& project)
        : simulation{mcu::create("atmega328p")},
          bridge{web, simulation, "", "atmega328p", circuit::builtinDescription("arduino-demo"), "arduino-demo", "127.0.0.1", project},
          server{[this] { web.run(); }} {
        bridge.observeAgent([this](const app::mcp::Activity& entry) {
            std::scoped_lock lock{mutex};
            journal.push_back(entry);
            added.notify_all();
        });
    }
    ~Window() {
        web.stop();
        server.join();
        app::applicationmcp::shutdown(web);
    }

    app::mcpclient::Session connect() {
        require(bridge.applicationMcp() != nullptr);
        const auto environment = bridge.applicationMcp()->clientEnvironment();
        auto       url         = app::localhttp::parse(environment.at("WEBFRONT_MCP_URL"));
        require(url.has_value());
        auto session = app::mcpclient::Session::open(*url, environment.at("WEBFRONT_MCP_TOKEN"));
        if (!session)
            fail(session.error());
        return std::move(*session);
    }
    /// The first `count` entries of the journal, once it has them.
    std::vector<app::mcp::Activity> entries(std::size_t count) {
        std::unique_lock lock{mutex};
        added.wait_for(lock, std::chrono::seconds{5}, [&] { return journal.size() >= count; });
        return journal;
    }

    webfront::WebFront             web{loopback()};
    app::Simulation                simulation;
    app::WebBridge<webfront::WebFront> bridge;
    std::mutex                     mutex;
    std::condition_variable        added;
    std::vector<app::mcp::Activity> journal;
    std::jthread                   server;
};

/// The result of tools/call on the MCP of the application.
Json call(app::mcpclient::Session& session, const std::string& name, Json arguments = Json::object()) {
    auto result = session.request("tools/call", {{"name", name}, {"arguments", std::move(arguments)}});
    if (!result)
        fail(result.error());
    return std::move(*result);
}
/// The same on the server of Mcp.hpp.
Json old(Window& window, const std::string& name, Json arguments = Json::object()) {
    return window.bridge.agentTools()
        .handle({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", name}, {"arguments", std::move(arguments)}}}})
        ->at("result");
}
Json data(const Json& result) {
    if (result.at("isError").get<bool>())
        fail(result.at("content")[0].at("text").get<std::string>());
    return result.at("structuredContent");
}

std::filesystem::path blink() {
    const std::filesystem::path firmware = std::filesystem::path{SILICONFORGE_FIRMWARE_DIR} / "blink.hex";
    if (!std::filesystem::exists(firmware))
        skip(firmware.string(), " is missing: build the firmware (see firmware/README.md)");
    return firmware;
}

}  // namespace

const Scenario bothServersListTheSameTools{"The MCP of the application lists the tools of the window, with the same schemas", {"app", "bridge", "mcp"}, [] {
    Directory directory;
    Window    window{directory.path};
    auto      session = window.connect();
    const auto listed = session.request("tools/list");
    require(listed.has_value());
    const auto before = window.bridge.agentTools().handle({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/list"}})->at("result").at("tools");
    const auto& after = listed->at("tools");
    requireEqual(after.size(), before.size());
    for (std::size_t index = 0; index < before.size(); ++index) {
        const auto name = before[index].at("name").get<std::string>();
        checkEqual(after[index].at("name"), name);
        checkEqual(after[index].at("description"), before[index].at("description"));
        checkEqual(after[index].at("inputSchema"), before[index].at("inputSchema"));
        // bench_run reads, and loads when it may: it is not announced as read-only.
        checkEqual(after[index].at("annotations").at("readOnlyHint").get<bool>(),
                   name != "bench_run" && before[index].at("annotations").at("readOnlyHint").get<bool>());
    }
}};

const Scenario bothServersGiveTheSameResults{"A client gets the same results and the same errors from both servers", {"app", "bridge", "mcp"}, [] {
    const auto firmware = blink();
    Directory  directory;
    std::filesystem::create_directories(directory.path / "firmware");
    std::filesystem::copy_file(firmware, directory.path / "firmware" / "blink.hex");
    Window window{directory.path};
    auto   session = window.connect();
    const auto same = [&](const std::string& name, const Json& arguments = Json::object()) {
        const auto before = old(window, name, arguments);
        const auto after  = call(session, name, arguments);
        checkEqual(after.at("isError"), before.at("isError"));
        checkEqual(after.at("content"), before.at("content"));
        checkEqual(after.value("structuredContent", Json{}), before.value("structuredContent", Json{}));
    };
    // What load_firmware of the server of Mcp.hpp shows (sf.loadFirmware does the same, WebBridgeTests.cpp).
    const auto loaded = [&](const std::function<Json()>& load) {
        data(load());
        data(old(window, "reset"));
        window.simulation.access([](Mcu& mcu) { mcu.run(100000); });
        return std::pair{data(old(window, "status")).at("firmware"), data(old(window, "read_pins"))};
    };
    const Json arguments{{"path", "firmware/blink.hex"}, {"run", false}};
    const auto before = loaded([&] { return old(window, "load_firmware", arguments); });
    const auto after  = loaded([&] { return call(session, "load_firmware", arguments); });
    checkEqual(after.first, "blink.hex");
    checkEqual(after.first, before.first);
    checkEqual(after.second, before.second);
    for (const auto* name : {"status", "read_pins", "serial_read", "circuit_get", "bench_list", "catalog_search"})
        same(name);
    same("catalog_search", {{"query", "led"}});
    same("circuit_find_place", {{"type", "led"}});
    same("measure", {{"pin", "D13"}, {"quantity", "dutyCycle"}});
    same("measure", {{"pin", "D99"}, {"quantity", "dutyCycle"}});
    same("load_firmware", {{"path", "../outside.hex"}});
    same("set_component", {{"component", "nothing"}, {"state", "pressed"}, {"value", 1}});
    same("bench_open", {{"run", "nothing"}});
    same("circuit_edit", {{"operations", Json::array()}});
    checkEqual(data(call(session, "set_voltage", {{"pin", "A0"}, {"volts", 2.5}})).at("volts"), 2.5);
}};

const Scenario theApplicationMcpRefusesTheChangesWhileThePersonKeeps{
    "While the person keeps the controls, the MCP of the application refuses the changes, answers the reads and keeps the journal",
    {"app", "bridge", "mcp"}, [] {
    Directory directory;
    Window    window{directory.path};
    auto      session = window.connect();
    window.bridge.letAgentDrive(false);
    const auto refused = call(session, "reset");
    checkEqual(refused.at("isError"), true);
    checkEqual(refused.at("_meta").at("webfront/error").at("code"), "webfront.denied");
    checkEqual(call(session, "read_pins").at("isError"), false);
    window.bridge.letAgentDrive(true);
    checkEqual(call(session, "reset").at("isError"), false);
    checkEqual(call(session, "set_voltage", {{"pin", "D99"}, {"volts", 1}}).at("isError"), true);
    const auto journal = window.entries(4);
    requireEqual(journal.size(), 4);
    checkEqual(journal[0].tool, "reset");
    check(!journal[0].ok);
    check(journal[0].summary.contains("keeps the controls"));
    checkEqual(journal[1].tool, "read_pins");
    check(journal[1].ok);
    check(journal[1].result.contains("pins"));
    check(journal[2].ok);
    checkEqual(journal[3].arguments, Json{{"pin", "D99"}, {"volts", 1}});
    check(!journal[3].ok);
    checkEqual(journal[3].summary, "No pin D99");
}};

const Scenario benchRunOnTheApplicationMcpLoadsOnlyWhenAllowed{"bench_run of the MCP of the application loads only when the person lets the agent drive",
                                                               {"app", "bridge", "mcp"}, [] {
    const auto firmware = blink();
    Directory  directory;
    for (const auto* name : {"firmware", "scenarios", "circuits"})
        std::filesystem::create_directories(directory.path / name);
    std::filesystem::copy_file(firmware, directory.path / "firmware" / "blink.hex");
    Window window{directory.path};
    auto   session = window.connect();
    data(call(session, "circuit_new", {{"name", "Bench"}}));
    data(call(session, "circuit_save", {{"path", "circuits/bench.json"}}));
    std::ofstream{directory.path / "scenarios" / "blink.json"} << R"({
  "formatVersion": 1, "name": "D13 goes high", "circuit": "../circuits/bench.json", "firmware": "../firmware/blink.hex",
  "steps": [{"label": "D13 goes high", "waitFor": {"pin": "D13", "state": "high"}, "timeout": "2s"}]
})";
    data(call(session, "circuit_new", {{"name", "Mine"}}));
    const auto run = [&](bool load) { return data(call(session, "bench_run", {{"scenario", "blink.json"}, {"load", load}})); };
    window.bridge.letAgentDrive(false);
    const auto kept = run(true);
    checkEqual(kept.at("verdict"), "pass");
    check(kept.at("notLoaded").get<std::string>().size() > 0);
    check(!kept.contains("loaded"));
    check(!kept.contains("report"));
    checkEqual(data(call(session, "circuit_get")).at("name"), "Mine");
    window.bridge.letAgentDrive(true);
    checkEqual(run(true).at("loaded").at("firmware"), "firmware/blink.hex");
    checkEqual(data(call(session, "circuit_get")).at("name"), "Bench");
    check(data(call(session, "bench_run", {{"scenario", "blink.json"}, {"evidence", true}})).contains("report"));
    checkEqual(call(session, "bench_run", {{"scenario", "blink.json"}, {"load", "yes"}}).at("isError"), true);
}};

const Scenario aMeasureThatWaitsDoesNotHoldTheOtherCalls{"A measure that waits for the emulation does not hold the other calls", {"app", "bridge", "mcp"}, [] {
    const auto firmware = blink();
    Directory  directory;
    std::filesystem::create_directories(directory.path / "firmware");
    std::filesystem::copy_file(firmware, directory.path / "firmware" / "blink.hex");
    Window window{directory.path};
    window.simulation.setSpeed(0.1);  // Two simulated seconds last twenty: the reset below ends the measure long before.
    auto measuring = window.connect();
    auto other     = window.connect();
    data(call(other, "load_firmware", {{"path", "firmware/blink.hex"}}));
    std::optional<Json> measured;
    std::atomic<bool>   done{false};
    std::jthread        measure{[&] {
        measured = call(measuring, "measure", {{"pin", "D13"}, {"quantity", "frequency"}, {"window", 2}});
        done     = true;
    }};
    do {  // Until the measure saw one: a reset sent before it started does not restart its capture.
        std::this_thread::sleep_for(std::chrono::milliseconds{300});
        checkEqual(call(other, "reset").at("isError"), false);
    } while (!done);
    measure.join();
    require(measured.has_value());
    checkEqual(measured->at("isError"), true);
    check(measured->at("content")[0].at("text").get<std::string>().contains("capture restarted"));
}};

const Scenario theApplicationMcpRefusesAnotherToken{"The MCP of the application refuses a client without its token", {"app", "bridge", "mcp"}, [] {
    Directory directory;
    Window    window{directory.path};
    require(window.bridge.applicationMcp() != nullptr);
    const auto url = app::localhttp::parse(window.bridge.applicationMcp()->url());
    require(url.has_value());
    const auto answer = app::localhttp::post(*url, "wrong", "{}");
    require(answer.has_value());
    checkEqual(answer->status, 401);
}};

const Scenario theApplicationMcpSharesTheTokenOfTheClients{"A token the MCP of the application would refuse is not replaced: it is not served", {"app", "mcp"}, [] {
    check(app::applicationmcp::usableToken(app::mcp::newToken()));
    check(app::applicationmcp::usableToken(std::string(1024, 'x')));
    for (const auto& refused : {std::string(31, 'x'), std::string(1025, 'x'), std::string(31, 'x') + " ", std::string(32, 'x') + "\xc3\xa9"})
        check(!app::applicationmcp::usableToken(refused));
}};

const Scenario theWindowClosesWhileAMeasureWaits{"The window closes while a measure waits for the emulation", {"app", "bridge", "mcp"}, [] {
    const auto firmware = blink();
    Directory  directory;
    std::filesystem::create_directories(directory.path / "firmware");
    std::filesystem::copy_file(firmware, directory.path / "firmware" / "blink.hex");
    std::optional<Window> window{std::in_place, directory.path};
    window->simulation.setSpeed(0.1);  // Ten simulated seconds last a hundred: only the closing ends the measure in time.
    auto measuring = window->connect();
    data(call(measuring, "load_firmware", {{"path", "firmware/blink.hex"}}));
    std::jthread measure{[&] { (void)measuring.request("tools/call", {{"name", "measure"}, {"arguments", {{"pin", "D13"}, {"quantity", "frequency"}, {"window", 10}}}}); }};
    std::this_thread::sleep_for(std::chrono::milliseconds{300});
    const auto before = std::chrono::steady_clock::now();
    window.reset();
    check(std::chrono::steady_clock::now() - before < std::chrono::seconds{10});
}};

const Scenario aCancelledCallKeepsTheJournalRight{"A cancelled call leaves one entry in the journal, and the next calls their own", {"app", "bridge", "mcp"}, [] {
    const auto firmware = blink();
    Directory  directory;
    std::filesystem::create_directories(directory.path / "firmware");
    std::filesystem::copy_file(firmware, directory.path / "firmware" / "blink.hex");
    Window window{directory.path};
    window.simulation.setSpeed(0.1);
    auto agent = window.connect();
    auto other = window.connect();
    data(call(other, "load_firmware", {{"path", "firmware/blink.hex"}}));
    const Json measure{{"pin", "D13"}, {"quantity", "frequency"}, {"window", 10}};
    // The cancellation comes from another connection of the same session while the call is awaited.
    const auto          request = agent.nextRequest();
    std::optional<Json> cancelled;
    std::atomic_bool    answered{false};
    std::jthread        waiting{[&] {
        cancelled = call(agent, "measure", measure);
        answered  = true;
    }};
    // A cancellation of a request not received yet is ignored: said again until the call is answered.
    for (int tries = 0; tries < 100 && !answered; ++tries) {
        std::this_thread::sleep_for(std::chrono::milliseconds{100});
        agent.notify("notifications/cancelled", {{"requestId", request}});
    }
    waiting.join();
    require(cancelled.has_value());
    checkEqual(cancelled->at("_meta").at("webfront/error").at("code"), "webfront.cancelled");
    (void)window.entries(2);
    checkEqual(call(agent, "measure", {{"pin", "D99"}, {"quantity", "frequency"}}).at("isError"), true);
    const auto journal = window.entries(3);
    requireEqual(journal.size(), 3);
    checkEqual(journal[1].tool, "measure");
    checkEqual(journal[1].arguments, measure);
    check(!journal[1].ok);
    checkEqual(journal[2].arguments, Json{{"pin", "D99"}, {"quantity", "frequency"}});
    check(journal[2].summary.contains("has no pin"));
}};
