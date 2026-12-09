// The programs of the agent terminal (ADR 0009, #55): which clients are offered, where they are looked for, and that
// nothing is registered when WebFront does not allow PTY pages. The sessions themselves are WebFront's, and the window
// test (tests/ui/terminal.spec.js) runs one in the native window.

#include "../../apps/siliconforge/OpenWindow.hpp"
#include "../../apps/siliconforge/Confinement.hpp"
#include "../../apps/siliconforge/Mcp.hpp"
#include "../../apps/siliconforge/Terminal.hpp"
#include "../support/JsonChecks.hpp"

#include <webfront/testing/Bdd.hpp>

#include <chrono>
#include <coroutine>
#include <filesystem>
#include <format>
#include <functional>
#include <vector>
#include <fstream>
#include <random>

#if !defined(_WIN32)
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace webfront::bdd;

using namespace siliconforge::app;
namespace fs = std::filesystem;

namespace {

struct Directory {
    Directory() : path{fs::temp_directory_path() / std::format("siliconforge-terminal-{:x}", std::random_device{}())} { fs::create_directories(path); }
    ~Directory() {
        std::error_code error;
        fs::remove_all(path, error);
    }
    Directory(const Directory&)            = delete;
    Directory& operator=(const Directory&) = delete;
    fs::path path;
};

/// An application that refuses PTY pages, as WebFront's does unless the configuration allows them.
struct RefusingApp {
    struct UI {
        auto resumeAfter(std::chrono::milliseconds) { return std::suspend_never{}; }
    };
    std::vector<std::function<void()>> ptyPageCleanups;  // Where registerPtyPage keeps its cleanups.
    bool allowsPtyPages() const { return false; }
    bool hasCppFunction(std::string_view) const { return false; }
    template <typename F>
    void cppFunction(std::string_view, F&&) {
        fail("a session was registered although PTY pages are refused");
    }
};
struct AppWithoutPty {};

}  // namespace

const Scenario theTerminalOffersTheFourAgentClients{"The terminal offers the four agent clients and names their sessions", {"app", "terminal"}, [] {
    std::vector<std::string_view> ids;
    for (const auto& client : terminal::clients)
        ids.push_back(client.id);
    checkEqual(ids, std::vector<std::string_view>{"claude", "codex", "opencode", "vibe"});
    checkEqual(terminal::callbackName("codex"), "sf.terminal.codex");
}};

const Scenario aClientIsLookedForInPath{"A client is looked for in PATH, in order", {"app", "terminal"}, [] {
    Directory first, second;
#if defined(_WIN32)
    const std::string name = "agent.exe", program = "agent", separator = ";";
#else
    const std::string name = "agent", program = "agent", separator = ":";
#endif
    const auto make = [&](const Directory& directory, bool executable) {
        const auto file = directory.path / name;
        std::ofstream{file} << "x";
#if !defined(_WIN32)
        fs::permissions(file, executable ? fs::perms::owner_all : fs::perms::owner_read | fs::perms::owner_write);
#else
        (void)executable;
#endif
    };
    const auto both = first.path.string() + separator + second.path.string();

    check(!terminal::find(program, both));
    make(second, true);
    checkEqual(terminal::find(program, both), second.path / name);
#if !defined(_WIN32)
    make(first, false);  // A file that cannot be run is not the client.
    checkEqual(terminal::find(program, both), second.path / name);
#endif
    make(first, true);
    checkEqual(terminal::find(program, both), first.path / name);
    check(!terminal::find(program, ""));
}};

const Scenario theClientReceivesTheEnvironmentOfThe{"The client receives the environment of the application", {"app", "terminal"}, [] {
    const auto environment = terminal::currentEnvironment();
    check(environment.contains("PATH"));
    check(!terminal::shellProgram(environment).empty());
}};

const Scenario nothingIsRegisteredUnlessWebfrontAllowsPty{"Nothing is registered unless WebFront allows PTY pages", {"app", "terminal"}, [] {
    RefusingApp refusing;
    auto        refused = terminal::registerClients(refusing, fs::current_path());
    checkEqual(refused["enabled"], false);
    check(refused["clients"].empty());
    AppWithoutPty plain;
    checkEqual(terminal::registerClients(plain, fs::current_path())["enabled"], false);
}};

const Scenario aClientDoesNotInheritTheSession{"A client does not inherit the session of the terminal or the agent the application was started from",
                                               {"app", "terminal"}, [] {
    const std::map<std::string, std::string> inherited{
        {"PATH", "/usr/bin"}, {"HOME", "/home/user"}, {"LANG", "fr_FR.UTF-8"},
        {"ANTHROPIC_BASE_URL", "https://proxy.example"}, {"CLAUDE_CODE_USE_BEDROCK", "1"}, {"CLAUDE_CODE_OAUTH_TOKEN", "token"},
        // Started from the terminal of VSCodium, itself running Claude Code.
        {"CLAUDECODE", "1"}, {"CLAUDE_CODE_SSE_PORT", "51234"}, {"CLAUDE_CODE_SESSION_ID", "abc"}, {"CLAUDE_CODE_ENTRYPOINT", "cli"},
        {"CLAUDE_CODE_MESSAGING_SOCKET", "/tmp/s"}, {"CLAUDE_CODE_MESSAGING_TOKEN", "secret"}, {"ENABLE_IDE_INTEGRATION", "true"},
        {"TERM_PROGRAM", "vscode"}, {"TERM_PROGRAM_VERSION", "1.0"}, {"VSCODE_GIT_IPC_HANDLE", "/tmp/git"},
        {"VSCODE_GIT_ASKPASS_MAIN", "/opt/askpass.js"}, {"GIT_ASKPASS", "/opt/askpass.sh"},
        // The same for the other clients: OpenCode's editor channel and process marks, Zed, Vibe's shell mark.
        {"OPENCODE_EDITOR_SSE_PORT", "51235"}, {"OPENCODE", "1"}, {"OPENCODE_PID", "42"}, {"OPENCODE_CLIENT", "acp"},
        {"ZED_TERM", "true"}, {"VIBE_SESSION", "1"},
        // Their settings stay.
        {"OPENCODE_CONFIG", "/home/user/opencode.json"}, {"MISTRAL_API_KEY", "key"}, {"VIBE_HOME", "/home/user/.vibe"}, {"CODEX_HOME", "/home/user/.codex"},
        // Started from the terminal of another window: its server and its project are not those of this one.
        {"SILICONFORGE_MCP_URL", "http://127.0.0.1:1/mcp/"}, {"SILICONFORGE_PROJECT", "/other"},
    };
    const auto client = terminal::clientEnvironment(inherited);
    checkEqual(client, std::map<std::string, std::string>{{"PATH", "/usr/bin"}, {"HOME", "/home/user"}, {"LANG", "fr_FR.UTF-8"},
                                                            {"ANTHROPIC_BASE_URL", "https://proxy.example"},
                                                            {"CLAUDE_CODE_USE_BEDROCK", "1"}, {"CLAUDE_CODE_OAUTH_TOKEN", "token"},
                                                            {"OPENCODE_CONFIG", "/home/user/opencode.json"}, {"MISTRAL_API_KEY", "key"},
                                                            {"VIBE_HOME", "/home/user/.vibe"}, {"CODEX_HOME", "/home/user/.codex"}});
    // A GIT_ASKPASS the user set themselves is theirs to keep.
    check(terminal::clientEnvironment({{"GIT_ASKPASS", "/opt/mine.sh"}}).contains("GIT_ASKPASS"));
    // The UI tests give the browser a throwaway XDG profile; the client gets the user's own values instead, or the defaults.
    checkEqual(terminal::clientEnvironment({{"HOME", "/home/user"}, {"XDG_DATA_HOME", "/build/profile/data"}, {"XDG_CACHE_HOME", "/build/profile/cache"},
                                            {"WEBFRONT_TEST_XDG_CAPTURED", "1"}, {"WEBFRONT_TEST_REAL_XDG_DATA_HOME", "/data/mine"}}),
               std::map<std::string, std::string>{{"HOME", "/home/user"}, {"XDG_DATA_HOME", "/data/mine"}, {"WEBFRONT_TEST_XDG_CAPTURED", "1"},
                                                  {"WEBFRONT_TEST_REAL_XDG_DATA_HOME", "/data/mine"}});
    // Outside the tests, the XDG roots of the user pass unchanged.
    checkEqual(terminal::clientEnvironment({{"XDG_DATA_HOME", "/data/mine"}}), std::map<std::string, std::string>{{"XDG_DATA_HOME", "/data/mine"}});
}};

const Scenario eachClientIsToldOfTheMcp{"Each client is told of the MCP server of the window in its own terms, the token by the environment",
                                        {"app", "terminal", "mcp"}, [] {
    given("the server of the window", [&] {
        const terminal::AgentServer server{"http://127.0.0.1:9002/mcp/", "0123456789abcdef0123456789abcdef", "/home/someone/project"};
        then("every session gets the URL, the token and the project as variables, and no argument holds the token", [&] {
            for (const auto& client : terminal::clients) {
                const auto launch = terminal::launchWith(client.id, server);
                checkEqual(launch.environment.at("SILICONFORGE_MCP_URL"), server.url);
                checkEqual(launch.environment.at("SILICONFORGE_MCP_TOKEN"), server.token);
                checkEqual(launch.environment.at("SILICONFORGE_PROJECT"), server.project);  // siliconforge bench hands its runs to the window
                // The arguments of a process are readable by every user of the machine.
                check(std::ranges::none_of(launch.arguments, [&](const std::string& argument) { return argument.find(server.token) != std::string::npos; }));
            }
        });
        when("Claude Code starts", [&] {
            const auto claude = terminal::launchWith("claude", server);
            then("it gets --mcp-config, whose header names the variable of the token", [&] {
                requireEqual(claude.arguments.size(), 2);
                checkEqual(claude.arguments[0], "--mcp-config");
                const auto config = nlohmann::json::parse(claude.arguments[1]).at("mcpServers").at("siliconforge");
                checkEqual(config.at("type"), "http");
                checkEqual(config.at("url"), server.url);
                checkEqual(config.at("headers").at("Authorization"), "Bearer ${SILICONFORGE_MCP_TOKEN}");
                checkEqual(config.at("headers").at(std::string{terminal::clientHeader}), "claude");
            });
        });
        when("Codex starts", [&] {
            const auto codex = terminal::launchWith("codex", server);
            then("it gets the URL and the variable of the token as overrides of its configuration", [&] {
                checkEqual(codex.arguments, std::vector<std::string>{"-c", R"(mcp_servers.siliconforge.url="http://127.0.0.1:9002/mcp/")", "-c",
                                                                       R"(mcp_servers.siliconforge.bearer_token_env_var="SILICONFORGE_MCP_TOKEN")", "-c",
                                                                       R"(mcp_servers.siliconforge.http_headers={"X-SiliconForge-Client"="codex"})"});
            });
        });
        when("OpenCode starts", [&] {
            const auto opencode = terminal::launchWith("opencode", server);
            then("it gets the server in OPENCODE_CONFIG_CONTENT", [&] {
                check(opencode.arguments.empty());
                const auto content = nlohmann::json::parse(opencode.environment.at("OPENCODE_CONFIG_CONTENT")).at("mcp").at("siliconforge");
                checkEqual(content.at("type"), "remote");
                checkEqual(content.at("headers").at("Authorization"), "Bearer {env:SILICONFORGE_MCP_TOKEN}");
                checkEqual(content.at("headers").at(std::string{terminal::clientHeader}), "opencode");
            });
        });
        when("Mistral Vibe starts", [&] {
            const auto vibe = terminal::launchWith("vibe", server);
            then("it is given the server through VIBE_MCP_SERVERS, the token staying in the environment", [&] {
                check(vibe.arguments.empty());
                checkEqual(vibe.environment.size(), 4);
                const auto servers = nlohmann::json::parse(vibe.environment.at("VIBE_MCP_SERVERS"));
                checkEqual(servers.size(), 1);
                checkEqual(servers[0].at("url"), server.url);
                checkEqual(servers[0].at("transport"), "streamable-http");
                checkEqual(servers[0].at("api_key_env"), "SILICONFORGE_MCP_TOKEN");
                checkEqual(servers[0].at("headers").at(std::string{terminal::clientHeader}), "vibe");
                check(vibe.environment.at("VIBE_MCP_SERVERS").find(server.token) == std::string::npos);
                check(servers[0].at("prompt").get<std::string>().find("status") != std::string::npos);
            });
        });
    });
}};

const Scenario aClientKeepsToAPrivateServer{"A client that can share a server with other terminals is kept to a private one, when its version can",
                                            {"app", "terminal", "mcp"}, [] {
    given("the server of the window", [&] {
        const terminal::AgentServer server{"http://127.0.0.1:9002/mcp/", "0123456789abcdef0123456789abcdef", "/home/someone/project"};
        then("OpenCode 2, whose help names --standalone, gets it", [&] {
            // From `opencode --help`, OpenCode 2.4.3.
            const auto opencode = terminal::launchWith("opencode", server, "FLAGS\n  --standalone            Run with a private server instead of the background service\n");
            checkEqual(opencode.arguments, std::vector<std::string>{"--standalone"});
            check(opencode.environment.contains("OPENCODE_CONFIG_CONTENT"));
        });
        then("OpenCode 1, whose help does not, starts without it", [&] {
            check(terminal::launchWith("opencode", server, "Options:\n  -h, --help  show help\n      --port  port to listen on\n").arguments.empty());
            check(terminal::launchWith("opencode", server).arguments.empty());  // The help could not be read.
        });
        then("Codex with an app-server daemon gets --no-daemon before its overrides", [&] {
            // From `codex --help`, codex-cli 0.172.0.
            const auto codex = terminal::launchWith("codex", server, "      --no-daemon\n          Run without the shared background server, even if it is already running\n");
            requireEqual(codex.arguments.size(), 7);
            checkEqual(codex.arguments[0], "--no-daemon");
            checkEqual(codex.arguments[1], "-c");
            requireEqual(terminal::launchWith("codex", server, "  -h, --help\n").arguments.size(), 6);
        });
        then("Claude Code and Mistral Vibe get no such option", [&] {
            requireEqual(terminal::launchWith("claude", server, "--standalone --no-daemon").arguments.size(), 2);
            check(terminal::launchWith("vibe", server, "--standalone --no-daemon").arguments.empty());
        });
        then("an option is named only as a whole word", [&] {
            check(!terminal::helpNames("--standalone-server", "--standalone"));
            check(!terminal::helpNames("x--no-daemon", "--no-daemon"));
            check(terminal::helpNames("[--standalone]", "--standalone"));
            check(terminal::helpNames("--standalone-server, --standalone", "--standalone"));
            check(!terminal::helpNames("anything", ""));
        });
    });
}};

namespace {
/// A script standing for a client: a shell script, or on Windows the batch file of an npm install.
fs::path script(const Directory& directory, const std::string& name, const std::string& posix, const std::string& windows) {
#if defined(_WIN32)
    (void)posix;
    const auto file = directory.path / (name + ".cmd");
    std::ofstream{file} << "@echo off\n" << windows;
#else
    (void)windows;
    const auto file = directory.path / name;
    std::ofstream{file} << "#!/bin/sh\n" << posix;
    fs::permissions(file, fs::perms::owner_all);
#endif
    return file;
}
}  // namespace

const Scenario theHelpOfAClientIsRead{"The help of a client is read from both streams, and a client that hangs is given up", {"app", "terminal"}, [] {
    Directory  directory;
    const auto environment = terminal::currentEnvironment();
    const auto answering   = script(directory, "answering", "[ \"$1\" = --help ] && echo on-out && echo --standalone >&2\n",
                                    "if \"%1\"==\"--help\" echo on-out\necho --standalone 1>&2\n");
    const auto help        = terminal::helpText(answering, environment);
    check(help.find("on-out") != std::string::npos);
    check(terminal::helpNames(help, "--standalone"));

    const auto givenUp = [&](const fs::path& client) {
        const auto start = std::chrono::steady_clock::now();
        check(terminal::helpText(client, environment, std::chrono::milliseconds{500}).empty());
        check(std::chrono::steady_clock::now() - start < std::chrono::seconds{10});
    };
    givenUp(script(directory, "hanging", "echo --standalone\nsleep 30\n", "echo --standalone\nping -n 30 127.0.0.1 >NUL\n"));
#if !defined(_WIN32)
    givenUp(script(directory, "silent", "echo --standalone\nexec 1>&- 2>&-\nsleep 30\n", ""));  // Closes its output and stays.
#endif
    check(terminal::helpText(directory.path / "absent", environment).find("--standalone") == std::string::npos);
    const auto here = script(directory, "here", "ls\n", "dir /b\n");  // Run in the directory the client will be in.
    check(terminal::helpText(here, environment, std::chrono::seconds{5}, directory.path).find("hanging") != std::string::npos);
#if !defined(_WIN32)
    // A process left behind holds the pipe: the help of the client, which exited, is kept.
    const auto leaving = script(directory, "leaving", "echo --standalone\nsleep 30 &\n", "");
    const auto begun   = std::chrono::steady_clock::now();
    check(terminal::helpNames(terminal::helpText(leaving, environment), "--standalone"));
    check(std::chrono::steady_clock::now() - begun < std::chrono::seconds{4});
#endif
}};

const Scenario theProbeHasTheEnvironmentOfTheClients{"The help is asked with the environment the client will have", {"app", "terminal"}, [] {
    Directory directory;
    auto      environment = terminal::currentEnvironment();
    environment["SF_PROBE"] = "of-the-client";
    const auto client       = script(directory, "environment", "echo \"$SF_PROBE\"\n", "echo %SF_PROBE%\n");
    check(terminal::helpText(client, environment).find("of-the-client") != std::string::npos);
#if defined(_WIN32)
    check(terminal::belongsToHostSession("SiliconForge_Mcp_Url"));
    checkEqual(terminal::searchPath({{"Path", "C:\\bin"}}), "C:\\bin");
#endif
}};

#if !defined(_WIN32)
// The launch line of #169 with a stand-in for the client, which answers differently without --standalone, as the real one
// hands its work to a service. No service runs here: that case is qualified by hand (docs/AGENT-MCP.md).
const Scenario aServiceStartedElsewhereIsNotJoined{"The option read in the help of a client reaches its launch line", {"app", "terminal", "mcp"}, [] {
    Directory  directory;
    const auto client = script(directory, "opencode",
                               "case \"$1\" in\n"
                               "  --help) echo '  --standalone  Run with a private server' ;;\n"
                               "  --standalone) echo \"private $SILICONFORGE_MCP_URL\" ;;\n"
                               "  *) echo 'service of another terminal' ;;\n"
                               "esac\n",
                               "");
    const terminal::AgentServer window{"http://127.0.0.1:9002/mcp/", "0123456789abcdef0123456789abcdef", "/home/someone/project"};
    const auto environment = terminal::currentEnvironment();
    const auto launch      = terminal::launchWith("opencode", window, terminal::helpText(client, environment));
    const auto run         = [&](const std::vector<std::string>& arguments) {
        std::string command = "SILICONFORGE_MCP_URL='" + launch.environment.at("SILICONFORGE_MCP_URL") + "' '" + client.string() + "'";
        for (const auto& argument : arguments)
            command += " " + argument;
        std::string output;
        if (auto* pipe = ::popen(command.c_str(), "r")) {
            char buffer[256]{};
            while (std::fgets(buffer, sizeof buffer, pipe))
                output += buffer;
            ::pclose(pipe);
        }
        return output;
    };
    checkEqual(run({}), "service of another terminal\n");  // What happened before.
    checkEqual(run(launch.arguments), "private " + window.url + "\n");
}};
#endif

const Scenario aSecondWindowIsNotOpened{"From the terminal of a window that answers, no second window is opened", {"app", "terminal", "mcp"}, [] {
    std::string asked;
    const auto  yes = [&](std::string_view url, std::string_view token) {
        asked = std::string{url} + " " + std::string{token};
        return true;
    };
    const auto no = [](std::string_view, std::string_view) { return false; };
    checkEqual(openwindow::ofTerminal("http://127.0.0.1:9002/mcp/", "0123456789abcdef", yes).value_or(""), "http://127.0.0.1:9002/mcp/");
    checkEqual(asked, "http://127.0.0.1:9002/mcp/ 0123456789abcdef");
    check(!openwindow::ofTerminal("http://127.0.0.1:9002/mcp/", "0123456789abcdef", no));  // Closed since.
    check(!openwindow::ofTerminal(nullptr, "0123456789abcdef", yes));
    check(!openwindow::ofTerminal("http://127.0.0.1:9002/mcp/", nullptr, yes));            // A token chosen for later.
    check(!openwindow::ofTerminal("", "", yes));
    check(!openwindow::answers("not a url", "0123456789abcdef"));
    // The token goes to this machine only, and a window is known by the result of its ping.
    for (const auto host : {"localhost", "127.0.0.1", "127.12.0.3", "::1"})
        check(openwindow::isLoopbackHost(host));
    for (const auto host : {"example.org", "127.example.org", "192.168.1.2", "0.0.0.0", "", "127.", "127.1", "127.999.999.999", "127.1.1.1.1",
                            "127.0.0.1.", "127.0..1"})
        check(!openwindow::isLoopbackHost(host));
    check(openwindow::isPong(R"({"jsonrpc":"2.0","id":1,"result":{}})"));
    check(!openwindow::isPong(R"({"jsonrpc":"2.0","id":1,"error":{"code":-32601,"message":"Unknown method"}})"));
    check(!openwindow::isPong("<html>another server</html>"));
}};

const Scenario onlyAnInitializationSaysAClientJoined{"Only an initialization says a client joined", {"app", "terminal", "mcp"}, [] {
    check(mcp::isInitialize(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})"));
    for (const auto body : {R"({"jsonrpc":"2.0","method":"initialize"})", R"({"jsonrpc":"2.0","method":"notifications/initialized"})",
                            R"({"jsonrpc":"2.0","id":1,"method":"server/discover"})", R"({"id":1,"method":"initialize"})",
                            R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":[]})", "not JSON"})
        check(!mcp::isInitialize(body));
}};

const Scenario eachClientIsStartedAskingBeforeItLeavesTheProject{"Each client is started with the settings under which it asks before leaving the project", {"app", "terminal"}, [] {
    const std::map<std::string, std::string> environment;
    const auto has = [](const terminal::Launch& launch, std::string_view option, std::string_view value) {
        for (std::size_t i = 0; i + 1 < launch.arguments.size(); ++i)
            if (launch.arguments[i] == option && launch.arguments[i + 1] == value)
                return true;
        return false;
    };
    terminal::Launch claude;
    checkEqual(terminal::guardWith("claude", "--permission-mode <mode> (choices: \"manual\") --settings <json>", environment, claude).mode, "ask");
    check(has(claude, "--permission-mode", "manual"));
#if defined(_WIN32)
    checkEqual(claude.arguments.size(), 2u);
#else
    check(has(claude, "--settings", R"({"sandbox":{"enabled":true}})"));
#endif
    terminal::Launch older;
    checkEqual(terminal::guardWith("claude", "--permission-mode <mode> (choices: \"default\") --settings <json>", environment, older).mode, "ask");
    check(has(older, "--permission-mode", "default"));

    terminal::Launch codex;
    checkEqual(terminal::guardWith("codex", "-s, --sandbox <MODE>\n -a, --ask-for-approval <POLICY>", environment, codex).mode, "ask");
    check(has(codex, "--sandbox", "workspace-write"));
    check(has(codex, "--ask-for-approval", "on-request"));

    terminal::Launch vibe;
    checkEqual(terminal::guardWith("vibe", "--approval-policy <NAME>", environment, vibe).mode, "ask");
    check(has(vibe, "--approval-policy", "ask"));

    // A client whose help does not name the options, or could not be read, gets none of them, and it is said.
    for (const auto* id : {"claude", "codex", "vibe", "shell"}) {
        terminal::Launch launch;
        checkEqual(terminal::guardWith(id, "  -h, --help\n", environment, launch).mode, "none");
        check(launch.arguments.empty() && launch.environment.empty());
    }
}};

#if !defined(_WIN32)
const Scenario claudeCodeAsksWhereItsSandboxCannotStart{"Claude Code is started without its sandbox where it cannot start", {"app", "terminal"}, [] {
    terminal::Launch launch;
    const auto       guard = terminal::guardWith("claude", "--permission-mode <mode> (choices: \"manual\") --settings <json>", {}, launch,
                                                 {false, "the system refuses it"});
    checkEqual(guard.mode, "ask");
    check(guard.message.contains("the system refuses it"));
    checkEqual(launch.arguments, std::vector<std::string>{"--permission-mode", "manual", "--settings", R"({"sandbox":{"enabled":false}})"});
}};
#endif

#if defined(__linux__)
const Scenario theSandboxOfClaudeCodeIsTried{"Whether the sandbox of Claude Code can start is tried, not assumed", {"app", "terminal"}, [] {
    Directory  root;
    const auto program = [&](const char* name, const std::string& body) {
        std::ofstream{root.path / name} << "#!/bin/sh\n" << body << "\n";
        fs::permissions(root.path / name, fs::perms::owner_all);
    };
    const std::map<std::string, std::string> environment{{"PATH", root.path.string()}};
    check(!terminal::claudeSandbox(environment).available);  // Neither bubblewrap nor socat.
    program("socat", "exit 0");
    program("unshare", "exit 0");
    program("bwrap", "exit 1");  // What apply-seccomp meets where the namespaces are refused.
    const auto refused = terminal::claudeSandbox(environment);
    check(!refused.available);
    check(refused.reason.contains("namespaces"));
    program("bwrap", "exit 0");
    check(terminal::claudeSandbox(environment).available);
}};
#endif

const Scenario openCodeKeepsItsConfigurationAndGetsTheRules{"OpenCode gets the permission rules beside the configuration it is given", {"app", "terminal"}, [] {
    const terminal::AgentServer server{"http://127.0.0.1:9002/mcp/", "token", ""};
    auto                        launch = terminal::launchWith("opencode", server);
    checkEqual(terminal::guardWith("opencode", "--help", {}, launch).mode, "ask");
    const auto config = nlohmann::json::parse(launch.environment.at("OPENCODE_CONFIG_CONTENT"));
    checkEqual(config.at("permission").at("bash"), "ask");
    checkEqual(config.at("permission").at("external_directory"), "ask");
    check(config.at("mcp").contains("siliconforge"));

    terminal::Launch own;
    checkEqual(terminal::guardWith("opencode", "--help", {{"OPENCODE_CONFIG_CONTENT", R"({"model":"a/b"})"}}, own).mode, "ask");
    checkEqual(nlohmann::json::parse(own.environment.at("OPENCODE_CONFIG_CONTENT")).at("model"), "a/b");

    terminal::Launch unreadable;
    checkEqual(terminal::guardWith("opencode", "--help", {{"OPENCODE_CONFIG_CONTENT", "// not plain JSON"}}, unreadable).mode, "none");
    check(!unreadable.environment.contains("OPENCODE_CONFIG_CONTENT"));  // The person's own reaches it unchanged.

    // With the server of the window, what the person gives is kept beside it, refusals included.
    auto both = terminal::launchWith("opencode", server);
    checkEqual(terminal::guardWith("opencode", "--help", {{"OPENCODE_CONFIG_CONTENT", R"({"model":"a/b","mcp":{"x":{}},"permission":{"bash":"deny"}})"}}, both).mode, "ask");
    const auto merged = nlohmann::json::parse(both.environment.at("OPENCODE_CONFIG_CONTENT"));
    checkEqual(merged.at("model"), "a/b");
    check(merged.at("mcp").contains("x") && merged.at("mcp").contains("siliconforge"));
    checkEqual(merged.at("permission").at("bash"), "deny");

    // Without the server of the window too, the service shared by the terminals is kept away from; once only with it.
    terminal::Launch alone;
    checkEqual(terminal::guardWith("opencode", "  --standalone  private server", {}, alone).mode, "ask");
    checkEqual(alone.arguments, std::vector<std::string>{"--standalone"});
    auto served = terminal::launchWith("opencode", server, "  --standalone  private server");
    (void)terminal::guardWith("opencode", "  --standalone  private server", {}, served);
    checkEqual(served.arguments, std::vector<std::string>{"--standalone"});
    terminal::Launch unknown;
    checkEqual(terminal::guardWith("opencode", "", {}, unknown).mode, "none");
    terminal::Launch shared;
    checkEqual(terminal::guardWith("opencode", "SUBCOMMANDS\n  service  Manage the background server\n", {}, shared).mode, "none");
}};

const Scenario aProjectInsideARepositoryIsNoticed{"A project directory inside a Git repository is noticed", {"app", "terminal"}, [] {
    Directory root;
    fs::create_directories(root.path / "repository" / ".git");
    fs::create_directories(root.path / "repository" / "build");
    const auto found = terminal::enclosingRepository(root.path / "repository" / "build");
    require(found.has_value());
    check(fs::equivalent(*found, root.path / "repository"));
    check(!terminal::enclosingRepository(root.path / "repository").has_value());
    fs::create_directories(root.path / "repository" / "build" / ".git");
    check(!terminal::enclosingRepository(root.path / "repository" / "build").has_value());  // A repository of its own.
}};

const Scenario openCodeRulesNeverLoosenWhatIsRefused{"The rules added for OpenCode never loosen what its configuration refuses", {"app", "terminal"}, [] {
    const auto asked = [](std::string_view given) {
        auto config = nlohmann::ordered_json::parse(given);
        check(terminal::askInOpenCode(config));
        return config;
    };
    const auto written = [&](std::string_view given) { return asked(given).at("permission").dump(); };  // Order included.
    checkEqual(written(R"({"permission":"allow"})"), R"({"*":"allow","bash":"ask","external_directory":"ask"})");
    checkEqual(written(R"({"permission":"deny"})"), R"("deny")");
    checkEqual(written(R"({"permission":{"*":"deny"}})"), R"({"*":"deny"})");
    checkEqual(written(R"({"permission":{"bash":"deny","external_directory":"deny"}})"), R"({"bash":"deny","external_directory":"deny"})");
    // The order of the patterns is kept, since the last match wins: only what was allowed is asked.
    checkEqual(written(R"({"permission":{"bash":{"rm *":"deny","*":"allow","git push *":"deny"},"external_directory":"deny"}})"),
               R"({"external_directory":"deny","bash":{"rm *":"deny","*":"ask","git push *":"deny"}})");
    // An entry for every action that came after is not undone, nor left to allow.
    checkEqual(written(R"({"permission":{"bash":"deny","*":"allow"}})"), R"({"*":"allow","bash":"ask","external_directory":"ask"})");
    checkEqual(written(R"({"permission":{"bash":"allow","*":"deny"}})"), R"({"bash":"allow","*":"deny"})");

    const auto rules = asked(R"({"permissions":[{"action":"*","resource":"*","effect":"deny"},{"action":"shell","resource":"git *","effect":"allow"}]})").at("permissions");
    // After the two given: for the shell the question, the refusal, then the exception turned into a question.
    requireEqual(rules.size(), 7u);
    checkEqual(rules[2].dump(), R"({"action":"shell","resource":"*","effect":"ask"})");
    checkEqual(rules[3].dump(), R"({"action":"shell","resource":"*","effect":"deny"})");
    checkEqual(rules[4].dump(), R"({"action":"shell","resource":"git *","effect":"ask"})");
    checkEqual(rules[6].dump(), R"({"action":"external_directory","resource":"*","effect":"deny"})");
    auto unexpected = nlohmann::ordered_json::parse(R"({"permission":3})");
    check(!terminal::askInOpenCode(unexpected));
}};


// The writes of the Shell (#173). The shell is confined by the system (Landlock, Seatbelt), not by a client: what it does
// is checked with a real shell, wherever the system confines; on Windows it is said that nothing does.
#if !defined(_WIN32)
namespace {

/// Runs `script` with sh in `directory`, confined to `project`, and returns its exit status. `declined` runs it as is.
int runConfined(const fs::path& project, const std::string& script, bool declined = false) {
    const std::map<std::string, std::string> environment{{"TMPDIR", ""}};
    std::vector<std::string>                 argv{"/bin/sh", "-c", script};
    if (!declined)
        argv = confinement::command(std::move(argv), project, SILICONFORGE_APP, environment);
    std::vector<char*> raw;
    for (auto& word : argv)
        raw.push_back(word.data());
    raw.push_back(nullptr);
    const auto child = ::fork();
    if (child == 0) {
        if (::chdir(project.c_str()) != 0)
            ::_exit(125);
        ::execv(raw[0], raw.data());
        ::_exit(127);
    }
    int status = 0;
    ::waitpid(child, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/// A directory the shell has no reason to write to: not under the temporary directories, which it may. The directory of the
/// test (the build), or the home of the person.
fs::path outsideDirectory() {
    const auto base = fs::current_path();
    const auto text = base.string();
    const bool temporary = text.starts_with("/tmp") || text.starts_with("/var/tmp") || text.starts_with("/private/var/folders") || text.starts_with("/private/tmp");
    const auto* home = std::getenv("HOME");
    return (temporary && home ? fs::path{home} : base) / std::format("siliconforge-outside-{:x}", std::random_device{}());
}

}  // namespace
#endif

const Scenario theShellIsConfinedToTheProject{"The system keeps the Shell from writing outside the project", {"app", "terminal"}, [] {
#if defined(_WIN32)
    const auto support = confinement::support();
    check(!support.available);
    const std::vector<std::string> argv{"cmd.exe"};
    checkEqual(confinement::command(argv, fs::temp_directory_path(), "siliconforge", {}), argv);
    checkEqual(terminal::shellGuard(support, false).mode, "none");
#else
    const auto support = confinement::support();
    if (!support.available) {
        checkEqual(terminal::shellGuard(support, false).mode, "none");  // Said, not hidden.
        return;
    }
    Directory project;
    const auto outside = outsideDirectory();
    fs::create_directories(outside);
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code error; fs::remove_all(path, error); }
    } cleanup{outside};
    const auto elsewhere = outside.string();
    { std::ofstream{outside / "existing"} << "kept\n"; }

    // In the project, and in its sub-directories, it writes.
    checkEqual(runConfined(project.path, "echo ok > inside.txt && mkdir sub && echo ok > sub/deeper.txt && rm inside.txt"), 0);
    check(fs::exists(project.path / "sub" / "deeper.txt"));
    // The temporary directories are the shell's too.
    checkEqual(runConfined(project.path, "t=$(mktemp) && echo ok > \"$t\" && rm \"$t\""), 0);
    // Outside: a relative path, an absolute one, a symbolic link in the project, a child process, a removal, a move.
    check(runConfined(project.path, "echo no > '" + elsewhere + "/absolute.txt'") != 0);
    check(runConfined(project.path, "echo no > ../../../../../../../.." + elsewhere + "/relative.txt") != 0);
    check(runConfined(project.path, "ln -s '" + elsewhere + "' link && echo no > link/through.txt") != 0);
    check(runConfined(project.path, "sh -c \"sh -c 'echo no > " + elsewhere + "/child.txt'\"") != 0);
    check(runConfined(project.path, "rm '" + elsewhere + "/existing'") != 0);
    check(runConfined(project.path, "echo moved > inside2.txt && mv inside2.txt '" + elsewhere + "/moved.txt'") != 0);
    check(runConfined(project.path, "echo no >> '" + elsewhere + "/existing'") != 0);
    check(runConfined(project.path, "mkdir '" + elsewhere + "/dir'") != 0);
    for (const auto* name : {"absolute.txt", "relative.txt", "child.txt", "moved.txt", "dir"})
        check(!fs::exists(outside / name));
    check(!fs::exists(outside / "through.txt"));
    check(fs::exists(outside / "existing"));
    // Reading is not limited.
    checkEqual(runConfined(project.path, "cat '" + elsewhere + "/existing' > /dev/null"), 0);
    // Turned off by the person, the same write goes through: the guard says so.
    checkEqual(runConfined(project.path, "echo free > '" + elsewhere + "/free.txt'", true), 0);
    {
        // Mistral Vibe is confined too, with its own directory added (#223).
        const confinement::Support yes{true, ""};
        terminal::Launch           launch;
        const auto                 guard = terminal::confineVibe({"ask", "asks"}, yes, false, {{"HOME", "/home/someone"}, {"SILICONFORGE_TERMINAL_WRITABLE", "/cache"}}, launch);
        checkEqual(guard.mode, "confined");
        checkEqual(launch.environment.at("SILICONFORGE_TERMINAL_WRITABLE"), "/cache:/home/someone/.vibe");
        terminal::Launch other;
        checkEqual(terminal::confineVibe({"ask", "asks"}, yes, false, {{"VIBE_HOME", "/v"}, {"HOME", "/h"}}, other).mode, "confined");
        checkEqual(other.environment.at("SILICONFORGE_TERMINAL_WRITABLE"), "/v");
        terminal::Launch unchanged;
        checkEqual(terminal::confineVibe({"ask", "asks"}, yes, true, {}, unchanged).mode, "ask");
        checkEqual(terminal::confineVibe({"ask", "asks"}, {false, "no Landlock"}, false, {}, unchanged).mode, "ask");
        check(unchanged.environment.empty());
    }
    checkEqual(terminal::shellGuard(support, true).mode, "none");
    checkEqual(terminal::shellGuard(support, false).mode, "confined");
#endif
}};

const Scenario theShellOfTheTerminalIsLaunchedConfined{"The Shell of the terminal is launched through the confinement, and says so", {"app", "terminal"}, [] {
    const auto support = confinement::support();
    const std::vector<std::string> argv{"/bin/sh"};
    const auto wrapped = confinement::command(argv, "/work/project", "/opt/siliconforge", {});
    if (!support.available)
        checkEqual(wrapped, argv);
#if defined(__linux__)
    else
        checkEqual(wrapped, (std::vector<std::string>{"/opt/siliconforge", "--confine-exec", "/work/project", "--", "/bin/sh"}));
#elif defined(__APPLE__)
    else {
        requireEqual(wrapped.size(), 4u);
        checkEqual(wrapped[0], "/usr/bin/sandbox-exec");
        check(wrapped[2].contains("(deny file-write*)") && wrapped[2].contains("/work/project"));
    }
#endif
    // A path with a quote cannot leave the profile.
    check(confinement::detail::seatbeltString("a\"b\\c") == "\"a\\\"b\\\\c\"");
}};
