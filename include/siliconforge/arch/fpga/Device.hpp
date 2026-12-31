#pragma once

#include <nlohmann/json_fwd.hpp>
#include <siliconforge/arch/fpga/Clocks.hpp>
#include <siliconforge/arch/fpga/Constraints.hpp>
#include <siliconforge/arch/fpga/Design.hpp>
#include <siliconforge/arch/fpga/Trace.hpp>
#include <siliconforge/core/Device.hpp>

#include <atomic>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace siliconforge::fpga {

/// An FPGA: a chip without a processor (ADR 0014, #326). Its pins are those of its package; what they do is the design
/// it was configured with, a netlist whose ports the constraints place on the pins.
///
/// Time is counted in cycles of the time base of the description (`clockHz`). The design itself knows no time: an
/// oscillator of the board, on a pin, is what makes it advance. An input changes when the circuit changes its pin; an
/// output is driven on its pin when the design changes it. The clocks a design makes inside, with the oscillator of the
/// chip or a PLL, keep a time finer than that cycle (Clocks): between them everything is exact, and the circuit sees
/// what they do at the cycle it falls in.
class Device final : public core::Device {
public:
    /// Builds the chip of a description that validate() accepted.
    explicit Device(nlohmann::json description);
    ~Device() override;

    [[nodiscard]] std::string_view name() const noexcept override { return deviceName; }
    /// The family of the vendor ("gowin.gw1ns-4"), which names its primitives; empty when the description has none.
    [[nodiscard]] std::string_view family() const noexcept { return familyName; }
    /// Makes a design of the text of a netlist for this chip: a cell that is a primitive of its vendor (an I/O buffer
    /// of Gowin) is the one the vendor models (#344); any other chip refuses it. configure() then takes the design.
    [[nodiscard]] std::expected<Design, DescriptionError> build(std::string_view netlist) const;
    [[nodiscard]] std::string_view architecture() const noexcept override { return "fpga"; }
    [[nodiscard]] u64              clockHz() const noexcept override { return timeBase; }
    [[nodiscard]] std::string_view chipJson() const noexcept override { return chip; }
    [[nodiscard]] double           supplyVoltage() const noexcept override { return supply; }

    /// Power-on: the design restarts with its initial values, the oscillators with a low level, and time from zero. The
    /// design stays configured and the pins keep the levels the circuit gives them.
    void      reset() override;
    RunResult run(Cycles budget) override;
    void      requestStop() noexcept override { stop.store(true, std::memory_order_relaxed); }

    Scheduler::EventId schedule(Cycles at, Scheduler::Callback callback) override { return scheduler.schedule(at, std::move(callback)); }
    void               cancel(Scheduler::EventId id) override { scheduler.cancel(id); }
    [[nodiscard]] Cycles cycles() const noexcept override { return clock; }

    [[nodiscard]] std::span<Pin>        pins() noexcept override { return pinList; }
    [[nodiscard]] std::span<SerialPort> serialPorts() noexcept override { return {}; }

    /// Configures the chip with a design: each constraint places a bit of a port on a pin, by its number ("10") or its
    /// name ("IOT7A"). A pull-up of a constraint is that of the pin; a pull-down is not modelled: a pin has none, and
    /// an input nothing drives reads low as it is. The design it had is replaced, and the chip restarts. A constraint that names no port of the
    /// design, a pin the package does not have or that another bit has, is refused at the line
    /// of its constraint ("/3"); the chip then keeps the design it had. A port without a constraint is left unconnected.
    [[nodiscard]] std::expected<void, DescriptionError> configure(Design design, const Constraints& constraints);
    /// Removes the design: every pin is an input again.
    void unconfigure();
    /// The design the chip runs, or null.
    [[nodiscard]] const Design* design() const noexcept { return loaded ? &*loaded : nullptr; }
    /// A bit of a port of the design that the constraints placed on a pin.
    struct Placed {
        std::size_t port{0};  ///< Among design()->ports()
        u32         bit{0};   ///< As Design counts the bits of a port
        unsigned    pin{0};   ///< The number of the pin on the package
    };
    /// Where the constraints placed the ports of the design, in the order of the pins; empty without a design.
    [[nodiscard]] std::vector<Placed> placed() const;

    /// Feeds a clock of `hz` to a pin, as an oscillator of the board does; 0 removes it. Its half period must be a whole
    /// number of cycles of the time base. A pin that already has this very clock keeps it as it runs: its phase is not
    /// started again. The clock reaches the design without going through the pin: an instrument on
    /// that pin does not see it.
    [[nodiscard]] std::expected<void, DescriptionError> setOscillator(std::string_view pin, u64 hz);
    /// Whether setOscillator() would take this clock on this pin, without changing anything.
    [[nodiscard]] std::expected<void, DescriptionError> checkOscillator(std::string_view pin, u64 hz) const;
    /// Removes every oscillator: the pins they fed follow the circuit again.
    void clearOscillators();
    /// Removes the oscillators of the pins that are not among `pins` (numbers or names), and leaves the others running.
    void keepOscillators(std::span<const std::string> pins);

    /// How this chip makes clocks inside.
    [[nodiscard]] const Clocking& clocking() const noexcept { return clockingOfChip; }
    /// The clocks the design makes with the oscillator and the PLLs of the chip, those that cannot run included.
    [[nodiscard]] std::vector<Clocks::Made> clocks() const { return internal.made(); }

    /// Records the signals a trace follows each time the design settles, from now on; null stops. The trace is not
    /// owned: it outlives the device, or is taken away first. Configuring another design takes it away, and a reset
    /// empties it: time starts again from zero.
    void record(Trace* trace);
    /// The trace that records, null when none does.
    [[nodiscard]] const Trace* recording() const noexcept { return trace; }

    /// False once the design did not settle (it oscillates): its outputs are then released, until the next reset().
    [[nodiscard]] bool settled() const noexcept { return stable; }

private:
    struct Binding {
        std::size_t port{0};
        u32         bit{0};
        bool        output{false};
        bool        pullUp{false};
        bool        level{false};  ///< What an output last drove
        Design::Input input{};     ///< An input, as the design drives it
        bool        bidirectional{false};  ///< An output the design also reads: the bit of a bidirectional port (#345)
        bool        driving{true};         ///< Whether the design last drove the pin, or released it
    };
    struct Oscillator {
        std::size_t pin{0};
        Cycles      half{1};
        Cycles      next{0};
        bool        level{false};
        Design::Input input{};  ///< The bit of the design its pin is placed on, if any
    };

    [[nodiscard]] std::optional<std::size_t> findPin(std::string_view numberOrName) const noexcept;
    void                                     start();
    void                                     release();
    void                                     resolve();
    void                                     settle();
    void                                     onPin(std::size_t index);
    void                                     show(std::size_t index, bool always);
    void                                     makeClocks();
    [[nodiscard]] std::optional<Clocks::PinClock> pinClock(std::size_t port, u32 bit) const;
    void                                     sample();

    std::string                         deviceName;
    std::string                         familyName;
    std::string                         chip;
    u64                                 timeBase{1};
    double                              supply{3.3};
    Cycles                              clock{0};
    Scheduler                           scheduler;
    std::vector<Pin>                    pinList;
    std::vector<unsigned>               pinNumbers;  ///< The number of each pin of pinList on the package
    std::optional<Design>               loaded;
    std::vector<std::optional<Binding>> bindings;    ///< Per pin
    std::vector<Oscillator>             oscillators;
    Clocking                            clockingOfChip;
    Clocks                              internal;    ///< Those the design makes
    u64                                 tick{0};     ///< The instant, in ticks of `internal` since `origin`: `clock`, and how far in that cycle
    Cycles                              origin{0};   ///< Brought near `clock` now and then, so that the ticks fit in 64 bits
    std::vector<std::size_t>            outputPins;  ///< The pins the design drives
    std::atomic<bool>                   stop{false};
    bool                                pending{false};  ///< An input changed since the design last settled
    bool                                stable{true};
    Trace*                              trace{nullptr};
};

/// Validates the description of an FPGA against schemas/fpga.schema.json and the rules a schema cannot say.
[[nodiscard]] std::expected<void, DescriptionError> validate(const nlohmann::json& description);
/// The names of the built-in descriptions (fpgas/<name>.json), in order.
[[nodiscard]] std::vector<std::string_view> builtinNames();
[[nodiscard]] nlohmann::json                builtinDescription(std::string_view name);
/// Creates a built-in FPGA by name, case-insensitively ("gw1nsr-4c"). Null for an unknown name.
[[nodiscard]] std::unique_ptr<Device> create(std::string_view name);
/// The primitives the vendor of a family models, as a netlist of generic cells (fpgas/primitives/<vendor>.json): the
/// vendor is what comes before the first dot of the family ("gowin" of "gowin.gw1ns-4"). Null for a vendor that has
/// none.
[[nodiscard]] const Netlist* primitives(std::string_view family);

}  // namespace siliconforge::fpga
