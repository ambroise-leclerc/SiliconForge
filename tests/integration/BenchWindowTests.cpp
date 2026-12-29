// The bench of the window (ADR 0010, #60): the engine of siliconforge bench on the scenarios and runs of the project,
// reading and writing the evidence the command line keeps.

#include "../../apps/siliconforge/Bench.hpp"
#include "../../apps/siliconforge/Seed.hpp"

#include <algorithm>
#include <webfront/testing/Bdd.hpp>

#include <filesystem>
#include <format>
#include <random>
#include <fstream>
#include <iterator>
#include <string>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/stat.h>
#endif

using namespace webfront::bdd;
using namespace siliconforge;
using Json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

const fs::path sourceDir{SILICONFORGE_SOURCE_DIR};

std::string text(const fs::path& file) {
    std::ifstream stream{file, std::ios::binary};
    return std::string{std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{}};
}

/// A project directory with the example scenario, a variant that cannot pass, and what they refer to; the working
/// directory while it lives, because the bench looks for scenarios and runs there.
class Project {
public:
    Project() : root{fs::temp_directory_path() / std::format("siliconforge-bench-window-{:x}", std::random_device{}())}, previous{fs::current_path()} {
        fs::remove_all(root);
        fs::create_directories(root / "scenarios");
        fs::create_directories(root / "circuits");
        fs::create_directories(root / "firmware" / "prebuilt");
        fs::copy_file(sourceDir / "circuits" / "arduino-demo.json", root / "circuits" / "arduino-demo.json");
        fs::copy_file(sourceDir / "firmware" / "prebuilt" / "pwm_setpoint.hex", root / "firmware" / "prebuilt" / "pwm_setpoint.hex");
        fs::copy_file(sourceDir / "scenarios" / "pwm-setpoint.json", root / "scenarios" / "pwm-setpoint.json");
        auto document = Json::parse(text(sourceDir / "scenarios" / "pwm-setpoint.json"));
        document["name"] = "PWM setpoint that cannot hold";
        document["steps"][1]["measure"]["expect"] = {{"value", 50}, {"tolerance", 0.5}};
        std::ofstream{root / "scenarios" / "off-target.json"} << document.dump(2);
        fs::current_path(root);
    }
    ~Project() {
        std::error_code error;
        fs::current_path(previous, error);
        fs::remove_all(root, error);
    }
    Project(const Project&)            = delete;
    Project& operator=(const Project&) = delete;

    fs::path root;

private:
    fs::path previous;
};

}  // namespace

const Scenario theWindowListsTheScenariosAndThe{"The window lists the scenarios and the runs of the project", {"app", "bench"}, [] {
    given("a project with two scenarios and no run", [&] {
        Project project;
        then("the scenarios are named and no run is offered", [&] {
            const auto listing = app::bench::list();
            checkEqual(listing.at("scenarios"), Json::array({"off-target.json", "pwm-setpoint.json"}));
            check(listing.at("runs").empty());
        });
        when("the command line has run one of them", [&] {
            const auto report = scenario::run(fs::path{"scenarios"} / "pwm-setpoint.json");
            require(scenario::keepEvidence(report, scenario::defaultEvidenceDirectory("scenarios/pwm-setpoint.json")));
            then("the run is offered with its verdict", [&] {
                const auto runs = app::bench::list().at("runs");
                requireEqual(runs.size(), 1);
                checkEqual(runs[0].at("name"), "pwm-setpoint");
                checkEqual(runs[0].at("scenario"), "PWM setpoint on D6");
                checkEqual(runs[0].at("verdict"), "pass");
            });
        });
    });
}};

const Scenario theWindowRerunsAScenarioAndCompares{"The window reruns a scenario and compares it with the run of the command line", {"app", "bench"}, [] {
    given("a scenario the command line has run", [&] {
        Project    project;
        const auto file      = fs::path{"scenarios"} / "pwm-setpoint.json";
        const auto directory = scenario::defaultEvidenceDirectory(file);
        const auto cli       = scenario::keepEvidence(scenario::run(file), directory);
        require(cli);
        when("the window runs it on the same inputs", [&] {
            const auto result = app::bench::run("pwm-setpoint.json");
            require(result);
            then("it passes and reproduces the report of the command line byte for byte", [&] {
                checkEqual(result->at("report").at("verdict"), "pass");
                checkEqual(result->at("exitCode"), 0);
                checkEqual(result->at("identical"), true);
                checkEqual(result->at("previous"), result->at("report"));
                checkEqual(text(directory / "report.json"), *cli);
            });
            then("it keeps its evidence where the command line keeps it", [&] {
                checkEqual(result->at("directory"), ".siliconforge/runs/pwm-setpoint");
                checkEqual(result->at("trace").get<std::string>(), text(directory / "trace.vcd"));
            });
        });
        when("a firmware change alters the run before the window repeats it", [&] {
            auto stale = Json::parse(*cli);
            stale["inputs"][2]["sha256"] = "0";
            std::ofstream{directory / "report.json"} << stale.dump(2);
            const auto result = app::bench::run("pwm-setpoint.json");
            require(result);
            then("the earlier report is returned with the difference flagged", [&] {
                checkEqual(result->at("identical"), false);
                checkEqual(result->at("previous").at("inputs")[2].at("sha256"), "0");
                check(result->at("report").at("inputs")[2].at("sha256") != "0");
            });
        });
    });
    given("a scenario that never ran", [&] {
        Project project;
        when("the window runs it", [&] {
            const auto result = app::bench::run("pwm-setpoint.json");
            require(result);
            then("there is nothing to compare with", [&] {
                check(result->at("previous").is_null());
                checkEqual(result->at("identical"), false);
            });
        });
    });
}};

const Scenario theWindowOpensTheEvidenceOfA{"The window opens the evidence of a failed run", {"app", "bench"}, [] {
    given("a scenario whose measurement misses its expectation, run by the command line", [&] {
        Project    project;
        const auto file = fs::path{"scenarios"} / "off-target.json";
        require(scenario::keepEvidence(scenario::run(file), scenario::defaultEvidenceDirectory(file)));
        when("the window opens it", [&] {
            const auto opened = app::bench::open("off-target");
            require(opened);
            const auto& report = opened->at("report");
            then("the verdict, the stimulus, the measurement with its expectation and the trace are there", [&] {
                checkEqual(report.at("verdict"), "fail");
                checkEqual(report.at("steps")[3].at("detail"), "button-d2.pressed = 1");
                const auto& measurement = report.at("measurements")[0];
                checkEqual(measurement.at("id"), "duty-released");
                checkEqual(measurement.at("verdict"), "fail");
                check(measurement.at("value").get<double>() > 24.0);
                checkEqual(measurement.at("expected").at("min").get<double>(), 49.5);
                check(opened->at("trace").get<std::string>().starts_with("$"));
            });
        });
        when("the window runs it again", [&] {
            const auto result = app::bench::run("off-target.json");
            require(result);
            then("it fails the same way, with the exit code of the command line", [&] {
                checkEqual(result->at("exitCode"), 1);
                checkEqual(result->at("identical"), true);
            });
        });
    });
}};

const Scenario theWindowRefusesWhatTheProjectDoes{"The window refuses what the project does not hold", {"app", "bench"}, [] {
    given("a project and a run", [&] {
        Project project;
        when("the page names something that is not a scenario or a run of the project", [&] {
            then("each call refuses with its code, and names with a path are never followed", [&] {
                for (const auto* name : {"missing.json", "../pwm-setpoint.json", "scenarios/pwm-setpoint.json", ".."}) {
                    const auto run = app::bench::run(name);
                    require(!run);
                    checkEqual(run.error().code, "siliconforge.unknownScenario");
                }
                for (const auto* name : {"missing", "../scenarios", "a/b", ""}) {
                    const auto opened = app::bench::open(name);
                    require(!opened);
                    checkEqual(opened.error().code, "siliconforge.unknownRun");
                }
            });
        });
        when("a scenario cannot run on this bench", [&] {
            std::ofstream{project.root / "scenarios" / "broken.json"} << "{\"formatVersion\": 99}";
            const auto result = app::bench::run("broken.json");
            require(result);
            then("the evidence says incompatible, with the exit code of the command line", [&] {
                checkEqual(result->at("report").at("verdict"), "incompatible");
                checkEqual(result->at("exitCode"), 2);
                check(result->at("trace").is_null());
            });
        });
    });
}};

namespace {

/// Makes a symbolic link, or skips the case where the platform does not allow it.
void link(const fs::path& target, const fs::path& at) {
    std::error_code error;
    fs::create_directories(at.parent_path(), error);
    fs::create_symlink(target, at, error);
    if (error)
        skip("Cannot create a symbolic link: ", error.message());
}

}  // namespace

const Scenario theWindowDoesNotFollowLinksOut{"The window does not follow links out of the project", {"app", "bench"}, [] {
    given("a project and a file outside it", [&] {
        Project       project;
        const auto    outside = project.root.parent_path() / (project.root.filename().string() + "-outside");
        fs::remove_all(outside);
        fs::create_directories(outside);
        std::ofstream{outside / "secret.txt"} << "secret";
        const auto file      = fs::path{"scenarios"} / "pwm-setpoint.json";
        const auto directory = scenario::defaultEvidenceDirectory(file);
        require(scenario::keepEvidence(scenario::run(file), directory));

        when("trace.vcd of a run is a link to that file", [&] {
            fs::remove(directory / "trace.vcd");
            link(outside / "secret.txt", directory / "trace.vcd");
            const auto opened = app::bench::open("pwm-setpoint");
            then("the run is not opened, and nothing of the file is returned", [&] {
                require(!opened);
                checkEqual(opened.error().message.find("secret"), std::string::npos);
            });
        });
        when("report.json of a run is a link to that file", [&] {
            fs::remove(directory / "report.json");
            link(outside / "secret.txt", directory / "report.json");
            then("the run is not opened", [&] {
                require(!app::bench::open("pwm-setpoint"));
            });
            andThen("running the scenario again replaces the link by a plain file and leaves the target alone", [&] {
                const auto result = app::bench::run("pwm-setpoint.json");
                require(result);
                checkEqual(text(outside / "secret.txt"), "secret");
                check(!fs::is_symlink(fs::symlink_status(directory / "report.json")));
                check(text(directory / "report.json").starts_with("{"));
            });
        });
        when("the directory of a run is a link to a directory outside the project", [&] {
            fs::remove_all(directory);
            link(outside, directory);
            then("the run is neither opened, listed nor written to", [&] {
                check(!app::bench::open("pwm-setpoint"));
                check(app::bench::list().at("runs").empty());
                const auto result = app::bench::run("pwm-setpoint.json");
                require(!result);
                checkEqual(result.error().code, "siliconforge.evidenceNotKept");
                check(!fs::exists(outside / "report.json"));
            });
        });
        when(".siliconforge/runs itself is a link outside the project", [&] {
            fs::remove_all(fs::path{".siliconforge"});
            link(outside, fs::path{".siliconforge"} / "runs");
            then("nothing is written through it", [&] {
                const auto result = app::bench::run("pwm-setpoint.json");
                require(!result);
                check(!fs::exists(outside / "pwm-setpoint"));
            });
        });
        when("a scenario is a link to a file outside the project", [&] {
            fs::copy_file(sourceDir / "scenarios" / "pwm-setpoint.json", outside / "elsewhere.json");
            link(outside / "elsewhere.json", fs::path{"scenarios"} / "elsewhere.json");
            then("it is neither listed nor run", [&] {
                const auto names = app::bench::list().at("scenarios");
                checkEqual(names, Json::array({"off-target.json", "pwm-setpoint.json"}));
                const auto result = app::bench::run("elsewhere.json");
                require(!result);
                checkEqual(result.error().code, "siliconforge.unknownScenario");
            });
        });
        when("report.json of a run is a hard link to a file outside the project", [&] {
            fs::remove(directory / "report.json");
            std::error_code error;
            fs::create_hard_link(outside / "secret.txt", directory / "report.json", error);
            if (error)
                skip("Cannot create a hard link: ", error.message());
            const auto result = app::bench::run("pwm-setpoint.json");
            then("the run keeps its evidence in a new file and the other file keeps its content", [&] {
                require(result);
                checkEqual(text(outside / "secret.txt"), "secret");
                check(text(directory / "report.json").starts_with("{"));
                checkEqual(fs::hard_link_count(directory / "report.json"), 1);
            });
        });
        fs::remove_all(outside);
    });
}};

#if defined(__unix__) || defined(__APPLE__)
const Scenario theWindowDoesNotWaitOnA{"The window does not wait on a special file in a run directory", {"app", "bench"}, [] {
    given("a run kept by the command line", [&] {
        Project    project;
        const auto file      = fs::path{"scenarios"} / "pwm-setpoint.json";
        const auto directory = scenario::defaultEvidenceDirectory(file);
        require(scenario::keepEvidence(scenario::run(file), directory));
        when("trace.vcd is a FIFO nobody writes to", [&] {
            fs::remove(directory / "trace.vcd");
            requireEqual(::mkfifo((directory / "trace.vcd").c_str(), 0600), 0);
            const auto opened = app::bench::open("pwm-setpoint");
            then("the call returns, and the run is not opened since its trace is not the one its report names", [&] {
                check(!opened);
            });
        });
        when("report.json is a FIFO nobody writes to", [&] {
            fs::remove(directory / "report.json");
            requireEqual(::mkfifo((directory / "report.json").c_str(), 0600), 0);
            then("the run is not opened and not listed, and the listing returns", [&] {
                check(!app::bench::open("pwm-setpoint"));
                check(app::bench::list().at("runs").empty());
            });
        });
    });
}};
#endif

const Scenario theEvidenceOfARunIsAlways{"The evidence of a run is always a report with its own trace", {"app", "bench"}, [] {
    given("a run kept by the command line", [&] {
        Project    project;
        const auto file      = fs::path{"scenarios"} / "pwm-setpoint.json";
        const auto directory = scenario::defaultEvidenceDirectory(file);
        const auto report    = scenario::run(file);
        const auto kept      = scenario::keepEvidence(report, directory);
        require(kept);
        const auto trace = text(directory / "trace.vcd");

        then("the report names the SHA-256 of its trace", [&] {
            const auto json = Json::parse(*kept);
            checkEqual(json.at("trace").at("sha256").get<std::string>().size(), 64);
        });
        when("the trace is not the one the report names, as between the two replacements of a run", [&] {
            std::ofstream{directory / "trace.vcd"} << "$comment another run $end\n";
            then("the run is not opened, rather than shown with another run's trace", [&] {
                const auto opened = app::bench::open("pwm-setpoint");
                require(!opened);
                check(opened.error().message.contains("does not match"));
            });
            andThen("the listing still shows it, since it reads the reports only", [&] {
                const auto runs = app::bench::list().at("runs");
                requireEqual(runs.size(), 1);
                checkEqual(runs[0].at("verdict"), "pass");
            });
        });
        when("the trace of the new run cannot be written", [&] {
            fs::create_directories(directory / "trace.vcd.new" / "in-the-way");
            auto other = report;
            other.name = "Another run";
            const auto result = scenario::keepEvidence(other, directory);
            then("the earlier report and trace are both left as they were", [&] {
                require(!result);
                checkEqual(text(directory / "report.json"), *kept);
                checkEqual(text(directory / "trace.vcd"), trace);
                check(app::bench::open("pwm-setpoint"));
            });
        });
        when("a run that keeps no trace replaces it", [&] {
            std::ofstream{project.root / "scenarios" / "broken.json"} << "{\"formatVersion\": 99}";
            const auto incompatible = scenario::run(fs::path{"scenarios"} / "broken.json");
            require(scenario::keepEvidence(incompatible, directory));
            then("the earlier trace is removed, and one put back is not taken for its own", [&] {
                check(!fs::exists(directory / "trace.vcd"));
                std::ofstream{directory / "trace.vcd"} << trace;
                const auto opened = app::bench::open("pwm-setpoint");
                require(opened);
                check(opened->at("trace").is_null());
            });
        });
    });
}};

namespace {

/// The scenario of the project with one of its fields replaced, written as scenarios/<name>.
void variant(const Project& project, const std::string& name, const std::string& field, const Json& value) {
    auto document   = Json::parse(text(sourceDir / "scenarios" / "pwm-setpoint.json"));
    document[field] = value;
    std::ofstream{project.root / "scenarios" / name} << document.dump(2);
}

}  // namespace

const Scenario aSessionOfTheServiceKeepsItsBench{"A session of the service runs its scenarios in its directory, for a bounded time", {"app", "bench", "saas"}, [] {
    given("the working directory of a session, which is not the current directory", [&] {
        Project                    project;
        const app::bench::Workspace session{project.root, {.root = project.root, .maxSeconds = 60, .maxEvents = std::nullopt}, {}};
        fs::current_path(fs::temp_directory_path());
        when("its scenario names its circuit and firmware through ../, inside the directory", [&] {
            const auto result = app::bench::run("pwm-setpoint.json", session);
            require(result);
            then("it runs, and its evidence is kept and listed in that directory", [&] {
                checkEqual(result->at("report").at("verdict"), "pass");
                check(fs::exists(project.root / ".siliconforge" / "runs" / "pwm-setpoint" / "report.json"));
                const auto runs = app::bench::list(session).at("runs");
                requireEqual(runs.size(), 1);
                checkEqual(runs[0].at("name"), "pwm-setpoint");
                check(app::bench::open("pwm-setpoint", session));
            });
        });
        when("a scenario names a firmware by an absolute path", [&] {
            variant(project, "absolute.json", "firmware", fs::absolute(sourceDir / "firmware" / "prebuilt" / "pwm_setpoint.hex").generic_string());
            const auto result = app::bench::run("absolute.json", session);
            require(result);
            then("it is incompatible: the file is outside the working directory", [&] {
                const auto& report = result->at("report");
                checkEqual(report.at("verdict"), "incompatible");
                checkEqual(report.at("problem").at("path"), "/firmware");
                check(report.at("problem").at("message").get<std::string>().contains("outside the working directory"));
            });
        });
        when("a scenario names a circuit above the working directory", [&] {
            variant(project, "above.json", "circuit", "../../circuits/arduino-demo.json");
            const auto result = app::bench::run("above.json", session);
            require(result);
            then("it is incompatible and reads nothing there", [&] {
                const auto& report = result->at("report");
                checkEqual(report.at("verdict"), "incompatible");
                checkEqual(report.at("problem").at("path"), "/circuit");
                checkEqual(report.at("inputs").size(), 1);  // The scenario only: no hash of the file outside.
            });
        });
        when("a scenario reaches its firmware through a link", [&] {
            std::error_code error;
            fs::create_symlink(sourceDir / "firmware", project.root / "linked", error);
            if (error)
                return;  // No links on this system (Windows without the privilege): nothing to refuse.
            variant(project, "linked.json", "firmware", "../linked/prebuilt/pwm_setpoint.hex");
            const auto result = app::bench::run("linked.json", session);
            require(result);
            then("it is incompatible", [&] {
                checkEqual(result->at("report").at("verdict"), "incompatible");
                checkEqual(result->at("report").at("problem").at("path"), "/firmware");
            });
        });
        when("a scenario goes up through a link that leads elsewhere", [&] {
            // scenarios/link -> <outside>/deep: the file system would read link/../pwm_setpoint.hex as
            // <outside>/pwm_setpoint.hex, the lexical path as scenarios/pwm_setpoint.hex, which does not exist.
            const auto outside = fs::temp_directory_path() / std::format("siliconforge-outside-{:x}", std::random_device{}());
            fs::create_directories(outside / "deep");
            fs::copy_file(sourceDir / "firmware" / "prebuilt" / "pwm_setpoint.hex", outside / "pwm_setpoint.hex");
            std::error_code error;
            fs::create_symlink(outside / "deep", project.root / "scenarios" / "link", error);
            if (!error) {
                variant(project, "through.json", "firmware", "link/../pwm_setpoint.hex");
                const auto result = app::bench::run("through.json", session);
                require(result);
                then("what is read is the path as normalized, inside the directory: the file outside is not reached", [&] {
                    const auto& report = result->at("report");
                    checkEqual(report.at("verdict"), "incompatible");
                    checkEqual(report.at("problem").at("path"), "/firmware");
                    for (const auto& input : report.at("inputs"))
                        check(input.at("role") != "firmware");
                });
            }
            fs::remove_all(outside, error);
        });
        when("the evidence of a run would exceed the quota of the directory", [&] {
            auto bounded  = session;
            bounded.quota = {.bytes = 4096, .files = 0};
            const auto result = app::bench::run("pwm-setpoint.json", bounded);
            then("it is refused with overQuota and nothing is kept", [&] {
                require(!result);
                checkEqual(result.error().code, "siliconforge.overQuota");
                check(result.error().message.contains("quota of 4096 bytes"));
                check(!fs::exists(project.root / ".siliconforge" / "runs" / "pwm-setpoint"));
            });
        });
        when("the directory of the evidence holds another file, which a run does not replace", [&] {
            auto bounded  = session;
            bounded.quota = {.bytes = 0, .files = 6};  // The five files of the project, and the report.
            fs::create_directories(project.root / ".siliconforge" / "runs" / "pwm-setpoint");
            std::ofstream{project.root / ".siliconforge" / "runs" / "pwm-setpoint" / "notes.txt"} << "kept";
            const auto result = app::bench::run("pwm-setpoint.json", bounded);
            then("it counts, and the evidence is refused", [&] {
                require(!result);
                checkEqual(result.error().code, "siliconforge.overQuota");
            });
        });
        when("the evidence fits the quota", [&] {
            auto bounded  = session;
            bounded.quota = {.bytes = 16 * 1024 * 1024, .files = 256};
            const auto first  = app::bench::run("pwm-setpoint.json", bounded);
            const auto second = app::bench::run("pwm-setpoint.json", bounded);
            then("it is kept, and a new run replaces it without counting it twice", [&] {
                require(first);
                require(second);
                checkEqual(second->at("identical"), true);
            });
        });
        when("a scenario cannot be opened", [&] {
            fs::permissions(project.root / "scenarios" / "off-target.json", fs::perms::none);
            if (std::ifstream{project.root / "scenarios" / "off-target.json"}.is_open())
                return;  // Run with privileges that read it anyway (root): nothing to observe.
            const auto result = app::bench::run("off-target.json", session);
            fs::permissions(project.root / "scenarios" / "off-target.json", fs::perms::owner_read | fs::perms::owner_write);
            require(result);
            then("the report says it cannot be read, not that it is not JSON", [&] {
                checkEqual(result->at("report").at("problem").at("cause"), "unreadable");
                check(result->at("report").at("problem").at("message").get<std::string>().starts_with("Cannot read the scenario"));
            });
        });
        when("a scenario may last longer than the session allows", [&] {
            variant(project, "long.json", "steps", Json::array({{{"label", "Long wait"}, {"wait", "45s"}}, {{"label", "And more"}, {"wait", "20s"}}}));
            const auto result = app::bench::run("long.json", session);
            require(result);
            then("it is incompatible, with the limit named, before anything runs", [&] {
                const auto& report = result->at("report");
                checkEqual(report.at("verdict"), "incompatible");
                checkEqual(report.at("problem").at("cause"), "capacity");
                check(report.at("problem").at("message").get<std::string>().contains("beyond the limit of 60 s"));
                check(result->at("trace").is_null());
            });
        });
    });
}};

const Scenario aNewWorkspaceOfTheServiceIsSeeded{"A new working directory of the service is seeded with the examples", {"app", "bench", "saas"}, [] {
    given("an empty directory", [&] {
        const auto root = fs::temp_directory_path() / std::format("siliconforge-seed-{:x}", std::random_device{}());
        fs::create_directories(root);
        require(app::seed::fill(root));
        then("it holds the C sources of the examples for the editor", [&] {
            checkEqual(text(root / "src" / "blink.c"), std::string{app::embedded::source("blink.c")});
        });
        then("its manifest says what it is: a microcontroller project, with its sources and the firmware of its scenario", [&] {
            const auto manifest = siliconforge::project::read(root);
            if (!manifest)
                fail(manifest.error().path, ": ", manifest.error().message);
            check(manifest->declared);
            checkEqual(manifest->environment, std::string{"mcu"});
            checkEqual(manifest->chip, std::string{"atmega328p"});
            checkEqual(manifest->firmware, std::string{"firmware/prebuilt/pwm_setpoint.hex"});
            check(std::ranges::find(manifest->sources, std::string{"src/blink.c"}) != manifest->sources.end());
            // Every file it names is there.
            check(fs::exists(root / manifest->firmware));
            for (const auto& source : manifest->sources)
                check(fs::exists(root / source));
        });
        then("its scenario runs on its bench, within the bounds and the quota of a session", [&] {
            const app::bench::Workspace session{root, {.root = root, .maxSeconds = 60, .maxEvents = 1000000}, {.bytes = 16 * 1024 * 1024, .files = 256}};
            checkEqual(app::bench::list(session).at("scenarios"), Json::array({"pwm-setpoint.json"}));
            const auto result = app::bench::run("pwm-setpoint.json", session);
            require(result);
            checkEqual(result->at("report").at("verdict"), "pass");
        });
        when("it is seeded again after a change", [&] {
            std::ofstream{root / "src" / "blink.c"} << "changed";
            require(app::seed::fill(root));
            then("nothing is replaced", [&] { checkEqual(text(root / "src" / "blink.c"), "changed"); });
        });
        std::error_code error;
        fs::remove_all(root, error);
    });
}};

const Scenario theWorkstationKeepsTheLimitOfEachDuration{"Outside a session, the bench limits each duration, not their sum", {"app", "bench"}, [] {
    given("a scenario whose waits sum to more than an hour, each within it", [&] {
        auto document     = Json::parse(text(sourceDir / "scenarios" / "pwm-setpoint.json"));
        document["steps"] = Json::array({{{"label", "First"}, {"wait", "3000s"}}, {{"label", "Second"}, {"wait", "3000s"}}});
        const auto prepared = scenario::Scenario::prepare(document.dump(), sourceDir / "scenarios", "long.json");
        then("it is accepted without bounds, and refused with a bound on the sum", [&] {
            check(prepared.has_value());
            const auto bounded = scenario::Scenario::prepare(document.dump(), sourceDir / "scenarios", "long.json", {.root = std::nullopt, .maxSeconds = 3600, .maxEvents = std::nullopt});
            require(!bounded);
            checkEqual(bounded.error().cause, scenario::Problem::Cause::Capacity);
        });
    });
}};

const Scenario aRunStopsBeyondTheEventsItMayRecord{"A run of a session stops when it has recorded the pin changes it may keep", {"app", "bench", "saas"}, [] {
    given("the PWM scenario, whose firmware toggles D6 at 62.5 kHz, bounded to 100 recorded events", [&] {
        const auto text     = ::text(sourceDir / "scenarios" / "pwm-setpoint.json");
        const auto prepared = scenario::Scenario::prepare(text, sourceDir / "scenarios", "pwm-setpoint.json", {.root = std::nullopt, .maxSeconds = std::nullopt, .maxEvents = 100});
        require(prepared);
        const auto report = (*prepared)->run();
        then("it fails at the step under way, says why, and keeps no more than it may", [&] {
            checkEqual(report.verdict, scenario::Verdict::Fail);
            const auto failed = std::ranges::find(report.steps, scenario::StepRecord::Outcome::Failed, &scenario::StepRecord::outcome);
            require(failed != report.steps.end());
            check(failed->detail.contains("more than 100 pin changes, serial bytes and component states"));
            check(report.trace.size() < 10'000);
        });
    });
    given("the same scenario without that bound", [&] {
        const auto prepared = scenario::Scenario::prepare(::text(sourceDir / "scenarios" / "pwm-setpoint.json"), sourceDir / "scenarios", "pwm-setpoint.json");
        require(prepared);
        then("it passes", [&] { checkEqual((*prepared)->run().verdict, scenario::Verdict::Pass); });
    });
}};
