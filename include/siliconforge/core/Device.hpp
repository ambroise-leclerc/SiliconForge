#pragma once

#include <siliconforge/core/Pin.hpp>
#include <siliconforge/core/Scheduler.hpp>
#include <siliconforge/core/SerialPort.hpp>
#include <siliconforge/core/Types.hpp>

#include <chrono>
#include <span>
#include <string_view>

namespace siliconforge::core {

class Processor;

/// What every chip plugged in a circuit offers, whatever it is made of (ADR 0014): an identity, a clock, pins, serial
/// ports, and time that advances. A microcontroller is a device with a processor (Mcu); an FPGA is one without.
///
/// The circuit, the instruments and the pacing of the simulation rely on this interface only. It is virtual because
/// it is crossed a few times per simulated millisecond, never per instruction (ADR 0001).
class Device {
public:
    virtual ~Device() = default;

    [[nodiscard]] virtual std::string_view name() const noexcept         = 0;
    [[nodiscard]] virtual std::string_view architecture() const noexcept = 0;
    [[nodiscard]] virtual u64              clockHz() const noexcept      = 0;

    /// Board view metadata serialized as JSON, from the loaded chip description.
    [[nodiscard]] virtual std::string_view chipJson() const noexcept {
        return "null";
    }

    /// The voltage that feeds the chip, in volts: what an output driven high gives, what the thresholds of the inputs are
    /// fractions of, and what the supply rail of its circuit carries. 5 V for a chip that says nothing.
    [[nodiscard]] virtual double supplyVoltage() const noexcept {
        return 5.0;
    }

    /// Power-on reset: clears the volatile state, keeps what was loaded and the external pin levels.
    virtual void reset() = 0;

    /// Advances until `budget` cycles have elapsed or a stop condition is met.
    virtual RunResult run(Cycles budget) = 0;
    /// Asks a run() in progress, or the next one, to return with StopReason::Requested. Safe from another thread.
    virtual void requestStop() noexcept = 0;

    /// Calls `callback` when the clock of the device reaches the absolute cycle `at`, with `cycles()` reading `at`
    /// meanwhile (ADR 0002): what simulated sources such as a signal generator use to change a voltage at an exact
    /// instant. A reset() forgets the pending calls; whoever scheduled them schedules again.
    virtual Scheduler::EventId schedule(Cycles at, Scheduler::Callback callback) = 0;
    /// Forgets a call that has not happened yet; an identifier already fired or forgotten is ignored.
    virtual void cancel(Scheduler::EventId id) = 0;

    [[nodiscard]] virtual Cycles cycles() const noexcept = 0;

    [[nodiscard]] virtual std::span<Pin>        pins() noexcept        = 0;
    [[nodiscard]] virtual std::span<SerialPort> serialPorts() noexcept = 0;

    /// The processor of the device: what loads a program, steps, and shows registers and memory. Null for a device
    /// that has none.
    [[nodiscard]] virtual Processor* processor() noexcept {
        return nullptr;
    }
    [[nodiscard]] const Processor* processor() const noexcept {
        return const_cast<Device*>(this)->processor();
    }

    // Conveniences --------------------------------------------------------------------------------------------------

    /// Finds a pin by datasheet name ("PB5") or board label ("D13").
    [[nodiscard]] Pin* pin(std::string_view nameOrLabel) noexcept {
        for (auto& candidate : pins())
            if (candidate.name() == nameOrLabel || (!candidate.label().empty() && candidate.label() == nameOrLabel))
                return &candidate;
        return nullptr;
    }

    [[nodiscard]] SerialPort* serial(std::size_t index = 0) noexcept {
        auto ports = serialPorts();
        return index < ports.size() ? &ports[index] : nullptr;
    }

    [[nodiscard]] std::chrono::nanoseconds elapsed() const noexcept {
        return std::chrono::nanoseconds{static_cast<std::int64_t>(static_cast<long double>(cycles()) * 1e9L / static_cast<long double>(clockHz()))};
    }

    template <typename Rep, typename Period>
    [[nodiscard]] Cycles cyclesFor(std::chrono::duration<Rep, Period> duration) const noexcept {
        const auto seconds = std::chrono::duration<long double>(duration).count();
        return static_cast<Cycles>(seconds * static_cast<long double>(clockHz()) + 0.5L);
    }

    template <typename Rep, typename Period>
    RunResult runFor(std::chrono::duration<Rep, Period> duration) {
        return run(cyclesFor(duration));
    }
};

}  // namespace siliconforge::core
