#pragma once

#include <siliconforge/arch/fpga/Design.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace siliconforge::fpga {

/// The values chosen signals of a design take in time (#327): the internal signals are captured as the pins are, with
/// their width and their path in the hierarchy, and written as a VCD file that a waveform viewer opens.
class Trace {
public:
    /// Follows a signal of the design, by its name ("uart.tx.counter"). False when the design has no such signal, or
    /// when it is followed already.
    bool add(const Design& design, std::string_view signal);
    /// Follows every signal the source named; those Yosys named too when `hidden`.
    void addAll(const Design& design, bool hidden = false);

    /// Records the signals that changed since the last sample, at the instant `at` of the device. The first sample
    /// records them all. Instants go forward.
    void sample(const Design& design, Cycles at);
    /// Forgets what was recorded, not what is followed.
    void clear() noexcept;

    [[nodiscard]] std::size_t signals() const noexcept { return followed.size(); }
    /// The number of changes recorded, the first values included.
    [[nodiscard]] std::size_t changes() const noexcept { return recorded.size(); }

    /// The VCD of what was recorded. The time of a change is its instant in cycles of `clockHz`, in femtoseconds.
    [[nodiscard]] std::string vcd(u64 clockHz) const;

private:
    struct Followed {
        std::size_t signal{0};
        std::string name;   ///< With its path: "uart.tx.counter"
        u32         width{0};
        std::string value;  ///< As last recorded, most significant bit first
    };
    struct Change {
        Cycles      at{0};
        u32         followed{0};
        std::string value;
    };
    std::vector<Followed> followed;
    std::vector<Change>   recorded;
};

}  // namespace siliconforge::fpga
