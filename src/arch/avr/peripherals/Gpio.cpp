#include <siliconforge/arch/avr/peripherals/Gpio.hpp>

#include <algorithm>

namespace siliconforge::avr {

namespace {
constexpr u8 pullUpDisable = 1 << 4;
constexpr u8 pullUpEnable  = 1 << 3;  // PINnCTRL.PULLUPEN on AVRxt.
}

GpioPort::GpioPort(DataSpace& data, Registers registers, std::array<Pin*, 8> pins, Address mcucr, u8 implementedMask)
    : data(data), regs(registers), pins(pins), mcucr(mcucr), implementedMask(implementedMask) {
    data.map(regs.pin, {[this] { return input(); },
                        [this](u8 value, u8 mask) {
                            // Writing a logic one to PINxn toggles PORTxn.
                            this->data.raw(regs.port) ^= static_cast<u8>(value & mask & this->implementedMask);
                            refresh();
                        },
                        [this](u8 bits) { noteRead(bits); }});
    data.map(regs.ddr, {[this] { return ddr(); }, [this](u8 value, u8 mask) {
                            auto& ddrValue = this->data.raw(regs.ddr);
                            ddrValue       = static_cast<u8>(((ddrValue & ~mask) | (value & mask)) & this->implementedMask);
                            refresh();
                        }});
    data.map(regs.port, {[this] { return port(); }, [this](u8 value, u8 mask) {
                             auto& portValue = this->data.raw(regs.port);
                             portValue       = static_cast<u8>(((portValue & ~mask) | (value & mask)) & this->implementedMask);
                             refresh();
                         }});
}

void GpioPort::mapPortBlock(const PortBlock& block) {
    pinControls = block.pinControls;
    // Each register of the block reads as the register it mirrors; a strobe changes the bits written as ones.
    const auto strobed = [this](const Strobed& r, Address target) {
        const auto read = [this, target] { return static_cast<u8>(data.raw(target) & implementedMask); };
        const auto apply = [this, target](auto change) {
            return [this, target, change](u8 value, u8 mask) {
                auto& stored = data.raw(target);
                stored       = static_cast<u8>(change(stored, static_cast<u8>(value & mask)) & implementedMask);
                refresh();
            };
        };
        data.map(r.value, {read, [this, target](u8 value, u8 mask) {
                               auto& stored = data.raw(target);
                               stored       = static_cast<u8>(((stored & ~mask) | (value & mask)) & implementedMask);
                               refresh();
                           }});
        data.map(r.set, {read, apply([](u8 stored, u8 ones) { return static_cast<u8>(stored | ones); })});
        data.map(r.clear, {read, apply([](u8 stored, u8 ones) { return static_cast<u8>(stored & ~ones); })});
        data.map(r.toggle, {read, apply([](u8 stored, u8 ones) { return static_cast<u8>(stored ^ ones); })});
    };
    strobed(block.dir, regs.ddr);
    strobed(block.out, regs.port);
    // PORTx.IN, like VPORTx.IN: writing a one to a bit toggles that bit of OUT (datasheet, PORT, "Input Value").
    data.map(block.in, {[this] { return input(); }, [this](u8 value, u8 mask) {
                            data.raw(regs.port) ^= static_cast<u8>(value & mask & implementedMask);
                            refresh();
                        },
                        [this](u8 bits) { noteRead(bits); }});
    for (const auto control : block.pinControls)
        if (control != 0)
            data.map(control, {nullptr, [this, control](u8 value, u8 mask) {
                                   auto& stored = data.raw(control);
                                   stored       = static_cast<u8>((stored & ~mask) | (value & mask));
                                   refresh();
                               }});
    refresh();
}

void GpioPort::reset(bool preserveRegisters) {
    data.raw(regs.ddr)  = preserveRegisters ? ddr() : 0;
    data.raw(regs.port) = preserveRegisters ? port() : 0;
    levelOverrides.fill(std::nullopt);
    for (auto& claims : ownedLevels)
        claims.clear();
    outputOverrides.fill(std::nullopt);
    drainOverrides.fill(std::nullopt);
    for (auto* pin : pins)
        if (pin)
            pin->forgetReads();
    refresh();
}

void GpioPort::overrideLevel(unsigned bit, std::optional<bool> level) {
    levelOverrides[bit] = level;
    update(bit);
}

void GpioPort::overrideLevel(unsigned bit, std::optional<bool> level, const void* owner) {
    auto&      claims = ownedLevels[bit];
    const auto claim  = std::ranges::find(claims, owner, &std::pair<const void*, bool>::first);
    if (!level) {
        if (claim == claims.end())
            return;
        claims.erase(claim);
    } else if (claim != claims.end()) {
        claim->second = *level;
    } else {
        claims.emplace_back(owner, *level);
    }
    update(bit);
}

void GpioPort::forceOutput(unsigned bit, std::optional<bool> level) {
    outputOverrides[bit] = level;
    update(bit);
}

void GpioPort::openDrain(unsigned bit, std::optional<bool> level) {
    drainOverrides[bit] = level;
    update(bit);
}

void GpioPort::refresh() {
    for (unsigned bit = 0; bit < 8; ++bit)
        update(bit);
}

void GpioPort::noteRead(u8 bits) noexcept {
    for (unsigned bit = 0; bit < 8; ++bit)
        if (pins[bit] && (bits & (1u << bit)))
            pins[bit]->markRead();
}

u8 GpioPort::input() const noexcept {
    u8 value = 0;
    for (unsigned bit = 0; bit < 8; ++bit)
        if (pins[bit] && pins[bit]->level())
            value |= static_cast<u8>(1 << bit);
    return value & implementedMask;
}

bool GpioPort::pullUpRequested(unsigned bit, bool portValue) const noexcept {
    if (pinControls)
        return (*pinControls)[bit] != 0 && (data.raw((*pinControls)[bit]) & pullUpEnable);
    return portValue && !(data.raw(mcucr) & pullUpDisable);
}

void GpioPort::update(unsigned bit) {
    auto* pin = pins[bit];
    const auto mask = static_cast<u8>(1 << bit);
    if (!pin || !(implementedMask & mask))
        return;
    if (outputOverrides[bit]) {
        pin->configure(true, *outputOverrides[bit], false);
        return;
    }
    const bool portValue = data.raw(regs.port) & mask;
    if (drainOverrides[bit]) {
        const bool released = *drainOverrides[bit];
        pin->configure(!released, false, released && pullUpRequested(bit, portValue));
        return;
    }
    const bool output    = data.raw(regs.ddr) & mask;
    const auto& claims   = ownedLevels[bit];
    const bool  level    = !claims.empty() ? claims.back().second : levelOverrides[bit].value_or(portValue);
    pin->configure(output, level, !output && pullUpRequested(bit, portValue));
}

}  // namespace siliconforge::avr
