#pragma once

// What every session of the service starts with, and the bounds of its emulations: read from the command line by the
// unit that knows no WebFront application (main.cpp), used by the one that serves them (SessionHost.hpp).

#include "Capabilities.hpp"

#include <siliconforge/core/loader/ProgramImage.hpp>
#include <siliconforge/mcu/Description.hpp>
#include <siliconforge/mcu/Registry.hpp>

#include <nlohmann/json.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace siliconforge::app {

/// What a new session starts with: what the administrator gave on the command line, read once at startup. A path never
/// comes from a browser.
struct SessionStart {
    std::optional<std::string>  mcuName;         ///< A chip of the catalog; unset when `mcuDescription` is given.
    std::string                 mcuDescription;  ///< The JSON text of --mcu-file.
    std::optional<ProgramImage> firmware;
    std::vector<std::uint8_t>   firmwareBytes;  ///< The file `firmware` was read from, which the sessions save.
    std::string                 firmwareName;
    nlohmann::json              circuit;  ///< Null for a bare board.
    std::string                 circuitName;
    double                      speed{1.0};
    Capabilities                capabilities{Capabilities::saas()};

    /// A new chip, without firmware. Throws when it cannot be made (it was made once at startup, so it can).
    [[nodiscard]] std::unique_ptr<Mcu> chip() const {
        std::unique_ptr<Mcu> made;
        if (mcuName)
            made = mcu::create(*mcuName);
        else if (auto loaded = mcu::loadJson(mcuDescription))
            made = std::move(*loaded);
        if (!made)
            throw std::runtime_error("The microcontroller of the sessions cannot be made");
        return made;
    }

    /// A new chip, with the firmware loaded.
    [[nodiscard]] std::unique_ptr<Mcu> device() const {
        auto made = chip();
        if (firmware)
            made->load(*firmware);
        return made;
    }
};

/// The bounds of the emulations in memory (ADR 0012, decision 5).
struct HostLimits {
    std::size_t          maxActive{1};       ///< Emulations at once.
    std::chrono::seconds grace{10 * 60};     ///< How long a session without a page keeps its emulation.
    std::chrono::seconds purgeEvery{3600};   ///< How often the store purges the sessions unused for too long.
};

}  // namespace siliconforge::app
