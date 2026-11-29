#include "../support/AvrFixture.hpp"
#include <siliconforge/mcu/Registry.hpp>

#include <webfront/testing/Bdd.hpp>

using namespace webfront::bdd;

using namespace siliconforge;
using siliconforge::test::AvrAssembler;
using siliconforge::test::AvrFixture;

const Scenario portPinsFollowDdrxAndPortx{"Port pins follow DDRx and PORTx", {"avr", "gpio"}, [] {
    given("PB5 (Arduino D13) configured as an output and driven high", [&] {
        AvrFixture avr{AvrAssembler{}.sbi(0x04, 5).sbi(0x05, 5).sbi(0x03, 5).rjmp(-1)};
        avr.execute(2);
        auto& led = *avr.mcu.pin("D13");
        then("the pin is a high output, reachable by datasheet name and board label", [&] {
            checkEqual(&led, avr.mcu.pin("PB5"));
            check(led.isOutput());
            checkEqual(led.state(), PinState::High);
        });
        andWhen("a one is written to PINB5 (SBI on PINB)", [&] {
            checkEqual(avr.execute(), 2);
            then("the output toggles", [&] {
                checkEqual(led.state(), PinState::Low);
                checkEqual((avr.io(0x25) & 0x20), 0);
            });
        });
    });
    given("PD2 as an input", [&] {
        AvrFixture avr{AvrAssembler{}.in(16, 0x09).sbi(0x0B, 2).in(17, 0x09).cbi(0x0B, 2).in(18, 0x09)};
        auto& input = *avr.mcu.pin("PD2");
        input.setExternal(true);
        avr.execute();
        then("PIND reads the external level", [&] { check((avr.core.r(16) & 0x04) != 0); });
        andWhen("the external level is released and the pull-up enabled", [&] {
            input.setExternal(std::nullopt);
            avr.execute(2);
            checkEqual(input.state(), PinState::High);
            check(input.hasPullUp());
            check((avr.core.r(17) & 0x04) != 0);
            andWhen("the pull-up is disabled again, the floating input reads low", [&] {
                avr.execute(2);
                checkEqual(input.state(), PinState::Floating);
                checkEqual((avr.core.r(18) & 0x04), 0);
            });
        });
    });
    given("MCUCR.PUD set", [&] {
        AvrFixture avr{AvrAssembler{}.ldi(16, 0x10).out(0x35, 16).sbi(0x0B, 3)};
        avr.execute(3);
        then("pull-ups are globally disabled", [&] { checkEqual(avr.mcu.pin("PD3")->state(), PinState::Floating); });
    });
}};

const Scenario pinObserversReceiveTheCycleOfEach{"Pin observers receive the cycle of each change", {"gpio"}, [] {
    AvrFixture avr{AvrAssembler{}.sbi(0x04, 5).sbi(0x05, 5).cbi(0x05, 5)};
    std::vector<std::pair<Cycles, PinState>> changes;
    avr.mcu.pin("D13")->subscribe([&](const Pin& pin, Cycles at) { changes.emplace_back(at, pin.state()); });
    avr.execute(3);
    // DDR set at cycle 0 (Low output, from Floating), PORT high at cycle 2, low at cycle 4.
    requireEqual(changes.size(), 3);
    checkEqual(changes[0], std::pair{Cycles{0}, PinState::Low});
    checkEqual(changes[1], std::pair{Cycles{2}, PinState::High});
    checkEqual(changes[2], std::pair{Cycles{4}, PinState::Low});
}};

const Scenario atmega2560PortGHasSixImplementedBits{
    "ATmega2560 Port G reads and toggles only its six implemented bits", {"avr", "gpio"}, [] {
        auto mcu = mcu::create("atmega2560");
        require(mcu);
        constexpr unsigned pin = 0x12, ddr = 0x13, port = 0x14;  // I/O instruction operands.
        mcu->load(AvrAssembler{}.ldi(16, 0xff).out(ddr, 16).out(port, 16)
                      .in(17, ddr).in(18, port).in(19, pin)
                      .ldi(16, 0xc0).out(pin, 16).in(20, port)
                      .ldi(16, 0xff).out(pin, 16).in(21, port).image());
        checkEqual(mcu->run(12).reason, StopReason::BudgetReached);
        const auto& core = static_cast<avr::Device&>(*mcu).avrCore();
        checkEqual(core.r(17), 0x3f);
        checkEqual(core.r(18), 0x3f);
        checkEqual(core.r(19), 0x3f);
        checkEqual(core.r(20), 0x3f);  // Writing ones to PING[7:6] has no effect.
        checkEqual(core.r(21), 0x00);
        checkEqual(mcu->readMemory(MemorySpace::Data, pin + 0x20, 3), std::vector<u8>{0, 0x3f, 0});
    }};
