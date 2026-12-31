#pragma once

#include <siliconforge/arch/fpga/Design.hpp>

#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace siliconforge::fpga {

/// How a chip makes clocks inside: the primitives of its on-chip oscillator and of its PLL, and what its data sheet
/// says of them. A chip without one has an empty name for it.
struct Clocking {
    std::string           oscillator;      ///< "OSCZ"
    u64                   oscillatorHz{0}; ///< What the parameter FREQ_DIV divides
    std::string           pll;             ///< "PLLVR"
    std::pair<u64, u64>   detectorHz{0, 0};  ///< The clock given to the PLL, once divided by IDIV
    std::pair<u64, u64>   vcoHz{0, 0};
    std::pair<u64, u64>   outputHz{0, 0};
    [[nodiscard]] bool has(std::string_view primitive) const noexcept { return !primitive.empty() && (primitive == oscillator || primitive == pll); }
};

/// The clocks a design makes of its own (#344): the outputs of the oscillator and of the PLLs it instantiates.
///
/// They have a time finer than the cycle of the chip, which the circuit and the instruments keep: a cycle is cut in as
/// many ticks as it takes for every edge of every clock to fall on one. The ratio of two frequencies and the phase
/// between two clocks are therefore exact, whatever they are, and edges that are at one instant on paper are given to
/// the design together. What the design does to a pin is seen by the circuit at the cycle it falls in.
class Clocks {
public:
    static constexpr u64 never = std::numeric_limits<u64>::max();
    /// The clock a pin is given, as it runs: its half period and the next instant it rises, in cycles.
    struct PinClock {
        u64 half{0};
        u64 rise{0};
    };
    /// What feeds the bit of an input port, when it is a clock.
    using PinClocks = std::function<std::optional<PinClock>(std::size_t port, u32 bit)>;

    /// A clock the design makes, or fails to make.
    struct Made {
        std::string name;       ///< "video.pll.CLKOUT"
        std::string primitive;  ///< "PLLVR"
        double      hz{0};      ///< 0 when it is not known
        bool        running{false};
        std::string problem;    ///< Why it does not run, whatever the design does: a VCO out of its range...
    };

    /// Finds the clocks of the design, stopped. Time starts again from zero.
    void build(const Design& design, const Clocking& chip, u64 timeBase, const PinClocks& pins);
    /// Finds them again at the tick `now`, once the clock of a bit of an input port has changed. The clocks that do not
    /// come from it go on as they are; the others stop, and the design is told. Returns `now` in the new ticks.
    u64 change(Design& design, const Clocking& chip, u64 timeBase, const PinClocks& pins, std::size_t port, u32 bit, u64 now);
    void clear();
    /// Whether the design makes no clock: everything below then has nothing to do.
    [[nodiscard]] bool empty() const noexcept { return makers.empty(); }
    /// How many ticks a cycle of the chip is cut in.
    [[nodiscard]] u64 unit() const noexcept { return ticks; }
    /// The tick of the next edge of a clock, never when there is none.
    [[nodiscard]] u64 next() const noexcept { return nextAt; }

    /// Gives the design the edges due at the tick `now`. True when it has something to settle.
    bool advance(Design& design, u64 now);
    /// Starts and stops the clocks by what the design gives their enables and resets, once it has settled. True when it
    /// has something to settle again: a clock that stops reads low at once.
    bool follow(Design& design, u64 now, const PinClocks& pins);
    /// Everything stopped, as at power-on. The design is not told: its inputs read low after its own reset.
    void stop() noexcept;
    /// Counts the ticks from `by` ticks later: they would not fit in 64 bits after some days.
    void shift(u64 by) noexcept;
    /// Looks at the design again for the edges nothing follows; `every` when none is to be left out.
    void resolve(const Design& design, bool every);

    [[nodiscard]] std::vector<Made> made() const;

private:
    /// The levels of one output, from the instant its maker starts: high from `rise` to `fall`, every `period` ticks.
    struct Wave {
        std::size_t   maker{0};
        std::size_t   output{0};   ///< Among the outputs of its generator
        u64           period{0};   ///< 0 for a level that is reached once and kept (LOCK)
        u64           rise{0};
        u64           fall{0};
        double        hz{0};
        bool          usable{true};
        Design::Input input{};
        bool          level{false};
        u64           at{never};   ///< Its next edge
    };
    /// Where a PLL takes its clock: a bit of a port, or an output of another maker.
    struct Origin {
        bool        fromPort{false};
        std::size_t port{0};
        u32         bit{0};
        std::size_t wave{0};
    };
    struct Maker {
        std::size_t           generator{0};  ///< Among those of the design
        bool                  pll{false};
        std::optional<Origin> origin;
        u64                   inputPeriod{0};  ///< In ticks
        std::string           problem;
        std::vector<std::pair<Design::Net, bool>> stops;  ///< The bits that stop it, each at its level
        bool                  running{false};  ///< Locked or not yet, for a PLL
    };

    [[nodiscard]] std::optional<u64> nextRise(const Origin& origin, u64 now, const PinClocks& pins) const;

    std::vector<Maker> makers;  ///< Each after the one it takes its clock from
    std::vector<Wave>  waves;
    std::vector<std::string> names;  ///< Per wave
    std::vector<std::string> types;  ///< Per maker
    u64                ticks{1};
    u64                nextAt{never};
};

}  // namespace siliconforge::fpga
