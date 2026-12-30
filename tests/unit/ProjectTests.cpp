// The manifest of a project (#306, ADR 0014 decision 5): siliconforge.json says what the project targets, and is
// checked against its schema and the catalogue; a project without one is a microcontroller project.

#include <siliconforge/scenario/Project.hpp>

#include <nlohmann/json.hpp>
#include <webfront/testing/Bdd.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace webfront::bdd;

using namespace siliconforge;
using Json = nlohmann::json;

namespace {
/// The manifest of the decision 5 of the ADR 0014: a design for a Tang Nano 4K.
Json tangNano() {
    return {{"formatVersion", 1},
            {"environment", "fpga"},
            {"board", "tang-nano-4k"},
            {"sources", {"rtl/top.v"}},
            {"top", "top"},
            {"build", {"yosys -q -p \"read_verilog rtl/top.v; synth -top top; write_json build/top.json\""}},
            {"design", "build/top.json"},
            {"constraints", "tang-nano-4k.cst"}};
}

/// Where a manifest changed by `change` is refused.
template <typename Change>
DescriptionError refusal(Json manifest, Change&& change) {
    change(manifest);
    const auto parsed = project::parse(manifest.dump());
    if (parsed)
        fail("The manifest was accepted: ", manifest.dump());
    return parsed.error();
}
}  // namespace

const Scenario aManifestSaysWhatAProjectTargets{"A manifest says what a project targets, how it is built and what it loads", {"project", "manifest"}, [] {
    const auto parsed = project::parse(tangNano().dump());
    if (!parsed)
        fail(parsed.error().path, ": ", parsed.error().message);
    check(parsed->declared);
    checkEqual(parsed->environment, std::string{"fpga"});
    checkEqual(parsed->board, std::string{"tang-nano-4k"});
    checkEqual(parsed->chip, std::string{"gw1nsr-4c"});  // The chip its board carries: the manifest need not name it
    check(parsed->sources == std::vector<std::string>{"rtl/top.v"});
    checkEqual(parsed->top, std::string{"top"});
    checkEqual(parsed->build.size(), std::size_t{1});
    checkEqual(parsed->design, std::string{"build/top.json"});
    checkEqual(parsed->constraints, std::string{"tang-nano-4k.cst"});
    check(parsed->firmware.empty());
    check(parsed->usage.empty());  // The report of what the design uses of the chip: named by a project that writes one
    {
        auto reported     = tangNano();
        reported["usage"] = "build/usage.json";
        const auto named  = project::parse(reported.dump());
        require(named.has_value());
        checkEqual(named->usage, std::string{"build/usage.json"});
        checkEqual(named->toJson().at("usage"), "build/usage.json");
        check(named->timing.empty());
        reported["timing"] = "build/timing.json";  // The report of place and route (#381)
        const auto timed   = project::parse(reported.dump());
        require(timed.has_value());
        checkEqual(timed->timing, std::string{"build/timing.json"});
        checkEqual(timed->toJson().at("timing"), "build/timing.json");
    }
    then("it is given to the page with the chip of its board", [&] {
        const auto shown = parsed->toJson();
        checkEqual(shown.at("declared"), true);
        checkEqual(shown.at("chip"), "gw1nsr-4c");
        checkEqual(shown.at("board"), "tang-nano-4k");
        check(!shown.contains("firmware"));
        check(shown.at("sources") == Json::array({"rtl/top.v"}));
    });
    then("a project says how what it builds is put in the real chip", [&] {
        auto manifest       = tangNano();
        manifest["program"] = {"openFPGALoader -b tangnano4k build/top.fs"};
        const auto with = project::parse(manifest.dump());
        require(with);
        check(with->program == std::vector<std::string>{"openFPGALoader -b tangnano4k build/top.fs"});
        check(with->toJson().at("program") == Json::array({"openFPGALoader -b tangnano4k build/top.fs"}));
        // None is named: the board is programmed elsewhere, or not at all.
        check(parsed->program.empty());
        check(parsed->toJson().at("program").empty());
        // As the commands of a build: texts, and not without end.
        checkEqual(refusal(tangNano(), [](Json& changed) { changed["program"] = "openFPGALoader"; }).path, std::string{"/program"});
        checkEqual(refusal(tangNano(), [](Json& changed) { changed["program"] = Json::array({""}); }).path, std::string{"/program/0"});
        checkEqual(refusal(tangNano(), [](Json& changed) { changed["program"] = Json::array({"a", "b", "c", "d", "e", "f", "g", "h", "i"}); }).path, std::string{"/program"});
    });
    then("a microcontroller project names its chip and its firmware", [&] {
        const auto mcu = project::parse(R"({"formatVersion": 1, "environment": "mcu", "chip": "atmega328p", "sources": ["src/blink.c"],
                                            "build": ["make"], "firmware": "build/blink.hex"})");
        require(mcu);
        checkEqual(mcu->chip, std::string{"atmega328p"});
        checkEqual(mcu->firmware, std::string{"build/blink.hex"});
        check(mcu->board.empty());
    });
    then("the least a manifest says is its environment", [&] {
        const auto least = project::parse(R"({"formatVersion": 1, "environment": "fpga"})");
        require(least);
        check(least->chip.empty());
        check(least->sources.empty());
    });
}};

const Scenario aManifestThatIsWrongIsRefusedWhereItIs{"A manifest that is wrong is refused, with the place of what is wrong", {"project", "manifest"}, [] {
    section("what is not a manifest", [] {
        checkEqual(project::parse("{").error().path, std::string{});
        check(project::parse("{").error().message.starts_with("Not a JSON document"));
        checkEqual(project::parse("[]").error().message, std::string{"A manifest is a JSON object"});
        // A number no type holds is a document that cannot be read, not an exception for the caller.
        const auto huge = project::parse(R"({"formatVersion": 1e10000, "environment": "mcu"})");
        require(!huge);
        check(huge.error().message.starts_with("Not a JSON document"));
        checkEqual(refusal(tangNano(), [](Json& m) { m["formatVersion"] = 2; }).path, std::string{"/formatVersion"});
        checkEqual(refusal(tangNano(), [](Json& m) { m.erase("environment"); }).path, std::string{"/environment"});
        checkEqual(refusal(tangNano(), [](Json& m) { m["environment"] = "asic"; }).path, std::string{"/environment"});
        checkEqual(refusal(tangNano(), [](Json& m) { m["colour"] = "blue"; }).path, std::string{});  // No such member
        checkEqual(refusal(tangNano(), [](Json& m) { m["top"] = "my top"; }).path, std::string{"/top"});
    });
    section("a chip or a board the catalogue does not have, or that do not go together", [] {
        const auto board = refusal(tangNano(), [](Json& m) { m["board"] = "tang-nano-20k"; });
        checkEqual(board.path, std::string{"/board"});
        checkEqual(board.message, std::string{"Unknown board: tang-nano-20k"});
        const auto chip = refusal(tangNano(), [](Json& m) { m.erase("board"); m["chip"] = "gw5a-25"; });
        checkEqual(chip.path, std::string{"/chip"});
        const auto other = refusal(tangNano(), [](Json& m) { m["chip"] = "gw1nr-9"; });  // The chip of the 9K
        checkEqual(other.path, std::string{"/board"});
        check(other.message.contains("does not carry the chip gw1nr-9"));
    });
    section("an environment its chip is not of", [] {
        const auto fromChip = refusal(tangNano(), [](Json& m) { m.erase("board"); m["chip"] = "atmega328p"; });
        checkEqual(fromChip.path, std::string{"/chip"});
        check(fromChip.message.contains("atmega328p is a microcontroller"));
        const auto fromBoard = refusal(tangNano(), [](Json& m) { m["board"] = "mega2560"; });
        checkEqual(fromBoard.path, std::string{"/board"});  // The chip came from the board
        const auto mcu = project::parse(R"({"formatVersion": 1, "environment": "mcu", "chip": "gw1nsr-4c"})");
        require(!mcu);
        check(mcu.error().message.contains("gw1nsr-4c is an FPGA"));
    });
    section("what is loaded is of the environment", [] {
        checkEqual(refusal(tangNano(), [](Json& m) { m["firmware"] = "blink.hex"; }).path, std::string{"/firmware"});
        checkEqual(refusal(tangNano(), [](Json& m) { m.erase("constraints"); }).path, std::string{"/constraints"});
        checkEqual(refusal(tangNano(), [](Json& m) { m.erase("design"); }).path, std::string{"/design"});
        const auto mcu = project::parse(R"({"formatVersion": 1, "environment": "mcu", "design": "top.json", "constraints": "top.cst"})");
        require(!mcu);
        checkEqual(mcu.error().path, std::string{"/design"});
        const auto reported = project::parse(R"({"formatVersion": 1, "environment": "mcu", "usage": "usage.json"})");
        require(!reported);
        checkEqual(reported.error().path, std::string{"/usage"});
        const auto timed = project::parse(R"({"formatVersion": 1, "environment": "mcu", "timing": "timing.json"})");
        require(!timed);
        checkEqual(timed.error().path, std::string{"/timing"});
    });
    section("a file outside the directory", [] {
        for (const char* file : {"../secret.v", "/etc/passwd", "C:/Windows/system.ini", "rtl\\top.v", "rtl//top.v", "rtl/./top.v", "rtl/", ""}) {
            const auto note = info(file);
            check(!project::isInside(file));
        }
        check(project::isInside("top.v"));
        check(project::isInside("rtl/core/alu.v"));
        checkEqual(refusal(tangNano(), [](Json& m) { m["sources"] = {"rtl/top.v", "../other/top.v"}; }).path, std::string{"/sources/1"});
        checkEqual(refusal(tangNano(), [](Json& m) { m["design"] = "/tmp/top.json"; }).path, std::string{"/design"});
        checkEqual(refusal(tangNano(), [](Json& m) { m["constraints"] = "..\\pins.cst"; }).path, std::string{"/constraints"});
        checkEqual(refusal(tangNano(), [](Json& m) { m["usage"] = "../usage.json"; }).path, std::string{"/usage"});
        checkEqual(refusal(tangNano(), [](Json& m) { m["timing"] = "/tmp/timing.json"; }).path, std::string{"/timing"});
    });
}};

const Scenario aProjectWithoutAManifestIsAMicrocontrollerProject{"A project without a manifest is a microcontroller project", {"project", "manifest"}, [] {
    const auto directory = std::filesystem::temp_directory_path() / "siliconforge-project-tests";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    const auto none = project::read(directory);
    require(none);
    check(!none->declared);
    checkEqual(none->environment, std::string{"mcu"});
    check(none->chip.empty());
    checkEqual(none->toJson().at("declared"), false);

    then("its manifest is read from siliconforge.json, and what is wrong with it is said", [&] {
        { std::ofstream{directory / "siliconforge.json"} << tangNano().dump(2); }
        const auto found = project::read(directory);
        require(found);
        check(found->declared);
        checkEqual(found->board, std::string{"tang-nano-4k"});
        { std::ofstream{directory / "siliconforge.json"} << R"({"formatVersion": 1, "environment": "fpga", "board": "nothing"})"; }
        const auto wrong = project::read(directory);
        require(!wrong);
        checkEqual(wrong.error().path, std::string{"/board"});
    });
    then("a manifest that is no file is said, and is not a project without one", [&] {
        std::filesystem::create_directories(directory / "siliconforge.json");
        const auto folder = project::read(directory);
        require(!folder);
        checkEqual(folder.error().message, std::string{"siliconforge.json is not a file"});
        std::filesystem::remove_all(directory / "siliconforge.json");
    });
    then("a manifest that is a link is not followed: it would lead outside the project", [&] {
        const auto elsewhere = std::filesystem::temp_directory_path() / "siliconforge-project-tests-elsewhere.json";
        { std::ofstream{elsewhere} << tangNano().dump(2); }
        std::error_code error;
        std::filesystem::create_symlink(elsewhere, directory / "siliconforge.json", error);
        if (error) {
            // Making a link needs a privilege this machine may not give (Windows without the developer mode).
            std::filesystem::remove(elsewhere);
            skip("Cannot make a symbolic link here: ", error.message());
        }
        const auto linked = project::read(directory);
        require(!linked);
        check(linked.error().message.contains("is a link"));
        std::filesystem::remove(directory / "siliconforge.json");
        std::filesystem::remove(elsewhere);
    });
    then("a manifest that is too large is not read", [&] {
        { std::ofstream{directory / "siliconforge.json"} << std::string(project::maxManifestBytes + 1, ' '); }
        const auto large = project::read(directory);
        require(!large);
        check(large.error().message.contains("larger than"));
    });
    std::filesystem::remove_all(directory);
}};
