// What the tools of the agent share (ADR 0011, AgentTools.hpp): their arguments, the journal's summary and the chunks of
// the serial port. The MCP that serves them is tested in ApplicationMcpTests.cpp.

#include "../../apps/siliconforge/AgentTools.hpp"

#include <webfront/testing/Bdd.hpp>

#include <string>

using namespace webfront::bdd;

using namespace siliconforge::app;
using nlohmann::json;

const Scenario optionalArgumentsAreCheckedAsTheRequired{"Optional arguments are checked as the required ones are", {"app", "mcp"}, [] {
    given("arguments of the right and of the wrong types", [&] {
        const json arguments{{"run", "false"}, {"from", -1}, {"page", 3}, {"go", true}};
        then("a flag is a boolean, given or absent", [&] {
            check(mcp::flag(arguments, "go", false));
            check(mcp::flag(arguments, "absent", true));
            checkThrows<mcp::ToolError>([&] { mcp::flag(arguments, "run", true); });
        });
        then("a count is an integer of 0 or more, given or absent", [&] {
            checkEqual(mcp::count(arguments, "page", 0), 3);
            checkEqual(mcp::count(arguments, "absent", 7), 7);
            checkThrows<mcp::ToolError>([&] { mcp::count(arguments, "from", 0); });
            checkThrows<mcp::ToolError>([&] { mcp::count(arguments, "run", 0); });
        });
    });
}};

const Scenario theJournalShortensWithoutCuttingACharacter{"The journal shortens a long result without cutting a character", {"app", "mcp"}, [] {
    checkEqual(mcp::shorten("short"), "short");
    checkEqual(mcp::shorten(std::string(299, 'x') + "\xc3\xa9\xc3\xa9"), std::string(299, 'x') + "\xe2\x80\xa6");
}};

const Scenario serialChunksPreserveUtf8CharactersAt{"Serial chunks preserve UTF-8 characters at the boundary", {"app", "mcp"}, [] {
    const std::string output = std::string(65535, 'x') + "\xe2\x82\xac" + "!";
    const auto first = mcp::serialChunkSize(output, 0, 65536);
    checkEqual(first, 65535);
    checkEqual(output.substr(first, mcp::serialChunkSize(output, first, 65536)), "\xe2\x82\xac!");
    checkEqual(mcp::serialChunkSize("abc", 0, 2), 2);
}};

const Scenario aLongEvidenceIsLeftInTheFilesOfTheRun{"A result of bench_run too long for the MCP leaves the report and the trace in the files of the run", {"app", "mcp"}, [] {
    const json answer{{"run", "pwm"}, {"verdict", "pass"}, {"report", {{"serial", std::string(100, 'x')}}}, {"trace", std::string(100, 'y')}};
    auto kept = answer;
    mcp::boundEvidence(kept, 1000);
    checkEqual(kept, answer);
    auto omitted = answer;
    mcp::boundEvidence(omitted, 150);
    check(!omitted.contains("report"));
    check(!omitted.contains("trace"));
    checkEqual(omitted.at("verdict"), "pass");
    checkEqual(omitted.at("reportDigest"), siliconforge::scenario::reportDigest(json::parse(answer.at("report").dump(2))));
    check(omitted.at("evidenceOmitted").get<std::string>().ends_with(".siliconforge/runs/pwm"));
}};
