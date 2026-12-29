#pragma once

#include "EmbeddedFirmware.hpp"

#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/scenario/Project.hpp>

#include <nlohmann/json.hpp>

#include <array>
#include <expected>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <system_error>

/// What a new working directory of the service holds (ADR 0012): the editor can only change files that exist and the
/// bench only runs the scenarios of scenarios/, and a session has neither a terminal nor a way to create files. An
/// empty directory gets the C sources of the examples in src/, and the scenario of the demonstration with the circuit
/// and the firmware it names, laid out as in the source tree. Its manifest (siliconforge.json, #306) says what it is: a
/// microcontroller project on an ATmega328P, with those sources and that firmware.
namespace siliconforge::app::seed {

/// Fills `directory` when it is empty; one that holds anything is left as it is. Returns why it could not be filled.
[[nodiscard]] inline std::expected<void, std::string> fill(const std::filesystem::path& directory) {
    std::error_code error;
    if (!std::filesystem::is_empty(directory, error) || error)
        return error ? std::unexpected(directory.string() + ": " + error.message()) : std::expected<void, std::string>{};
    const auto write = [&](const std::filesystem::path& relative, std::string_view bytes) -> std::expected<void, std::string> {
        const auto file = directory / relative;
        std::filesystem::create_directories(file.parent_path(), error);
        std::ofstream stream{file, std::ios::binary};
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        stream.close();
        if (error || !stream)
            return std::unexpected("Cannot write " + file.string() + (error ? ": " + error.message() : std::string{}));
        return {};
    };
    for (const auto& [name, text] : embedded::sources)
        if (auto written = write(std::filesystem::path{"src"} / std::string{name}, text); !written)
            return written;
    const auto circuit = circuit::builtinDescription("arduino-demo").dump(2) + "\n";
    using File = std::pair<std::filesystem::path, std::string_view>;
    const std::array<File, 3> files{File{std::filesystem::path{"circuits"} / "arduino-demo.json", circuit},
                                    File{std::filesystem::path{"firmware"} / "prebuilt" / "pwm_setpoint.hex", embedded::firmware("pwm_setpoint.hex")},
                                    File{std::filesystem::path{"scenarios"} / "pwm-setpoint.json", embedded::seedScenario()}};
    for (const auto& [relative, bytes] : files)
        if (auto written = write(relative, bytes); !written)
            return written;
    nlohmann::json sources = nlohmann::json::array();
    for (const auto& [name, text] : embedded::sources)
        sources.push_back("src/" + std::string{name});
    const nlohmann::json manifest{{"formatVersion", siliconforge::project::formatVersion},
                                  {"environment", "mcu"},
                                  {"chip", "atmega328p"},
                                  {"sources", std::move(sources)},
                                  {"firmware", "firmware/prebuilt/pwm_setpoint.hex"}};
    return write(std::filesystem::path{std::string{siliconforge::project::manifestName}}, manifest.dump(2) + "\n");
}

}  // namespace siliconforge::app::seed
