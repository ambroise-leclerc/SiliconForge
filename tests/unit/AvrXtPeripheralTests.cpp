// The peripherals of the AVRxt devices on the ATtiny424 (#98): PORT and VPORT, the 16-bit timer TCA0 and the USART.
// The registers are found by their datasheet name in the built-in description; the CPU runs NOPs, one cycle each, so
// that a run of n cycles ends exactly n cycles later.
#include "../support/AvrAssembler.hpp"
#include <siliconforge/arch/avr/Device.hpp>
#include <siliconforge/mcu/Registry.hpp>
#include <siliconforge/testing/Bench.hpp>

#include <webfront/testing/Bdd.hpp>

using namespace webfront::bdd;

using namespace siliconforge;
using siliconforge::test::AvrAssembler;

namespace {
ProgramImage nopLoop() {
    AvrAssembler program;
    for (int i = 0; i < 1000; ++i)
        program.nop();
    program.rjmp(-1001);
    return program.image();
}

struct Tiny {
    std::unique_ptr<Mcu> mcu;
    avr::Device&         device;
    nlohmann::json       description = mcu::builtinDescription("attiny424");

    Tiny() : mcu(mcu::create("attiny424")), device(static_cast<avr::Device&>(*mcu)) { mcu->load(nopLoop()); }

    [[nodiscard]] Address address(const std::string& name) const { return description.at("registers").at(name).at("address").get<Address>(); }
    void                  write(const std::string& name, u8 value) { device.dataSpace().write(address(name), value); }
    [[nodiscard]] u8      read(const std::string& name) { return device.dataSpace().read(address(name)); }
    void                  write16(const std::string& name, u16 value) {
        write(name + "L", static_cast<u8>(value));
        write(name + "H", static_cast<u8>(value >> 8));
    }
    [[nodiscard]] u16 read16(const std::string& name) {
        const u8 low = read(name + "L");
        return static_cast<u16>(read(name + "H") << 8 | low);
    }
    void run(Cycles cycles) { mcu->run(cycles); }
    [[nodiscard]] bool pending(const std::string& vector) const {
        return device.avrCore().interrupts.isPending(description.at("vectors").at(vector).get<unsigned>());
    }
};
}  // namespace

const Scenario avrXtPortsMirrorVirtualPortsWithStrobes{"AVRxt PORT mirrors VPORT, with set, clear and toggle strobes", {"avr", "gpio", "avrxt"}, [] {
    Tiny tiny;
    auto& pa7 = *tiny.mcu->pin("PA7");
    given("PA7 made an output with PORTA.DIRSET and driven high with OUTSET", [&] {
        tiny.write("PORTA_DIRSET", 0x80);
        tiny.write("PORTA_OUTSET", 0x80);
        then("the pin is a high output, seen through PORT and VPORT alike", [&] {
            check(pa7.isOutput());
            checkEqual(pa7.state(), PinState::High);
            checkEqual(tiny.read("PORTA_DIR"), 0x80);
            checkEqual(tiny.read("VPORTA_DIR"), 0x80);
            checkEqual(tiny.read("VPORTA_OUT"), 0x80);
            checkEqual(tiny.read("PORTA_OUTSET"), 0x80);  // A strobe reads as the register it changes.
            checkEqual(tiny.read("PORTA_IN"), 0x80);
        });
        andWhen("OUTTGL, then a one written to VPORTA.IN, then OUTCLR", [&] {
            tiny.write("PORTA_OUTTGL", 0x80);
            checkEqual(pa7.state(), PinState::Low);
            tiny.write("VPORTA_IN", 0x80);
            checkEqual(pa7.state(), PinState::High);
            tiny.write("PORTA_OUTCLR", 0x80);
            then("the output follows each of them", [&] {
                checkEqual(pa7.state(), PinState::Low);
                checkEqual(tiny.read("PORTA_OUT"), 0x00);
            });
        });
        andWhen("DIRCLR makes it an input again", [&] {
            tiny.write("PORTA_DIRCLR", 0x80);
            then("it floats", [&] { checkEqual(pa7.state(), PinState::Floating); });
        });
    });
    given("PA3, an input with OUT set but no PULLUPEN", [&] {
        auto& pa3 = *tiny.mcu->pin("PA3");
        tiny.write("PORTA_OUTSET", 0x08);
        then("it floats: on AVRxt, OUT does not enable the pull-up", [&] { checkEqual(pa3.state(), PinState::Floating); });
        andWhen("PIN3CTRL.PULLUPEN is set", [&] {
            tiny.write("PORTA_PIN3CTRL", 0x08);
            then("the pull-up holds it high", [&] {
                check(pa3.hasPullUp());
                checkEqual(pa3.state(), PinState::High);
                checkEqual(tiny.read("VPORTA_IN") & 0x08, 0x08);
            });
        });
    });
    given("PORTB, which has four pins", [&] {
        tiny.write("PORTB_OUTSET", 0xFF);
        then("only the implemented bits are kept", [&] { checkEqual(tiny.read("PORTB_OUT"), 0x0F); });
    });
}};

const Scenario avrXtTimerAOverflowsAtPer{"TCA0 overflows every PER + 1 clocks and keeps its flag until firmware clears it", {"avr", "timer", "avrxt"}, [] {
    Tiny tiny;
    tiny.write16("TCA0_PER", 99);
    tiny.write("TCA0_INTCTRL", 0x01);
    tiny.write("TCA0_CTRLA", 0x01);  // DIV1, ENABLE.
    tiny.run(99);
    check(!(tiny.read("TCA0_INTFLAGS") & 0x01));
    checkEqual(tiny.read16("TCA0_CNT"), 99);
    tiny.run(1);
    check(tiny.read("TCA0_INTFLAGS") & 0x01);
    check(tiny.pending("TCA0_OVF"));
    checkEqual(tiny.read16("TCA0_CNT"), 0);

    // Entering the vector does not clear the flag, unlike megaAVR timers.
    tiny.device.avrCore().interrupts.acknowledge(tiny.description.at("vectors").at("TCA0_OVF").get<unsigned>());
    check(tiny.pending("TCA0_OVF"));
    tiny.write("TCA0_INTFLAGS", 0x01);
    check(!tiny.pending("TCA0_OVF"));

    section("a prescaler divides the clock", [&] {
        tiny.write("TCA0_CTRLA", 0x00);
        tiny.write16("TCA0_CNT", 0);
        tiny.write("TCA0_CTRLA", 0x07);  // DIV8.
        tiny.run(800);
        check(tiny.read("TCA0_INTFLAGS") & 0x01);
    });
    section("PERBUF waits for the next update", [&] {
        tiny.write16("TCA0_PERBUF", 49);
        check(tiny.read("TCA0_CTRLFSET") & 0x01);  // PERBV
        checkEqual(tiny.read16("TCA0_PER"), 99);
        tiny.run(100);
        checkEqual(tiny.read16("TCA0_PER"), 49);
        checkEqual(tiny.read("TCA0_CTRLFSET") & 0x01, 0);
    });
    section("compare channels raise their flags", [&] {
        tiny.write16("TCA0_CMP1", 40);
        tiny.write("TCA0_INTFLAGS", 0xFF);
        tiny.run(40);
        check(tiny.read("TCA0_INTFLAGS") & 0x20);
        checkEqual(tiny.read("TCA0_INTFLAGS") & 0x10, 0);
    });
    section("RESTART starts the period again", [&] {
        tiny.run(50);
        tiny.write("TCA0_CTRLESET", 0x08);  // CMD = RESTART.
        checkEqual(tiny.read16("TCA0_CNT"), 0);
    });
}};

const Scenario avrXtTimerAUsesTemp{"TCA0 reads and writes its 16-bit registers through TEMP", {"avr", "timer", "avrxt"}, [] {
    Tiny tiny;
    tiny.write16("TCA0_CNT", 0x1234);
    checkEqual(tiny.read16("TCA0_CNT"), 0x1234);
    tiny.write("TCA0_CNTL", 0x56);  // The low byte waits in TEMP for the high byte.
    checkEqual(tiny.read16("TCA0_CNT"), 0x1234);
    checkEqual(tiny.read("TCA0_CNTL"), 0x34);
    checkEqual(tiny.read("TCA0_TEMP"), 0x12);  // Reading the low byte latched the high one.
    checkEqual(tiny.read16("TCA0_PER"), 0xFFFF);
}};

const Scenario avrXtTimerAGeneratesPwm{"TCA0 generates PWM on its waveform outputs", {"avr", "timer", "avrxt"}, [] {
    testing::Bench bench{mcu::create("attiny424")};
    bench.load(nopLoop());
    auto&       data        = static_cast<avr::Device&>(bench.mcu()).dataSpace();
    const auto  description = mcu::builtinDescription("attiny424");
    const auto  at          = [&](const char* name) { return description.at("registers").at(name).at("address").get<Address>(); };
    data.write(at("PORTB_DIRSET"), 0x03);
    section("single slope: set at BOTTOM, cleared at CMP0", [&] {
        data.write(at("TCA0_PERL"), 99);
        data.write(at("TCA0_PERH"), 0);
        data.write(at("TCA0_CMP0L"), 25);
        data.write(at("TCA0_CMP0H"), 0);
        data.write(at("TCA0_CTRLB"), 0x13);  // CMP0EN, SINGLESLOPE.
        data.write(at("TCA0_CTRLA"), 0x01);
        bench.runFor(std::chrono::milliseconds{3});
        check(*bench.dutyCycle("PB0") == approx(0.25).epsilon(0.001));
        check(*bench.period("PB0") == approx(100.0 / 3333333).epsilon(0.001));
        check(!bench.dutyCycle("PB1"));  // CMP1EN clear: the port keeps PB1.
    });
    section("dual slope: cleared on the way up, set on the way down", [&] {
        data.write(at("TCA0_PERL"), 50);
        data.write(at("TCA0_PERH"), 0);
        data.write(at("TCA0_CMP1L"), 40);
        data.write(at("TCA0_CMP1H"), 0);
        data.write(at("TCA0_CTRLB"), 0x27);  // CMP1EN, DSBOTTOM.
        data.write(at("TCA0_CTRLA"), 0x01);
        bench.runFor(std::chrono::milliseconds{3});
        check(*bench.period("PB1") == approx(100.0 / 3333333).epsilon(0.001));
        check(*bench.dutyCycle("PB1") == approx(0.8).epsilon(0.001));  // High while CNT < CMP1: 40 / 50.
    });
    section("frequency: TOP is CMP0 and the output toggles", [&] {
        data.write(at("TCA0_CMP0L"), 49);
        data.write(at("TCA0_CMP0H"), 0);
        data.write(at("TCA0_CTRLB"), 0x11);  // CMP0EN, FRQ.
        data.write(at("TCA0_CTRLA"), 0x01);
        bench.runFor(std::chrono::milliseconds{3});
        check(*bench.period("PB0") == approx(100.0 / 3333333).epsilon(0.001));
        check(*bench.dutyCycle("PB0") == approx(0.5).epsilon(0.001));
    });
}};

const Scenario avrXtUsartSendsAtItsFractionalBaudRate{"The AVRxt USART sends at its fractional baud rate", {"avr", "usart", "avrxt"}, [] {
    Tiny tiny;
    auto& serial = *tiny.mcu->serial(0);
    auto& txd    = *tiny.mcu->pin("PB2");
    tiny.write("USART0_BAUDL", 116);  // 115200 bauds at 3.33 MHz: a bit lasts 16 x 116 / 64 = 29 cycles.
    tiny.write("USART0_BAUDH", 0);
    tiny.write("USART0_CTRLB", 0x40);  // TXEN.
    check(!txd.isOutput());  // TXD keeps the direction of PORT.DIR.
    tiny.write("PORTB_DIRSET", 0x04);
    check(txd.isOutput());
    checkEqual(txd.state(), PinState::High);
    tiny.write("USART0_TXDATAL", 'A');
    checkEqual(tiny.read("USART0_STATUS") & 0x20, 0x20);  // The byte moved to the shift register at once.
    tiny.write("USART0_TXDATAL", 'B');
    checkEqual(tiny.read("USART0_STATUS") & 0x20, 0);
    checkEqual(txd.state(), PinState::Low);  // Start bit.
    tiny.run(289);
    check(serial.output().empty());
    tiny.run(1);
    checkEqual(serial.output(), "A");
    checkEqual(tiny.read("USART0_STATUS") & 0x40, 0);  // B is being sent: no TXCIF yet.
    tiny.run(290);
    checkEqual(serial.output(), "AB");
    check(tiny.read("USART0_STATUS") & 0x40);
    tiny.write("USART0_CTRLA", 0x40);  // TXCIE.
    check(tiny.pending("USART0_TXC"));
    tiny.device.avrCore().interrupts.acknowledge(tiny.description.at("vectors").at("USART0_TXC").get<unsigned>());
    check(tiny.pending("USART0_TXC"));  // Only writing a one clears it.
    tiny.write("USART0_STATUS", 0x40);
    check(!tiny.pending("USART0_TXC"));

    section("CLK2X halves the bit", [&] {
        tiny.write("USART0_CTRLB", 0x42);  // TXEN, RXMODE = CLK2X.
        tiny.write("USART0_TXDATAL", 'C');
        tiny.run(145);
        checkEqual(serial.output(), "ABC");
    });
}};

const Scenario avrXtUsartReceives{"The AVRxt USART receives into a two-level buffer", {"avr", "usart", "avrxt"}, [] {
    Tiny tiny;
    auto& serial = *tiny.mcu->serial(1);
    checkEqual(serial.name(), "USART1");
    tiny.write("USART1_BAUDL", 116);
    tiny.write("USART1_CTRLA", 0x80);  // RXCIE.
    tiny.write("USART1_CTRLB", 0x80);  // RXEN.
    serial.send("xyz");
    tiny.run(290);
    check(tiny.read("USART1_STATUS") & 0x80);
    check(tiny.pending("USART1_RXC"));
    checkEqual(tiny.read("USART1_RXDATAH") & 0x80, 0x80);
    tiny.run(580);  // y fills the buffer, z is lost.
    checkEqual(tiny.read("USART1_RXDATAH") & 0x40, 0x40);
    checkEqual(tiny.read("USART1_RXDATAL"), 'x');
    checkEqual(tiny.read("USART1_RXDATAL"), 'y');
    checkEqual(tiny.read("USART1_STATUS") & 0x80, 0);
    check(!tiny.pending("USART1_RXC"));
}};

const Scenario avrXtSharedPinKeepsEachClaim{"PB2 shared by TCA0 WO2 and the TXD of USART0 goes back to the claim still held", {"avr", "gpio", "avrxt"}, [] {
    Tiny tiny;
    auto& pb2 = *tiny.mcu->pin("PB2");
    tiny.write("PORTB_DIRSET", 0x04);
    tiny.write("USART0_BAUDL", 116);
    tiny.write("USART0_CTRLB", 0x40);  // TXEN: TXD idles high.
    checkEqual(pb2.state(), PinState::High);
    tiny.write16("TCA0_CMP2", 0);
    tiny.write("TCA0_CTRLB", 0x43);  // CMP2EN, SINGLESLOPE; stopped, so WO2 takes CMP2OV (low).
    checkEqual(pb2.state(), PinState::Low);
    tiny.write("TCA0_CTRLB", 0x03);  // CMP2EN cleared: the timer releases its claim only.
    checkEqual(pb2.state(), PinState::High);
    tiny.write("TCA0_CTRLB", 0x13);  // A timer update for the other channels leaves TXD alone.
    tiny.write("USART0_TXDATAL", 0x00);
    checkEqual(pb2.state(), PinState::Low);  // Start bit.
    tiny.write("TCA0_CTRLB", 0x03);
    checkEqual(pb2.state(), PinState::Low);
}};

const Scenario avrXtUsartKeepsTheBitSentWhenCtrlbChanges{"Enabling the receiver mid-frame leaves the bit being sent on TXD", {"avr", "usart", "avrxt"}, [] {
    Tiny tiny;
    auto& txd = *tiny.mcu->pin("PB2");
    tiny.write("PORTB_DIRSET", 0x04);
    tiny.write("USART0_BAUDL", 116);
    tiny.write("USART0_CTRLB", 0x40);
    tiny.write("USART0_TXDATAL", 0x00);
    tiny.run(40);  // In the first data bit, low.
    checkEqual(txd.state(), PinState::Low);
    tiny.write("USART0_CTRLB", 0xC0);  // RXEN too.
    checkEqual(txd.state(), PinState::Low);
    tiny.run(300);
    checkEqual(txd.state(), PinState::High);
    checkEqual(tiny.mcu->serial(0)->output(), std::string(1, '\0'));
}};
