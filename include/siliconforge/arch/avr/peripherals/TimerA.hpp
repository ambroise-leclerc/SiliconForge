#pragma once

#include <siliconforge/arch/avr/DataSpace.hpp>
#include <siliconforge/arch/avr/InterruptController.hpp>
#include <siliconforge/arch/avr/peripherals/Gpio.hpp>
#include <siliconforge/core/Scheduler.hpp>

#include <array>

namespace siliconforge::avr {

/// 16-bit Timer/Counter type A (TCA) of the AVRxt devices (tinyAVR 0/1/2, megaAVR 0), in normal (16-bit) mode.
///
/// Supports the Normal, Frequency, Single-Slope PWM and the three Dual-Slope PWM modes, counting up or down (CTRLE.DIR),
/// the 16-bit registers accessed through TEMP, the buffered PERBUF and CMPnBUF with their update condition and LUPD,
/// the UPDATE, RESTART and RESET commands, the waveform outputs WO0 to WO2 and the four interrupts. Unlike megaAVR
/// timers, the interrupt flags are not cleared when the vector executes: firmware writes a one to INTFLAGS.
/// The split mode (CTRLD.SPLITM) and the event inputs are not modelled: in split mode the counter stops.
///
/// As in Timer8, the counter is brought up to date lazily, with an event scheduled at the next update or compare match.
class TimerA {
public:
    /// The 16-bit registers are given by the address of their low byte; the high byte follows it.
    struct Registers {
        Address ctrlA, ctrlB, ctrlC, ctrlD, ctrlEClear, ctrlESet, ctrlFClear, ctrlFSet, intCtrl, intFlags, temp;
        Address cnt, per, perBuf;
        std::array<Address, 3> cmp, cmpBuf;
    };
    struct Vectors {
        unsigned               overflow;
        std::array<unsigned, 3> compare;
    };
    struct OutputPin {
        GpioPort* port;
        unsigned  bit;
    };

    TimerA(DataSpace& data, Scheduler& scheduler, InterruptController& interrupts, const Cycles& clock, Registers registers, Vectors vectors,
           std::array<OutputPin, 3> outputs);

    /// Keep JSON-provided register reset values when assembling a described device.
    void reset(bool preserveRegisters = false);

    /// Brings the counter up to `now`.
    void sync(Cycles now);

    [[nodiscard]] u16 counter() noexcept {
        sync(clock);
        return cnt;
    }

private:
    enum class Mode { Normal, Frequency, SingleSlope, DualSlopeTop, DualSlopeBoth, DualSlopeBottom };

    [[nodiscard]] Mode     mode() const noexcept;
    [[nodiscard]] bool     dualSlope() const noexcept { return mode() >= Mode::DualSlopeTop; }
    [[nodiscard]] u16      top() const noexcept;
    [[nodiscard]] unsigned prescaler() const noexcept;
    [[nodiscard]] bool     countingDown() const noexcept;
    [[nodiscard]] Cycles   ticksToNextEvent() const noexcept;

    void map16(Address low, u16& value, u8 valid);
    void advance(Cycles ticks);
    void tick();
    void reachTop();
    void reachBottom();
    void update();
    void compareMatch(unsigned unit);
    void command(u8 cmd);
    void setFlag(u8 flag);
    void updateInterrupts();
    void updateOutputs();
    void reschedule();

    DataSpace&               data;
    Scheduler&               scheduler;
    InterruptController&     interrupts;
    const Cycles&            clock;
    Registers                regs;
    Vectors                  vectors;
    std::array<OutputPin, 3> outputs;

    u16                 cnt{0};
    u16                 per{0xFFFF};
    u16                 perBuffer{0xFFFF};
    std::array<u16, 3>  cmp{};
    std::array<u16, 3>  cmpBuffer{};
    u8                  ctrlE{0};          ///< DIR and LUPD; CMD always reads zero.
    u8                  bufferValid{0};    ///< CTRLF: PERBV, CMP0BV, CMP1BV, CMP2BV.
    std::array<bool, 3> outputLevel{};
    Cycles              lastSync{0};
    Scheduler::EventId  event{0};
};

}  // namespace siliconforge::avr
