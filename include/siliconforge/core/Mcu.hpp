#pragma once

#include <siliconforge/core/Device.hpp>
#include <siliconforge/core/Processor.hpp>

namespace siliconforge {

/// Architecture-independent view of an emulated microcontroller: a device (core::Device) that has a processor
/// (core::Processor).
///
/// The application, the web UI and the test bench rely on it for what a microcontroller alone has; the circuit and the
/// instruments rely on core::Device only. Each concrete MCU composes a core from arch/<family> with the peripherals and
/// memory map of one chip (mcu/<chip>), and implements it.
class Mcu : public core::Device, public core::Processor {
public:
    using core::Device::processor;  // The const overload, which the override below would hide
    [[nodiscard]] core::Processor* processor() noexcept final {
        return this;
    }
    /// The debugger carries the request: the core takes it between two instructions.
    void requestStop() noexcept override {
        debugger().requestStop();
    }
};

}  // namespace siliconforge
