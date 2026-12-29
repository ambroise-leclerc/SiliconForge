// The commands of a project and the toolchain of the machine (#346, ADR 0014 decision 7): a command is run to its end
// in a directory, within a time and an output limit; the synthesis programs are found in the PATH, or in an unpacked
// OSS CAD Suite that a variable names.

#include "../../apps/siliconforge/Toolchain.hpp"

#include <webfront/testing/Bdd.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <string>

using namespace webfront::bdd;

using namespace siliconforge;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {
/// A directory of its own, removed with the test.
struct Folder {
    fs::path path{fs::temp_directory_path() / std::format("siliconforge-build-{:x}", std::random_device{}())};
    Folder() { fs::create_directories(path); }
    ~Folder() {
        std::error_code error;
        fs::remove_all(path, error);
    }
};

/// A program of that name in `directory` that prints `text`: a script the shell of the system runs.
void program(const fs::path& directory, const std::string& name, const std::string& text) {
    fs::create_directories(directory);
#if defined(_WIN32)
    std::ofstream{directory / (name + ".cmd")} << "@echo off\r\necho " << text << "\r\n";
#else
    const auto file = directory / name;
    std::ofstream{file} << "#!/bin/sh\necho '" << text << "'\n";
    fs::permissions(file, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read | fs::perms::others_exec);
#endif
}

/// The environment of the tests with `directory` alone as its PATH, and no suite named: what the machine has installed
/// is not found. The programs of the tests are scripts made of what the shell has built in.
std::map<std::string, std::string> environmentWith(const fs::path& directory) {
    auto environment = app::terminal::currentEnvironment();
    for (auto it = environment.begin(); it != environment.end();)
        it = app::terminal::variableName(it->first) == "PATH" || app::terminal::variableName(it->first) == app::terminal::variableName(app::toolchain::suiteVariable)
                 ? environment.erase(it) : std::next(it);
    environment["PATH"] = directory.string();
    return environment;
}
}  // namespace

const Scenario aCommandOfAProjectIsRunToItsEnd{"A command of a project is run to its end, in its directory, within its limits", {"app", "build", "process"}, [] {
    Folder     folder;
    const auto environment = app::terminal::currentEnvironment();

    then("what it prints on both streams is read as one text, and its exit code is kept", [&] {
        const auto ran = app::process::shell("echo out && echo err 1>&2", folder.path, environment, 20s, 4096);
        require(ran.started);
        check(!ran.timedOut);
        checkEqual(ran.exitCode, 0);
        check(ran.output.contains("out"));
        check(ran.output.contains("err"));
        check(!ran.truncated);
        const auto failed = app::process::shell("exit 3", folder.path, environment, 20s, 4096);
        require(failed.started);
        checkEqual(failed.exitCode, 3);
    });
    then("it runs in the directory it is given", [&] {
        { std::ofstream{folder.path / "here.txt"} << "found"; }
#if defined(_WIN32)
        const auto ran = app::process::shell("type here.txt", folder.path, environment, 20s, 4096);
#else
        const auto ran = app::process::shell("cat here.txt", folder.path, environment, 20s, 4096);
#endif
        checkEqual(ran.exitCode, 0);
        check(ran.output.contains("found"));
    });
    then("quotes reach the program as they are written", [&] {
        program(folder.path / "bin", "show", "ran");
        const auto ran = app::process::shell("\"" + (folder.path / "bin" / "show").string() + "\" \"one two\"", folder.path, environment, 20s, 4096);
        checkEqual(ran.exitCode, 0);
        check(ran.output.contains("ran"));
    });
    then("a program is run by its path, with its arguments as they are, whatever the directory holds", [&] {
#if defined(_WIN32)
        // A program of the same name in the directory the command runs in: the interpreter would find it first.
        program(folder.path, "show", "the wrong one");
        const auto shown = folder.path / "bin" / "show.cmd";
#else
        const auto shown = folder.path / "bin" / "show";
#endif
        program(folder.path / "bin", "show", "the right one");
#if defined(_WIN32)
        // The programs of these tests are batch scripts: plain arguments, and none the interpreter would read.
        const auto ran = app::process::run(shown, {"-V", "word"}, folder.path, environment, 20s, 4096);
        check(!app::process::run(shown, {"a & b"}, folder.path, environment, 20s, 4096).started);
        check(!app::process::run(shown, {"%PATH%"}, folder.path, environment, 20s, 4096).started);
        check(!app::process::run(shown, {"one two"}, folder.path, environment, 20s, 4096).started);  // It would reach the script as two
#else
        const auto ran = app::process::run(shown, {"$HOME", "`echo no`", "a \"quoted\" word"}, folder.path, environment, 20s, 4096);
#endif
        require(ran.started);
        checkEqual(ran.exitCode, 0);
        check(ran.output.contains("the right one"));
        check(!ran.output.contains("the wrong one"));
        const auto missing = app::process::run(folder.path / "bin" / "nothing-here", {}, folder.path, environment, 20s, 4096);
        check(!missing.started);
    });
    then("a command that is not one fails, and is said to have started: the shell ran", [&] {
        const auto ran = app::process::shell("siliconforge-no-such-program-at-all", folder.path, environment, 20s, 4096);
        require(ran.started);
        check(ran.exitCode != 0);
        check(!ran.output.empty());  // What the shell says of it
    });
    then("its output is kept up to the limit, and what is beyond is counted as cut", [&] {
        const auto ran = app::process::shell("echo 0123456789012345678901234567890123456789", folder.path, environment, 20s, 16);
        checkEqual(ran.exitCode, 0);
        checkEqual(ran.output, std::string{"0123456789012345"});
        check(ran.truncated);
    });
    then("a command that does not end is ended at its time limit, with what it started", [&] {
#if defined(_WIN32)
        const std::string waits = "ping -n 30 127.0.0.1 >nul";
#else
        const std::string waits = "sleep 30";
#endif
        const auto before = std::chrono::steady_clock::now();
        const auto ran    = app::process::shell(waits, folder.path, environment, 300ms, 4096);
        const auto lasted = std::chrono::steady_clock::now() - before;
        require(ran.started);
        check(ran.timedOut);
        check(lasted < 10s);
    });
}};

const Scenario theToolchainOfTheMachineIsFound{"The synthesis programs are found in the PATH, and the missing ones are said", {"app", "build", "toolchain"}, [] {
    Folder folder;
    given("a PATH without any of them", [&] {
        const auto found = app::toolchain::discover(environmentWith(folder.path / "empty"));
        then("nothing can be built, and each program is listed as missing with what it is for", [&] {
            check(!found.ready());
            const auto shown = found.toJson();
            checkEqual(shown.at("ready"), false);
            check(shown.at("suite").is_null());
            check(shown.at("problem").is_null());
            checkEqual(shown.at("suiteVariable"), "SILICONFORGE_OSS_CAD_SUITE");
            require(shown.at("tools").size() == 6);
            checkEqual(shown.at("tools")[0].at("name"), "yosys");
            checkEqual(shown.at("tools")[0].at("needed"), true);
            checkEqual(shown.at("tools")[0].at("found"), false);
            check(shown.at("tools")[0].at("path").is_null());
            check(!shown.at("tools")[0].at("role").get<std::string>().empty());
        });
    });
    given("Yosys in the PATH", [&] {
        program(folder.path / "tools", "yosys", "Yosys 0.99 (test)");
        const auto found = app::toolchain::discover(environmentWith(folder.path / "tools"));
        then("a design can be synthesized, and Yosys says its version", [&] {
            check(found.ready());
            const auto& yosys = found.tools.front();
            require(yosys.path.has_value());
            checkEqual(yosys.version, std::string{"Yosys 0.99 (test)"});
            check(!found.tools[1].path.has_value());  // nextpnr is not needed to run a design
            checkEqual(found.toJson().at("tools")[0].at("found"), true);
        });
    });
    given("an unpacked suite that is not in the PATH, named by its variable", [&] {
        program(folder.path / "suite" / "bin", "yosys", "Yosys 1.0 (suite)");
        fs::create_directories(folder.path / "suite" / "lib");
        auto environment = environmentWith(folder.path / "empty");
        environment[std::string{app::toolchain::suiteVariable}] = (folder.path / "suite").string();
        const auto found = app::toolchain::discover(environment);
        then("its programs are found, and its bin and lib come first in the PATH the commands are run with", [&] {
            check(found.ready());
            require(found.suite.has_value());
            checkEqual(found.tools.front().version, std::string{"Yosys 1.0 (suite)"});
            const auto path = app::terminal::searchPath(found.environment);
            check(path.starts_with((folder.path / "suite" / "bin").string()));
            check(path.contains((folder.path / "suite" / "lib").string()));
            // A command of a project then runs it by its name.
            const auto ran = app::process::shell("yosys -V", folder.path, found.environment, 20s, 4096);
            checkEqual(ran.exitCode, 0);
            check(ran.output.contains("Yosys 1.0 (suite)"));
        });
    });
    given("a variable that names no suite", [&] {
        auto environment = environmentWith(folder.path / "empty");
        environment[std::string{app::toolchain::suiteVariable}] = (folder.path / "nothing").string();
        const auto found = app::toolchain::discover(environment);
        then("it is said, and nothing is found", [&] {
            check(!found.ready());
            check(!found.suite.has_value());
            check(found.problem.contains("no bin directory"));
            check(found.toJson().at("problem").is_string());
        });
    });
}};
