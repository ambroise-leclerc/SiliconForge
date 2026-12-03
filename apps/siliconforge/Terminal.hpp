#pragma once

#include <nlohmann/json.hpp>

#include <webfront/PtyPage.hpp>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <memory>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <stdlib.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

/// The agent terminal of the window (ADR 0009, #55): the client the user installed runs in a native pseudoterminal
/// (WebFront's PTY, ConPTY on Windows) in the project directory, and keeps its own sign-in. The page never gives a
/// command line: it opens one of the programs named here, one session each.
namespace siliconforge::app::terminal {

/// A program the terminal can run. `program` is searched in PATH.
struct Client {
    std::string_view id;
    std::string_view title;
    std::string_view program;
};

inline constexpr Client clients[] = {
    {"claude", "Claude Code", "claude"},
    {"codex", "Codex", "codex"},
    {"opencode", "OpenCode", "opencode"},
    {"vibe", "Mistral Vibe", "vibe"},
};

/// The MCP server of the window (Mcp.hpp, ADR 0011), as the clients are told of it when they start.
struct AgentServer {
    std::string url;    ///< http://127.0.0.1:<port>/mcp/
    std::string token;  ///< Presented as `Authorization: Bearer <token>`.
    std::string project;  ///< The project directory of the window: `siliconforge bench run` hands it the runs of its scenarios.
};

/// What a session is started with to reach the MCP server: arguments after the program, and variables.
struct Launch {
    std::vector<std::string>           arguments;
    std::map<std::string, std::string> environment;
};

/// The option that keeps a client away from a server it would share with the other terminals of the machine, or nothing
/// for a client that has none. Such a server was started elsewhere: it has neither the MCP server of this window nor its
/// variables, and the agent then does not know the window exists (#169). OpenCode 2 joins its background service
/// (`opencode serve --service`) and Codex its app-server daemon. Only this process is told to do without: the service of
/// the person is neither stopped nor reconfigured.
[[nodiscard]] inline std::string_view privateServerOption(std::string_view id) {
    if (id == "opencode")
        return "--standalone";
    if (id == "codex")
        return "--no-daemon";
    return {};
}

/// Whether the `--help` text of a client names `option`, as a whole word: a version that does not know an option
/// refuses to start with it.
[[nodiscard]] inline bool helpNames(std::string_view help, std::string_view option) {
    const auto partOfOption = [](char c) { return c == '-' || c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    if (option.empty())
        return false;
    for (auto at = help.find(option); at != std::string_view::npos; at = help.find(option, at + 1)) {
        const auto end = at + option.size();
        if ((at == 0 || !partOfOption(help[at - 1])) && (end == help.size() || !partOfOption(help[end])))
            return true;
    }
    return false;
}

/// Every session gets `SILICONFORGE_MCP_URL`, `SILICONFORGE_MCP_TOKEN` and `SILICONFORGE_PROJECT`; the clients that take a server when they start
/// get it in their own terms, the token through the environment (readable by its owner only, where the arguments of a
/// process are readable by every user of the machine). Mistral Vibe reads its servers from its configuration file only.
/// The header by which a client names itself to the MCP server, so that the window knows which of them joined it.
inline constexpr std::string_view clientHeader = "X-SiliconForge-Client";

/// Whether a client is told of the server when it starts: its not joining can then be reported to the person. Mistral
/// Vibe reads its servers from its configuration file only.
[[nodiscard]] inline bool reportsJoining(std::string_view id) {
    return id == "claude" || id == "codex" || id == "opencode";
}

/// `help` is the `--help` text of the installed client: its private server option is passed when it names it.
[[nodiscard]] inline Launch launchWith(std::string_view id, const AgentServer& server, std::string_view help = {}) {
    Launch launch;
    launch.environment = {{"SILICONFORGE_MCP_URL", server.url}, {"SILICONFORGE_MCP_TOKEN", server.token}};
    if (!server.project.empty())
        launch.environment["SILICONFORGE_PROJECT"] = server.project;
    const auto quoted  = nlohmann::json(server.url).dump();
    if (const auto option = privateServerOption(id); helpNames(help, option))
        launch.arguments.emplace_back(option);
    if (id == "claude")
        launch.arguments = {"--mcp-config", R"({"mcpServers":{"siliconforge":{"type":"http","url":)" + quoted +
                                                R"(,"headers":{"Authorization":"Bearer ${SILICONFORGE_MCP_TOKEN}","X-SiliconForge-Client":"claude"}}}})"};
    else if (id == "codex")
        launch.arguments.insert(launch.arguments.end(), {"-c", "mcp_servers.siliconforge.url=" + quoted, "-c",
                                                         R"(mcp_servers.siliconforge.bearer_token_env_var="SILICONFORGE_MCP_TOKEN")",
                                                         "-c", R"(mcp_servers.siliconforge.http_headers={"X-SiliconForge-Client"="codex"})"});
    else if (id == "opencode")
        launch.environment["OPENCODE_CONFIG_CONTENT"] = R"({"mcp":{"siliconforge":{"type":"remote","url":)" + quoted +
                                                        R"(,"headers":{"Authorization":"Bearer {env:SILICONFORGE_MCP_TOKEN}","X-SiliconForge-Client":"opencode"}}}})";
    return launch;
}

/// Name of the callbacks of a client's session (`<name>.open`, `.read`...), the `name` of the page adapter.
[[nodiscard]] inline std::string callbackName(std::string_view id) {
    return "sf.terminal." + std::string{id};
}

/// The environment of this process: the client needs its HOME, its configuration and its PATH to keep its sign-in.
[[nodiscard]] inline std::map<std::string, std::string> currentEnvironment() {
    std::map<std::string, std::string> variables;
#if defined(_WIN32)
    for (char** entry = _environ; entry && *entry; ++entry)
#else
    for (char** entry = environ; entry && *entry; ++entry)
#endif
    {
        const std::string_view text{*entry};
        const auto             equals = text.find('=', 1);  // A leading '=' names a Windows per-drive variable.
        if (equals != std::string_view::npos)
            variables.emplace(std::string{text.substr(0, equals)}, std::string{text.substr(equals + 1)});
    }
    return variables;
}

/// What the environment of the application says about the terminal or the agent it was started from, and that must not
/// reach a client of its own: the client would join that session. Started from the terminal of VSCodium, the
/// application carried the port of the IDE of the outer Claude Code (`CLAUDE_CODE_SSE_PORT`) and its session; the
/// embedded client connected to the same IDE and took it from the first one ("switched to another Claude Code session").
/// The settings of the user (provider, token, model, proxy) are kept.
[[nodiscard]] inline bool belongsToHostSession(std::string_view name) {
    constexpr std::string_view exact[] = {
        "CLAUDECODE", "CLAUDE_PID", "ENABLE_IDE_INTEGRATION", "CLAUDE_CODE_SSE_PORT", "CLAUDE_CODE_ENTRYPOINT", "CLAUDE_CODE_EXECPATH",
        "CLAUDE_CODE_SESSION_ID", "CLAUDE_CODE_CHILD_SESSION", "CLAUDE_CODE_SESSION_ATTENDED", "CLAUDE_CODE_BRIDGE_SESSION_ID",
        "CLAUDE_CODE_MESSAGING_SOCKET", "CLAUDE_CODE_MESSAGING_TOKEN",
        // OpenCode joins the editor named by CLAUDE_CODE_SSE_PORT or OPENCODE_EDITOR_SSE_PORT, and detects Zed by ZED_TERM
        // or TERM_PROGRAM; it marks its own process and the ones it starts with OPENCODE and OPENCODE_PID. Vibe marks the
        // shells it starts with VIBE_SESSION.
        "OPENCODE", "OPENCODE_PID", "OPENCODE_CLIENT", "OPENCODE_EDITOR_SSE_PORT", "ZED_TERM", "VIBE_SESSION",
        "TERM_PROGRAM", "TERM_PROGRAM_VERSION", "TERMINAL_EMULATOR",
        // The window of whose terminal the application was started: each client acts on its own window (#169). The token
        // stays, as the person may have chosen it; a session told of a server gets the token of its window anyway.
        "SILICONFORGE_MCP_URL", "SILICONFORGE_PROJECT",
    };
    for (const auto candidate : exact)
        if (name == candidate)
            return true;
    return name.starts_with("VSCODE_") || name.starts_with("CURSOR_TRACE") || name.starts_with("JETBRAINS_");
}

/// The environment a client starts with: that of the application, without the session of the terminal or the agent
/// that started it. A `GIT_ASKPASS` that the IDE provided goes with it, since its channel (`VSCODE_GIT_IPC_HANDLE`) goes.
[[nodiscard]] inline std::map<std::string, std::string> clientEnvironment(std::map<std::string, std::string> variables) {
    const bool ideAskpass = variables.contains("VSCODE_GIT_ASKPASS_MAIN") || variables.contains("VSCODE_GIT_IPC_HANDLE");
    std::erase_if(variables, [&](const auto& entry) { return belongsToHostSession(entry.first) || (ideAskpass && entry.first == "GIT_ASKPASS"); });
    // The UI tests give the browser a throwaway XDG profile under build/; a client that inherited it installed itself
    // there and repointed ~/.local/bin/claude into build/. WebFront's test helpers mark such a run with
    // WEBFRONT_TEST_XDG_CAPTURED and keep the real roots in WEBFRONT_TEST_REAL_XDG_<KIND>_HOME, absent when they were
    // unset (WebFront#664): the client gets them back, or the defaults under HOME.
    if (variables.contains("WEBFRONT_TEST_XDG_CAPTURED")) {
        for (const std::string kind : {"DATA", "CACHE"}) {
            const auto name = "XDG_" + kind + "_HOME";
            if (const auto real = variables.find("WEBFRONT_TEST_REAL_" + name); real != variables.end())
                variables[name] = real->second;
            else
                variables.erase(name);
        }
    }
    return variables;
}

/// The executable `program` names in `path`, or nothing.
[[nodiscard]] inline std::optional<std::filesystem::path> find(std::string_view program, const std::string& path) {
#if defined(_WIN32)
    constexpr char separator = ';';
    constexpr std::string_view extensions[] = {".exe", ".cmd", ".bat"};
#else
    constexpr char separator = ':';
    constexpr std::string_view extensions[] = {""};
#endif
    std::string_view rest{path};
    while (!rest.empty()) {
        const auto cut       = rest.find(separator);
        const auto directory = rest.substr(0, cut);
        rest                 = cut == std::string_view::npos ? std::string_view{} : rest.substr(cut + 1);
        if (directory.empty())
            continue;
        for (const auto extension : extensions) {
            const auto      candidate = std::filesystem::path{std::string{directory}} / (std::string{program} + std::string{extension});
            std::error_code error;
            if (std::filesystem::is_regular_file(candidate, error)
#if !defined(_WIN32)
                && ::access(candidate.c_str(), X_OK) == 0
#endif
            )
                return candidate;
        }
    }
    return std::nullopt;
}

/// What `program --help` prints (both streams), or nothing when it cannot be run or has not ended after `timeout`.
[[nodiscard]] inline std::string helpText(const std::filesystem::path& program, const std::map<std::string, std::string>& environment,
                                          std::chrono::milliseconds timeout = std::chrono::seconds{5}) {
    constexpr std::size_t limit = 1u << 16;
#if defined(_WIN32)
    // cmd.exe runs the .cmd of an npm install as well as an .exe. It has no timeout: a client that hangs is left behind
    // on a thread of its own. The environment is that of the application.
    (void)environment;
    auto       promise = std::make_shared<std::promise<std::string>>();
    auto       result  = promise->get_future();
    const auto command = L"\"\"" + program.wstring() + L"\" --help <NUL 2>&1\"";
    std::thread{[promise, command] {
        std::string text;
        if (auto* pipe = ::_wpopen(command.c_str(), L"r")) {
            std::array<char, 4096> buffer{};
            while (const auto count = std::fread(buffer.data(), 1, buffer.size(), pipe))
                if (text.size() < limit)
                    text.append(buffer.data(), count);
            ::_pclose(pipe);
        }
        promise->set_value(std::move(text));
    }}.detach();
    return result.wait_for(timeout) == std::future_status::ready ? result.get() : std::string{};
#else
    int pipes[2];
    if (::pipe(pipes) != 0)
        return {};
    ::fcntl(pipes[0], F_SETFD, FD_CLOEXEC);  // Another probe running meanwhile must not keep this pipe open.
    ::fcntl(pipes[1], F_SETFD, FD_CLOEXEC);

    std::vector<std::string> variables;
    for (const auto& [name, value] : environment)
        variables.push_back(name + "=" + value);
    std::vector<char*> envp;
    for (auto& variable : variables)
        envp.push_back(variable.data());
    envp.push_back(nullptr);
    std::string name = program.string(), help = "--help";
    char*       argv[] = {name.data(), help.data(), nullptr};

    posix_spawn_file_actions_t actions;
    ::posix_spawn_file_actions_init(&actions);
    ::posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    ::posix_spawn_file_actions_adddup2(&actions, pipes[1], 1);
    ::posix_spawn_file_actions_adddup2(&actions, pipes[1], 2);
    posix_spawnattr_t attributes;
    ::posix_spawnattr_init(&attributes);
    ::posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);  // A group of its own, killed as a whole.
    pid_t      child   = 0;
    const auto spawned = ::posix_spawn(&child, name.c_str(), &actions, &attributes, argv, envp.data());
    ::posix_spawnattr_destroy(&attributes);
    ::posix_spawn_file_actions_destroy(&actions);
    ::close(pipes[1]);
    std::string text;
    bool        ended = false;
    if (spawned == 0) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        for (;;) {
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
            pollfd     waited{.fd = pipes[0], .events = POLLIN, .revents = 0};
            if (left <= 0 || ::poll(&waited, 1, static_cast<int>(left)) <= 0)
                break;
            std::array<char, 4096> buffer{};
            const auto             count = ::read(pipes[0], buffer.data(), buffer.size());
            if (count <= 0) {
                ended = count == 0;
                break;
            }
            if (text.size() < limit)
                text.append(buffer.data(), static_cast<std::size_t>(count));
        }
        if (!ended)
            ::kill(-child, SIGKILL);
        int status = 0;
        ::waitpid(child, &status, 0);
    }
    ::close(pipes[0]);
    return ended ? text : std::string{};
#endif
}

/// The shell of the user, for the commands of the bench (`siliconforge bench`) and for what no client does.
[[nodiscard]] inline std::string shellProgram(const std::map<std::string, std::string>& environment) {
#if defined(_WIN32)
    const auto found = environment.find("COMSPEC");
    return found != environment.end() ? found->second : "cmd.exe";
#else
    const auto found = environment.find("SHELL");
    return found != environment.end() && !found->second.empty() ? found->second : "/bin/sh";
#endif
}

/// Registers the session of each client installed on this machine and of the shell, in `directory`, and describes them
/// for the page: `{enabled, clients: [{id, title, available, reportsJoining}]}`. Without PTY pages (the application listens
/// elsewhere than on the loopback interface, or is a test double) nothing is registered and `enabled` is false.
/// With `server`, each session is told of the MCP server of the window (launchWith).
template <typename App>
nlohmann::json registerClients(App& app, const std::filesystem::path& directory, const std::optional<AgentServer>& server = std::nullopt) {
    auto list = nlohmann::json::array();
    if constexpr (requires { app.allowsPtyPages(); }) {
        if (!app.allowsPtyPages())
            return {{"enabled", false}, {"clients", list}};
        const auto environment = clientEnvironment(currentEnvironment());
        const auto path        = environment.contains("PATH") ? environment.at("PATH") : std::string{};
        // The clients that may join a shared server say in their help whether they can do without it; asked side by side,
        // as each takes a moment to start.
        std::map<std::string_view, std::future<std::string>> helps;
        if (server)
            for (const auto& client : clients)
                if (const auto program = find(client.program, path); program && !privateServerOption(client.id).empty())
                    helps.emplace(client.id, std::async(std::launch::async, [program = *program, &environment] { return helpText(program, environment); }));
        const auto add         = [&](std::string_view id, std::string_view title, std::string argv0, bool available) {
            list.push_back({{"id", id}, {"title", title}, {"available", available}, {"reportsJoining", server.has_value() && reportsJoining(id)}});
            if (!available)
                return;
            std::vector<std::string> argv{std::move(argv0)};
            auto                     variables = environment;
            if (server) {
                const auto probed = helps.find(id);
                auto       launch = launchWith(id, *server, probed != helps.end() ? probed->second.get() : std::string{});
                argv.insert(argv.end(), launch.arguments.begin(), launch.arguments.end());
                for (auto& [name, value] : launch.environment)
                    variables[name] = std::move(value);
            }
            webfront::registerPtyPage(app, {.argv = std::move(argv), .directory = directory, .environment = std::move(variables), .size = {}}, callbackName(id));
        };
        for (const auto& client : clients) {
            auto program = find(client.program, path);
            add(client.id, client.title, program ? program->string() : std::string{}, program.has_value());
        }
        add("shell", "Shell", shellProgram(environment), true);
        return {{"enabled", true}, {"clients", std::move(list)}};
    } else {
        return {{"enabled", false}, {"clients", list}};
    }
}

}  // namespace siliconforge::app::terminal
