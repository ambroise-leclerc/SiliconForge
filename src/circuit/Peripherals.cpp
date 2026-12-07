#include <siliconforge/circuit/Peripherals.hpp>

#include <algorithm>
#include <cmath>

namespace siliconforge::circuit {

namespace {
constexpr double us = 1e-6;
}

// 74HC595 ------------------------------------------------------------------------------------------------------------

void ShiftRegister595::power(bool on) {
    if (on == supplied)
        return;
    supplied = on;
    shift = storage = 0;
    lastClock = lastLatch = false;
}

void ShiftRegister595::lines(bool ser, bool srclk, bool rclk, bool oe, bool srclr) {
    if (supplied) {
        outputsOff = oe;
        if (!srclr)
            shift = 0;  // Asynchronous clear of the shift register, not of the storage
        if (rclk && !lastLatch) {  // The storage takes the register as it was before this clock's shift
            storage = shift;
            ++latchCount;
        }
        if (srclk && !lastClock && srclr) {
            shift = static_cast<std::uint8_t>(shift << 1 | (ser ? 1u : 0u));
            ++shiftCount;
        }
    }
    lastClock = srclk;
    lastLatch = rclk;
}

// Servo --------------------------------------------------------------------------------------------------------------

void Servo::power(bool on, double now) {
    advance(now);
    if (on && !supplied) {  // A part that was off has no memory of the pulses before
        lastRise  = -1;
        periodBad = false;
    }
    supplied = on;
    if (on)
        lastAdvance = now;
}

void Servo::advance(double now) {
    const auto elapsed = now - lastAdvance;
    lastAdvance        = std::max(lastAdvance, now);
    if (!supplied || elapsed <= 0)
        return;
    const auto reach = elapsed * 60.0 / pace;  // Degrees moved
    position         = position < aimed ? std::min(aimed, position + reach) : std::max(aimed, position - reach);
}

void Servo::signal(bool high, double now) {
    advance(now);
    if (high == level)
        return;
    level = high;
    if (high) {
        const auto period = lastRise < 0 ? 0.020 : now - lastRise;
        periodBad         = period < 0.005 || period > 0.030;  // 20 ms nominal, 5 to 30 ms tolerated
        lastRise          = now;
        riseAt            = now;
        if (periodBad && supplied)
            ++rejected;
        return;
    }
    if (!supplied)
        return;
    if (periodBad) {  // Already counted at the rising edge
        periodBad = false;
        return;
    }
    const auto micros = (now - riseAt) / us;
    if (micros < 500.0 || micros > 2500.0) {
        ++rejected;
        return;
    }
    aimed = (micros - 500.0) / 2000.0 * 180.0;
    width = micros;
    ++accepted;
}

// WS2812 -------------------------------------------------------------------------------------------------------------

void Ws2812Strip::power(bool on) {
    if (on == supplied)
        return;
    supplied = on;
    std::fill(shown.begin(), shown.end(), Rgb{});
    std::fill(received.begin(), received.end(), Rgb{});  // A real part loses its shift register with its supply
    bits = 0;
    inFrame = forwarding = false;
}

void Ws2812Strip::line(bool din, double now) {
    if (!supplied || din == level) {
        level = supplied ? din : false;
        return;
    }
    if (din) {  // The start of a bit
        if (inFrame && now - edgeAt >= 80 * us)
            advance(now);
        forwarding = bits >= static_cast<std::size_t>(count) * 24;
        inFrame    = true;
        level      = true;
        edgeAt     = now;
        return;
    }
    // The end of the high time says the bit
    const auto high = now - edgeAt;
    level           = false;
    edgeAt          = now;
    if (forwarding) {
        ++bits;
        return;
    }
    int value = -1;
    constexpr auto slack = 1e-12;  // Dates are rounded to cycles; the bounds of the data sheet are inclusive
    if (high >= 0.20 * us - slack && high <= 0.41 * us + slack)
        value = 0;
    else if (high >= 0.64 * us - slack && high <= 1.00 * us + slack)
        value = 1;
    else
        ++refused;  // Ambiguous or out of range: the bit is refused
    if (value < 0) {
        ++bits;  // The bit still takes its place in the frame: the next ones stay where they belong, only this one is not written
        return;
    }
    const auto pixel = bits / 24, position = bits % 24;  // Green, red, blue; most significant bit first
    auto&      target = received[pixel];
    auto&      channel = position < 8 ? target.g : position < 16 ? target.r : target.b;
    const auto mask    = static_cast<std::uint8_t>(0x80u >> (position % 8));
    channel            = static_cast<std::uint8_t>(value ? (channel | mask) : (channel & ~mask));
    ++bits;
}

void Ws2812Strip::advance(double now) {
    if (!supplied || !inFrame || level || now - edgeAt < 80 * us)
        return;
    const auto own = std::min<std::size_t>(bits / 24, count);
    for (std::size_t i = 0; i < own; ++i)
        shown[i] = received[i];
    if (bits < static_cast<std::size_t>(count) * 24 && bits % 24 != 0)
        ++refused;  // The frame stopped inside an LED
    ++latched;
    bits = 0;
    inFrame = forwarding = false;
}

std::optional<double> Ws2812Strip::wake() const {
    if (supplied && inFrame && !level)
        return edgeAt + 80 * us;
    return std::nullopt;
}

double Ws2812Strip::current() const {
    if (!supplied)
        return 0;
    double amperes = 0.0006 * count;  // Static current of each LED (XL-5050RGBC-WS2812B-S, electrical parameters)
    for (const auto& pixel : shown)
        amperes += (pixel.r + pixel.g + pixel.b) / 255.0 * 0.012;  // Constant current of 12 mA per colour
    return amperes;
}

// I2C slave ----------------------------------------------------------------------------------------------------------

void I2cSlave::power(bool on) {
    if (on == supplied)
        return;
    supplied      = on;
    state         = State::Idle;
    acknowledging = pulling = false;
    lastScl = lastSda = true;
}

void I2cSlave::bus(bool scl, bool sda, double now) {
    if (!supplied) {
        lastScl = scl;
        lastSda = sda;
        return;
    }
    if (scl && !lastScl && now >= 0) {
        // Dates are rounded to cycles: a nanosecond of slack. Only a transfer under way for this device or being addressed.
        if (state != State::Idle && lastRise >= 0 && minimumPeriod > 0 && now > lastRise && now - lastRise < minimumPeriod - 1e-9) {
            ++refused;
            state         = State::Idle;
            acknowledging = pulling = false;
        }
        lastRise = now;
    }
    const auto send = [&](unsigned bit) { pulling = ((outgoing >> bit) & 1u) == 0; };  // A one is SDA released
    if (scl && lastScl && sda != lastSda) {
        // SDA moving while SCL is high: START (falling) or STOP (rising), whatever was under way.
        acknowledging = pulling = false;
        bits = 0;
        shiftIn = 0;
        state   = sda ? State::Idle : State::Address;
        if (!sda)
            started();
    } else if (scl && !lastScl) {
        if ((state == State::Address || state == State::Write) && !acknowledging && bits < 8) {
            shiftIn = static_cast<std::uint8_t>(shiftIn << 1 | (sda ? 1u : 0u));
            ++bits;
        } else if (state == State::Read && bits == 8) {
            masterAcked = !sda;
        }
    } else if (!scl && lastScl) {
        if (acknowledging) {  // The end of this device's acknowledge
            acknowledging = pulling = false;
            bits    = 0;
            shiftIn = 0;
            if (state == State::Read) {
                outgoing = read();
                send(7);
            }
        } else if (state == State::Address && bits == 8) {
            if (answers(static_cast<std::uint8_t>(shiftIn >> 1))) {
                acknowledging = pulling = true;
                state                   = (shiftIn & 1) ? State::Read : State::Write;
                ++frames;
            } else {
                state = State::Idle;  // Another device: wait for the next START
            }
        } else if (state == State::Write && bits == 8) {
            if (written(shiftIn)) {
                acknowledging = pulling = true;
            } else {  // Not acknowledged: counted, and the device waits for the next START
                ++refused;
                state   = State::Idle;
                bits    = 0;
                shiftIn = 0;
            }
        } else if (state == State::Read) {
            if (bits < 8) {
                ++bits;
                if (bits < 8)
                    send(7 - bits);
                else
                    pulling = false;  // The master acknowledges, or not
            } else if (masterAcked) {
                outgoing = read();
                bits     = 0;
                send(7);
            } else {
                state   = State::Idle;
                pulling = false;
            }
        }
    }
    lastScl = scl;
    lastSda = sda;
}

// LM75 ---------------------------------------------------------------------------------------------------------------

bool Lm75::written(std::uint8_t value) {
    if (phase == 0) {
        if (value > 3)
            return false;  // Not a register
        pointer = value;
        sent    = 0;
        ++phase;
        return true;
    }
    if (pointer == 1)
        config = value;
    else if (pointer >= 2 && phase <= 2) {  // THYST or TOS: two bytes, the high one first; only the 9 upper bits are kept
        auto& word = limits[pointer - 2];
        word       = phase == 1 ? static_cast<std::uint16_t>((word & 0x00FF) | (value << 8)) : static_cast<std::uint16_t>((word & 0xFF00) | (value & 0x80));
    }
    ++phase;
    return true;
}

std::uint8_t Lm75::read() {
    const auto word = [](double celsius) {
        const auto halves = std::clamp<long>(std::lround(celsius * 2.0), -110, 250);
        return static_cast<std::uint16_t>((static_cast<unsigned long>(halves) & 0x1FFu) << 7);
    };
    if (pointer == 1)
        return config;
    const auto value = pointer == 0 ? word(degrees) : limits[pointer - 2];
    return static_cast<std::uint8_t>(sent++ % 2 == 0 ? value >> 8 : value & 0xFF);
}

// DS18B20 ------------------------------------------------------------------------------------------------------------

std::uint8_t Ds18b20::crc8(const std::uint8_t* data, std::size_t length) {
    std::uint8_t crc = 0;
    for (std::size_t i = 0; i < length; ++i) {
        auto byte = data[i];
        for (int bit = 0; bit < 8; ++bit) {
            const auto mix = static_cast<std::uint8_t>((crc ^ byte) & 1u);
            crc            = static_cast<std::uint8_t>(crc >> 1);
            if (mix)
                crc ^= 0x8C;
            byte = static_cast<std::uint8_t>(byte >> 1);
        }
    }
    return crc;
}

Ds18b20::Ds18b20(std::uint64_t serial) {
    romId[0] = 0x28;  // Family code of the DS18B20
    for (int i = 0; i < 6; ++i)
        romId[static_cast<std::size_t>(1 + i)] = static_cast<std::uint8_t>(serial >> (8 * i));
    romId[7] = crc8(romId.data(), 7);
    scratchpad = {0x50, 0x05, 0x4B, 0x46, 0x7F, 0xFF, 0x0C, 0x10, 0};  // 85 C at power on, 12 bits
    rawAt = -1.0;
}

bool Ds18b20::effective(double now) const { return raw && now - rawAt >= riseDelay; }

void Ds18b20::power(bool on, double now) {
    advance(now);
    if (on == supplied)
        return;
    supplied = on;
    if (on) {  // The temperature bytes of the scratchpad are volatile: 85 degrees at power on
        scratchpad[0] = 0x50;
        scratchpad[1] = 0x05;
        // TH, TL and the configuration are reloaded from the EEPROM, which keeps its values: Copy Scratchpad is not simulated
        scratchpad[2] = 0x4B;
        scratchpad[3] = 0x46;
        scratchpad[4] = 0x7F;
    }
    slotAt = recoveredAt = resetEndedAt = -1;
    phase    = Phase::Idle;
    sampling = false;
    presenceFrom = presenceTo = holdFrom = holdUntil = 0;
    pending = false;
    conversionEnd = 0;
}

bool Ds18b20::expectsWrite() const {
    return phase == Phase::RomCommand || phase == Phase::MatchRom || phase == Phase::FunctionCommand || phase == Phase::WriteScratchpad;
}
bool Ds18b20::expectsRead() const { return phase == Phase::Poll || phase == Phase::SendRom || phase == Phase::SendScratchpad; }

std::uint8_t Ds18b20::outgoingBit(double at) const {
    if (phase == Phase::Poll)
        return at >= conversionEnd ? 1 : 0;
    const auto index = position / 8, shift = position % 8;
    if (phase == Phase::SendRom)
        return (romId[index] >> shift) & 1u;
    return (scratchpad[index] >> shift) & 1u;
}

void Ds18b20::finishConversion() {
    const auto sixteenths = std::clamp<long>(std::lround(degrees * 16.0), -880, 2000);  // -55 to 125 C
    const auto word       = static_cast<std::uint16_t>(static_cast<long>(sixteenths) & 0xFFFF);
    scratchpad[0]         = static_cast<std::uint8_t>(word & 0xFF);
    scratchpad[1]         = static_cast<std::uint8_t>(word >> 8);
    pending               = false;
}

void Ds18b20::edge(bool high, double at) {
    seen   = high;
    seenAt = at;
    if (!supplied) {
        if (!high)
            fellAt = at;
        return;
    }
    if (!high) {
        // "AC Electrical Characteristics": a slot lasts 60 us at least (tSLOT), the line stays high 1 us between two of them
        // (tREC) and 480 us after a reset pulse (tRSTH). A master that goes faster is counted once for the slot it starts.
        const auto early = [at](double since, double minimum) { return since >= 0 && at - since < minimum - 1e-9; };
        if (early(slotAt, 60 * us) || early(recoveredAt, 1 * us) || early(resetEndedAt, 480 * us))
            ++refused;
        slotAt = fellAt = at;
        // A slot is armed on the falling edge, before the length of the low tells whether it is a reset. Whatever it touches (the
        // bit position, the byte under way) is taken back by the reset that the rising edge confirms: keep it that way.
        writeSlot = expectsWrite();
        if (expectsWrite()) {
            sampling = true;
            sampleAt = at + 30 * us;  // Between the 15 and the 60 us of the data sheet
        } else if (expectsRead()) {
            const auto value = outgoingBit(at);
            ++position;
            if (!value) {
                holdFrom  = at;
                holdUntil = at + 45 * us;  // A zero: held low for most of the 60 us slot
            }
            if ((phase == Phase::SendRom && position == 64) || (phase == Phase::SendScratchpad && position == 72)) {
                phase    = phase == Phase::SendRom ? Phase::FunctionCommand : Phase::Idle;
                got      = 0;
                shiftIn  = 0;
            }
        }
        return;
    }
    const auto low = at - fellAt;
    recoveredAt    = at;
    if (riseDelay > 15 * us)
        ++refused;  // The bus released too slowly for the slot: the pull-up is too weak for its capacitance
    if (low >= 480 * us - 1e-9) {  // A pulse of exactly the minimum is a reset, whatever the rounding of the dates
        ++resetCount;
        phase        = Phase::RomCommand;
        got          = 0;
        shiftIn      = 0;
        position     = 0;
        sampling     = false;
        holdUntil    = 0;
        presenceFrom = at + 30 * us;  // 15 to 60 us after the release
        presenceTo   = presenceFrom + 120 * us;  // 60 to 240 us long
        resetEndedAt = at - riseDelay;           // From the release: the master counts tRSTH from there
    } else if (writeSlot && low > 15 * us + 1e-12 && low < 60 * us - 1e-12) {
        ++refused;  // Neither a one (at most 15 us) nor a zero (at least 60 us)
    } else if (low > 120 * us + 1e-9) {
        ++refused;  // Longer than a slot (120 us) and shorter than a reset (480 us)
    } else if (low < 1 * us - 1e-9) {
        ++refused;  // A slot is started by a low of 1 us at least
    }
    writeSlot = false;
}

void Ds18b20::sample() { bit(seen); }

void Ds18b20::bit(bool value) {
    if (phase == Phase::MatchRom) {
        const auto expected = (romId[romBits / 8] >> (romBits % 8)) & 1u;
        if ((value ? 1u : 0u) != expected)
            romMatches = false;
        if (++romBits == 64)
            phase = romMatches ? Phase::FunctionCommand : Phase::Idle;
        return;
    }
    shiftIn = static_cast<std::uint8_t>(shiftIn | (value ? 1u << got : 0u));
    if (++got == 8) {
        const auto byte = shiftIn;
        got = 0;
        shiftIn = 0;
        byteDone(byte, sampleAt);
    }
}

void Ds18b20::byteDone(std::uint8_t value, double at) {
    switch (phase) {
        case Phase::RomCommand:
            if (value == 0x33) {
                phase = Phase::SendRom;
                position = 0;
            } else if (value == 0x55) {
                phase      = Phase::MatchRom;
                romBits    = 0;
                romMatches = true;
            } else if (value == 0xCC) {
                phase = Phase::FunctionCommand;
            } else {
                ++refused;  // Search ROM and the alarm search are not simulated
                phase = Phase::Idle;
            }
            break;
        case Phase::FunctionCommand:
            if (value == 0x44) {
                conversionEnd = at + 0.750;  // 12 bits
                pending       = true;
                phase         = Phase::Poll;
            } else if (value == 0xBE) {
                scratchpad[8] = crc8(scratchpad.data(), 8);
                phase         = Phase::SendScratchpad;
                position      = 0;
            } else if (value == 0x4E) {
                phase    = Phase::WriteScratchpad;
                position = 0;
            } else {
                ++refused;
                phase = Phase::Idle;
            }
            break;
        case Phase::WriteScratchpad:
            // TH, TL, configuration. Of the last one only R1 and R0 can be written ("Configuration Register").
            scratchpad[2 + position] = position == 2 ? static_cast<std::uint8_t>((value & 0x60) | 0x1F) : value;
            if (++position == 3)
                phase = Phase::Idle;
            break;
        default: break;
    }
}

void Ds18b20::advance(double now) {
    for (;;) {
        const bool now_level = effective(now);
        std::optional<double> edgeAt;
        if (now_level != seen)
            edgeAt = now_level ? rawAt + riseDelay : rawAt;
        const bool sampleDue = sampling && sampleAt <= now;
        if (sampleDue && (!edgeAt || sampleAt <= *edgeAt)) {
            sampling = false;
            sample();
            continue;
        }
        if (edgeAt) {
            edge(now_level, *edgeAt);
            continue;
        }
        break;
    }
    if (supplied && pending && now >= conversionEnd)
        finishConversion();
}

void Ds18b20::line(bool high, double now) {
    advance(now);
    if (high != raw) {
        raw   = high;
        rawAt = now;
    }
    advance(now);
}

bool Ds18b20::pullsLow(double now) const {
    return supplied && ((now >= presenceFrom && now < presenceTo) || (now >= holdFrom && now < holdUntil));
}

std::optional<double> Ds18b20::wake(double now) const {
    std::optional<double> first;
    const auto            consider = [&](double at) {
        if (at > now && (!first || at < *first))
            first = at;
    };
    if (!supplied)
        return first;
    consider(presenceFrom);
    consider(presenceTo);
    consider(holdUntil);
    if (sampling)
        consider(sampleAt);
    if (raw)
        consider(rawAt + riseDelay);
    if (pending)
        consider(conversionEnd);
    return first;
}

}  // namespace siliconforge::circuit
