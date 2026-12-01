#include <siliconforge/arch/avr/peripherals/UsartXt.hpp>

#include <algorithm>
#include <cmath>

namespace siliconforge::avr {

namespace {
// STATUS
constexpr u8 rxcif = 1 << 7;
constexpr u8 txcif = 1 << 6;
constexpr u8 dreif = 1 << 5;
constexpr u8 clearedByOne = (1 << 4) | (1 << 3) | (1 << 1);  // RXSIF, ISFIF, BDF; TXCIF is handled with the others.
// CTRLA
constexpr u8 rxcie = 1 << 7;
constexpr u8 txcie = 1 << 6;
constexpr u8 dreie = 1 << 5;
// CTRLB
constexpr u8 rxen        = 1 << 7;
constexpr u8 txen        = 1 << 6;
constexpr u8 rxmodeMask  = 0x06;
constexpr u8 rxmodeClk2x = 0x02;
// RXDATAH
constexpr u8 bufferOverflow = 1 << 6;
}  // namespace

UsartXt::UsartXt(DataSpace& data, Scheduler& scheduler, InterruptController& interrupts, const Cycles& clock, SerialPort& serial,
                 Registers registers, Vectors vectors, Pins pins, std::size_t receiveFifoDepth)
    : data(data), scheduler(scheduler), interrupts(interrupts), clock(clock), serial(serial), regs(registers), vectors(vectors), pins(pins),
      receiveFifoDepth(receiveFifoDepth) {
    data.map(regs.rxDataL, {[this] {
                                if (rxFifo.empty())
                                    return u8{0};
                                const auto word = rxFifo.front();
                                rxFifo.pop_front();
                                if (rxFifo.empty())
                                    this->data.raw(regs.status) &= static_cast<u8>(~rxcif);
                                // The buffer overflow flag belongs to the frame that was read.
                                this->data.raw(regs.rxDataH) &= static_cast<u8>(~bufferOverflow);
                                updateInterrupts();
                                return static_cast<u8>(word);
                            },
                            nullptr});
    data.map(regs.rxDataH, {[this] {
                                const auto ninth = !rxFifo.empty() && (rxFifo.front() >> 8) ? 1 : 0;
                                return static_cast<u8>((this->data.raw(regs.status) & rxcif) | (this->data.raw(regs.rxDataH) & bufferOverflow) | ninth);
                            },
                            nullptr});
    data.map(regs.txDataL, {[] { return u8{0}; }, [this](u8 value, u8) {
                                if (!(this->data.raw(regs.ctrlB) & txen))
                                    return;
                                txBuffer = static_cast<u16>(value | (this->data.raw(regs.txDataH) & 1) << 8);
                                this->data.raw(regs.status) &= static_cast<u8>(~dreif);
                                if (!txShift)
                                    startTransmission(this->clock);
                                updateInterrupts();
                            }});
    data.map(regs.status, {nullptr, [this](u8 value, u8 mask) {
                               // TXCIF, RXSIF, ISFIF and BDF are cleared by writing a one; WFB is written; RXCIF and DREIF are read only.
                               auto& stored = this->data.raw(regs.status);
                               stored &= static_cast<u8>(~(value & mask & (txcif | clearedByOne)));
                               stored = static_cast<u8>((stored & ~(mask & 1)) | (value & mask & 1));
                               updateInterrupts();
                           }});
    data.map(regs.ctrlA, {nullptr, [this](u8 value, u8 mask) {
                              auto& stored = this->data.raw(regs.ctrlA);
                              stored       = static_cast<u8>((stored & ~mask) | (value & mask));
                              updateInterrupts();
                          }});
    data.map(regs.ctrlB, {nullptr, [this](u8 value, u8 mask) {
                              auto&      stored = this->data.raw(regs.ctrlB);
                              const auto before = stored;
                              stored            = static_cast<u8>((stored & ~mask) | (value & mask));
                              if ((stored & rxen) && !(before & rxen)) {
                                  scheduleReception(this->clock);
                              } else if (!(stored & rxen) && (before & rxen)) {
                                  if (rxEvent)
                                      this->scheduler.cancel(std::exchange(rxEvent, 0));
                                  rxFifo.clear();
                                  this->data.raw(regs.status) &= static_cast<u8>(~rxcif);
                              }
                              if (!(stored & txen) && (before & txen)) {
                                  // Disabling the transmitter drops the waiting byte; the frame being shifted ends normally.
                                  txBuffer.reset();
                                  this->data.raw(regs.status) |= dreif;
                              }
                              // TXD changes hands only with TXEN: another change of CTRLB leaves the bit being sent on the line.
                              if ((stored ^ before) & txen)
                                  updatePins();
                              updateInterrupts();
                          }});

    serial.setInputListener([this] { scheduleReception(this->clock); });
}

void UsartXt::reset(bool preserveRegisters) {
    for (auto* event : {&txEvent, &rxEvent})
        if (*event)
            scheduler.cancel(std::exchange(*event, 0));
    for (const auto edge : std::exchange(txEdges, {}))
        scheduler.cancel(edge);
    txBuffer.reset();
    txShift.reset();
    rxFifo.clear();
    if (!preserveRegisters) {
        data.raw(regs.status) = dreif;
        data.raw(regs.ctrlA)  = 0;
        data.raw(regs.ctrlB)  = 0;
        data.raw(regs.ctrlC)  = 0x03;  // Asynchronous, 8 data bits, no parity, 1 stop bit.
        data.raw(regs.baudL)  = 0;
        data.raw(regs.baudH)  = 0;
    }
    data.raw(regs.rxDataH) = 0;
    updatePins();
    updateInterrupts();
}

double UsartXt::bitCycles() const noexcept {
    // The datasheet requires BAUD >= 64: one bit lasts at least S peripheral clocks.
    const auto baud    = std::max(64u, static_cast<unsigned>(data.raw(regs.baudL) | data.raw(regs.baudH) << 8));
    const auto samples = (data.raw(regs.ctrlB) & rxmodeMask) == rxmodeClk2x ? 8.0 : 16.0;
    return samples * baud / 64.0;
}

unsigned UsartXt::dataBits() const noexcept {
    const auto size = static_cast<unsigned>(data.raw(regs.ctrlC) & 0x07);
    return size >= 6 ? 9u : 5u + std::min(size, 3u);  // 4 and 5 are reserved.
}

unsigned UsartXt::frameBits() const noexcept {
    const auto ctrlC    = data.raw(regs.ctrlC);
    const auto parity   = (ctrlC & 0x20) ? 1u : 0u;  // PMODE 2 (even) or 3 (odd).
    const auto stopBits = (ctrlC & 0x08) ? 2u : 1u;
    return 1 + dataBits() + parity + stopBits;
}

Cycles UsartXt::frameCycles() const noexcept { return static_cast<Cycles>(std::llround(bitCycles() * frameBits())); }

void UsartXt::startTransmission(Cycles now) {
    txShift = txBuffer;
    txBuffer.reset();
    data.raw(regs.status) |= dreif;
    txEvent = scheduler.schedule(now + frameCycles(), [this](Cycles at) { transmissionComplete(at); });
    driveFrame(now);
}

void UsartXt::driveFrame(Cycles now) {
    txEdges.clear();  // The edges of the previous frame have all fired: frames follow one another.
    if (!pins.port || !(data.raw(regs.ctrlB) & txen))
        return;
    const auto ctrlC = data.raw(regs.ctrlC);
    const auto word  = static_cast<unsigned>(*txShift);
    // The line, bit by bit: start (low), data from the least significant bit, parity if any, then back to idle (high).
    std::vector<bool> levels{false};
    bool              ones = false;
    for (unsigned bit = 0; bit < dataBits(); ++bit) {
        levels.push_back((word >> bit) & 1u);
        ones ^= levels.back();
    }
    if (ctrlC & 0x20)
        levels.push_back((ctrlC & 0x10) ? !ones : ones);  // PMODE = 3: odd parity, 2: even.
    levels.push_back(true);
    const auto bit = bitCycles();
    bool       line = true;
    for (std::size_t index = 0; index < levels.size(); ++index) {
        if (levels[index] == line)
            continue;
        line = levels[index];
        if (index == 0)
            pins.port->overrideLevel(pins.txBit, line, this);
        else
            txEdges.push_back(scheduler.schedule(now + static_cast<Cycles>(std::llround(bit * static_cast<double>(index))), [this, line](Cycles) {
                if (data.raw(regs.ctrlB) & txen)
                    pins.port->overrideLevel(pins.txBit, line, this);
            }));
    }
}

void UsartXt::transmissionComplete(Cycles now) {
    txEvent = 0;
    serial.transmit(static_cast<u8>(*txShift), now);
    txShift.reset();
    if (txBuffer)
        startTransmission(now);
    else
        data.raw(regs.status) |= txcif;
    updateInterrupts();
}

void UsartXt::scheduleReception(Cycles now) {
    if (rxEvent || !(data.raw(regs.ctrlB) & rxen) || !serial.hasPendingInput())
        return;
    rxEvent = scheduler.schedule(now + frameCycles(), [this](Cycles at) { receptionComplete(at); });
}

void UsartXt::receptionComplete(Cycles now) {
    rxEvent         = 0;
    const auto byte = serial.takeInput();
    if (rxFifo.size() < receiveFifoDepth) {
        rxFifo.push_back(byte);
        data.raw(regs.status) |= rxcif;
    } else {
        data.raw(regs.rxDataH) |= bufferOverflow;  // The byte is lost.
    }
    updateInterrupts();
    scheduleReception(now);
}

void UsartXt::updateInterrupts() {
    const auto status = data.raw(regs.status);
    const auto ctrlA  = data.raw(regs.ctrlA);
    interrupts.set(vectors.rxComplete, (status & rxcif) && (ctrlA & rxcie));
    interrupts.set(vectors.dataRegisterEmpty, (status & dreif) && (ctrlA & dreie));
    interrupts.set(vectors.txComplete, (status & txcif) && (ctrlA & txcie));
}

void UsartXt::updatePins() {
    if (!pins.port)
        return;
    // The transmitter takes the level of TXD over and holds it idle (high) between frames.
    pins.port->overrideLevel(pins.txBit, (data.raw(regs.ctrlB) & txen) ? std::optional<bool>{true} : std::nullopt, this);
}

}  // namespace siliconforge::avr
