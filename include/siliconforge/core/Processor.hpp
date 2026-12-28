#pragma once

#include <siliconforge/core/Debugger.hpp>
#include <siliconforge/core/Types.hpp>
#include <siliconforge/core/loader/ProgramImage.hpp>

#include <string>
#include <vector>

namespace siliconforge {

/// A named CPU or peripheral register, for user interfaces and traces.
struct RegisterValue {
    std::string name;
    u32         value;
    u8          bits;
};

/// A register of the data space that the description of the MCU names ("PORTB"), with its address there.
struct NamedRegister {
    std::string name;
    Address     address;
};

namespace core {

/// What a device that executes a program adds to core::Device (ADR 0014): the program it loads, its instructions one
/// at a time, its registers and memories, its debugger and its symbols. A device without a processor has none of it.
class Processor {
public:
    virtual ~Processor() = default;

    /// Loads a firmware in program memory (and EEPROM if present), then resets.
    virtual void load(const ProgramImage& image) = 0;
    /// Executes a single instruction (or services one pending interrupt).
    virtual RunResult step() = 0;

    [[nodiscard]] virtual Address programCounter() const noexcept = 0;  ///< Byte address.

    [[nodiscard]] virtual std::vector<RegisterValue> registers() const                                                  = 0;
    [[nodiscard]] virtual std::vector<u8>            readMemory(MemorySpace space, Address address, std::size_t size) const = 0;
    /// The registers of the data space the description names, by address: what a debugger shows by name. None by default.
    [[nodiscard]] virtual std::vector<NamedRegister> namedRegisters() const {
        return {};
    }
    [[nodiscard]] virtual Debugger& debugger() noexcept = 0;
    /// Symbol of the function containing a program address, when the firmware carried symbols.
    [[nodiscard]] virtual std::string symbolAt(Address address) const = 0;
};

}  // namespace core
}  // namespace siliconforge
