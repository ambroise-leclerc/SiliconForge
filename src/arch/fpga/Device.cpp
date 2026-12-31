#include "EmbeddedFpga.hpp"
#include "common/JsonErrors.hpp"
#include <siliconforge/arch/fpga/Device.hpp>

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <stdexcept>

namespace siliconforge::fpga {
namespace {
using detail::fail;
using detail::Json;

bool equalsIgnoringCase(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); });
}

/// The half period of a clock of `hz`, in cycles of the time base; nothing when it is not a whole number of them.
std::optional<Cycles> halfPeriod(u64 timeBase, u64 hz) {
    // A clock faster than half the time base has no half period of a whole cycle; checked first, so that twice the
    // frequency cannot overflow.
    if (hz == 0 || hz > timeBase / 2 || timeBase % (2 * hz) != 0)
        return std::nullopt;
    return timeBase / (2 * hz);
}
}  // namespace

std::expected<void, DescriptionError> validate(const Json& d) {
    try {
        static const nlohmann::json_schema::json_validator validator{Json::parse(embedded::schema)};
        detail::SchemaErrors                               errors;
        validator.validate(d, errors);
        if (errors.first)
            return std::unexpected(*errors.first);
        if (d.contains("inputThresholds") && d.at("inputThresholds").at("low").get<double>() > d.at("inputThresholds").at("high").get<double>())
            fail("/inputThresholds/low", "VIL cannot be above VIH");
        const auto&           pins = d.at("package").at("pins");
        std::set<unsigned>    numbers;
        std::set<std::string> ports;
        for (std::size_t index = 0; index < pins.size(); ++index) {
            const auto at = "/package/pins/" + std::to_string(index);
            if (!numbers.insert(pins[index].at("n").get<unsigned>()).second)
                fail(at + "/n", "Duplicate physical pin number");
            if (const auto& port = pins[index].at("port"); port.is_string()) {
                const auto name = port.get<std::string>();
                // A constraint names a pin by its number or by its name: a name that reads as a number would be both.
                if (std::ranges::all_of(name, [](unsigned char c) { return std::isdigit(c) != 0; }))
                    fail(at + "/port", "The name of a pin is not a number");
                if (!ports.insert(name).second)
                    fail(at + "/port", "Duplicate pin name");
            }
        }
        if (*numbers.rbegin() != pins.size())
            fail("/package/pins", "Package pins must be consecutively numbered from 1");
        const auto timeBase = d.at("clockHz").get<u64>();
        if (d.contains("oscillators"))
            for (std::size_t index = 0; index < d.at("oscillators").size(); ++index) {
                const auto& oscillator = d.at("oscillators")[index];
                const auto  at         = "/oscillators/" + std::to_string(index);
                const auto  pin        = oscillator.at("pin").get<std::string>();
                const auto  known      = std::ranges::any_of(pins, [&](const Json& described) {
                    return described.at("port").is_string() && (described.at("port") == pin || std::to_string(described.at("n").get<unsigned>()) == pin);
                });
                if (!known)
                    fail(at + "/pin", "Not a user I/O of the package: " + pin);
                if (!halfPeriod(timeBase, oscillator.at("hz").get<u64>()))
                    fail(at + "/hz", "The half period of an oscillator is a whole number of cycles of clockHz");
            }
        return {};
    } catch (const DescriptionError& error) {
        return std::unexpected(error);
    } catch (const std::exception& error) {
        return std::unexpected(DescriptionError{"", error.what()});
    }
}

std::vector<std::string_view> builtinNames() {
    std::vector<std::string_view> names;
    for (const auto& [name, text] : embedded::descriptions)
        names.push_back(name);
    return names;
}

Json builtinDescription(std::string_view name) {
    for (const auto& [known, text] : embedded::descriptions)
        if (equalsIgnoringCase(known, name))
            return Json::parse(text);
    throw std::invalid_argument("Unknown built-in FPGA");
}

std::unique_ptr<Device> create(std::string_view name) {
    for (const auto& [known, text] : embedded::descriptions)
        if (equalsIgnoringCase(known, name))
            return std::make_unique<Device>(Json::parse(text));
    return nullptr;
}

const Netlist* primitives(std::string_view family) {
    // Read once: the netlists are embedded, and a design of each chip of the vendor reads the same one.
    static const std::map<std::string, Netlist, std::less<>> libraries = [] {
        std::map<std::string, Netlist, std::less<>> read;
        for (const auto& [vendor, text] : embedded::primitives) {
            auto netlist = Netlist::parse(text);
            if (!netlist)
                throw std::logic_error("Invalid built-in primitives of " + std::string{vendor} + " at " + netlist.error().path + ": " + netlist.error().message);
            read.emplace(std::string{vendor}, std::move(*netlist));
        }
        return read;
    }();
    const auto found = libraries.find(family.substr(0, family.find('.')));
    return found == libraries.end() ? nullptr : &found->second;
}

std::expected<Design, DescriptionError> Device::build(std::string_view netlist) const {
    std::vector<std::string> clockPrimitives;
    for (const auto& name : {clockingOfChip.oscillator, clockingOfChip.pll})
        if (!name.empty())
            clockPrimitives.push_back(name);
    return Design::parse(netlist, {}, primitives(familyName), clockPrimitives);
}

Device::Device(Json d)
    : deviceName(d.at("name")), familyName(d.value("family", std::string{})), timeBase(d.at("clockHz").get<u64>()), supply(d.at("supplyVoltage").get<double>()) {
    auto view       = d.at("package");
    view["package"] = view.value("name", std::string{});
    view["name"]    = deviceName;
    if (d.contains("electrical"))
        view["electrical"] = d.at("electrical");
    view["supplyVoltage"] = supply;
    chip = view.dump();
    if (d.contains("clocking")) {
        const auto& clocking = d.at("clocking");
        const auto  range    = [](const Json& bounds) { return std::pair{bounds.at(0).get<u64>(), bounds.at(1).get<u64>()}; };
        if (clocking.contains("oscillator")) {
            clockingOfChip.oscillator   = clocking.at("oscillator").at("primitive");
            clockingOfChip.oscillatorHz = clocking.at("oscillator").at("hz");
        }
        if (clocking.contains("pll")) {
            const auto& pll           = clocking.at("pll");
            clockingOfChip.pll        = pll.at("primitive");
            clockingOfChip.detectorHz = range(pll.at("detectorHz"));
            clockingOfChip.vcoHz      = range(pll.at("vcoHz"));
            clockingOfChip.outputHz   = range(pll.at("outputHz"));
        }
    }
    const auto& pins = d.at("package").at("pins");
    pinList.reserve(pins.size());  // The circuit and the observers below keep their addresses
    for (const auto& described : pins)
        if (described.at("port").is_string()) {
            pinList.emplace_back(described.at("port").get<std::string>(), described.value("label", std::string{}), &clock);
            pinNumbers.push_back(described.at("n").get<unsigned>());
        }
    if (d.contains("inputThresholds"))
        for (auto& pin : pinList)
            pin.setThresholds(d.at("inputThresholds").at("low").get<double>(), d.at("inputThresholds").at("high").get<double>());
    bindings.resize(pinList.size());
    for (std::size_t index = 0; index < pinList.size(); ++index)
        pinList[index].subscribe([this, index](const Pin&, Cycles) { onPin(index); });
    // The `oscillators` of the description are those of the reference board of the chip: a board, or a circuit, that
    // has them says so (setOscillator). A bare chip has no clock.
}

Device::~Device() = default;

std::optional<std::size_t> Device::findPin(std::string_view numberOrName) const noexcept {
    for (std::size_t index = 0; index < pinList.size(); ++index)
        if (pinList[index].name() == numberOrName || std::to_string(pinNumbers[index]) == numberOrName)
            return index;
    return std::nullopt;
}

std::expected<void, DescriptionError> Device::checkOscillator(std::string_view pin, u64 hz) const {
    if (!findPin(pin))
        return std::unexpected(DescriptionError{"", "Not a user I/O of the package: " + std::string{pin}});
    if (hz != 0 && !halfPeriod(timeBase, hz))
        return std::unexpected(
            DescriptionError{"", "The half period of a " + std::to_string(hz) + " Hz clock is not a whole number of cycles of the " + std::to_string(timeBase) + " Hz time base"});
    return {};
}

std::expected<void, DescriptionError> Device::setOscillator(std::string_view pin, u64 hz) {
    // Checked before anything changes: a clock that does not fit leaves the one the pin had.
    if (auto fits = checkOscillator(pin, hz); !fits)
        return fits;
    const auto index = findPin(pin);
    const auto half  = hz == 0 ? std::optional<Cycles>{0} : halfPeriod(timeBase, hz);
    // The clock the pin already has goes on as it is: asking for it again does not start its phase again.
    if (hz != 0 && std::ranges::any_of(oscillators, [&](const Oscillator& oscillator) { return oscillator.pin == *index && oscillator.half == *half; }))
        return {};
    std::erase_if(oscillators, [&](const Oscillator& oscillator) { return oscillator.pin == *index; });
    if (hz != 0)
        oscillators.push_back({*index, *half, clock + *half, false, {}});
    resolve();
    // A PLL this clock feeds has another one, or none.
    if (const auto& fed = bindings[*index]; loaded && fed && !internal.empty()) {
        tick = internal.change(*loaded, clockingOfChip, timeBase, [this](std::size_t port, u32 bit) { return pinClock(port, bit); }, fed->port, fed->bit, tick);
        internal.resolve(*loaded, trace != nullptr);
        pending = true;
    }
    // The design sees the level the oscillator starts with; without one, the level of the pin again.
    if (const auto& bound = bindings[*index]; loaded && bound && (!bound->output || bound->bidirectional)) {
        loaded->drive(bound->port, bound->bit, hz != 0 ? false : pinList[*index].level());
        pending = true;
    }
    return {};
}

std::expected<void, DescriptionError> Device::configure(Design design, const Constraints& constraints) {
    std::vector<std::optional<Binding>> next(pinList.size());
    std::set<std::pair<std::size_t, u32>> placed;
    for (const auto& constraint : constraints.pins) {
        const auto at   = "/" + std::to_string(constraint.line);
        const auto port = design.findPort(constraint.port);
        if (!port)
            return std::unexpected(DescriptionError{at, "The design has no port " + constraint.port});
        const auto& declared = design.ports()[*port];
        if (!constraint.indexed && declared.width != 1)
            return std::unexpected(DescriptionError{at, "The port " + constraint.port + " is " + std::to_string(declared.width) + " bits wide: each bit has its constraint"});
        const auto bit = constraint.indexed ? design.position(*port, constraint.bit) : std::optional<u32>{0};
        if (!bit)
            return std::unexpected(DescriptionError{at, "The port " + constraint.port + " has no bit " + std::to_string(constraint.bit)});
        const auto pin = findPin(constraint.pin);
        if (!pin)
            return std::unexpected(DescriptionError{at, "Not a user I/O of the package: " + constraint.pin});
        if (next[*pin])
            return std::unexpected(DescriptionError{at, "Two bits are placed on the pin " + constraint.pin});
        if (!placed.emplace(*port, *bit).second)
            return std::unexpected(DescriptionError{at, "This bit is placed twice: " + constraint.port});
        // The design drives the bit of an output, and the bit of a bidirectional port that a tristate buffer drives or
        // releases; it then reads that one too. A bidirectional port without a buffer is an input.
        const bool drives = declared.direction == Direction::Output || (declared.direction == Direction::Inout && design.releasable(*port, *bit));
        next[*pin]        = Binding{*port, *bit, drives, constraint.pull == Constraint::Pull::Up, false, {}, drives && declared.direction == Direction::Inout, true};
    }
    internal.clear();  // Those of the design that is gone
    loaded   = std::move(design);
    bindings = std::move(next);
    trace    = nullptr;  // It followed the signals of the design that is gone
    outputPins.clear();
    for (std::size_t pin = 0; pin < bindings.size(); ++pin)
        if (const auto& bound = bindings[pin]; bound && bound->output) {
            loaded->watch(bound->port, bound->bit);  // Only what a pin shows
            outputPins.push_back(pin);
        }
    resolve();
    makeClocks();
    reset();
    return {};
}

/// The clock of the pin a bit of a port is placed on, when an oscillator feeds it.
std::optional<Clocks::PinClock> Device::pinClock(std::size_t port, u32 bit) const {
    for (const auto& oscillator : oscillators)
        if (const auto& bound = bindings[oscillator.pin]; bound && bound->port == port && bound->bit == bit)
            return Clocks::PinClock{oscillator.half, (oscillator.level ? oscillator.next + oscillator.half : oscillator.next) - origin};
    return std::nullopt;
}

/// Finds the clocks the design makes, stopped: they start once the design has settled, by what it gives them.
void Device::makeClocks() {
    if (!loaded || loaded->generators().empty())
        return internal.clear();
    for (const auto& generator : loaded->generators())
        for (const auto& output : generator.outputs)
            pending = loaded->drive(output.input, false) || pending;
    internal.build(*loaded, clockingOfChip, timeBase, [this](std::size_t port, u32 bit) { return pinClock(port, bit); });
    internal.resolve(*loaded, trace != nullptr);
    origin  = clock;
    tick    = 0;
    pending = true;
}

/// What the trace follows, at this instant.
void Device::sample() {
    trace->sample(*loaded, clock, internal.empty() ? 0.0 : static_cast<double>(tick - (clock - origin) * internal.unit()) / static_cast<double>(internal.unit()));
}

/// Finds once what is driven at each edge: the bit of the design behind each input pin and each oscillator.
void Device::resolve() {
    for (auto& bound : bindings)
        if (bound) {
            bound->input = loaded && (!bound->output || bound->bidirectional) ? loaded->input(bound->port, bound->bit) : Design::Input{};
            // A trace shows every edge of what it follows: none is skipped while it records.
            if (trace)
                bound->input.quietRise = bound->input.quietFall = false;
        }
    for (auto& oscillator : oscillators) {
        const auto& bound = bindings[oscillator.pin];
        oscillator.input  = bound ? bound->input : Design::Input{};
    }
    if (loaded && !internal.empty())
        internal.resolve(*loaded, trace != nullptr);
}

void Device::clearOscillators() {
    keepOscillators({});
}

void Device::keepOscillators(std::span<const std::string> pins) {
    std::vector<std::size_t> kept;
    for (const auto& pin : pins)
        if (const auto index = findPin(pin))
            kept.push_back(*index);
    // Removed one by one through setOscillator(), which gives each pin back to the circuit.
    for (bool removed = true; removed;) {
        removed = false;
        for (const auto& oscillator : oscillators)
            if (std::ranges::find(kept, oscillator.pin) == kept.end()) {
                (void)setOscillator(pinList[oscillator.pin].name(), 0);
                removed = true;
                break;  // The list changed
            }
    }
}

void Device::record(Trace* next) {
    trace = loaded ? next : nullptr;
    resolve();
    if (trace)
        sample();  // The values it starts from
}

std::vector<Device::Placed> Device::placed() const {
    std::vector<Placed> all;
    if (!loaded)
        return all;
    for (std::size_t pin = 0; pin < bindings.size(); ++pin)
        if (const auto& bound = bindings[pin])
            all.push_back({bound->port, bound->bit, pinNumbers[pin]});
    return all;
}

void Device::unconfigure() {
    loaded.reset();
    internal.clear();
    outputPins.clear();
    trace = nullptr;
    std::ranges::fill(bindings, std::nullopt);
    resolve();
    stable = true;
    for (auto& pin : pinList)
        pin.configure(false, false, false);
}

void Device::reset() {
    scheduler.clear();
    clock   = 0;
    tick    = 0;
    origin  = 0;
    internal.stop();
    stable  = true;
    pending = false;
    for (auto& oscillator : oscillators) {
        oscillator.level = false;
        oscillator.next  = oscillator.half;
    }
    if (trace)
        trace->clear();  // Time starts again from zero: so does what is recorded
    start();
}

/// Power-on of the design: its inputs take the levels of their pins, and its outputs are driven.
void Device::start() {
    if (!loaded)
        return;
    loaded->reset();
    for (std::size_t index = 0; index < pinList.size(); ++index) {
        auto& bound = bindings[index];
        if (!bound) {
            pinList[index].configure(false, false, false);
            continue;
        }
        // The bit of a bidirectional port starts released, as an input: the design reads its pin before it drives it.
        if (bound->output && !bound->bidirectional)
            continue;
        pinList[index].configure(false, false, bound->pullUp);
        loaded->drive(bound->port, bound->bit, pinList[index].level());
    }
    for (const auto& oscillator : oscillators)
        if (const auto& bound = bindings[oscillator.pin]; bound && (!bound->output || bound->bidirectional))
            loaded->drive(bound->port, bound->bit, oscillator.level);
    stable = loaded->settle();
    (void)loaded->takeChange();
    pending = false;
    if (!stable)
        return release();
    if (trace)
        sample();
    for (const auto index : outputPins)
        show(index, true);
    pending = pending || !internal.empty();  // The clocks the design makes start by what it gives them
    settle();  // What the outputs just driven bring back to the inputs
}

/// The design did not settle: its outputs mean nothing, and no pin is driven with one.
void Device::release() {
    for (const auto index : outputPins)
        pinList[index].configure(false, false, false);
}

/// Puts on a pin what the design gives the bit placed there: its level, or nothing when a tristate buffer releases it
/// (the pin is then an input again, with its pull-up when it has one). Only when that changed, unless `always`.
void Device::show(std::size_t index, bool always) {
    auto&      bound   = *bindings[index];
    const bool driving = loaded->drives(bound.port, bound.bit);
    const bool level   = driving && loaded->driven(bound.port, bound.bit);
    if (!always && driving == bound.driving && level == bound.level)
        return;
    bound.driving = driving;
    bound.level   = level;
    pinList[index].configure(driving, level, !driving && bound.pullUp);
}

void Device::onPin(std::size_t index) {
    const auto& bound = bindings[index];
    if (!loaded || !bound || (bound->output && !bound->bidirectional))
        return;
    // A pin an oscillator feeds follows the oscillator, whatever the circuit does to it.
    if (std::ranges::any_of(oscillators, [&](const Oscillator& oscillator) { return oscillator.pin == index; }))
        return;
    // Settled by run(): the circuit may be in the middle of its own update.
    pending = loaded->drive(bound->input, pinList[index].level()) || pending;
}

void Device::settle() {
    // An output that changes can come back to an input through the circuit, at the same instant: the design settles
    // again, until the pins are still. A loop through the circuit that never is counts as a design that does not settle.
    for (int round = 0; pending; ++round) {
        pending = false;
        if (!loaded || !stable)
            return;
        if (round == 64 || !loaded->settle()) {
            stable = false;
            return release();
        }
        if (trace)
            sample();
        if (!internal.empty())
            pending = internal.follow(*loaded, tick, [this](std::size_t port, u32 bit) { return pinClock(port, bit); });
        if (!loaded->takeChange())
            continue;
        for (const auto index : outputPins)
            show(index, false);  // May call onPin(), which sets `pending`
    }
}

RunResult Device::run(Cycles budget) {
    const auto start = clock;
    const auto end   = clock + budget;
    if (stop.exchange(false, std::memory_order_relaxed))
        return {StopReason::Requested, 0};
    if (pending)
        settle();  // What the circuit changed between two runs
    while (clock < end) {
        auto next = std::min(end, scheduler.nextEventAt());
        for (const auto& oscillator : oscillators)
            next = std::min(next, oscillator.next);
        if (!internal.empty()) {
            // A cycle is cut in up to 2^20 ticks: counted from an origin that follows, no instant is over 2^45.
            constexpr Cycles near = Cycles{1} << 24;
            next                  = std::min(next, clock + near);
            if (clock - origin >= near) {
                const auto by = (clock - origin) * internal.unit();
                internal.shift(by);
                tick -= by;
                origin = clock;
            }
            const auto due = (next - origin) * internal.unit();
            // An edge of a clock the design makes, inside a cycle: nothing else happens then.
            if (const auto edge = internal.next(); edge < due) {
                tick    = edge;
                clock   = std::max(clock, origin + edge / internal.unit());
                pending = internal.advance(*loaded, tick) || pending;
                if (pending)
                    settle();
                // Many of them may come before anything of the board does: a stop that is asked for does not wait.
                if (stop.load(std::memory_order_relaxed)) {
                    stop.store(false, std::memory_order_relaxed);
                    return {StopReason::Requested, clock - start};
                }
                continue;
            }
            // At the start of a cycle, together with what the board does then.
            tick = std::max(tick, due);
            if (internal.next() <= tick)
                pending = internal.advance(*loaded, tick) || pending;
        }
        clock = std::max(clock, next);
        if (scheduler.nextEventAt() <= clock)
            scheduler.runDueWithClock(clock);
        for (auto& oscillator : oscillators) {
            if (oscillator.next > clock)
                continue;
            oscillator.level = !oscillator.level;
            oscillator.next += oscillator.half;
            // An edge nothing follows, such as the falling one of a clock that clocks on its rising one, costs no more.
            if (oscillator.input)
                pending = loaded->drive(oscillator.input, oscillator.level) || pending;
        }
        if (pending)
            settle();
        if (stop.load(std::memory_order_relaxed)) {
            stop.store(false, std::memory_order_relaxed);
            return {StopReason::Requested, clock - start};
        }
    }
    return {StopReason::BudgetReached, clock - start};
}

}  // namespace siliconforge::fpga
