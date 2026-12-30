#pragma once

#include "AgentTools.hpp"

#include <webfront/WebFront.hpp>
#include <webfront/mcp/Application.hpp>

#include <thread>
#include <stdexcept>
#include <nlohmann/json.hpp>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// The tools of the window on the MCP of the application (`webfront::mcp::serve`, WebFront's ADR-030, #240): Streamable
/// HTTP on a loopback port of its own, the revision 2025-11-25 of the protocol, a bearer token.
namespace siliconforge::app::applicationmcp {

struct Settings {
    std::uint16_t              port{0};  ///< 0: a free port. A port given is never replaced.
    std::optional<std::string> token;    ///< What the clients present (usableToken); a drawn one without it.
    std::string                instructions;
    bool                       writesAllowed{true};
    /// A header by which a client names itself; `joined` is told its value when the client opens a session.
    std::string                             clientHeader;
    std::function<void(const std::string&)> joined;
};

/// What a call may take before it is answered that it timed out: a measure waits up to a minute for the emulation, a
/// scenario runs as long as it is written to.
inline constexpr std::chrono::milliseconds callTimeout = std::chrono::minutes{10};
/// The evidence of a run holds its report and its whole trace.
inline constexpr std::size_t resultLimit = std::size_t{32} << 20;

/// Whether WebFront takes `token` (Options::token): 32 to 1024 visible ASCII characters, without spaces.
[[nodiscard]] inline bool usableToken(std::string_view token) {
    return token.size() >= 32 && token.size() <= 1024 && std::ranges::all_of(token, [](unsigned char c) { return c >= 0x21 && c <= 0x7e; });
}

/// What lets the window close while calls are in flight: once closed, no tool starts and nothing of the window is
/// touched, and close() returns when the work running on the workers has ended.
class Gate {
public:
    /// Whether work may start on a worker; leave() ends it.
    [[nodiscard]] bool enter() {
        std::scoped_lock lock{mutex};
        if (closed)
            return false;
        ++running;
        return true;
    }
    void leave() {
        std::scoped_lock lock{mutex};
        if (--running == 0)
            ended.notify_all();
    }
    [[nodiscard]] bool isClosed() {
        std::scoped_lock lock{mutex};
        return closed;
    }
    /// Close the service first: it asks the running calls to stop.
    void close() {
        std::unique_lock lock{mutex};
        closed = true;
        ended.wait(lock, [this] { return running == 0; });
    }

private:
    std::mutex              mutex;
    std::condition_variable ended;
    unsigned                running{0};
    bool                    closed{false};
};

/// The journal of the agent: one entry per call, pushed when WebFront reports the call (Options::onCall). The report
/// does not hold the result, so the tool leaves its entry here until then.
class Journal {
public:
    Journal(std::shared_ptr<Gate> window, std::function<void(const mcp::Activity&)> push) : gate(std::move(window)), sink(std::move(push)) {}

    void ran(std::size_t session, mcp::Activity activity) {
        std::scoped_lock lock{mutex};
        pending[{session, activity.tool}].push_back(std::move(activity));
    }

    void reported(const webfront::mcp::CallReport& report) {
        std::optional<mcp::Activity> activity;
        {
            std::scoped_lock lock{mutex};
            if (const auto found = pending.find({report.session, report.tool}); found != pending.end()) {
                activity = std::move(found->second.front());
                found->second.pop_front();
                if (found->second.empty())
                    pending.erase(found);
            }
        }
        if (!activity) {
            if (report.succeeded)
                return;
            // The call never reached the tool: the person keeps the controls, or WebFront refused or ended it.
            auto arguments = nlohmann::json::parse(report.arguments, nullptr, false);
            activity       = mcp::Activity{.tool = report.tool,
                                           .arguments = arguments.is_object() ? std::move(arguments) : nlohmann::json::object(),
                                           .ok = false,
                                           .summary = report.code == webfront::bridge_code::denied
                                                          ? std::string{mcp::controlsKept}
                                                          : std::format("The call was not run ({})", report.code),
                                           .result = nullptr};
        } else if (activity->ok && !report.succeeded) {  // It ran, but the client was answered an error.
            activity->ok      = false;
            activity->summary = std::format("The call ran, but the client was answered {}", report.code);
        }
        if (!gate->isClosed())
            sink(*activity);
    }

private:
    std::shared_ptr<Gate>                                                      gate;
    std::function<void(const mcp::Activity&)>                                  sink;
    std::mutex                                                                 mutex;
    std::map<std::pair<std::size_t, std::string>, std::deque<mcp::Activity>> pending;
};

/// Runs `operation` for one call and gives its result, or its error, to the client and to the journal.
template <typename Operation>
webfront::mcp::JsonResult perform(Journal& journal, const webfront::mcp::Call& call, const nlohmann::json& arguments, Operation&& operation) {
    try {
        const nlohmann::json value = operation();
        webfront::mcp::JsonResult result{
            .structured = value.is_object() ? value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) : std::string{},
            .text       = mcp::resultText(value)};
        journal.ran(call.session, mcp::answered(call.tool, arguments, value));
        return result;
    } catch (const std::exception& error) {
        journal.ran(call.session, {.tool = call.tool, .arguments = arguments, .ok = false, .summary = mcp::shorten(error.what()), .result = nullptr});
        if (dynamic_cast<const webfront::BridgeError*>(&error))
            throw;  // Its code goes to the client with its message.
        throw mcp::ToolError{error.what()};
    }
}

/// Whether `App` has an MCP the tools of the window are served on: WebFront's application when it allows PTY pages, and
/// what stands for one (Host.hpp), which answers for its application.
template <typename App>
concept Served = requires(App& app) { app.allowsPtyPages(); } && (requires(App& app) { app.mcpCatalog(); } || requires(App& app) { app.serveMcp; });

/// `app.shutdown()` while a tool may still be waiting on a worker. WebFront then finds its server context without work and
/// a task still suspended, and says so: it keeps the join, to be asked again once the work, which its stop request ends,
/// is back (WebFront, docs/ASYNC_EXECUTION.md). An application that does not come back within callTimeout is reported.
template <typename App>
void shutdown(App& app) {
    const auto deadline = std::chrono::steady_clock::now() + applicationmcp::callTimeout;  // A scenario the page runs cannot be stopped.
    for (;;) {
        try {
            app.shutdown();
            return;
        } catch (const std::logic_error&) {
            if (std::chrono::steady_clock::now() > deadline)
                throw;
            std::this_thread::sleep_for(std::chrono::milliseconds{5});
        }
    }
}

/// Declares `tools` on the MCP of `app` and serves it. The tools that wait run on `workers`, those of the bench on `bench`; `push` is told of each call
/// on the server context. Call it before `app` serves, once. What the tools and `push` capture must live until the
/// service is closed and `gate` is.
template <typename App, typename Scheduler>
[[nodiscard]] std::unique_ptr<webfront::mcp::Service> serve(App& app, std::vector<mcp::Tool> tools, Scheduler workers, Scheduler bench,
                                                            Settings settings, std::shared_ptr<Gate> gate, std::function<void(const mcp::Activity&)> push) {
    using webfront::mcp::Call;
    using webfront::mcp::JsonResult;
    namespace ex = webfront::networking::ex;
    auto journal = std::make_shared<Journal>(gate, std::move(push));
    for (auto& declared : tools) {
        const auto tool = std::make_shared<const mcp::Tool>(std::move(declared));
        const webfront::mcp::expose exposed{.model               = true,
                                            .readOnly            = !tool->changesEmulation && !tool->finish,
                                            .description         = tool->description,
                                            .writesConditionally = static_cast<bool>(tool->finish)};
        webfront::mcp::JsonSchema schema{.input = tool->inputSchema.dump()};
        if (!tool->wait) {
            app.mcpTool(
                tool->name,
                [tool, journal](const Call& call, const std::string& text) {
                    const auto arguments = nlohmann::json::parse(text);
                    return perform(*journal, call, arguments, [&] {
                        auto value = tool->call(arguments);
                        return tool->finish ? tool->finish(arguments, std::move(value), call.writesAllowed()) : value;
                    });
                },
                exposed, std::move(schema));
            continue;
        }
        app.mcpTool(
            tool->name,
            [tool, journal, worker = tool->onBench ? bench : workers, gate](Call call, std::string text) -> webfront::ResultTask<JsonResult> {
                const auto arguments = nlohmann::json::parse(text);
                const auto token     = co_await ex::read_env(ex::get_stop_token);
                std::optional<nlohmann::json> value;
                std::string                   failure;
                co_await ex::starts_on(worker, ex::just() | ex::then([&] {
                    if (!gate->enter()) {
                        failure = "The window is closing";
                        return;
                    }
                    struct Leave {
                        Gate& gate;
                        ~Leave() { gate.leave(); }  // Whatever the tool throws: the closing window waits for it.
                    } const leave{*gate};
                    try {
                        value = tool->wait(arguments, [token] { return token.stop_requested(); });
                    } catch (const std::exception& error) {
                        failure = error.what();
                    }
                }));
                // Back on the server context: the switch of the person cannot move between its reading and the change.
                co_return perform(*journal, call, arguments, [&] {
                    if (!value)
                        throw mcp::ToolError{failure};
                    if (gate->isClosed())
                        throw mcp::ToolError{"The window is closing"};
                    if (token.stop_requested())  // Given up since the work ended: nothing more is changed.
                        throw mcp::ToolError{"The call was abandoned"};
                    return tool->finish ? tool->finish(arguments, std::move(*value), call.writesAllowed()) : std::move(*value);
                });
            },
            exposed, std::move(schema));
    }
    std::function<void(const webfront::mcp::SessionReport&)> onSession;
    if (settings.joined)
        onSession = [joined = std::move(settings.joined), header = settings.clientHeader](const webfront::mcp::SessionReport& session) {
            if (const auto found = session.headers.find(header); found != session.headers.end())
                joined(found->second);
        };
    std::vector<std::string> sessionHeaders;
    if (!settings.clientHeader.empty())
        sessionHeaders.push_back(std::move(settings.clientHeader));
    return webfront::mcp::serve(app, {.name            = "siliconforge",
                                      .version         = "1",
                                      .instructions    = std::move(settings.instructions),
                                      .port            = settings.port,
                                      .onCall          = [journal](const webfront::mcp::CallReport& report) { journal->reported(report); },
                                      .reportArguments = true,
                                      .callTimeout     = callTimeout,
                                      .writesAllowed   = settings.writesAllowed,
                                      .resultLimit     = resultLimit,
                                      .onSession       = std::move(onSession),
                                      .sessionHeaders  = std::move(sessionHeaders),
                                      .token           = std::move(settings.token)});
}

}  // namespace siliconforge::app::applicationmcp
