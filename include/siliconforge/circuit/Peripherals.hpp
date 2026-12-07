#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

/// The peripherals that speak a protocol (#133): a shift register, a hobby servo, an addressable LED strip, a 1-Wire
/// thermometer and an I2C one. Each one is a state machine on the levels of its wires, with their dates in simulated
/// seconds (the model gives it the date of the cycle of every edge, #73): it knows nothing of the solver, so that a test
/// drives it by hand with a timing diagram, and what is out of tolerance is counted in `errors()` instead of being guessed.
///
/// The data sheets that fix the timings are cited where the numbers are.
namespace siliconforge::circuit {

/// A 74HC595 8-bit shift register with output latches (Nexperia / TI data sheet, "Functional description" and the
/// function table): SER is shifted into the register on the rising edge of SRCLK, the register is copied to the storage
/// on the rising edge of RCLK, SRCLR low clears the register (not the storage) at once, OE high puts the outputs in
/// high impedance. QH' is the last stage of the register, to chain a second device. When both clocks rise together the
/// storage takes the register as it was before the shift (the register is one clock ahead of the storage).
class ShiftRegister595 {
public:
    void power(bool on);
    /// The levels of the five inputs now; the edges since the previous call are acted on.
    void lines(bool ser, bool srclk, bool rclk, bool oe, bool srclr);

    [[nodiscard]] std::uint8_t shifted() const noexcept { return shift; }    ///< The shift register: bit 7 is QH'.
    [[nodiscard]] std::uint8_t latched() const noexcept { return storage; }  ///< The storage register: QA is bit 0.
    [[nodiscard]] bool         outputsEnabled() const noexcept { return supplied && !outputsOff; }
    [[nodiscard]] bool         serialOut() const noexcept { return supplied && (shift & 0x80); }
    [[nodiscard]] std::size_t  shifts() const noexcept { return shiftCount; }
    [[nodiscard]] std::size_t  latches() const noexcept { return latchCount; }

private:
    bool         supplied{false};
    bool         lastClock{false}, lastLatch{false};
    bool         outputsOff{false};
    std::uint8_t shift{0}, storage{0};
    std::size_t  shiftCount{0}, latchCount{0};
};

/// A hobby servo (SG90 class): the width of the pulse on its signal wire sets the angle, 1500 us the middle. The pulse is
/// measured from the rising to the falling edge: 500 to 2500 us is accepted and gives 0 to 180 degrees, anything else is
/// counted and ignored. The period between two pulses (20 ms) is tolerated from 5 to 30 ms, outside it the pulse is
/// counted and ignored. The horn moves towards the target at a finite speed (seconds for 60 degrees, 0.12 for an SG90 at
/// 4.8 V (SG90 data sheet: 0.12 s per 60 degrees at 4.8 V)) and never moves unpowered.
class Servo {
public:
    explicit Servo(double secondsPer60Degrees = 0.12) : pace(secondsPer60Degrees) {}

    void power(bool on, double now);
    /// The signal level at the date `now`.
    void signal(bool high, double now);
    /// The horn moves for the time that passed since the previous call.
    void advance(double now);

    [[nodiscard]] double      angle() const noexcept { return position; }  ///< Degrees.
    [[nodiscard]] double      target() const noexcept { return aimed; }    ///< Degrees, from the last valid pulse.
    [[nodiscard]] double      pulse() const noexcept { return width; }     ///< Microseconds, the last valid pulse (0 before any).
    [[nodiscard]] bool        powered() const noexcept { return supplied; }
    [[nodiscard]] bool        moving() const noexcept { return supplied && position != aimed; }
    [[nodiscard]] std::size_t errors() const noexcept { return rejected; }
    [[nodiscard]] std::size_t pulses() const noexcept { return accepted; }

private:
    double      pace;
    bool        supplied{false};
    bool        level{false};
    double      riseAt{0}, lastRise{-1};
    double      lastAdvance{0};
    bool        periodBad{false};
    double      position{90}, aimed{90}, width{0};
    std::size_t rejected{0}, accepted{0};
};

struct Rgb {
    std::uint8_t r{0}, g{0}, b{0};
    [[nodiscard]] bool operator==(const Rgb&) const = default;
};

/// A strip of WS2812B LEDs on one wire (data sheet of the XL-5050RGBC-WS2812B-S, "Signal transmission definition" and its
/// note a): a bit is a pulse whose high time is 0.20 to 0.41 us for a zero and 0.64 to 1.00 us for a one; a low longer
/// than 80 us (the minimum of the reset code) latches the frame. Each LED takes 24 bits (green, red, blue, most significant first) and passes the bits
/// that follow to DOUT, as the next strip of a chain receives them. A high time between the two ranges (0.41 to 0.64 us)
/// is ambiguous: the bit is refused and counted. A frame that stops inside an LED is counted too.
class Ws2812Strip {
public:
    explicit Ws2812Strip(unsigned ledCount = 8) : count(ledCount), shown(ledCount), received(ledCount) {}

    void power(bool on);
    void line(bool din, double now);
    /// Latches the frame when the line was low for 80 us by `now`.
    void advance(double now);
    /// When the next latch is due (to wake the model), if a frame is under way.
    [[nodiscard]] std::optional<double> wake() const;

    [[nodiscard]] const std::vector<Rgb>& pixels() const noexcept { return shown; }
    [[nodiscard]] bool                    dout() const noexcept { return supplied && forwarding && level; }
    [[nodiscard]] std::size_t             errors() const noexcept { return refused; }
    [[nodiscard]] std::size_t             frames() const noexcept { return latched; }
    /// The supply current: 0.6 mA of static current per LED and 12 mA per colour at full level (36 mA per white LED).
    [[nodiscard]] double current() const;

private:
    unsigned         count;
    bool             supplied{false};
    bool             level{false}, forwarding{false};
    double           edgeAt{0};
    bool             inFrame{false};
    std::size_t      bits{0}, refused{0}, latched{0};
    std::vector<Rgb> shown, received;
};

/// The I2C engine of a slave: START, repeated START and STOP anywhere, the 7-bit address, the acknowledge, the bytes in
/// both directions. A device derives from it and says what an address and a byte mean. Same state machine as the PCF8574
/// of the LCD backpack, in a form that carries registers.
class I2cSlave {
public:
    virtual ~I2cSlave() = default;
    void power(bool on);
    /// The levels of SCL and SDA now (true: high); an edge since the previous call is acted on. `now` is the date in
    /// simulated seconds, negative when the test has no clock: with a date, a clock faster than `minimumPeriod` is refused.
    void bus(bool scl, bool sda, double now = -1);
    /// Whether the device pulls SDA low now (an acknowledge, or a zero it sends).
    [[nodiscard]] bool        pullsSda() const noexcept { return pulling; }
    [[nodiscard]] std::size_t errors() const noexcept { return refused; }
    [[nodiscard]] std::size_t transfers() const noexcept { return frames; }

protected:
    virtual bool         answers(std::uint8_t address) const = 0;
    virtual void         started() {}                      ///< A START or a repeated START: the next byte is an address.
    virtual bool         written(std::uint8_t value) = 0;  ///< A byte from the master: false refuses it (not acknowledged).
    virtual std::uint8_t read() = 0;                       ///< The next byte to send.
    bool                 supplied{false};
    double               minimumPeriod{0};  ///< Of SCL, in seconds; 0: not checked.

private:
    enum class State { Idle, Address, Write, Read };
    bool         lastScl{true}, lastSda{true};
    double       lastRise{-1};
    State        state{State::Idle};
    unsigned     bits{0};
    std::uint8_t shiftIn{0};
    bool         acknowledging{false}, masterAcked{false};
    std::uint8_t outgoing{0};
    bool         pulling{false};
    std::size_t  refused{0}, frames{0};
};

/// An LM75 (NXP / TI data sheet, "Register set" and "Serial bus interface"): an I2C temperature sensor at 0x48 plus
/// A2A1A0. A write sets the pointer register (0 temperature, 1 configuration, 2 THYST, 3 TOS); the temperature is read as
/// two bytes, the 9-bit two's complement value (0.5 degree steps) left-aligned in 16 bits. A pointer above 3 is not
/// acknowledged and counted.
class Lm75 : public I2cSlave {
public:
    explicit Lm75(std::uint8_t a210 = 0) : base(static_cast<std::uint8_t>(0x48 | (a210 & 7))) {
        minimumPeriod = 2.5e-6;  // TI SNIS153D, I2C timing: SCL period of 2.5 us at least (400 kHz)
    }
    /// The registers are volatile: they come back to their values at power on when the supply returns.
    void                       power(bool on) {
        if (on && !supplied) {
            pointer = config = 0;
            limits[0] = 0x4B00;
            limits[1] = 0x5000;
        }
        I2cSlave::power(on);
    }
    void                       setAddressPins(std::uint8_t a210) { base = static_cast<std::uint8_t>(0x48 | (a210 & 7)); }
    void                       setTemperature(double celsius) { degrees = celsius; }
    [[nodiscard]] double       temperature() const noexcept { return degrees; }
    [[nodiscard]] std::uint8_t address() const noexcept { return base; }
    [[nodiscard]] std::uint8_t configuration() const noexcept { return config; }

protected:
    bool         answers(std::uint8_t address) const override { return supplied && address == base; }
    void         started() override { phase = 0; }
    bool         written(std::uint8_t value) override;
    std::uint8_t read() override;

private:
    std::uint8_t base;
    double       degrees{25};
    std::uint8_t pointer{0}, config{0};
    std::uint16_t limits[2]{0x4B00, 0x5000};  ///< THYST (75 degrees) and TOS (80), as the 9 bits left-aligned in 16, kept so that they read back what was written.
    unsigned     phase{0};  ///< Bytes written since the START.
    unsigned     sent{0};   ///< Bytes sent since the pointer was set.
};

/// A DS18B20 on a 1-Wire bus (Maxim data sheet, "AC Electrical Characteristics" for tRSTL, tPDHIGH, tPDLOW, tLOW0, tLOW1, tRDV and
/// tCONV, Figure 15 to 17 for the slots, "ROM Commands" and "DS18B20 Function Commands", "CRC Generation"; all checked against it):
/// reset pulse of at least 480 us, then a presence pulse 15 to 60 us after the release, 60 to 240 us long; ROM commands
/// Read ROM 33h, Match ROM 55h, Skip ROM CCh; function commands Convert T 44h, Write Scratchpad 4Eh, Read Scratchpad
/// BEh. A write slot is a low of 1 to 15 us (a one) or 60 to 120 us (a zero), sampled 15 to 60 us after the falling edge
/// (30 us here); a read slot is started by a low of at least 1 us and the device holds the line low (a zero) for 45 us
/// or releases it (a one). The conversion lasts 750 ms at 12 bits and the part reads zeros meanwhile. The scratchpad ends
/// with a CRC. Counted in `errors()`: a write slot whose low lasts 15 to 60 us (ambiguous), a low under 1 us, a low of 120
/// to 480 us, a slot started less than 60 us after the previous one (tSLOT), with less than 1 us at high before it (tREC)
/// or less than 480 us after a reset pulse (tRSTH), and a command that is not supported. TH, TL and the configuration
/// come back to the values of the EEPROM at power on ("Memory").
///
/// The line is open drain with a pull-up: the device sees the level that the bus has, which rises with the time constant
/// of the pull-up and the capacitance of the bus (`setRiseDelay`). A release that takes longer than the 15 us of a slot
/// is counted, and the device sees the slow rise: with a pull-up that is too weak the reads fail.
class Ds18b20 {
public:
    explicit Ds18b20(std::uint64_t serial = 0x0000'0123'4567ULL);

    void power(bool on, double now);
    /// The level the bus has now, apart from what this device holds low itself.
    void line(bool high, double now);
    /// Acts on what is due by `now` (a sample, the end of a pulse it held, a rise that completed).
    void advance(double now);
    [[nodiscard]] bool pullsLow(double now) const;
    /// The level the bus has for the others at `now`: high when nothing holds it low, this device included, and the pull-up
    /// had the time to raise it.
    [[nodiscard]] bool busHigh(double now) const { return supplied && effective(now) && !pullsLow(now); }
    /// The date of the next change this device makes by itself after `now`, if any.
    [[nodiscard]] std::optional<double> wake(double now) const;
    void                                setRiseDelay(double seconds) { riseDelay = seconds; }

    void                       setTemperature(double celsius) { degrees = celsius; }
    [[nodiscard]] double       temperature() const noexcept { return degrees; }
    [[nodiscard]] std::size_t  errors() const noexcept { return refused; }
    [[nodiscard]] std::size_t  resets() const noexcept { return resetCount; }
    [[nodiscard]] bool         converting(double now) const noexcept { return supplied && now < conversionEnd; }
    [[nodiscard]] const std::array<std::uint8_t, 8>& rom() const noexcept { return romId; }
    [[nodiscard]] static std::uint8_t                crc8(const std::uint8_t* data, std::size_t length);

private:
    enum class Phase { Idle, RomCommand, MatchRom, FunctionCommand, WriteScratchpad, Poll, SendRom, SendScratchpad };
    [[nodiscard]] bool         effective(double now) const;
    void                       edge(bool high, double at);
    void                       sample();
    void                       bit(bool value);
    void                       byteDone(std::uint8_t value, double at);
    void                       finishConversion();
    [[nodiscard]] bool         expectsWrite() const;
    [[nodiscard]] bool         expectsRead() const;
    [[nodiscard]] std::uint8_t outgoingBit(double at) const;

    bool         supplied{false};
    double       riseDelay{0};
    bool         raw{true};         ///< The level of the bus as given.
    double       rawAt{0};          ///< When it last changed.
    bool         seen{true};        ///< The level as the device sees it, once the rise took its time.
    double       seenAt{0};
    double       fellAt{-1};
    double       slotAt{-1}, recoveredAt{-1}, resetEndedAt{-1};  ///< For tSLOT, tREC and tRSTH.
    bool         sampling{false};
    bool         writeSlot{false};  ///< The low under way started a write slot.
    double       sampleAt{0};
    double       presenceFrom{0}, presenceTo{0};
    double       holdFrom{0}, holdUntil{0};
    Phase        phase{Phase::Idle};
    std::uint8_t shiftIn{0};
    unsigned     got{0};
    std::array<std::uint8_t, 8> romId{};
    unsigned     romBits{0};
    bool         romMatches{true};
    std::array<std::uint8_t, 9> scratchpad{};
    unsigned     position{0};  ///< The bit (read) or byte (write) of the transfer under way.
    double       degrees{25};
    double       conversionEnd{0};
    bool         pending{false};  ///< A conversion that the scratchpad has not taken yet.
    std::size_t  refused{0}, resetCount{0};
};

}  // namespace siliconforge::circuit
