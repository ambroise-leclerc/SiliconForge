#pragma once

#include <siliconforge/arch/avr/DataSpace.hpp>
#include <siliconforge/core/Pin.hpp>

#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace siliconforge::avr {

/// One 8-bit AVR I/O port (PINx, DDRx, PORTx).
///
/// On AVRxt devices (tinyAVR 0/1/2, megaAVR 0) the same port is the virtual port VPORTx (IN, DIR, OUT): writing a one
/// to IN toggles OUT, as writing to PINx does. `mapPortBlock` adds the full PORTx block that mirrors it, with its
/// set, clear and toggle strobes, and moves the pull-ups to PINnCTRL.PULLUPEN.
///
/// Alternate functions take a pin over through overrides: a timer output compare drives the level while DDR keeps
/// the direction (`overrideLevel`), a USART transmitter forces the pin to be an output (`forceOutput`), the TWI drives
/// its lines as open drain (`openDrain`).
class GpioPort {
public:
    struct Registers {
        Address pin;
        Address ddr;
        Address port;
    };

    /// `pins[i]` is the package pin of bit i, nullptr when the bit has no pin. `mcucr` holds PUD in bit 4.
    GpioPort(DataSpace& data, Registers registers, std::array<Pin*, 8> pins, Address mcucr, u8 implementedMask = 0xff);

    /// The PORTx block of an AVRxt device: addresses of a register and of its set, clear and toggle strobes.
    struct Strobed {
        Address value, set, clear, toggle;
    };
    struct PortBlock {
        Strobed                dir;
        Strobed                out;
        Address                in;
        std::array<Address, 8> pinControls;  ///< PINnCTRL; 0 for a bit without one.
    };
    /// Maps the PORTx block onto this port. From then on, a pin has its pull-up when PINnCTRL.PULLUPEN is set (MCUCR
    /// is not used any more).
    void mapPortBlock(const PortBlock& block);

    /// Keep JSON-provided register reset values when assembling a described device.
    void reset(bool preserveRegisters = false);

    void overrideLevel(unsigned bit, std::optional<bool> level);
    /// The level of a pin claimed by `owner`, a peripheral that shares the pin with others (the TCA0 waveform output
    /// and the TXD of USART0 on PB2 of the ATtiny424): the latest claim wins, and releasing a claim (nullopt) gives
    /// the pin back to the claims still held. A claim of an owner keeps its rank when its level changes.
    void overrideLevel(unsigned bit, std::optional<bool> level, const void* owner);
    void forceOutput(unsigned bit, std::optional<bool> level);
    /// Open drain: false pulls the pin low, true releases it (an input, with the pull-up PORTx and PUD give it), nullopt
    /// gives it back to DDRx and PORTx.
    void openDrain(unsigned bit, std::optional<bool> level);

    /// Re-evaluates every pin, e.g. after a change of MCUCR.PUD.
    void refresh();

    [[nodiscard]] u8 input() const noexcept;
    [[nodiscard]] u8 ddr() const noexcept { return data.raw(regs.ddr) & implementedMask; }
    [[nodiscard]] u8 port() const noexcept { return data.raw(regs.port) & implementedMask; }
    /// The package pin of bit `bit`, nullptr when it has none.
    [[nodiscard]] Pin* pin(unsigned bit) const noexcept { return bit < pins.size() ? pins[bit] : nullptr; }

private:
    void               update(unsigned bit);
    /// The program reads these bits of PINx (or of VPORTx.IN, PORTx.IN).
    void               noteRead(u8 bits) noexcept;
    [[nodiscard]] bool pullUpRequested(unsigned bit, bool portValue) const noexcept;

    DataSpace&                         data;
    Registers                          regs;
    std::array<Pin*, 8>                pins;
    Address                            mcucr;
    u8                                 implementedMask;
    std::array<std::optional<bool>, 8> levelOverrides;
    std::array<std::optional<bool>, 8> outputOverrides;
    std::array<std::optional<bool>, 8> drainOverrides;
    std::optional<std::array<Address, 8>> pinControls;
    std::array<std::vector<std::pair<const void*, bool>>, 8> ownedLevels;
};

}  // namespace siliconforge::avr
