#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

/// The non-linear elements of the electrical model (#137, ADR 0013 decision 8): a junction by the Shockley equation with
/// its series resistance, the Ebers-Moll transport model of a bipolar transistor, the Shichman-Hodges level 1 model of a
/// MOSFET, and the `pnjlim` step limiting of SPICE.
///
/// What a person knows is a data sheet: a forward voltage at a current, a gain, a threshold. The conversion to the
/// parameters of the equations is here, in `makeDiode`, `makeBjt` and `makeMosfet`.
///
/// Not simulated: junction capacitances and switching times, the Early effect, the temperature (every junction is at
/// 300 K), the breakdown of a base-emitter junction.
namespace siliconforge::circuit::semiconductor {

inline constexpr double thermalVoltage = 0.025852;  ///< kT/q at 300 K.
inline constexpr double gmin           = 1e-12;     ///< Conductance in parallel with every junction (1 pS).
inline constexpr double exponentLimit  = 100.0;     ///< Beyond it the exponential goes on as its tangent: no overflow, still convex (e^100 is 2.7e43; with n = 1.8 a LED stays below it up to about 4.65 V, beyond which the data-sheet point itself lies on the tangent, consistently).

/// exp(x) for the junction equations: the exponential up to `exponentLimit`, its tangent beyond. Returns the value and the derivative.
struct Exponential {
    double value;
    double slope;
};
[[nodiscard]] inline Exponential limitedExp(double x) noexcept {
    if (x <= exponentLimit) {
        const auto e = std::exp(x);
        return {e, e};
    }
    const auto e = std::exp(exponentLimit);
    return {e * (1.0 + (x - exponentLimit)), e};
}

/// A current and its derivative with respect to the voltage: the companion model of a branch.
struct Branch {
    double current{0};
    double conductance{0};
};

/// A junction diode. `is` and `n` come from the forward voltage; `rs` is the series resistance of the part.
struct Diode {
    double is{1e-14};
    double n{1.0};
    double rs{0.0};
    // The reverse breakdown of a Zener diode (`breakdown` is 0 when the part has none).
    double breakdown{0.0};
    double breakdownIs{0.0};
    double breakdownRs{0.0};

    [[nodiscard]] double nvt() const noexcept { return n * thermalVoltage; }
    /// The voltage above which the exponential is steep: where `pnjlim` starts to limit the steps.
    [[nodiscard]] double critical() const noexcept { return std::max(0.0, nvt() * std::log(nvt() / (std::numbers::sqrt2 * is))); }
};

/// The current of a junction `is`, `nvt` through a series resistance `rs`, for the voltage `v` across the two. The
/// internal voltage is found by Newton's method from above, which is monotone for this convex equation.
[[nodiscard]] inline Branch junction(double is, double nvt, double rs, double v) noexcept {
    if (rs <= 0.0 || v <= 0.0) {
        const auto e = limitedExp(v / nvt);
        return {is * (e.value - 1.0), is * e.slope / nvt};
    }
    // F(vd) = is (exp(vd/nvt) - 1) + (vd - v)/rs: the current of the node between the junction and the resistance.
    auto vd = std::min(v, nvt * std::log(v / (rs * is) + 1.0));
    for (int i = 0; i < 60; ++i) {
        const auto e    = limitedExp(vd / nvt);
        const auto f    = is * (e.value - 1.0) + (vd - v) / rs;
        const auto slope = is * e.slope / nvt + 1.0 / rs;
        const auto step = f / slope;
        vd -= step;
        if (std::abs(step) < 1e-13 + 1e-12 * std::abs(vd))
            break;
    }
    const auto e  = limitedExp(vd / nvt);
    const auto gd = is * e.slope / nvt;
    return {(v - vd) / rs, gd / (1.0 + rs * gd)};
}

/// The current of a diode from its anode to its cathode for the voltage `v` across it, and its conductance.
[[nodiscard]] inline Branch evaluate(const Diode& diode, double v) noexcept {
    auto result = junction(diode.is, diode.nvt(), diode.rs, v);
    if (diode.breakdown > 0.0) {
        // The same junction turned round, shifted so that it conducts the knee current at the breakdown voltage.
        const auto reverse = junction(diode.breakdownIs, thermalVoltage, diode.breakdownRs, -v - diode.breakdown + 0.6);
        result.current -= reverse.current;
        result.conductance += reverse.conductance;
    }
    return result;
}

/// The parameters of a diode from what a data sheet says: `forwardVoltage` at `current`, the ideality of its family,
/// the series resistance, and the breakdown voltage of a Zener diode (0 for none, then measured at 5 mA).
[[nodiscard]] inline Diode makeDiode(double forwardVoltage, double current, double ideality, double seriesResistance, double breakdownVoltage = 0.0) noexcept {
    Diode diode;
    diode.n = ideality;
    // The series resistance never takes more than 30 % of the forward voltage at the data-sheet current: a power part keeps a real saturation current.
    diode.rs = current > 0.0 ? std::min(seriesResistance, 0.3 * forwardVoltage / current) : seriesResistance;
    // The internal voltage at that current is what the series resistance leaves of the forward voltage.
    const auto internal = std::max(0.05, forwardVoltage - current * diode.rs);
    diode.is            = current / (limitedExp(internal / diode.nvt()).value - 1.0);
    if (breakdownVoltage > 0.0) {
        constexpr auto kneeCurrent = 0.005;
        diode.breakdown            = breakdownVoltage;
        diode.breakdownRs          = 2.0;
        diode.breakdownIs          = kneeCurrent / (std::exp((0.6 - kneeCurrent * diode.breakdownRs) / thermalVoltage) - 1.0);  // 5 mA at the breakdown voltage, through the 2 ohm in series
    }
    return diode;
}

/// SPICE `pnjlim`: the new voltage of a junction, brought back to a logarithmic progression when it would jump far up
/// the exponential. `limited` tells whether it changed.
[[nodiscard]] inline double limitJunction(double next, double previous, double nvt, double critical, bool& limited) noexcept {
    if (next > critical && std::abs(next - previous) > 2.0 * nvt) {
        limited = true;
        if (previous > 0.0) {
            const auto arg = (next - previous) / nvt;
            // On the way up the logarithm alone falls back just above 2 nvt: a step of at least one nvt keeps the progress.
            return arg > 0.0 ? previous + nvt * std::max(1.0, 2.0 + std::log(arg - 2.0)) : previous - nvt * (2.0 + std::log(2.0 - arg));
        }
        return next > nvt ? nvt * std::log(next / nvt) : next;
    }
    return next;
}

/// A bipolar transistor by the Ebers-Moll transport model. Voltages and currents are those of an NPN; a PNP is the same
/// with every sign turned (`polarity` -1).
struct Bjt {
    double is{1e-14};
    double betaF{100.0};
    double betaR{1.0};
    double polarity{1.0};
    [[nodiscard]] double critical() const noexcept { return std::max(0.0, thermalVoltage * std::log(thermalVoltage / (std::numbers::sqrt2 * is))); }
};

/// Collector and base current into the transistor for the junction voltages `vbe` and `vbc`, and their four derivatives.
struct BjtPoint {
    double ic{0}, ib{0};
    double icVbe{0}, icVbc{0}, ibVbe{0}, ibVbc{0};
};

[[nodiscard]] inline BjtPoint evaluate(const Bjt& bjt, double vbe, double vbc) noexcept {
    const auto forward = limitedExp(vbe / thermalVoltage);
    const auto reverse = limitedExp(vbc / thermalVoltage);
    const auto fi      = bjt.is * (forward.value - 1.0);
    const auto ri      = bjt.is * (reverse.value - 1.0);
    const auto gf      = bjt.is * forward.slope / thermalVoltage;
    const auto gr      = bjt.is * reverse.slope / thermalVoltage;
    BjtPoint   point;
    point.ic    = fi - ri - ri / bjt.betaR;
    point.ib    = fi / bjt.betaF + ri / bjt.betaR;
    point.icVbe = gf;
    point.icVbc = -gr * (1.0 + 1.0 / bjt.betaR);
    point.ibVbe = gf / bjt.betaF;
    point.ibVbc = gr / bjt.betaR;
    return point;
}

/// The parameters of a bipolar transistor from its gain: the saturation current is that of a small-signal part.
[[nodiscard]] inline Bjt makeBjt(double gain, double reverseGain, double saturationCurrent, bool pnp) noexcept {
    return {saturationCurrent, gain, reverseGain, pnp ? -1.0 : 1.0};
}

/// A MOSFET by the Shichman-Hodges level 1 model: cut-off, ohmic zone, saturation. `transconductance` is K: the drain
/// current in saturation is K/2 (vgs - threshold)^2. Voltages are those of an N channel; a P channel turns every sign.
struct Mosfet {
    double threshold{2.0};
    double transconductance{1.0};
    double polarity{1.0};
};

/// The drain current into the transistor and its derivatives with respect to `vgs` and `vds`.
struct MosfetPoint {
    double id{0}, gm{0}, gds{0};
    int    region{0};  ///< 0 cut-off, 1 ohmic, 2 saturation.
};

[[nodiscard]] inline MosfetPoint evaluate(const Mosfet& mosfet, double vgs, double vds) noexcept {
    const auto forward = [&](double gate, double drain) {
        MosfetPoint point;
        const auto  overdrive = gate - mosfet.threshold;
        if (overdrive <= 0.0)
            return point;
        if (drain < overdrive) {
            point.region = 1;
            point.id     = mosfet.transconductance * (overdrive * drain - drain * drain / 2.0);
            point.gm     = mosfet.transconductance * drain;
            point.gds    = mosfet.transconductance * (overdrive - drain);
        } else {
            point.region = 2;
            point.id     = mosfet.transconductance / 2.0 * overdrive * overdrive;
            point.gm     = mosfet.transconductance * overdrive;
        }
        return point;
    };
    if (vds >= 0.0)
        return forward(vgs, vds);
    // The drain and the source exchange their roles: the gate is measured from the drain.
    const auto swapped = forward(vgs - vds, -vds);
    return {-swapped.id, -swapped.gm, swapped.gm + swapped.gds, swapped.region};
}

}  // namespace siliconforge::circuit::semiconductor
