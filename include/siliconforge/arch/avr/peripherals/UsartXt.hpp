#pragma once

#include <siliconforge/arch/avr/DataSpace.hpp>
#include <siliconforge/arch/avr/InterruptController.hpp>
#include <siliconforge/arch/avr/peripherals/Gpio.hpp>
#include <siliconforge/core/Scheduler.hpp>
#include <siliconforge/core/SerialPort.hpp>

#include <deque>
#include <optional>
#include <vector>

namespace siliconforge::avr {

/// Asynchronous mode of the USART of the AVRxt devices (tinyAVR 0/1/2, megaAVR 0), timed at the configured baud rate.
///
/// The register layout differs from the megaAVR USART (Usart): data in RXDATA/TXDATA, flags in STATUS, interrupt
/// enables in CTRLA, enables and speed mode in CTRLB, frame format in CTRLC, and a fractional BAUD register: one bit
/// lasts S x BAUD / 64 peripheral clocks, S being 16 (normal speed) or 8 (CLK2X). As on the device, the flags are not
/// cleared when the vector executes, and the transmitter overrides the level of TXD but not its direction: firmware
/// makes the pin an output in PORT.DIR. Synchronous, SPI host, RS-485, IrDA, start-of-frame detection and the
/// automatic baud modes are not modelled.
class UsartXt {
public:
    struct Registers {
        Address rxDataL, rxDataH, txDataL, txDataH, status, ctrlA, ctrlB, ctrlC, baudL, baudH;
    };
    struct Vectors {
        unsigned rxComplete, dataRegisterEmpty, txComplete;
    };
    struct Pins {
        GpioPort* port;
        unsigned  rxBit;
        unsigned  txBit;
    };

    UsartXt(DataSpace& data, Scheduler& scheduler, InterruptController& interrupts, const Cycles& clock, SerialPort& serial,
            Registers registers, Vectors vectors, Pins pins, std::size_t receiveFifoDepth = 2);

    /// Keep JSON-provided register reset values when assembling a described device.
    void reset(bool preserveRegisters = false);

    /// Duration of one bit, in CPU cycles, with the current settings (fractional with BAUD).
    [[nodiscard]] double bitCycles() const noexcept;
    /// Duration of one frame with the current settings.
    [[nodiscard]] Cycles frameCycles() const noexcept;

private:
    [[nodiscard]] unsigned dataBits() const noexcept;
    [[nodiscard]] unsigned frameBits() const noexcept;

    void startTransmission(Cycles now);
    void transmissionComplete(Cycles now);
    void scheduleReception(Cycles now);
    void receptionComplete(Cycles now);
    void updateInterrupts();
    void updatePins();
    /// Draws the frame being shifted out on the TXD pin, so that a logic analyser sees the real waveform.
    void driveFrame(Cycles now);

    DataSpace&           data;
    Scheduler&           scheduler;
    InterruptController& interrupts;
    const Cycles&        clock;
    SerialPort&          serial;
    Registers            regs;
    Vectors              vectors;
    Pins                 pins;
    std::size_t          receiveFifoDepth;

    std::optional<u16>              txBuffer;
    std::optional<u16>              txShift;
    std::deque<u16>                 rxFifo;
    Scheduler::EventId              txEvent{0};
    Scheduler::EventId              rxEvent{0};
    std::vector<Scheduler::EventId> txEdges;
};

}  // namespace siliconforge::avr
