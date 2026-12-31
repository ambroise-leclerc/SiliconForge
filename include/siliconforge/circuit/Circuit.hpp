#pragma once

#include <nlohmann/json.hpp>
#include <siliconforge/circuit/Description.hpp>
#include <siliconforge/circuit/Diagnostics.hpp>
#include <siliconforge/circuit/Hd44780.hpp>
#include <siliconforge/circuit/Tft.hpp>
#include <siliconforge/core/Device.hpp>

#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace siliconforge::circuit {

/// Why Circuit::set refused a value.
enum class SetError { UnknownComponent, UnknownState, NotInteractive, OutOfRange };

/// Electrical model of a circuit on a breadboard (ADR 0005, ADR 0013): the same circuit for the interface and for the
/// tests.
///
/// The holes and the wires make nets. Power rails, MCU outputs and probes (force) are ideal voltage sources; resistors,
/// potentiometers, LEDs (a threshold and a small series resistance) and the pull-ups of the MCU inputs link the nets.
/// The node voltages are solved each time a source or a component changes. Without elements with memory each solution
/// is remembered, so a PWM output that alternates between two states costs two solves, not one per edge.
///
/// Capacitors, inductors and first-order elements (#136) carry a memory from one instant to the next: the voltage of a
/// capacitor, the current of an inductor, a value that follows its target with a time constant. They are integrated by
/// implicit Euler, driven by events: when a source changes, the memory first reaches that instant under the sources it
/// had, then the change applies; between the events the model schedules steps of its own on the MCU clock, a fortieth
/// of the shortest time constant (16 cycles to 1 ms), and stops when nothing is left to move (rest) until the next event.
/// An element faster than the clock can step is solved in steady state, and a capacitor between two rails costs nothing.
/// It is a model of a breadboard, not a SPICE simulation: no coupling, no noise, no temperature.
///
/// The circuit reads the outputs of the MCU and applies to its inputs the voltage of their net. Call update() whenever
/// a pin drive changes (Pin::subscribeDrive) and after every change made from outside (set, force).
class Circuit {
public:
    /// Builds the model of a description, which is validated first. The error carries the JSON Pointer of the fault.
    [[nodiscard]] static std::expected<std::unique_ptr<Circuit>, LoadError> create(nlohmann::json description,
                                                                                   const Library& library = Library::builtin());
    ~Circuit();
    Circuit(const Circuit&)            = delete;
    Circuit& operator=(const Circuit&) = delete;

    /// Plugs the chip of `mcu` at `chip.column`: its package pins are connected to their holes. Any device will do, with
    /// or without a processor (ADR 0014): the circuit asks it for its package, its pins and its clock. It must outlive
    /// the circuit or be detached. Fails ("/chip/column") when the package does not fit on the board.
    ///
    /// A signal generator set while there was no clock (set() cannot check its steps then) is checked here: one that
    /// this MCU cannot step (steps closer than 16 cycles, an arbitrary wave without samples) fails with
    /// "/components/<index>", and nothing is attached.
    std::expected<void, LoadError> attach(core::Device& mcu);
    /// Releases the inputs the circuit was driving and forgets the MCU.
    void detach();

    /// Solves the circuit for the current pin drives and applies the result to the MCU inputs.
    void update();
    /// Called with the MCU cycle after every change the circuit makes by itself, once it is solved: a signal generator
    /// stepping, a step of the elements with memory that changed one of them. Pin changes and what a caller does through set() are not reported here, the caller knows them. What
    /// watches the states of the components (a bounded wait of a scenario) listens here, or it would not see a voltage
    /// that crosses a threshold between two pin changes.
    void onChange(std::function<void(Cycles at)> observer) { observed = std::move(observer); }
    /// The MCU was reset: its clock restarted, so the averages start again from now, the capacitors are discharged and
    /// the inductors carry no current.
    void restart();

    /// What the elements with memory carry (the voltage of a capacitor, the current of an inductor, the value of a
    /// first-order element), by component id: {"<id>": {"type", "memory": [...]}}. A model rebuilt after an edit gets it
    /// back with remember(), into the components of the same id and type.
    [[nodiscard]] nlohmann::json memory() const;
    void                         remember(const nlohmann::json& carried);
    /// Steps the elements with memory scheduled since the circuit was built: none once everything is at rest.
    [[nodiscard]] std::uint64_t scheduledSteps() const noexcept;

    [[nodiscard]] const nlohmann::json& description() const noexcept { return source; }
    /// The voltage of the supply rail: that of the chip the circuit is attached to, 5 V before it is attached to one.
    [[nodiscard]] double                supplyVoltage() const noexcept { return supply; }
    [[nodiscard]] std::vector<std::string> componentIds() const;
    [[nodiscard]] bool                     has(std::string_view id) const noexcept;

    /// Present value of a state entry of a component ("brightness", "pressed", "position", "a.brightness"...);
    /// booleans read 0 or 1. nullopt for an unknown component or entry.
    [[nodiscard]] std::optional<double> state(std::string_view id, std::string_view name) const;
    /// Whether frame() reports a state entry as its time average (the brightness of an LED the MCU may modulate), its
    /// present value following every pulse.
    [[nodiscard]] bool averaged(std::string_view id, std::string_view name) const;
    /// Changes an interactive state entry (a button press, a potentiometer position) and solves the circuit again.
    std::expected<void, SetError> set(std::string_view id, std::string_view name, double value);
    /// The same, for a setting made before (an edit rebuilt the circuit, a session or a scenario starts): the part is as
    /// it stands once all the time it needs has passed. No contact bounces, an encoder does not turn, a sensor has reached
    /// the quantity set.
    std::expected<void, SetError> restore(std::string_view id, std::string_view name, double value);
    /// The value of a state that is a choice named by a word (a key of a keypad: "5", or "" for none); nullopt for a word
    /// that is none of its choices, or a state that is no choice.
    [[nodiscard]] std::optional<double> choice(std::string_view id, std::string_view name, std::string_view word) const;

    /// Why a state entry cannot take `value` now, or nullopt when it can: the reasons Circuit::set would refuse, with the
    /// words to tell the person. Besides the bounds of the type, a signal generator also needs its steps to stay at
    /// least 16 clock cycles apart, which depends on the clock of the MCU the circuit is attached to. The bench engine
    /// calls this before a run, so that a request beyond the capacity fails before anything executes.
    [[nodiscard]] std::optional<std::string> refusal(std::string_view id, std::string_view name, double value) const;

    /// Programs the arbitrary wave of a signal generator and selects it: `samples` in volts, each held for
    /// `period / samples.size()` seconds, then repeated. Returns why it cannot (unknown component, not a generator, too
    /// many samples, a sample or a period out of range, steps closer than 16 cycles), or nullopt.
    std::optional<std::string> program(std::string_view id, std::span<const double> samples, double period);
    /// The samples of the arbitrary wave programmed in a signal generator, empty when it has none (or `id` is not one).
    [[nodiscard]] std::vector<double> programmed(std::string_view id) const;

    /// What a signal generator can do, as numbers: electrical bounds, frequency and period ranges, steps per period,
    /// the time resolution of one clock cycle, and, with an MCU attached, the highest frequency of each wave at its
    /// clock. nullopt for a component that is not a generator.
    [[nodiscard]] std::optional<nlohmann::json> limits(std::string_view id) const;

    /// The controller of a TFT module (`tft-spi` or `tft-parallel` component): its pixels, its state and what its bus
    /// carried. nullptr when the component is not a display.
    [[nodiscard]] const Tft* display(std::string_view id) const;
    /// The controller of a character LCD (`hd44780` component): its memory, its state and the text it shows. nullptr when
    /// the component is not one.
    [[nodiscard]] const Hd44780* characterDisplay(std::string_view id) const;
    /// What a display shows, for the page to fetch when the `revision` state of the component changes: {width, height,
    /// revision, rgb565 (base64)} for a TFT; {columns, rows, revision, on, cells, cursor, blink, text} for a character LCD,
    /// `cells` giving the eight rows of dots of each cell, row by row, and `cursor` its [column, row] or null. Null when
    /// `id` is not a display. Too large to travel in every frame.
    [[nodiscard]] nlohmann::json screenImage(std::string_view id) const;

    /// A probe applies `volts` to the net of an MCU pin, like an ideal source; nullopt removes it. Returns false for a
    /// pin that is not on the board.
    bool force(std::string_view pin, std::optional<double> volts);
    /// Applies a voltage the way a user would: by turning the potentiometer whose wiper feeds this pin when there is
    /// one between the rails, otherwise with a probe.
    bool drive(std::string_view pin, double volts);
    [[nodiscard]] std::optional<double> forced(std::string_view pin) const;

    /// What feeds a pin of the chip: the supply of its I/O bank when the board gives it one of its own, else the voltage
    /// of the chip (#304). The voltage of the chip too for a pin that is not one of the chip plugged here.
    [[nodiscard]] double pinSupply(const Pin& pin) const noexcept;
    /// Voltage of the net of a hole ("e6", "T+3"), for tests and diagnostics.
    [[nodiscard]] std::optional<double> voltageAt(std::string_view hole) const;
    /// The most iterations a Newton-Raphson run took in the last solve of the non-linear elements (#137); 0 for a circuit without any.
    [[nodiscard]] int solverIterations() const noexcept;
    /// What the pin gives (positive) or takes (negative) in the last solution, in amperes: an output, or an input clipped by its protection diodes; 0 otherwise.
    [[nodiscard]] double pinCurrent(std::string_view pin) const;
    /// What the pins of one port of the chip, or of one of its I/O banks, give and take together, in amperes, both
    /// positive. The two are kept apart: the data sheets limit each on its own.
    struct PortCurrent {
        std::string port;         ///< "B" for PB0 to PB7; the number of a bank, "0".
        double      sourced{0};
        double      sunk{0};
        bool        bank{false};  ///< The pins of an I/O bank, which share a supply (#304), and not those of a port
    };
    /// The sums of what pinCurrent says, for the chip plugged in: by I/O bank for the pins whose description names one
    /// (an FPGA), by port for those named as a port ("PB5"). The ports in alphabetical order, then the banks by number.
    [[nodiscard]] std::vector<PortCurrent> portCurrents() const;
    /// Nets where two sources impose different voltages, described for a human.
    [[nodiscard]] const std::vector<std::string>& shorts() const noexcept { return shortCircuits; }
    /// Elements with memory faster than the clock can step, solved in steady state: "/components/3: time constant 1.2 µs
    /// is below what this clock can step". Known once an MCU is attached.
    [[nodiscard]] const std::vector<std::string>& warnings() const noexcept;

    /// The hole of the leg of an MCU pin ("D13", "PB5"): the top row `j` or the bottom row `a` of its column. nullopt for a name
    /// that is no pin of the chip plugged in (#134: where the agent asks to place a part near a pin).
    [[nodiscard]] std::optional<std::string> pinHole(std::string_view nameOrLabel) const;
    /// What the rules of diagnostics read (#128): the parts with their nets and currents, the nets with what they carry, the
    /// pins of the MCU, the shorts. Taken from the circuit as it is now, without solving anything.
    [[nodiscard]] diagnostics::Facts facts() const;
    /// What the circuit says about itself now: the seven rules of Diagnostics.hpp on facts(), errors first. A snapshot:
    /// diagnostics::Monitor keeps the ones that hold 150 ms of simulated time.
    [[nodiscard]] std::vector<Diagnostic> diagnose() const { return diagnostics::all(facts()); }

    /// What the interface draws: the description with the properties of every component resolved, the MCU pin each
    /// component is wired to, and the descriptions of the types in use.
    [[nodiscard]] nlohmann::json view() const;
    /// The state of every component since the previous call: time averages for what the MCU modulates (the brightness
    /// of a PWM-driven LED), present values for the rest.
    [[nodiscard]] nlohmann::json frame();

private:
    Circuit() = default;
    /// The wave of a generator starts again at the present cycle, from its first sample, and its steps are scheduled.
    std::expected<void, SetError> apply(std::string_view id, std::string_view name, double value, bool settle);
    /// A mechanical contact goes to `target`, with its bounce unless `settle`.
    void changeContact(std::size_t index, bool target, bool settle);
    void scheduleContact(std::size_t index);
    /// One transition of the quadrature of an encoder towards its steps, and the next one on the clock of the MCU.
    void turn(std::size_t index);
    void scheduleTurn(std::size_t index);
    void reprogram(std::size_t element);
    void reprogramAll();
    void scheduleStep(std::size_t element, std::uint64_t step, Cycles now);
    void stepGenerator(std::size_t element, std::uint64_t step);
    /// update() for a circuit with memory: integrate up to now, apply the sources of now, schedule the next step.
    void settle();
    void reobserve();
    void stepMemory();
    /// Before a source changes: the memory reaches the present instant under the sources it had.
    void reach();
    /// An analog input of the MCU samples: the memory reaches its instant.
    void sample();
    struct Model;
    std::unique_ptr<Model>   model;
    nlohmann::json           source;
    double                   supply{5.0};
    std::vector<std::string> shortCircuits;
    std::function<void(Cycles)> observed;
};

}  // namespace siliconforge::circuit
