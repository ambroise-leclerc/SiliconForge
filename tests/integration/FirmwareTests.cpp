// End-to-end tests: real firmware built with avr-gcc (sources in firmware/, built by CMake when avr-gcc is present, otherwise taken from firmware/prebuilt/) run on the
// emulated ATmega328P and are checked through the test bench, as a developer would check them on a board.

#include <siliconforge/arch/avr/Device.hpp>
#include <siliconforge/mcu/Description.hpp>
#include <siliconforge/mcu/Registry.hpp>
#include <siliconforge/testing/Bench.hpp>

#include "../support/JsonChecks.hpp"

#include <webfront/testing/Bdd.hpp>

#include <filesystem>
#include <optional>

using namespace webfront::bdd;

using namespace siliconforge;
using namespace std::chrono_literals;

namespace {
const std::filesystem::path firmwareDir{SILICONFORGE_FIRMWARE_DIR};

testing::Bench benchWith(const char* firmware) {
    const auto path = firmwareDir / firmware;
    if (!std::filesystem::exists(path))
        skip(path.string(), " is missing: build the firmware (see firmware/README.md)");
    testing::Bench bench{mcu::create("atmega328p")};
    bench.load(path);
    return bench;
}
}  // namespace

const Scenario blinkTheLedOnD13BlinksAt{"blink: the LED on D13 blinks at 1 Hz", {"firmware"}, [] {
    auto bench = benchWith("blink.hex");
    bench.runFor(3s);
    const auto period = bench.period("D13");
    require(period);
    check(*period == approx(1.0).epsilon(0.001));
    check(*bench.dutyCycle("D13") == approx(0.5).epsilon(0.001));
}};

const Scenario blinkChangingTheDelayInTheC{"blink: changing the delay in the C source changes the blink period", {"firmware", "source"}, [] {
#ifndef SILICONFORGE_FIRMWARE_FROM_SOURCE
    skip("this variant is compiled from firmware/src with avr-gcc, which was not found at configuration");
#else
    // blink_250ms.hex is blink.c built with -DBLINK_HALF_PERIOD_MS=250: "I edit my code, the LED changes".
    auto bench = benchWith("blink_250ms.hex");
    bench.runFor(3s);
    const auto period = bench.period("D13");
    require(period);
    check(*period == approx(0.5).epsilon(0.001));
    check(*bench.dutyCycle("D13") == approx(0.5).epsilon(0.001));
#endif
}};

const Scenario uartEchoTheFirmwareGreetsAndEchoes{"uart_echo: the firmware greets and echoes lines in upper case", {"firmware"}, [] {
    auto bench = benchWith("uart_echo.hex");
    require(bench.waitForSerial("ready\r\n", 100ms));
    bench.serial().send("hello\r");
    require(bench.waitForSerial("HELLO\r\n", 100ms));
}};

const Scenario timer0IsrACompareMatchInterruptCounts{"timer0_isr: a compare-match interrupt counts milliseconds while the CPU sleeps", {"firmware"}, [] {
    auto bench = benchWith("timer0_isr.hex");
    require(bench.waitForSerial("t=1000\r\n", 1100ms));
    check(bench.seconds() == approx(1.0).epsilon(0.01));
}};

const Scenario theElfAndHexBuildsOfA{"The ELF and HEX builds of a firmware behave the same", {"firmware", "loader"}, [] {
    auto elf = benchWith("blink.elf");
    auto hex = benchWith("blink.hex");
    elf.runFor(1500ms);
    hex.runFor(1500ms);
    checkEqual(elf.transitions("D13").size(), hex.transitions("D13").size());
}};

const Scenario pwmTimer0DrivesD6AndD5At{"pwm: Timer0 drives D6 and D5 at 25 % and 75 %", {"firmware", "pwm"}, [] {
    auto bench = benchWith("pwm.hex");
    bench.runFor(2ms);
    check(*bench.period("D6") == approx(256.0 / 16e6));
    check(*bench.dutyCycle("D6") == approx(0.25));
    check(*bench.dutyCycle("D5") == approx(0.75));
}};

const Scenario demoD13BlinksAt1HzWhile{"demo: D13 blinks at 1 Hz while D6 breathes with PWM on a 2 s cycle", {"firmware", "pwm"}, [] {
    auto bench = benchWith("demo.hex");
    bench.runFor(4s);
    require(bench.period("D13"));
    check(*bench.period("D13") == approx(1.0).epsilon(0.01));
    check(*bench.dutyCycle("D13") == approx(0.5).epsilon(0.01));
    check(*bench.period("D6") == approx(2048.0 / 16e6));  // clk/8, 256 steps

    // Fraction of [from, to] seconds that D6 spends high, from the recorded transitions.
    const auto clock = static_cast<double>(bench.mcu().clockHz());
    const auto highFraction = [&](double from, double to) {
        double high  = 0;
        auto   level = PinState::Low;
        double since = 0;
        const auto close = [&](double until) {
            if (level == PinState::High && until > std::max(since, from))
                high += std::min(until, to) - std::max(since, from);
        };
        for (const auto& transition : bench.transitions("D6")) {
            const double at = static_cast<double>(transition.at) / clock;
            if (at > to)
                break;
            close(at);
            level = transition.state;
            since = at;
        }
        close(to);
        return high / (to - from);
    };
    check(highFraction(0.00, 0.05) < 0.1);   // The cycle starts dark...
    check(highFraction(0.95, 1.05) > 0.9);   // ...peaks after 1 s (a 1 s cycle would be dark again here)...
    check(highFraction(1.95, 2.05) < 0.1);   // ...is dark again after 2 s...
    check(highFraction(2.95, 3.05) > 0.9);   // ...and peaks again after 3 s.
}};

const Scenario aResetWhileTheFirmwareRunsRestarts{"A reset while the firmware runs restarts it from the reset vector", {"firmware", "reset"}, [] {
    auto bench = benchWith("uart_echo.hex");
    require(bench.waitForSerial("ready\r\n", 100ms));
    bench.serial().send("abc\r");
    bench.runFor(3ms);  // Reset in the middle of a reception and of a transmission
    bench.mcu().reset();
    checkEqual(bench.mcu().cycles(), 0);
    check(bench.serial().output().empty());
    require(bench.waitForSerial("ready\r\n", 100ms));
}};

const Scenario atmega2560StartupCopiesInitializedData{
    "ATmega2560 startup copies initialized data before main", {"firmware", "qualification"}, [] {
#ifndef SILICONFORGE_FIRMWARE_FROM_SOURCE
        skip("the ATmega2560 startup regression requires avr-gcc");
#else
        testing::Bench bench{mcu::create("atmega2560")};
        bench.load(firmwareDir / "atmega2560_startup.elf");
        checkEqual(bench.runFor(1ms).reason, StopReason::BreakInstruction);
#endif
    }};

const Scenario attiny424ReadsRodataThroughItsFlashAlias{
    "ATtiny424 reads ELF .rodata through the data-space Flash alias", {"firmware", "qualification"}, [] {
#ifndef SILICONFORGE_FIRMWARE_FROM_SOURCE
        skip("the ATtiny424 ELF regression requires the AVR toolchain");
#else
        testing::Bench bench{mcu::create("attiny424")};
        bench.load(firmwareDir / "attiny424_rodata.elf");
        checkEqual(bench.mcu().readMemory(MemorySpace::Data, 0x8100, 1), std::vector<u8>{0x42});
        checkEqual(bench.runFor(1ms).reason, StopReason::BreakInstruction);
#endif
    }};

namespace {
testing::Bench benchFor(const char* target, const char* firmware) {
    const auto path = firmwareDir / firmware;
    if (!std::filesystem::exists(path))
        skip(path.string(), " is missing: build the firmware (see firmware/README.md)");
    testing::Bench bench{mcu::create(target)};
    bench.load(path);
    return bench;
}
}  // namespace

const Scenario attiny424TogglesAPinFromTca0AndReports{
    "attiny424_tca: the TCA0 interrupt toggles PA7 with PORT.OUTTGL and USART0 reports", {"firmware", "avrxt", "acceptance"}, [] {
        auto bench = benchFor("attiny424", "attiny424_tca.hex");
        require(bench.waitForSerial("ATtiny424 ready\r\n", 10ms));
        require(bench.waitForSerial("TCA0 200\r\n", 250ms));
        // A toggle every 3333 clocks of 3.33 MHz (PER = 3332): a 500 Hz square wave.
        const auto period = bench.period("PA7");
        require(period);
        check(*period == approx(2 * 3333.0 / 3333333).epsilon(0.0001));
        check(*bench.dutyCycle("PA7") == approx(0.5).epsilon(0.001));
        // The frames reach TXD (PB2), the default pin of USART0, as a logic analyser would see them.
        check(bench.transitions("PB2").size() > 100);
    }};

const Scenario attiny424ReachesItsTca0HandlerAndTogglesAtEachInterrupt{
    "attiny424_tca: each TCA0 overflow enters its vector and its handler toggles PA7 once", {"firmware", "avrxt", "acceptance"}, [] {
        auto        bench  = benchFor("attiny424", "attiny424_tca.hex");
        auto&       device = static_cast<avr::Device&>(bench.mcu());
        // One word per vector below 8 KiB of Flash.
        const auto  vector = mcu::builtinDescription("attiny424").at("vectors").at("TCA0_OVF").get<Address>() * 2;
        const auto& pa7    = bench.transitions("PA7");

        device.debugger().addBreakpoint(vector);
        for (int overflow = 1; overflow <= 5; ++overflow) {
            require(bench.runFor(2ms).reason == StopReason::Breakpoint);
            checkEqual(bench.mcu().programCounter(), vector);
            const auto before = pa7.size();
            // The vector jumps to the handler of the firmware, not to the one of unused vectors.
            bench.mcu().step();
            check(bench.mcu().programCounter() != vector);
            // Before the next overflow, a millisecond later, the handler has toggled PA7 once and returned.
            device.debugger().removeBreakpoint(vector);
            bench.runFor(500us);
            device.debugger().addBreakpoint(vector);
            checkEqual(pa7.size(), before + 1);
        }
    }};

const Scenario attiny424AcceptsItsLastFlashByteAndRefusesTheNext{
    "ATtiny424 runs an image ending on the last byte of its Flash and refuses one byte more", {"firmware", "avrxt", "acceptance"}, [] {
        const std::filesystem::path images{SILICONFORGE_SOURCE_DIR "/tests/data"};
        given("an image whose last instruction, BREAK, ends at 0x0FFF", [&] {
            testing::Bench bench{mcu::create("attiny424")};
            bench.load(images / "attiny424-flash-last-byte.hex");
            then("the jump from the reset vector reaches it", [&] {
                checkEqual(bench.runFor(1ms).reason, StopReason::BreakInstruction);
                checkEqual(static_cast<avr::Device&>(bench.mcu()).avrCore().r(16), 0x5a);
                checkEqual(bench.mcu().readMemory(MemorySpace::Program, 0x0ffe, 2), std::vector<u8>{0x98, 0x95});
            });
        });
        given("the same image with one more byte at 0x1000", [&] {
            testing::Bench bench{mcu::create("attiny424")};
            then("loading it fails and names the first address beyond the Flash", [&] {
                std::string message;
                try {
                    bench.load(images / "attiny424-flash-overflow.hex");
                } catch (const std::out_of_range& error) {
                    message = error.what();
                }
                check(message.contains("0x1000"));
                check(message.contains("ATtiny424"));
            });
        });
    }};

const Scenario atmega2560ReturnsFromFarCodeAndUsesTwoUsarts{
    "atmega2560_far: calls and interrupts beyond 128 KiB return, and two USARTs carry distinct messages", {"firmware", "acceptance"}, [] {
        auto  bench  = benchFor("atmega2560", "atmega2560_far.hex");
        auto& device = static_cast<avr::Device&>(bench.mcu());
        auto& core   = device.avrCore();
        const auto stacked = [&] {  // The return address pushed by the last CALL or interrupt, as a byte address.
            const auto bytes = bench.mcu().readMemory(MemorySpace::Data, core.sp + 1, 3);
            return (Address{bytes[0]} << 16 | Address{bytes[1]} << 8 | bytes[2]) * 2;
        };
        constexpr Address farRoutine = 0x30000;
        const Address     overflowVector = 23 * 4;  // TIMER0_OVF, two words per vector.

        // CALL pushed the three bytes of a return address in main; RET goes back there, with SP where it was.
        device.debugger().addBreakpoint(farRoutine);
        require(bench.runFor(10ms).reason == StopReason::Breakpoint);
        checkEqual(bench.mcu().programCounter(), farRoutine);
        const auto caller   = stacked();
        const auto callerSp = core.sp + 3;
        check(caller < 0x20000);
        device.debugger().removeBreakpoint(farRoutine);

        // An overflow interrupt that lands in the far routine pushes a return address beyond 128 KiB, and RETI resumes
        // the far routine there, with SP where it was.
        device.debugger().addBreakpoint(overflowVector);
        std::optional<Address> resumed;
        Address                interruptedSp = 0;
        for (int i = 0; i < 20 && !resumed; ++i) {
            require(bench.runFor(10ms).reason == StopReason::Breakpoint);
            if (const auto at = stacked(); at >= farRoutine) {
                resumed       = at;
                interruptedSp = core.sp + 3;
            }
        }
        require(resumed.has_value());
        device.debugger().removeBreakpoint(overflowVector);
        device.debugger().addBreakpoint(*resumed);
        require(bench.runFor(1ms).reason == StopReason::Breakpoint);
        checkEqual(bench.mcu().programCounter(), *resumed);
        checkEqual(Address{core.sp}, interruptedSp);
        device.debugger().removeBreakpoint(*resumed);

        device.debugger().addBreakpoint(caller);
        require(bench.runFor(10ms).reason == StopReason::Breakpoint);
        checkEqual(bench.mcu().programCounter(), caller);
        checkEqual(Address{core.sp}, callerSp);
        device.debugger().removeBreakpoint(caller);

        require(bench.waitForSerial("USART0: far call at 0x30000 returned\r\n", 50ms, 0));
        require(bench.waitForSerial("USART1: far code interrupted 0x", 50ms, 1));
        require(bench.waitForSerial(" times, SP kept\r\n", 50ms, 1));
        // The firmware measured SP itself around a CALL of farStackPointer(), also beyond 128 KiB.
        check(bench.serial(0).output().contains("USART0: SP restored after a 3-byte return: 0x"));
        check(bench.serial(0).output().find("USART1") == std::string::npos);
        check(bench.serial(1).output().find("USART0") == std::string::npos);
        check(bench.serial(1).output().find("never") == std::string::npos);
        // The Timer0 interrupt keeps toggling PE4: 1.024 ms per half-period.
        bench.runFor(50ms);
        check(*bench.period("PE4") == approx(2.048e-3).epsilon(0.001));
    }};
