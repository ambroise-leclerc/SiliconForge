#include <siliconforge/arch/fpga/Clocks.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <numeric>

namespace siliconforge::fpga {
namespace {

/// How long a PLL takes to lock, in periods of the clock it is given. The data sheets give a maximum, not a duration:
/// this is only long enough for a design that does not wait for LOCK to be seen.
constexpr u64 lockPeriods = 64;
/// The most ticks a cycle is cut in. At 54 MHz, 64 bits then hold more than three days.
constexpr u64 mostTicks = u64{1} << 20;

/// A duration, in cycles of the chip.
struct Ratio {
    u64 over{0}, under{1};

    [[nodiscard]] Ratio times(u64 by, u64 dividedBy = 1) const {
        // Reduced crosswise first: the products stay small.
        const auto a = std::gcd(by, dividedBy);
        by /= a;
        dividedBy /= a;
        const auto b = std::gcd(over, dividedBy), c = std::gcd(by, under);
        return {over / b * (by / c), under / c * (dividedBy / b)};
    }
    [[nodiscard]] double hz(u64 timeBase) const { return over == 0 ? 0.0 : static_cast<double>(timeBase) * static_cast<double>(under) / static_cast<double>(over); }
};

std::string megahertz(double hz) {
    return std::format("{:.6g} MHz", hz / 1e6);
}

/// The parameters of a primitive, as Yosys writes them: numbers in bits, texts as they are. A text that reads as bits
/// ends with a space there.
struct Parameters {
    const Constants& all;

    [[nodiscard]] std::string text(std::string_view name, std::string_view otherwise) const {
        const auto found = all.find(name);
        if (found == all.end())
            return std::string{otherwise};
        auto value = found->second.isText ? found->second.text : found->second.bits;
        while (value.ends_with(' '))
            value.pop_back();
        return value;
    }
    [[nodiscard]] bool truth(std::string_view name) const {
        auto value = text(name, "false");
        std::ranges::transform(value, value.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        return value == "true";
    }
    /// A number, whether it is written as one or as a text ("27"); nothing when it is neither.
    [[nodiscard]] std::optional<u64> number(std::string_view name, u64 otherwise) const {
        const auto found = all.find(name);
        if (found == all.end())
            return otherwise;
        if (!found->second.isText)
            return found->second.number();
        const auto written = text(name, "");
        u64        value   = 0;
        const auto [end, error] = std::from_chars(written.data(), written.data() + written.size(), value);
        return error == std::errc{} && end == written.data() + written.size() ? std::optional{value} : std::nullopt;
    }
    /// Four bits, in a text ("0100") or as a number.
    [[nodiscard]] std::optional<u64> nibble(std::string_view name, u64 otherwise) const {
        if (!all.contains(name))
            return otherwise;
        const auto written = text(name, "");
        if (written.empty() || written.find_first_not_of("01") != std::string::npos)
            return std::nullopt;
        u64 value = 0;
        for (const char bit : written)
            value = value << 1 | (bit == '1' ? 1U : 0U);
        return value < 16 ? std::optional{value} : std::nullopt;
    }
};

/// An output before the length of a tick is known.
struct Shape {
    Ratio       period, rise, fall;
    bool        once{false};
};

}  // namespace

void Clocks::clear() {
    makers.clear();
    waves.clear();
    names.clear();
    types.clear();
    ticks  = 1;
    nextAt = never;
}

void Clocks::build(const Design& design, const Clocking& chip, u64 timeBase, const PinClocks& pins) {
    clear();
    const auto generators = design.generators();
    if (generators.empty())
        return;
    std::vector<Shape> shapes;  // Per wave
    constexpr auto     none = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> makerOf(generators.size(), none);
    std::vector<u8>          visiting(generators.size(), 0);
    std::vector<Ratio>       inputs;  // Per maker

    // A maker after the one that feeds it: the clock it is given is then known, and it follows it in one pass.
    const auto make = [&](const auto& self, std::size_t index) -> void {
        if (makerOf[index] != none)
            return;
        visiting[index]       = 1;
        const auto&      generator = generators[index];
        const Parameters given{generator.parameters};
        Maker            maker;
        maker.generator = index;
        maker.pll       = generator.type == chip.pll;
        Ratio input;
        std::vector<std::pair<std::size_t, Shape>> outputs;  // By the output of the generator
        const auto refuse = [&](std::string why) {
            if (maker.problem.empty())
                maker.problem = std::move(why);
        };
        const auto output = [&](std::string_view name) {
            const auto found = std::ranges::find(generator.outputs, name, &Design::Generator::Output::name);
            return found == generator.outputs.end() ? none : static_cast<std::size_t>(found - generator.outputs.begin());
        };
        const auto add = [&](std::string_view name, const Shape& shape) {
            if (const auto at = output(name); at != none)
                outputs.emplace_back(at, shape);
        };
        if (!maker.pll) {
            const auto divider = given.number("FREQ_DIV", 100);
            if (!divider || *divider < 2 || *divider > 128 || *divider % 2 != 0)
                refuse("FREQ_DIV is an even number from 2 to 128");
            const auto  period = Ratio{timeBase, 1}.times(divider.value_or(100), chip.oscillatorHz);
            const Shape shape{period, period.times(1, 2), period};
            add("OSCOUT", shape);
        } else {
            // What it is given: a pin that has a clock, or a clock made by another primitive.
            Shape fed;
            const auto* clkin = generator.given("CLKIN");
            const auto  fedBy = clkin && !clkin->bits.empty() ? clkin->bits.front() : Design::Net{};
            if (const auto place = design.portOf(fedBy)) {
                maker.origin = Origin{true, place->port, place->bit, 0};
                if (const auto clock = pins(place->port, place->bit))
                    fed.period = {2 * clock->half, 1};
                else
                    refuse(std::format("CLKIN is the port {}, whose pin no oscillator feeds", design.ports()[place->port].name));
            } else if (const auto from = design.generatorOf(fedBy)) {
                if (visiting[from->generator] != 0 && makerOf[from->generator] == none)
                    refuse("Its clock comes from itself");
                else {
                    self(self, from->generator);
                    const auto wave = std::ranges::find_if(waves, [&](const Wave& one) { return one.maker == makerOf[from->generator] && one.output == from->output; });
                    if (wave == waves.end() || shapes[static_cast<std::size_t>(wave - waves.begin())].once)
                        refuse("CLKIN is given no clock");
                    else {
                        const auto at = static_cast<std::size_t>(wave - waves.begin());
                        maker.origin  = Origin{false, 0, 0, at};
                        fed           = shapes[at];
                        if (!makers[wave->maker].problem.empty())
                            refuse("The clock it is given does not run");
                    }
                }
            } else
                refuse("CLKIN is given neither by a pin nor by another clock primitive: such a clock is not modelled");
            input = fed.period;
            for (const auto* dynamic : {"DYN_IDIV_SEL", "DYN_FBDIV_SEL", "DYN_ODIV_SEL"})
                if (given.truth(dynamic))
                    refuse(std::format("{}: dividers changed while it runs are not modelled", dynamic));
            if (given.text("CLKFB_SEL", "internal") == "external")
                refuse("CLKFB_SEL: an external feedback is not modelled");
            const auto idiv = given.number("IDIV_SEL", 0), fbdiv = given.number("FBDIV_SEL", 0), odiv = given.number("ODIV_SEL", 8), sdiv = given.number("DYN_SDIV_SEL", 2);
            static constexpr u64 outputDividers[]{2, 4, 8, 16, 32, 48, 64, 80, 96, 112, 128};
            if (!idiv || *idiv > 63 || !fbdiv || *fbdiv > 63)
                refuse("IDIV_SEL and FBDIV_SEL are numbers from 0 to 63");
            if (!odiv || std::ranges::find(outputDividers, *odiv) == std::end(outputDividers))
                refuse("ODIV_SEL is one of 2, 4, 8, 16, 32, 48, 64, 80, 96, 112 and 128");
            if (!sdiv || *sdiv < 2 || *sdiv > 128 || *sdiv % 2 != 0)
                refuse("DYN_SDIV_SEL is an even number from 2 to 128");
            // The phase and the duty cycle of CLKOUTP, in sixteenths of its period: from the parameters, or from ports
            // whose code for the falling edge counts from the period and not from the rising one.
            auto phase = given.nibble("PSDA_SEL", 0), duty = given.nibble("DUTYDA_SEL", 8);
            if (given.truth("DYN_DA_EN")) {
                const auto fixed = [&](std::string_view port) {
                    u64 value = 0;
                    if (const auto* bits = generator.given(port))
                        for (std::size_t bit = 0; bit < bits->bits.size(); ++bit) {
                            if (!Design::constant(bits->bits[bit]) && output("CLKOUTP") != none)
                                refuse("DYN_DA_EN: a phase or a duty cycle changed while it runs is not modelled");
                            value |= u64{design.level(bits->bits[bit]) ? 1U : 0U} << bit;
                        }
                    return value % 16;
                };
                phase = fixed("PSDA");
                duty  = (fixed("DUTYDA") + 16 - *phase) % 16;
            }
            if (!phase || !duty)
                refuse("PSDA_SEL and DUTYDA_SEL are four bits");
            if (maker.problem.empty()) {
                const auto period = fed.period.times(*idiv + 1, *fbdiv + 1);
                // What the data sheet asks: outside of it the PLL of the chip does not lock, and this one neither.
                const auto detector = fed.period.times(*idiv + 1).hz(timeBase), out = period.hz(timeBase), vco = out * static_cast<double>(*odiv);
                const auto within   = [&](double hz, const std::pair<u64, u64>& range, std::string_view what) {
                    // Compared with a margin of rounding: a bound is allowed.
                    if (hz < static_cast<double>(range.first) * (1 - 1e-9) || hz > static_cast<double>(range.second) * (1 + 1e-9))
                        refuse(std::format("{} would be at {}, and works from {} to {}", what, megahertz(hz), megahertz(static_cast<double>(range.first)),
                                           megahertz(static_cast<double>(range.second))));
                };
                within(detector, chip.detectorHz, "The phase detector (CLKIN / IDIV)");
                within(vco, chip.vcoHz, "The VCO (CLKOUT x ODIV)");
                within(out, chip.outputHz, "CLKOUT");
                const Shape main{period, {0, 1}, period.times(1, 2)};
                // From the instant it locks, which is a rising edge of CLKIN and of CLKOUT.
                const Shape shifted{period, period.times(*phase, 16), period.times(*phase + *duty, 16)};
                const auto  bypass = [&](std::string_view name) { return given.truth(name); };
                const auto  source = [&](std::string_view name) { return given.text(name, "CLKOUT") == "CLKOUTP" ? shifted : main; };
                add("CLKOUT", bypass("CLKOUT_BYPASS") ? Shape{fed.period, {0, 1}, fed.period.times(1, 2)} : main);
                if (bypass("CLKOUTP_BYPASS"))
                    add("CLKOUTP", {fed.period, {0, 1}, fed.period.times(1, 2)});
                else if (*duty != 0)
                    add("CLKOUTP", shifted);
                const auto sum = [](const Ratio& a, const Ratio& b) {
                    const auto under = std::lcm(a.under, b.under), over = a.over * (under / a.under) + b.over * (under / b.under), by = std::gcd(over, under);
                    return Ratio{over / by, under / by};
                };
                const auto divided = source("CLKOUTD_SRC");
                add("CLKOUTD", bypass("CLKOUTD_BYPASS") ? Shape{fed.period, {0, 1}, fed.period.times(1, 2)}
                                                       : Shape{period.times(*sdiv), divided.rise, sum(divided.rise, period.times(*sdiv, 2))});
                // By three: high from the first falling edge of its source to the second rising one after it (UG286).
                const auto third = given.text("CLKOUTD3_SRC", "CLKOUT") == "CLKOUTP" ? shifted : main;
                add("CLKOUTD3", {period.times(3), third.fall, sum(third.rise, period.times(2))});
                add("LOCK", {{0, 1}, {0, 1}, {0, 1}, true});
            }
        }
        const auto net = [&](std::string_view port) -> std::optional<Design::Net> {
            const auto* one = generator.given(port);
            return one && !one->bits.empty() ? std::optional{one->bits.front()} : std::nullopt;
        };
        if (maker.pll) {
            for (const auto* port : {"RESET", "RESET_P"})
                if (const auto reset = net(port); reset && (!Design::constant(*reset) || design.level(*reset)))
                    maker.stops.emplace_back(*reset, true);
            // The regulator of a PLLVR, off while its enable is low.
            if (const auto regulator = net("VREN"); regulator && (!Design::constant(*regulator) || !design.level(*regulator)))
                maker.stops.emplace_back(*regulator, false);
        } else if (const auto enable = net("OSCEN"); enable && (!Design::constant(*enable) || !design.level(*enable)))
            maker.stops.emplace_back(*enable, false);
        // Outputs that do not run are listed all the same: a design that waits for a clock says which.
        if (!maker.problem.empty()) {
            outputs.clear();
            for (std::size_t at = 0; at < generator.outputs.size(); ++at)
                if (generator.outputs[at].name != "LOCK")
                    outputs.emplace_back(at, Shape{});
        }
        makerOf[index] = makers.size();
        for (const auto& [at, shape] : outputs) {
            Wave wave;
            wave.maker  = makers.size();
            wave.output = at;
            wave.hz     = shape.once ? 0 : shape.period.hz(timeBase);
            wave.usable = maker.problem.empty();
            waves.push_back(wave);
            shapes.push_back(shape);
            names.push_back(generator.path + "." + generator.outputs[at].name);
        }
        types.push_back(generator.type);
        inputs.push_back(input);
        makers.push_back(std::move(maker));
    };
    for (std::size_t index = 0; index < generators.size(); ++index)
        make(make, index);

    // A tick every edge falls on: a clock that would ask for too fine a one does not run, and says so.
    for (std::size_t index = 0; index < makers.size(); ++index) {
        auto finer = std::lcm(ticks, inputs[index].under);
        for (std::size_t at = 0; at < waves.size(); ++at)
            if (waves[at].maker == index)
                for (const auto& length : {shapes[at].period, shapes[at].rise, shapes[at].fall})
                    finer = finer > mostTicks ? finer : std::lcm(finer, length.under);
        const auto& origin = makers[index].origin;
        if (makers[index].problem.empty() && origin && !origin->fromPort && !makers[waves[origin->wave].maker].problem.empty())
            makers[index].problem = "The clock it is given does not run";
        if (makers[index].problem.empty() && finer > mostTicks)
            makers[index].problem = "Its dividers, with those of the other clocks, ask for instants finer than are kept";
        if (makers[index].problem.empty())
            ticks = finer;
        else
            for (auto& wave : waves)
                wave.usable = wave.usable && wave.maker != index;
    }
    const auto inTicks = [&](const Ratio& length) { return length.over * (ticks / length.under); };
    for (std::size_t at = 0; at < waves.size(); ++at)
        if (waves[at].usable) {
            waves[at].period = inTicks(shapes[at].period);
            waves[at].rise   = inTicks(shapes[at].rise);
            waves[at].fall   = inTicks(shapes[at].fall);
        }
    for (std::size_t index = 0; index < makers.size(); ++index)
        if (makers[index].problem.empty())
            makers[index].inputPeriod = inTicks(inputs[index]);
    resolve(design, false);
}

u64 Clocks::change(Design& design, const Clocking& chip, u64 timeBase, const PinClocks& pins, std::size_t port, u32 bit, u64 now) {
    const auto fed = [&](const Maker& maker) { return maker.origin && maker.origin->fromPort && maker.origin->port == port && maker.origin->bit == bit; };
    if (std::ranges::none_of(makers, fed))
        return now;
    const auto before = std::move(*this);
    *this             = Clocks{};
    build(design, chip, timeBase, pins);  // The same makers, in the same order: those of the design
    // The tick may be finer or coarser: an instant is then moved by less than one, once.
    const auto scaled = [&](u64 at) { return at == never ? never : at / before.ticks * ticks + at % before.ticks * ticks / before.ticks; };
    std::vector<char> changed(makers.size());
    for (std::size_t index = 0; index < makers.size(); ++index) {
        auto&       maker = makers[index];
        const auto& was   = before.makers[index];
        changed[index]    = fed(maker) || (maker.origin && !maker.origin->fromPort && changed[waves[maker.origin->wave].maker]) || !maker.problem.empty();
        maker.running     = !changed[index] && was.running;
        if (!maker.running)  // All its outputs, LOCK included: a PLL that can no longer run has no wave for it
            for (const auto& output : design.generators()[maker.generator].outputs)
                (void)design.drive(output.input, false);
        for (std::size_t at = 0; at < waves.size(); ++at) {
            if (waves[at].maker != index || !maker.running)
                continue;
            // A PLL that cannot run has not the waves of one that can: a wave is found by its output, not by its place.
            const auto old = std::ranges::find_if(before.waves, [&](const Wave& one) { return one.maker == index && one.output == waves[at].output; });
            if (old != before.waves.end()) {
                waves[at].level = old->level;
                waves[at].at    = scaled(old->at);
                nextAt          = std::min(nextAt, waves[at].at);
            }
        }
    }
    return scaled(now);
}

void Clocks::resolve(const Design& design, bool every) {
    for (auto& wave : waves) {
        wave.input = design.generators()[makers[wave.maker].generator].outputs[wave.output].input;
        design.findQuiet(wave.input);
        if (every)
            wave.input.quietRise = wave.input.quietFall = false;
    }
}

void Clocks::shift(u64 by) noexcept {
    for (auto& wave : waves)
        if (wave.at != never)
            wave.at -= by;
    if (nextAt != never)
        nextAt -= by;
}

void Clocks::stop() noexcept {
    for (auto& maker : makers)
        maker.running = false;
    for (auto& wave : waves) {
        wave.level = false;
        wave.at    = never;
    }
    nextAt = never;
}

/// The first rising edge of the clock a PLL is given, after `now`.
std::optional<u64> Clocks::nextRise(const Origin& origin, u64 now, const PinClocks& pins) const {
    if (origin.fromPort) {
        const auto clock = pins(origin.port, origin.bit);
        if (!clock)
            return std::nullopt;
        auto rise = clock->rise * ticks;
        while (rise <= now)
            rise += 2 * clock->half * ticks;
        return rise;
    }
    const auto& wave = waves[origin.wave];
    if (!makers[wave.maker].running)
        return std::nullopt;
    return wave.level ? wave.at + wave.period - (wave.fall - wave.rise) : wave.at;  // Its edges until `now` were given
}

bool Clocks::follow(Design& design, u64 now, const PinClocks& pins) {
    bool pending = false, any = false;
    for (std::size_t index = 0; index < makers.size(); ++index) {
        auto& maker = makers[index];
        if (!maker.problem.empty())
            continue;
        // The makers are in the order their clocks go: the one that feeds this one has just been looked at.
        const bool runs = std::ranges::none_of(maker.stops, [&](const auto& stop) { return design.level(stop.first) == stop.second; }) &&
                          (!maker.origin || maker.origin->fromPort || makers[waves[maker.origin->wave].maker].running);
        if (runs == maker.running)
            continue;
        std::optional<u64> since;
        if (runs && !maker.pll)
            since = now;
        else if (runs) {
            const auto rise = nextRise(*maker.origin, now, pins);
            if (!rise)
                continue;
            since = *rise + lockPeriods * maker.inputPeriod;
        }
        any = true;
        maker.running = runs;
        for (auto& wave : waves) {
            if (wave.maker != index)
                continue;
            if (since)
                wave.at = *since + wave.rise;
            else {
                wave.at = never;
                if (std::exchange(wave.level, false))
                    pending = design.drive(wave.input, false) || pending;
            }
        }
    }
    if (!any)
        return false;
    nextAt = never;
    for (const auto& wave : waves)
        nextAt = std::min(nextAt, wave.at);
    return pending;
}

bool Clocks::advance(Design& design, u64 now) {
    bool pending = false;
    nextAt       = never;
    for (auto& wave : waves) {
        if (wave.at <= now) {
            wave.level = !wave.level;
            pending    = design.drive(wave.input, wave.level) || pending;
            if (wave.period == 0)
                wave.at = never;  // Reached, and kept
            else
                wave.at += wave.level ? wave.fall - wave.rise : wave.period - (wave.fall - wave.rise);
        }
        nextAt = std::min(nextAt, wave.at);
    }
    return pending;
}

std::vector<Clocks::Made> Clocks::made() const {
    std::vector<Made> all;
    for (std::size_t at = 0; at < waves.size(); ++at) {
        const auto& maker = makers[waves[at].maker];
        if (waves[at].period == 0 && maker.problem.empty())
            continue;  // LOCK is no clock
        all.push_back({names[at], types[waves[at].maker], waves[at].hz, maker.running, maker.problem});
    }
    return all;
}

}  // namespace siliconforge::fpga
