#include "OpcodeCoverageSession.hpp"

#include <webfront/testing/bdd/Runner.hpp>

#include <optional>

namespace {

std::optional<siliconforge::testing::OpcodeCoverageSession> coverage;

// The opcodes executed by the scenarios are saved once they have run, before the summary and the JUnit report.
const webfront::bdd::Listener opcodeCoverage{[] { coverage.emplace(); }, nullptr, [] { coverage.reset(); }};

}  // namespace

int main(int argc, char** argv) { return webfront::bdd::run(argc, argv); }
