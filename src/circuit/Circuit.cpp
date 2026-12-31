#include <siliconforge/circuit/Circuit.hpp>
#include <siliconforge/circuit/Pcf8574.hpp>
#include <siliconforge/circuit/Peripherals.hpp>
#include <siliconforge/circuit/Semiconductors.hpp>
#include <siliconforge/circuit/Tft.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <map>
#include <numbers>
#include <numeric>
#include <numeric>
#include <queue>
#include <set>
#include <span>
#include <utility>

namespace siliconforge::circuit {
namespace {
using Json = nlohmann::json;

constexpr double pullUpResistance  = 35'000.0;  // Typical internal pull-up of an AVR input.
constexpr double ledIdeality        = 1.8;       // Ideality factor of a LED (#137).
constexpr double ledSeriesResistance = 10.0;     // Bulk and contact resistance of a 5 mm LED: the 91 mA of one on a bare pin (ngspice).
constexpr double newtonVolts       = 1e-6;      // Convergence of the Newton iteration: 1 uV...
constexpr double newtonAmperes     = 1e-9;      // ...and 1 nA,
constexpr int    newtonIterations  = 50;        // in 50 iterations at most.
// An AVR output pin when its description says nothing. mcus/*.json "electrical" carries the values of each part: the
// slopes, read at 5 V, 25 C and 20 mA, of the curves "I/O Pin Output Voltage vs. Sink/Source Current" of its data sheet.
// ATmega328P (Atmel 7810D, figures 29-8 and 29-10): 23 ohm low, 26 ohm high, rounded to the 25 ohm of this default.
// ATmega2560 (Atmel 2549Q, figures 32-23 and 32-25): 23 ohm low, 26 ohm high.
// ATtiny424 (DS40002311A, preliminary, figures 34-7 and 34-11): 23 ohm low, 27 ohm high.
constexpr double defaultOutputResistance = 25.0;
constexpr double defaultPinLimit   = 0.040;       // Absolute maximum current of a pin.
constexpr double overdrivenFactor  = 2.0;         // A LED over this many times its nominal current is overdriven.
constexpr double leakConductance   = 1e-10;     // Keeps an unconnected net solvable; it reads 0 V.
constexpr double stiffConductance  = 1e6;       // A supply held between two nets that no source fixes: 1 µΩ.
constexpr double minimumResistance = 1e-3;      // A potentiometer at the end of its track.
constexpr double absorbedCurrent   = 1e-9;      // A supply cannot take in more than numerical noise.
constexpr double conflictTolerance = 1e-9;      // A supply whose output is held at another voltage than its setpoint, however little.
constexpr double shortTolerance    = 0.05;      // Two sources closer than this agree.
constexpr std::size_t maxRemembered = 4096;
constexpr std::uint64_t generatorSteps    = 64;      // Steps in a period of a sine or a triangle.
constexpr double        minimumStepCycles = 16;      // A generator never steps faster: a solve costs far more than a few instructions.
constexpr std::size_t   maxSamples        = 4096;    // Samples of an arbitrary wave.
constexpr double        generatorVolts    = 20.0;    // Output compliance of a generator: its output stays within +-20 V.
constexpr double        minimumPeriod     = 1e-4;
constexpr double        maximumPeriod     = 10.0;
constexpr double        maximumFrequency  = 100'000.0;
// Elements with memory (#136): capacitors, inductors and first-order elements, integrated by implicit Euler.
// A step is a fortieth of the shortest time constant: implicit Euler is then within 1.2 % of the exponential after one
// time constant (a twentieth leaves 2.4 %). It is never longer than 1 ms of simulated time, nor shorter than the 16 cycles
// of a generator: a time constant below 20 such steps (320 cycles) is solved in steady state.
constexpr double      stepsPerTimeConstant = 40;
constexpr double      maximumStepSeconds   = 1e-3;
constexpr double      instantCycles        = minimumStepCycles * 20;
constexpr double      conductingAmps       = 1e-4;    // A diode that carries more says it conducts.
constexpr double      restVolts            = 1e-3;    // At rest: less than 1 mV (capacitor, first-order element)...
constexpr double      restAmperes          = 1e-6;    // ...or 1 uA (inductor) left to move.
constexpr std::size_t maxFactorizations    = 256;

/// A dense matrix factorized as P·A = L·U (partial pivoting): solving again with another right-hand side costs n².
struct Factorization {
    std::vector<double>      lu;     ///< U on and above the diagonal, the multipliers of L below.
    std::vector<std::size_t> pivot;  ///< Row swapped with each row, in order.
};

Factorization factorize(std::vector<double> a, std::size_t n) {
    Factorization result{std::move(a), std::vector<std::size_t>(n)};
    const auto    at = [&](std::size_t row, std::size_t column) -> double& { return result.lu[row * n + column]; };
    for (std::size_t column = 0; column < n; ++column) {
        auto pivot = column;
        for (auto row = column + 1; row < n; ++row)
            if (std::abs(at(row, column)) > std::abs(at(pivot, column)))
                pivot = row;
        result.pivot[column] = pivot;
        if (pivot != column)
            for (std::size_t k = 0; k < n; ++k)
                std::swap(at(column, k), at(pivot, k));
        const auto diagonal = at(column, column);
        if (diagonal == 0.0)
            continue;  // Cannot happen: every row has a leak to ground.
        for (auto row = column + 1; row < n; ++row) {
            const auto factor = at(row, column) / diagonal;
            at(row, column)   = factor;
            if (factor == 0.0)
                continue;
            for (auto k = column + 1; k < n; ++k)
                at(row, k) -= factor * at(column, k);
        }
    }
    return result;
}

/// Solves L·U·x = P·b in place: x replaces b.
void substitute(const Factorization& factors, std::vector<double>& b) {
    const auto n  = b.size();
    const auto at = [&](std::size_t row, std::size_t column) { return factors.lu[row * n + column]; };
    for (std::size_t row = 0; row < n; ++row)
        if (factors.pivot[row] != row)
            std::swap(b[row], b[factors.pivot[row]]);
    for (std::size_t row = 1; row < n; ++row)
        for (std::size_t k = 0; k < row; ++k)
            b[row] -= at(row, k) * b[k];
    for (auto row = n; row-- > 0;) {
        auto sum = b[row];
        for (auto k = row + 1; k < n; ++k)
            sum -= at(row, k) * b[k];
        const auto diagonal = at(row, row);
        b[row]              = diagonal == 0.0 ? 0.0 : sum / diagonal;
    }
}

/// A duration for a person: "1.2 µs", "350 ns", "2.5 ms".
std::string duration(double seconds) {
    if (seconds >= 1.0)
        return std::format("{:.3g} s", seconds);
    if (seconds >= 1e-3)
        return std::format("{:.3g} ms", seconds * 1e3);
    if (seconds >= 1e-6)
        return std::format("{:.3g} µs", seconds * 1e6);
    return std::format("{:.3g} ns", seconds * 1e9);
}

/// The drive of a pin as Model::key() writes it.
bool drivesOutput(char drive) { return drive == 'H' || drive == 'L'; }

/// Disjoint sets of small integers.
struct Sets {
    std::vector<int> parent;
    explicit Sets(std::size_t count) : parent(count) { std::iota(parent.begin(), parent.end(), 0); }
    int find(int item) {
        while (parent[static_cast<std::size_t>(item)] != item)
            item = parent[static_cast<std::size_t>(item)] = parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(item)])];
        return item;
    }
    void unite(int a, int b) { parent[static_cast<std::size_t>(find(a))] = find(b); }
};

/// Solves the dense system a·x = b in place by Gaussian elimination with partial pivoting; x replaces b.
void solveLinear(std::vector<double>& a, std::vector<double>& b) {
    const auto n  = b.size();
    const auto at = [&](std::size_t row, std::size_t column) -> double& { return a[row * n + column]; };
    for (std::size_t column = 0; column < n; ++column) {
        auto pivot = column;
        for (auto row = column + 1; row < n; ++row)
            if (std::abs(at(row, column)) > std::abs(at(pivot, column)))
                pivot = row;
        if (pivot != column) {
            for (std::size_t k = column; k < n; ++k)
                std::swap(at(column, k), at(pivot, k));
            std::swap(b[column], b[pivot]);
        }
        const auto diagonal = at(column, column);
        if (diagonal == 0.0)
            continue;  // Cannot happen: every row has a leak to ground.
        for (auto row = column + 1; row < n; ++row) {
            const auto factor = at(row, column) / diagonal;
            if (factor == 0.0)
                continue;
            for (std::size_t k = column; k < n; ++k)
                at(row, k) -= factor * at(column, k);
            b[row] -= factor * b[column];
        }
    }
    for (auto row = n; row-- > 0;) {
        auto sum = b[row];
        for (auto k = row + 1; k < n; ++k)
            sum -= at(row, k) * b[k];
        const auto diagonal = at(row, row);
        b[row]              = diagonal == 0.0 ? 0.0 : sum / diagonal;
    }
}
}  // namespace

struct Circuit::Model {
    struct StateEntry {
        std::string           name;
        double                value{0};
        bool                  boolean{false};
        bool                  interactive{false};
        bool                  averaged{false};  ///< Reported as its time average over a frame (LED brightness).
        bool                  integer{false};   ///< Takes whole numbers only (the steps of an encoder, a key).
        std::vector<std::string> choices;       ///< The words of the values 1, 2... of a choice (the keys of a keypad); 0 is none.
        std::optional<double> minimum;
        std::optional<double> maximum;
        double                integral{0};
    };
    struct Component {
        std::string             id;
        std::string             type;
        Json                    properties;
        std::vector<StateEntry> state;
        std::vector<int>        terminals;  ///< Nodes, in the order of the type's terminals.
        std::string             pin;        ///< MCU pin the component is wired to, when there is one.
    };
    enum class Kind { Wire, Resistor, Led, Switch, Potentiometer, Supply, Load, Meter, Display, Capacitor, Inductor, FirstOrder, Diode, Bjt, Mosfet };
    struct Element {
        Kind        kind;
        int         nodes[3]{-1, -1, -1};
        std::size_t component;
        int         stateIndex{-1};  ///< brightness, pressed or position.
        int         extraIndex{-1};  ///< current (LED, supply, load) or voltage (potentiometer), when the type declares it.
        int         limitIndex{-1};    ///< Supply: current limit.
        int         enabledIndex{-1};  ///< Supply: output enabled.
        int         voltageIndex{-1};  ///< Supply: voltage obtained; load: voltage across.
        int         modeIndex{-1};     ///< Supply: 0 off, 1 constant voltage, 2 constant current.
        bool        generator{false};  ///< A supply whose setpoint (stateIndex) follows a wave scheduled on the MCU clock.
        bool        sinks{false};      ///< A supply that is the push-pull output of a part: it takes current as well as it gives it.
        int         waveformIndex{-1}, frequencyIndex{-1}, amplitudeIndex{-1}, offsetIndex{-1}, dutyIndex{-1}, periodIndex{-1}, countIndex{-1};
        int         run{-1};           ///< Generator: index in Model::runs.
        int         screen{-1};        ///< Display: index in Model::screens.
        double      resistance{0};      ///< Also the ESR of a capacitor and the winding of an inductor.
        double      nominalCurrent{1};
        // A non-linear element (#137): a junction (LED, diode), a bipolar transistor or a MOSFET, from its data sheet.
        semiconductor::Diode  diode;
        semiconductor::Diode  body;  ///< MOSFET: the diode of its structure, from the source to the drain (turned for a P channel).
        semiconductor::Bjt    bjt;
        semiconductor::Mosfet mosfet;
        int         detailIndex[4]{-1, -1, -1, -1};  ///< The state entries of a transistor or a diode (see detail()).
        int         overdrivenIndex{-1};
        /// The booleans a part may tell about itself (#131): a transistor [overheating], a capacitor [reversed, overvoltage],
        /// a diode [conducting, breakdown]. -1 when its type does not declare them.
        int         flagIndex[2]{-1, -1};
        bool        polarized{false}, zener{false};
        double      ratedVoltage{0};
        [[nodiscard]] bool nonlinear() const noexcept { return kind == Kind::Led || kind == Kind::Diode || kind == Kind::Bjt || kind == Kind::Mosfet; }
        // An element with memory: what it carries from one instant to the next, integrated in time.
        int         chargeIndex{-1};  ///< Capacitor: charge.
        int         targetIndex{-1};  ///< First-order element: the value it moves towards.
        double      storage{0};       ///< Capacitance (F), inductance (H) or time constant (s).
        double      memory{0};        ///< Capacitor voltage, inductor current or first-order value.
        double      initial{0};       ///< The memory when the MCU starts.
        double      timeConstant{0};  ///< How fast it moves in this circuit, estimated at the last solve (s).
        bool        instant{false};   ///< Faster than the clock can step: in steady state at every solve.
        bool        inert{false};     ///< A capacitor across two rails: they hold it, it changes nothing.
        bool        invert{false};    ///< A switch closed while its state is false: the other contact of a changeover switch.
        int         equals{0};        ///< A switch closed while its state has this value (a key of a keypad); 0: while it is not zero.
        int         contact{-1};      ///< Model::contacts: the mechanical contact it follows, when it bounces or an encoder moves it.
        // A sensor (#132): a resistor whose resistance follows one of its states, the light or the temperature.
        int         sensor{0};        ///< 0 none, 1 photoresistor (logarithmic), 2 thermistor (beta equation)
        double      sensorA{0}, sensorB{0};  ///< Dark and light resistances, or the nominal resistance and beta
        int         sensorOutput{-1}; ///< The state entry that tells the resistance
        int         sensedOutput{-1}; ///< The state entry "sensed" of a sensor that answers at once, which then is what is set
        int         follows{-1};      ///< The first-order element that gives the sensor its response time, -1 when it answers at once.
        bool        response{false};  ///< A first-order element of a sensor: without a clock it answers at once.
        double      storageDown{0};   ///< ...and its time constant while its target is below its value.
        // A buzzer (#131) is a resistor that listens to its own voltage: the frequency of a passive one is that of the signal
        // across it, measured on the rising edges the solutions date to the cycle.
        bool        buzzer{false};
        bool        activeBuzzer{false};
        double      resonance{0};
        int         soundingIndex{-1}, levelIndex{-1};
        bool        wasHigh{false}, risen{false};
        Cycles      lastRise{0};
        std::array<Cycles, 9> rises{};  ///< The sliding window: the last rising edges of one same period, oldest first
        std::size_t riseCount{0};
        double      heard{0};  ///< Hz, over the periods of the window; 0 once the signal stopped
        Scheduler::EventId quiet_{0};  ///< The call that says the signal stopped, 40 ms after its last rising edge
        [[nodiscard]] bool remembers() const noexcept { return kind == Kind::Capacitor || kind == Kind::Inductor || kind == Kind::FirstOrder; }
    };
    /// A mechanical contact (#132): what a switch element reads when its state does not close it directly. With a bounce, a
    /// change of its target is a burst of transitions over that time, pseudo-random and the same from one run to the next:
    /// seeded by the id of the component, the contact and the rank of the change.
    struct Contact {
        std::size_t         component{0};
        int                 stateIndex{-1};  ///< -1: moved by an encoder.
        int                 equals{0};
        std::string         label{};           ///< Tells the contacts of one component apart in the seed.
        double              bounce{0};       ///< Seconds.
        bool                level{false};    ///< Closed now (before the inversion of an element).
        bool                target{false};   ///< Where it comes to rest.
        std::uint64_t       rank{0};         ///< Changes since the start.
        std::vector<Cycles> toggles{};         ///< The transitions still to come.
        std::size_t         next{0};
        Scheduler::EventId  event{0};
    };
    /// A rotary encoder: its two contacts walk through the quadrature, one transition at a time, until they reach its steps.
    struct Encoder {
        std::size_t        component{0};
        int                stepsIndex{-1};
        int                a{-1}, b{-1};    ///< Model::contacts.
        double             transition{0};   ///< Seconds between two transitions.
        long long          quarter{0};      ///< Transitions made: four per detent.
        long long          wanted{0};
        bool               moved{false};
        Cycles             last{0};
        Scheduler::EventId event{0};
    };
    std::vector<Contact> contacts;
    std::vector<Encoder> encoders;

    /// Every contact and encoder where it is going, at once: nothing is scheduled any more.
    void settleContacts() {
        for (auto& encoder : encoders) {
            if (encoder.event && mcu)
                mcu->cancel(encoder.event);
            encoder.event   = 0;
            encoder.moved   = false;
            encoder.quarter = encoder.wanted;
            const auto phase = ((encoder.quarter % 4) + 4) % 4;
            auto&      a = contacts[static_cast<std::size_t>(encoder.a)];
            auto&      b = contacts[static_cast<std::size_t>(encoder.b)];
            a.target = phase == 1 || phase == 2;
            b.target = phase == 2 || phase == 3;
        }
        for (auto& contact : contacts) {
            if (contact.event && mcu)
                mcu->cancel(contact.event);
            contact.event = 0;
            contact.toggles.clear();
            contact.next = 0;
            if (contact.level != contact.target) {
                contact.level = contact.target;
                topologyDirty = true;
            }
        }
        if (!encoders.empty())
            topologyDirty = true;
    }

    [[nodiscard]] bool closed(const Element& element) const {
        bool level = false;
        if (element.contact >= 0)
            level = contacts[static_cast<std::size_t>(element.contact)].level;
        else {
            const auto value = components[element.component].state[static_cast<std::size_t>(element.stateIndex)].value;
            level            = element.equals ? value == element.equals : value != 0.0;
        }
        return level != element.invert;
    }

    struct ChipPin {
        unsigned              number;
        int                   node;
        std::string           name;
        std::string           label;
        Pin*                  pin{nullptr};
        double                rHigh{defaultOutputResistance};  ///< Output resistance driving high, from the description of the MCU.
        double                rLow{defaultOutputResistance};   ///< ...and driving low.
        double                limit{defaultPinLimit};          ///< Absolute maximum current of the pin.
        std::optional<double> force;
        int                   applied{0};  ///< 0: nothing yet, 1: released, 2: a voltage.
        double                appliedVolts{0};
        double                slope{0};  ///< V/s over the last step, when the sources did not change: to date a crossing.
        std::optional<unsigned> bank;        ///< The I/O bank of the pin, when the description of the chip names one.
        double                bankVolts{0};  ///< The supply of the I/O bank of the pin, when the board gives it one of its own (#304).
        /// What feeds the pin: its output driven high, its pull-up, its protection diode and its input thresholds are at
        /// the voltage of its bank, else at the voltage of the chip.
        [[nodiscard]] double feed(double supplyVolts) const noexcept { return bankVolts > 0 ? bankVolts : supplyVolts; }
    };
    struct Solution {
        std::vector<double>      voltage;  ///< Per net.
        std::vector<char>        driven;   ///< Per net: a source reaches it through wires and components.
        std::vector<double>      value;  ///< Per element: brightness or wiper voltage.
        std::vector<std::array<double, 4>> detail;  ///< Per element: what a diode or a transistor reports (see Model::detailOf).
        std::vector<std::array<double, 3>> flow;    ///< Per element: the current each node sends into a non-linear element.
        std::vector<double>      pinOut;     ///< Per chip pin: the current leaving its net into the pin (negative when it sources).
        std::vector<std::string> unconverged;  ///< The components the Newton iteration could not settle (empty when it did).
        std::vector<double>      extra;  ///< Per element: LED, load or supply current.
        std::vector<char>        mode;   ///< Per element: the mode of a supply (0 off, 1 CV, 2 CC).
        std::vector<char>        held;    ///< Per element: a supply in CV whose positive terminal another source holds above its setpoint.
        std::vector<char>        fought;  ///< Per element: a supply in CV whose positive terminal another source holds below its setpoint.
        std::vector<std::string> fight;   ///< Per element: the conflict that made it so.
        std::vector<std::string> shorts;
        // Elements with memory only (empty without any).
        std::vector<double> memory;   ///< Per element: what it carries at the end of the step.
        std::vector<double> tau;      ///< Per element: its time constant in this circuit, in seconds.
        std::vector<char>   instant;  ///< Per element: too fast to step, solved in steady state.
        std::vector<char>   pinned;   ///< Per element: both terminals held by sources, nothing to integrate.
    };

    /// A TFT module: the nets of its terminals and the controller that decodes the wires (#64). It draws no current and
    /// drives nothing: the model reads the levels of the nets.
    struct Screen {
        std::size_t                component{0};
        bool                       parallel{false};
        std::map<std::string, int> node;   ///< Terminal name -> node.
        std::map<std::string, int> state;  ///< State entry name -> index in the component.
        Tft                        tft;
    };

    /// A character LCD: the nets of its terminals and its HD44780. It draws no current; it drives D0-D7 (or D4-D7) only
    /// during a read cycle, which drivePins hands to the MCU inputs wired to them. With an I2C backpack, a PCF8574 drives
    /// the LCD from the bus instead: P0 RS, P1 R/W, P2 E, P3 the backlight, P4-P7 D4-D7, as on the common modules.
    struct Lcd {
        std::size_t                component{0};
        std::map<std::string, int> node;   ///< Terminal name -> node.
        std::map<std::string, int> state;  ///< State entry name -> index in the component.
        Hd44780                    controller;
        std::optional<Pcf8574>     backpack;
    };

    /// A peripheral that speaks a protocol (#133): the nets of its terminals and the machine that decodes them. What it
    /// drives is written into the state entries of the supplies, the switches and the loads that its component models
    /// beside it, and the page reads what it decodes from its own state entries.
    struct Device {
        enum class Type { Shift595, Servo, Relay, Ws2812, Ds18b20, Lm75 };
        Type                       type{Type::Shift595};
        std::size_t                component{0};
        std::map<std::string, int> node;   ///< Terminal name -> node.
        std::map<std::string, int> state;  ///< State entry name -> index in the component.
        ShiftRegister595           shift;
        Servo                      servo;
        Ws2812Strip                strip;
        std::vector<int>           pixelState;  ///< The state entry of each pixel (-1 when the part has none).
        Ds18b20                    wire;
        Lm75                       sensor;
        bool                       activeLow{false};
        double                     capacitance{50e-12};  ///< Of the bus the device is on (F).
        std::map<std::string, double> lastLow;           ///< Per bus terminal: the last date at which it was low (s).
        bool                       wasEnergized{false};
        bool                       stripOn{false};  ///< The strip has been powered and has not lost its supply since.
        std::size_t                clicks{0};
    };

    /// A generator running: where its wave started, the call scheduled for its next step, its arbitrary samples.
    struct Run {
        Cycles             origin{0};
        Scheduler::EventId event{0};
        std::vector<double> samples;
    };
    Circuit*                         owner{nullptr};
    std::vector<Run>                 runs;
    std::vector<Screen>              screens;
    std::vector<Lcd>                 lcds;
    std::vector<Device>              devices;
    std::vector<Device>              deviceInitial;  ///< Each device as it was built: what a restart of the MCU brings it back to.
    bool                             devicesChanged{false};  ///< A device changed what it drives: the circuit is solved again at this instant.
    bool                             forceSolve{false};
    int                              deviceDepth{0};
    std::optional<double>            deviceWake;             ///< Seconds: the next date at which a device acts by itself.
    Scheduler::EventId               deviceEvent{0};
    Cycles                           deviceEventAt{0};  ///< When it fires.
    std::map<std::size_t, double>    busDrive;  ///< Net -> volts: what a character LCD drives during a read cycle.
    unsigned                         columns{0};
    unsigned                         chipColumn{0};
    bool                             railSplit{false};  ///< The rails are cut in the middle: two nets each (#129).
    unsigned                         splitAfter{0};     ///< The last column of the left half of a split rail.
    std::string                      chipBoard;         ///< The board that carries the chip (boards/), empty when the chip is plugged in as its package says.
    // A standalone board (#130): its points are nodes after the rails, the pins of the package that it has no point for come after them.
    std::map<std::string, int>       points;            ///< Point name -> node.
    std::vector<std::pair<int, int>> links;             ///< Nodes the traces of the board join (GND to the ground rail).
    struct FixedNode {
        int         node;
        double      volts;
        std::string what;
    };
    std::vector<FixedNode> fixedNodes;       ///< The 3V3 of a board at 5 V; the 5V, 2V5 and 1V8 of a board at 3.3 V.
    std::size_t            pointNodes{0};    ///< Nodes of the points of the board.
    std::size_t            privateNodes{0};  ///< Pins of the chip that no point reaches, while a chip is attached.
    std::vector<Component>           components;
    std::vector<Element>             elements;
    std::vector<std::pair<int, int>> wires;
    std::vector<ChipPin>             chip;
    Json                             types = Json::object();  ///< Name, description and footprint of the types in use.
    core::Device*                    mcu{nullptr};

    std::vector<int>                          netOf;
    std::size_t                               netCount{0};
    std::vector<std::size_t>                  sensors;  ///< The elements whose resistance follows a state (a photoresistor, a thermistor)
    std::size_t                               buzzers{0};  ///< Elements that listen to their voltage: nothing is measured without one.
    bool                                      topologyDirty{true};
    std::vector<std::optional<double>>        fixed;  ///< Per net, from the last solve.
    std::vector<double>                       voltage;
    std::unordered_map<std::string, Solution> remembered;
    std::vector<double>                       pinOut;       ///< Per chip pin, at the last solution: the current leaving its net into the pin.
    std::vector<std::string>                  unconverged;  ///< The components the last solution could not settle.
    int                                       iterations{0};  ///< The most iterations a Newton run took in the last solve.
    std::vector<std::array<double, 3>>        warm;  ///< The operating point of every non-linear element at the last solution: where the next one starts.
    semiconductor::Diode                      clampDiode = semiconductor::makeDiode(0.6, 1e-3, 1.0, 25.0);  ///< A protection diode of an input.
    bool                                      solving{false};
    // Time (#136): the elements with memory are integrated between the events, and between them on steps of their own.
    std::size_t                                          memories{0};       ///< Elements with memory.
    bool                                                 transient{false};  ///< Some of them is not inert: the time path.
    Cycles                                               stepAt{0};         ///< The instant the memory is at.
    std::string                                          drives;            ///< The pin drives it was integrated under.
    Scheduler::EventId                                   stepEvent{0};
    Cycles                                               stepCycles{0};  ///< Length of a regular step; 0 when nothing is to step.
    bool                                                 resting{false};
    bool                                                 quiet{false};  ///< The last step left less than the rest tolerance to move.
    bool                                                 moved{false};  ///< The last step changed some memory.
    bool                                                 steadyProbe{false};  ///< Solving the steady state (see advance()).
    double                                               steadyStep{0};       ///< The step that reaches it, in seconds.
    double                                               instantStep{0};      ///< The step of the elements too fast for the clock, in seconds.
    std::uint64_t                                        stepsScheduled{0};
    std::vector<std::string>                             warnings;
    std::unordered_map<std::string, Factorization>       factorizations;  ///< By matrix: topology, step and states.
    std::unordered_map<std::string, std::vector<double>> timeConstants;   ///< By static matrix: per element, in seconds.
    Cycles                                    lastAt{0};
    Cycles                                    frameStart{0};

    [[nodiscard]] int         railNodes() const { return railSplit ? 8 : 4; }
    [[nodiscard]] std::size_t nodeCount() const { return 2 * static_cast<std::size_t>(columns) + static_cast<std::size_t>(railNodes()) + pointNodes + privateNodes; }
    /// The node of a point of the standalone board, -1 when it has none.
    [[nodiscard]] int pointNode(const std::string& name) const {
        const auto found = points.find(name);
        return found == points.end() ? -1 : found->second;
    }

    [[nodiscard]] int node(const Hole& hole) const {
        const auto strip = static_cast<int>(columns);
        if (hole.isRail())
            return 2 * strip + (hole.row == 'T' ? 0 : 2) + (hole.polarity == '+' ? 0 : 1) + (railSplit && hole.column > splitAfter ? 4 : 0);
        return (hole.row >= 'f' ? 0 : strip) + static_cast<int>(hole.column) - 1;
    }
    [[nodiscard]] bool isRail(int nodeIndex) const { return nodeIndex >= 2 * static_cast<int>(columns) && nodeIndex < 2 * static_cast<int>(columns) + railNodes(); }
    [[nodiscard]] bool isSupplyRail(int nodeIndex) const { return isRail(nodeIndex) && (nodeIndex - 2 * static_cast<int>(columns)) % 2 == 0; }

    [[nodiscard]] std::size_t net(int nodeIndex) const { return static_cast<std::size_t>(netOf[static_cast<std::size_t>(nodeIndex)]); }

    void rebuildTopology() {
        Sets sets{nodeCount()};
        for (const auto& [from, to] : wires)
            sets.unite(from, to);
        for (const auto& [from, to] : links)
            sets.unite(from, to);
        for (const auto& element : elements) {
            if (element.kind == Kind::Wire || (element.kind == Kind::Switch && closed(element)))
                sets.unite(element.nodes[0], element.nodes[1]);
        }
        std::vector<int> index(nodeCount(), -1);
        netOf.assign(nodeCount(), 0);
        netCount = 0;
        for (std::size_t i = 0; i < nodeCount(); ++i) {
            auto& slot = index[static_cast<std::size_t>(sets.find(static_cast<int>(i)))];
            if (slot < 0)
                slot = static_cast<int>(netCount++);
            netOf[i] = slot;
        }
        topologyDirty = false;
        remembered.clear();
        // A capacitor across two rails (decoupling) is held by ideal sources: it costs nothing, the memory of the
        // solutions keeps serving. The time path is only for the elements with memory that something can move.
        transient = false;
        for (auto& element : elements) {
            if (!element.remembers())
                continue;
            const auto onRail = [&](int nodeIndex) {
                for (int rail = 0; rail < railNodes(); ++rail)
                    if (net(nodeIndex) == net(2 * static_cast<int>(columns) + rail))
                        return true;
                return false;
            };
            element.inert = element.kind == Kind::Capacitor && onRail(element.nodes[0]) && onRail(element.nodes[1]);
            transient     = transient || !element.inert;
        }
    }

    ChipPin* chipPin(std::string_view nameOrLabel) {
        for (auto& candidate : chip)
            if (!candidate.name.empty() && (candidate.name == nameOrLabel || (!candidate.label.empty() && candidate.label == nameOrLabel)))
                return &candidate;
        return nullptr;
    }

    /// The drives of the MCU pins: what a remembered solution depends on, besides what clears the memory.
    [[nodiscard]] std::string key() const {
        std::string result;
        result.reserve(chip.size());
        for (const auto& entry : chip) {
            if (!entry.pin)
                result += '-';
            else if (entry.pin->isOutput())
                result += entry.pin->state() == PinState::High ? 'H' : 'L';
            else
                result += entry.pin->hasPullUp() ? 'u' : 'i';
        }
        return result;
    }

    /// The state entry of an element, or nullptr when the type does not declare it.
    StateEntry* entryOf(const Element& element, int index) {
        return index < 0 ? nullptr : &components[element.component].state[static_cast<std::size_t>(index)];
    }

    [[nodiscard]] double number(const Element& element, int index) const {
        return components[element.component].state[static_cast<std::size_t>(index)].value;
    }

    /// Why a generator cannot step as asked, for the clock of the MCU: the steps would be closer than the minimum.
    [[nodiscard]] std::optional<std::string> spacing(std::string_view id, int waveform, double frequency, double duty, double period, std::size_t count, const core::Device* on = nullptr) const {
        const core::Device* target = on ? on : mcu;  // The MCU to be attached, when it is not yet.
        if (!target)
            return std::nullopt;
        const auto clock = static_cast<double>(target->clockHz());
        if (waveform == 3) {
            if (count < 2)
                return std::format("{} has no arbitrary wave: program its samples first", id);
            const auto step = period * clock / static_cast<double>(count);
            if (step < minimumStepCycles)
                return std::format("{} samples over {} s step every {:.3g} cycles of the {} Hz clock, below the minimum of {} cycles: use fewer samples or a longer period",
                                   count, period, step, target->clockHz(), minimumStepCycles);
            return std::nullopt;
        }
        const auto share = waveform == 1 ? std::min(duty, 100.0 - duty) / 100.0 : 1.0 / static_cast<double>(generatorSteps);
        const auto step  = clock / frequency * share;
        if (step < minimumStepCycles)
            return std::format("{} Hz {} steps every {:.3g} cycles of the {} Hz clock, below the minimum of {} cycles: the highest frequency is {:.6g} Hz",
                               frequency, waveform == 1 ? "square wave" : waveform == 0 ? "sine" : "triangle", step, target->clockHz(), minimumStepCycles,
                               std::min(maximumFrequency, clock * share / minimumStepCycles));
        return std::nullopt;
    }

    /// Voltage of step `k` of a wave.
    [[nodiscard]] double waveValue(const Element& element, const Run& run, std::uint64_t k) const {
        const auto form      = static_cast<int>(number(element, element.waveformIndex));
        const auto amplitude = number(element, element.amplitudeIndex);
        const auto offset    = number(element, element.offsetIndex);
        switch (form) {
            case 0: return offset + amplitude * std::sin(2.0 * std::numbers::pi * static_cast<double>(k % generatorSteps) / static_cast<double>(generatorSteps));
            case 1: return offset + (k % 2 == 0 ? amplitude : -amplitude);
            case 2: {
                const auto phase = static_cast<double>(k % generatorSteps) / static_cast<double>(generatorSteps);
                return offset + amplitude * (phase < 0.5 ? -1.0 + 4.0 * phase : 3.0 - 4.0 * phase);
            }
            default: return run.samples.empty() ? 0.0 : run.samples[k % run.samples.size()];
        }
    }

    /// The cycle step `k` takes effect at, from where the wave started: each step is placed from the origin, not from the
    /// previous step, so that rounding to a cycle never accumulates.
    [[nodiscard]] Cycles stepCycle(const Element& element, const Run& run, std::uint64_t k) const {
        const auto clock = static_cast<double>(mcu->clockHz());
        const auto form  = static_cast<int>(number(element, element.waveformIndex));
        double     periodCycles = 0;
        std::uint64_t perPeriod = generatorSteps;
        double     fraction     = 0;
        if (form == 3) {
            periodCycles = number(element, element.periodIndex) * clock;
            perPeriod    = std::max<std::size_t>(run.samples.size(), 1);
            fraction     = static_cast<double>(k % perPeriod) / static_cast<double>(perPeriod);
        } else if (form == 1) {
            periodCycles = clock / number(element, element.frequencyIndex);
            perPeriod    = 2;
            fraction     = k % 2 == 0 ? 0.0 : number(element, element.dutyIndex) / 100.0;
        } else {
            periodCycles = clock / number(element, element.frequencyIndex);
            fraction     = static_cast<double>(k % perPeriod) / static_cast<double>(perPeriod);
        }
        return run.origin + static_cast<Cycles>(std::llround((static_cast<double>(k / perPeriod) + fraction) * periodCycles));
    }

    /// Solves the circuit with the supplies in the modes they take as the load asks for current: a supply starts in
    /// constant voltage, goes to constant current when it would deliver more than its limit, and returns to constant
    /// voltage when the voltage it can hold in constant current exceeds its setpoint.
    ///
    /// `pins` are the drives of the MCU pins, as key() writes them. The elements with memory are integrated over `step`
    /// seconds from what they hold; with a step of zero the solution is the one of the present instant.
    Solution solve(double supplyVolts, const std::string& pins, double step) {
        std::vector<char> mode(elements.size(), 0);
        for (std::size_t i = 0; i < elements.size(); ++i)
            if (elements[i].kind == Kind::Supply && entryOf(elements[i], elements[i].enabledIndex)->value != 0.0)
                // Terminals shorted: it can only limit, unless it is asked for 0 V, which is what a short gives.
                mode[i] = !elements[i].generator && net(elements[i].nodes[0]) == net(elements[i].nodes[1]) && entryOf(elements[i], elements[i].stateIndex)->value > 0.0 ? 2 : 1;
        std::vector<char>        fought(elements.size(), 0);
        std::vector<char>        opened(elements.size(), 0);
        std::vector<std::string> fights(elements.size());
        const auto               supplies = static_cast<int>(std::ranges::count_if(elements, [](const auto& e) { return e.kind == Kind::Supply; }));
        // Modes may go both ways while the supplies settle. If they have not settled after `free` rounds (supplies
        // sharing a load can hand the limit to one another), only the one-way changes are still allowed: a supply that
        // reaches its limit stays there, and each round fixes at least one of them, so the rounds that follow end.
        const int free = 4 * supplies + 8;
        Solution  result;
        for (int round = 0; round < free + supplies + 1; ++round) {
            result           = solveOnce(supplyVolts, mode, pins, step);
            bool changed     = false;
            const bool oneWay = round >= free;
            for (std::size_t i = 0; i < elements.size(); ++i) {
                if (elements[i].kind != Kind::Supply || elements[i].generator || elements[i].sinks)
                    continue;  // A generator and a push-pull output source and sink current: they keep their mode.
                const auto setpoint = entryOf(elements[i], elements[i].stateIndex)->value;
                const auto limit    = entryOf(elements[i], elements[i].limitIndex)->value;
                if (opened[i]) {
                    // An output opened because something pushed current into it takes the regulation back as soon as
                    // the circuit lets its voltage fall below the setpoint again.
                    if (!oneWay && result.value[i] < setpoint - absorbedCurrent) {
                        mode[i]   = 1;
                        opened[i] = 0;
                        changed   = true;
                    }
                    continue;
                }
                if (result.mode[i] == 0)
                    continue;
                if (mode[i] == 1 && result.fought[i]) {
                    // Another source holds its output at a different voltage: all it can do is limit its current.
                    mode[i]   = 2;
                    fought[i] = 1;
                    fights[i] = result.fight[i];
                    changed   = true;
                } else if (mode[i] == 1 && result.extra[i] > limit * (1 + 1e-9)) {
                    mode[i] = 2;
                    changed = true;
                } else if (mode[i] == 1 && result.extra[i] < -absorbedCurrent) {
                    // Something pushes current into it and it cannot absorb any: its output opens.
                    mode[i]   = 0;
                    opened[i] = 1;
                    changed   = true;
                } else if (mode[i] == 2 && !oneWay && result.value[i] > setpoint) {
                    // Back in constant voltage, and no longer in conflict until it is placed again: what held its output
                    // below its setpoint may have gone (a lower channel that opened).
                    mode[i]   = 1;
                    fought[i] = 0;
                    fights[i].clear();
                    changed   = true;
                }
            }
            if (!changed)
                break;
        }
        // The conflict of a supply that now limits its current is no longer imposed, but it remains a short.
        for (std::size_t i = 0; i < elements.size(); ++i)
            if (fought[i] && !fights[i].empty() && std::ranges::find(result.shorts, fights[i]) == result.shorts.end())
                result.shorts.push_back(fights[i]);
        return result;
    }

    /// The current that leaves a net through the components that touch it, for the voltages of a solution.
    [[nodiscard]] double currentOut(std::size_t target, const Solution& solution, double supplyVolts, const std::string& pins) const {
        double total = 0;
        const auto flow = [&](int from, int to, double g) {
            if (net(from) == target && net(to) != target)
                total += g * (solution.voltage[net(from)] - solution.voltage[net(to)]);
            else if (net(to) == target && net(from) != target)
                total += g * (solution.voltage[net(to)] - solution.voltage[net(from)]);
        };
        for (std::size_t i = 0; i < elements.size(); ++i) {
            const auto& element = elements[i];
            switch (element.kind) {
                case Kind::Resistor: flow(element.nodes[0], element.nodes[1], 1.0 / element.resistance); break;
                case Kind::Load: flow(element.nodes[0], element.nodes[1], 1.0 / components[element.component].state[static_cast<std::size_t>(element.stateIndex)].value); break;
                case Kind::Potentiometer: {
                    const auto position = components[element.component].state[static_cast<std::size_t>(element.stateIndex)].value;
                    flow(element.nodes[0], element.nodes[1], 1.0 / std::max(element.resistance * position, minimumResistance));
                    flow(element.nodes[1], element.nodes[2], 1.0 / std::max(element.resistance * (1.0 - position), minimumResistance));
                    break;
                }
                case Kind::Led:
                case Kind::Diode:
                case Kind::Bjt:
                case Kind::Mosfet:
                    for (int n = 0; n < 3; ++n)
                        if (element.nodes[n] >= 0 && net(element.nodes[n]) == target)
                            total += solution.flow[i][static_cast<std::size_t>(n)];
                    break;
                case Kind::Capacitor:
                case Kind::Inductor: {  // Their current is known by now: from the first terminal to the second.
                    const auto through = solution.extra[i];
                    if (net(element.nodes[0]) == target && net(element.nodes[1]) != target)
                        total += through;
                    else if (net(element.nodes[1]) == target && net(element.nodes[0]) != target)
                        total -= through;
                    break;
                }
                default: break;
            }
        }
        for (std::size_t k = 0; k < chip.size(); ++k) {
            if (pins[k] == 'u' && net(chip[k].node) == target)
                total += (solution.voltage[target] - chip[k].feed(supplyVolts)) / pullUpResistance;
            if (net(chip[k].node) == target && k < solution.pinOut.size())
                total += solution.pinOut[k];  // What an output sources (negative) or an input clamp takes
        }
        return total;
    }

    /// The time constant of every element with memory in the circuit that `matrix` describes (the conductances between
    /// the unknown nets, without the elements with memory), and which ones are too fast to step at this clock. A
    /// capacitor sees its ESR plus the resistance between its terminals, an inductor its winding plus that resistance,
    /// both read from the factorized matrix. The other capacitors are short circuits there (through their ESR) and the
    /// other inductors open, so that the estimate is that of the fastest mode an element takes part in: two capacitors in
    /// series are not left to the leak of the net between them. Capacitors in parallel count as one. Remembered by matrix.
    void classify(const std::vector<double>& matrix, std::size_t unknowns, const std::vector<int>& row, std::vector<double>& tau,
                  std::vector<char>& instant, std::vector<char>& pinned) {
        instant.assign(elements.size(), 0);
        pinned.assign(elements.size(), 0);
        const auto rowOf = [&](int nodeIndex) { return row[net(nodeIndex)]; };
        for (std::size_t i = 0; i < elements.size(); ++i)
            if (elements[i].remembers() && elements[i].kind != Kind::FirstOrder)
                pinned[i] = elements[i].inert || (rowOf(elements[i].nodes[0]) < 0 && rowOf(elements[i].nodes[1]) < 0);
        // The key: the matrix, and where the terminals of each element are in it.
        std::string key(reinterpret_cast<const char*>(matrix.data()), matrix.size() * sizeof(double));
        for (std::size_t i = 0; i < elements.size(); ++i)
            if (elements[i].remembers() && !elements[i].inert) {
                const int rows[2] = {rowOf(elements[i].nodes[0]), rowOf(elements[i].nodes[1])};
                key.append(reinterpret_cast<const char*>(rows), sizeof(rows));
            }
        if (timeConstants.size() >= maxFactorizations)
            timeConstants.clear();
        const auto [found, inserted] = timeConstants.try_emplace(std::move(key));
        if (inserted) {
            auto& constants = found->second;
            constants.assign(elements.size(), 0.0);
            const auto across = [&](const Element& one, const Element& other) {
                const auto a = net(one.nodes[0]), b = net(one.nodes[1]), c = net(other.nodes[0]), d = net(other.nodes[1]);
                return (a == c && b == d) || (a == d && b == c);
            };
            for (std::size_t i = 0; i < elements.size(); ++i) {
                const auto& element = elements[i];
                if (!element.remembers() || element.inert)
                    continue;
                if (element.kind == Kind::FirstOrder)
                    continue;  // Its own constant, below: it depends on the way it goes, not on the matrix.
                const auto a = rowOf(element.nodes[0]);
                const auto b = rowOf(element.nodes[1]);
                double     seen    = 0;  // The resistance between the terminals, the sources at zero.
                double     storage = element.storage;
                auto       shorted = matrix;
                for (std::size_t j = 0; j < elements.size(); ++j) {
                    const auto& other = elements[j];
                    if (j == i || other.kind != Kind::Capacitor || other.inert)
                        continue;
                    if (element.kind == Kind::Capacitor && across(element, other)) {
                        storage += other.storage;  // In parallel: one capacitor.
                        continue;
                    }
                    const auto c = rowOf(other.nodes[0]);
                    const auto d = rowOf(other.nodes[1]);
                    const auto g = 1.0 / other.resistance;
                    if (c >= 0)
                        shorted[static_cast<std::size_t>(c) * unknowns + static_cast<std::size_t>(c)] += g;
                    if (d >= 0)
                        shorted[static_cast<std::size_t>(d) * unknowns + static_cast<std::size_t>(d)] += g;
                    if (c >= 0 && d >= 0) {
                        shorted[static_cast<std::size_t>(c) * unknowns + static_cast<std::size_t>(d)] -= g;
                        shorted[static_cast<std::size_t>(d) * unknowns + static_cast<std::size_t>(c)] -= g;
                    }
                }
                if (a >= 0 || b >= 0) {
                    const auto factors = factorize(std::move(shorted), unknowns);
                    std::vector<double> x(unknowns, 0.0);
                    if (a >= 0)
                        x[static_cast<std::size_t>(a)] += 1.0;
                    if (b >= 0)
                        x[static_cast<std::size_t>(b)] -= 1.0;
                    substitute(factors, x);
                    seen = (a >= 0 ? x[static_cast<std::size_t>(a)] : 0.0) - (b >= 0 ? x[static_cast<std::size_t>(b)] : 0.0);
                }
                constants[i] = element.kind == Kind::Capacitor ? storage * (element.resistance + seen) : storage / (element.resistance + seen);
            }
        }
        tau = found->second;
        for (std::size_t i = 0; i < elements.size(); ++i)
            if (elements[i].kind == Kind::FirstOrder)
                tau[i] = lagOf(elements[i]);
        const double clock = mcu ? static_cast<double>(mcu->clockHz()) : 0.0;
        for (std::size_t i = 0; i < elements.size(); ++i)
            if (elements[i].remembers())
                // Without a clock time does not pass: nothing is instantaneous, nothing moves.
                instant[i] = elements[i].inert || (clock > 0 && tau[i] * clock < instantCycles);
        instantStep = 0;
        for (std::size_t i = 0; i < elements.size(); ++i)
            if (instant[i] && !elements[i].inert)
                instantStep = std::max(instantStep, 1000.0 * tau[i]);
    }

    /// Solves a·x = b in place, with the factorization of `a` remembered: the steps of a transient reuse it.
    void solveFactorized(const std::vector<double>& a, std::vector<double>& b) {
        std::string key(reinterpret_cast<const char*>(a.data()), a.size() * sizeof(double));
        if (factorizations.size() >= maxFactorizations)
            factorizations.clear();
        const auto [found, inserted] = factorizations.try_emplace(std::move(key));
        if (inserted)
            found->second = factorize(a, b.size());
        substitute(found->second, b);
    }

    /// The step an element is integrated over: the elements too fast for the clock are integrated over a thousand times
    /// the longest of their time constants at every solve, the present instant included, so that they are always settled
    /// to 0.1 %. They share that step: two such capacitors in series still divide by their capacitances, which a steady
    /// state with open capacitors would not.
    [[nodiscard]] double stepOf(double step, bool fast) const { return steadyProbe ? steadyStep : fast ? std::max(step, instantStep) : step; }

    /// What element `i` with memory carries at the end of a step of `step` seconds, from the voltages of the solution:
    /// its memory, its voltage or value, its current.
    void integrate(std::size_t i, Solution& result, double step, bool fast, bool open) {
        const auto& element = elements[i];
        if (element.kind == Kind::FirstOrder) {
            const auto target = number(element, element.targetIndex);
            // The exact exponential: unconditionally stable, and right whatever the step.
            result.memory[i] = fast || steadyProbe ? target : responded(element, step);
            result.value[i]  = result.memory[i];
            return;
        }
        const auto across = result.voltage[net(element.nodes[0])] - result.voltage[net(element.nodes[1])];
        result.value[i]   = across;
        const auto h      = stepOf(step, fast);
        if (element.kind == Kind::Capacitor) {
            if (open || element.inert) {  // Open, in steady state: it holds what is across it.
                result.memory[i] = across;
                return;
            }
            const auto current = (across - element.memory) / (element.resistance + h / element.storage);
            result.extra[i]    = current;
            result.memory[i]   = element.memory + h / element.storage * current;
            result.value[i]    = result.memory[i];
        } else {
            const auto current = steadyProbe ? across / element.resistance
                                             : (h * across + element.memory * element.storage) / (element.storage + element.resistance * h);
            result.extra[i]  = current;
            result.memory[i] = current;
        }
    }

    /// The time constant of a first-order element, the way it is going.
    [[nodiscard]] double lagOf(const Element& element) const {
        return element.response && number(element, element.targetIndex) < element.memory ? element.storageDown : element.storage;
    }

    /// What a first-order element holds `step` seconds from now: the exact exponential, unconditionally stable and right
    /// whatever the step. A sensor without a clock, or without a time constant, answers at once.
    [[nodiscard]] double responded(const Element& element, double step) const {
        const auto target = number(element, element.targetIndex);
        const auto tau    = lagOf(element);
        if (steadyProbe || tau <= 0 || (element.response && !mcu))
            return target;
        return target + (element.memory - target) * std::exp(-step / tau);
    }

    Solution solveOnce(double supplyVolts, const std::vector<char>& supplyMode, const std::string& pins, double step) {
        for (const auto index : sensors)  // A sensor with a response time takes the resistance it reaches at the end of the step.
            if (const auto follows = elements[index].follows; follows >= 0)
                elements[index].resistance = sensorResistance(elements[index], responded(elements[static_cast<std::size_t>(follows)], step));
        Solution result;
        result.fought.assign(elements.size(), 0);
        result.held.assign(elements.size(), 0);
        result.fight.assign(elements.size(), {});
        fixed.assign(netCount, std::nullopt);
        std::vector<std::string> origin(netCount);
        const auto               impose = [&](std::size_t target, double volts, std::string what) {
            if (!fixed[target]) {
                fixed[target]  = volts;
                origin[target] = std::move(what);
            } else if (std::abs(*fixed[target] - volts) > shortTolerance) {
                result.shorts.push_back(std::format("Short circuit: {} ({:.3g} V) and {} ({:.3g} V) are connected together", origin[target],
                                                    *fixed[target], what, volts));
            }
        };
        for (int rail = 0; rail < railNodes(); ++rail) {
            const auto nodeIndex = 2 * static_cast<int>(columns) + rail;
            impose(net(nodeIndex), isSupplyRail(nodeIndex) ? supplyVolts : 0.0, isSupplyRail(nodeIndex) ? "the supply rail" : "the ground rail");
        }
        for (const auto& fixedNode : fixedNodes)
            impose(net(fixedNode.node), fixedNode.volts, fixedNode.what);
        for (const auto& entry : chip)
            if (entry.force)
                impose(net(entry.node), *entry.force, "the probe on " + (entry.label.empty() ? entry.name : entry.label));
        // A supply in constant voltage holds its positive terminal above its negative one, once that one is fixed:
        // the supplies are placed in turn, so that one may be stacked on another.
        std::vector<char> placed(elements.size(), 0);
        for (std::size_t round = 0; round < elements.size(); ++round) {
            // The supplies that can be placed this round go from the highest voltage to the lowest, whatever their order
            // in the description: a supply cannot sink current, so the highest one holds a net they share and the
            // others, driven above their setpoint, deliver nothing.
            std::vector<std::pair<double, std::size_t>> ready;
            for (std::size_t i = 0; i < elements.size(); ++i) {
                const auto& element = elements[i];
                if (element.kind != Kind::Supply || supplyMode[i] != 1 || placed[i])
                    continue;
                const auto& reference = fixed[net(element.nodes[1])];
                if (reference)
                    ready.emplace_back(*reference + entryOf(element, element.stateIndex)->value, i);
            }
            std::ranges::sort(ready, [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
            for (const auto& [wanted, i] : ready) {
                const auto& element = elements[i];
                const auto  before  = result.shorts.size();
                // Held below its setpoint, it is overloaded and can only limit its current; held above, it is driven by
                // the other source and delivers nothing: it stays in constant voltage.
                const auto& held = fixed[net(element.nodes[0])];
                // A generator has no such leniency: another source at another voltage on its output is a short.
                if (!element.generator && held && *held < wanted - conflictTolerance)
                    result.fought[i] = 1;
                else if (!element.generator && held && *held > wanted + conflictTolerance)
                    result.held[i] = 1;
                // Driven above its setpoint it merely delivers nothing, as a supply behind a diode would: that is no short.
                if (!result.held[i])
                    impose(net(element.nodes[0]), wanted, "supply " + components[element.component].id);
                if (result.shorts.size() > before)
                    result.fight[i] = result.shorts[before];
                placed[i] = true;
            }
            if (ready.empty())
                break;
        }
        // A supply whose negative terminal is not fixed yet (stacked on a supply in constant current, say) is held by
        // a very stiff branch between its terminals, as long as its negative terminal reaches a fixed net through the
        // other components and supplies. One that reaches nothing has no reference: it delivers nothing.
        std::vector<char> active(elements.size(), 0);
        std::vector<char> stiff(elements.size(), 0);
        for (std::size_t i = 0; i < elements.size(); ++i) {
            if (elements[i].kind != Kind::Supply || supplyMode[i] == 0)
                continue;
            if (supplyMode[i] == 1 && net(elements[i].nodes[0]) == net(elements[i].nodes[1])) {
                active[i] = 1;  // A 0 V channel with its terminals together: nothing to hold, nothing delivered.
                continue;
            }
            if (fixed[net(elements[i].nodes[1])] && (supplyMode[i] == 2 || placed[i])) {
                active[i] = 1;
                continue;
            }
            Sets group{netCount};
            for (std::size_t j = 0; j < elements.size(); ++j) {
                const auto& other = elements[j];
                const bool  joined = other.kind == Kind::Resistor || other.kind == Kind::Load || other.nonlinear() || other.kind == Kind::Potentiometer
                                   || other.kind == Kind::Capacitor || other.kind == Kind::Inductor || (other.kind == Kind::Supply && j != i && supplyMode[j] != 0);
                if (!joined)
                    continue;
                group.unite(static_cast<int>(net(other.nodes[0])), static_cast<int>(net(other.nodes[1])));
                if (other.kind == Kind::Potentiometer || other.kind == Kind::Bjt || other.kind == Kind::Mosfet)
                    group.unite(static_cast<int>(net(other.nodes[1])), static_cast<int>(net(other.nodes[2])));
            }
            bool referenced = false;
            // An input with its pull-up on is tied to the supply rail through 35 kohm: that is a reference too.
            for (std::size_t k = 0; k < chip.size(); ++k)
                if (pins[k] == 'u' && group.find(static_cast<int>(net(chip[k].node))) == group.find(static_cast<int>(net(elements[i].nodes[1]))))
                    referenced = true;
            for (std::size_t k = 0; k < chip.size() && !referenced; ++k)  // An output is a source too
                referenced = drivesOutput(pins[k]) && group.find(static_cast<int>(net(chip[k].node))) == group.find(static_cast<int>(net(elements[i].nodes[1])));
            for (std::size_t n = 0; n < netCount && !referenced; ++n)
                referenced = fixed[n] && group.find(static_cast<int>(n)) == group.find(static_cast<int>(net(elements[i].nodes[1])));
            if (!referenced)
                continue;
            active[i] = 1;
            stiff[i]  = supplyMode[i] == 1;
        }

        // Unknowns: the nets a component or a pull-up touches and that no source fixes.
        std::vector<int> row(netCount, -1);
        std::size_t      unknowns = 0;
        const auto       touch    = [&](int nodeIndex) {
            const auto target = net(nodeIndex);
            if (!fixed[target] && row[target] < 0)
                row[target] = static_cast<int>(unknowns++);
        };
        for (const auto& element : elements) {
            if (element.kind == Kind::Wire || element.kind == Kind::Switch || element.kind == Kind::Supply || element.kind == Kind::Meter || element.kind == Kind::Display
                || element.kind == Kind::FirstOrder || element.inert)
                continue;
            touch(element.nodes[0]);
            touch(element.nodes[1]);
            if (element.kind == Kind::Potentiometer || element.kind == Kind::Bjt || element.kind == Kind::Mosfet)
                touch(element.nodes[2]);
        }
        for (std::size_t i = 0; i < elements.size(); ++i)
            if (active[i] && (supplyMode[i] == 2 || stiff[i])) {
                touch(elements[i].nodes[0]);
                touch(elements[i].nodes[1]);
            }
        for (std::size_t k = 0; k < chip.size(); ++k)
            if (pins[k] == 'u' || drivesOutput(pins[k]))
                touch(chip[k].node);

        result.voltage.assign(netCount, 0.0);
        for (std::size_t i = 0; i < netCount; ++i)
            if (fixed[i])
                result.voltage[i] = *fixed[i];

        // The non-linear elements (#137): Newton-Raphson on the nodal system. Each iteration linearizes every junction and
        // transistor at its operating point (the companion model: a conductance and a current source), solves, then moves the
        // operating point to the new voltages, with the steps limited as SPICE does (`pnjlim`) so that an exponential never
        // overflows. It starts from where the last solution left them.
        const bool anyNonlinear = std::ranges::any_of(elements, [](const Element& element) { return element.nonlinear(); });
        std::vector<char> clamped(chip.size(), 0);  // Inputs whose protection diodes conduct: beyond a diode drop of a rail.
        std::vector<std::array<double, 3>> operating(elements.size(), std::array<double, 3>{0, 0, 0});
        if (warm.size() == elements.size())
            operating = warm;
        std::vector<std::array<double, 2>> clampOperating(chip.size(), std::array<double, 2>{0, 0});
        std::vector<double> matrix;
        std::vector<double> right;
        std::vector<double> tau;
        std::vector<char>   instant, pinned;
        if (memories && unknowns == 0)  // Every net is held by a source: the elements with memory have nothing to move.
            classify(matrix, unknowns, row, tau, instant, pinned);
        double gminNow = semiconductor::gmin;
        std::vector<std::string> blamed;  // The components of the last iteration that was not settled

        // What an element sends into its nodes, linearized at its operating point: i_k = sum_n g[k][n] V_n + c[k].
        struct Companion {
            double g[3][3]{};
            double c[3]{};
        };
        const auto companion = [&](const Element& element, const std::array<double, 3>& op) {
            Companion stamp;
            const auto between = [&](int a, int b, double conductance) {  // A conductance between two of the nodes
                stamp.g[a][a] += conductance;
                stamp.g[b][b] += conductance;
                stamp.g[a][b] -= conductance;
                stamp.g[b][a] -= conductance;
            };
            switch (element.kind) {
                case Kind::Led:
                case Kind::Diode: {
                    const auto branch = semiconductor::evaluate(element.diode, op[0]);
                    between(0, 1, branch.conductance + gminNow);
                    stamp.c[0] = branch.current - branch.conductance * op[0];
                    stamp.c[1] = -stamp.c[0];
                    break;
                }
                case Kind::Bjt: {
                    const auto s     = element.bjt.polarity;
                    const auto point = semiconductor::evaluate(element.bjt, op[0], op[1]);
                    // Nodes: 0 collector, 1 base, 2 emitter. vbe = s (Vb - Ve), vbc = s (Vb - Vc).
                    stamp.g[0][1] = point.icVbe + point.icVbc;
                    stamp.g[0][2] = -point.icVbe;
                    stamp.g[0][0] = -point.icVbc;
                    stamp.g[1][1] = point.ibVbe + point.ibVbc;
                    stamp.g[1][2] = -point.ibVbe;
                    stamp.g[1][0] = -point.ibVbc;
                    for (int n = 0; n < 3; ++n)
                        stamp.g[2][n] = -stamp.g[0][n] - stamp.g[1][n];
                    stamp.c[0] = s * point.ic - s * (point.icVbe * op[0] + point.icVbc * op[1]);
                    stamp.c[1] = s * point.ib - s * (point.ibVbe * op[0] + point.ibVbc * op[1]);
                    stamp.c[2] = -stamp.c[0] - stamp.c[1];
                    between(1, 2, gminNow);
                    between(1, 0, gminNow);
                    break;
                }
                case Kind::Mosfet: {
                    // Nodes: 0 drain, 1 gate, 2 source. vgs = s (Vg - Vs), vds = s (Vd - Vs).
                    const auto s     = element.mosfet.polarity;
                    const auto point = semiconductor::evaluate(element.mosfet, op[0], op[1]);
                    stamp.g[0][1] = point.gm;
                    stamp.g[0][0] = point.gds;
                    stamp.g[0][2] = -point.gm - point.gds;
                    for (int n = 0; n < 3; ++n)
                        stamp.g[2][n] = -stamp.g[0][n];
                    stamp.c[0] = s * point.id - s * (point.gm * op[0] + point.gds * op[1]);
                    stamp.c[2] = -stamp.c[0];
                    // The diode of the structure, from the source to the drain (turned for a P channel).
                    const auto body = semiconductor::evaluate(element.body, op[2]);
                    between(2, 0, body.conductance + gminNow);
                    stamp.c[2] += s * (body.current - body.conductance * op[2]);
                    stamp.c[0] -= s * (body.current - body.conductance * op[2]);
                    break;
                }
                default: break;
            }
            return stamp;
        };
        // The junction voltages an element sees for the node voltages `v`.
        const auto junctions = [&](const Element& element) {
            std::array<double, 3> u{0, 0, 0};
            const auto            at = [&](int n) { return result.voltage[net(element.nodes[n])]; };
            switch (element.kind) {
                case Kind::Led:
                case Kind::Diode: u[0] = at(0) - at(1); break;
                case Kind::Bjt:
                    u[0] = element.bjt.polarity * (at(1) - at(2));
                    u[1] = element.bjt.polarity * (at(1) - at(0));
                    break;
                case Kind::Mosfet:
                    u[0] = element.mosfet.polarity * (at(1) - at(2));
                    u[1] = element.mosfet.polarity * (at(0) - at(2));
                    u[2] = element.mosfet.polarity * (at(2) - at(0));
                    break;
                default: break;
            }
            return u;
        };

        // One Newton iteration: stamp, solve, move the operating points. False while something is not settled.
        const auto iterate = [&](bool first) -> bool {
            matrix.assign(unknowns * unknowns, 0.0);
            right.assign(unknowns, 0.0);
            // A conductance between two nets; `to` may be a fixed net or, as a negative value, an explicit voltage.
            const auto conductance = [&](std::size_t from, std::size_t to, double g) {
                if (from == to)
                    return;
                const auto a = row[from];
                const auto b = row[to];
                if (a >= 0) {
                    matrix[static_cast<std::size_t>(a) * unknowns + static_cast<std::size_t>(a)] += g;
                    if (b >= 0)
                        matrix[static_cast<std::size_t>(a) * unknowns + static_cast<std::size_t>(b)] -= g;
                    else
                        right[static_cast<std::size_t>(a)] += g * result.voltage[to];
                }
                if (b >= 0) {
                    matrix[static_cast<std::size_t>(b) * unknowns + static_cast<std::size_t>(b)] += g;
                    if (a >= 0)
                        matrix[static_cast<std::size_t>(b) * unknowns + static_cast<std::size_t>(a)] -= g;
                    else
                        right[static_cast<std::size_t>(b)] += g * result.voltage[from];
                }
            };
            const auto inject = [&](std::size_t into, double current) {
                if (row[into] >= 0)
                    right[static_cast<std::size_t>(row[into])] += current;
            };
            for (std::size_t i = 0; i < unknowns; ++i)
                matrix[i * unknowns + i] += leakConductance;
            for (std::size_t i = 0; i < elements.size(); ++i) {
                const auto& element = elements[i];
                switch (element.kind) {
                    case Kind::Resistor: conductance(net(element.nodes[0]), net(element.nodes[1]), 1.0 / element.resistance); break;
                    case Kind::Load: conductance(net(element.nodes[0]), net(element.nodes[1]), 1.0 / entryOf(element, element.stateIndex)->value); break;
                    case Kind::Supply:
                        if (active[i] && stiff[i]) {  // An ideal source as a Norton pair: a conductance and the current it pushes.
                            const auto setpoint = entryOf(element, element.stateIndex)->value;
                            conductance(net(element.nodes[0]), net(element.nodes[1]), stiffConductance);
                            inject(net(element.nodes[0]), stiffConductance * setpoint);
                            inject(net(element.nodes[1]), -stiffConductance * setpoint);
                        } else if (active[i] && supplyMode[i] == 2) {  // A current source: the limit leaves the negative terminal and enters the positive one.
                            const auto limit = entryOf(element, element.limitIndex)->value;
                            inject(net(element.nodes[0]), limit);
                            inject(net(element.nodes[1]), -limit);
                        }
                        break;
                    case Kind::Potentiometer: {
                        const auto position = components[element.component].state[static_cast<std::size_t>(element.stateIndex)].value;
                        conductance(net(element.nodes[0]), net(element.nodes[1]), 1.0 / std::max(element.resistance * position, minimumResistance));
                        conductance(net(element.nodes[1]), net(element.nodes[2]), 1.0 / std::max(element.resistance * (1.0 - position), minimumResistance));
                        break;
                    }
                    case Kind::Led:
                    case Kind::Diode:
                    case Kind::Bjt:
                    case Kind::Mosfet: {
                        const auto stamp = companion(element, operating[i]);
                        const int  count = element.kind == Kind::Led || element.kind == Kind::Diode ? 2 : 3;
                        for (int k = 0; k < count; ++k) {
                            const auto r = row[net(element.nodes[k])];
                            if (r < 0)
                                continue;
                            for (int n = 0; n < count; ++n) {
                                const auto column = row[net(element.nodes[n])];
                                if (column >= 0)
                                    matrix[static_cast<std::size_t>(r) * unknowns + static_cast<std::size_t>(column)] += stamp.g[k][n];
                                else
                                    right[static_cast<std::size_t>(r)] -= stamp.g[k][n] * result.voltage[net(element.nodes[n])];
                            }
                            right[static_cast<std::size_t>(r)] -= stamp.c[k];
                        }
                        break;
                    }
                    default: break;
                }
            }
            for (std::size_t k = 0; k < chip.size(); ++k) {
                const auto target = net(chip[k].node);
                if (row[target] < 0)
                    continue;
                const auto r = static_cast<std::size_t>(row[target]);
                if (pins[k] == 'u') {
                    matrix[r * unknowns + r] += 1.0 / pullUpResistance;
                    right[r] += chip[k].feed(supplyVolts) / pullUpResistance;
                } else if (drivesOutput(pins[k])) {
                    // An output is its rail behind its output resistance (a Thevenin source), not an ideal source.
                    const auto g = 1.0 / (pins[k] == 'H' ? chip[k].rHigh : chip[k].rLow);
                    matrix[r * unknowns + r] += g;
                    right[r] += g * (pins[k] == 'H' ? chip[k].feed(supplyVolts) : 0.0);
                }
                if (clamped[k]) {  // The protection diodes of an input, towards the supply and the ground
                    const auto up   = semiconductor::evaluate(clampDiode, clampOperating[k][0]);
                    const auto down = semiconductor::evaluate(clampDiode, clampOperating[k][1]);
                    matrix[r * unknowns + r] += up.conductance + down.conductance + 2.0 * gminNow;
                    right[r] -= (up.current - up.conductance * (clampOperating[k][0] + chip[k].feed(supplyVolts))) + gminNow * -chip[k].feed(supplyVolts);
                    right[r] -= -down.current + down.conductance * clampOperating[k][1];
                }
            }
            if (memories) {
                classify(matrix, unknowns, row, tau, instant, pinned);
                for (std::size_t i = 0; i < elements.size(); ++i) {
                    const auto& element = elements[i];
                    const auto h = stepOf(step, instant[i] != 0);
                    if (steadyProbe && element.kind == Kind::Inductor) {  // In steady state: its winding only.
                        conductance(net(element.nodes[0]), net(element.nodes[1]), 1.0 / element.resistance);
                    } else if ((steadyProbe && isolated(i, tau[i])) || element.inert || element.kind == Kind::FirstOrder) {
                        continue;  // A capacitor in steady state is open; a first-order element touches no net.
                    } else if (element.kind == Kind::Capacitor) {
                        // Implicit Euler: its ESR in series with h/C, behind the voltage it held (a Norton pair).
                        const auto g = 1.0 / (element.resistance + h / element.storage);
                        conductance(net(element.nodes[0]), net(element.nodes[1]), g);
                        inject(net(element.nodes[0]), g * element.memory);
                        inject(net(element.nodes[1]), -g * element.memory);
                    } else if (element.kind == Kind::Inductor) {
                        // Implicit Euler, the dual: a conductance h/(L + R·h) and the current it carried, scaled.
                        const auto g       = h / (element.storage + element.resistance * h);
                        const auto carried = element.memory * element.storage / (element.storage + element.resistance * h);
                        conductance(net(element.nodes[0]), net(element.nodes[1]), g);
                        inject(net(element.nodes[0]), -carried);
                        inject(net(element.nodes[1]), carried);
                    }
                }
            }
            const bool iterative = anyNonlinear || std::ranges::any_of(clamped, [](char c) { return c != 0; });
            const auto previous  = iterative ? result.voltage : std::vector<double>{};  // Only a Newton iteration measures a shift.
            if (transient && !anyNonlinear && !std::ranges::any_of(clamped, [](char c) { return c != 0; }))
                solveFactorized(matrix, right);
            else
                solveLinear(matrix, right);
            // Never a NaN in the state: a solution that is not a number is dropped and the iteration is not settled.
            if (!std::ranges::all_of(right, [](double v) { return std::isfinite(v); }))
                return false;
            double shift = 0;
            for (std::size_t i = 0; i < netCount; ++i)
                if (row[i] >= 0) {
                    result.voltage[i] = right[static_cast<std::size_t>(row[i])];
                    if (iterative)
                        shift = std::max(shift, std::abs(result.voltage[i] - previous[i]));
                }
            if (!iterative)
                return true;  // Linear: one iteration is the solution.
            // Move the operating points to the new voltages, limited, and see whether anything is left to settle.
            bool settled = !first && shift <= newtonVolts;
            blamed.clear();
            const auto note = [&](const Element& element, bool unsettled) {
                if (unsettled && std::ranges::find(blamed, components[element.component].id) == blamed.end())
                    blamed.push_back(components[element.component].id);
            };
            const auto limited = [&](double next, double before, const semiconductor::Diode& diode) {
                bool changed = false;
                const auto value = semiconductor::limitJunction(next, before, diode.nvt(), diode.critical(), changed);
                return std::pair{value, changed};
            };
            for (std::size_t i = 0; i < elements.size(); ++i) {
                const auto& element = elements[i];
                if (!element.nonlinear())
                    continue;
                const auto            u = junctions(element);
                std::array<double, 3> next = operating[i];
                bool                  unsettled = false;
                double                currentBefore = 0, currentAfter = 0;
                switch (element.kind) {
                    case Kind::Led:
                    case Kind::Diode: {
                        const auto [value, changed] = limited(u[0], operating[i][0], element.diode);
                        next[0]                     = value;
                        currentBefore               = semiconductor::evaluate(element.diode, operating[i][0]).current;
                        currentAfter                = semiconductor::evaluate(element.diode, u[0]).current;
                        unsettled                   = changed;
                        break;
                    }
                    case Kind::Bjt: {
                        bool one = false, two = false;
                        const auto critical = element.bjt.critical();
                        next[0]             = semiconductor::limitJunction(u[0], operating[i][0], semiconductor::thermalVoltage, critical, one);
                        next[1]             = semiconductor::limitJunction(u[1], operating[i][1], semiconductor::thermalVoltage, critical, two);
                        const auto old      = semiconductor::evaluate(element.bjt, operating[i][0], operating[i][1]);
                        const auto now      = semiconductor::evaluate(element.bjt, u[0], u[1]);
                        currentBefore       = old.ic + old.ib;
                        currentAfter        = now.ic + now.ib;
                        unsettled           = one || two;
                        break;
                    }
                    case Kind::Mosfet: {
                        // The controlling voltages move by a few volts at a time; the diode of the structure as any junction.
                        next[0] = operating[i][0] + std::clamp(u[0] - operating[i][0], -2.0, 2.0);
                        next[1] = operating[i][1] + std::clamp(u[1] - operating[i][1], -3.0, 3.0);
                        const auto [value, changed] = limited(u[2], operating[i][2], element.body);
                        next[2]                     = value;
                        const auto old              = semiconductor::evaluate(element.mosfet, operating[i][0], operating[i][1]);
                        const auto now              = semiconductor::evaluate(element.mosfet, u[0], u[1]);
                        currentBefore = old.id + semiconductor::evaluate(element.body, operating[i][2]).current;
                        currentAfter  = now.id + semiconductor::evaluate(element.body, u[2]).current;
                        unsettled     = changed || next[0] != u[0] || next[1] != u[1];
                        break;
                    }
                    default: break;
                }
                unsettled = unsettled || std::abs(currentAfter - currentBefore) > newtonAmperes + 1e-6 * std::abs(currentAfter);
                for (std::size_t j = 0; j < 3; ++j)
                    unsettled = unsettled || std::abs(u[j] - operating[i][j]) > newtonVolts;
                operating[i] = next;
                if (unsettled)
                    settled = false;
                note(element, unsettled);
            }
            for (std::size_t k = 0; k < chip.size(); ++k) {
                if (!clamped[k])
                    continue;
                const auto volts = result.voltage[net(chip[k].node)];
                const std::array<double, 2> u{volts - chip[k].feed(supplyVolts), -volts};
                for (std::size_t j = 0; j < 2; ++j) {
                    const auto [value, changed] = limited(u[j], clampOperating[k][j], clampDiode);
                    const auto old              = semiconductor::evaluate(clampDiode, clampOperating[k][j]).current;
                    const auto now              = semiconductor::evaluate(clampDiode, u[j]).current;
                    const bool unsettled = changed || std::abs(now - old) > newtonAmperes || std::abs(u[j] - clampOperating[k][j]) > newtonVolts;
                    clampOperating[k][j] = value;
                    if (unsettled)
                        settled = false;
                }
            }
            return settled;
        };
        int used = 0;
        const auto newton = [&](int limit) {
            for (int iteration = 0; iteration < limit; ++iteration) {
                const bool settled = iterate(iteration == 0);
                used               = std::max(used, iteration + 1);
                if (!std::ranges::all_of(right, [](double v) { return std::isfinite(v); }))
                    return false;  // iterate() left the voltages as they were: never a NaN in the state.
                if (settled)
                    return true;
            }
            return false;
        };
        bool converged = unknowns == 0;
        if (unknowns > 0) {
            constexpr int clampRounds = 4;  // Solutions tried while pins get clamped: each one may clamp more
            for (int round = 0; round < clampRounds; ++round) {
                converged = newton(anyNonlinear || round > 0 ? newtonIterations : 1);
                if (!converged && (anyNonlinear || round > 0)) {  // Round > 0: the protection diodes of a clamped input are junctions too.
                    // A second chance: gmin stepping. A large conductance across every junction makes the problem almost linear;
                    // it starts at 1 mS and is lowered two decades at a time, down to 1 pS, each level starting from the previous solution.
                    std::ranges::fill(operating, std::array<double, 3>{0, 0, 0});
                    std::ranges::fill(clampOperating, std::array<double, 2>{0, 0});
                    for (const auto level : {1e-3, 1e-5, 1e-7, 1e-9, semiconductor::gmin}) {
                        gminNow   = level;
                        converged = newton(newtonIterations);
                        if (!converged)
                            break;
                    }
                    gminNow = semiconductor::gmin;
                }
                // The input pins whose voltage goes beyond a diode drop of a rail are clamped by their protection diodes.
                bool added = false;
                for (std::size_t k = 0; k < chip.size(); ++k) {
                    const auto target = net(chip[k].node);
                    if (clamped[k] || drivesOutput(pins[k]) || row[target] < 0)
                        continue;
                    const auto volts = result.voltage[target];
                    if (volts > chip[k].feed(supplyVolts) + 0.4 || volts < -0.4) {
                        clamped[k] = 1;
                        added      = true;
                    }
                }
                if (!added)
                    break;
                if (round == clampRounds - 1)
                    converged = false;  // A pin clamped on the last round was never solved with its diodes: the solution does not stand.
            }
        }
        if (!converged) {
            // The last solution stands, and the components in cause are named: never an exception, never a NaN.
            for (auto& value : result.voltage)
                if (!std::isfinite(value))
                    value = 0.0;
            result.unconverged = blamed;
            // Nothing non-linear to blame: the protection diodes of the input pins are what did not settle.
            if (result.unconverged.empty())
                for (std::size_t k = 0; k < chip.size(); ++k)
                    if (clamped[k])
                        result.unconverged.push_back(chip[k].label.empty() ? chip[k].name : chip[k].label);
            // Still nothing (a solution that was not a number on the first iteration): the non-linear parts are the suspects.
            if (result.unconverged.empty())
                for (const auto& element : elements)
                    if (element.nonlinear() && std::ranges::find(result.unconverged, components[element.component].id) == result.unconverged.end())
                        result.unconverged.push_back(components[element.component].id);
        }
        if (anyNonlinear)
            warm = operating;
        iterations = anyNonlinear || std::ranges::any_of(clamped, [](char c) { return c != 0; }) ? used : 0;

        // A net is driven when a source reaches it through wires and components; a pull-up alone does not count,
        // so that an input left to its pull-up stays "released" for the MCU.
        Sets reach{netCount};
        for (const auto& element : elements) {
            if (element.kind == Kind::Wire || element.kind == Kind::Switch || element.kind == Kind::Meter || element.kind == Kind::Display || element.kind == Kind::FirstOrder
)
                continue;  // A voltmeter or a display draws no current: it joins nothing. A first-order element is not electrical.
            if (element.kind == Kind::Supply && !active[static_cast<std::size_t>(&element - elements.data())])
                continue;  // An output that is off is an open circuit.
            if (element.kind == Kind::Bjt || element.kind == Kind::Mosfet) {  // The channel joins its two ends; the base or the gate joins nothing.
                reach.unite(static_cast<int>(net(element.nodes[0])), static_cast<int>(net(element.nodes[2])));
                continue;
            }
            reach.unite(static_cast<int>(net(element.nodes[0])), static_cast<int>(net(element.nodes[1])));
            if (element.kind == Kind::Potentiometer)
                reach.unite(static_cast<int>(net(element.nodes[1])), static_cast<int>(net(element.nodes[2])));
        }
        std::vector<char> sourced(netCount, 0);
        for (std::size_t i = 0; i < netCount; ++i)
            if (fixed[i])
                sourced[static_cast<std::size_t>(reach.find(static_cast<int>(i)))] = 1;
        for (std::size_t k = 0; k < chip.size(); ++k)  // An output is a source behind its resistance
            if (drivesOutput(pins[k]))
                sourced[static_cast<std::size_t>(reach.find(static_cast<int>(net(chip[k].node))))] = 1;
        result.driven.assign(netCount, 0);
        for (std::size_t i = 0; i < netCount; ++i)
            result.driven[i] = sourced[static_cast<std::size_t>(reach.find(static_cast<int>(i)))];

        result.value.assign(elements.size(), 0.0);
        result.extra.assign(elements.size(), 0.0);
        result.detail.assign(elements.size(), std::array<double, 4>{});
        result.flow.assign(elements.size(), std::array<double, 3>{});
        result.pinOut.assign(chip.size(), 0.0);
        if (memories)
            result.memory.assign(elements.size(), 0.0);
        for (std::size_t i = 0; i < elements.size(); ++i) {
            const auto& element = elements[i];
            if (element.kind == Kind::Led || element.kind == Kind::Diode) {
                const auto u       = junctions(element);
                const auto current = semiconductor::evaluate(element.diode, u[0]).current;
                result.flow[i]     = {current, -current, 0.0};
                if (element.kind == Kind::Led) {
                    auto shown = std::max(0.0, current);
                    if (shown < 1e-7)
                        shown = 0.0;  // What leaks through a floating net is not light.
                    result.extra[i]     = shown;
                    result.value[i]     = std::min(1.0, shown / element.nominalCurrent);
                    result.detail[i][0] = shown > overdrivenFactor * element.nominalCurrent ? 1.0 : 0.0;
                } else {
                    result.extra[i]     = current;
                    result.detail[i][0] = u[0];
                }
            } else if (element.kind == Kind::Bjt) {
                const auto  u     = junctions(element);
                const auto  s     = element.bjt.polarity;
                const auto  point = semiconductor::evaluate(element.bjt, u[0], u[1]);
                result.flow[i]    = {s * point.ic, s * point.ib, -s * (point.ic + point.ib)};
                result.extra[i]   = point.ic;
                const auto  vce   = s * (result.voltage[net(element.nodes[0])] - result.voltage[net(element.nodes[2])]);
                // Both junctions: a base driven hard heats the transistor even when its collector carries nothing.
                result.detail[i]  = {point.ib, vce, u[0] < 0.4 ? 0.0 : u[1] > 0.4 ? 2.0 : 1.0, std::abs(vce * point.ic) + std::abs(u[0] * point.ib)};
            } else if (element.kind == Kind::Mosfet) {
                const auto  u     = junctions(element);
                const auto  s     = element.mosfet.polarity;
                const auto  point = semiconductor::evaluate(element.mosfet, u[0], u[1]);
                const auto  body  = semiconductor::evaluate(element.body, u[2]).current;
                result.flow[i]    = {s * point.id - s * body, 0.0, -s * point.id + s * body};
                result.extra[i]   = point.id;
                // The channel and the diode of the structure.
                result.detail[i]  = {u[0], u[1], static_cast<double>(point.region), std::abs(u[1] * point.id) + std::abs(u[1] * body)};
            } else if (element.kind == Kind::Potentiometer) {
                result.value[i] = result.voltage[net(element.nodes[1])];
            } else if (element.kind == Kind::Meter) {
                result.value[i] = result.voltage[net(element.nodes[0])] - result.voltage[net(element.nodes[1])];
            } else if (element.kind == Kind::Load) {
                result.value[i] = result.voltage[net(element.nodes[0])] - result.voltage[net(element.nodes[1])];
                result.extra[i] = result.value[i] / entryOf(element, element.stateIndex)->value;
            } else if (element.remembers()) {
                integrate(i, result, step, instant[i] != 0, steadyProbe && isolated(i, tau[i]));
            }
        }
        // What each pin gives or takes, and the short circuits: two sources that disagree on a net, so that a pin carries more
        // than its absolute maximum. An output into a LED without a resistor is overloaded, not short-circuited.
        for (std::size_t k = 0; k < chip.size(); ++k) {
            const auto target = net(chip[k].node);
            if (drivesOutput(pins[k])) {
                const auto driven = pins[k] == 'H' ? chip[k].feed(supplyVolts) : 0.0;
                result.pinOut[k]  = (result.voltage[target] - driven) / (pins[k] == 'H' ? chip[k].rHigh : chip[k].rLow);
            } else if (clamped[k]) {
                const auto volts = result.voltage[target];
                result.pinOut[k] = semiconductor::evaluate(clampDiode, volts - chip[k].feed(supplyVolts)).current - semiconductor::evaluate(clampDiode, -volts).current;
            }
        }
        for (std::size_t k = 0; k < chip.size(); ++k) {
            if (!drivesOutput(pins[k]) || std::abs(result.pinOut[k]) <= chip[k].limit)
                continue;
            const auto target = net(chip[k].node);
            const auto name   = [&](std::size_t pin) { return "output " + (chip[pin].label.empty() ? chip[pin].name : chip[pin].label); };
            const auto level  = pins[k] == 'H' ? chip[k].feed(supplyVolts) : 0.0;
            std::string other;
            double      otherVolts = 0;
            if (fixed[target] && std::abs(*fixed[target] - level) > shortTolerance) {
                other      = origin[target];
                otherVolts = *fixed[target];
            }
            // Another output at another level: one low and one high, or two high ones of banks at different voltages (#304).
            for (std::size_t j = k + 1; j < chip.size() && other.empty(); ++j) {
                if (!drivesOutput(pins[j]) || net(chip[j].node) != target)
                    continue;
                const auto drivenTo = pins[j] == 'H' ? chip[j].feed(supplyVolts) : 0.0;
                if (std::abs(drivenTo - level) > shortTolerance) {
                    other      = name(j);
                    otherVolts = drivenTo;
                }
            }
            if (!other.empty())
                result.shorts.push_back(std::format("Short circuit: {} ({:.3g} V) and {} ({:.3g} V) are connected together; {} carries {:.3g} A",
                                                    name(k), level, other, otherVolts, name(k), std::abs(result.pinOut[k])));
        }
        if (memories) {
            result.tau     = std::move(tau);
            result.instant = std::move(instant);
            result.pinned  = std::move(pinned);
        }
        // What a supply obtains and delivers. In constant current it is the limit; in constant voltage it is what the
        // components draw from its positive terminal, plus what the supplies stacked on it draw through their
        // negative terminal, less what supplies in parallel deliver (Kirchhoff's current law on its positive net). The
        // supplies depend on one another along a stack, so the currents are settled by repeating the sum.
        result.mode.assign(elements.size(), 0);
        std::vector<double> delivered(elements.size(), 0.0);
        for (std::size_t i = 0; i < elements.size(); ++i)
            if (elements[i].kind == Kind::Supply && active[i] && supplyMode[i] == 2)
                delivered[i] = entryOf(elements[i], elements[i].limitIndex)->value;
            else if (elements[i].kind == Kind::Supply && stiff[i])
                delivered[i] = stiffConductance * (entryOf(elements[i], elements[i].stateIndex)->value
                                                   - (result.voltage[net(elements[i].nodes[0])] - result.voltage[net(elements[i].nodes[1])]));
        for (std::size_t round = 0; round <= elements.size(); ++round)
            for (std::size_t i = 0; i < elements.size(); ++i) {
                if (elements[i].kind != Kind::Supply || !active[i] || supplyMode[i] != 1 || stiff[i] || result.held[i])
                    continue;
                const auto positive = net(elements[i].nodes[0]);
                if (positive == net(elements[i].nodes[1]))
                    continue;  // Its terminals are together: whatever leaves one enters the other.
                auto       current  = currentOut(positive, result, supplyVolts, pins);
                for (std::size_t j = 0; j < elements.size(); ++j) {
                    if (j == i || elements[j].kind != Kind::Supply || !active[j])
                        continue;
                    if (net(elements[j].nodes[1]) == positive)
                        current += delivered[j];
                    if (net(elements[j].nodes[0]) == positive)
                        current -= delivered[j];
                }
                delivered[i] = current;
            }
        for (std::size_t i = 0; i < elements.size(); ++i) {
            const auto& element = elements[i];
            if (element.kind != Kind::Supply)
                continue;
            // The voltage across the terminals is measured in every mode: an open output still sees what the circuit
            // applies to it. Only the mode and the current stay at zero when it delivers nothing.
            result.value[i] = result.voltage[net(element.nodes[0])] - result.voltage[net(element.nodes[1])];
            if (!active[i])
                continue;
            result.mode[i]  = supplyMode[i];
            result.extra[i] = std::abs(delivered[i]) < 1e-12 ? 0.0 : delivered[i];
            if (element.generator && std::abs(delivered[i]) > entryOf(element, element.limitIndex)->value * (1 + 1e-9)) {
                result.mode[i] = 2;
                result.shorts.push_back(std::format("Overload: generator {} would deliver {:.3g} A, above its rating of {:.3g} A",
                                                    components[element.component].id, std::abs(delivered[i]), entryOf(element, element.limitIndex)->value));
            }
            if (net(element.nodes[0]) == net(element.nodes[1]) && supplyMode[i] == 2)
                result.shorts.push_back(std::format("Short circuit: the terminals of supply {} are connected together; it limits the current to {:.3g} A",
                                                    components[element.component].id, delivered[i]));
        }
        return result;
    }

    void accumulate() {
        const auto now = mcu ? mcu->cycles() : Cycles{0};
        silence(now);
        if (now < lastAt) {  // The MCU clock restarted without restart().
            resetAverages(now);
            owner->reprogramAll();
            return;
        }
        const auto elapsed = static_cast<double>(now - lastAt);
        if (elapsed > 0)
            for (auto& component : components)
                for (auto& entry : component.state)
                    if (entry.averaged)
                        entry.integral += entry.value * elapsed;
        lastAt = now;
    }

    void resetAverages(Cycles now) {
        lastAt = frameStart = now;
        // The dates of the devices are those of the clock that restarts: they begin again, as their machines were built.
        for (std::size_t i = 0; i < devices.size() && i < deviceInitial.size(); ++i) {
            auto& device         = devices[i];
            const auto& initial  = deviceInitial[i];
            device.shift = initial.shift; device.servo = initial.servo; device.strip = initial.strip;
            device.wire = initial.wire; device.sensor = initial.sensor;
            device.lastLow.clear();
            device.wasEnergized = false;
            device.stripOn      = false;
            device.clicks       = 0;
        }
        if (deviceEvent && mcu)
            mcu->cancel(deviceEvent);  // Cancelled: the MCU may not have reset (a bench restarted by itself keeps its scheduler)
        deviceEvent   = 0;
        deviceWake.reset();
        devicesChanged = false;
        for (auto& component : components)
            for (auto& entry : component.state)
                entry.integral = 0;
    }

    void apply(const Solution& solution) {
        voltage     = solution.voltage;
        pinOut      = solution.pinOut;
        unconverged = solution.unconverged;
        for (std::size_t i = 0; i < elements.size(); ++i) {
            auto& element      = elements[i];
            auto& states       = components[element.component].state;
            if (element.buzzer)
                listen(element, solution.voltage[net(element.nodes[0])] - solution.voltage[net(element.nodes[1])]);
            if (element.kind == Kind::Led) {
                states[static_cast<std::size_t>(element.stateIndex)].value = solution.value[i];
                if (element.extraIndex >= 0)
                    states[static_cast<std::size_t>(element.extraIndex)].value = solution.extra[i];
                if (element.overdrivenIndex >= 0)
                    states[static_cast<std::size_t>(element.overdrivenIndex)].value = solution.detail[i][0];
            } else if (element.kind == Kind::Diode || element.kind == Kind::Bjt || element.kind == Kind::Mosfet) {
                if (element.extraIndex >= 0)
                    states[static_cast<std::size_t>(element.extraIndex)].value = solution.extra[i];
                for (std::size_t k = 0; k < 4; ++k)
                    if (element.detailIndex[k] >= 0)
                        states[static_cast<std::size_t>(element.detailIndex[k])].value = solution.detail[i][k];
                if (element.kind == Kind::Diode) {
                    tell(states, element.flagIndex[0], solution.extra[i] > conductingAmps);
                    tell(states, element.flagIndex[1], element.zener && solution.extra[i] < -conductingAmps);
                } else {
                    tell(states, element.flagIndex[0], solution.detail[i][3] > diagnostics::packageRatingWatts);
                }
            } else if (element.kind == Kind::Potentiometer && element.extraIndex >= 0) {
                states[static_cast<std::size_t>(element.extraIndex)].value = solution.value[i];
            } else if (element.kind == Kind::Meter) {
                states[static_cast<std::size_t>(element.voltageIndex)].value = solution.value[i];
            } else if (element.kind == Kind::Load || element.kind == Kind::Supply) {
                states[static_cast<std::size_t>(element.voltageIndex)].value = solution.value[i];
                states[static_cast<std::size_t>(element.extraIndex)].value   = solution.extra[i];
                if (element.kind == Kind::Supply)
                    states[static_cast<std::size_t>(element.modeIndex)].value = solution.mode[i];
            } else if (element.remembers()) {
                element.memory       = solution.memory[i];
                element.timeConstant = solution.tau[i];
                element.instant      = solution.instant[i] != 0;
                if (element.kind == Kind::Capacitor) {
                    states[static_cast<std::size_t>(element.voltageIndex)].value = solution.value[i];
                    states[static_cast<std::size_t>(element.extraIndex)].value   = solution.extra[i];
                    states[static_cast<std::size_t>(element.chargeIndex)].value  = element.storage * solution.value[i];
                    tell(states, element.flagIndex[0], element.polarized && solution.value[i] < -diagnostics::reversedVolts);
                    tell(states, element.flagIndex[1], element.ratedVoltage > 0 && std::abs(solution.value[i]) > element.ratedVoltage);
                } else if (element.kind == Kind::Inductor) {
                    states[static_cast<std::size_t>(element.extraIndex)].value   = solution.extra[i];
                    states[static_cast<std::size_t>(element.voltageIndex)].value = solution.value[i];
                } else {
                    states[static_cast<std::size_t>(element.stateIndex)].value = solution.value[i];
                }
            }
        }
        refreshSensors();  // What each reached is what it says its resistance is.
        if (transient)  // Inert capacitors only: no step to pace, nothing to warn about.
            pace(solution);
    }

    static void tell(std::vector<StateEntry>& states, int index, bool value) {
        if (index >= 0)
            states[static_cast<std::size_t>(index)].value = value ? 1.0 : 0.0;
    }

    /// A sensor takes the resistance its state says: a photoresistor goes from its dark to its light resistance along a logarithmic
    /// scale as the light goes from 0 to 1; a thermistor follows the beta equation, R0 e^(B (1/T - 1/T0)) with T0 = 25 degrees.
    [[nodiscard]] static double sensorResistance(const Element& element, double input) {
        return element.sensor == 1
            ? std::max(minimumResistance, element.sensorA * std::pow(element.sensorB / element.sensorA, std::clamp(input, 0.0, 1.0)))
            : std::max(minimumResistance, element.sensorA * std::exp(element.sensorB * (1.0 / (input + 273.15) - 1.0 / 298.15)));
    }

    /// What a sensor has reached: its state, or the value of its response element.
    [[nodiscard]] double sensed(const Element& element) const {
        return element.follows >= 0 ? elements[static_cast<std::size_t>(element.follows)].memory : number(element, element.stateIndex);
    }

    void refreshSensors() {
        for (const auto index : sensors) {
            auto& element      = elements[index];
            element.resistance = sensorResistance(element, sensed(element));
            if (element.sensedOutput >= 0)
                components[element.component].state[static_cast<std::size_t>(element.sensedOutput)].value = sensed(element);
            components[element.component].state[static_cast<std::size_t>(element.sensorOutput)].value = element.resistance;
        }
    }

    /// A buzzer hears the voltage across it: an active one sounds above 3 V; a passive one follows the signal, its frequency
    /// measured over a sliding window of its rising edges (through half the supply), which the solutions date to the cycle:
    /// up to eight periods of the last 40 ms, started again when a period differs by more than 5 % (another note), and
    /// nothing once the signal has stopped for 40 ms.
    void listen(Element& element, double volts) {
        auto&      states = components[element.component].state;
        const auto now    = mcu ? mcu->cycles() : Cycles{0};
        const auto clock  = mcu ? static_cast<double>(mcu->clockHz()) : 1.0;
        double     frequency = 0.0;
        bool       sounding  = false;
        if (element.activeBuzzer) {
            sounding  = volts > 3.0;
            frequency = sounding ? element.resonance : 0.0;
        } else {
            const bool high = volts > owner->supply / 2.0;
            if (high && !element.wasHigh) {
                if (!element.risen || now != element.lastRise)
                    hear(element, now, clock);
                element.lastRise = now;
                element.risen    = true;
                // 40 ms after the last rising edge the buzzer is quiet: a call of its own tells it, since nothing else will.
                if (mcu) {
                    if (element.quiet_)
                        mcu->cancel(element.quiet_);
                    const auto index = static_cast<std::size_t>(&element - elements.data());
                    element.quiet_   = mcu->schedule(now + static_cast<Cycles>(0.040 * clock) + 1, [this, index](Cycles at) {
                        elements[index].quiet_ = 0;
                        silence(at);
                        if (owner->observed)
                            owner->observed(at);
                    });
                }
            }
            element.wasHigh = high;
            sounding        = element.heard > 0 && element.risen && static_cast<double>(now - element.lastRise) < 0.040 * clock;
            frequency       = sounding ? element.heard : 0.0;
        }
        states[static_cast<std::size_t>(element.stateIndex)].value    = frequency;
        states[static_cast<std::size_t>(element.soundingIndex)].value = sounding ? 1.0 : 0.0;
        states[static_cast<std::size_t>(element.levelIndex)].value    = sounding ? std::clamp(std::abs(volts) / owner->supply, 0.0, 1.0) : 0.0;
    }

    /// Adds a rising edge to the window of a passive buzzer, and measures its frequency over it.
    static void hear(Element& element, Cycles now, double clock) {
        auto&      rises = element.rises;
        auto&      count = element.riseCount;
        const auto quiet = static_cast<Cycles>(0.040 * clock);
        if (count > 0 && (now <= rises[count - 1] || now - rises[count - 1] >= quiet))
            count = 0;  // Silence before it (or the clock started again): nothing to measure against
        if (count > 1) {
            const double mean = static_cast<double>(rises[count - 1] - rises[0]) / static_cast<double>(count - 1);
            if (std::abs(static_cast<double>(now - rises[count - 1]) - mean) > 0.05 * mean) {
                rises[0] = rises[count - 1];  // Another note: only the period that ends here belongs to it
                count    = 1;
            }
        }
        const auto drop = [&] {
            std::shift_left(rises.begin(), rises.end(), 1);
            --count;
        };
        if (count == rises.size())
            drop();
        rises[count++] = now;
        while (count > 2 && now - rises[0] > quiet)
            drop();
        element.heard = count > 1 ? static_cast<double>(count - 1) * clock / static_cast<double>(now - rises[0]) : 0.0;
    }

    /// A passive buzzer whose signal stopped goes quiet, though no solution says so (nothing changed any more).
    void silence(Cycles now) {
        if (!buzzers)
            return;
        const auto clock = mcu ? static_cast<double>(mcu->clockHz()) : 1.0;
        for (auto& element : elements)
            if (element.buzzer && !element.activeBuzzer && element.heard > 0 && static_cast<double>(now - element.lastRise) >= 0.040 * clock) {
                auto& states = components[element.component].state;
                states[static_cast<std::size_t>(element.stateIndex)].value    = 0.0;
                states[static_cast<std::size_t>(element.soundingIndex)].value = 0.0;
                states[static_cast<std::size_t>(element.levelIndex)].value    = 0.0;
                element.heard = 0.0;
            }
    }

    /// The length of the next regular step, from the time constants of the solution, and the warnings for the elements
    /// too fast to step.
    void pace(const Solution& solution) {
        stepCycles = 0;
        if (!mcu)
            return;
        const auto clock   = static_cast<double>(mcu->clockHz());
        double     shortest = 0;
        for (std::size_t i = 0; i < elements.size(); ++i) {
            if (!elements[i].remembers())
                continue;
            if (solution.instant[i]) {
                if (solution.pinned[i])
                    continue;  // Held by its sources: nothing to warn about.
                const auto text = std::format("/components/{}: time constant {} is below what this clock can step", elements[i].component,
                                              duration(solution.tau[i]));
                if (std::ranges::find(warnings, text) == warnings.end())
                    warnings.push_back(text);
            } else if (shortest == 0 || solution.tau[i] < shortest) {
                shortest = solution.tau[i];
            }
        }
        if (shortest > 0)
            stepCycles = static_cast<Cycles>(std::clamp(std::llround(shortest / stepsPerTimeConstant * clock), static_cast<long long>(minimumStepCycles),
                                                        std::max(static_cast<long long>(minimumStepCycles), std::llround(maximumStepSeconds * clock))));
    }

    /// Integrates the memory from stepAt to `now` under the drives it had: one implicit Euler step of that length. Notes
    /// how the inputs moved (to date a crossing), whether some memory moved, and whether what is left to move is below
    /// the rest tolerance.
    Solution advance(double supplyVolts, Cycles now) {
        const auto seconds  = static_cast<double>(now - stepAt) / static_cast<double>(mcu->clockHz());
        auto       solution = solve(supplyVolts, drives, seconds);
        for (auto& entry : chip) {
            const auto target = net(entry.node);
            entry.slope       = entry.pin && !entry.pin->isOutput() && solution.driven[target] && target < voltage.size()
                                    ? (solution.voltage[target] - voltage[target]) / seconds
                                    : 0.0;
        }
        quiet = true;
        moved = false;
        for (std::size_t i = 0; i < elements.size(); ++i) {
            const auto& element = elements[i];
            if (!element.remembers())
                continue;
            const auto change = std::abs(solution.memory[i] - element.memory);
            moved             = moved || change > 0.0;
            if (solution.instant[i])
                continue;
            // What is left to move: the change times the steps of this length in a time constant, at most the steps of
            // a regular stepping (a time constant longer than that is the leak of a floating net, not a transient).
            const auto steps = std::min(solution.tau[i] / seconds, stepsPerTimeConstant);
            quiet            = quiet && change * steps < (element.kind == Kind::Inductor ? restAmperes : restVolts);
        }
        if (quiet) {
            // Moving slowly is not resting: an LC passes its turning points slowly, a capacitor of a second behind 10 kohm
            // barely moves in a step. At rest, the memory is where the sources hold it in steady state: one implicit Euler
            // step a thousand times longer than the slowest time constant reaches it, capacitors in series sharing their
            // charge as they would (inductors are then their winding). A capacitor that only the leak of the nets reaches
            // (floating) has no steady state: it rests once it no longer moves.
            steadyStep = seconds;
            for (std::size_t i = 0; i < elements.size(); ++i)
                if (elements[i].remembers() && !solution.instant[i] && !isolated(i, solution.tau[i]))
                    steadyStep = std::max(steadyStep, 1000.0 * solution.tau[i]);
            steadyProbe       = true;
            const auto steady = solve(supplyVolts, drives, seconds);
            steadyProbe       = false;
            for (std::size_t i = 0; i < elements.size() && quiet; ++i) {
                const auto& element = elements[i];
                if (!element.remembers() || solution.instant[i])
                    continue;
                const auto tolerance = element.kind == Kind::Inductor ? restAmperes : restVolts;
                quiet = isolated(i, solution.tau[i]) ? std::abs(solution.memory[i] - element.memory) < tolerance / 100
                                                     : std::abs(solution.memory[i] - steady.memory[i]) < tolerance;
            }
        }
        return solution;
    }

    /// A capacitor that sees more than a gigaohm: only the leak of the nets reaches it.
    [[nodiscard]] bool isolated(std::size_t i, double timeConstant) const {
        return elements[i].kind == Kind::Capacitor && timeConstant / elements[i].storage > 1e9;
    }

    /// The cycle where an input should cross its threshold if its voltage goes on as it did over the last step, when that
    /// comes before the next regular step: a step there dates the edge to the cycle.
    [[nodiscard]] std::optional<Cycles> crossing(double supplyVolts) const {
        std::optional<Cycles> first;
        const auto            clock = static_cast<double>(mcu->clockHz());
        for (const auto& entry : chip) {
            if (!entry.pin || entry.pin->isOutput() || entry.slope == 0.0)
                continue;
            const bool high      = entry.pin->state() == PinState::High;
            const auto threshold = entry.feed(supplyVolts) * (high ? entry.pin->lowInputThreshold() : entry.pin->highInputThreshold());
            const auto seconds   = (threshold - voltage[net(entry.node)]) / entry.slope;
            if ((high && entry.slope > 0) || (!high && entry.slope < 0) || !(seconds > 0) || seconds * clock >= static_cast<double>(stepCycles))
                continue;
            const auto at = stepAt + std::max<Cycles>(1, static_cast<Cycles>(std::ceil(seconds * clock)));
            if (!first || at < *first)
                first = at;
        }
        return first;
    }

    /// Feeds the controller of every display with the levels of its nets, at the present cycle of the MCU.
    void observeScreens(const Solution& solution) {
        const auto at = mcu ? mcu->cycles() : Cycles{0};
        for (auto& screen : screens) {
            const auto volts = [&](const char* name) { return solution.voltage[net(screen.node.at(name))]; };
            const auto vcc = volts("vcc"), gnd = volts("gnd");
            const bool powered = vcc - gnd >= 2.5 && std::abs(gnd) < 0.5;
            screen.tft.power(powered);
            auto& states = components[screen.component].state;
            const auto put = [&](const char* name, double value) {
                if (const auto found = screen.state.find(name); found != screen.state.end())
                    states[static_cast<std::size_t>(found->second)].value = value;
            };
            if (powered) {
                const auto threshold = gnd + (vcc - gnd) / 2;
                const auto high = [&](const char* name) { return volts(name) > threshold; };
                // A reset left unconnected is held high by the module.
                const bool reset = !solution.driven[net(screen.node.at("reset"))] || high("reset");
                if (screen.parallel) {
                    std::uint8_t data = 0;
                    for (unsigned bit = 0; bit < 8; ++bit)
                        data = static_cast<std::uint8_t>(data | (high(std::format("d{}", bit).c_str()) ? 1u << bit : 0u));
                    // A read strobe left unconnected stays high: the module only writes.
                    const bool read = !solution.driven[net(screen.node.at("rd"))] || high("rd");
                    screen.tft.parallel(high("cs"), high("rs"), high("wr"), read, reset, data, at);
                } else {
                    screen.tft.spi(high("cs"), high("dc"), high("sck"), high("sdi"), reset, at);
                }
            }
            const auto& tft = screen.tft;
            put("powered", powered ? 1 : 0);
            // The shield has no backlight pin: its backlight is on with the supply.
            const bool lit = powered && (screen.parallel || volts("led") - gnd > (vcc - gnd) / 2);
            screen.tft.backlight(lit);  // A dark backlight leaves the panel black, for the scenarios and the view alike
            put("backlight", lit ? 1 : 0);
            put("displayOn", tft.displayOn() ? 1 : 0);
            put("sleeping", tft.sleeping() ? 1 : 0);
            put("commands", static_cast<double>(tft.commands()));
            put("dataBytes", static_cast<double>(tft.dataBytes()));
            put("pixelsWritten", static_cast<double>(tft.pixelsWritten()));
            put("unknown", static_cast<double>(tft.unknown()));
            put("unsupported", static_cast<double>(tft.unsupported()));
            put("framing", static_cast<double>(tft.framing()));
            put("revision", static_cast<double>(tft.revision()));
        }
    }

    /// Feeds the controller of every character LCD with the levels of its nets, and notes what it drives back.
    void observeLcds(const Solution& solution) {
        busDrive.clear();
        const auto seconds = mcu ? static_cast<double>(mcu->cycles()) / static_cast<double>(mcu->clockHz()) : 0.0;
        // SDA is open drain: a line any backpack pulls low is low for every device on it (a wired AND), whatever the
        // order in which the modules are visited.
        std::set<std::size_t> pulledLow;
        for (const auto& lcd : lcds)
            if (lcd.backpack && lcd.backpack->pullsSda())
                pulledLow.insert(net(lcd.node.at("sda")));
        for (auto& lcd : lcds) {
            const auto volts = [&](const char* name) { return solution.voltage[net(lcd.node.at(name))]; };
            const auto driven = [&](const char* name) { return solution.driven[net(lcd.node.at(name))] != 0; };
            const bool i2c = lcd.backpack.has_value();
            const auto vdd = volts(i2c ? "vcc" : "vdd"), vss = volts(i2c ? "gnd" : "vss");
            const bool powered = vdd - vss >= 2.7 && std::abs(vss) < 0.5;
            auto&      controller = lcd.controller;
            controller.power(powered, seconds);
            auto& states = components[lcd.component].state;
            const auto put = [&](const char* name, double value) {
                if (const auto found = lcd.state.find(name); found != lcd.state.end())
                    states[static_cast<std::size_t>(found->second)].value = value;
            };
            const auto get = [&](const char* name, double otherwise) {
                const auto found = lcd.state.find(name);
                return found == lcd.state.end() ? otherwise : states[static_cast<std::size_t>(found->second)].value;
            };
            double contrast = 0, backlight = 0;
            if (i2c) {
                auto& backpack = *lcd.backpack;
                backpack.power(powered);
                if (powered) {
                    const auto threshold = vss + (vdd - vss) / 2;
                    // The pull-ups of the module hold a line nothing drives high.
                    const auto line = [&](const char* name) {
                        const auto target = net(lcd.node.at(name));
                        return !solution.driven[target] || solution.voltage[target] > threshold;
                    };
                    // What P0-P7 read: the port, a one pulled low where the LCD drives a zero on D4-D7 (D0-D3 are not wired).
                    const auto pins = [&] {
                        auto value = backpack.port();
                        if (const auto output = controller.output()) {
                            const auto mask = static_cast<std::uint8_t>(output->mask & 0xF0);
                            value           = static_cast<std::uint8_t>((value & ~mask) | (value & output->value & mask));
                        }
                        return value;
                    };
                    const auto written = [&](std::uint8_t port) {
                        controller.bus((port & 0x01) != 0, (port & 0x02) != 0, (port & 0x04) != 0, static_cast<std::uint8_t>(port & 0xF0), seconds);
                    };
                    backpack.bus(line("scl"), line("sda") && !pulledLow.contains(net(lcd.node.at("sda"))), pins, written);
                    // A low level wins over the pull-ups: a module that releases a line never hides another that holds it low.
                    for (const auto* name : {"sda", "scl"}) {
                        const auto target = net(lcd.node.at(name));
                        if (name == std::string_view{"sda"} && backpack.pullsSda())
                            busDrive[target] = vss;
                        else if (!solution.driven[target])
                            busDrive.try_emplace(target, vdd);  // The pull-up of the module, unless the line is already held
                    }
                }
                // The trimmer of the backpack sets V0 between GND and VCC; P3 switches the backlight through a transistor.
                const double v0 = get("trimmer", 0.1) * (vdd - vss);
                contrast        = powered ? std::clamp((vdd - vss - v0 - 3.0) / 1.5, 0.0, 1.0) : 0.0;
                backlight       = powered && (backpack.port() & 0x08) ? 1.0 : 0.0;
                put("port", backpack.port());
                put("i2cWrites", static_cast<double>(backpack.writes()));
                put("i2cReads", static_cast<double>(backpack.reads()));
            } else if (powered) {
                const auto threshold = vss + (vdd - vss) / 2;
                const auto high = [&](const char* name) { return volts(name) > threshold; };
                std::uint8_t data = 0;
                for (unsigned bit = 0; bit < 8; ++bit)
                    data = static_cast<std::uint8_t>(data | (high(std::format("d{}", bit).c_str()) ? 1u << bit : 0u));
                controller.bus(high("rs"), high("rw"), high("e"), data, seconds);
                if (const auto output = controller.output())
                    for (unsigned bit = 0; bit < 8; ++bit)
                        if (output->mask & (1u << bit))
                            busDrive[net(lcd.node.at(std::format("d{}", bit)))] = output->value & (1u << bit) ? vdd : vss;
            }
            if (!i2c) {
                // The liquid crystal is driven by VDD - V0: about 4.5 V on a 5 V module gives a sharp text, below 3 V it
                // does not turn. A V0 left unconnected shows nothing.
                contrast = powered && driven("v0") ? std::clamp((vdd - volts("v0") - 3.0) / 1.5, 0.0, 1.0) : 0.0;
                // The backlight is a LED with its resistor on the module, between A and K.
                backlight = std::clamp((volts("a") - volts("k") - 2.6) / 2.0, 0.0, 1.0);
            }
            put("powered", powered ? 1 : 0);
            put("contrast", contrast);
            put("backlight", backlight);
            put("displayOn", controller.displayOn() ? 1 : 0);
            put("cursor", controller.cursorOn() ? 1 : 0);
            put("blink", controller.blinkOn() ? 1 : 0);
            put("dataBits", controller.eightBit() ? 8 : 4);
            put("lines", controller.twoLines() ? 2 : 1);
            put("instructions", static_cast<double>(controller.instructions()));
            put("dataWrites", static_cast<double>(controller.dataWrites()));
            put("reads", static_cast<double>(controller.reads()));
            put("early", static_cast<double>(controller.early()));
            put("timing", static_cast<double>(controller.timing()));
            put("revision", static_cast<double>(controller.revision()));
        }
    }

    /// The pull-up that raises the net of a bus: the resistors between it and the net of `rail` (35 kohm, the internal
    /// pull-up of an AVR, when only the microcontroller pulls it).
    [[nodiscard]] double pullUpOhms(std::size_t target, std::size_t rail) const {
        double conductance = 0;
        for (const auto& element : elements) {
            if (element.kind != Kind::Resistor || element.resistance <= 0)
                continue;
            const auto a = net(element.nodes[0]), b = net(element.nodes[1]);
            if ((a == target && b == rail) || (b == target && a == rail))
                conductance += 1.0 / element.resistance;
        }
        return conductance > 0 ? 1.0 / conductance : pullUpResistance;
    }

    /// Feeds the peripherals that speak a protocol with the levels of their nets, at the present cycle of the MCU, and
    /// writes what they decode and what they drive into their state entries. A change of what they drive solves the
    /// circuit again at the same instant (`devicesChanged`).
    void observeDevices(const Solution& solution) {
        deviceWake.reset();
        if (devices.empty())
            return;
        const auto seconds = mcu ? static_cast<double>(mcu->cycles()) / static_cast<double>(mcu->clockHz()) : 0.0;
        const auto wake    = [&](double at) {
            if (at > seconds && (!deviceWake || at < *deviceWake))
                deviceWake = at;
        };
        // Who holds each I2C line low before any device of this pass writes: the backpack of an LCD (it wrote busDrive earlier) and
        // the sensors that acknowledge. A device then sees the others whatever the order of the vector, and not the slow rise of the
        // line, which is written below for the microcontroller only.
        const auto                     backpackHeld = busDrive;
        std::map<std::size_t, int>     pullers;
        for (const auto& other : devices)
            if (other.type == Device::Type::Lm75 && other.sensor.pullsSda())
                ++pullers[net(other.node.at("sda"))];
        // The capacitance of a wire of a bus: that of every device on it.
        std::map<std::size_t, double> capacitance;
        for (const auto& other : devices) {
            std::set<std::size_t> busNets;
            if (other.type == Device::Type::Ds18b20)
                busNets = {net(other.node.at("dq"))};
            else if (other.type == Device::Type::Lm75)
                busNets = {net(other.node.at("sda")), net(other.node.at("scl"))};
            for (const auto target : busNets)
                capacitance[target] += other.capacitance;
        }
        for (auto& device : devices) {
            auto& states = components[device.component].state;
            const auto volts  = [&](const char* name) { return solution.voltage[net(device.node.at(name))]; };
            const auto driven = [&](const char* name) { return device.node.contains(name) && solution.driven[net(device.node.at(name))] != 0; };
            const auto vcc = volts(device.node.contains("vdd") ? "vdd" : "vcc"), gnd = volts("gnd");
            const auto put = [&](const char* name, double value) {
                if (const auto found = device.state.find(name); found != device.state.end())
                    states[static_cast<std::size_t>(found->second)].value = value;
            };
            // What the circuit solves from: written, and the circuit solved again when it moved.
            const auto drive = [&](const std::string& name, double value) {
                const auto found = device.state.find(name);
                if (found == device.state.end())
                    return;
                auto& entry = states[static_cast<std::size_t>(found->second)];
                if (entry.value != value) {
                    entry.value    = value;
                    devicesChanged = true;
                }
            };
            const auto get = [&](const char* name, double otherwise) {
                const auto found = device.state.find(name);
                return found == device.state.end() ? otherwise : states[static_cast<std::size_t>(found->second)].value;
            };
            const auto above = [&](const char* name, double fraction) {
                return driven(name) && volts(name) > gnd + (vcc - gnd) * fraction;
            };
            const auto high = [&](const char* name) { return above(name, 0.5); };
            // The supply current, as a load between VCC and GND: the resistance that draws `amperes` at 5 V. It stays while
            // there is any voltage, so that a part fed by a pin keeps overloading it as its supply collapses.
            const auto load = [&](double amperes) {
                drive("load.resistance", vcc - gnd > 0.1 && amperes > 1e-6 ? std::max(1.0, 5.0 / amperes) : 1e9);
            };
            switch (device.type) {
                case Device::Type::Shift595: {
                    const bool powered = vcc - gnd >= 2.0 && std::abs(gnd) < 0.5;
                    device.shift.power(powered);
                    // Left unconnected, OE is low (outputs on) and SRCLR high (not clearing): a module ties them.
                    device.shift.lines(high("ser"), high("srclk"), high("rclk"), driven("oe") && high("oe"), !driven("srclr") || high("srclr"));
                    const auto latched = device.shift.latched();
                    for (unsigned bit = 0; bit < 8; ++bit) {
                        drive(std::format("q{}.voltage", bit), (latched >> bit) & 1u ? vcc - gnd : 0.0);
                        drive(std::format("q{}.enabled", bit), device.shift.outputsEnabled() ? 1.0 : 0.0);
                        // TI SCLS041J 6.5, typical at VCC 4.5 V and 6 mA: VOH 4.3 V (33 ohm), VOL 0.17 V (28 ohm).
                        drive(std::format("rq{}.resistance", bit), (latched >> bit) & 1u ? 33.0 : 28.0);
                    }
                    drive("rqhs.resistance", device.shift.serialOut() ? 50.0 : 42.0);  // QH' at 4 mA
                    drive("qhs.voltage", device.shift.serialOut() ? vcc - gnd : 0.0);
                    drive("qhs.enabled", powered ? 1.0 : 0.0);
                    put("outputs", latched);
                    put("shift", device.shift.shifted());
                    put("powered", powered ? 1 : 0);
                    put("shifts", static_cast<double>(device.shift.shifts()));
                    put("latches", static_cast<double>(device.shift.latches()));
                    break;
                }
                case Device::Type::Servo: {
                    const bool powered = vcc - gnd >= 4.0 && std::abs(gnd) < 0.5;
                    device.servo.power(powered, seconds);
                    device.servo.signal(high("signal"), seconds);
                    device.servo.advance(seconds);
                    put("angle", device.servo.angle());
                    put("target", device.servo.target());
                    put("pulse", device.servo.pulse());
                    put("powered", powered ? 1 : 0);
                    put("errors", static_cast<double>(device.servo.errors()));
                    put("moving", device.servo.moving() ? 1 : 0);
                    // 10 mA at rest, about 250 mA while the horn moves (SG90 at 5 V).
                    // A servo that wants to move and cannot (its supply collapsed) stalls, and draws the same.
                    load(std::abs(device.servo.target() - device.servo.angle()) > 1e-9 ? 0.250 : 0.010);
                    if (device.servo.moving())
                        wake(seconds + 0.005);
                    break;
                }
                case Device::Type::Relay: {
                    const bool powered = vcc - gnd >= 3.0 && std::abs(gnd) < 0.5;
                    // An input nothing drives is inactive: the module holds it so (an opto-coupler with a pull).
                    const bool active = powered && driven("in") && (device.activeLow ? !high("in") : high("in"));
                    drive("drive.voltage", active ? vcc - gnd : 0.0);
                    drive("drive.enabled", powered ? 1.0 : 0.0);
                    // The contacts follow the current of the coil: Songle SRD-05VDC-SL-C, pick-up 75 % at most and drop-out
                    // 10 % at least of the nominal 5 V (71.4 mA in 70 ohm).
                    constexpr double nominal = 5.0 / 70.0;
                    const auto       coil    = std::abs(get("coil.current", 0));
                    const bool energized = device.wasEnergized ? coil > 0.10 * nominal : coil >= 0.75 * nominal;
                    if (energized != device.wasEnergized) {
                        ++device.clicks;
                        device.wasEnergized = energized;
                    }
                    if (get("energized", 0) != (energized ? 1.0 : 0.0))
                        topologyDirty = true;  // Its contacts join nets: the nets are worked out again
                    drive("energized", energized ? 1.0 : 0.0);
                    put("powered", powered ? 1 : 0);
                    put("clicks", static_cast<double>(device.clicks));
                    break;
                }
                case Device::Type::Ws2812: {
                    const bool powered = vcc - gnd >= 3.5 && std::abs(gnd) < 0.5;
                    // Once powered it keeps what it latched while any voltage is left (a brown-out is not simulated further).
                    device.stripOn = device.stripOn ? vcc - gnd > 0.1 : powered;
                    device.strip.power(device.stripOn);
                    device.strip.line(above("din", 0.7), seconds);  // VIH of the data sheet: 0.7 VDD
                    device.strip.advance(seconds);
                    if (const auto at = device.strip.wake())
                        wake(*at);
                    for (std::size_t i = 0; i < device.strip.pixels().size() && i < device.pixelState.size(); ++i) {
                        const auto& pixel = device.strip.pixels()[i];
                        if (device.pixelState[i] >= 0)
                            states[static_cast<std::size_t>(device.pixelState[i])].value = static_cast<double>(pixel.r << 16 | pixel.g << 8 | pixel.b);
                    }
                    // DOUT is driven low as well as high while the strip is powered (as QH' of the 595): only the level follows the bits
                    drive("dout.voltage", device.strip.dout() ? vcc - gnd : 0.0);
                    drive("dout.enabled", powered ? 1.0 : 0.0);
                    put("errors", static_cast<double>(device.strip.errors()));
                    put("frames", static_cast<double>(device.strip.frames()));
                    put("powered", powered ? 1 : 0);
                    put("current", device.strip.current());
                    load(device.strip.current());
                    break;
                }
                case Device::Type::Ds18b20: {
                    const bool powered = vcc - gnd >= 3.0 && std::abs(gnd) < 0.5;
                    const auto target  = net(device.node.at("dq"));
                    // 1.2 RC to reach 0.7 VDD, with the pull-up of the bus and its capacitance.
                    const auto rise = 1.2 * pullUpOhms(target, net(device.node.at("vdd"))) * capacitance[target];
                    device.wire.setRiseDelay(rise);
                    device.wire.setTemperature(get("temperature", 25));
                    device.wire.power(powered, seconds);
                    device.wire.line(high("dq"), seconds);
                    if (powered) {
                        // What the microcontroller sees: the line low while the part holds it and while it rises slowly.
                        // Wired AND: this sensor holding the line low wins over any other device, and a released line is high unless one holds it
                        if (!device.wire.busHigh(seconds))
                            busDrive[target] = gnd;
                        else
                            busDrive.try_emplace(target, vcc);
                        if (const auto at = device.wire.wake(seconds))
                            wake(*at);
                    }
                    put("errors", static_cast<double>(device.wire.errors()));
                    put("resets", static_cast<double>(device.wire.resets()));
                    put("converting", device.wire.converting(seconds) ? 1 : 0);
                    put("powered", powered ? 1 : 0);
                    put("riseTime", rise * 1e6);
                    break;
                }
                case Device::Type::Lm75: {
                    const bool powered = vcc - gnd >= 2.8 && std::abs(gnd) < 0.5;
                    device.sensor.power(powered);
                    device.sensor.setAddressPins(static_cast<std::uint8_t>((high("a2") ? 4 : 0) | (high("a1") ? 2 : 0) | (high("a0") ? 1 : 0)));
                    device.sensor.setTemperature(get("temperature", 25));
                    const auto sda = net(device.node.at("sda")), scl = net(device.node.at("scl"));
                    const auto others = pullers.contains(sda) ? pullers.at(sda) - (device.sensor.pullsSda() ? 1 : 0) : 0;
                    const bool held   = others > 0 || (backpackHeld.contains(sda) && backpackHeld.at(sda) <= gnd + 0.1);  // Another device holds SDA low
                    device.sensor.bus(high("scl"), high("sda") && !held, seconds);
                    if (powered) {
                        for (const auto& [name, target] : {std::pair<const char*, std::size_t>{"sda", sda}, {"scl", scl}}) {
                            const auto rise = 1.2 * pullUpOhms(target, net(device.node.at("vcc"))) * capacitance[target];  // Each wire has its own pull-up
                            auto& last   = device.lastLow[name];
                            const bool pulled = std::string_view{name} == "sda" && device.sensor.pullsSda();
                            if (!high(name) || pulled)
                                last = seconds;
                            if (pulled)
                                busDrive[target] = gnd;
                            else if (high(name) && seconds - last < rise) {  // Released, and still rising
                                busDrive[target] = gnd;
                                wake(last + rise);
                            }
                        }
                    }
                    put("errors", static_cast<double>(device.sensor.errors()));
                    put("transfers", static_cast<double>(device.sensor.transfers()));
                    put("address", device.sensor.address());
                    put("powered", powered ? 1 : 0);
                    break;
                }
            }
        }
    }

    void drivePins(const Solution& solution, double supplyVolts) {
        for (auto& entry : chip) {
            if (!entry.pin || entry.pin->isOutput())
                continue;
            const auto target = net(entry.node);
            const auto read   = busDrive.find(target);  // A character LCD driving the net during a read cycle
            if (read != busDrive.end() || solution.driven[target]) {
                const auto volts = read != busDrive.end() ? read->second : solution.voltage[target];
                if (entry.applied != 2 || entry.appliedVolts != volts) {
                    entry.applied      = 2;
                    entry.appliedVolts = volts;
                    entry.pin->setVoltage(volts, entry.feed(supplyVolts));
                }
            } else if (entry.applied != 1) {
                entry.applied = 1;
                entry.pin->setExternal(std::nullopt);
            }
        }
    }
};

Circuit::~Circuit() {
    if (model && model->mcu) {
        for (auto& run : model->runs)
            if (run.event)
                model->mcu->cancel(run.event);
        if (model->stepEvent)
            model->mcu->cancel(model->stepEvent);
        if (model->deviceEvent)
            model->mcu->cancel(model->deviceEvent);
        for (auto& element : model->elements)
            if (element.quiet_)
                model->mcu->cancel(element.quiet_);
        if (model->memories)  // Only a circuit with memory set samplers: the others leave the pins alone.
            for (auto& entry : model->chip)
                if (entry.pin)
                    entry.pin->releaseSample(this);
    }
}

namespace {
/// An RGB LED of 0.1.0 says `commonAnode` and one `forwardVoltage`: read as `common` and a threshold per colour.
void upgradeRgbLeds(Json& description) {
    if (!description.contains("components"))
        return;
    for (auto& component : description.at("components")) {
        if (component.value("type", std::string{}) != "rgb-led" || !component.contains("properties"))
            continue;
        auto& properties = component.at("properties");
        if (properties.contains("commonAnode")) {
            if (properties.at("commonAnode").get<bool>() && !properties.contains("common"))
                properties["common"] = "anode";
            properties.erase("commonAnode");
        }
        if (properties.contains("forwardVoltage")) {
            for (const auto* own : {"redForwardVoltage", "greenForwardVoltage", "blueForwardVoltage"})
                if (!properties.contains(own))
                    properties[own] = properties.at("forwardVoltage");
            properties.erase("forwardVoltage");
        }
    }
}
}  // namespace

std::expected<std::unique_ptr<Circuit>, LoadError> Circuit::create(Json description, const Library& library) {
    if (auto valid = validateCircuit(description, library); !valid)
        return std::unexpected(valid.error());
    upgradeRgbLeds(description);
    std::unique_ptr<Circuit> circuit{new Circuit};
    circuit->model  = std::make_unique<Model>();
    auto& model     = *circuit->model;
    model.owner     = circuit.get();
    const auto shape = boardShapeOf(description);
    model.columns    = shape.columns;
    model.railSplit  = shape.railSplit;
    model.splitAfter = shape.splitAfter();
    model.chipColumn = chipColumn(description);
    model.chipBoard  = description.at("chip").value("board", std::string{});
    // A standalone board (#130): each of its points is a node, after the rails; SDA is the node of D20; GND is the ground
    // rail, and the point at the voltage of the chip is the supply rail: 5V beside an ATmega2560, 3V3 beside an FPGA
    // (#343). The other potential of the board is imposed on its point.
    const auto* carrier    = chipBoardOf(description);
    const bool  standalone = carrier && carrier->at("mount") == "standalone";
    auto        components = description.at("components");  // And the parts soldered on the board, last.
    if (standalone) {
        const auto chipSupply = chipSupplyVoltage(description);
        const auto firstNode  = static_cast<int>(model.nodeCount());
        for (const auto& point : carrier->at("points"))
            if (!point.contains("sameAs"))
                model.points[point.at("name").get<std::string>()] = firstNode + static_cast<int>(model.pointNodes++);
        for (const auto& point : carrier->at("points")) {
            const auto name = point.at("name").get<std::string>();
            if (point.contains("sameAs")) {
                model.points[name] = model.points.at(point.at("sameAs").get<std::string>());
                continue;
            }
            const auto nodeIndex = model.points.at(name);
            if (!point.contains("net"))
                continue;
            const auto net = point.at("net").get<std::string>();
            if (net == "GND") {
                model.links.emplace_back(nodeIndex, 2 * static_cast<int>(model.columns) + 1);
            } else if (net != "VIN") {  // "3V3": 3.3 V
                const auto volts = static_cast<double>(net[0] - '0') + static_cast<double>(net.size() > 2 ? net[2] - '0' : 0) / 10.0;
                if (std::abs(volts - chipSupply) < 0.05)
                    model.links.emplace_back(nodeIndex, 2 * static_cast<int>(model.columns));
                else
                    model.fixedNodes.push_back({nodeIndex, volts, "the " + net + " of the board"});
            }
        }
        for (auto part : carrier->value("components", Json::array())) {
            part["id"] = "board:" + part.at("id").get<std::string>();
            components.push_back(std::move(part));
        }
    }
    const auto node = [&](const Json& text) {
        const auto spec = text.get<std::string>();
        return standalone && spec.starts_with('@') ? model.points.at(spec.substr(1)) : model.node(*resolve(description, spec));
    };

    for (const auto& wire : description.at("wires"))
        model.wires.emplace_back(node(wire.at("from")), node(wire.at("to")));
    // The interface draws and moves the wires as components of this type: it needs their footprint too.
    if (const auto* wire = library.find("wire"); wire && !description.at("wires").empty())
        model.types["wire"] = {{"name", wire->at("name")}, {"description", wire->value("description", std::string{})}, {"footprint", wire->at("footprint")},
                               {"properties", wire->at("properties")}};

    for (const auto& placed : components) {
        const auto&      type = *library.find(placed.at("type").get<std::string>());
        model.types[placed.at("type").get<std::string>()] = {
            {"name", type.at("name")}, {"description", type.value("description", std::string{})}, {"footprint", type.at("footprint")},
            {"properties", type.at("properties")}, {"state", type.value("state", Json::object())}};
        Model::Component component;
        component.id         = placed.at("id");
        component.type       = placed.at("type");
        component.properties = Json::object();
        for (const auto& [name, property] : type.at("properties").items())
            component.properties[name] = property.at("default");
        if (placed.contains("properties"))
            component.properties.update(placed.at("properties"));
        std::map<std::string, int> terminals;
        for (const auto& terminal : type.at("terminals")) {
            const std::string name = terminal.at("name");
            terminals[name]        = node(placed.at("at").at(name));
            component.terminals.push_back(terminals[name]);
        }
        // The private nodes of a model (the output of a source behind its resistance, the low side of a relay coil).
        for (const auto& name : type.at("model").value("nodes", Json::array()))
            terminals[name.get<std::string>()] = static_cast<int>(model.nodeCount()), ++model.pointNodes;
        for (const auto& [name, entry] : type.at("state").items()) {
            if (entry.at("type") == "bytes")
                continue;
            Model::StateEntry state;
            state.name        = name;
            state.boolean     = entry.at("type") == "boolean";
            state.interactive = entry.value("interactive", false);
            state.integer     = entry.value("integer", false);
            if (entry.contains("choices")) {  // The characters of a string property, rows separated by '/': the keys of a keypad.
                const auto property = entry.at("choices").get<std::string>();
                const auto layout   = component.properties.at(property).get<std::string>();
                for (const char c : layout)
                    if (c != '/')
                        state.choices.emplace_back(1, c);
                const std::set<std::string> distinct(state.choices.begin(), state.choices.end());
                const auto rows = layout.size() == 19 && layout[4] == '/' && layout[9] == '/' && layout[14] == '/';
                if (!rows || state.choices.size() != 16 || distinct.size() != 16
                    || !std::ranges::all_of(layout, [](char c) { return c > ' ' && c <= '~'; }))
                    return std::unexpected(LoadError{std::format("/components/{}/properties/{}", model.components.size(), property),
                                                     "A layout is four rows of four different keys, separated by '/': 123A/456B/789C/*0#D"});
                state.integer = true;
            }
            state.averaged    = name == "brightness" || name.ends_with(".brightness");
            if (entry.contains("minimum"))
                state.minimum = entry.at("minimum").get<double>();
            if (entry.contains("maximum"))
                state.maximum = entry.at("maximum").get<double>();
            if (entry.contains("default"))
                state.value = entry.at("default").is_boolean() ? (entry.at("default").get<bool>() ? 1.0 : 0.0) : entry.at("default").get<double>();
            component.state.push_back(std::move(state));
        }
        const auto stateIndex = [&](const std::string& name) {
            const auto found = std::ranges::find(component.state, name, &Model::StateEntry::name);
            return found == component.state.end() ? -1 : static_cast<int>(found - component.state.begin());
        };
        const Json* values = nullptr;  // What the element under way fixes by itself, instead of a property of the component.
        const auto  number = [&](const char* name) {
            return values && values->contains(name) ? values->at(name).get<double>() : component.properties.at(name).get<double>();
        };
        for (const auto& described : type.at("model").at("elements")) {
            values = described.contains("values") ? &described.at("values") : nullptr;
            const std::string kind   = described.at("type");
            if (kind == "shift-register-74hc595" || kind == "servo" || kind == "relay-module" || kind == "ws2812-strip" || kind == "ds18b20" || kind == "lm75") {
                Model::Device device;
                device.component = model.components.size();
                device.type = kind == "shift-register-74hc595" ? Model::Device::Type::Shift595
                            : kind == "servo"                  ? Model::Device::Type::Servo
                            : kind == "relay-module"           ? Model::Device::Type::Relay
                            : kind == "ws2812-strip"           ? Model::Device::Type::Ws2812
                            : kind == "ds18b20"                ? Model::Device::Type::Ds18b20
                                                               : Model::Device::Type::Lm75;
                for (const auto& name : described.at("between"))
                    device.node[name.get<std::string>()] = terminals.at(name.get<std::string>());
                for (std::size_t i = 0; i < component.state.size(); ++i)
                    device.state[component.state[i].name] = static_cast<int>(i);
                const auto property = [&](const char* name, double otherwise) {
                    const auto found = component.properties.find(name);
                    return found != component.properties.end() && found->is_number() ? found->get<double>() : otherwise;
                };
                device.capacitance = property("busCapacitance", 50.0) * 1e-12;
                device.activeLow   = component.properties.value("activeLow", false);
                if (device.type == Model::Device::Type::Servo)
                    device.servo = Servo{property("speed", 0.12)};
                else if (device.type == Model::Device::Type::Ws2812) {
                    device.strip = Ws2812Strip{static_cast<unsigned>(std::clamp(property("count", 8), 1.0, 64.0))};
                    for (unsigned i = 0; i < device.strip.pixels().size(); ++i) {
                        const auto found = device.state.find(std::format("pixel{}", i));
                        device.pixelState.push_back(found == device.state.end() ? -1 : found->second);
                    }
                }
                else if (device.type == Model::Device::Type::Ds18b20)
                    device.wire = Ds18b20{static_cast<std::uint64_t>(property("serial", 1))};
                Model::Element element;
                element.kind      = Model::Kind::Display;
                element.component = model.components.size();
                model.deviceInitial.push_back(device);
                model.devices.push_back(std::move(device));
                model.elements.push_back(element);
                continue;
            }
            if (kind == "tft-spi" || kind == "tft-parallel") {
                Model::Screen screen;
                screen.component = model.components.size();
                screen.parallel  = kind == "tft-parallel";
                screen.tft       = Tft{component.properties.at("controller") == "ili9481" ? Tft::Controller::Ili9481 : Tft::Controller::Ili9341};
                for (const auto& name : described.at("between"))
                    screen.node[name.get<std::string>()] = terminals.at(name.get<std::string>());
                for (std::size_t i = 0; i < component.state.size(); ++i)
                    screen.state[component.state[i].name] = static_cast<int>(i);
                Model::Element element;
                element.kind      = Model::Kind::Display;
                element.component = model.components.size();
                element.screen    = static_cast<int>(model.screens.size());
                model.screens.push_back(std::move(screen));
                model.elements.push_back(element);
                continue;
            }
            if (kind == "hd44780" || kind == "hd44780-i2c") {
                Model::Lcd lcd;
                if (kind == "hd44780-i2c")
                    lcd.backpack = Pcf8574{static_cast<std::uint8_t>(component.properties.at("address").get<double>())};
                lcd.component  = model.components.size();
                const auto rows = component.properties.at("rows").get<double>() >= 2 ? 2u : 1u;
                lcd.controller = Hd44780{static_cast<unsigned>(std::clamp(component.properties.at("columns").get<double>(), 1.0, rows == 2 ? 40.0 : 80.0)), rows};
                for (const auto& name : described.at("between"))
                    lcd.node[name.get<std::string>()] = terminals.at(name.get<std::string>());
                for (std::size_t i = 0; i < component.state.size(); ++i)
                    lcd.state[component.state[i].name] = static_cast<int>(i);
                Model::Element element;
                element.kind      = Model::Kind::Display;
                element.component = model.components.size();
                model.lcds.push_back(std::move(lcd));
                model.elements.push_back(element);
                continue;
            }
            const std::string prefix = described.contains("name") ? described.at("name").get<std::string>() + "." : std::string{};
            Model::Element    element;
            element.component = model.components.size();
            for (std::size_t i = 0; i < described.at("between").size(); ++i)
                element.nodes[i] = terminals.at(described.at("between")[i].get<std::string>());
            if (kind == "resistor") {
                element.kind       = Model::Kind::Resistor;
                element.resistance = number("resistance");
            } else if (kind == "relay-coil") {
                // The input of a relay module: the LED of its opto-coupler, 3.3 kohm to ground (active high) or from VCC (active low).
                element.kind       = Model::Kind::Resistor;
                element.resistance = 3300;
                if (component.properties.value("activeLow", false)) {
                    element.nodes[0] = terminals.at("vcc");
                    element.nodes[1] = terminals.at("in");
                } else {
                    element.nodes[0] = terminals.at("in");
                    element.nodes[1] = terminals.at("gnd");
                }
            } else if (kind == "led") {
                element.kind           = Model::Kind::Led;
                element.nominalCurrent = number("nominalCurrent");
                // A part of several colours gives each its own threshold (<name>ForwardVoltage).
                const auto own     = described.value("name", std::string{}) + "ForwardVoltage";
                element.diode      = semiconductor::makeDiode(number(component.properties.contains(own) ? own.c_str() : "forwardVoltage"), element.nominalCurrent,
                                                              ledIdeality, ledSeriesResistance);
                element.stateIndex     = stateIndex(prefix + "brightness");
                element.extraIndex     = stateIndex(prefix + "current");
                element.overdrivenIndex = stateIndex(prefix + "overdriven");
                if (described.contains("swapWhen")) {  // A boolean, or a choice of the common lead
                    const auto& when = component.properties.at(described.at("swapWhen").get<std::string>());
                    if (when.is_boolean() ? when.get<bool>() : when == "anode")
                        std::swap(element.nodes[0], element.nodes[1]);
                }
            } else if (kind == "diode") {
                // A diode by its family: the ideality and the series resistance of a silicon, a Schottky or a Zener part.
                const auto family   = component.properties.value("kind", std::string{"silicon"});
                element.kind        = Model::Kind::Diode;
                element.diode       = semiconductor::makeDiode(number("forwardVoltage"), number("nominalCurrent"), family == "schottky" ? 1.05 : 1.0,
                                                               family == "schottky" ? 0.2 : family == "zener" ? 5.0 : 0.5, family == "zener" ? number("breakdownVoltage") : 0.0);
                element.extraIndex  = stateIndex(prefix + "current");
                element.detailIndex[0] = stateIndex(prefix + "voltage");
                element.zener          = family == "zener";
                element.flagIndex[0]   = stateIndex(prefix + "conducting");
                element.flagIndex[1]   = stateIndex(prefix + "breakdown");
            } else if (kind == "bjt") {
                element.kind       = Model::Kind::Bjt;
                // The polarity is that of the type (transistor-pnp), or the property of the generic transistor.
                const auto polarity = described.value("polarity", component.properties.value("polarity", std::string{"npn"}));
                element.bjt        = semiconductor::makeBjt(number("gain"), number("reverseGain"), number("saturationCurrent"), polarity == "pnp");
                element.extraIndex = stateIndex(prefix + "collectorCurrent");
                element.detailIndex[0] = stateIndex(prefix + "baseCurrent");
                element.detailIndex[1] = stateIndex(prefix + "vce");
                element.detailIndex[2] = stateIndex(prefix + "region");
                element.detailIndex[3] = stateIndex(prefix + "power");
                element.flagIndex[0]   = stateIndex(prefix + "overheating");
            } else if (kind == "mosfet") {
                element.kind       = Model::Kind::Mosfet;
                const bool p       = described.value("polarity", component.properties.value("polarity", std::string{"n"})) == "p";
                // A type that gives the on resistance of a logic-level part gives it at 5 V on the gate: level 1 has
                // R = 1 / (K (Vgs - Vth)) in the ohmic region.
                const auto k       = component.properties.contains("onResistance")
                                         ? 1.0 / (number("onResistance") * std::max(0.5, 5.0 - number("threshold")))
                                         : number("transconductance");
                element.mosfet     = {number("threshold"), k, p ? -1.0 : 1.0};
                element.body       = semiconductor::makeDiode(0.75, 1.0, 1.0, 0.0);  // Same as the body diode of the ngspice references (level 1 has no series resistance for it).
                element.extraIndex = stateIndex(prefix + "drainCurrent");
                element.detailIndex[0] = stateIndex(prefix + "vgs");
                element.detailIndex[1] = stateIndex(prefix + "vds");
                element.detailIndex[2] = stateIndex(prefix + "region");
                element.detailIndex[3] = stateIndex(prefix + "power");
                element.flagIndex[0]   = stateIndex(prefix + "overheating");
            } else if (kind == "buzzer") {
                element.kind          = Model::Kind::Resistor;
                element.resistance    = number("resistance");
                element.buzzer        = true;
                element.activeBuzzer  = component.properties.at("kind").get<std::string>() == "active";
                element.resonance     = number("resonance");
                element.stateIndex    = stateIndex(prefix + "frequency");
                element.soundingIndex = stateIndex(prefix + "sounding");
                element.levelIndex    = stateIndex(prefix + "level");
                ++model.buzzers;
            } else if (kind == "photoresistor" || kind == "thermistor") {
                element.kind         = Model::Kind::Resistor;
                element.sensor       = kind == "photoresistor" ? 1 : 2;
                element.sensorA      = number(kind == "photoresistor" ? "darkResistance" : "nominalResistance");
                element.sensorB      = number(kind == "photoresistor" ? "lightResistance" : "beta");
                element.stateIndex   = stateIndex(prefix + (kind == "photoresistor" ? "light" : "temperature"));
                element.sensorOutput = stateIndex(prefix + "resistance");
                // A response time (#132) puts a first-order element between the quantity set and the one the part has reached.
                const auto seconds = [&](const char* name) {
                    const auto found = component.properties.find(name);
                    return found == component.properties.end() ? 0.0 : found->get<double>();
                };
                const auto up   = seconds("responseTime");
                const auto down = component.properties.contains("darkResponseTime") ? seconds("darkResponseTime") : up;
                const auto reached = stateIndex(prefix + "sensed");
                if (up <= 0 && down <= 0)
                    element.sensedOutput = reached;
                if (reached >= 0 && (up > 0 || down > 0)) {
                    Model::Element lag = element;
                    lag.kind           = Model::Kind::FirstOrder;
                    lag.sensor         = 0;
                    lag.response       = true;
                    lag.storage        = up;
                    lag.storageDown    = down;
                    lag.targetIndex    = element.stateIndex;
                    lag.stateIndex     = reached;
                    lag.sensorOutput   = -1;
                    lag.memory = lag.initial = component.state[static_cast<std::size_t>(element.stateIndex)].value;
                    component.state[static_cast<std::size_t>(reached)].value = lag.memory;
                    element.follows = static_cast<int>(model.elements.size());
                    model.elements.push_back(lag);
                    ++model.memories;
                }
                model.sensors.push_back(model.elements.size());
                element.resistance = element.sensorA;
            } else if (kind == "switch") {
                element.kind       = Model::Kind::Switch;
                element.stateIndex = stateIndex(described.contains("state") ? described.at("state").get<std::string>() : prefix + "pressed");
                element.invert     = described.value("invert", false);
                element.equals     = described.value("equals", 0);
                const auto bounce  = component.properties.contains("bounce") ? component.properties.at("bounce").get<double>() / 1000.0 : 0.0;
                if (bounce > 0 && element.stateIndex >= 0 && component.state[static_cast<std::size_t>(element.stateIndex)].interactive) {
                    // The two contacts of a changeover switch share one: they bounce together, never both closed.
                    const auto shared = std::ranges::find_if(model.contacts, [&](const Model::Contact& contact) {
                        return contact.component == element.component && contact.stateIndex == element.stateIndex && contact.equals == element.equals;
                    });
                    element.contact = static_cast<int>(shared - model.contacts.begin());
                    if (shared == model.contacts.end()) {
                        const auto& entry = component.state[static_cast<std::size_t>(element.stateIndex)];
                        const bool  level = element.equals ? entry.value == element.equals : entry.value != 0.0;
                        model.contacts.push_back({.component = element.component, .stateIndex = element.stateIndex, .equals = element.equals,
                                                  .label = std::format("{}/{}", entry.name, element.equals), .bounce = bounce, .level = level, .target = level});
                    }
                }
            } else if (kind == "encoder") {
                // Two contacts to the common terminal, walked through the quadrature by the steps of the encoder.
                Model::Encoder encoder;
                encoder.component  = element.component;
                encoder.stepsIndex = stateIndex("steps");
                encoder.transition = number("transitionTime") / 1000.0;
                encoder.quarter = encoder.wanted = 4 * std::llround(component.state[static_cast<std::size_t>(encoder.stepsIndex)].value);
                const auto bounce = component.properties.contains("bounce") ? number("bounce") / 1000.0 : 0.0;
                for (int side = 0; side < 2; ++side) {
                    (side == 0 ? encoder.a : encoder.b) = static_cast<int>(model.contacts.size());
                    model.contacts.push_back({.component = element.component, .label = side == 0 ? "a" : "b", .bounce = bounce});
                    Model::Element contact = element;
                    contact.kind           = Model::Kind::Switch;
                    contact.nodes[0]       = element.nodes[side];
                    contact.nodes[1]       = element.nodes[2];
                    contact.stateIndex     = encoder.stepsIndex;
                    contact.contact        = static_cast<int>(model.contacts.size()) - 1;
                    model.elements.push_back(contact);
                }
                model.encoders.push_back(encoder);
                continue;
            } else if (kind == "potentiometer") {
                element.kind       = Model::Kind::Potentiometer;
                element.resistance = number("resistance");
                element.stateIndex = stateIndex(prefix + "position");
                element.extraIndex = stateIndex(prefix + "voltage");
            } else if (kind == "variable-resistor") {
                element.kind         = Model::Kind::Load;
                element.stateIndex   = stateIndex(prefix + "resistance");
                element.voltageIndex = stateIndex(prefix + "voltage");
                element.extraIndex   = stateIndex(prefix + "current");
            } else if (kind == "meter") {
                element.kind         = Model::Kind::Meter;
                element.voltageIndex = stateIndex(prefix + "voltage");
            } else if (kind == "capacitor" || kind == "inductor" || kind == "first-order") {
                element.kind = kind == "capacitor" ? Model::Kind::Capacitor : kind == "inductor" ? Model::Kind::Inductor : Model::Kind::FirstOrder;
                if (element.kind == Model::Kind::Capacitor) {
                    element.polarized    = component.properties.value("polarized", false);
                    element.ratedVoltage = component.properties.value("ratedVoltage", 0.0);
                    element.flagIndex[0] = stateIndex(prefix + "reversed");
                    element.flagIndex[1] = stateIndex(prefix + "overvoltage");
                    element.storage      = number("capacitance");
                    element.resistance   = std::max(number("esr"), minimumResistance);
                    element.voltageIndex = stateIndex(prefix + "voltage");
                    element.extraIndex   = stateIndex(prefix + "current");
                    element.chargeIndex  = stateIndex(prefix + "charge");
                    element.stateIndex   = element.voltageIndex;
                } else if (element.kind == Model::Kind::Inductor) {
                    element.storage      = number("inductance");
                    element.resistance   = std::max(number("resistance"), minimumResistance);
                    element.extraIndex   = stateIndex(prefix + "current");
                    element.voltageIndex = stateIndex(prefix + "voltage");
                    element.stateIndex   = element.extraIndex;
                } else {
                    element.storage     = number("timeConstant");
                    element.stateIndex  = stateIndex(prefix + "value");
                    element.targetIndex = stateIndex(prefix + "target");
                }
                element.initial = element.memory = component.state[static_cast<std::size_t>(element.stateIndex)].value;
                ++model.memories;
            } else if (kind == "supply" || kind == "generator") {
                element.kind         = Model::Kind::Supply;
                element.generator    = kind == "generator";
                element.sinks        = described.value("sinks", false);
                if (element.generator) {
                    element.waveformIndex  = stateIndex(prefix + "waveform");
                    element.frequencyIndex = stateIndex(prefix + "frequency");
                    element.amplitudeIndex = stateIndex(prefix + "amplitude");
                    element.offsetIndex    = stateIndex(prefix + "offset");
                    element.dutyIndex      = stateIndex(prefix + "duty");
                    element.periodIndex    = stateIndex(prefix + "period");
                    element.countIndex     = stateIndex(prefix + "sampleCount");
                    element.run            = static_cast<int>(model.runs.size());
                    model.runs.emplace_back();
                }
                element.stateIndex   = stateIndex(prefix + (element.generator ? "setpoint" : "voltage"));
                element.limitIndex   = stateIndex(prefix + "currentLimit");
                element.enabledIndex = stateIndex(prefix + "enabled");
                element.voltageIndex = stateIndex(prefix + "outputVoltage");
                element.extraIndex   = stateIndex(prefix + "outputCurrent");
                element.modeIndex    = stateIndex(prefix + "mode");
            } else {
                element.kind = Model::Kind::Wire;
            }
            model.elements.push_back(element);
        }
        model.components.push_back(std::move(component));
    }
    circuit->source = std::move(description);
    model.refreshSensors();
    circuit->update();
    return circuit;
}

std::expected<void, LoadError> Circuit::attach(core::Device& mcu) {
    detach();
    model->privateNodes = 0;
    const auto package  = Json::parse(mcu.chipJson(), nullptr, false);
    if (!package.is_object() || !package.contains("pins"))
        return std::unexpected(LoadError{"/chip/mcu", "This microcontroller has no package description"});
    const auto count = static_cast<unsigned>(package.at("pins").size());
    const auto half  = count / 2;
    const auto* carrier    = model->chipBoard.empty() ? nullptr : BoardLibrary::builtin().find(model->chipBoard);
    const bool  standalone = carrier && carrier->at("mount") == "standalone";
    const auto  width      = carrier ? carrier->at("size").at(0).get<unsigned>() : half;  // Columns it takes, the board's or the package's
    if (!standalone && model->chipColumn + width - 1 > model->columns)
        return std::unexpected(LoadError{"/chip/column", std::format("A {}-pin package does not fit on the board from column {}", count, model->chipColumn)});
    // A generator set before there was a clock may ask for steps this one cannot keep: refused before anything is attached.
    for (const auto& element : model->elements) {
        if (!element.generator)
            continue;
        const auto& run = model->runs[static_cast<std::size_t>(element.run)];
        if (auto problem = model->spacing(model->components[element.component].id, static_cast<int>(model->number(element, element.waveformIndex)),
                                          model->number(element, element.frequencyIndex), model->number(element, element.dutyIndex),
                                          model->number(element, element.periodIndex), run.samples.size(), &mcu))
            return std::unexpected(LoadError{std::format("/components/{}", element.component), *problem});
    }
    // A chip on a board: its pins are where the points of the board put them. Otherwise the package says: the first half of
    // the pins along row e, the others back along row f.
    const Json* board = model->chipBoard.empty() ? nullptr : BoardLibrary::builtin().find(model->chipBoard);
    if (!model->chipBoard.empty() && !board)
        return std::unexpected(LoadError{"/chip/board", "Unknown board: " + model->chipBoard});
    for (const auto& described : package.at("pins")) {
        Model::ChipPin entry;
        entry.number      = described.at("n").get<unsigned>();
        const auto bottom = entry.number <= half;
        auto       hole   = Hole{bottom ? 'e' : 'f', 0, bottom ? model->chipColumn + entry.number - 1 : model->chipColumn + count - entry.number};
        if (board && !standalone) {
            const auto point = std::ranges::find_if(board->at("points"), [&](const Json& p) { return p.contains("pin") && p.at("pin").get<unsigned>() == entry.number; });
            if (point == board->at("points").end())
                return std::unexpected(LoadError{"/chip/board", std::format("The board {} has no point for pin {}", model->chipBoard, entry.number)});
            hole = Hole{point->at("at").at(1).get<int>() == 0 ? 'e' : 'f', 0, model->chipColumn + point->at("at").at(0).get<unsigned>()};
        }
        entry.node        = standalone ? -1 : model->node(hole);
        if (standalone) {
            // The point of the board that this pin is wired to; a pin that none reaches (VCC, XTAL...) is a node of its own.
            const auto point = std::ranges::find_if(board->at("points"), [&](const Json& p) { return p.contains("pin") && p.at("pin").get<unsigned>() == entry.number; });
            if (point != board->at("points").end()) {
                entry.node = model->pointNode(point->at("name").get<std::string>());
            } else {
                entry.node = static_cast<int>(model->nodeCount());  // The count includes the private nodes made so far
                ++model->privateNodes;
            }
        }
        // The bank of the pin has a supply of its own on this board: 1.8 V for the keys of a Tang Nano (#304).
        if (described.contains("bank") && described.at("bank").is_number_unsigned())
            entry.bank = described.at("bank").get<unsigned>();
        if (entry.bank && board && board->contains("banks"))
            entry.bankVolts = board->at("banks").value(std::to_string(*entry.bank), 0.0);
        if (package.contains("electrical")) {  // The pin drivers of the data sheet (mcus/*.json "electrical")
            const auto& electrical = package.at("electrical");
            entry.rHigh            = electrical.value("outputResistanceHigh", defaultOutputResistance);
            entry.rLow             = electrical.value("outputResistanceLow", defaultOutputResistance);
            entry.limit            = electrical.value("pinCurrentLimit", defaultPinLimit);
        }
        if (described.contains("port") && described.at("port").is_string()) {
            entry.name  = described.at("port");
            entry.label = described.value("label", std::string{});
            entry.pin   = mcu.pin(entry.name);
        }
        model->chip.push_back(std::move(entry));
    }
    model->mcu = &mcu;
    // The chip says what feeds it: the supply rail, the outputs driven high, the pull-ups and the protection diodes of
    // the inputs are at its voltage, 3.3 V for an FPGA as 5 V for an ATmega328P (#304).
    supply = mcu.supplyVoltage();
    model->resetAverages(mcu.cycles());
    model->topologyDirty = true;
    // The memory starts from this instant; an analog input that samples brings it to its own instant first.
    model->stepAt = mcu.cycles();
    model->drives.clear();
    model->warnings.clear();
    if (model->memories)
        for (auto& entry : model->chip)
            if (entry.pin)
                entry.pin->onSample(this, [this] { sample(); });
    reprogramAll();
    update();

    // The pin a component is wired to: the nearest MCU signal pin, through wires and resistors, never through a rail.
    for (auto& component : model->components) {
        component.pin.clear();
        std::set<std::size_t>   seen;
        std::queue<std::size_t> pending;
        const auto              visit = [&](int nodeIndex) {
            const auto target = model->net(nodeIndex);
            if (seen.insert(target).second)
                pending.push(target);
        };
        for (const auto nodeIndex : component.terminals)
            visit(nodeIndex);
        while (!pending.empty() && component.pin.empty()) {
            const auto target = pending.front();
            pending.pop();
            bool rail = false;
            for (int i = 0; i < 4; ++i)
                rail = rail || model->net(2 * static_cast<int>(model->columns) + i) == target;
            if (rail)
                continue;
            for (const auto& entry : model->chip)
                if (entry.pin && model->net(entry.node) == target && component.pin.empty())
                    component.pin = entry.label.empty() ? entry.name : entry.label;
            for (const auto& element : model->elements)
                if (element.kind == Model::Kind::Resistor || element.kind == Model::Kind::Load) {
                    if (model->net(element.nodes[0]) == target)
                        visit(element.nodes[1]);
                    if (model->net(element.nodes[1]) == target)
                        visit(element.nodes[0]);
                }
        }
    }
    return {};
}

void Circuit::detach() {
    if (!model->mcu)
        return;
    for (auto& run : model->runs)
        if (run.event)
            model->mcu->cancel(std::exchange(run.event, 0));
    if (model->stepEvent)
        model->mcu->cancel(std::exchange(model->stepEvent, 0));
    if (model->deviceEvent)
        model->mcu->cancel(std::exchange(model->deviceEvent, 0));
    for (auto& entry : model->chip)
        if (entry.pin) {
            entry.pin->releaseSample(this);
            if (entry.applied == 2 && !entry.pin->isOutput())
                entry.pin->setExternal(std::nullopt);
        }
    model->chip.clear();
    model->stepAt = 0;
    model->drives.clear();
    model->settleContacts();
    for (auto& element : model->elements)
        if (element.quiet_)
            model->mcu->cancel(std::exchange(element.quiet_, 0));  // The call that tells a buzzer its signal stopped belongs to this MCU
    model->mcu           = nullptr;
    model->topologyDirty = true;
    for (auto& component : model->components)
        component.pin.clear();
    update();
}

void Circuit::update() {
    if (model->solving)
        return;
    model->solving = true;
    model->accumulate();
    if (model->topologyDirty)
        model->rebuildTopology();
    if (model->transient) {
        settle();
        model->solving = false;
        reobserve();
        return;
    }
    if (model->memories) {  // Only inert capacitors: they keep no time, but the time path may start from here.
        model->stepAt = model->mcu ? model->mcu->cycles() : Cycles{0};
        model->drives.clear();
    }
    if (model->remembered.size() > maxRemembered)
        model->remembered.clear();
    const auto [found, inserted] = model->remembered.try_emplace(model->key());
    if (inserted)
        found->second = model->solve(supply, found->first, 0.0);
    else
        model->fixed.clear();  // Only valid right after a solve; drive() solves again when it needs it.
    const auto& solution = found->second;
    model->apply(solution);
    model->observeScreens(solution);
    model->observeLcds(solution);
    model->observeDevices(solution);
    shortCircuits = solution.shorts;
    model->drivePins(solution, supply);
    model->solving = false;
    reobserve();
}

void Circuit::reobserve() {
    // A peripheral changed what it drives: the circuit is solved again at the same instant, so that the LEDs on its outputs
    // and the next device of a chain see it (a few rounds at most: each round is one device further along a chain).
    if (model->devicesChanged && model->deviceDepth >= 4)
        model->devicesChanged = false;  // The chain is longer than the rounds allowed: the flag does not carry over to an unrelated instant
    if (model->devicesChanged && model->deviceDepth < 4) {
        model->devicesChanged = false;
        model->forceSolve     = true;
        model->remembered.clear();
        ++model->deviceDepth;
        update();
        --model->deviceDepth;
        model->forceSolve = false;
    }
    if (model->deviceDepth == 0 && model->mcu) {
        if (!model->deviceWake) {
            if (model->deviceEvent)
                model->mcu->cancel(std::exchange(model->deviceEvent, 0));
        } else {
            const auto at = std::max(static_cast<Cycles>(std::ceil(*model->deviceWake * static_cast<double>(model->mcu->clockHz()))), model->mcu->cycles() + 1);
            // An event already due before `at` stays: it solves again and asks for the next date (a strip that is fed edges
            // every few hundred nanoseconds would otherwise cancel and schedule one for each of them).
            if (!model->deviceEvent || model->deviceEventAt > at) {
                if (model->deviceEvent)
                    model->mcu->cancel(std::exchange(model->deviceEvent, 0));
                model->deviceEventAt = at;
                model->deviceEvent   = model->mcu->schedule(at, [this](Cycles) {
                    model->deviceEvent = 0;
                    update();
                });
            }
        }
    }
}

void Circuit::settle() {
    auto&      m   = *model;
    const auto now = m.mcu ? m.mcu->cycles() : Cycles{0};
    if (now < m.stepAt) {  // The MCU clock restarted without restart(): it forgot the step it had.
        m.stepAt    = now;
        m.stepEvent = 0;
        m.drives.clear();
    }
    // First the memory reaches this instant under the sources it had (a step of the length that elapsed), then the
    // sources of now apply to it. A step of zero is the present instant: the memory does not move.
    const auto              drives = m.key();
    std::optional<Model::Solution> reached;
    if (now > m.stepAt && m.drives.size() == m.chip.size())
        reached = m.advance(supply, now);
    m.moved            = reached && m.moved;
    const bool changed = !reached || drives != m.drives || m.forceSolve;
    if (changed) {
        for (auto& entry : m.chip)
            entry.slope = 0;  // What the inputs did is no guide to what they do under other sources.
        if (reached)  // What the memory reached is where the new sources take it from.
            for (std::size_t i = 0; i < m.elements.size(); ++i)
                if (m.elements[i].remembers())
                    m.elements[i].memory = reached->memory[i];
    }
    const auto solution = changed ? m.solve(supply, drives, 0.0) : std::move(*reached);
    m.drives            = drives;
    m.stepAt            = now;
    m.resting           = !changed && m.quiet;
    m.apply(solution);
    m.observeScreens(solution);
    m.observeLcds(solution);
    m.observeDevices(solution);
    shortCircuits = solution.shorts;
    m.drivePins(solution, supply);
    // The next step: a regular one, or where an input crosses its threshold. None at rest, until the next event.
    if (!m.mcu)
        return;
    if (m.stepEvent)
        m.mcu->cancel(std::exchange(m.stepEvent, 0));
    if (m.resting || m.stepCycles == 0)
        return;
    auto next = m.stepAt + m.stepCycles;
    if (const auto crossing = m.crossing(supply); crossing && *crossing < next)
        next = *crossing;
    m.stepEvent = m.mcu->schedule(std::max(next, now + 1), [this](Cycles) {
        model->stepEvent = 0;
        stepMemory();
    });
    ++m.stepsScheduled;
}

void Circuit::stepMemory() {
    update();
    if (model->moved && observed)
        observed(model->mcu->cycles());
}

void Circuit::reach() {
    if (model->transient && model->mcu && !model->solving && model->mcu->cycles() > model->stepAt)
        update();
}

void Circuit::sample() {
    if (model->transient && model->mcu && !model->solving && model->mcu->cycles() > model->stepAt)
        stepMemory();
}

void Circuit::restart() {
    model->resetAverages(model->mcu ? model->mcu->cycles() : Cycles{0});
    if (model->memories) {  // The capacitors are discharged, the inductors carry nothing: the bench starts again.
        for (auto& element : model->elements)  // A sensor has had all the time it needs: it has reached what is set.
            element.memory = element.response ? model->number(element, element.targetIndex) : element.initial;
        if (model->stepEvent && model->mcu)
            model->mcu->cancel(model->stepEvent);
        model->stepEvent = 0;
        model->stepAt    = model->mcu ? model->mcu->cycles() : Cycles{0};
        model->drives.clear();
    }
    for (auto& contact : model->contacts)
        contact.rank = 0;  // The same run again gives the same bounces.
    if (!model->runs.empty() || model->memories || !model->devices.empty() || !model->contacts.empty()) {  // The MCU forgot every scheduled call when it reset: the waves start again.
        reprogramAll();
        model->remembered.clear();
        update();
    }
}

void Circuit::reprogramAll() {
    model->settleContacts();  // The MCU forgot the transitions to come: every contact is where it was going.
    for (std::size_t i = 0; i < model->elements.size(); ++i)
        reprogram(i);
}

void Circuit::reprogram(std::size_t index) {
    auto& element = model->elements[index];
    if (!element.generator)
        return;
    auto& run = model->runs[static_cast<std::size_t>(element.run)];
    if (run.event && model->mcu)
        model->mcu->cancel(run.event);
    run.event      = 0;
    run.origin     = model->mcu ? model->mcu->cycles() : Cycles{0};
    auto& setpoint = *model->entryOf(element, element.stateIndex);
    if (model->number(element, element.enabledIndex) == 0.0) {
        setpoint.value = 0.0;
        return;
    }
    setpoint.value = model->waveValue(element, run, 0);
    scheduleStep(index, 0, run.origin);
}

void Circuit::changeContact(std::size_t index, bool target, bool settle) {
    auto& contact = model->contacts[index];
    // Asked for where it already is, or already going: a burst under way goes on (the other contact of an encoder, another key).
    if (!settle && contact.target == target)
        return;
    if (contact.event && model->mcu)
        model->mcu->cancel(contact.event);
    contact.event = 0;
    contact.toggles.clear();
    contact.next          = 0;
    contact.target        = target;
    if (settle || contact.bounce <= 0 || !model->mcu) {
        contact.level = target;
        return;
    }
    // The first transition now, then pairs that leave and come back, in distinct sixteenths of the bounce time.
    const auto    now    = model->mcu->cycles();
    const auto    window = contact.bounce * static_cast<double>(model->mcu->clockHz());
    std::uint64_t random = 0xcbf29ce484222325ull;  // FNV-1a of the id and the contact, then splitmix64: the same on every host.
    for (const auto& text : {model->components[contact.component].id, std::string{"/"}, contact.label})
        for (const char c : text)
            random = (random ^ static_cast<std::uint8_t>(c)) * 0x100000001b3ull;
    random ^= ++contact.rank;
    const auto draw = [&random](std::uint64_t bound) {
        random += 0x9e3779b97f4a7c15ull;
        auto z = random;
        z      = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z      = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return (z ^ (z >> 31)) % bound;
    };
    std::vector<std::uint64_t> slots(15);
    std::iota(slots.begin(), slots.end(), 1u);
    const auto count = 2 * (1 + draw(4));
    for (std::size_t i = 0; i < count; ++i)
        std::swap(slots[i], slots[i + draw(slots.size() - i)]);
    std::sort(slots.begin(), slots.begin() + static_cast<std::ptrdiff_t>(count));
    // From the other level (a change that interrupts a burst may find it there already: the first transition is then missing).
    contact.level = target;
    Cycles last   = now;
    for (std::size_t i = 0; i < count; ++i) {
        last = std::max(last + 1, now + static_cast<Cycles>(std::llround(window * static_cast<double>(slots[i]) / 16.0)));
        contact.toggles.push_back(last);
    }
    scheduleContact(index);
}

void Circuit::scheduleContact(std::size_t index) {
    auto& contact = model->contacts[index];
    contact.event = model->mcu->schedule(std::max(contact.toggles[contact.next], model->mcu->cycles() + 1), [this, index](Cycles) {
        auto& due = model->contacts[index];
        due.event = 0;
        reach();
        model->accumulate();
        due.level = !due.level;
        ++due.next;
        model->topologyDirty = true;
        update();
        if (observed)
            observed(model->mcu->cycles());
        auto& after = model->contacts[index];
        if (!after.event && after.next < after.toggles.size())
            scheduleContact(index);
    });
}

void Circuit::turn(std::size_t index) {
    auto& encoder = model->encoders[index];
    if (encoder.quarter == encoder.wanted)
        return;
    encoder.quarter += encoder.wanted > encoder.quarter ? 1 : -1;
    encoder.moved = true;
    encoder.last  = model->mcu->cycles();
    // The quadrature of a detent, forwards: A closes, B closes, A opens, B opens; backwards, the reverse.
    const auto phase = ((encoder.quarter % 4) + 4) % 4;
    changeContact(static_cast<std::size_t>(encoder.a), phase == 1 || phase == 2, false);
    changeContact(static_cast<std::size_t>(encoder.b), phase == 2 || phase == 3, false);
    model->topologyDirty = true;
}

void Circuit::scheduleTurn(std::size_t index) {
    auto&      encoder = model->encoders[index];
    const auto period  = std::max<Cycles>(1, static_cast<Cycles>(std::llround(encoder.transition * static_cast<double>(model->mcu->clockHz()))));
    const auto due     = encoder.moved ? std::max(encoder.last + period, model->mcu->cycles() + 1) : model->mcu->cycles() + 1;
    encoder.event      = model->mcu->schedule(due, [this, index](Cycles) {
        model->encoders[index].event = 0;
        reach();
        model->accumulate();
        turn(index);
        update();
        if (observed)
            observed(model->mcu->cycles());
        if (!model->encoders[index].event && model->encoders[index].quarter != model->encoders[index].wanted)
            scheduleTurn(index);
    });
}

void Circuit::scheduleStep(std::size_t index, std::uint64_t step, Cycles now) {
    if (!model->mcu)
        return;
    const auto& element = model->elements[index];
    auto&       run     = model->runs[static_cast<std::size_t>(element.run)];
    const auto  next    = std::max(model->stepCycle(element, run, step + 1), now + 1);
    run.event           = model->mcu->schedule(next, [this, index, following = step + 1](Cycles) { stepGenerator(index, following); });
}

void Circuit::stepGenerator(std::size_t index, std::uint64_t step) {
    const auto& element = model->elements[index];
    auto&       run     = model->runs[static_cast<std::size_t>(element.run)];
    run.event           = 0;
    reach();  // The memory reaches this instant under the previous setpoint.
    model->entryOf(element, element.stateIndex)->value = model->waveValue(element, run, step);
    model->remembered.clear();  // The setpoint is continuous: a remembered solution is for another instant.
    update();
    const auto now = model->mcu->cycles();
    if (observed)
        observed(now);
    scheduleStep(index, step, now);
}

const std::vector<std::string>& Circuit::warnings() const noexcept {
    return model->warnings;
}

std::uint64_t Circuit::scheduledSteps() const noexcept {
    return model->stepsScheduled;
}

Json Circuit::memory() const {
    Json result = Json::object();
    for (const auto& element : model->elements)
        if (element.remembers()) {
            const auto& component = model->components[element.component];
            auto&       entry     = result[component.id];
            entry["type"]         = component.type;
            entry["memory"].push_back(element.memory);
        }
    return result;
}

void Circuit::remember(const Json& carried) {
    bool restored = false;
    for (std::size_t c = 0; c < model->components.size(); ++c) {
        const auto& component = model->components[c];
        if (!carried.contains(component.id) || carried.at(component.id).at("type") != component.type)
            continue;
        const auto& values = carried.at(component.id).at("memory");
        std::size_t k      = 0;
        for (auto& element : model->elements)
            if (element.component == c && element.remembers() && k < values.size())
                element.memory = values[k++].get<double>();
        restored = true;
    }
    if (!restored)
        return;
    // From this instant, under the sources of now.
    model->stepAt = model->mcu ? model->mcu->cycles() : Cycles{0};
    model->drives.clear();
    model->remembered.clear();
    update();
}

std::vector<std::string> Circuit::componentIds() const {
    std::vector<std::string> ids;
    for (const auto& component : model->components)
        ids.push_back(component.id);
    return ids;
}

bool Circuit::has(std::string_view id) const noexcept {
    return std::ranges::find(model->components, id, &Model::Component::id) != model->components.end();
}

const Tft* Circuit::display(std::string_view id) const {
    const auto component = std::ranges::find(model->components, id, &Model::Component::id);
    if (component == model->components.end())
        return nullptr;
    const auto index = static_cast<std::size_t>(component - model->components.begin());
    for (const auto& screen : model->screens)
        if (screen.component == index)
            return &screen.tft;
    return nullptr;
}

const Hd44780* Circuit::characterDisplay(std::string_view id) const {
    const auto component = std::ranges::find(model->components, id, &Model::Component::id);
    if (component == model->components.end())
        return nullptr;
    const auto index = static_cast<std::size_t>(component - model->components.begin());
    for (const auto& lcd : model->lcds)
        if (lcd.component == index)
            return &lcd.controller;
    return nullptr;
}

nlohmann::json Circuit::screenImage(std::string_view id) const {
    if (const auto* lcd = characterDisplay(id)) {
        auto cells = nlohmann::json::array();
        for (unsigned row = 0; row < lcd->rows(); ++row)
            for (unsigned column = 0; column < lcd->columns(); ++column) {
                const auto code = lcd->codeAt(column, row);
                cells.push_back(code ? nlohmann::json(lcd->glyph(*code)) : nlohmann::json(std::array<std::uint8_t, 8>{}));
            }
        const auto cursor = lcd->cursorCell();
        return {{"columns", lcd->columns()},
                {"rows", lcd->rows()},
                {"revision", lcd->revision()},
                {"on", lcd->powered() && lcd->displayOn()},
                {"cells", std::move(cells)},
                {"cursor", cursor && lcd->cursorOn() ? nlohmann::json{cursor->first, cursor->second} : nlohmann::json(nullptr)},
                {"blink", cursor && lcd->blinkOn() ? nlohmann::json{cursor->first, cursor->second} : nlohmann::json(nullptr)},
                {"text", lcd->text()}};
    }
    const auto* tft = display(id);
    if (tft == nullptr)
        return nullptr;
    // What the panel shows, as RGB565 in base64.
    static constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const auto                        shown    = tft->shown();
    std::string                       bytes;
    bytes.reserve(shown.size() * 2 + 2);
    for (const auto pixel : shown) {
        const auto word = static_cast<unsigned>(((pixel >> 19) & 0x1F) << 11 | ((pixel >> 10) & 0x3F) << 5 | ((pixel >> 3) & 0x1F));
        bytes += static_cast<char>(word >> 8);
        bytes += static_cast<char>(word & 0xFF);
    }
    std::string text;
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const auto chunk = static_cast<unsigned>(static_cast<unsigned char>(bytes[i])) << 16
                           | (i + 1 < bytes.size() ? static_cast<unsigned>(static_cast<unsigned char>(bytes[i + 1])) << 8 : 0u)
                           | (i + 2 < bytes.size() ? static_cast<unsigned>(static_cast<unsigned char>(bytes[i + 2])) : 0u);
        text += alphabet[(chunk >> 18) & 63];
        text += alphabet[(chunk >> 12) & 63];
        text += i + 1 < bytes.size() ? alphabet[(chunk >> 6) & 63] : '=';
        text += i + 2 < bytes.size() ? alphabet[chunk & 63] : '=';
    }
    return {{"width", tft->width()}, {"height", tft->height()}, {"revision", tft->revision()}, {"rgb565", std::move(text)}};
}

std::optional<double> Circuit::state(std::string_view id, std::string_view name) const {
    if (model->buzzers && model->mcu)
        model->silence(model->mcu->cycles());  // A passive buzzer whose signal stopped is quiet when it is asked
    const auto component = std::ranges::find(model->components, id, &Model::Component::id);
    if (component == model->components.end())
        return std::nullopt;
    const auto entry = std::ranges::find(component->state, name, &Model::StateEntry::name);
    return entry == component->state.end() ? std::nullopt : std::optional{entry->value};
}

bool Circuit::averaged(std::string_view id, std::string_view name) const {
    const auto component = std::ranges::find(model->components, id, &Model::Component::id);
    if (component == model->components.end())
        return false;
    const auto entry = std::ranges::find(component->state, name, &Model::StateEntry::name);
    return entry != component->state.end() && entry->averaged;
}

std::optional<double> Circuit::choice(std::string_view id, std::string_view name, std::string_view word) const {
    const auto component = std::ranges::find(model->components, id, &Model::Component::id);
    if (component == model->components.end())
        return std::nullopt;
    const auto entry = std::ranges::find(component->state, name, &Model::StateEntry::name);
    if (entry == component->state.end() || entry->choices.empty())
        return std::nullopt;
    if (word.empty())
        return 0.0;
    const auto found = std::ranges::find(entry->choices, word);
    return found == entry->choices.end() ? std::nullopt : std::optional{static_cast<double>(found - entry->choices.begin() + 1)};
}

std::expected<void, SetError> Circuit::set(std::string_view id, std::string_view name, double value) {
    return apply(id, name, value, false);
}

std::expected<void, SetError> Circuit::restore(std::string_view id, std::string_view name, double value) {
    return apply(id, name, value, true);
}

std::expected<void, SetError> Circuit::apply(std::string_view id, std::string_view name, double value, bool settle) {
    const auto component = std::ranges::find(model->components, id, &Model::Component::id);
    if (component == model->components.end())
        return std::unexpected(SetError::UnknownComponent);
    const auto entry = std::ranges::find(component->state, name, &Model::StateEntry::name);
    if (entry == component->state.end())
        return std::unexpected(SetError::UnknownState);
    if (!entry->interactive)
        return std::unexpected(SetError::NotInteractive);
    if (!std::isfinite(value) || (entry->boolean && value != 0.0 && value != 1.0) || (entry->integer && value != std::floor(value))
        || (entry->minimum && value < *entry->minimum)
        || (entry->maximum && value > *entry->maximum))
        return std::unexpected(SetError::OutOfRange);
    if (entry->value == value && !settle)  // A restore of the same value still ends what it started.
        return {};
    if (refusal(id, name, value))
        return std::unexpected(SetError::OutOfRange);
    reach();  // The memory reaches this instant under the value that stood until now.
    model->accumulate();
    entry->value     = value;
    const auto owner = static_cast<std::size_t>(component - model->components.begin());
    const auto index = static_cast<int>(entry - component->state.begin());
    if (settle)  // As it stands after all the time it needs: nothing bounces, turns or warms up.
        for (auto& element : model->elements)
            if (element.response && element.component == owner && element.targetIndex == index) {
                element.memory = value;
                component->state[static_cast<std::size_t>(element.stateIndex)].value = value;
            }
    for (std::size_t i = 0; i < model->contacts.size(); ++i) {
        const auto& contact = model->contacts[i];
        if (contact.component == owner && contact.stateIndex == index)
            changeContact(i, contact.equals ? value == contact.equals : value != 0.0, settle);
    }
    for (std::size_t i = 0; i < model->encoders.size(); ++i) {
        auto& encoder = model->encoders[i];
        if (encoder.component != owner || encoder.stepsIndex != index)
            continue;
        encoder.wanted = 4 * std::llround(value);
        if (settle || !model->mcu) {  // Without a clock time does not pass: it is there.
            if (encoder.event && model->mcu)
                model->mcu->cancel(encoder.event);  // The turn under way ends here.
            encoder.event    = 0;
            encoder.moved    = false;
            encoder.quarter  = encoder.wanted;
            const auto phase = ((encoder.quarter % 4) + 4) % 4;
            changeContact(static_cast<std::size_t>(encoder.a), phase == 1 || phase == 2, true);
            changeContact(static_cast<std::size_t>(encoder.b), phase == 2 || phase == 3, true);
        } else if (!encoder.event)
            scheduleTurn(i);
    }
    model->refreshSensors();
    model->topologyDirty = true;  // A switch changes the nets; everything else only needs the memory cleared, which this does too.
    for (std::size_t i = 0; i < model->elements.size(); ++i)
        if (model->elements[i].generator && model->elements[i].component == static_cast<std::size_t>(component - model->components.begin()))
            reprogram(i);  // A wave that was changed starts again from its first sample.
    update();
    return {};
}

std::optional<std::string> Circuit::refusal(std::string_view id, std::string_view name, double value) const {
    const auto component = std::ranges::find(model->components, id, &Model::Component::id);
    if (component == model->components.end())
        return std::format("The circuit has no component {}", id);
    const auto entry = std::ranges::find(component->state, name, &Model::StateEntry::name);
    if (entry == component->state.end())
        return std::format("Component {} has no state {}", id, name);
    if (!std::isfinite(value))
        return std::format("{}.{} must be a finite number", id, name);
    if (entry->integer && value != std::floor(value))
        return std::format("{}.{} is a whole number", id, name);
    if (entry->boolean ? value != 0.0 && value != 1.0 : (entry->minimum && value < *entry->minimum) || (entry->maximum && value > *entry->maximum))
        return std::format("{} is outside the range of {}.{}: [{}, {}]", value, id, name,
                           entry->minimum ? std::format("{}", *entry->minimum) : "-inf", entry->maximum ? std::format("{}", *entry->maximum) : "+inf");
    for (const auto& element : model->elements) {
        if (!element.generator || &model->components[element.component] != &*component)
            continue;
        const auto plan = [&](int index, double current) { return component->state[static_cast<std::size_t>(index)].name == name ? value : current; };
        const auto waveform = plan(element.waveformIndex, model->number(element, element.waveformIndex));
        if (name == "waveform" && waveform != std::floor(waveform))
            return std::format("{}.waveform is 0 (sine), 1 (square), 2 (triangle) or 3 (arbitrary), not {}", id, value);
        if (name != "waveform" && name != "frequency" && name != "duty" && name != "period")
            continue;
        const auto& run = model->runs[static_cast<std::size_t>(element.run)];
        return model->spacing(id, static_cast<int>(waveform), plan(element.frequencyIndex, model->number(element, element.frequencyIndex)),
                              plan(element.dutyIndex, model->number(element, element.dutyIndex)), plan(element.periodIndex, model->number(element, element.periodIndex)),
                              run.samples.size());
    }
    return std::nullopt;
}

std::optional<std::string> Circuit::program(std::string_view id, std::span<const double> samples, double period) {
    const auto component = std::ranges::find(model->components, id, &Model::Component::id);
    if (component == model->components.end())
        return std::format("The circuit has no component {}", id);
    const auto found = std::ranges::find_if(model->elements, [&](const Model::Element& element) {
        return element.generator && &model->components[element.component] == &*component;
    });
    if (found == model->elements.end())
        return std::format("Component {} is not a signal generator", id);
    if (samples.size() < 2 || samples.size() > maxSamples)
        return std::format("An arbitrary wave has 2 to {} samples, not {}", maxSamples, samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i)
        if (!std::isfinite(samples[i]) || std::abs(samples[i]) > generatorVolts)
            return std::format("Sample {} is {} V: the output stays within +-{} V", i, samples[i], generatorVolts);
    if (!std::isfinite(period) || period < minimumPeriod || period > maximumPeriod)
        return std::format("The period of an arbitrary wave is {} to {} s, not {} s", minimumPeriod, maximumPeriod, period);
    if (auto problem = model->spacing(id, 3, 0, 0, period, samples.size()))
        return problem;
    const auto index = static_cast<std::size_t>(found - model->elements.begin());
    reach();
    model->accumulate();
    model->runs[static_cast<std::size_t>(found->run)].samples.assign(samples.begin(), samples.end());
    component->state[static_cast<std::size_t>(found->periodIndex)].value   = period;
    component->state[static_cast<std::size_t>(found->countIndex)].value    = static_cast<double>(samples.size());
    component->state[static_cast<std::size_t>(found->waveformIndex)].value = 3;
    model->topologyDirty = true;
    reprogram(index);
    update();
    return std::nullopt;
}

std::vector<double> Circuit::programmed(std::string_view id) const {
    for (const auto& element : model->elements)
        if (element.generator && model->components[element.component].id == id)
            return model->runs[static_cast<std::size_t>(element.run)].samples;
    return {};
}

std::optional<Json> Circuit::limits(std::string_view id) const {
    const auto component = std::ranges::find(model->components, id, &Model::Component::id);
    if (component == model->components.end())
        return std::nullopt;
    const auto found = std::ranges::find_if(model->elements, [&](const Model::Element& element) {
        return element.generator && &model->components[element.component] == &*component;
    });
    if (found == model->elements.end())
        return std::nullopt;
    const auto range = [&](int index) {
        const auto& entry = component->state[static_cast<std::size_t>(index)];
        return Json{{"min", *entry.minimum}, {"max", *entry.maximum}};
    };
    Json result = {
        {"voltage", {{"min", -generatorVolts}, {"max", generatorVolts}, {"unit", "V"}}},
        {"amplitude", range(found->amplitudeIndex)},
        {"offset", range(found->offsetIndex)},
        {"frequency", range(found->frequencyIndex)},
        {"duty", range(found->dutyIndex)},
        {"period", range(found->periodIndex)},
        {"samples", {{"min", 2}, {"max", maxSamples}, {"unit", "V"}}},
        {"currentLimit", model->number(*found, found->limitIndex)},
        {"stepsPerPeriod", {{"sine", generatorSteps}, {"triangle", generatorSteps}, {"square", 2}}},
        {"minimumStepCycles", minimumStepCycles},
    };
    if (model->mcu) {
        const auto clock = static_cast<double>(model->mcu->clockHz());
        result["clockHz"]        = model->mcu->clockHz();
        result["timeResolution"] = {{"cycles", 1}, {"seconds", 1.0 / clock}};
        const auto duty          = std::min(model->number(*found, found->dutyIndex), 100.0 - model->number(*found, found->dutyIndex)) / 100.0;
        result["maxFrequency"]   = {{"sine", std::min(maximumFrequency, clock / (static_cast<double>(generatorSteps) * minimumStepCycles))},
                                    {"triangle", std::min(maximumFrequency, clock / (static_cast<double>(generatorSteps) * minimumStepCycles))},
                                    {"square", std::min(maximumFrequency, clock * duty / minimumStepCycles)}};
    }
    return result;
}

bool Circuit::force(std::string_view pin, std::optional<double> volts) {
    auto* entry = model->chipPin(pin);
    if (!entry)
        return false;
    if (entry->force != volts) {
        reach();
        entry->force = volts;
        model->remembered.clear();
        update();
    }
    return true;
}

bool Circuit::drive(std::string_view pin, double volts) {
    auto* entry = model->chipPin(pin);
    if (!entry)
        return false;
    model->remembered.clear();
    update();  // Solves, so that the sources of every net are known.
    const auto target = model->net(entry->node);
    for (const auto& element : model->elements) {
        if (element.kind != Model::Kind::Potentiometer || model->net(element.nodes[1]) != target || model->fixed.empty())
            continue;
        const auto low  = model->fixed[model->net(element.nodes[0])];
        const auto high = model->fixed[model->net(element.nodes[2])];
        if (!low || !high || std::abs(*high - *low) < shortTolerance || model->fixed[target])
            continue;
        auto& position = model->components[element.component].state[static_cast<std::size_t>(element.stateIndex)];
        model->accumulate();
        position.value = std::clamp((volts - *low) / (*high - *low), 0.0, 1.0);
        entry->force.reset();
        model->remembered.clear();
        update();
        return true;
    }
    return force(pin, volts);
}

std::optional<double> Circuit::forced(std::string_view pin) const {
    const auto* entry = model->chipPin(pin);
    return entry ? entry->force : std::nullopt;
}

int Circuit::solverIterations() const noexcept {
    return model->iterations;
}

double Circuit::pinCurrent(std::string_view pin) const {
    for (std::size_t k = 0; k < model->chip.size() && k < model->pinOut.size(); ++k)
        if (model->chip[k].pin && (model->chip[k].name == pin || model->chip[k].label == pin))
            return -model->pinOut[k];
    return 0.0;
}

std::vector<Circuit::PortCurrent> Circuit::portCurrents() const {
    std::map<char, PortCurrent>     ports;
    std::map<unsigned, PortCurrent> banks;
    for (std::size_t k = 0; k < model->chip.size() && k < model->pinOut.size(); ++k) {
        const auto& entry = model->chip[k];
        const auto& name  = entry.name;  // "PB5": the port, then the bit.
        if (!entry.pin || (!entry.bank && (name.size() < 3 || name.front() != 'P')))
            continue;
        auto& sum = entry.bank ? banks[*entry.bank] : ports[name[1]];
        sum.bank  = entry.bank.has_value();
        sum.port  = entry.bank ? std::to_string(*entry.bank) : std::string(1, name[1]);
        const auto amperes = -model->pinOut[k];
        (amperes > 0 ? sum.sourced : sum.sunk) += std::abs(amperes);
    }
    std::vector<PortCurrent> result;
    for (auto& [letter, sum] : ports)
        result.push_back(std::move(sum));
    for (auto& [number, sum] : banks)
        result.push_back(std::move(sum));
    return result;
}

double Circuit::pinSupply(const Pin& pin) const noexcept {
    for (const auto& entry : model->chip)
        if (entry.pin == &pin)
            return entry.feed(supply);
    return supply;
}

std::optional<double> Circuit::voltageAt(std::string_view hole) const {
    if (hole.starts_with('@')) {  // A point of a standalone board
        const auto nodeIndex = model->pointNode(std::string{hole.substr(1)});
        return nodeIndex < 0 ? std::nullopt : std::optional{model->voltage[model->net(nodeIndex)]};
    }
    const auto parsed = parseHole(hole);
    if (!parsed || (!parsed->isRail() && parsed->column > model->columns))
        return std::nullopt;
    return model->voltage[model->net(model->node(*parsed))];
}

std::optional<std::string> Circuit::pinHole(std::string_view nameOrLabel) const {
    for (const auto& entry : model->chip) {
        if (entry.name != nameOrLabel && (entry.label.empty() || entry.label != nameOrLabel))
            continue;
        if (!model->chipBoard.empty())  // On a standalone board: its point, when it has one
            for (const auto& [name, nodeIndex] : model->points)
                if (nodeIndex == entry.node)
                    return "@" + name;
        const auto columns = static_cast<int>(model->columns);
        if (entry.node >= 2 * columns)
            return std::nullopt;
        return entry.node < columns ? std::format("j{}", entry.node + 1) : std::format("a{}", entry.node - columns + 1);
    }
    return std::nullopt;
}

diagnostics::Facts Circuit::facts() const {
    using namespace diagnostics;
    const auto& m = *model;
    Facts      facts;
    facts.description = source;
    facts.columns     = m.columns;
    facts.shorts      = shortCircuits;
    facts.unconverged = m.unconverged;
    // The nets as the strips and the wires make them: a closed switch does not join its sides here, a diagnostic is about
    // the circuit as it is built, not as a button press changes it.
    Sets sets{m.nodeCount()};
    for (const auto& [from, to] : m.wires)
        sets.unite(from, to);
    for (const auto& [from, to] : m.links)
        sets.unite(from, to);
    for (const auto& element : m.elements)
        if (element.kind == Model::Kind::Wire)
            sets.unite(element.nodes[0], element.nodes[1]);
    std::vector<int> index(m.nodeCount(), -1);
    std::vector<int> netOfNode(m.nodeCount());
    int              count = 0;
    for (std::size_t i = 0; i < m.nodeCount(); ++i) {
        auto& slot = index[static_cast<std::size_t>(sets.find(static_cast<int>(i)))];
        if (slot < 0)
            slot = count++;
        netOfNode[i] = slot;
    }
    facts.nets.assign(static_cast<std::size_t>(count), {});
    facts.stripUsed.assign(2 * static_cast<std::size_t>(m.columns), 0);
    const auto netAt = [&](int node) -> Net& { return facts.nets[static_cast<std::size_t>(netOfNode[static_cast<std::size_t>(node)])]; };
    for (int node = 2 * static_cast<int>(m.columns); node < 2 * static_cast<int>(m.columns) + m.railNodes(); ++node) {
        auto& net  = netAt(node);
        net.rail   = true;
        (m.isSupplyRail(node) ? net.supply : net.ground) = true;
    }
    const auto arrive = [&](int node, const std::string& hole) {
        auto& net = netAt(node);
        ++net.connections;
        if (node < 2 * static_cast<int>(m.columns)) {
            facts.stripUsed[static_cast<std::size_t>(node)] = 1;
            if (net.holes.empty())
                net.holes.push_back(hole);
        }
    };
    // The parts.
    for (std::size_t i = 0; i < m.components.size() && i < source.at("components").size(); ++i) {  // Not the parts soldered on a board
        const auto& component = m.components[i];
        const auto& placed    = source.at("components")[i];
        Part        part;
        part.id   = component.id;
        part.type = component.type;
        part.pin  = component.pin;
        if (const auto current = state(component.id, "current"))
            part.current = *current;
        part.nominalCurrent = component.properties.value("nominalCurrent", 0.0);
        if (component.type == "capacitor") {
            part.voltage      = state(component.id, "voltage").value_or(0.0);
            part.polarized    = component.properties.value("polarized", false);
            part.ratedVoltage = component.properties.value("ratedVoltage", 0.0);
        }
        if (const auto view = placed.find("view"); view != placed.end() && view->is_object() && view->contains("ignored") && view->at("ignored").is_array())
            for (const auto& rule : view->at("ignored"))
                if (rule.is_string())
                    part.ignored.push_back(rule.get<std::string>());
        const auto read = [&](const char* name) { return state(component.id, name).value_or(0.0); };
        if (component.type == "resistor" && component.terminals.size() == 2) {
            const auto a = voltageAt(placed.at("at").value("a", std::string{}));
            const auto b = voltageAt(placed.at("at").value("b", std::string{}));
            const auto ohms = component.properties.value("resistance", 0.0);
            if (a && b && ohms > 0) {
                part.power      = (*a - *b) * (*a - *b) / ohms;
                part.ratedPower = resistorRatingWatts;
            }
        } else if (component.type == "diode") {
            part.power      = std::abs(read("voltage") * read("current"));
            part.ratedPower = packageRatingWatts;
        } else if (component.type == "bjt" || component.type == "mosfet" || component.type.starts_with("transistor-") || component.type == "mosfet-n") {
            part.power      = read("power");
            part.ratedPower = packageRatingWatts;
        }
        if (component.type == "shift-register-74hc595") {  // TI SCLS041J 6.1: +-35 mA per output, +-70 mA through VCC or GND
            for (int output = 0; output < 9; ++output) {
                const auto name = output < 8 ? std::format("q{}", output) : std::string{"qhs"};
                const auto amps = state(component.id, name + ".outputCurrent").value_or(0.0);
                const auto pin  = output < 8 ? std::format("Q{}", static_cast<char>('A' + output)) : std::string{"QH'"};
                part.outputs.emplace_back(pin, amps);
            }
            part.outputLimit = 0.035;
            part.supplyLimit = 0.070;
        }
        const auto* type = Library::builtin().find(component.type);
        for (std::size_t t = 0; type && t < component.terminals.size() && t < type->at("terminals").size(); ++t) {
            const auto name = type->at("terminals")[t].at("name").get<std::string>();
            const auto at   = placed.at("at").value(name, std::string{});
            part.terminals.push_back({name, at, netOfNode[static_cast<std::size_t>(component.terminals[t])]});
            arrive(component.terminals[t], at);
        }
        facts.parts.push_back(std::move(part));
    }
    // The wires.
    for (std::size_t i = 0; i < m.wires.size() && i < source.at("wires").size(); ++i) {
        const auto& wire = source.at("wires")[i];
        arrive(m.wires[i].first, wire.at("from").get<std::string>());
        arrive(m.wires[i].second, wire.at("to").get<std::string>());
        facts.wires.push_back({wire.value("id", std::string{}), wire.at("from").get<std::string>(), wire.at("to").get<std::string>(),
                               netOfNode[static_cast<std::size_t>(m.wires[i].first)]});
    }
    // The legs of the chip.
    for (const auto& entry : m.chip) {
        ++netAt(entry.node).connections;
        if (entry.node < 2 * static_cast<int>(m.columns))
            facts.stripUsed[static_cast<std::size_t>(entry.node)] = 1;
        if (!entry.pin)
            continue;
        const auto label = entry.label.empty() ? entry.name : entry.label;
        netAt(entry.node).pins.push_back(label);
        const auto k = static_cast<std::size_t>(&entry - m.chip.data());
        facts.pins.push_back({label, netOfNode[static_cast<std::size_t>(entry.node)], entry.pin->isOutput(), entry.pin->hasPullUp(),
                              k < m.pinOut.size() ? std::abs(m.pinOut[k]) : 0.0, !entry.pin->ignoredByFirmware()});
    }
    // Which nets a source reaches, through what conducts always (not through an open switch, nor a capacitor).
    for (auto& net : facts.nets)
        net.driven = net.rail;
    for (const auto& entry : m.chip)
        if (entry.pin && (entry.pin->isOutput() || entry.force))
            netAt(entry.node).driven = true;
    for (const auto& element : m.elements)
        if (element.kind == Model::Kind::Supply)
            for (const auto node : element.nodes)
                if (node >= 0)
                    netAt(node).driven = true;
    for (bool grown = true; grown;) {
        grown = false;
        for (const auto& element : m.elements) {
            const bool passes = element.kind == Model::Kind::Resistor || element.kind == Model::Kind::Led || element.kind == Model::Kind::Diode || element.kind == Model::Kind::Potentiometer
                                || element.kind == Model::Kind::Load || element.kind == Model::Kind::Inductor
                                || (element.kind == Model::Kind::Switch && ((m.components[element.component].state[static_cast<std::size_t>(element.stateIndex)].value != 0.0) != element.invert));
            // The channel of a transistor joins its two ends (nodes 0 and 2); its base or gate joins nothing.
            const bool channel = element.kind == Model::Kind::Bjt || element.kind == Model::Kind::Mosfet;
            if (!passes && !channel)
                continue;
            const std::array<int, 2> ends{element.nodes[0], element.nodes[2]};
            const std::span<const int> span = channel ? std::span<const int>{ends} : std::span<const int>{element.nodes};
            bool any = false;
            for (const auto node : span)
                any = any || (node >= 0 && netAt(node).driven);
            if (!any)
                continue;
            for (const auto node : span)
                if (node >= 0 && !netAt(node).driven) {
                    netAt(node).driven = true;
                    grown              = true;
                }
        }
    }
    // What feeds each net, through the resistors on the way.
    for (auto& net : facts.nets) {
        net.pinsVia   = net.pins;
        net.supplyVia = net.supply;
        net.groundVia = net.ground;
        // The ground is never a source, whatever pin is plugged on it.
        net.sourceHops = !net.ground && (net.supply || !net.pins.empty()) ? 0 : diagnostics::Net::unreachable;
        net.groundHops = net.ground ? 0 : diagnostics::Net::unreachable;
    }
    for (bool grown = true; grown;) {
        grown = false;
        for (const auto& element : m.elements) {
            if (element.kind != Model::Kind::Resistor && element.kind != Model::Kind::Load && element.kind != Model::Kind::Potentiometer)
                continue;
            const auto last = element.kind == Model::Kind::Potentiometer ? 2 : 1;
            auto&      first = netAt(element.nodes[0]);
            auto&      other = netAt(element.nodes[last]);
            if (&first == &other)
                continue;
            for (const auto& pair : std::array<std::pair<diagnostics::Net*, diagnostics::Net*>, 2>{{{&first, &other}, {&other, &first}}}) {
                auto& to = *pair.second;
                for (const auto& pin : pair.first->pinsVia)
                    if (std::ranges::find(to.pinsVia, pin) == to.pinsVia.end()) {
                        to.pinsVia.push_back(pin);
                        grown = true;
                    }
                if (pair.first->supplyVia && !to.supplyVia) { to.supplyVia = true; grown = true; }
                if (pair.first->groundVia && !to.groundVia) { to.groundVia = true; grown = true; }
                // A path stops at a net that holds its potential: no source is reached through the ground, and the ground
                // is not reached through a source.
                const auto& from      = *pair.first;
                const bool  isSource  = !from.ground && (from.supply || !from.pins.empty());
                if (!from.ground && from.sourceHops + 1 < to.sourceHops) { to.sourceHops = from.sourceHops + 1; grown = true; }
                if (!isSource && from.groundHops + 1 < to.groundHops) { to.groundHops = from.groundHops + 1; grown = true; }
            }
        }
    }
    return facts;
}

Json Circuit::view() const {
    Json result = {
        {"name", source.at("name")},
        {"description", source.value("description", std::string{})},
        {"chip", source.at("chip")},
        {"wires", source.at("wires")},
        {"components", Json::array()},
        {"types", Json::object()}
    };
    if (source.contains("board"))
        result["board"] = source.at("board");
    for (std::size_t i = 0; i < model->components.size() && i < source.at("components").size(); ++i) {  // The parts soldered on a board are in chipBoard
        const auto& component = model->components[i];
        const auto& placed    = source.at("components")[i];
        Json        states    = Json::object();
        for (const auto& entry : component.state) {
            states[entry.name] = {{"boolean", entry.boolean}, {"interactive", entry.interactive}};
            if (!entry.choices.empty())
                states[entry.name]["choices"] = entry.choices;
        }
        const auto described = limits(component.id);
        result["components"].push_back({
            {"id", component.id},
            {"type", component.type},
            {"at", placed.at("at")},
            {"properties", component.properties},
            {"view", placed.value("view", Json::object())},
            {"pin", component.pin},
            {"state", std::move(states)}
        });
        if (described)
            result["components"].back()["limits"] = *described;
        if (placed.contains("rotation"))
            result["components"].back()["rotation"] = placed.at("rotation");
    }
    result["types"] = model->types;
    if (!model->chipBoard.empty())
        if (const auto* board = BoardLibrary::builtin().find(model->chipBoard)) {  // What the view draws under the chip (#129)
            result["chipBoard"] = {{"id", board->at("id")}, {"name", board->at("name")}, {"mount", board->at("mount")}, {"size", board->at("size")},
                                   {"points", board->at("points")}};
            if (board->contains("components"))  // The parts soldered on it, which the drawing shows (the quartz)
                result["chipBoard"]["components"] = board->at("components");
            if (board->at("mount") == "standalone") {
                const auto [x, y] = boardPosition(source);
                result["chipBoard"]["at"] = {x, y};
            }
        }
    if (!model->warnings.empty())
        result["warnings"] = model->warnings;
    return result;
}

Json Circuit::frame() {
    model->accumulate();
    const auto span   = static_cast<double>(model->lastAt - model->frameStart);
    Json       result = Json::object();
    for (auto& component : model->components) {
        Json states = Json::object();
        for (auto& entry : component.state) {
            if (entry.boolean) {
                states[entry.name] = entry.value != 0.0;
                continue;
            }
            const auto value   = entry.averaged && span > 0 ? entry.integral / span : entry.value;
            states[entry.name] = std::round(value * 10000.0) / 10000.0;
            entry.integral     = 0;
        }
        if (!states.empty())
            result[component.id] = std::move(states);
    }
    model->frameStart = model->lastAt;
    return result;
}

}  // namespace siliconforge::circuit
