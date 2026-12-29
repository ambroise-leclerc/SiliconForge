#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <utility>
#include <vector>

namespace siliconforge::circuit {

/// What the circuit says about itself (#128, ADR 0013): a problem, where it is, and the correction proposed when there is one.
///
/// ```json
/// {"rule": "led-without-resistor", "severity": "warning", "components": ["led-1"], "holes": ["f24"],
///  "message": "led-1 draws 180 mA without a series resistor.",
///  "fix": {"label": "Add a 220 Ω resistor", "operation": {"op": "batch", "operations": [...]}}}
/// ```
///
/// A correction is an ordinary operation of circuit::apply, worked out here: the page makes none. It is absent when no
/// free position allows it.
struct Diagnostic {
    std::string              rule;
    std::string              severity;  ///< "error", "warning" or "info".
    std::vector<std::string> components;
    std::vector<std::string> holes;
    std::string              message;
    nlohmann::json           fix;  ///< null, or {"label", "operation"}.

    [[nodiscard]] nlohmann::json toJson() const;
    /// What identifies a diagnostic from one solution to the next: the rule, the parts and the holes.
    [[nodiscard]] std::string key() const;
    [[nodiscard]] bool operator==(const Diagnostic&) const = default;
};

namespace diagnostics {

// The thresholds of the rules, named (the story asks for it).
inline constexpr double ledOvercurrentFactor = 2.0;    ///< A LED over this many times its nominal current has no limiting resistor.
inline constexpr double pinWarningAmps       = 0.020;  ///< An MCU pin beyond this gives a warning...
inline constexpr double pinErrorAmps         = 0.040;  ///< ...and beyond this an error.
inline constexpr double seriesOhms           = 220.0;  ///< The resistor proposed in series with a LED.
inline constexpr double pullDownOhms         = 10000.0;  ///< The resistor proposed on a floating input.
inline constexpr double resistorRatingWatts = 0.25;  ///< A quarter-watt axial resistor.
inline constexpr double packageRatingWatts  = 0.5;   ///< A TO-92 transistor or a small diode.
inline constexpr double reversedVolts       = 0.1;   ///< A polarized capacitor this far below zero is mounted the wrong way round.
inline constexpr double holdSeconds          = 0.150;  ///< A diagnostic must hold this long, in simulated time, to be shown.

/// One terminal of a part: its name, its hole and the net it is on.
struct Terminal {
    std::string name;
    std::string hole;
    int         net{-1};
};
/// A component as the rules see it.
struct Part {
    std::string           id;
    std::string           type;
    std::vector<Terminal> terminals;
    double                current{0};         ///< Amperes, when the type has a `current` state (LED).
    double                nominalCurrent{0};  ///< LED: the `nominalCurrent` property.
    std::string           pin;                ///< The MCU pin it is wired to (resistors crossed), empty when none.
    std::vector<std::string> ignored;         ///< `view.ignored`: the rules this part does not want to hear about.
    double                   voltage{0};         ///< Capacitor: the voltage across it, `a` relative to `b`.
    bool                  polarized{false};   ///< Capacitor: the `polarized` property.
    double                ratedVoltage{0};    ///< Capacitor: the `ratedVoltage` property, 0 when it has none.
    double                power{0};           ///< Watts dissipated (resistor, diode, transistor).
    double                ratedPower{0};      ///< What its package stands, in watts; 0 when the type is not rated.
    std::vector<std::pair<std::string, double>> outputs{};  ///< The outputs of a part that drives nets: name and amperes sourced (negative when it sinks).
    double                outputLimit{0};     ///< Absolute maximum of one output, in amperes.
    double                supplyLimit{0};     ///< Absolute maximum through the supply or the ground of the part, in amperes.
    [[nodiscard]] const Terminal* terminal(std::string_view name) const {
        for (const auto& candidate : terminals)
            if (candidate.name == name)
                return &candidate;
        return nullptr;
    }
};
/// A net: the strips and wires joined together, what it carries and how many connections arrive on it.
struct Net {
    bool                     rail{false};
    bool                     supply{false};  ///< A positive rail.
    bool                     ground{false};  ///< A negative rail.
    bool                     driven{false};  ///< A source reaches it through resistors and the like.
    int                      connections{0}; ///< Terminals, wire ends and legs of the chip that arrive on it.
    std::vector<std::string> pins;           ///< The MCU pins whose leg is on it.
    std::vector<std::string> pinsVia;        ///< The same, and those beyond resistors: what the net is fed by.
    bool                     supplyVia{false};  ///< A positive rail is on it or beyond resistors.
    bool                     groundVia{false};  ///< A negative rail is.
    /// The resistors to cross from the net to the nearest source (a pin or a positive rail) and to the ground: 0 on the
    /// net itself, `unreachable` when no resistor leads there. Which side a net is on, when resistors lead to both.
    /// The ground is no source, even with a pin on it; a path does not go through a source to the ground, nor through
    /// the ground to a source.
    static constexpr int unreachable = 1 << 20;
    int                  sourceHops{unreachable};
    int                  groundHops{unreachable};
    std::vector<std::string> holes;          ///< A hole of the board on it that something is plugged in.
};
struct Pin {
    std::string label;
    int         net{-1};
    bool        output{false};
    bool        pullUp{false};
    double      current{0};  ///< Amperes the pin gives or takes, as the solution of the circuit has it (an output, or an input clipped by its protection diodes).
    bool        read{true};  ///< False when a firmware runs and has not read the pin since its reset (Pin::ignoredByFirmware).
};
struct Wire {
    std::string id;
    std::string from, to;
    int         net{-1};
};
/// Everything the rules read, taken from the circuit once (Circuit::facts): they are functions of it, and nothing else.
struct Facts {
    nlohmann::json           description;  ///< The circuit, for the corrections.
    std::vector<Part>        parts;
    std::vector<Wire>        wires;
    std::vector<Net>         nets;
    std::vector<Pin>         pins;
    std::vector<std::string> shorts;       ///< As Circuit::shorts().
    std::vector<std::string> unconverged;  ///< The components the last solution could not settle (#137).
    std::vector<char>        stripUsed;    ///< Per strip (`columns` of rows f-j, then `columns` of rows a-e): something arrives on it.
    unsigned                 columns{0};
};

// The rules, each alone (tests/unit/CircuitDiagnosticsTests.cpp) ---------------------------------------------------------
[[nodiscard]] std::vector<Diagnostic> shortCircuit(const Facts&);
[[nodiscard]] std::vector<Diagnostic> ledWithoutResistor(const Facts&);
[[nodiscard]] std::vector<Diagnostic> ledReversed(const Facts&);
[[nodiscard]] std::vector<Diagnostic> pinOvercurrent(const Facts&);
[[nodiscard]] std::vector<Diagnostic> floatingInput(const Facts&);
[[nodiscard]] std::vector<Diagnostic> unconnectedTerminal(const Facts&);
[[nodiscard]] std::vector<Diagnostic> bothEndsSameNet(const Facts&);
/// A polarized capacitor mounted the wrong way round, and a capacitor beyond its rated voltage (#131).
[[nodiscard]] std::vector<Diagnostic> capacitorStress(const Facts&);
/// A part dissipating more than its package stands (#128, with the power of #137).
[[nodiscard]] std::vector<Diagnostic> overheating(const Facts&);
/// The non-linear solution did not settle (#137): the components in cause are named.
[[nodiscard]] std::vector<Diagnostic> notConverged(const Facts&);

/// Every rule, the diagnostics that a part ignores left out, errors first.
[[nodiscard]] std::vector<Diagnostic> all(const Facts&);

/// Keeps a diagnostic only once it has held for `holdSeconds` of simulated time (a PWM output must not make a warning
/// appear and disappear), and tells when what is shown changes.
class Monitor {
public:
    /// Feeds the diagnostics of the instant `seconds` (simulated). True when the list shown changed.
    bool update(std::vector<Diagnostic> found, double seconds);
    /// Shows `found` at once, with no hold: the emulation is paused, so nothing can flicker. True when the list changed.
    bool settle(std::vector<Diagnostic> found);
    [[nodiscard]] const std::vector<Diagnostic>& shown() const noexcept { return visible; }
    [[nodiscard]] nlohmann::json                 toJson() const;
    /// Forgets everything (a circuit loaded, a reset).
    void clear();

private:
    struct Seen {
        Diagnostic diagnostic;
        double     since{0};
    };
    std::vector<Seen>       pending;
    std::vector<Diagnostic> visible;
};

}  // namespace diagnostics
}  // namespace siliconforge::circuit
