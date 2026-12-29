#pragma once
#include <nlohmann/json_fwd.hpp>
#include <siliconforge/core/DescriptionError.hpp>
#include <siliconforge/core/Mcu.hpp>

#include <expected>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace siliconforge::mcu {
using LoadError = DescriptionError;
inline constexpr std::string_view defaultName = "atmega328p";

/// A family of chips (ADR 0014, #303): what the `architecture` of a description names. It validates the descriptions of
/// its chips, against its own schema and rules, and builds the device of one.
struct Family {
    std::string_view architecture;
    std::expected<void, LoadError> (*validate)(const nlohmann::json& description);
    /// Builds the device of a description this family validated.
    std::unique_ptr<core::Device> (*make)(nlohmann::json description);
};
/// Adds a family; false when one already has this architecture. "avr" is there from the start. The name is copied:
/// it need not outlive the call.
bool addFamily(const Family& family);
/// The architectures a description can name.
[[nodiscard]] std::vector<std::string> families();

/// Validates a description with the family its `architecture` names; an architecture no family has is refused at
/// "/architecture". A description that names none is checked as an AVR one, whose schema requires it.
[[nodiscard]] std::expected<void, LoadError>                 validate(const nlohmann::json& description);
/// Builds the device of a description of any family: a microcontroller or not.
[[nodiscard]] std::expected<std::unique_ptr<core::Device>, LoadError> loadDevice(std::string_view text);
/// The names of the built-in descriptions (mcus/<name>.json), in order.
[[nodiscard]] std::vector<std::string_view>                  builtinNames();
[[nodiscard]] std::expected<std::unique_ptr<Mcu>, LoadError> load(const std::filesystem::path& path);
/// Builds the microcontroller of a description; one whose family builds a device without a processor is refused at
/// "/architecture".
[[nodiscard]] std::expected<std::unique_ptr<Mcu>, LoadError> loadJson(std::string_view text);
/// The description of a built-in chip, by its name: a microcontroller of builtinNames(), or a built-in chip of another
/// family (an FPGA). Throws std::invalid_argument for an unknown name.
[[nodiscard]] nlohmann::json                                 builtinDescription(std::string_view name);
}  // namespace siliconforge::mcu
