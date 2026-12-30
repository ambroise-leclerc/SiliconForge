# Architecture

SiliconForge is organised in layers that only depend on the layers below them.

```
 ┌──────────────────────────────────────────────────────────────┐
 │ apps/siliconforge   CLI (bench too), Simulation, WebBridge    │──── WebFront ──── ui/ (browser)
 ├──────────────────────────────────────────────────────────────┤
 │ scenario/           Bench scenarios, reports, traces          │  SiliconForge::scenario
 ├──────────────────────────────────────────────────────────────┤
 │ testing/Bench       Test bench (any test framework)          │
 ├──────────────────────────────────────────────────────────────┤
 │ mcu/<chip>          Chip = core + memory map + peripherals    │  SiliconForge::mcu
 ├──────────────────────────────────────────────────────────────┤
 │ arch/<family>       CPU core, instruction set, peripherals    │  SiliconForge::avr
 ├──────────────────────────────────────────────────────────────┤
 │ core/               Mcu, Scheduler, Pin, SerialPort,          │  SiliconForge::core
 │                     Debugger, ProgramImage loaders            │
 └──────────────────────────────────────────────────────────────┘
```

## core: what every architecture shares

- **`core::Device`** (`core/Device.hpp`) is what every chip offers, whatever it is made of: name, clock, reset,
  `run(cycles)`, scheduled calls, pins, serial ports, a stop request. The circuit relies on it only. **`core::Processor`**
  (`core/Processor.hpp`) is what a chip that executes a program adds: load, `step()`, program counter, registers,
  memories, debugger, symbols; `Device::processor()` gives it, or null. **`Mcu`** (`core/Mcu.hpp`) is a device with a
  processor, and what the application, the web interface and the test bench still know
  ([ADR 0014](adr/0014-cibles-programmables-et-fpga.md)). These interfaces are virtual because they are crossed a few
  times per simulated millisecond, never per instruction.
- **`Scheduler`** is a time-ordered queue of events expressed in clock cycles. Peripherals never tick on every
  cycle: they schedule their next observable change (compare match, end of a serial frame, end of an ADC conversion)
  and bring their state up to date lazily when firmware reads a register. See [ADR 0002](adr/0002-modele-temporel.md).
- **`Pin`** is shared between the MCU (output driver, pull-up) and the outside world (external level or analog
  voltage). Observers receive the cycle of every change, which is how the bench measures periods and duty cycles.
- **`SerialPort`** is the host side of a UART: bytes sent by the host are received at the configured baud rate,
  bytes transmitted by the MCU are kept and notified.
- **`Debugger`**: breakpoints (program addresses), watchpoints (data addresses), thread-safe stop requests.
- **Loaders**: Intel HEX and ELF32 (program headers at their load address, function symbols), returning
  `std::expected<ProgramImage, LoadError>`.

## arch/avr: the AVR family

- **`DataSpace`** maps registers, I/O and SRAM. I/O registers can have read/write handlers; a write handler receives
  the mask of the bits written, so that SBI/CBI only act on their bit, as on the ATmega328P (writing PINx toggles,
  writing TIFRx clears flags).
- **`AvrCore`** executes one instruction per iteration through a decoding table of 65,536 handlers indexed by the
  opcode (`Instructions.cpp`). Each handler returns its cycle count, so taken branches, skips over one- or two-word
  instructions and multi-cycle memory accesses are all accounted for. Self-programming writes flash without any
  decoded cache to invalidate.
- **`InterruptController`**: one line per vector, kept up to date by the peripherals (`flag && enable`), the lowest
  vector wins; an acknowledge hook clears the flags the hardware clears when the vector executes.
- **Peripherals** (`GpioPort`, `Timer8`, `Usart`) are parameterised by their register addresses and vectors, so the
  same classes serve every megaAVR that has them.

## mcu: chips

`mcu::create("atmega328p")` loads the embedded `mcus/atmega328p.json`. The loader validates it against
`schemas/mcu.schema.json`, checks references, then assembles `avr::Device` through named peripheral factories.
The JSON supplies memories, register addresses and resets, interrupt vectors, instruction/peripheral timings and
package pins. `mcu/atmega328p/Atmega328p` remains a compatibility facade. Dynamic descriptions use the same loader;
see [the format and import guide](MCU-DESCRIPTIONS.md).

## arch/fpga: FPGAs

A chip without a processor ([ADR 0014](adr/0014-cibles-programmables-et-fpga.md), [FPGA.md](FPGA.md)). **`fpga::Netlist`**
reads the JSON netlist Yosys writes; **`fpga::Design`** instantiates its hierarchy, orders its cells and evaluates
them with two states, only where an input changed; **`fpga::Device`** is the `core::Device`: a design placed on the
pins of the package by a constraints file, clocked by the oscillator of the board. The chips are described in
`fpgas/*.json` (`schemas/fpga.schema.json`), and `mcu::loadDevice` builds them through the family `fpga`. The engine is
checked against Icarus Verilog on recorded traces (`tests/data/fpga`).

### Adding a chip or an architecture

1. A megaAVR chip: a JSON description loaded through `--mcu-file`, `--mcu-path`, or the interface, reusing `arch/avr`.
2. A new architecture: `arch/<family>/` with its core and peripherals, then a chip in `mcu/`. The intent is that
   nothing changes in `core/`, the application, the bench or the interface, which only see `Mcu`. This does not hold
   yet: the supply is fixed at 5 V, and the bench and the scenarios only load a microcontroller. The window runs any
   `core::Device` (`Simulation`, `WebBridge`): its state frame says `processor: false` for a chip that executes no
   program, and what only a processor does (a firmware, a step, breakpoints) is refused with
   `siliconforge.noProcessor`. An FPGA is an environment of the window: it is created from the New card on the adapter
   of its package, and a design is loaded in it in place of a firmware ([FPGA.md](FPGA.md)). [ADR 0014](adr/0014-cibles-programmables-et-fpga.md) (epic #294) removes these assumptions and adds
   FPGAs; [ADR 0015](adr/0015-ihm-environnements.md) does the same for the interface.

## circuit: components and circuits

`SiliconForge::circuit` loads what is plugged around the chip ([ADR 0005](adr/0005-composants-et-circuits.md)):
component types from `components/<type>/component.json` and circuits from `circuits/<name>.json`, each validated by
its JSON Schema and then checked for consistency (known types and terminals, footprints, holes used once, property
bounds). `circuit::Library::builtin()` holds the embedded types with their rendering modules, and every
`circuits/<name>.json` is embedded (`circuit::builtinNames()`). Errors carry a JSON Pointer, like the MCU loader,
through the shared `DescriptionError`. See [the format guide](CIRCUITS.md).

`circuit::Circuit` is the electrical model: nets from holes and wires, ideal sources (rails, MCU outputs, probes),
resistors, potentiometers, LEDs and pull-ups solved by nodal analysis, each solution remembered per output state. It
reads the MCU outputs, applies the net voltages to its inputs, and reports short circuits. `testing::Bench::attach()`
plugs it in a test (`bench.component("led-d13").brightness()`, `bench.press("button-d2")`); `WebBridge` plugs the
same model in the application.

## instruments: the capture

`instruments::SignalRecorder` ([ADR 0007](adr/0007-instruments.md)) keeps the most recent pin changes, each with its
clock cycle, in a ring. `Pin::subscribeSignal` feeds it; the USART draws its frames bit by bit on TXD so that they can
be decoded. See [the instruments guide](INSTRUMENTS.md).

## scenario: the programmable bench

`SiliconForge::scenario` runs bench scenarios ([ADR 0010](adr/0010-banc-programmable.md), [guide](BANC.md)):
`schemas/scenario.schema.json` (embedded) names a circuit and a firmware and orders stimuli, bounded waits and
measurements. `Scenario::prepare` loads and checks everything before a single instruction runs and reports a
`Problem` with its cause (version, schema, wiring, resource, capacity, schedule), file and JSON Pointer. `run()` plugs
a fresh MCU in a fresh circuit each time, applies the stimuli at their cycle, measures on the logged pin changes and
returns a `Report` (verdict, SHA-256 of the inputs, engine version, measurements with units, steps, serial output,
VCD trace) without wall-clock data, so the same inputs give the same report. `siliconforge bench` is the command an
agent runs (apps/siliconforge/BenchCommand.hpp): without a display, or, in the terminal of a window, handing the run to
that window, which shows it and loads what it tested (#80).

## Application and interface

- `Simulation` runs the MCU on its own thread, by slices of one simulated millisecond, paced against the wall clock
  (real time or a multiple) or as fast as possible. Other threads access the MCU through `Simulation::access()`.
- `WebBridge` registers the `sf.*` C++ functions called by the page, and pushes the state about 30 times per second
  with `siliconForge.onState(json)`. Each pin carries the fraction of the frame it spent high: a PWM-driven LED is
  shown with its average brightness. `sf.selectMcu`, `sf.loadMcu` and `sf.loadFirmware` reject their Promise with a
  `webfront::BridgeError` whose `code` is one of the `siliconforge.*` codes of `WebBridge.hpp`; strings crossing the
  bridge have no 64 KiB limit since WebFront 0.9, and a frame only caps the serial bytes it carries. The frame also
  carries the state of every component of the circuit and its short circuits; `sf.component.set` forwards the user's
  interactions to the model, `sf.selectCircuit` / `sf.loadCircuit` / `sf.loadExample` change the circuit, and
  `sf.signals` returns the capture of the instruments as typed arrays. A dynamic route serves
  `components/<type>/render.js` from the component library.
- The interface is shown in a native window (`webfront::frontend::NativeWebViewFrontend`: WebKitGTK, WebView2 or
  WKWebView) when WebFront found the platform's engine at configuration time, and in the system browser when it was not
  built or no graphical session is available. WebFront's application is one type with the window and another without,
  and a unit that instantiates one is heavy to compile: each has a unit of its own (`ServeWindow.cpp`,
  `ServeBrowser.cpp`, both made of `Serving.hpp`), which `main.cpp` reaches through the functions of `Launch.hpp`
  without instantiating either.
- The bridge knows no type of application either. `WebBridge` is compiled once (`Bridge.cpp`, behind the class
  `Bridge`) on a `Host`, which stands for the application, or for the space of a session of the service; `HostOf<App>`
  is the small part compiled for each of them. The tests of the bridge still instantiate `WebBridge` on a double of
  the application (#393).
- `ui/` is plain HTML/CSS/JavaScript, embedded in the executable at build time (`webfront_embed_directory`, class
  `siliconforge::app::EmbeddedUI`); `--ui <dir>` serves a directory in front of it during development
  (`fs::DocumentRootFirstFSWith`). `window.siliconForge` is both the page's model and
  the automation API used by UI tests.
- The files of `ui/` are ES modules, without a build step: `index.html` loads `siliconforge.js`, which imports the
  others. A file offers what it exports and names what it needs in its imports; the page has no global of its own but
  `window.siliconForge` and `window.SiliconForge`, the contract of the rendering modules of components and boards
  ([ADR 0015](adr/0015-ihm-environnements.md), #310).
- The board views are generic: `sf.chip()` gives the package pins and labels for the **pinout** view, `sf.circuit()`
  the circuit for the **breadboard** view, which draws each component with the rendering module of its type and knows
  none itself. `ui/instruments.js` draws the logic analyser and the oscilloscope. A dynamically loaded MCU needs no
  JavaScript file. Replacing a chip under the simulation lock rebuilds its observers and the
  browser views, pauses execution and clears the firmware.

## Threads and locks

The emulation thread holds the simulation lock while it runs a slice. WebFront's server thread calls the `sf.*`
functions, which take the same lock. The state pusher builds its frame under the lock, then calls WebFront without
holding any lock: WebFront's server thread runs our callbacks, so calling into WebFront while holding one of our locks
could deadlock.

## Tests

| Level | Location | What |
| --- | --- | --- |
| Instruction | `tests/unit/AvrInstructionTests.cpp` | Results, flags and cycles of each instruction family, encoded with `tests/support/AvrAssembler.hpp` |
| Peripheral | `tests/unit/*Tests.cpp` | GPIO, Timer0 modes, USART timing, EEPROM, ADC, interrupts, sleep |
| Descriptions | `tests/unit/DescriptionTests.cpp`, `tests/unit/CircuitDescriptionTests.cpp` | Committed MCU, component and circuit files are valid; each consistency rule reports its JSON Pointer |
| Circuits | `tests/unit/CircuitModelTests.cpp` | The electrical model with real firmware: LED currents, buttons, the 7-segment digits, short circuits |
| Instruments | `tests/unit/SignalRecorderTests.cpp` | The capture ring, the pin observers, the UART waveform decoded from TXD |
| Bridge | `tests/integration/WebBridgeTests.cpp` | `sf.*` functions without a browser: frames, typed errors, circuits, capture |
| Firmware | `tests/integration/FirmwareTests.cpp` | Real avr-gcc binaries checked through the bench (1 Hz blink, echo, ISR, PWM) |
| Scenarios | `tests/unit/ScenarioTests.cpp`, `tests/BenchCliTests.cmake` | Each refusal cause, stimuli at their cycle, PWM measured, identical reports on identical inputs, exit codes and evidence of `siliconforge-bench` |
| Qualification | `tests/unit/OpcodeClassTests.cpp`, `tests/qualification/`, `firmware/qualification/` | The 65 536 opcodes classified, cycles against the manual, differential tests against simavr, compiled programs with a verdict; consolidated in `docs/qualification/` ([QUALIFICATION.md](QUALIFICATION.md)) |
| Interface | `tests/ui/` | Jasmine specs driving the page and the firmware through `window.siliconForge` |
