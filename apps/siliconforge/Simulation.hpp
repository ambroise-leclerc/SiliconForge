#pragma once

#include <siliconforge/core/Device.hpp>
#include <siliconforge/core/Processor.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace siliconforge::app {

/// Runs a chip on its own thread, paced against the wall clock (real time or a multiple of it) or as fast as possible.
/// The chip is any core::Device (ADR 0014): a microcontroller, or a chip without a processor such as an FPGA.
///
/// Every access to the chip from other threads goes through access(), which holds the simulation lock: the emulation
/// advances by slices of one simulated millisecond, so the UI and the controls never wait long.
class Simulation {
public:
    explicit Simulation(std::unique_ptr<core::Device> device) : device(std::move(device)), worker([this](std::stop_token stop) { loop(stop); }) {}

    ~Simulation() { shutdown(); }

    /// Stops the emulation thread for good; the MCU stays accessible.
    void shutdown() {
        worker.request_stop();
        wakeUp.notify_all();
        if (worker.joinable())
            worker.join();
    }

    /// Runs `function(core::Device&)` under the simulation lock and returns its result.
    template <typename Function>
    decltype(auto) access(Function&& function) {
        const Turn lock{*this};
        return std::forward<Function>(function)(*device);
    }

    /// Runs function(core::Device&, optional<StopReason>) with both values protected by the simulation lock.
    template <typename Function>
    decltype(auto) snapshot(Function&& function) {
        const Turn lock{*this};
        return std::forward<Function>(function)(*device, lastStop);
    }

    /// Prepares next under the lock, then commits it. A failed initializer keeps the current MCU and run state.
    /// The initializer must prepare any external state before publishing it.
    template <typename Initialize>
    void replace(std::unique_ptr<core::Device> next, Initialize&& initialize) {
        const Turn lock{*this};
        initialize(*next);
        running = false;
        device  = std::move(next);
        lastStop.reset();
        paceFrom(std::chrono::steady_clock::now());
    }

    void run() {
        {
            const Turn lock{*this};
            running = true;
            lastStop.reset();
            paceFrom(std::chrono::steady_clock::now());
        }
        wakeUp.notify_all();
    }

    void pause() {
        const Turn lock{*this};
        running = false;
    }

    /// Executes one instruction while paused. A chip without a processor has none to execute: it stays where it is.
    void step() {
        const Turn lock{*this};
        running = false;
        if (auto* processor = device->processor())
            lastStop = processor->step().reason;
    }

    /// Resets the chip, then calls afterReset(core::Device&) while still holding the simulation lock, so that observers can drop
    /// what they accumulated before the reset without the simulation running in between.
    template <typename Function>
    void reset(Function&& afterReset) {
        const Turn lock{*this};
        device->reset();
        std::forward<Function>(afterReset)(*device);
        lastStop.reset();
        paceFrom(std::chrono::steady_clock::now());
    }

    void reset() {
        const Turn lock{*this};
        device->reset();
        lastStop.reset();
        paceFrom(std::chrono::steady_clock::now());
    }

    /// 1.0 is real time, 0 means as fast as possible.
    void setSpeed(double factor) {
        const Turn lock{*this};
        speed = factor;
        paceFrom(std::chrono::steady_clock::now());
    }

    [[nodiscard]] bool isRunning() const noexcept { return running; }
    [[nodiscard]] double speedFactor() const noexcept { return speed; }
    [[nodiscard]] std::optional<StopReason> stopReason() const {
        const Turn lock{*this};
        return lastStop;
    }

private:
    /// The simulation lock, taken on behalf of another thread. While one waits for it the emulation thread lets it go
    /// first: std::mutex is not fair, and a thread that unlocks and locks again at once (a simulation that cannot keep
    /// up with real time never sleeps) would keep the interface waiting for as long as it runs behind.
    class Turn {
    public:
        explicit Turn(const Simulation& simulation) : owner(simulation) {
            ++owner.waiting;
            held = std::unique_lock{owner.mutex};
            --owner.waiting;
        }

    private:
        const Simulation&           owner;
        std::unique_lock<std::mutex> held;
    };

    /// Gives the lock to the threads that asked for it, after the emulation thread released it.
    void letOthersIn() const {
        while (waiting.load() > 0)
            std::this_thread::yield();
    }

    void paceFrom(std::chrono::steady_clock::time_point now) {
        paceWall   = now;
        paceCycles = device->cycles();
    }

    void loop(std::stop_token stop) {
        while (!stop.stop_requested()) {
            std::unique_lock lock{mutex};
            wakeUp.wait(lock, stop, [this] { return running.load(); });
            if (stop.stop_requested())
                break;

            const auto slice  = std::max<Cycles>(1, device->clockHz() / 1000);
            const auto result = device->run(slice);
            if (result.reason != StopReason::BudgetReached) {
                running  = false;
                lastStop = result.reason;
                continue;
            }
            if (speed <= 0) {
                lock.unlock();
                letOthersIn();  // Let the UI and the controls take the lock between slices.
                std::this_thread::yield();
                continue;
            }
            // Real-time pacing: sleep until the wall clock catches up with the simulated time.
            const auto simulated = static_cast<double>(device->cycles() - paceCycles) / static_cast<double>(device->clockHz()) / speed;
            const auto target    = paceWall + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(simulated));
            lock.unlock();
            letOthersIn();
            std::this_thread::sleep_until(target);
        }
    }

    std::unique_ptr<core::Device>                  device;
    mutable std::mutex                    mutex;
    mutable std::atomic<int>              waiting{0};  // Threads blocked on the lock, see Turn
    std::condition_variable_any           wakeUp;
    std::atomic<bool>                     running{false};
    std::atomic<double>                   speed{1.0};
    std::optional<StopReason>             lastStop;
    std::chrono::steady_clock::time_point paceWall{std::chrono::steady_clock::now()};
    Cycles                                paceCycles{0};
    std::jthread                          worker;  // Last: started once everything else is initialised.
};

[[nodiscard]] constexpr std::string_view toString(StopReason reason) {
    switch (reason) {
        case StopReason::BudgetReached: return "budget";
        case StopReason::Breakpoint: return "breakpoint";
        case StopReason::Watchpoint: return "watchpoint";
        case StopReason::BreakInstruction: return "break instruction";
        case StopReason::InvalidOpcode: return "invalid opcode";
        case StopReason::Requested: return "stop requested";
    }
    return "unknown";
}

}  // namespace siliconforge::app
