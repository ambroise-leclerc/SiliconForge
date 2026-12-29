#pragma once

#include <nlohmann/json.hpp>
#include <siliconforge/arch/fpga/Device.hpp>

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace siliconforge::app::design {

/// The two files of a design: the netlist Yosys wrote and the constraints that place it.
struct Files {
    std::string netlist;
    std::string constraints;
};

/// Why a design was not loaded: `place` leads the message of the bridge ("netlist/modules/top: ...").
struct Problem {
    bool        notAnFpga{false};  ///< The chip is not one a design configures
    std::string message;
};

/// The two files as one, which is what a session keeps of a design (`.session/design.json`): a JSON document, so that
/// what is kept is told from a firmware by its first byte.
[[nodiscard]] inline std::vector<std::uint8_t> pack(std::string_view netlist, std::string_view constraints) {
    const auto text = nlohmann::json{{"siliconforgeDesign", 1}, {"netlist", netlist}, {"constraints", constraints}}.dump();
    return {text.begin(), text.end()};
}

/// The two files of what pack() made; nothing for anything else.
[[nodiscard]] inline std::optional<Files> unpack(std::span<const std::uint8_t> bytes) {
    const auto document = nlohmann::json::parse(bytes.begin(), bytes.end(), nullptr, false);
    // Every member is checked before it is read: a damaged file gives nothing, and throws nothing.
    const auto text = [&](const char* key) { return document.contains(key) && document.at(key).is_string(); };
    if (!document.is_object() || !document.contains("siliconforgeDesign") || !document.at("siliconforgeDesign").is_number_integer() ||
        document.at("siliconforgeDesign") != 1 || !text("netlist") || !text("constraints"))
        return std::nullopt;
    return Files{document.at("netlist").get<std::string>(), document.at("constraints").get<std::string>()};
}

/// Configures the chip with a design, when it is an FPGA and the design fits it.
[[nodiscard]] inline std::expected<void, Problem> configure(core::Device& device, std::string_view netlist, std::string_view constraints) {
    // The chip makes the design: the primitives of its vendor are those it models. A chip that is no FPGA has none,
    // and the netlist is still read, so that what is wrong with it is said before what is wrong with the chip.
    auto* family = dynamic_cast<fpga::Device*>(&device);
    auto  built  = family ? family->build(netlist) : fpga::Design::parse(netlist);
    if (!built)
        return std::unexpected(Problem{false, "netlist" + built.error().path + ": " + built.error().message});
    const auto placed = fpga::Constraints::parseCst(constraints);
    if (!placed)
        return std::unexpected(Problem{false, "constraints" + placed.error().path + ": " + placed.error().message});
    auto* chip = dynamic_cast<fpga::Device*>(&device);
    if (!chip)
        return std::unexpected(Problem{true, std::string{device.name()} + " is not an FPGA: it has no design to load"});
    if (auto configured = chip->configure(std::move(*built), *placed); !configured)
        return std::unexpected(Problem{false, "constraints" + configured.error().path + ": " + configured.error().message});
    return {};
}

}  // namespace siliconforge::app::design
