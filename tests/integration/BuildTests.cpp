// The commands of a project and the toolchain of the machine (#346, ADR 0014 decision 7): a command is run to its end
// in a directory, within a time and an output limit; the synthesis programs are found in the PATH, or in an unpacked
// OSS CAD Suite that a variable names.

#include "../../apps/siliconforge/Build.hpp"
#include "../../apps/siliconforge/GowinProject.hpp"
#include "../../apps/siliconforge/Toolchain.hpp"

#include <webfront/testing/Bdd.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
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

/// The environment of the tests with `directory` alone as its PATH, and neither a suite nor a GHDL named: what the machine has installed
/// is not found. The programs of the tests are scripts made of what the shell has built in.
std::map<std::string, std::string> environmentWith(const fs::path& directory) {
    auto environment = app::terminal::currentEnvironment();
    std::erase_if(environment, [](const auto& variable) {
        const auto name = app::terminal::variableName(variable.first);
        return name == "PATH" || name == app::terminal::variableName(app::toolchain::suiteVariable) || name == app::terminal::variableName(app::toolchain::ghdlVariable);
    });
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
    given("an unpacked GHDL beside the suite, named by its own variable", [&] {
        program(folder.path / "suite" / "bin", "yosys", "Yosys 1.0 (suite)");
        program(folder.path / "ghdl" / "bin", "ghdl", "GHDL 1.0 (release)");
        auto environment = environmentWith(folder.path / "empty");
        environment[std::string{app::toolchain::suiteVariable}] = (folder.path / "suite").string();
        environment[std::string{app::toolchain::ghdlVariable}]  = (folder.path / "ghdl").string();
        then("both are found, the programs of the suite ahead of those of GHDL, and the commands of a project run it", [&] {
            const auto found = app::toolchain::discover(environment);
            check(found.problem.empty());
            check(found.tools.front().path.has_value());
            check(found.tools.back().name == "ghdl" && found.tools.back().path.has_value());
            const auto path = *app::terminal::findVariable(found.environment, "PATH");
            check(path.find((folder.path / "suite" / "bin").string()) < path.find((folder.path / "ghdl" / "bin").string()));
            check(app::process::shell("ghdl --version", folder.path, found.environment, 20s, 4096).output.contains("GHDL 1.0 (release)"));
        });
        then("a suite that has a GHDL runs its own", [&] {
            program(folder.path / "suite" / "bin", "ghdl", "GHDL 2.0 (suite)");
            const auto found = app::toolchain::discover(environment);
            check(app::process::shell("ghdl --version", folder.path, found.environment, 20s, 4096).output.contains("GHDL 2.0 (suite)"));
        });
        then("a variable that names no GHDL is said, beside one that names no suite", [&] {
            environment[std::string{app::toolchain::ghdlVariable}]  = (folder.path / "nothing").string();
            environment[std::string{app::toolchain::suiteVariable}] = (folder.path / "nothing").string();
            const auto found = app::toolchain::discover(environment);
            check(found.problem.contains("SILICONFORGE_GHDL names"));
            check(found.problem.contains("SILICONFORGE_OSS_CAD_SUITE names"));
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

const Scenario theMessagesOfTheToolsAreDiagnostics{"The messages of the synthesis tools that name a place are read as diagnostics", {"app", "build", "diagnostics"}, [] {
    using app::build::diagnosticsOf;
    then("Yosys: an error and a warning with their file and line, an error and a warning without a place", [&] {
        // As Yosys 0.72 prints them.
        const auto found = diagnosticsOf("rtl/syntax.v:2: ERROR: syntax error, unexpected ';'\n"
                                         "rtl/sem.v:4: Warning: Identifier `\\c' is implicitly declared.\r\n"
                                         "ERROR: Module `\\sub' referenced in module `\\top' in cell `\\u' is not part of the design.\n"
                                         "Warning: Latch inferred for signal `\\top.\\b' from process `\\top.$rtl/latch.v:2$proc$1': $auto$proc_dlatch.cc:690:proc_dlatch$15\n");
        require(found.size() == 4);
        checkEqual(found[0].file, std::string{"rtl/syntax.v"});
        checkEqual(found[0].line, 2);
        checkEqual(found[0].column, 0);
        checkEqual(found[0].severity, std::string{"error"});
        checkEqual(found[0].message, std::string{"syntax error, unexpected ';'"});
        checkEqual(found[1].file, std::string{"rtl/sem.v"});
        checkEqual(found[1].line, 4);
        checkEqual(found[1].severity, std::string{"warning"});
        checkEqual(found[1].message, std::string{"Identifier `\\c' is implicitly declared."});  // The carriage return is not kept
        check(found[2].file.empty());
        checkEqual(found[2].line, 0);
        checkEqual(found[2].severity, std::string{"error"});
        check(found[2].message.starts_with("Module `\\sub'"));
        check(found[3].file.empty());  // The place inside the message is that of a process, not of the message
        checkEqual(found[3].severity, std::string{"warning"});
    });
    then("what GHDL 7 prints through its Yosys plugin for a source that is not VHDL is read with its place", [&] {
        // As printed on 2026-12-30 by `yosys -m ghdl -p "ghdl --std=08 bad.vhd -e blink"` (OSS CAD Suite for Linux):
        // no blank between the place and "error:", the line and a caret under it, then the word of Yosys.
        const auto found = diagnosticsOf("bad.vhd:1:1:error: missing entity, architecture, package or configuration\n"
                                         "broken := \n"
                                         "^\n"
                                         "ERROR: vhdl import failed.\n");
        require(found.size() == 2);
        checkEqual(found[0].file, std::string{"bad.vhd"});
        checkEqual(found[0].line, 1);
        checkEqual(found[0].column, 1);
        checkEqual(found[0].severity, std::string{"error"});
        checkEqual(found[0].message, std::string{"missing entity, architecture, package or configuration"});
        check(found[1].file.empty());
        checkEqual(found[1].message, std::string{"vhdl import failed."});
    });
    then("Icarus Verilog and GHDL: a syntax error, an error, a column", [&] {
        const auto found = diagnosticsOf("rtl/syntax.v:2: syntax error\n"
                                         "rtl/syntax.v:2: error: Syntax error in continuous assignment\n"
                                         "2 error(s) during elaboration.\n"
                                         "rtl/top.vhd:12:5: error: no declaration for \"clk\"\n"
                                         "rtl/top.vhd:14:9: warning: unused signal\n");
        require(found.size() == 4);
        checkEqual(found[0].message, std::string{"syntax error"});
        checkEqual(found[0].severity, std::string{"error"});
        checkEqual(found[1].message, std::string{"Syntax error in continuous assignment"});
        checkEqual(found[2].file, std::string{"rtl/top.vhd"});
        checkEqual(found[2].line, 12);
        checkEqual(found[2].column, 5);
        checkEqual(found[3].severity, std::string{"warning"});
        checkEqual(found[3].column, 9);
        // With a column, a message that is called nothing is an error, a remark is left out, and a blank after the
        // place is not needed.
        const auto bare = diagnosticsOf("rtl/top.vhd:12:5: no declaration for \"clk\"\n"
                                        "rtl/top.vhd:12:5: note: declared here\n"
                                        "rtl/top.vhd:14:9:warning: unused signal\n"
                                        "rtl/top.vhd:20: analysing\n");
        require(bare.size() == 2);
        checkEqual(bare[0].severity, std::string{"error"});
        checkEqual(bare[0].message, std::string{"no declaration for \"clk\""});
        checkEqual(bare[0].column, 5);
        checkEqual(bare[1].severity, std::string{"warning"});
        checkEqual(bare[1].message, std::string{"unused signal"});
    });
    then("a file named with its drive keeps it, and what is no message is left out", [&] {
        const auto found = diagnosticsOf("C:\\work\\rtl\\top.v:7: ERROR: something\n"
                                         "Executing Verilog-2005 frontend: rtl/top.v\n"
                                         "12:30: nothing\n"
                                         "\n");
        require(found.size() == 1);
        checkEqual(found[0].file, std::string{"C:\\work\\rtl\\top.v"});
        checkEqual(found[0].line, 7);
        checkEqual(found[0].toJson().at("message"), "something");
    });
}};

const Scenario theCommandsOfABuildRunInOrder{"The commands of a build run in order, and stop at the first that fails", {"app", "build", "process"}, [] {
    Folder     folder;
    const auto environment = app::terminal::currentEnvironment();
    then("each one that ran is kept with what it printed and how it ended", [&] {
        const auto outcome = app::build::run({"echo first", "echo rtl/top.v:3: Warning: unused wire", "exit 4", "echo never"}, folder.path, environment);
        require(outcome.steps.size() == 3);
        check(outcome.steps[0].ok());
        check(outcome.steps[0].result.output.contains("first"));
        check(!outcome.steps[2].ok());
        checkEqual(outcome.steps[2].result.exitCode, 4);
        check(!outcome.ok(4));
        // The message of the second command is a diagnostic of the build.
        require(outcome.diagnostics.size() == 1);
        checkEqual(outcome.diagnostics[0].file, std::string{"rtl/top.v"});
        checkEqual(outcome.diagnostics[0].line, 3);
        const auto shown = outcome.steps[2].toJson();
        checkEqual(shown.at("command"), "exit 4");
        checkEqual(shown.at("exitCode"), 4);
        checkEqual(shown.at("timedOut"), false);
    });
    then("a build whose commands all end well is one that succeeded", [&] {
        const auto outcome = app::build::run({"echo one", "echo two"}, folder.path, environment);
        check(outcome.ok(2));
        check(!outcome.ok(3));  // Not every command of the manifest
    });
    then("a build asked to stop ends the command that runs, with no other after it", [&] {
#if defined(_WIN32)
        const std::string waits = "ping -n 30 127.0.0.1 >nul";
#else
        const std::string waits = "sleep 30";
#endif
        // Asked a little after the second command started: the first one ran to its end.
        const auto began   = std::chrono::steady_clock::now();
        const auto outcome = app::build::run({"echo first", waits, "echo never"}, folder.path, environment, 20s, [&] {
            return std::chrono::steady_clock::now() - began > 400ms;
        });
        const auto lasted = std::chrono::steady_clock::now() - began;
        require(outcome.steps.size() == 2);
        check(outcome.steps[0].ok());
        check(outcome.steps[1].result.stopped);
        check(!outcome.steps[1].result.timedOut);
        check(!outcome.steps[1].ok());
        checkEqual(outcome.steps[1].toJson().at("stopped"), true);
        check(outcome.stopped());
        check(!outcome.ok(3));
        check(lasted < 10s);
        // Asked before anything ran: nothing runs.
        const auto none = app::build::run({"echo first"}, folder.path, environment, 20s, [] { return true; });
        check(none.steps.empty());
        check(none.stopped());
        // Never asked: as without it.
        const auto all = app::build::run({"echo first", "echo second"}, folder.path, environment, 20s, [] { return false; });
        check(all.ok(2));
        check(!all.stopped());
        checkEqual(all.steps[0].toJson().at("stopped"), false);
    });
    then("a command that does not end is ended, and the build fails there", [&] {
#if defined(_WIN32)
        const std::string waits = "ping -n 30 127.0.0.1 >nul";
#else
        const std::string waits = "sleep 30";
#endif
        const auto outcome = app::build::run({waits, "echo never"}, folder.path, environment, 300ms);
        require(outcome.steps.size() == 1);
        check(outcome.steps[0].result.timedOut);
        check(!outcome.steps[0].result.stopped);  // Its time limit ended it, not a request to stop
        check(!outcome.stopped());
        check(!outcome.ok(2));
    });
}};

const Scenario theEndOfATextIsCutAtACharacter{"The end of a text is cut where a character starts", {"app", "build"}, [] {
    using app::build::tail;
    checkEqual(tail("short", 10), std::string{"short"});
    checkEqual(tail("0123456789", 4), std::string{"6789"});
    // "é" is two bytes (C3 A9), "€" three (E2 82 AC): a cut that falls inside one starts at the next character.
    const std::string accents = "a\xC3\xA9\xC3\xA9\xC3\xA9";  // a é é é
    checkEqual(tail(accents, 4), std::string{"\xC3\xA9\xC3\xA9"});
    checkEqual(tail(accents, 3), std::string{"\xC3\xA9"});  // The third byte from the end is the second half of an é
    checkEqual(tail(accents, 1), std::string{});            // Only half a character would be left
    const std::string euros = "\xE2\x82\xAC\xE2\x82\xAC";
    checkEqual(tail(euros, 5), std::string{"\xE2\x82\xAC"});
    checkEqual(tail(euros, 4), std::string{"\xE2\x82\xAC"});
    // What is kept is text a JSON document takes as it is.
    check(nlohmann::json(tail(std::string(3000, 'x') + accents + euros, 9)).dump().size() > 2);
}};

const Scenario whatADesignUsesOfAChipIsReadFromTheReportOfYosys{"What a design uses of a chip is read from the report of Yosys, and compared with what the chip holds", {"app", "build", "usage"}, [] {
    using app::build::usageOf;
    const auto data = [](const char* name) {
        std::ifstream file{fs::path{SILICONFORGE_SOURCE_DIR} / "tests" / "data" / "fpga" / "usage" / name, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{file}, {}};
    };
    // What fpgas/gw1nsr-4c.json says the chip of a Tang Nano 4K holds.
    const auto holds = nlohmann::json::parse(R"({"luts": 4608, "registers": 3456, "blockRams": 10, "plls": 2})");
    const auto used = [](const app::build::Usage& usage, std::string_view name) {
        const auto found = std::ranges::find(usage.resources, name, &app::build::Usage::Resource::name);
        return found == usage.resources.end() ? std::uint64_t{0} - 1 : found->used;
    };

    then("the blinking design: 24 adders and 2 tables are 26 LUTs, 24 flip-flops, no memory", [&] {
        const auto usage = usageOf(data("blink.json"), "gowin.gw1ns-4", holds);
        require(usage.has_value());
        checkEqual(usage->cells.at("ALU"), std::uint64_t{24});
        checkEqual(usage->cells.at("DFFR"), std::uint64_t{24});
        checkEqual(usage->cells.at("IBUF"), std::uint64_t{2});
        checkEqual(used(*usage, "luts"), std::uint64_t{26});
        checkEqual(used(*usage, "registers"), std::uint64_t{24});
        checkEqual(used(*usage, "blockRams"), std::uint64_t{0});
        checkEqual(used(*usage, "plls"), std::uint64_t{0});
        const auto shown = usage->toJson();
        check(shown.at("resources")[0] == nlohmann::json({{"name", "luts"}, {"used", 26}, {"available", 4608}, {"over", false}}));
        checkEqual(shown.at("cells").at("LUT1"), 2);
    });
    then("a memory of 1024 bytes is a block RAM", [&] {
        const auto usage = usageOf(data("ram.json"), "gowin.gw1n-9", holds);
        require(usage.has_value());
        checkEqual(used(*usage, "blockRams"), std::uint64_t{1});
        checkEqual(used(*usage, "registers"), std::uint64_t{8});
        checkEqual(used(*usage, "luts"), std::uint64_t{9});
    });
    then("a design that takes more than the chip holds is said to", [&] {
        const auto usage = usageOf(R"({"design": {"num_cells_by_type": {"LUT4": 5000, "DFFE": 3456, "SDPB": 11, "rPLL": 1, "MUX2_LUT5": 900}}})", "gowin.gw1ns-4", holds);
        require(usage.has_value());
        const auto shown = usage->toJson().at("resources");
        checkEqual(shown[0].at("over"), true);   // 5000 tables for 4608
        checkEqual(shown[1].at("over"), false);  // Just what it holds
        checkEqual(shown[2].at("over"), true);
        checkEqual(shown[3].at("used"), 1);
        checkEqual(usage->cells.at("MUX2_LUT5"), std::uint64_t{900});  // Listed, and counted as no table
    });
    then("without a chip, or for a family whose cells are not known, the cells are all there is to say", [&] {
        const auto bare = usageOf(data("blink.json"), "", nlohmann::json::object());
        require(bare.has_value());
        check(bare->resources.empty());
        checkEqual(bare->cells.size(), std::size_t{7});
        // A Gowin chip whose description counts nothing: what is used is said, with nothing to compare it with.
        const auto uncounted = usageOf(data("blink.json"), "gowin.gw1ns-4", nlohmann::json::object());
        require(uncounted.has_value());
        check(uncounted->toJson().at("resources")[0] == nlohmann::json({{"name", "luts"}, {"used", 26}, {"available", nullptr}, {"over", false}}));
    });
    then("a report of one module without a total is read from that module", [&] {
        const auto usage = usageOf(R"({"modules": {"\\top": {"num_cells_by_type": {"LUT2": 3}}}})", "gowin.gw1ns-4", holds);
        require(usage.has_value());
        checkEqual(used(*usage, "luts"), std::uint64_t{3});
    });
    then("what is not a report is said, not read", [&] {
        check(!usageOf("not json", "gowin.gw1ns-4", holds).has_value());
        check(!usageOf("[1, 2]", "gowin.gw1ns-4", holds).has_value());
        check(usageOf(R"({"modules": {"a": {}, "b": {}}})", "gowin.gw1ns-4", holds).error().contains("num_cells_by_type"));
        check(usageOf(R"({"design": {"num_cells_by_type": {"LUT4": -1}}})", "gowin.gw1ns-4", holds).error().contains("LUT4"));
        check(usageOf(R"({"design": {"num_cells_by_type": {"LUT4": "many"}}})", "gowin.gw1ns-4", holds).error().contains("LUT4"));
        check(!usageOf(R"({"design": {"num_cells_by_type": [1]}})", "gowin.gw1ns-4", holds).has_value());
    });
}};

const Scenario whatPlaceAndRouteSaysOfADesignIsReadFromTheReportOfNextpnr{"What place and route says of a design is read from the report of nextpnr", {"app", "build", "timing"}, [] {
    using app::build::timingOf;
    const auto data = [](const char* name) {
        std::ifstream file{fs::path{SILICONFORGE_SOURCE_DIR} / "tests" / "data" / "fpga" / "timing" / name, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{file}, {}};
    };
    const auto placed = [](const app::build::Timing& timing, std::string_view name) {
        const auto found = std::ranges::find(timing.placed, name, &app::build::Usage::Resource::name);
        return found == timing.placed.end() ? nlohmann::json(nullptr) : nlohmann::json{{"used", found->used}, {"available", found->available.value_or(0)}};
    };

    then("the blinking design on a Tang Nano 4K: its clock reaches 198 MHz for the 27 asked, and takes 26 adders and 24 flip-flops", [&] {
        const auto timing = timingOf(data("blink-tang-nano-4k.json"));
        require(timing.has_value());
        require(timing->clocks.size() == 1);
        checkEqual(timing->clocks[0].name, std::string{"clk_IBUF_I_O"});
        check(timing->clocks[0].achieved > 198.5 && timing->clocks[0].achieved < 198.6);
        check(timing->clocks[0].constraint == 27.0);
        check(timing->clocks[0].met());
        check(placed(*timing, "ALU") == nlohmann::json({{"used", 26}, {"available", 3456}}));
        check(placed(*timing, "DFF") == nlohmann::json({{"used", 24}, {"available", 3456}}));
        check(placed(*timing, "IOB") == nlohmann::json({{"used", 3}, {"available", 39}}));
        check(placed(*timing, "BSRAM").is_null());  // None is used: not listed
        const auto shown = timing->toJson();
        checkEqual(shown.at("clocks")[0].at("met"), true);
        checkEqual(shown.at("clocks")[0].at("constraint"), 27.0);
        check(std::ranges::is_sorted(timing->placed, {}, &app::build::Usage::Resource::name));
    });
    then("the same design on a Tang Nano 9K has more of everything", [&] {
        const auto timing = timingOf(data("blink-tang-nano-9k.json"));
        require(timing.has_value());
        check(placed(*timing, "DFF") == nlohmann::json({{"used", 24}, {"available", 6480}}));
        check(placed(*timing, "IOB") == nlohmann::json({{"used", 3}, {"available", 71}}));
    });
    then("a clock that does not reach what was asked for is said not to; one that was asked nothing holds", [&] {
        const auto timing = timingOf(R"({"fmax": {"fast": {"achieved": 81.3, "constraint": 100}, "free": {"achieved": 40.5}, "just": {"achieved": 27, "constraint": 27}},
                                         "utilization": {"LUT4": {"used": 5000, "available": 4608}, "DFF": {"used": 0, "available": 3456}}})");
        require(timing.has_value());
        const auto shown = timing->toJson();
        check(shown.at("clocks")[0] == nlohmann::json({{"name", "fast"}, {"achieved", 81.3}, {"constraint", 100.0}, {"met", false}}));
        check(shown.at("clocks")[1] == nlohmann::json({{"name", "free"}, {"achieved", 40.5}, {"constraint", nullptr}, {"met", true}}));
        checkEqual(shown.at("clocks")[2].at("met"), true);
        check(shown.at("placed") == nlohmann::json::array({{{"name", "LUT4"}, {"used", 5000}, {"available", 4608}, {"over", true}}}));
    });
    then("a design without a clock has none, and what is not a report is said", [&] {
        const auto still = timingOf(R"({"fmax": {}, "utilization": {}})");
        require(still.has_value());
        check(still->clocks.empty() && still->placed.empty());
        check(!timingOf("not json").has_value());
        check(timingOf("{}").error().contains("fmax"));
        check(timingOf(R"({"fmax": {"clk": {}}, "utilization": {}})").error().contains("clk"));
        check(timingOf(R"({"fmax": {"clk": {"achieved": -3}}, "utilization": {}})").error().contains("clk"));
        check(timingOf(R"({"fmax": {}, "utilization": {"LUT4": {"used": "many"}}})").error().contains("LUT4"));
        // The report of Yosys is not the one of nextpnr.
        check(!timingOf(R"({"design": {"num_cells_by_type": {"LUT4": 3}}})").has_value());
    });
}};

const Scenario aProjectIsWrittenForGowinEda{"A project is written for Gowin EDA as the maker of the board writes its own", {"app", "build", "gowin"}, [] {
    using namespace siliconforge::app;
    // The project file Sipeed publishes for the LED of a Tang Nano 9K (github.com/sipeed/TangNano-9K-example,
    // led/9K_LED_project.gprj, read on 2026-12-30), character for character.
    const auto* nano9k = gowin::find("tang-nano-9k");
    require(nano9k != nullptr && starter::find("tang-nano-9k") != nullptr);
    checkEqual(gowin::projectFile(*nano9k, starter::find("tang-nano-9k")->device, {"src/LED.v", "src/9K_LED_project.cst"}),
               std::string{"<?xml version=\"1\" encoding=\"UTF-8\"?>\n"
                           "<!DOCTYPE gowin-fpga-project>\n"
                           "<Project>\n"
                           "    <Template>FPGA</Template>\n"
                           "    <Version>5</Version>\n"
                           "    <Device name=\"GW1NR-9C\" pn=\"GW1NR-LV9QN88PC6/I5\">gw1nr9c-004</Device>\n"
                           "    <FileList>\n"
                           "        <File path=\"src/LED.v\" type=\"file.verilog\" enable=\"1\"/>\n"
                           "        <File path=\"src/9K_LED_project.cst\" type=\"file.cst\" enable=\"1\"/>\n"
                           "    </FileList>\n"
                           "</Project>\n"});
    // The device of its key_blink for a Tang Nano 4K (TangNano-4K-example, key_blink/key_blink.gprj).
    const auto* nano4k = gowin::find("tang-nano-4k");
    require(nano4k != nullptr);
    check(gowin::projectFile(*nano4k, starter::find("tang-nano-4k")->device, {})
              .contains("    <Device name=\"GW1NSR-4C\" pn=\"GW1NSR-LV4CQN48PC6/I5\">gw1nsr4c-000</Device>\n"));
    check(gowin::find("mega2560") == nullptr);
    // Every board a design is started for has a part here.
    for (const auto& board : starter::boards)
        check(gowin::find(board.id) != nullptr);

    then("a file has the kind of its extension, and one Gowin EDA has no kind for has none", [] {
        checkEqual(gowin::kindOf("rtl/top.v"), std::string_view{"file.verilog"});
        checkEqual(gowin::kindOf("rtl/top.SV"), std::string_view{"file.verilog"});  // As the projects built with Gowin EDA list them
        checkEqual(gowin::kindOf("rtl/defines.vh"), std::string_view{"file.verilog"});
        checkEqual(gowin::kindOf("rtl/core.vhd"), std::string_view{"file.vhdl"});
        checkEqual(gowin::kindOf("rtl/core.vhdl"), std::string_view{"file.vhdl"});
        checkEqual(gowin::kindOf("board.cst"), std::string_view{"file.cst"});
        checkEqual(gowin::kindOf("board.sdc"), std::string_view{"file.sdc"});
        check(gowin::kindOf("gen/top.py").empty());
        check(gowin::kindOf("Makefile").empty());
        check(gowin::kindOf("rtl.v/notes").empty());  // The dot is of a directory
    });
    then("a path is written as the value of an attribute", [nano4k] {
        check(gowin::projectFile(*nano4k, "P", {"a&b/<top> \"1\".v"}).contains("path=\"a&amp;b/&lt;top&gt; &quot;1&quot;.v\" type=\"file.verilog\""));
    });
    then("a clock of the board is a constraint of time, as the maker writes it for its 27 MHz", [] {
        // Sipeed: create_clock -name clk_osc -period 37.037 -waveform {0 18.518} [get_ports {clk}]
        const auto text = gowin::timingFile({{"clk", 27'000'000, 45}, {"clocks[1]", 50'000'000, 52}});
        check(text.contains("create_clock -name clk -period 37.037 -waveform {0 18.519} [get_ports {clk}]\n"));
        check(text.contains("create_clock -name clocks_1 -period 20.000 -waveform {0 10.000} [get_ports {clocks[1]}]\n"));
        check(text.starts_with("//"));
    });
}};
