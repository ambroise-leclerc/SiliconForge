#include <siliconforge/arch/avr/peripherals/TimerA.hpp>

#include <algorithm>

namespace siliconforge::avr {

namespace {
// CTRLA
constexpr u8 enable = 1 << 0;
// CTRLB
constexpr u8 wgmodeMask = 0x07;
constexpr u8 cmpEnable(unsigned unit) { return static_cast<u8>(1 << (4 + unit)); }
// CTRLD
constexpr u8 splitMode = 1 << 0;
// CTRLE
constexpr u8 dir     = 1 << 0;
constexpr u8 lupd    = 1 << 1;
constexpr u8 cmdMask = 0x0C;
// CTRLF
constexpr u8 perBufferValid = 1 << 0;
constexpr u8 cmpBufferValid(unsigned unit) { return static_cast<u8>(1 << (1 + unit)); }
// INTCTRL, INTFLAGS
constexpr u8 ovf = 1 << 0;
constexpr u8 cmpFlag(unsigned unit) { return static_cast<u8>(1 << (4 + unit)); }

constexpr std::array<u16, 8> dividers{1, 2, 4, 8, 16, 64, 256, 1024};
}  // namespace

TimerA::TimerA(DataSpace& data, Scheduler& scheduler, InterruptController& interrupts, const Cycles& clock, Registers registers,
               Vectors vectors, std::array<OutputPin, 3> outputs)
    : data(data), scheduler(scheduler), interrupts(interrupts), clock(clock), regs(registers), vectors(vectors), outputs(outputs) {
    const auto store = [this](Address address, u8 value, u8 mask) {
        auto& stored = this->data.raw(address);
        stored       = static_cast<u8>((stored & ~mask) | (value & mask));
    };
    for (const auto control : {regs.ctrlA, regs.ctrlB, regs.ctrlD})
        data.map(control, {nullptr, [this, store, control](u8 value, u8 mask) {
                               sync(this->clock);
                               const bool wasDualSlope = dualSlope();
                               store(control, value, mask);
                               if (dualSlope() && !wasDualSlope)
                                   ctrlE &= static_cast<u8>(~dir);  // A dual-slope period starts counting up.
                               updateOutputs();
                               reschedule();
                           }});
    data.map(regs.ctrlC, {nullptr, [this, store](u8 value, u8 mask) {
                              sync(this->clock);
                              store(regs.ctrlC, value, mask);
                              // CMPnOV gives the waveform outputs their level while the timer is stopped.
                              if (!(this->data.raw(regs.ctrlA) & enable))
                                  for (unsigned unit = 0; unit < 3; ++unit)
                                      outputLevel[unit] = (this->data.raw(regs.ctrlC) & (1 << unit)) != 0;
                              updateOutputs();
                          }});
    data.map(regs.ctrlESet, {[this] { return ctrlE; }, [this](u8 value, u8 mask) {
                                 sync(this->clock);
                                 ctrlE |= static_cast<u8>(value & mask & (dir | lupd));
                                 command(static_cast<u8>((value & mask & cmdMask) >> 2));
                                 reschedule();
                             }});
    data.map(regs.ctrlEClear, {[this] { return ctrlE; }, [this](u8 value, u8 mask) {
                                   sync(this->clock);
                                   ctrlE &= static_cast<u8>(~(value & mask & (dir | lupd)));
                                   command(static_cast<u8>((value & mask & cmdMask) >> 2));
                                   reschedule();
                               }});
    data.map(regs.ctrlFSet, {[this] { return bufferValid; }, [this](u8 value, u8 mask) {
                                 bufferValid |= static_cast<u8>(value & mask & 0x0F);
                             }});
    data.map(regs.ctrlFClear, {[this] { return bufferValid; }, [this](u8 value, u8 mask) {
                                   bufferValid &= static_cast<u8>(~(value & mask & 0x0F));
                               }});
    data.map(regs.intCtrl, {nullptr, [this, store](u8 value, u8 mask) {
                                store(regs.intCtrl, value, mask);
                                updateInterrupts();
                            }});
    data.map(regs.intFlags, {[this] {
                                 sync(this->clock);
                                 return this->data.raw(regs.intFlags);
                             },
                             [this](u8 value, u8 mask) {
                                 sync(this->clock);
                                 // Flags are cleared by writing a logic one to them.
                                 this->data.raw(regs.intFlags) &= static_cast<u8>(~(value & mask));
                                 updateInterrupts();
                             }});
    map16(regs.cnt, cnt, 0);
    map16(regs.per, per, 0);
    map16(regs.perBuf, perBuffer, perBufferValid);
    for (unsigned unit = 0; unit < 3; ++unit) {
        map16(regs.cmp[unit], cmp[unit], 0);
        map16(regs.cmpBuf[unit], cmpBuffer[unit], cmpBufferValid(unit));
    }
}

void TimerA::map16(Address low, u16& value, u8 valid) {
    // The low byte is read first and latches the high byte into TEMP; the low byte written waits in TEMP until the
    // high byte is written, and both reach the register together.
    data.map(low, {[this, &value] {
                       sync(clock);
                       data.raw(regs.temp) = static_cast<u8>(value >> 8);
                       return static_cast<u8>(value);
                   },
                   [this](u8 byte, u8 mask) {
                       auto& temp = data.raw(regs.temp);
                       temp       = static_cast<u8>((temp & ~mask) | (byte & mask));
                   }});
    data.map(low + 1, {[this] { return data.raw(regs.temp); }, [this, &value, valid](u8 byte, u8 mask) {
                           sync(clock);
                           const auto high = static_cast<u8>(((value >> 8) & ~mask) | (byte & mask));
                           value           = static_cast<u16>(high << 8 | data.raw(regs.temp));
                           bufferValid |= valid;
                           reschedule();
                       }});
}

void TimerA::reset(bool preserveRegisters) {
    if (event)
        scheduler.cancel(std::exchange(event, 0));
    if (!preserveRegisters)
        for (const auto address : {regs.ctrlA, regs.ctrlB, regs.ctrlC, regs.ctrlD, regs.intCtrl, regs.intFlags, regs.temp})
            data.raw(address) = 0;
    cnt         = 0;
    per         = 0xFFFF;
    perBuffer   = 0xFFFF;
    cmp         = {};
    cmpBuffer   = {};
    ctrlE       = 0;
    bufferValid = 0;
    outputLevel = {};
    lastSync    = clock;
    updateOutputs();
    updateInterrupts();
    reschedule();
}

TimerA::Mode TimerA::mode() const noexcept {
    switch (data.raw(regs.ctrlB) & wgmodeMask) {
        case 1: return Mode::Frequency;
        case 3: return Mode::SingleSlope;
        case 5: return Mode::DualSlopeTop;
        case 6: return Mode::DualSlopeBoth;
        case 7: return Mode::DualSlopeBottom;
        default: return Mode::Normal;  // 2 and 4 are reserved.
    }
}

u16 TimerA::top() const noexcept { return mode() == Mode::Frequency ? cmp[0] : per; }

unsigned TimerA::prescaler() const noexcept {
    if (!(data.raw(regs.ctrlA) & enable) || (data.raw(regs.ctrlD) & splitMode))
        return 0;
    return dividers[(data.raw(regs.ctrlA) >> 1) & 0x07];
}

bool TimerA::countingDown() const noexcept { return ctrlE & dir; }

void TimerA::sync(Cycles now) {
    if (now <= lastSync)
        return;
    const auto divider = prescaler();
    if (divider != 0)
        advance(now / divider - lastSync / divider);
    lastSync = now;
}

Cycles TimerA::ticksToNextEvent() const noexcept {
    // The number of timer clocks until the counter reaches TOP, BOTTOM or a compare value: the tick processed by tick().
    const auto t    = top();
    Cycles     next = 0;
    if (!countingDown()) {
        if (dualSlope())
            next = cnt < t ? Cycles{t} - cnt : 1;
        else
            next = (cnt <= t ? Cycles{t} : 0xFFFFu) - cnt + 1;  // The tick that wraps to BOTTOM.
        for (const auto value : cmp)
            if (value > cnt)
                next = std::min<Cycles>(next, Cycles{value} - cnt);
    } else {
        next = dualSlope() ? std::max<Cycles>(cnt, 1) : Cycles{cnt} + 1;  // Single slope: the tick that reloads TOP.
        for (const auto value : cmp)
            if (value < cnt)
                next = std::min<Cycles>(next, Cycles{cnt} - value);
    }
    return std::max<Cycles>(next, 1);
}

void TimerA::advance(Cycles ticks) {
    while (ticks > 0) {
        // Count without side effects up to the tick that reaches TOP, BOTTOM or a compare value, then process it.
        const auto distance = ticksToNextEvent();
        if (ticks < distance) {
            cnt = static_cast<u16>(countingDown() ? cnt - ticks : cnt + ticks);
            return;
        }
        cnt = static_cast<u16>(countingDown() ? cnt - (distance - 1) : cnt + (distance - 1));
        tick();
        ticks -= distance;
    }
}

void TimerA::tick() {
    const auto t = top();
    if (dualSlope()) {
        if (!countingDown()) {
            ++cnt;
            if (cnt >= t) {
                cnt = t;
                ctrlE |= dir;
                reachTop();
            }
        } else {
            if (cnt > 0)
                --cnt;
            if (cnt == 0) {
                ctrlE &= static_cast<u8>(~dir);
                reachBottom();
            }
        }
    } else if (!countingDown()) {
        if (cnt == t || cnt == 0xFFFF) {
            cnt = 0;
            reachBottom();
        } else {
            ++cnt;
        }
    } else {
        if (cnt == 0) {
            cnt = t;
            reachTop();
        } else {
            --cnt;
        }
    }
    for (unsigned unit = 0; unit < 3; ++unit)
        if (cnt == cmp[unit])
            compareMatch(unit);
}

void TimerA::reachTop() {
    switch (mode()) {
        case Mode::DualSlopeTop:
        case Mode::DualSlopeBoth: setFlag(ovf); break;
        case Mode::DualSlopeBottom: break;
        default:  // Counting down in a single-slope mode: the underflow reloads TOP.
            setFlag(ovf);
            update();
            break;
    }
}

void TimerA::reachBottom() {
    switch (mode()) {
        case Mode::DualSlopeTop: update(); break;
        case Mode::DualSlopeBoth:
        case Mode::DualSlopeBottom:
            setFlag(ovf);
            update();
            break;
        case Mode::SingleSlope:
            setFlag(ovf);
            update();
            // The PWM period starts: the enabled outputs are set, then cleared by their compare match.
            for (unsigned unit = 0; unit < 3; ++unit)
                outputLevel[unit] = true;
            updateOutputs();
            break;
        default:
            setFlag(ovf);
            update();
            break;
    }
}

void TimerA::update() {
    // UPDATE condition: the buffered values become active, unless LUPD locks them.
    if (ctrlE & lupd)
        return;
    if (bufferValid & perBufferValid)
        per = perBuffer;
    for (unsigned unit = 0; unit < 3; ++unit)
        if (bufferValid & cmpBufferValid(unit))
            cmp[unit] = cmpBuffer[unit];
    bufferValid = 0;
}

void TimerA::compareMatch(unsigned unit) {
    setFlag(cmpFlag(unit));
    switch (mode()) {
        case Mode::Normal: break;
        case Mode::Frequency: outputLevel[unit] = !outputLevel[unit]; break;
        case Mode::SingleSlope: outputLevel[unit] = false; break;
        default: outputLevel[unit] = countingDown(); break;  // Dual slope: cleared counting up, set counting down.
    }
    updateOutputs();
}

void TimerA::command(u8 cmd) {
    switch (cmd) {
        case 1: update(); break;  // UPDATE
        case 2:                   // RESTART: the counter, its direction and the outputs start again.
            cnt = 0;
            ctrlE &= static_cast<u8>(~dir);
            outputLevel = {};
            updateOutputs();
            break;
        case 3:  // RESET: only while the timer is disabled.
            if (!(data.raw(regs.ctrlA) & enable))
                reset();
            break;
        default: break;
    }
}

void TimerA::setFlag(u8 flag) {
    data.raw(regs.intFlags) |= flag;
    updateInterrupts();
}

void TimerA::updateInterrupts() {
    const auto pending = static_cast<u8>(data.raw(regs.intFlags) & data.raw(regs.intCtrl));
    interrupts.set(vectors.overflow, pending & ovf);
    for (unsigned unit = 0; unit < 3; ++unit)
        interrupts.set(vectors.compare[unit], pending & cmpFlag(unit));
}

void TimerA::updateOutputs() {
    // A compare channel enabled in CTRLB takes its pin over; the direction stays that of PORT.DIR, as on the device.
    const bool waveform = mode() != Mode::Normal || !(data.raw(regs.ctrlA) & enable);
    for (unsigned unit = 0; unit < 3; ++unit) {
        const auto& output = outputs[unit];
        if (!output.port)
            continue;
        const bool connected = waveform && (data.raw(regs.ctrlB) & cmpEnable(unit));
        output.port->overrideLevel(output.bit, connected ? std::optional<bool>{outputLevel[unit]} : std::nullopt, this);
    }
}

void TimerA::reschedule() {
    if (event)
        scheduler.cancel(std::exchange(event, 0));
    const auto divider = prescaler();
    if (divider == 0)
        return;
    const auto firstTick = (lastSync / divider + 1) * divider;
    const auto at        = firstTick + (ticksToNextEvent() - 1) * divider;
    event                = scheduler.schedule(at, [this](Cycles now) {
        event = 0;
        sync(now);
        reschedule();
    });
}

}  // namespace siliconforge::avr
