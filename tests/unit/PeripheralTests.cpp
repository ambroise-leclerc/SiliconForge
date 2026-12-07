// The peripherals that speak a protocol (#133), alone, from timing diagrams written by hand: a 74HC595, a servo, a WS2812
// strip, a DS18B20 on a 1-Wire bus and an LM75 on an I2C bus. Each one is checked in the nominal case, at the limits of its
// tolerances and out of them (counted in `errors`).

#include <siliconforge/circuit/Peripherals.hpp>

#include <webfront/testing/Bdd.hpp>

using namespace webfront::bdd;

#include <cmath>
#include <cstdint>
#include <vector>

using namespace siliconforge::circuit;

namespace {
constexpr double us = 1e-6;
constexpr double ms = 1e-3;

/// A 74HC595 with its five wires, to clock bytes in as a firmware does.
struct Register {
    ShiftRegister595 chip;
    bool             ser{false}, srclk{false}, rclk{false}, oe{false}, srclr{true};
    Register() { chip.power(true); apply(); }
    void apply() { chip.lines(ser, srclk, rclk, oe, srclr); }
    void bit(bool value) {
        ser = value;
        apply();
        srclk = true;
        apply();
        srclk = false;
        apply();
    }
    void latch() {
        rclk = true;
        apply();
        rclk = false;
        apply();
    }
    void byte(std::uint8_t value) {
        for (int i = 7; i >= 0; --i)
            bit((value >> i) & 1);
    }
};

/// A servo driven by pulses of a given width every 20 ms.
struct Pulses {
    Servo& servo;
    double now{0};
    void pulse(double micros, double period = 20 * ms) {
        servo.signal(true, now);
        servo.signal(false, now + micros * us);
        now += period;
        servo.advance(now);
    }
};

/// A WS2812 strip driven bit by bit at the 800 kHz of a firmware: a zero is 0.35 us high, a one 0.70 us, 1.25 us per bit.
struct Wire {
    Ws2812Strip& strip;
    double       now{0};
    void         bit(bool value, double high = 0) {
        const auto width = high > 0 ? high : (value ? 0.70 * us : 0.35 * us);
        strip.line(true, now);
        strip.line(false, now + width);
        now += 1.25 * us;
    }
    void byte(std::uint8_t value) {
        for (int i = 7; i >= 0; --i)
            bit((value >> i) & 1);
    }
    void colour(std::uint8_t r, std::uint8_t g, std::uint8_t b) {  // The order of the wire is green, red, blue
        byte(g);
        byte(r);
        byte(b);
    }
    void reset() {
        now += 80 * us;
        strip.advance(now);
    }
};

/// A 1-Wire master: slots timed as the data sheet gives them, on the device alone (the bus is open drain: what the master
/// does not hold low is high, unless the device holds it low).
struct Master {
    Ds18b20& device;
    double   now{0.001};
    bool     held{false};
    void     drive(bool low) {
        held = low;
        device.line(!low, now);
    }
    [[nodiscard]] bool level() const { return !held && !device.pullsLow(now); }
    void wait(double seconds) {
        now += seconds;
        device.advance(now);
    }
    /// A reset pulse; true when a presence pulse answered.
    bool reset(double low = 480 * us) {
        drive(true);
        wait(low);
        drive(false);
        wait(70 * us);  // A master samples 70 us after the release
        const bool present = !level();
        wait(410 * us);
        return present;
    }
    void write(bool value) {
        drive(true);
        wait(value ? 5 * us : 70 * us);
        drive(false);
        wait(value ? 70 * us : 5 * us);
    }
    void writeByte(std::uint8_t byte) {
        for (int i = 0; i < 8; ++i)
            write((byte >> i) & 1);
    }
    bool read() {
        drive(true);
        wait(2 * us);
        drive(false);
        wait(10 * us);
        const bool value = level();  // A master samples within 15 us of the start of the slot
        wait(60 * us);
        return value;
    }
    std::uint8_t readByte() {
        std::uint8_t byte = 0;
        for (int i = 0; i < 8; ++i)
            byte = static_cast<std::uint8_t>(byte | (read() ? 1u << i : 0u));
        return byte;
    }
};

/// An I2C master on a device: SDA is open drain, so what the master drives and what the device pulls are ANDed.
struct I2c {
    I2cSlave& device;
    bool      scl{true}, sda{true};
    void      set(bool newScl, bool newSda) {
        scl = newScl;
        sda = newSda;
        device.bus(scl, sda && !device.pullsSda());
    }
    void start() {
        set(true, true);
        set(true, false);
        set(false, false);
    }
    void stop() {
        set(false, false);
        set(true, false);
        set(true, true);
    }
    /// A byte from the master; true when acknowledged.
    bool send(std::uint8_t value) {
        for (int i = 7; i >= 0; --i) {
            set(false, (value >> i) & 1);
            set(true, (value >> i) & 1);
        }
        set(false, true);
        set(true, true);
        const bool acknowledged = device.pullsSda();
        set(false, true);
        return acknowledged;
    }
    std::uint8_t receive(bool acknowledge) {
        std::uint8_t value = 0;
        set(false, true);
        for (int i = 7; i >= 0; --i) {
            set(true, true);
            value = static_cast<std::uint8_t>(value << 1 | (device.pullsSda() ? 0u : 1u));
            set(false, true);
        }
        set(false, !acknowledge);
        set(true, !acknowledge);
        set(false, true);
        return value;
    }
};
}  // namespace

const Scenario aShiftRegisterShiftsOnTheRisingEdgeOfItsClock{"A 74HC595 shifts on the rising edge of SRCLK, latches on RCLK and chains by QH'", {"circuit", "peripheral", "595"}, [] {
    given("a powered 74HC595", [&] {
        Register board;
        board.byte(0b1010'0101);
        then("the register holds the bits and the outputs have not moved until the latch", [&] {
            checkEqual(board.chip.shifted(), 0xA5);
            checkEqual(board.chip.latched(), 0x00);
        });
        board.latch();
        then("the latch copies the register to the outputs, QA being the last bit in", [&] {
            checkEqual(board.chip.latched(), 0xA5);
            check(board.chip.outputsEnabled());
        });
        when("OE goes high", [&] {
            board.oe = true;
            board.apply();
            then("the outputs are in high impedance and the latched value is kept", [&] {
                check(!board.chip.outputsEnabled());
                checkEqual(board.chip.latched(), 0xA5);
            });
        });
        when("SRCLR goes low", [&] {
            board.srclr = false;
            board.apply();
            then("the register clears at once but the outputs keep what was latched", [&] {
                checkEqual(board.chip.shifted(), 0x00);
                checkEqual(board.chip.latched(), 0xA5);
            });
            board.srclk = true;  // A clock edge while SRCLR is low shifts nothing
            board.ser   = true;
            board.apply();
            check(board.chip.shifted() == 0x00);
        });
    });
    given("two registers chained by QH'", [&] {
        Register first, second;
        // 16 bits in: the first register passes what falls out of its last stage to the second one
        const std::uint16_t word = 0xC3A5;
        for (int i = 15; i >= 0; --i) {
            const bool value = (word >> i) & 1;
            const bool carry = first.chip.serialOut();  // QH' before this clock
            second.ser       = carry;
            first.ser        = value;
            first.apply();
            second.apply();
            first.srclk = second.srclk = true;
            second.chip.lines(second.ser, true, false, false, true);  // Both see the same clock edge, the carry being the old QH'
            first.chip.lines(first.ser, true, false, false, true);
            first.srclk = second.srclk = false;
            first.apply();
            second.apply();
        }
        first.latch();
        second.latch();
        then("each register holds its byte of the word", [&] {
            checkEqual(first.chip.latched(), 0xA5);
            checkEqual(second.chip.latched(), 0xC3);
        });
    });
    given("an unpowered register", [&] {
        ShiftRegister595 chip;
        chip.lines(true, false, false, false, true);
        chip.lines(true, true, false, false, true);
        then("it shifts nothing and its outputs are off", [&] {
            checkEqual(chip.shifted(), 0x00);
            check(!chip.outputsEnabled());
        });
    });
}};

const Scenario aServoFollowsThePulseWidth{"A servo follows the width of the pulses at its finite speed and counts what is out of tolerance", {"circuit", "peripheral", "servo"}, [] {
    given("a powered servo with pulses of 1000, 1500 and 2000 us every 20 ms", [&] {
        for (const auto& [micros, expected] : {std::pair{1000.0, 45.0}, std::pair{1500.0, 90.0}, std::pair{2000.0, 135.0}}) {
            Servo servo;
            servo.power(true, 0);
            Pulses wire{servo};
            for (int i = 0; i < 60; ++i)  // 1.2 s: far more than the 0.45 s of 180 degrees
                wire.pulse(micros);
            then("the angle is the one of the pulse, within one degree", [&] {
                check(std::abs(servo.angle() - expected) < 1.0);
                check(std::abs(servo.pulse() - micros) < 0.01);
                checkEqual(servo.errors(), 0u);
            });
        }
    });
    given("a servo that is switched off for a second and on again", [&] {
        Servo servo;
        servo.power(true, 0);
        Pulses wire{servo};
        wire.pulse(1500);
        servo.power(false, wire.now);
        wire.now += 1.0;
        servo.power(true, wire.now);
        wire.pulse(1500);
        then("its first pulse after the power cycle is not judged against the last one before it", [&] { checkEqual(servo.errors(), 0u); });
    });
    given("a servo at 90 degrees asked for 135", [&] {
        Servo servo;
        servo.power(true, 0);
        Pulses wire{servo};
        wire.pulse(1500);
        wire.pulse(2000);
        const auto first = servo.angle();
        for (int i = 0; i < 4; ++i)
            wire.pulse(2000);
        then("it moves at 60 degrees in 0.12 s: 45 degrees take 0.09 s, not an instant", [&] {
            check(first < 135.0);
            check(servo.angle() < 135.0 + 1e-9);
        });
        for (int i = 0; i < 20; ++i)
            wire.pulse(2000);
        check(std::abs(servo.angle() - 135.0) < 0.01);
        checkEqual(servo.moving(), false);
    });
    given("pulses at the limits and outside them", [&] {
        Servo servo;
        servo.power(true, 0);
        Pulses wire{servo};
        wire.pulse(500);
        then("500 us is accepted: 0 degrees", [&] { checkEqual(servo.errors(), 0u); });
        wire.pulse(2500);
        checkEqual(servo.errors(), 0u);
        wire.pulse(400);
        then("a pulse under 500 us is counted and ignored", [&] {
            checkEqual(servo.errors(), 1u);
            check(std::abs(servo.target() - 180.0) < 0.01);
        });
        wire.pulse(2600);
        checkEqual(servo.errors(), 2u);
    });
    given("pulses that come too often or too rarely", [&] {
        Servo servo;
        servo.power(true, 0);
        Pulses wire{servo};
        wire.pulse(1500);
        wire.pulse(1500, 4 * ms);  // Period of 4 ms after this pulse: the next one is too close
        wire.pulse(1000);
        then("a period under 5 ms is counted and its pulse ignored", [&] {
            checkEqual(servo.errors(), 1u);
            check(std::abs(servo.target() - 90.0) < 0.01);
        });
        wire.pulse(1000, 50 * ms);
        wire.pulse(1000);
        then("a period over 30 ms is counted too", [&] { checkEqual(servo.errors(), 2u); });
        Servo tolerant;
        tolerant.power(true, 0);
        Pulses other{tolerant};
        other.pulse(1500, 5 * ms);
        other.pulse(1000, 30 * ms);
        other.pulse(2000, 20 * ms);
        then("5 ms and 30 ms are tolerated", [&] { checkEqual(tolerant.errors(), 0u); });
    });
    given("an unpowered servo", [&] {
        Servo servo;
        Pulses wire{servo};
        for (int i = 0; i < 40; ++i)
            wire.pulse(2000);
        then("the angle does not move and nothing is counted", [&] {
            check(std::abs(servo.angle() - 90.0) < 1e-9);
            checkEqual(servo.errors(), 0u);
            checkEqual(servo.powered(), false);
        });
    });
}};

const Scenario aStripRestoresAFrame{"A WS2812 strip restores a frame of eight colours exactly and counts the bits it refuses", {"circuit", "peripheral", "ws2812"}, [] {
    given("a strip of eight LEDs and a frame of eight colours", [&] {
        Ws2812Strip strip{8};
        strip.power(true);
        Wire wire{strip};
        const std::vector<Rgb> frame{{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}, {18, 52, 86}, {1, 2, 3}, {128, 64, 32}, {0, 0, 0}};
        for (const auto& colour : frame)
            wire.colour(colour.r, colour.g, colour.b);
        wire.reset();
        then("each LED shows its colour", [&] {
            for (std::size_t i = 0; i < frame.size(); ++i)
                check(strip.pixels()[i] == frame[i]);
            checkEqual(strip.frames(), 1u);
            checkEqual(strip.errors(), 0u);
        });
        then("white on every LED draws 36 mA each (12 mA a colour) plus the static current, as the supply sees it", [&] {
            Ws2812Strip white{8};
            white.power(true);
            Wire w{white};
            for (int i = 0; i < 8; ++i)
                w.colour(255, 255, 255);
            w.reset();
            check(std::abs(white.current() - (8 * 0.036 + 8 * 0.0006)) < 0.05 * 8 * 0.036);
        });
    });
    given("the limits of the high time", [&] {
        Ws2812Strip strip{1};
        strip.power(true);
        Wire wire{strip};
        for (const auto& [high, accepted] : {std::pair{0.20, true}, std::pair{0.41, true}, std::pair{0.64, true}, std::pair{1.00, true}}) {
            const auto before = strip.errors();
            wire.bit(false, high * us);
            check((strip.errors() == before) == accepted);
        }
        then("the four bounds of the data sheet are accepted", [&] { checkEqual(strip.errors(), 0u); });
        wire.bit(false, 0.50 * us);
        then("a high of 500 ns, between a zero and a one, is refused and counted", [&] { checkEqual(strip.errors(), 1u); });
        wire.bit(false, 0.15 * us);
        wire.bit(false, 1.10 * us);
        then("a high under 200 ns or over 1000 ns is refused too", [&] { checkEqual(strip.errors(), 3u); });
    });
    given("a complete frame with one ambiguous bit in it", [&] {
        Ws2812Strip strip{1};
        strip.power(true);
        Wire wire{strip};
        for (int i = 0; i < 24; ++i)
            wire.bit(true, (i == 2 ? 0.50 : 0.80) * us);
        wire.reset();
        then("only that bit is lost: one error, and the other 23 bits stay in place", [&] {
            checkEqual(strip.errors(), 1u);
            check(strip.pixels()[0] == (Rgb{0xFF, 0xDF, 0xFF}));
        });
    });
    given("a frame that stops inside an LED", [&] {
        Ws2812Strip strip{2};
        strip.power(true);
        Wire wire{strip};
        wire.colour(1, 2, 3);
        wire.byte(0xFF);  // 8 bits of the second LED
        wire.reset();
        then("the complete LED is shown, the cut one is counted", [&] {
            check(strip.pixels()[0] == Rgb{1, 2, 3});
            checkEqual(strip.errors(), 1u);
        });
    });
    given("two strips chained by DOUT", [&] {
        Ws2812Strip first{2}, second{2};
        first.power(true);
        second.power(true);
        double now = 0;
        const auto send = [&](bool value) {  // A bit to the first strip; the second one sees what DOUT repeats
            const auto width = value ? 0.70 * us : 0.35 * us;
            first.line(true, now);
            second.line(first.dout(), now);
            first.line(false, now + width);
            second.line(first.dout(), now + width);
            now += 1.25 * us;
        };
        const std::uint8_t colours[4][3] = {{10, 20, 30}, {40, 50, 60}, {70, 80, 90}, {100, 110, 120}};
        for (const auto& colour : colours)
            for (const auto channel : {colour[1], colour[0], colour[2]})
                for (int i = 7; i >= 0; --i)
                    send((channel >> i) & 1);
        now += 80 * us;
        first.advance(now);
        second.advance(now);
        then("the first strip keeps two colours and passes the others to the second one", [&] {
            check(first.pixels()[1] == Rgb{40, 50, 60});
            check(second.pixels()[0] == Rgb{70, 80, 90});
            check(second.pixels()[1] == Rgb{100, 110, 120});
        });
    });
}};

const Scenario aDs18b20AnswersOnAOneWireBus{"A DS18B20 answers on a 1-Wire bus: presence, ROM, conversion, scratchpad with its CRC", {"circuit", "peripheral", "ds18b20"}, [] {
    given("a powered DS18B20 at 21.5 C on a bus with a 4.7 kOhm pull-up", [&] {
        Ds18b20 device;
        device.power(true, 0);
        device.setTemperature(21.5);
        device.setRiseDelay(1.2 * 4700 * 50e-12);
        Master master{device};
        const bool present = master.reset();
        then("a reset of 480 us gets the presence pulse", [&] { check(present); });
        master.writeByte(0x33);  // Read ROM
        std::array<std::uint8_t, 8> rom{};
        for (auto& byte : rom)
            byte = master.readByte();
        then("Read ROM gives the family code 28h, the serial number and a valid CRC", [&] {
            checkEqual(rom[0], 0x28);
            checkEqual(rom[7], Ds18b20::crc8(rom.data(), 7));
            check(rom == device.rom());
        });
        master.reset();
        master.writeByte(0xCC);  // Skip ROM
        master.writeByte(0x44);  // Convert T
        const bool whileConverting = master.read();
        master.wait(0.8);
        const bool afterwards = master.read();
        then("the part reads zeros while it converts, then ones", [&] {
            check(!whileConverting);
            check(afterwards);
        });
        master.reset();
        master.writeByte(0xCC);
        master.writeByte(0xBE);  // Read scratchpad
        std::array<std::uint8_t, 9> pad{};
        for (auto& byte : pad)
            byte = master.readByte();
        then("the temperature is read back to 0.0625 C with a good CRC", [&] {
            const auto raw = static_cast<std::int16_t>(pad[1] << 8 | pad[0]);
            check(std::abs(raw / 16.0 - 21.5) <= 0.0625);
            checkEqual(pad[8], Ds18b20::crc8(pad.data(), 8));
            checkEqual(device.errors(), 0u);
        });
    });
    given("two devices on the bus and Match ROM", [&] {
        Ds18b20 first{0x0000'0000'0001ULL}, second{0x0000'0000'0002ULL};
        first.power(true, 0);
        second.power(true, 0);
        first.setTemperature(10);
        second.setTemperature(30);
        // The master sends the ROM of the second device
        Master one{first};
        const auto id = second.rom();
        one.reset();
        one.writeByte(0x55);
        for (const auto byte : id)
            one.writeByte(byte);
        one.writeByte(0x44);
        one.wait(0.8);
        then("only the addressed device converts: the first one does not answer to the function command", [&] {
            check(!first.converting(one.now));
            check(first.errors() == 0u);
        });
    });
    given("a bus without a pull-up resistor (the line stays low) or with a weak one", [&] {
        Ds18b20 device;
        device.power(true, 0);
        device.setRiseDelay(1.2 * 1e6 * 50e-12);  // 1 MOhm and 50 pF: 60 us to rise
        Master master{device};
        master.reset();
        master.writeByte(0xCC);
        master.writeByte(0xBE);
        std::array<std::uint8_t, 9> pad{};
        for (auto& byte : pad)
            byte = master.readByte();
        then("the slow rise is counted on every release and the data do not pass the CRC", [&] {
            check(device.errors() > 0u);
            check(pad[8] != Ds18b20::crc8(pad.data(), 8) || (pad[0] == 0 && pad[1] == 0));
        });
    });
    given("a ROM command that is not supported", [&] {
        Ds18b20 device;
        device.power(true, 0);
        Master master{device};
        master.reset();
        master.writeByte(0xF0);  // Search ROM
        then("it is refused and counted", [&] { checkEqual(device.errors(), 1u); });
    });
    given("a reset pulse that is too short", [&] {
        Ds18b20 device;
        device.power(true, 0);
        Master master{device};
        const bool present = master.reset(300 * us);
        then("no presence pulse answers", [&] { check(!present); });
    });
    given("a write slot whose low lasts 30 us", [&] {
        Ds18b20 device;
        device.power(true, 0);
        Master master{device};
        master.reset();
        master.drive(true);
        master.wait(30 * us);
        master.drive(false);
        master.wait(100 * us);
        then("it is neither a one nor a zero: counted", [&] { checkEqual(device.errors(), 1u); });
    });
}};

const Scenario aDs18b20HoldsTheSlotsOfItsDataSheet{"A DS18B20 counts what a master does faster than its data sheet allows", {"circuit", "peripheral", "ds18b20", "tolerance"}, [] {
    // The low and then the high of one slot, in microseconds, repeated eight times after a reset: a Skip ROM of ones and zeros.
    const auto slots = [](double lowTime, double highTime) {
        Ds18b20 device;
        device.power(true, 0);
        Master master{device};
        master.reset();
        for (int i = 0; i < 2; ++i) {
            master.drive(true);
            master.wait(lowTime * us);
            master.drive(false);
            master.wait(highTime * us);
        }
        return device.errors();
    };
    given("slots at the limits of tSLOT, tREC and the shortest low", [&] {
        then("60 us slots with 1 us of recovery pass", [&] {
            checkEqual(slots(1, 59), 0u);
            checkEqual(slots(60, 1), 0u);
        });
        then("a slot of 59 us is counted", [&] { checkEqual(slots(5, 54), 1u); });
        then("a recovery of 0.5 us is counted", [&] { checkEqual(slots(70, 0.5), 1u); });
        then("a low of 0.5 us is counted", [&] { checkEqual(slots(0.5, 70), 2u); });
    });
    given("a slot started less than 480 us after the release of the reset", [&] {
        Ds18b20 device;
        device.power(true, 0);
        Master master{device};
        master.drive(true);
        master.wait(480 * us);
        master.drive(false);
        master.wait(300 * us);  // The presence pulse is over, tRSTH is not
        master.write(true);
        then("it is counted", [&] { checkEqual(device.errors(), 1u); });
    });
    given("TH, TL and a configuration byte of 00h written to the scratchpad", [&] {
        Ds18b20 device;
        device.power(true, 0);
        Master master{device};
        const auto scratchpad = [&] {
            master.reset();
            master.writeByte(0xCC);
            master.writeByte(0xBE);
            std::array<std::uint8_t, 5> pad{};
            for (auto& byte : pad)
                byte = master.readByte();
            return pad;
        };
        master.reset();
        master.writeByte(0xCC);
        master.writeByte(0x4E);
        for (const auto byte : std::array<std::uint8_t, 3>{0x20, 0x10, 0x00})
            master.writeByte(byte);
        const auto written = scratchpad();
        device.power(false, master.now);
        device.power(true, master.now);
        const auto restarted = scratchpad();
        then("only the two resolution bits of the configuration can be written", [&] {
            checkEqual(written[2], 0x20);
            checkEqual(written[3], 0x10);
            checkEqual(written[4], 0x1F);
        });
        then("without Copy Scratchpad, the EEPROM values come back at the next power on", [&] {
            checkEqual(restarted[2], 0x4B);
            checkEqual(restarted[3], 0x46);
            checkEqual(restarted[4], 0x7F);
        });
    });
}};

const Scenario anLm75AnswersOnAnI2cBus{"An LM75 answers at its address on an I2C bus, with a pointer register and a temperature on two bytes", {"circuit", "peripheral", "lm75"}, [] {
    given("two sensors at different addresses on the same bus at 21.5 C and -10 C", [&] {
        Lm75 warm{0}, cold{1};
        warm.power(true);
        cold.power(true);
        warm.setTemperature(21.5);
        cold.setTemperature(-10);
        then("the address is 0x48 plus A2A1A0", [&] {
            checkEqual(warm.address(), 0x48);
            checkEqual(cold.address(), 0x49);
        });
        const auto readTemperature = [&](Lm75& device, std::uint8_t address) {
            I2c master{device};
            master.start();
            const bool wrote = master.send(static_cast<std::uint8_t>(address << 1));
            master.send(0x00);  // The pointer: the temperature
            master.start();
            const bool acknowledged = master.send(static_cast<std::uint8_t>(address << 1 | 1));
            const auto msb = master.receive(true);
            const auto lsb = master.receive(false);
            master.stop();
            check(wrote && acknowledged);
            return static_cast<std::int16_t>(static_cast<std::uint16_t>(msb << 8 | lsb)) / 128 / 2.0;
        };
        then("each one gives its own temperature in 0.5 C steps", [&] {
            check(std::abs(readTemperature(warm, 0x48) - 21.5) < 0.01);
            check(std::abs(readTemperature(cold, 0x49) + 10.0) < 0.01);
        });
        I2c         other{cold};
        other.start();
        const bool answered = other.send(0x48 << 1);
        then("a device does not answer the address of the other one", [&] { check(!answered); });
    });
    given("a pointer that is not a register", [&] {
        Lm75 device{0};
        device.power(true);
        I2c master{device};
        master.start();
        master.send(0x48 << 1);
        const bool acknowledged = master.send(0x07);
        master.stop();
        then("the byte is not acknowledged and counted", [&] {
            check(!acknowledged);
            checkEqual(device.errors(), 1u);
        });
    });
    given("the configuration register", [&] {
        Lm75 device{0};
        device.power(true);
        I2c master{device};
        master.start();
        master.send(0x48 << 1);
        master.send(0x01);
        master.send(0x05);
        master.stop();
        then("it keeps the byte written", [&] { checkEqual(device.configuration(), 0x05); });
    });
    given("the limit registers THYST and TOS", [&] {
        Lm75 device{0};
        device.power(true);
        const auto readWord = [&](std::uint8_t pointer) {
            I2c master{device};
            master.start();
            master.send(0x48 << 1);
            master.send(pointer);
            master.start();
            master.send(0x48 << 1 | 1);
            const auto msb = master.receive(true);
            const auto lsb = master.receive(false);
            master.stop();
            return static_cast<std::int16_t>(static_cast<std::uint16_t>(msb << 8 | lsb)) / 128 / 2.0;
        };
        then("they hold 75 and 80 degrees at power on", [&] {
            check(std::abs(readWord(2) - 75.0) < 0.01);
            check(std::abs(readWord(3) - 80.0) < 0.01);
        });
        I2c master{device};
        master.start();
        master.send(0x48 << 1);
        master.send(0x03);
        master.send(0x19);  // 25 degrees
        master.send(0x80);  // plus a half
        master.stop();
        then("TOS reads back what was written, THYST is unchanged", [&] {
            check(std::abs(readWord(3) - 25.5) < 0.01);
            check(std::abs(readWord(2) - 75.0) < 0.01);
        });
        device.power(false);
        device.power(true);
        then("a power cycle brings the limits back to their values at power on", [&] { check(std::abs(readWord(3) - 80.0) < 0.01); });
    });
    given("an unpowered sensor", [&] {
        Lm75 device{0};
        I2c master{device};
        master.start();
        const bool answered = master.send(0x48 << 1);
        then("it does not answer", [&] { check(!answered); });
    });
}};

const Scenario theLimitsOfTheTimingsAreHeld{"The limits of the 1-Wire slots, the speed of a servo and the clock of an LM75 are held to", {"circuit", "peripheral", "tolerance"}, [] {
    given("a DS18B20 given write slots at the limits and lows between a slot and a reset", [&] {
        Ds18b20 device;
        device.power(true, 0);
        Master master{device};
        master.reset();
        const auto low = [&](double seconds) {
            master.drive(true);
            master.wait(seconds);
            master.drive(false);
            master.wait(80 * us);
        };
        for (const double length : {1.0, 15.0, 60.0, 120.0})  // Four bits of a ROM command, each at a limit
            low(length * us);
        then("1, 15, 60 and 120 us are slots", [&] { checkEqual(device.errors(), 0u); });
        low(121 * us);
        low(479 * us);
        then("121 and 479 us are neither a slot nor a reset: counted", [&] { checkEqual(device.errors(), 2u); });
    });
    given("a servo of 0.12 s for 60 degrees, at 90 degrees, given a pulse for 135", [&] {
        Servo servo;
        servo.power(true, 0);
        servo.signal(true, 0);
        servo.signal(false, 2000 * us);
        const double asked = 2000 * us;
        servo.advance(asked + 0.080);
        then("after 80 ms the horn is on its way", [&] { check(servo.angle() < 135.0 - 0.5); });
        servo.advance(asked + 0.0901);
        then("after 90 ms, the time of 45 degrees, it is there", [&] { check(std::abs(servo.angle() - 135.0) < 0.1); });
    });
    given("an LM75 addressed with SCL at 400 kHz, then faster", [&] {
        const auto address = [](Lm75& device, double period) {
            double     now = 0;
            bool       sda = true;
            const auto set = [&](bool scl, bool data) {
                sda = data;
                device.bus(scl, sda && !device.pullsSda(), now);
                now += period / 2;
            };
            set(true, true);
            set(true, false);
            set(false, false);
            for (int bit = 7; bit >= 0; --bit) {
                set(false, ((0x48 << 1) >> bit) & 1);
                set(true, ((0x48 << 1) >> bit) & 1);
            }
            set(false, true);
            set(true, true);
            return device.pullsSda();
        };
        Lm75 nominal{0}, fast{0};
        nominal.power(true);
        fast.power(true);
        then("it acknowledges at 400 kHz and counts nothing", [&] {
            check(address(nominal, 2.5 * us));
            checkEqual(nominal.errors(), 0u);
        });
        then("a clock of 1 MHz is not acknowledged and counted", [&] {
            check(!address(fast, 1 * us));
            check(fast.errors() > 0u);
        });
    });
}};
