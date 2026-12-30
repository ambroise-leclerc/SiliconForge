// The MCP of the agent (ADR 0011, #240): a real application serves the tools of the window on the MCP of WebFront, on its
// own port and token, to a client over HTTP.

#include "../../apps/siliconforge/McpClient.hpp"
#include "../../apps/siliconforge/Bridge.hpp"
#include "../../apps/siliconforge/HostOf.hpp"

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
#include <map>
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
          bridge{host, simulation, "", "atmega328p", circuit::builtinDescription("arduino-demo"), "arduino-demo", project},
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
    app::HostOf<webfront::WebFront> host{web};  // As the application makes its bridge (main.cpp)
    app::Bridge                    bridge;
    std::mutex                     mutex;
    std::condition_variable        added;
    std::vector<app::mcp::Activity> journal;
    std::jthread                   server;
};

/// The result of tools/call.
Json call(app::mcpclient::Session& session, const std::string& name, Json arguments = Json::object()) {
    auto result = session.request("tools/call", {{"name", name}, {"arguments", std::move(arguments)}});
    if (!result)
        fail(result.error());
    return std::move(*result);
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

const Scenario theMcpListsTheToolsOfTheWindow{"The MCP lists the tools of the window with their schemas, and says which only read", {"app", "bridge", "mcp"}, [] {
    Directory directory;
    Window    window{directory.path};
    auto      session = window.connect();
    const auto listed = session.request("tools/list");
    require(listed.has_value());
    const auto& tools = listed->at("tools");
    const auto& made  = window.bridge.agentTools();
    requireEqual(tools.size(), made.size());
    std::vector<std::string> reading;
    for (std::size_t index = 0; index < made.size(); ++index) {
        checkEqual(tools[index].at("name"), made[index].name);
        checkEqual(tools[index].at("description"), made[index].description);
        checkEqual(tools[index].at("inputSchema"), made[index].inputSchema);
        if (tools[index].at("annotations").at("readOnlyHint").get<bool>())
            reading.push_back(made[index].name);
    }
    // bench_run reads, and loads when it may: it is not announced as read-only.
    checkEqual(reading, std::vector<std::string>{"status", "serial_read", "read_pins", "measure", "circuit_get", "catalog_search",
                                                 "circuit_find_place", "bench_list", "bench_open"});
}};

const Scenario aFirmwareLoadedByTheToolRuns{"load_firmware shows the firmware it loaded, and errors are results the agent reads", {"app", "bridge", "mcp"}, [] {
    const auto firmware = blink();
    Directory  directory;
    std::filesystem::create_directories(directory.path / "firmware");
    std::filesystem::copy_file(firmware, directory.path / "firmware" / "blink.hex");
    Window window{directory.path};
    auto   session = window.connect();
    const auto loaded = data(call(session, "load_firmware", {{"path", "firmware/blink.hex"}, {"run", false}}));
    checkEqual(loaded.at("firmware"), "blink.hex");
    checkEqual(loaded.at("running"), false);
    const auto outside = call(session, "load_firmware", {{"path", "../outside.hex"}});
    checkEqual(outside.at("isError"), true);
    check(outside.at("content")[0].at("text").get<std::string>().size() > 0);
    // The code of a refusal of the window goes with its message.
    const auto unknown = call(session, "set_component", {{"component", "nothing"}, {"state", "pressed"}, {"value", 1}});
    checkEqual(unknown.at("_meta").at("webfront/error").at("code"), "siliconforge.unknownComponent");
    // The tools of a design (#386) answer through the MCP too. This window shows a microcontroller, which takes none,
    // and its project has no manifest: both are refused, with what to correct.
    for (const char* file : {"blink.json", "tang-nano-4k.cst"})
        std::filesystem::copy_file(std::filesystem::path{SILICONFORGE_SOURCE_DIR} / "designs" / "blink" / file, directory.path / file);
    checkEqual(data(call(session, "status")).at("environment"), "mcu");
    const auto design = call(session, "load_design", {{"design", "blink.json"}, {"constraints", "tang-nano-4k.cst"}});
    checkEqual(design.at("isError"), true);
    checkEqual(design.at("_meta").at("webfront/error").at("code"), "siliconforge.notAnFpga");
    const auto built = call(session, "build");
    checkEqual(built.at("isError"), true);
    check(built.at("content")[0].at("text").get<std::string>().contains("no manifest"));  // What to correct, in words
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
    for (const auto& tool : window.bridge.agentTools())
        if (tool.changesEmulation)
            checkEqual(call(session, tool.name).at("_meta").at("webfront/error").at("code"), "webfront.denied");
    window.bridge.letAgentDrive(true);
    checkEqual(call(session, "reset").at("isError"), false);
    checkEqual(call(session, "set_voltage", {{"pin", "D99"}, {"volts", 1}}).at("isError"), true);
    const auto writing = static_cast<std::size_t>(std::ranges::count_if(window.bridge.agentTools(), &app::mcp::Tool::changesEmulation));
    auto       journal = window.entries(4 + writing);
    requireEqual(journal.size(), 4 + writing);
    journal.erase(journal.begin() + 2, journal.begin() + 2 + static_cast<std::ptrdiff_t>(writing));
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

const Scenario benchRunLoadsTheDesignOfAnFpga{"bench_run of the MCP of the application loads the design of the scenario of an FPGA", {"app", "bridge", "mcp", "fpga"}, [] {
    const std::filesystem::path source{SILICONFORGE_SOURCE_DIR};
    Directory                   directory;
    for (const auto* name : {"designs/blink", "scenarios", "circuits"})
        std::filesystem::create_directories(directory.path / name);
    for (const auto* file : {"circuits/fpga-blink.json", "designs/blink/blink.json", "designs/blink/tang-nano-4k.cst", "scenarios/fpga-blink.json"})
        std::filesystem::copy_file(source / file, directory.path / file);
    Window window{directory.path};
    auto   session = window.connect();
    const auto answer = data(call(session, "bench_run", {{"scenario", "fpga-blink.json"}, {"load", true}}));
    checkEqual(answer.at("verdict"), "pass");
    // What was loaded is named: the two files of the design, and no firmware.
    require(answer.contains("loaded"));
    checkEqual(answer.at("loaded").at("circuit"), "circuits/fpga-blink.json");
    checkEqual(answer.at("loaded").at("design"), Json{{"netlist", "designs/blink/blink.json"}, {"constraints", "designs/blink/tang-nano-4k.cst"}});
    check(!answer.at("loaded").contains("firmware"));
    // The window shows what the bench ran: the FPGA in its circuit, configured with the design.
    checkEqual(data(call(session, "circuit_get")).at("name"), "FPGA blink");
    const auto status = data(call(session, "status"));
    checkEqual(status.at("mcu"), "GW1NSR-4C");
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

const Scenario aTokenOfTheClientsIsAtLeast32VisibleCharacters{"A token of the clients is 32 to 1024 visible characters", {"app", "mcp"}, [] {
    check(app::applicationmcp::usableToken(std::string(32, 'x')));
    check(app::applicationmcp::usableToken(std::string(1024, 'x')));
    for (const auto& refused : {std::string(31, 'x'), std::string(1025, 'x'), std::string(31, 'x') + " ", std::string(32, 'x') + "\xc3\xa9"})
        check(!app::applicationmcp::usableToken(refused));
}};

const Scenario aClientThatNamesItselfHasJoined{"A client that names itself and opens a session with the token has joined the window", {"app", "bridge", "mcp", "terminal"}, [] {
    Directory directory;
    Window    window{directory.path};
    require(window.bridge.applicationMcp() != nullptr);
    const auto environment = window.bridge.applicationMcp()->clientEnvironment();
    const auto url         = app::localhttp::parse(environment.at("WEBFRONT_MCP_URL"));
    require(url.has_value());
    for (const auto* client : {"opencode", "someone else"}) {
        const auto session = app::mcpclient::Session::open(*url, environment.at("WEBFRONT_MCP_TOKEN"),
                                                           std::format("X-SiliconForge-Client: {}\r\n", client));
        require(session.has_value());
    }
    auto unnamed = window.connect();
    for (int tries = 0; tries < 100 && window.bridge.joinedClients().empty(); ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds{20});
    checkEqual(window.bridge.joinedClients(), std::map<std::string, unsigned>{{"opencode", 1}});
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
