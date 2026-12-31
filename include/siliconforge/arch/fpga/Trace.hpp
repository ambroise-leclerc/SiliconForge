#pragma once

#include <siliconforge/arch/fpga/Design.hpp>

#include <deque>
#include <limits>
#include <optional>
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
    /// records them all. Instants go forward. `within` is how far in that cycle, from 0 to 1: the clocks a design makes
    /// inside may have edges there.
    void sample(const Design& design, Cycles at, double within = 0);
    /// Forgets what was recorded, not what is followed. What is read afterwards is another capture: epoch() changes.
    void clear() noexcept;
    /// Holds at most `held` changes from now on, the oldest going first (0: no limit, the default). A trace read as it
    /// records, by the window, is bounded this way; one written as a whole is not.
    void limit(std::size_t held);

    /// What a trigger waits for (#347). For a signal of several bits, `rising` is from a value with no bit set to one that
    /// has some, and `falling` the way back; `change` is any change; `equals` is the signal taking a given value, from
    /// another one.
    enum class Edge { rising, falling, change, equals };
    /// Arms a trigger on the signal followed at `index` (see signal()), in place of the one there was; with no index,
    /// none is armed. An armed capture goes on until that change, then for half of what it holds (limit()), and stops:
    /// what it holds is what happened around the change. Arming again lets it record again. A stopped capture goes on
    /// looking at its signals: what they did meanwhile is recorded as their state when it resumes, and is no change for
    /// the trigger, which waits for the next one, be it at the very next sample. False for an index that names no
    /// followed signal: nothing is then changed. `value` is what `equals` waits for: the bits of the signal, most
    /// significant first, as many as it has; false, and nothing changed, when it is anything else.
    bool arm(std::optional<std::size_t> index, Edge edge = Edge::rising, std::string_view value = {});
    /// The signal a trigger is armed on, and what it waits for.
    struct Trigger {
        std::size_t signal{0};
        Edge        edge{Edge::rising};
        std::string value{};  ///< `equals`: the bits waited for, most significant first
    };
    [[nodiscard]] std::optional<Trigger> trigger() const noexcept { return armed; }
    /// The change the trigger held the capture on: its instant, and its number in the capture. None until it happens.
    struct Hit {
        Cycles at{0};
        u64    number{0};
        double within{0};  ///< How far in the cycle `at`
    };
    [[nodiscard]] std::optional<Hit> hit() const noexcept { return caught; }
    /// Whether the capture stopped after its trigger: nothing is recorded until it is armed again, or cleared.
    [[nodiscard]] bool stopped() const noexcept { return caught.has_value() && next() >= stopAt; }

    [[nodiscard]] std::size_t signals() const noexcept { return followed.size(); }
    /// The number of changes held, the first values included.
    [[nodiscard]] std::size_t changes() const noexcept { return recorded.size(); }

    /// A signal that is followed: its name with its path, and its width in bits.
    struct Signal {
        std::string_view name;
        u32              width{0};
    };
    /// The signal followed at `index`, in the order they were added.
    [[nodiscard]] Signal signal(std::size_t index) const { return {followed.at(index).name, followed.at(index).width}; }
    /// A change that was recorded: the instant, the index of the signal among those followed, and its value from then
    /// on, most significant bit first.
    struct Recorded {
        Cycles           at{0};
        u32              signal{0};
        std::string_view value;
        double           within{0};  ///< How far in the cycle `at`
    };
    /// The number of the capture: it changes each time what was recorded is forgotten, so that a reader knows that the
    /// numbers of the changes start again.
    [[nodiscard]] u64 epoch() const noexcept { return capture; }
    /// The number of the oldest change held, and of the one that will be recorded next: changes are numbered from 0 in
    /// a capture, and a limit lets the oldest go.
    [[nodiscard]] u64 first() const noexcept { return dropped; }
    [[nodiscard]] u64 next() const noexcept { return dropped + recorded.size(); }
    /// The value each followed signal had just before the change `number` (before the oldest held when `number` is
    /// older): what a reader that starts there draws until the signal changes. Empty for a signal that had none yet.
    /// A signal that did not change since is worth what it is worth now; for the others the changes are read back from
    /// there, which is short when they change often: a reader that follows the capture does not scan it whole.
    [[nodiscard]] std::vector<std::string> valuesBefore(u64 number) const;
    /// Gives `visit` at most `atMost` changes from the number `from` (from the oldest held when `from` is older), and
    /// returns the number to read from next time.
    template <typename Visit>
    u64 read(u64 from, std::size_t atMost, Visit&& visit) const {
        auto number = from < dropped ? dropped : from;
        for (std::size_t count = 0; number < next() && count < atMost; ++number, ++count) {
            const auto& change = recorded[static_cast<std::size_t>(number - dropped)];
            visit(Recorded{change.at, change.followed, change.value, change.within});
        }
        return number;
    }

    /// The VCD of what was recorded. The time of a change is its instant, in picoseconds: a cycle is one of `clockHz`.
    [[nodiscard]] std::string vcd(u64 clockHz) const;

private:
    struct Followed {
        std::size_t signal{0};
        std::string name;   ///< With its path: "uart.tx.counter"
        u32         width{0};
        std::string value;  ///< As last recorded, most significant bit first
        std::string seen{};  ///< As last sampled, recorded or not: what a trigger compares the next sample with
        std::string before{};  ///< Before the oldest change held: the value of the last change the limit let go
        u64         changed{0};  ///< The number after its last change: 0 when it has none in this capture
    };
    struct Change {
        Cycles      at{0};
        u32         followed{0};
        std::string value;
        double      within{0};
    };
    std::vector<Followed> followed;
    std::deque<Change>    recorded;
    std::size_t           most{0};     ///< The most changes held, 0 for no limit
    u64                   dropped{0};  ///< Changes of this capture that the limit let go
    u64                   capture{0};
    std::optional<Trigger> armed;      ///< The trigger, when one is armed
    std::optional<Hit>     caught;     ///< The change it held the capture on
    u64                    stopAt{std::numeric_limits<u64>::max()};  ///< The number of the change the capture stops before, once held
};

}  // namespace siliconforge::fpga
