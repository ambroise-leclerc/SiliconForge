#include "EmbeddedScenario.hpp"
#include "common/JsonErrors.hpp"
#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/mcu/Description.hpp>
#include <siliconforge/scenario/Project.hpp>

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <system_error>

namespace siliconforge::project {
namespace {
using Json = nlohmann::json;
using detail::fail;

/// The environment a chip of the catalogue is of, nothing for a name the catalogue does not have.
std::optional<std::string> environmentOf(const std::string& chip) {
    try {
        return mcu::builtinDescription(chip).value("architecture", std::string{}) == "fpga" ? "fpga" : "mcu";
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

void checkFile(const std::string& file, const std::string& path) {
    if (!isInside(file))
        fail(path, std::format("A file of the project is named from its directory, with forward slashes and no \"..\": {}", file));
}
}  // namespace

bool isInside(std::string_view file) noexcept {
    if (file.empty() || file.front() == '/' || file.back() == '/' || file.find('\\') != std::string_view::npos || file.find(':') != std::string_view::npos)
        return false;
    for (std::size_t from = 0; from <= file.size();) {
        const auto to   = std::min(file.find('/', from), file.size());
        const auto part = file.substr(from, to - from);
        if (part.empty() || part == "." || part == "..")
            return false;
        from = to + 1;
    }
    return std::ranges::none_of(file, [](unsigned char c) { return c < 0x20; });
}

nlohmann::json Manifest::toJson() const {
    Json result = {{"formatVersion", formatVersion}, {"environment", environment}, {"declared", declared}};
    const auto text = [&](const char* name, const std::string& value) {
        if (!value.empty())
            result[name] = value;
    };
    text("chip", chip);
    text("board", board);
    text("top", top);
    text("firmware", firmware);
    text("design", design);
    text("constraints", constraints);
    text("usage", usage);
    text("timing", timing);
    result["sources"] = sources;
    result["build"]   = build;
    result["program"] = program;
    return result;
}

std::expected<Manifest, DescriptionError> parse(std::string_view text) {
    try {
        Json document;
        try {
            document = Json::parse(text);
        } catch (const Json::exception& error) {  // A syntax error, or a number no type holds (1e10000)
            fail("", std::format("Not a JSON document: {}", error.what()));
        }
        if (!document.is_object())
            fail("", "A manifest is a JSON object");
        if (const auto version = document.find("formatVersion"); version != document.end() && *version != Json(formatVersion))
            fail("/formatVersion", std::format("Unsupported manifest formatVersion {}: this version reads {}", version->dump(), formatVersion));
        static const nlohmann::json_schema::json_validator validator{Json::parse(scenario::embedded::projectSchema)};
        detail::SchemaErrors                               errors;
        validator.validate(document, errors);
        if (errors.first)
            throw *errors.first;

        Manifest manifest;
        manifest.declared    = true;
        manifest.environment = document.at("environment").get<std::string>();
        manifest.chip        = document.value("chip", std::string{});
        manifest.board       = document.value("board", std::string{});
        manifest.top         = document.value("top", std::string{});
        manifest.firmware    = document.value("firmware", std::string{});
        manifest.design      = document.value("design", std::string{});
        manifest.constraints = document.value("constraints", std::string{});
        manifest.usage       = document.value("usage", std::string{});
        manifest.timing      = document.value("timing", std::string{});
        manifest.sources     = document.value("sources", std::vector<std::string>{});
        manifest.build       = document.value("build", std::vector<std::string>{});
        manifest.program     = document.value("program", std::vector<std::string>{});

        // The board, then the chip it carries: the one the manifest names, or its only one.
        if (!manifest.board.empty()) {
            const auto* board = circuit::BoardLibrary::builtin().find(manifest.board);
            if (!board)
                fail("/board", "Unknown board: " + manifest.board);
            const auto carried = board->at("mcu").get<std::vector<std::string>>();
            if (manifest.chip.empty()) {
                if (carried.size() != 1)
                    fail("/board", std::format("The board {} carries several chips: the manifest names one (\"chip\")", manifest.board));
                manifest.chip = carried.front();
            } else if (std::ranges::find(carried, manifest.chip) == carried.end()) {
                fail("/board", std::format("The board {} does not carry the chip {}", manifest.board, manifest.chip));
            }
        }
        if (!manifest.chip.empty()) {
            const auto environment = environmentOf(manifest.chip);
            if (!environment)
                fail("/chip", "Unknown chip: " + manifest.chip);
            if (*environment != manifest.environment)
                fail(document.contains("chip") ? "/chip" : "/board",
                     std::format("{} is {}: the environment of the project is \"{}\"", manifest.chip,
                                 *environment == "fpga" ? "an FPGA" : "a microcontroller", manifest.environment));
        }
        // What is loaded is of the environment: a firmware for a microcontroller, a design and its constraints for an FPGA.
        if (manifest.environment == "fpga") {
            if (!manifest.firmware.empty())
                fail("/firmware", "An FPGA project loads a design (\"design\" and \"constraints\"), not a firmware");
            if (manifest.design.empty() != manifest.constraints.empty())
                fail(manifest.design.empty() ? "/design" : "/constraints", "A design is a netlist and its constraints: the manifest names both, or neither");
        } else {
            for (const char* name : {"design", "constraints", "top", "usage", "timing"})
                if (document.contains(name))
                    fail(std::string{"/"} + name, std::format("A microcontroller project has no \"{}\": it loads a firmware", name));
        }
        for (std::size_t index = 0; index < manifest.sources.size(); ++index)
            checkFile(manifest.sources[index], std::format("/sources/{}", index));
        for (const auto& [name, file] : {std::pair{"firmware", &manifest.firmware}, std::pair{"design", &manifest.design}, std::pair{"constraints", &manifest.constraints},
                                         std::pair{"usage", &manifest.usage}, std::pair{"timing", &manifest.timing}})
            if (!file->empty())
                checkFile(*file, std::string{"/"} + name);
        return manifest;
    } catch (const DescriptionError& error) {
        return std::unexpected(error);
    } catch (const std::exception& error) {  // Nothing else is expected: said, rather than thrown at the caller
        return std::unexpected(DescriptionError{"", error.what()});
    }
}

std::expected<Manifest, DescriptionError> read(const std::filesystem::path& directory) {
    const auto      file = directory / std::string{manifestName};
    std::error_code error;
    // Looked at without following a link: a manifest is a file of the project, not the way to one elsewhere (the
    // working directory of a session of the service confines what is read).
    const auto status = std::filesystem::symlink_status(file, error);
    // No file is a project without a manifest; a file that cannot be looked at is not.
    if (status.type() == std::filesystem::file_type::not_found)
        return Manifest{};
    if (error)
        return std::unexpected(DescriptionError{"", std::format("Cannot look for {}: {}", manifestName, error.message())});
    if (status.type() == std::filesystem::file_type::symlink)
        return std::unexpected(DescriptionError{"", std::string{manifestName} + " is a link: the manifest is a file of the project"});
    if (status.type() != std::filesystem::file_type::regular)
        return std::unexpected(DescriptionError{"", std::string{manifestName} + " is not a file"});
    if (const auto size = std::filesystem::file_size(file, error); error || size > maxManifestBytes)
        return std::unexpected(DescriptionError{"", std::format("{} is larger than {} bytes, or cannot be measured", manifestName, maxManifestBytes)});
    std::ifstream stream{file, std::ios::binary};
    if (!stream)
        return std::unexpected(DescriptionError{"", "Cannot read " + std::string{manifestName}});
    // Read within the limit, whatever the file has become since it was measured.
    std::string text(maxManifestBytes + 1, '\0');
    stream.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(stream.gcount()));
    if (text.size() > maxManifestBytes)
        return std::unexpected(DescriptionError{"", std::format("{} is larger than {} bytes", manifestName, maxManifestBytes)});
    return parse(text);
}

}  // namespace siliconforge::project
