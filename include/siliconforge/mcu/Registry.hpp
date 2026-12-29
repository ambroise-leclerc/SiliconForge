#pragma once

#include <siliconforge/core/Mcu.hpp>
#include <siliconforge/mcu/Description.hpp>

#include <filesystem>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace siliconforge::mcu {

/// Creates an emulated MCU by name, case-insensitively ("atmega328p"). Returns nullptr for an unknown name.
[[nodiscard]] std::unique_ptr<Mcu> create(std::string_view name);

/// Canonical lookup IDs accepted by create(): lowercase, including descriptions discovered by addPath().
/// Use Mcu::name() for the display name with the casing from JSON.
[[nodiscard]] std::vector<std::string_view> available();

/// Creates a chip of any family by name, case-insensitively: a microcontroller as create() makes it, or a chip without
/// a processor such as a built-in FPGA ("gw1nsr-4c"). Returns nullptr for an unknown name.
[[nodiscard]] std::unique_ptr<core::Device> createDevice(std::string_view name);

/// The names createDevice() accepts: those of available(), then the chips that are not microcontrollers.
[[nodiscard]] std::vector<std::string_view> availableDevices();

/// Adds JSON descriptions from a directory. Invalid files are returned with their localized error.
/// Filesystem errors, including entry inspection and iterator increments, use the same error list.
/// Startup only: call before concurrent create()/available() calls. The catalog is not synchronized.
[[nodiscard]] std::vector<std::pair<std::filesystem::path, LoadError>> addPath(const std::filesystem::path& directory);

}  // namespace siliconforge::mcu
