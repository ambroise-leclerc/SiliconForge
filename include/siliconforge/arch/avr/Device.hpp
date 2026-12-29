#pragma once

#include <nlohmann/json_fwd.hpp>
#include <siliconforge/arch/avr/AvrCore.hpp>
#include <siliconforge/arch/avr/peripherals/Gpio.hpp>
#include <siliconforge/arch/avr/peripherals/Timer8.hpp>
#include <siliconforge/arch/avr/peripherals/TimerA.hpp>
#include <siliconforge/arch/avr/peripherals/Spi.hpp>
#include <siliconforge/arch/avr/peripherals/Twi.hpp>
#include <siliconforge/arch/avr/peripherals/Usart.hpp>
#include <siliconforge/arch/avr/peripherals/UsartXt.hpp>
#include <siliconforge/core/Mcu.hpp>

#include <functional>
#include <map>
#include <memory>

namespace siliconforge::avr {
/// An AVR device assembled from a validated MCU description. Semantics belong to the architecture, parameters to JSON.
class Device : public Mcu {
public:
    explicit Device(nlohmann::json description, u64 clockOverride = 0);
    ~Device() override;
    [[nodiscard]] std::string_view name() const noexcept override {
        return deviceName;
    }
    [[nodiscard]] std::string_view architecture() const noexcept override {
        return "avr";
    }
    [[nodiscard]] double supplyVoltage() const noexcept override {
        return supply;
    }
    [[nodiscard]] std::string_view chipJson() const noexcept override {
        return chip;
    }
    [[nodiscard]] u64 clockHz() const noexcept override {
        return clock;
    }
    /// Accepts Program and Eeprom only; Data segments throw std::invalid_argument.
    /// Rejects out-of-range segments with std::out_of_range before changing any device state.
    void      load(const ProgramImage& image) override;
    void      reset() override;
    RunResult run(Cycles budget) override {
        return core.run(budget);
    }
    RunResult step() override {
        return core.step();
    }
    Scheduler::EventId schedule(Cycles at, Scheduler::Callback callback) override {
        return scheduler.schedule(at, std::move(callback));
    }
    void cancel(Scheduler::EventId id) override {
        scheduler.cancel(id);
    }
    [[nodiscard]] Cycles cycles() const noexcept override {
        return core.cycles;
    }
    [[nodiscard]] Address programCounter() const noexcept override {
        return core.pc * 2;
    }
    [[nodiscard]] std::span<Pin> pins() noexcept override {
        return pinList;
    }
    [[nodiscard]] std::span<SerialPort> serialPorts() noexcept override {
        return serialList;
    }
    [[nodiscard]] std::vector<RegisterValue> registers() const override;
    [[nodiscard]] std::vector<u8>            readMemory(MemorySpace space, Address address, std::size_t size) const override;
    [[nodiscard]] std::vector<NamedRegister> namedRegisters() const override;
    [[nodiscard]] Debugger&                  debugger() noexcept override {
        return debug;
    }
    [[nodiscard]] std::string symbolAt(Address address) const override;
    [[nodiscard]] AvrCore&    avrCore() noexcept {
        return core;
    }
    [[nodiscard]] DataSpace& dataSpace() noexcept {
        return data;
    }
    [[nodiscard]] Usart& usart0() {
        return *usarts.at(0);
    }

protected:
    /// For factories constructing a known embedded profile. The display name in JSON carries no provenance.
    Device(nlohmann::json description, u64 clockOverride, std::string_view builtinTarget);

private:
    Address                                          reg(const nlohmann::json& p, std::string_view key) const;
    unsigned                                         vector(const nlohmann::json& p, std::string_view key) const;
    SerialPort&                                      serialPort(const nlohmann::json& p);
    void                                             makeGpio(const nlohmann::json& p);
    void                                             makePort(const nlohmann::json& p);
    void                                             makeTimer(const nlohmann::json& p);
    void                                             makeTimerA(const nlohmann::json& p);
    void                                             makeUsart(const nlohmann::json& p);
    void                                             makeUsartXt(const nlohmann::json& p);
    void                                             makeSpi(const nlohmann::json& p);
    void                                             makeTwi(const nlohmann::json& p);
    void                                             makeEeprom(const nlohmann::json& p);
    void                                             makeAdc(const nlohmann::json& p);
    std::unique_ptr<nlohmann::json>                  description;
    AvrCoreConfig                                   coreConfig;
    std::string                                      deviceName;
    std::string                                      chip;
    u64                                              clock;
    double                                           supply;
    Scheduler                                        scheduler;
    Debugger                                         debug;
    InterruptController                              interrupts;
    DataSpace                                        data;
    AvrCore                                          core;
    std::vector<Pin>                                 pinList;
    std::vector<SerialPort>                          serialList;
    std::map<std::string, std::unique_ptr<GpioPort>> ports;
    std::vector<std::unique_ptr<Timer8>>             timers;
    std::vector<std::unique_ptr<TimerA>>             timersA;
    std::vector<std::unique_ptr<Usart>>              usarts;
    std::vector<std::unique_ptr<UsartXt>>            usartsXt;
    std::vector<std::unique_ptr<Spi>>                spis;
    std::vector<std::unique_ptr<Twi>>                twis;
    std::vector<std::function<void()>>               resetters;
    /// Reset values of the description, read once: address and value of every register, then of the core registers
    /// (SPL, SPH, SREG) written through their handlers.
    std::vector<std::pair<Address, u8>> registerResets;
    std::vector<std::pair<Address, u8>> coreRegisterResets;
    std::vector<u8>                                  eeprom;
    std::map<Address, std::string>                   symbols;
};
}  // namespace siliconforge::avr
