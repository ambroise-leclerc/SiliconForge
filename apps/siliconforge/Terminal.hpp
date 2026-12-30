#pragma once

#include "Confinement.hpp"

#include <nlohmann/json.hpp>

#include <webfront/PtyPage.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <stdlib.h>
#include <windows.h>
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

/// The MCP of the window (ApplicationMcp.hpp, ADR 0011), as the clients are told of it when they start.
struct AgentServer {
    std::string url;    ///< http://127.0.0.1:<port>/mcp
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

/// The header by which a client names itself to the MCP server, so that the window knows which of them joined it.
inline constexpr std::string_view clientHeader = "X-SiliconForge-Client";

/// Whether a client is told of the server when it starts, so that the person can be told when it does not join it.
[[nodiscard]] inline bool reportsJoining(std::string_view id) {
    return id == "claude" || id == "codex" || id == "opencode" || id == "vibe";
}

/// Every session gets `SILICONFORGE_MCP_URL`, `SILICONFORGE_MCP_TOKEN` and `SILICONFORGE_PROJECT`; the clients that take a server when they start
/// get it in their own terms, the token through the environment (readable by its owner only, where the arguments of a
/// process are readable by every user of the machine). Mistral Vibe reads `VIBE_MCP_SERVERS` as JSON (its environment layer), which spares
/// its configuration file; without the server it does not know the window exists and writes Arduino sketches (#223).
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
    else if (id == "vibe") {
        // Vibe shows the model the `prompt` of a server as the description of its tools, and not the instructions of the server.
        nlohmann::json entry{{"name", "siliconforge"}, {"transport", "streamable-http"}, {"url", server.url}, {"api_key_env", "SILICONFORGE_MCP_TOKEN"},
                             {"api_key_format", "Bearer {token}"}, {"headers", {{std::string{clientHeader}, "vibe"}}},
                             {"prompt", "These tools drive the emulated microcontroller of the window the person is watching. For ANY request about a microcontroller, "
                                        "pin, LED, button, circuit or firmware (\"blink an LED on D8\"), use them, starting with status (it returns howTo): "
                                        "never answer with an Arduino sketch, and never ask the person to upload anything."}};
        launch.environment["VIBE_MCP_SERVERS"] = nlohmann::json::array({entry}).dump();
    }
    return launch;
}

/// What stands between a session and a write outside the project (#173): "ask", the client was started with settings
/// under which it asks the person first, or "none". `message` is the sentence the page shows.
struct Guard {
    std::string_view mode;
    std::string      message;
};

/// Has OpenCode ask before a shell command and before leaving the project, in its configuration `config`, without
/// loosening what `config` itself refuses (not what its configuration files refuse: guardWith). OpenCode takes the last
/// rule that matches, so the order of the person's rules is kept: only what they allow becomes a question. False when
/// the permission settings are of a form that cannot be completed.
inline bool askInOpenCode(nlohmann::ordered_json& config) {
    using Json            = nlohmann::ordered_json;
    const auto asking     = [](const Json& answer) { return answer == "allow" ? Json("ask") : answer; };
    // OpenCode 2: a list of rules. The two questions, then the person's rules on the same actions said again after them.
    if (const auto rules = config.find("permissions"); rules != config.end()) {
        if (!rules->is_array())
            return false;
        const auto theirs = *rules;
        for (const std::string action : {"shell", "external_directory"}) {
            rules->push_back({{"action", action}, {"resource", "*"}, {"effect", "ask"}});
            for (const auto& rule : theirs)
                if (rule.is_object() && rule.contains("action") && rule.contains("effect") && (rule.at("action") == action || rule.at("action") == "*")) {
                    auto again      = rule;
                    again["action"] = action;
                    again["effect"] = asking(rule.at("effect"));
                    rules->push_back(std::move(again));
                }
        }
        return true;
    }
    auto& permission = config["permission"];
    if (permission == "deny")
        return true;  // Everything is refused already.
    if (permission.is_string())
        permission = Json{{"*", permission}};  // One answer for every action.
    if (permission.is_null())
        permission = Json::object();
    if (!permission.is_object())
        return false;
    for (const std::string action : {"bash", "external_directory"}) {
        Json current;  // What decides for this action: the last of its own entry and of the one for every action.
        for (const auto& [name, answer] : permission.items())
            if (name == action || name == "*")
                current = answer;
        if (current == "deny")
            continue;
        Json asked = "ask";
        if (current.is_object()) {  // By pattern.
            asked = Json::object();
            if (!current.contains("*"))
                asked["*"] = "ask";
            for (const auto& [pattern, answer] : current.items())
                asked[pattern] = asking(answer);
        }
        permission.erase(action);  // Last, so that no entry for every action comes after it.
        permission[action] = std::move(asked);
    }
    return true;
}

/// The guard of the Shell, which no client protects: the system confines its writes to the project (Confinement.hpp) where it
/// can, and the person is told where it cannot, or when they turned it off.
[[nodiscard]] inline Guard shellGuard(const confinement::Support& support, bool declined) {
    if (declined)
        return {"none", "This shell is yours, and confinement is turned off (SILICONFORGE_TERMINAL_UNCONFINED): nothing keeps it inside the project."};
    if (!support.available)
        return {"none", "Nothing keeps this shell inside the project: " + support.reason + "."};
    return {"confined", "The system keeps this shell and what it starts from writing, creating, deleting or moving files outside the project, the temporary directories and "
                        "the directories of SILICONFORGE_TERMINAL_WRITABLE. Reading is not limited, and neither are permissions or dates (chmod, touch) on Linux."};
}

/// Adds to `launch` the settings of `id` under which it asks before leaving the project, and says what they give. The
/// same on every system, with the means of each client: nothing is imposed on its processes from outside. `help` is the
/// `--help` text of the installed client: an option it does not name is not passed, and the page then says so.
/// `environment` is the one the session starts from. What the person already allowed in the client still applies.
/// `sandbox` says whether that of Claude Code can start (claudeSandbox): where it cannot, it is turned off.
inline Guard guardWith(std::string_view id, std::string_view help, const std::map<std::string, std::string>& environment, Launch& launch,
                       [[maybe_unused]] const confinement::Support& sandbox = {true, {}}) {
    const auto none = [](std::string message) { return Guard{"none", std::move(message)}; };
    const auto ask  = [](std::string message) { return Guard{"ask", std::move(message) + " What you already allowed in it still applies."}; };
    const auto add  = [&](std::initializer_list<std::string_view> arguments) {
        for (const auto argument : arguments)
            launch.arguments.emplace_back(argument);
    };
    const auto tooOld = [&](std::string_view title) {
        return none(std::string{title} + " does not name the options that make it ask: nothing here keeps it inside the project.");
    };
    // A server shared with other terminals has neither these options nor these variables: kept away from, with or without
    // the MCP server of the window (launchWith passes the same option).
    if (const auto option = privateServerOption(id);
        helpNames(help, option) && std::ranges::find(launch.arguments, option) == launch.arguments.end())
        launch.arguments.insert(launch.arguments.begin(), std::string{option});
    if (id == "claude") {
        if (!helpNames(help, "--permission-mode") || !helpNames(help, "--settings"))
            return tooOld("This version of Claude Code");
        // "manual" was named "default" before.
        add({"--permission-mode", helpNames(help, "manual") ? "manual" : "default"});
#if defined(_WIN32)
        return ask("Claude Code asks before it edits a file or runs a command (it has no sandbox on Windows).");
#else
        if (!sandbox.available) {
            // Turned off, not left out: the person's own settings may turn it on, and every command would then fail (#229).
            add({"--settings", R"({"sandbox":{"enabled":false}})"});
            return ask("Claude Code asks before it edits a file or runs a command. Its sandbox is turned off, as it cannot start here: " + sandbox.reason + ".");
        }
        add({"--settings", R"({"sandbox":{"enabled":true}})"});
        return ask("Claude Code asks before it edits a file, and before a command leaves its sandbox (or before commands, where the sandbox cannot start).");
#endif
    }
    if (id == "codex") {
        if (!helpNames(help, "--sandbox") || !helpNames(help, "--ask-for-approval"))
            return tooOld("This version of Codex");
        add({"--sandbox", "workspace-write", "--ask-for-approval", "on-request", "-c", "sandbox_workspace_write.writable_roots=[]"});
        return ask("Codex runs commands in its sandbox and asks before writing outside the project and temporary directories.");
    }
    if (id == "opencode") {
        if (help.empty())  // Whether it has a background service to be kept away from is then unknown.
            return none("The help of OpenCode could not be read: its permission rules might not reach it.");
        if (!helpNames(help, "--standalone") && (helpNames(help, "service") || helpNames(help, "--server")))
            return none("This version of OpenCode may hand its work to a shared server that does not get the permission rules.");
        // The form of OpenCode 1, which OpenCode 2 reads too (checked with 2.4.3).
        // The configuration the person gives by this variable is completed: with the server of the window when there is one,
        // then with the rules. When that cannot be done it is left as it is, so that what it refuses stays refused.
        const auto given  = environment.find("OPENCODE_CONFIG_CONTENT");
        const bool theirs = given != environment.end() && !given->second.empty();
        const auto parse  = [](const std::string& text) { return nlohmann::ordered_json::parse(text, nullptr, false, true); };
        const auto ours   = launch.environment.find("OPENCODE_CONFIG_CONTENT");
        auto       config = theirs ? parse(given->second) : ours != launch.environment.end() ? parse(ours->second) : nlohmann::ordered_json::object();
        bool       complete = config.is_object();
        if (complete && theirs && ours != launch.environment.end()) {
            auto& servers = config["mcp"];
            complete      = servers.is_null() || servers.is_object();
            if (complete)
                servers["siliconforge"] = parse(ours->second).at("mcp").at("siliconforge");
        }
        if (!complete || !askInOpenCode(config)) {
            launch.environment.erase("OPENCODE_CONFIG_CONTENT");
            return none("The permission rules could not be added to your OPENCODE_CONFIG_CONTENT (not JSON, or unexpected settings): "
                        "it is left as it is, without the tools of this window.");
        }
        launch.environment["OPENCODE_CONFIG_CONTENT"] = config.dump();
        // These rules come after those of the configuration files, which are not read here: a refusal written there is
        // turned into a question, and the person is told.
        return ask("OpenCode asks before every shell command, and before its tools touch a file outside the project. "
                   "A refusal of these in your configuration files becomes a question here.");
    }
    if (id == "vibe") {
        if (!helpNames(help, "--approval-policy"))
            return tooOld("This version of Mistral Vibe");
        add({"--approval-policy", "ask"});
        return ask("Mistral Vibe asks before it edits a file, runs a command or reaches outside the project.");
    }
    return none("This shell is yours: nothing asks before it writes outside the project.");
}

/// Mistral Vibe has no sandbox of its own and its approvals are the person's to give, which a tired person gives: the
/// system also keeps it from writing outside the project (Confinement.hpp), as for the Shell (#223). It keeps its
/// sessions and logs in `VIBE_HOME` (`~/.vibe`), which is added to the directories it may write to. Where the system
/// cannot confine, or the person turned confinement off, `guard` is returned as it is.
[[nodiscard]] inline Guard confineVibe(Guard guard, const confinement::Support& support, bool declined, const std::map<std::string, std::string>& environment,
                                       Launch& launch) {
    if (declined || !support.available)
        return guard;
    const auto variable = [&](const char* name) {
        const auto found = environment.find(name);
        return found != environment.end() ? found->second : std::string{};
    };
    auto home = variable("VIBE_HOME");
    if (home.empty() && !variable("HOME").empty())
        home = variable("HOME") + "/.vibe";
    auto writable = variable(std::string{confinement::extraWritableVariable}.c_str());
    if (!home.empty())
        writable += (writable.empty() ? "" : ":") + home;
    if (!writable.empty())
        launch.environment[std::string{confinement::extraWritableVariable}] = writable;
    guard.mode    = "confined";
    guard.message = "The system keeps Mistral Vibe from writing, creating, deleting or moving files outside the project, the temporary directories, its own directory (" +
                    (home.empty() ? std::string{"VIBE_HOME"} : home) + ") and those of SILICONFORGE_TERMINAL_WRITABLE, whatever you approve; it also asks before it edits a file or runs a command. "
                    "Reading is not limited.";
    return guard;
}

/// The root of the Git repository `project` is inside of, when it is not that root itself: an agent that looks around
/// finds sources that are not those of the project.
[[nodiscard]] inline std::optional<std::filesystem::path> enclosingRepository(const std::filesystem::path& project) {
    std::error_code error;
    auto            directory = std::filesystem::weakly_canonical(project, error);
    if (error)
        directory = project;
    if (!directory.has_filename())
        directory = directory.parent_path();  // A trailing separator.
    if (std::filesystem::exists(directory / ".git", error))
        return std::nullopt;
    while (directory.has_relative_path()) {
        directory = directory.parent_path();
        if (std::filesystem::exists(directory / ".git", error))
            return directory;
    }
    return std::nullopt;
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

/// A variable as the system compares it: Windows ignores the case of the names (`Path` is `PATH`).
[[nodiscard]] inline std::string variableName(std::string_view name) {
    std::string result{name};
#if defined(_WIN32)
    for (auto& c : result)
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
#endif
    return result;
}

/// The value of the variable `wanted` (given in capitals) of `environment`.
[[nodiscard]] inline std::optional<std::string> findVariable(const std::map<std::string, std::string>& environment, std::string_view wanted) {
    for (const auto& [name, value] : environment)
        if (variableName(name) == wanted)
            return value;
    return std::nullopt;
}

/// The value of the PATH of `environment`, or nothing.
[[nodiscard]] inline std::string searchPath(const std::map<std::string, std::string>& environment) {
    return findVariable(environment, "PATH").value_or("");
}

/// What the environment of the application says about the terminal or the agent it was started from, and that must not
/// reach a client of its own: the client would join that session. Started from the terminal of VSCodium, the
/// application carried the port of the IDE of the outer Claude Code (`CLAUDE_CODE_SSE_PORT`) and its session; the
/// embedded client connected to the same IDE and took it from the first one ("switched to another Claude Code session").
/// The settings of the user (provider, token, model, proxy) are kept.
[[nodiscard]] inline bool belongsToHostSession(std::string_view given) {
    const auto             upper = variableName(given);
    const std::string_view name{upper};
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

/// What `program --help`, run in `directory` as the client will be (version shims choose by directory), prints (both
/// streams), or nothing when it cannot be run or has not exited after `timeout`: it
/// is then killed, with the processes it started.
#if defined(_WIN32)
[[nodiscard]] inline std::string helpText(const std::filesystem::path& program, const std::map<std::string, std::string>& environment,
                                          std::chrono::milliseconds timeout = std::chrono::seconds{5},
                                          const std::filesystem::path& directory = {}) {
    constexpr std::size_t limit = 1u << 16;
    const auto wide = [](const std::string& text) {
        const auto   size = ::MultiByteToWideChar(CP_ACP, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring result(static_cast<std::size_t>(size), L'\0');
        ::MultiByteToWideChar(CP_ACP, 0, text.data(), static_cast<int>(text.size()), result.data(), size);
        return result;
    };
    struct Handle {
        HANDLE value{nullptr};
        ~Handle() { close(); }
        void close() {
            if (value && value != INVALID_HANDLE_VALUE)
                ::CloseHandle(value);
            value = nullptr;
        }
    };
    SECURITY_ATTRIBUTES inherited{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    Handle              read, write, input, job, process, thread;
    if (!::CreatePipe(&read.value, &write.value, &inherited, 0) || !::SetHandleInformation(read.value, HANDLE_FLAG_INHERIT, 0))
        return {};
    input.value = ::CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherited, OPEN_EXISTING, 0, nullptr);
    job.value   = ::CreateJobObjectW(nullptr, nullptr);
    if (input.value == INVALID_HANDLE_VALUE || !job.value)
        return {};
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    ::SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof limits);

    // Only the handles of this probe go to its child: another one running meanwhile must not keep this pipe open.
    HANDLE handles[] = {input.value, write.value};
    SIZE_T size      = 0;
    ::InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<char> storage(size);
    auto*             attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!::InitializeProcThreadAttributeList(attributes, 1, 0, &size))
        return {};
    ::UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof handles, nullptr, nullptr);

    std::wstring block;
    for (const auto& [name, value] : environment)
        block += wide(name + "=" + value) + L'\0';
    block += L'\0';
    // cmd.exe runs the .cmd of an npm install as well as an .exe.
    const auto   comspec = findVariable(environment, "COMSPEC");
    std::wstring command = L"\"" + (comspec ? wide(*comspec) : std::wstring{L"C:\\Windows\\System32\\cmd.exe"}) +
                           L"\" /d /s /c \"\"" + program.wstring() + L"\" --help\"";

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb         = sizeof startup;
    startup.StartupInfo.dwFlags    = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput  = input.value;
    startup.StartupInfo.hStdOutput = write.value;
    startup.StartupInfo.hStdError  = write.value;
    startup.lpAttributeList        = attributes;
    PROCESS_INFORMATION information{};
    const auto          started = ::CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE,
                                                   CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                                                   block.data(), directory.empty() ? nullptr : directory.c_str(), &startup.StartupInfo, &information);
    ::DeleteProcThreadAttributeList(attributes);
    if (!started)
        return {};
    process.value = information.hProcess;
    thread.value  = information.hThread;
    ::AssignProcessToJobObject(job.value, process.value);
    ::ResumeThread(thread.value);
    write.close();

    std::string text;
    const auto  deadline = std::chrono::steady_clock::now() + timeout;
    bool        ended    = false;
    for (;;) {
        // Looked at before the pipe: what an exited process wrote is then all there.
        const bool exited    = ::WaitForSingleObject(process.value, 0) == WAIT_OBJECT_0;
        DWORD      available = 0;
        while (::PeekNamedPipe(read.value, nullptr, 0, nullptr, &available, nullptr) && available > 0 &&
               std::chrono::steady_clock::now() < deadline) {
            std::array<char, 4096> buffer{};
            DWORD                  count = 0;
            if (!::ReadFile(read.value, buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr) || count == 0)
                break;
            if (text.size() < limit)
                text.append(buffer.data(), count);
        }
        if (exited) {
            ended = true;
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline)
            break;
        ::WaitForSingleObject(process.value, 10);
    }
    ::TerminateJobObject(job.value, 1);
    return ended ? text : std::string{};
}
#else
/// What `program arguments...` prints (both streams) and how it ends, or nothing when it cannot be run or has not exited
/// after `timeout`: it is then killed, with the processes it started.
struct Run {
    std::string text;
    int         status{0};  ///< As waitpid gives it.
};
[[nodiscard]] inline std::optional<Run> run(const std::filesystem::path& program, std::vector<std::string> arguments,
                                            const std::map<std::string, std::string>& environment, std::chrono::milliseconds timeout,
                                            const std::filesystem::path& directory) {
    constexpr std::size_t limit = 1u << 16;
    int                   pipes[2];
    // Close-on-exec from the start where it can be: the probes run side by side.
#if defined(__linux__)
    if (::pipe2(pipes, O_CLOEXEC) != 0)
        return std::nullopt;
#else
    if (::pipe(pipes) != 0)
        return std::nullopt;
    ::fcntl(pipes[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(pipes[1], F_SETFD, FD_CLOEXEC);
#endif

    std::vector<std::string> variables;
    for (const auto& [name, value] : environment)
        variables.push_back(name + "=" + value);
    std::vector<char*> envp;
    for (auto& variable : variables)
        envp.push_back(variable.data());
    envp.push_back(nullptr);
    std::string        name = program.string();
    std::vector<char*> argv{name.data()};
    for (auto& argument : arguments)
        argv.push_back(argument.data());
    argv.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    ::posix_spawn_file_actions_init(&actions);
    ::posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    ::posix_spawn_file_actions_adddup2(&actions, pipes[1], 1);
    ::posix_spawn_file_actions_adddup2(&actions, pipes[1], 2);
    if (!directory.empty()) {
#if defined(__APPLE__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"  // macOS 26 names it without _np; older ones only with.
#endif
        ::posix_spawn_file_actions_addchdir_np(&actions, directory.c_str());
#if defined(__APPLE__)
#pragma GCC diagnostic pop
#endif
    }
    posix_spawnattr_t attributes;
    ::posix_spawnattr_init(&attributes);
    short flags = POSIX_SPAWN_SETPGROUP;  // A group of its own, killed as a whole.
#if defined(__APPLE__)
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;  // No pipe2: only the descriptors of the actions go to the child.
#endif
    ::posix_spawnattr_setflags(&attributes, flags);
    pid_t      child   = 0;
    const auto spawned = ::posix_spawn(&child, name.c_str(), &actions, &attributes, argv.data(), envp.data());
    ::posix_spawnattr_destroy(&attributes);
    ::posix_spawn_file_actions_destroy(&actions);
    ::close(pipes[1]);
    std::string text;
    bool        exited = false;
    int         status = 0;
    if (spawned == 0) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        bool       open     = true;
        // The exit of the process ends the probe, not that of its output: a process it left behind may hold the pipe.
        for (;;) {
            if (!exited) {
                const auto reaped = ::waitpid(child, &status, WNOHANG);
                if (reaped == child)
                    exited = true;
                else if (reaped < 0 && errno != EINTR)
                    break;
            }
            pollfd     waited{.fd = open ? pipes[0] : -1, .events = POLLIN, .revents = 0};
            const auto ready = ::poll(&waited, 1, exited ? 0 : 10);
            if (ready > 0) {
                std::array<char, 4096> buffer{};
                const auto             count = ::read(pipes[0], buffer.data(), buffer.size());
                if (count > 0 && text.size() < limit)
                    text.append(buffer.data(), static_cast<std::size_t>(count));
                else if (count == 0 || (count < 0 && errno != EINTR))
                    open = false;
            } else if (exited && !(ready < 0 && errno == EINTR))
                break;  // Everything it wrote has been read.
            if (std::chrono::steady_clock::now() >= deadline)
                break;
        }
        ::kill(-child, SIGKILL);  // Whatever is left of its group.
        if (!exited)
            while (::waitpid(child, &status, 0) < 0 && errno == EINTR) {
            }
    }
    ::close(pipes[0]);
    if (!exited)
        return std::nullopt;
    return Run{std::move(text), status};
}

[[nodiscard]] inline std::string helpText(const std::filesystem::path& program, const std::map<std::string, std::string>& environment,
                                          std::chrono::milliseconds timeout = std::chrono::seconds{5},
                                          const std::filesystem::path& directory = {}) {
    auto result = run(program, {"--help"}, environment, timeout, directory);
    return result ? std::move(result->text) : std::string{};
}
#endif

/// Whether the sandbox of Claude Code can start (#229). On Linux it is bubblewrap, inside which its `apply-seccomp` makes
/// user, process and mount namespaces of its own; where the system refuses them (Ubuntu 24.04 and later, through
/// AppArmor), every command fails before it starts. This asks the same of the system with `unshare`. Elsewhere the
/// sandbox is that of the system (macOS), or there is none (Windows), and nothing is tried.
[[nodiscard]] inline confinement::Support claudeSandbox([[maybe_unused]] const std::map<std::string, std::string>& environment,
                                                        [[maybe_unused]] const std::filesystem::path& directory = {}) {
#if defined(__linux__)
    const auto path  = searchPath(environment);
    const auto bwrap = find("bwrap", path), socat = find("socat", path), unshare = find("unshare", path);
    if (!bwrap || !socat)
        return {false, "it needs bubblewrap (bwrap) and socat, which are not both installed"};
    if (!unshare)
        return {false, "unshare (util-linux), with which it is tried, is not installed"};
    const auto tried = run(*bwrap,
                           {"--new-session", "--die-with-parent", "--ro-bind", "/", "/", "--dev", "/dev", "--unshare-net", "--unshare-pid", "--proc", "/proc",
                            "--", unshare->string(), "--user", "--map-root-user", "--pid", "--mount", "--fork", "--mount-proc", "true"},
                           environment, std::chrono::seconds{5}, directory);
    if (!tried || !WIFEXITED(tried->status) || WEXITSTATUS(tried->status) != 0)
        return {false, "the system refuses the namespaces it needs (Ubuntu 24.04 and later do, with kernel.apparmor_restrict_unprivileged_userns)"};
#endif
    return {true, {}};
}

/// The shell of the user, for the commands of the bench (`siliconforge bench`) and for what no client does.
[[nodiscard]] inline std::string shellProgram(const std::map<std::string, std::string>& environment) {
#if defined(_WIN32)
    return findVariable(environment, "COMSPEC").value_or("cmd.exe");
#else
    const auto found = environment.find("SHELL");
    return found != environment.end() && !found->second.empty() ? found->second : "/bin/sh";
#endif
}

/// Registers the session of each client installed on this machine and of the shell, in `directory`, and describes them
/// for the page: `{enabled, repository, clients: [{id, title, available, reportsJoining, guard: {mode, message}}]}`,
/// `repository` being the Git repository around the project, or null. Without PTY pages (the application listens
/// elsewhere than on the loopback interface, or is a test double) nothing is registered and `enabled` is false.
/// With `server`, each session is told of the MCP server of the window (launchWith). Each client is started with the
/// settings under which it asks before leaving the project (guardWith).
template <typename App>
nlohmann::json registerClients(App& app, const std::filesystem::path& directory, const std::optional<AgentServer>& server = std::nullopt) {
    auto list = nlohmann::json::array();
    if constexpr (requires { app.allowsPtyPages(); }) {
        if (!app.allowsPtyPages())
            return {{"enabled", false}, {"clients", list}};
        const auto environment = clientEnvironment(currentEnvironment());
        const auto path        = searchPath(environment);
        // The help of each client says which options it takes; asked side by side, as each takes a moment to start.
        std::map<std::string_view, std::future<std::string>> helps;
        for (const auto& client : clients)
            if (const auto program = find(client.program, path))
                    helps.emplace(client.id, std::async(std::launch::async, [program = *program, &environment, &directory] { return helpText(program, environment, std::chrono::seconds{5}, directory); }));
        // Tried only when there is a Claude Code to start, beside the help texts.
        std::future<confinement::Support> sandbox;
        if (helps.contains("claude"))
            sandbox = std::async(std::launch::async, [&environment, &directory] { return claudeSandbox(environment, directory); });
        const auto add = [&](std::string_view id, std::string_view title, std::string argv0, bool available) {
            const auto probed = helps.find(id);
            const auto help   = probed != helps.end() ? probed->second.get() : std::string{};
            auto       launch = server ? launchWith(id, *server, help) : Launch{};
            auto guard = id == "shell" ? shellGuard(confinement::support(), confinement::declined(environment))
                                      : guardWith(id, help, environment, launch,
                                                  id == "claude" && sandbox.valid() ? sandbox.get() : confinement::Support{true, {}});
            if (id == "vibe")
                guard = confineVibe(std::move(guard), confinement::support(), confinement::declined(environment), environment, launch);
            list.push_back({{"id", id}, {"title", title}, {"available", available}, {"reportsJoining", server.has_value() && reportsJoining(id)},
                            {"guard", {{"mode", guard.mode}, {"message", guard.message}}}});
            if (!available)
                return;
            std::vector<std::string> argv{std::move(argv0)};
            argv.insert(argv.end(), launch.arguments.begin(), launch.arguments.end());
            if (guard.mode == "confined")
                argv = confinement::command(std::move(argv), directory, confinement::selfProgram(), environment);
            auto variables = environment;
            for (auto& [name, value] : launch.environment)
                variables[name] = std::move(value);
            webfront::PtyOptions page{.argv = std::move(argv), .directory = directory, .environment = std::move(variables), .size = {}};
            // What stands for an application of any type (Host.hpp) registers the page on it.
            if constexpr (requires { app.registerPtyPage(std::move(page), callbackName(id)); })
                app.registerPtyPage(std::move(page), callbackName(id));
            else
                webfront::registerPtyPage(app, std::move(page), callbackName(id));
        };
        for (const auto& client : clients) {
            auto program = find(client.program, path);
            add(client.id, client.title, program ? program->string() : std::string{}, program.has_value());
        }
        add("shell", "Shell", shellProgram(environment), true);
        const auto repository = enclosingRepository(directory);
        return {{"enabled", true},
                {"repository", repository ? nlohmann::json(repository->string()) : nlohmann::json(nullptr)},
                {"clients", std::move(list)}};
    } else {
        return {{"enabled", false}, {"clients", list}};
    }
}

}  // namespace siliconforge::app::terminal
