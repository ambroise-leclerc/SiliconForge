#pragma once

#include "Confinement.hpp"

#include <nlohmann/json.hpp>

#include <webfront/PtyPage.hpp>

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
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

/// The header by which a client names itself to the MCP server, so that the window knows which of them joined it.
inline constexpr std::string_view clientHeader = "X-SiliconForge-Client";

/// Whether a client is told of the server when it starts, so that the person can be told when it does not join it.
[[nodiscard]] inline bool reportsJoining(std::string_view id) {
    return id == "claude" || id == "codex" || id == "opencode";
}

/// Every session gets `SILICONFORGE_MCP_URL`, `SILICONFORGE_MCP_TOKEN` and `SILICONFORGE_PROJECT`; the clients that take a server when they start
/// get it in their own terms, the token through the environment (readable by its owner only, where the arguments of a
/// process are readable by every user of the machine). Mistral Vibe reads its servers from its configuration file only.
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
[[nodiscard]] inline std::string helpText(const std::filesystem::path& program, const std::map<std::string, std::string>& environment,
                                          std::chrono::milliseconds timeout = std::chrono::seconds{5},
                                          const std::filesystem::path& directory = {}) {
    constexpr std::size_t limit = 1u << 16;
    int                   pipes[2];
    // Close-on-exec from the start where it can be: the probes run side by side.
#if defined(__linux__)
    if (::pipe2(pipes, O_CLOEXEC) != 0)
        return {};
#else
    if (::pipe(pipes) != 0)
        return {};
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
    std::string name = program.string(), help = "--help";
    char*       argv[] = {name.data(), help.data(), nullptr};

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
    const auto spawned = ::posix_spawn(&child, name.c_str(), &actions, &attributes, argv, envp.data());
    ::posix_spawnattr_destroy(&attributes);
    ::posix_spawn_file_actions_destroy(&actions);
    ::close(pipes[1]);
    std::string text;
    bool        exited = false;
    if (spawned == 0) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        bool       open     = true;
        int        status   = 0;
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
    return exited ? text : std::string{};
}
#endif

/// The shell of the user, for the commands of the bench (`siliconforge bench`) and for what no client does.
[[nodiscard]] inline std::string shellProgram(const std::map<std::string, std::string>& environment) {
#if defined(_WIN32)
    return findVariable(environment, "COMSPEC").value_or("cmd.exe");
#else
    const auto found = environment.find("SHELL");
    return found != environment.end() && !found->second.empty() ? found->second : "/bin/sh";
#endif
}

/// What bounds the writes of the sessions of the terminal (#173). By default nothing, and the page says so: the
/// application sets `launcher` to itself.
struct Guard {
    std::filesystem::path launcher;  ///< The application, run as `<launcher> confine ... -- program`.
    bool                  waived{false};  ///< The person asked for it on the command line (`--unconfined`).
};

/// The places `id` (a client, or "shell") writes in beside the project and the temporary directories: its own
/// configuration, sessions and caches, where `environment` says they are. Nothing that holds `home` is ever added.
[[nodiscard]] inline confinement::Policy policyFor(std::string_view id, const std::filesystem::path& project,
                                                   const std::map<std::string, std::string>& environment) {
    namespace fs = std::filesystem;
    confinement::Policy policy;
    const fs::path      home{findVariable(environment, "HOME").value_or("")};
    const auto          narrow = [&](const fs::path& path) { return path.is_absolute() && (home.empty() || !confinement::covers(path, home)); };
    const auto          directory = [&](std::vector<fs::path>& list, const fs::path& path) {
        if (narrow(path))
            list.push_back(path);
    };
    // The directory a variable names, else the one under HOME.
    const auto at = [&](std::string_view variable, std::string_view fallback) {
        const auto given = variable.empty() ? std::nullopt : findVariable(environment, variable);
        if (given && !given->empty())
            return fs::path{*given};
        return home.empty() ? fs::path{} : home / fallback;
    };
    policy.directories.push_back(project);
    directory(policy.directories, "/tmp");
    directory(policy.directories, "/var/tmp");
#if defined(__APPLE__)
    directory(policy.directories, "/var/folders");  // The temporary and cache directories macOS gives each user.
#endif
    if (const auto temporary = findVariable(environment, "TMPDIR"))
        directory(policy.directories, *temporary);
    const auto state = [&](const fs::path& path) { directory(policy.state, path); };
    if (id == "claude") {
        const auto configured = findVariable(environment, "CLAUDE_CONFIG_DIR");
        state(at("CLAUDE_CONFIG_DIR", ".claude"));
        if ((!configured || configured->empty()) && !home.empty()) {
            // Its main file is beside HOME's others, written through a temporary file and a lock named after it.
            policy.files.push_back(home / ".claude.json");
            policy.prefixes.push_back((home / ".claude.json.").string());
        }
        state(at("XDG_CACHE_HOME", ".cache") / "claude");
        state(at("XDG_STATE_HOME", ".local/state") / "claude");
#if defined(__APPLE__)
        state(at("", "Library/Caches/claude-cli-nodejs"));
#endif
    } else if (id == "codex") {
        state(at("CODEX_HOME", ".codex"));
    } else if (id == "opencode") {
        state(at("XDG_CONFIG_HOME", ".config") / "opencode");
        state(at("XDG_DATA_HOME", ".local/share") / "opencode");
        state(at("XDG_STATE_HOME", ".local/state") / "opencode");
        state(at("XDG_CACHE_HOME", ".cache") / "opencode");
    } else if (id == "vibe") {
        state(at("VIBE_HOME", ".vibe"));
    }
    return policy;
}

/// The options that have Codex confine the commands of its model itself: it does so with the same means of the system,
/// which cannot be applied twice. Its approval policy lets the person accept a write outside the project.
inline constexpr std::string_view codexSandbox[] = {"--sandbox", "workspace-write", "--ask-for-approval", "on-request",
                                                    "-c", "sandbox_workspace_write.writable_roots=[]"};

/// How the writes of a session are bounded: "system" (the confinement of this application), "client" (the sandbox of the
/// client) or "none", with the sentence the page shows.
struct Bound {
    std::string_view mode;
    std::string      message;
};

[[nodiscard]] inline Bound boundOf(std::string_view id, std::string_view help, const std::filesystem::path& project,
                                   const std::map<std::string, std::string>& environment, const Guard& guard,
                                   const confinement::Availability& system) {
    const auto none = [](std::string_view why) {
        return Bound{"none", "Writes are not confined: " + std::string{why} + ". It can change any file you can."};
    };
    if (guard.waived)
        return none("the window was started with --unconfined");
    if (const std::filesystem::path home{findVariable(environment, "HOME").value_or("")}; !home.empty() && confinement::covers(project, home))
        return none("the project directory holds your home directory");
    if (id == "codex") {
        if (!system.available)
            return none(system.reason);
        if (!helpNames(help, "--sandbox") || !helpNames(help, "--ask-for-approval"))
            return none("this version of Codex does not take the sandbox options");
        return {"client", "Codex confines the commands of its model to the project and temporary directories, and asks you before any write outside."};
    }
    if (!system.available)
        return none(system.reason);
    if (guard.launcher.empty())
        return none("the application cannot start its launcher");
    std::string message = "Writes are confined to the project, temporary directories and the client's own settings.";
#if defined(__linux__)
    // Landlock allows directories and existing files: nothing can be made beside ~/.claude.json without opening HOME.
    if (const auto moved = findVariable(environment, "CLAUDE_CONFIG_DIR"); id == "claude" && (!moved || moved->empty()))
        message += " Claude Code cannot create or replace ~/.claude.json from here, so a sign-in or settings may not be kept: "
                   "set CLAUDE_CONFIG_DIR to a directory of its own before starting SiliconForge, or start it with --unconfined.";
#endif
    return {"system", std::move(message)};
}

/// The root of the Git repository `project` is inside of, when it is not that root itself: an agent that looks around
/// finds sources that are not those of the project.
[[nodiscard]] inline std::optional<std::filesystem::path> enclosingRepository(const std::filesystem::path& project) {
    const auto      directory = confinement::realPath(project);
    std::error_code error;
    if (std::filesystem::exists(directory / ".git", error))
        return std::nullopt;
    for (auto above = directory; above.has_relative_path();) {
        above = above.parent_path();
        if (std::filesystem::exists(above / ".git", error))
            return above;
    }
    return std::nullopt;
}

/// Registers the session of each client installed on this machine and of the shell, in `directory`, and describes them
/// for the page: `{enabled, repository, clients: [{id, title, available, reportsJoining, confinement: {mode, message}}]}`,
/// `repository` being the Git repository around the project, or null. Without PTY pages (the application listens
/// elsewhere than on the loopback interface, or is a test double) nothing is registered and `enabled` is false.
/// With `server`, each session is told of the MCP server of the window (launchWith). The writes of each session are
/// bounded as `guard` allows (boundOf).
template <typename App>
nlohmann::json registerClients(App& app, const std::filesystem::path& directory, const std::optional<AgentServer>& server = std::nullopt,
                               const Guard& guard = {}) {
    auto list = nlohmann::json::array();
    if constexpr (requires { app.allowsPtyPages(); }) {
        if (!app.allowsPtyPages())
            return {{"enabled", false}, {"clients", list}};
        const auto environment = clientEnvironment(currentEnvironment());
        const auto path        = searchPath(environment);
        // The clients that may join a shared server say in their help whether they can do without it; asked side by side,
        // as each takes a moment to start.
        std::map<std::string_view, std::future<std::string>> helps;
        for (const auto& client : clients)
                if (const auto program = find(client.program, path); program && ((server && !privateServerOption(client.id).empty()) || client.id == "codex"))
                    helps.emplace(client.id, std::async(std::launch::async, [program = *program, &environment, &directory] { return helpText(program, environment, std::chrono::seconds{5}, directory); }));
        const auto system      = confinement::availability();
        const auto add         = [&](std::string_view id, std::string_view title, std::string argv0, bool available) {
            const auto  probed = helps.find(id);
            const auto  help   = probed != helps.end() ? probed->second.get() : std::string{};
            const auto  bound  = boundOf(id, help, directory, environment, guard, system);
            list.push_back({{"id", id}, {"title", title}, {"available", available}, {"reportsJoining", server.has_value() && reportsJoining(id)},
                            {"confinement", {{"mode", bound.mode}, {"message", bound.message}}}});
            if (!available)
                return;
            std::vector<std::string> argv{std::move(argv0)};
            auto                     variables = environment;
            if (server) {
                auto launch = launchWith(id, *server, help);
                argv.insert(argv.end(), launch.arguments.begin(), launch.arguments.end());
                for (auto& [name, value] : launch.environment)
                    variables[name] = std::move(value);
            }
            if (bound.mode == "client")
                argv.insert(argv.end(), std::begin(codexSandbox), std::end(codexSandbox));
            else if (bound.mode == "system")
                argv = confinement::wrap(guard.launcher, policyFor(id, directory, environment), argv);
            webfront::registerPtyPage(app, {.argv = std::move(argv), .directory = directory, .environment = std::move(variables), .size = {}}, callbackName(id));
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
