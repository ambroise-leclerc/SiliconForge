# SiliconForge

[Français](README.md) · English (UK)

**An Agentic Foundry for microcontrollers: the workshop where a coding agent produces, tests and fixes firmware and
the circuit around it.**

SiliconForge simulates a microcontroller cycle by cycle, together with its circuit and the instruments of an
electronics bench. You can use it on its own, as a simulator. Its main purpose, though, is to **close the loop of
agentic development on microcontrollers**. An agent such as Claude Code or OpenCode can write and compile a driver,
and then it hits the hardware. Someone has to flash the board, press the button, hook up the oscilloscope and read the
measurement. SiliconForge hands those actions to the agent: it loads the binary the agent has just compiled, operates
the circuit and measures the response. The agent gets a verdict it can act on, then fixes its code and tries again,
in front of you.

**A foundry, not an agent harness.** The agent's loop, the one that reasons, edits files and calls tools, stays
your client's: Claude Code, OpenCode, Codex or Mistral Vibe, with your subscription and your settings. SiliconForge
does not replace it. It brings what these clients lack to work on embedded systems: the board, the circuit, the
instruments and a reproducible verdict.

SiliconForge is a native, cross-platform application written in C++, for **macOS, Linux and Windows**.
The first supported microcontroller is the **16 MHz ATmega328P**, used in the Arduino Uno.

> **A demonstrator.** SiliconForge currently serves to understand how an Agentic Foundry is used and which features it
> must offer. See [next steps](#next-steps).

## The circuit editor

Build the breadboard with the mouse or the keyboard, without writing JSON: search the catalog, place a part, draw the
wires, set its value, while the firmware keeps running. From a bare board, the **Blink** starter takes one click to a
blinking LED. Live diagnostics, undo, supports (breadboards and microcontroller boards) and saving into your project are
described in the [editor guide](docs/CIRCUIT-EDITOR.md#guide-dutilisation) (in French).

![From a bare board: the palette finds a LED, a resistor is placed, two wires are drawn, the LED blinks](docs/images/circuit-editor.gif)

## Who does what

| | Role |
| --- | --- |
| **Your agent** | Reads the requirement, edits the firmware, builds it with the project's toolchain, interprets the verdict and decides on the fix |
| **SiliconForge** | Runs the binary on the simulated microcontroller, in its circuit. Applies the stimuli, measures to the cycle and returns a verdict with reproducible evidence (report, VCD trace, hashes of the inputs) |
| **You** | Follow every action on the board and the instruments, review the differences in the editor and take over at any time |

The agent has three ways into the bench, depending on how you work:

- **A scriptable command.** `siliconforge bench run scenario.json` runs a versioned test without a window. Its exit
  code tells success (0), a missed assertion (1) and an incompatible bench (2) apart. Two runs on the same inputs
  produce a report and a trace that are identical byte for byte.
- **MCP tools on the open window.** The client started in the window's terminal is given the `siliconforge` tools:
  `load_firmware`, `set_component`, `set_waveform`, `serial_send`, `read_pins`, `measure`, `bench_run`… They act on
  the emulation on screen. Every call is listed in the **Agent** log, and the **Let the agent drive** switch blocks
  everything that would change the emulation ([guide, French](docs/AGENT-MCP.md)).
- **A single workspace.** The right-hand column holds the **Terminal**, where your client runs, and the **Sources**,
  an editor that shows the Git differences of what the agent changed. The **Bench** panel shows the test runs,
  whether the agent or you started them.

### An example: a mistake only the bench reveals

The requirement asks for the PWM on D6 to be off while the button is released. The obvious fix, `OCR0A = 0`, is not
enough. In Fast PWM, the timer lets through a 62.5 ns pulse every period, just as on a real board. The bench measures
it, the agent reads it in the verdict and disconnects OC0A on the second attempt:

```console
$ siliconforge bench run scenarios/pwm-setpoint.json; echo $?
PWM setpoint on D6: fail
  FAIL duty-released dutyCycle on D6: 0.390625 % (expected 0 to 0.1 %)
  ok   duty-held dutyCycle on D6: 75 % (expected 74.5 to 75.5 %)
  ok   frequency frequency on D6: 62500 Hz (expected 62400 to 62600 Hz)
1
```

The full exercise, with and without the Foundry, and how to replay it are described in
[FOUNDRY.md](docs/FOUNDRY.md) (in French).

![The agent runs the scenario from the window's terminal: the board runs the tested firmware](docs/images/agent-terminal.png)

![The log of the agent's calls and the run it started, open in the Bench panel](docs/images/agent-bench.png)

## Your code, a circuit, a visible result

The breadboard brings together a microcontroller and simulated components. Load the `.hex` or `.elf` binary produced
by your toolchain, or pick **Open an example…**. The `demo.hex` firmware, the one you would flash onto a board, blinks
the red LED on D13 and makes the green LED on D6 "breathe" with PWM. Meanwhile, the logic analyser shows the signal.

![SiliconForge: the firmware drives two LEDs on the breadboard, the logic analyser shows the PWM](docs/images/siliconforge.gif)

- **Watch your outputs.** The current of each LED is computed from the circuit (forward voltage, resistor), and a
  PWM-driven LED is lit the way the eye sees it. A TFT screen shows the pixels the firmware wrote.
- **Try your inputs.** Press a button, turn the potentiometer, click a pin to drive it, or inject a signal with the
  generator.
- **Talk to your code.** Send text to the microcontroller and read its replies in the serial monitor.
- **Investigate a problem.** Pause execution, inspect registers and then step through one instruction.
- **Spot a wiring mistake.** An output wired to a rail, two opposite outputs or an overloaded supply are reported.

## A complete bench

Every pin change is recorded with the clock cycle it happens on. The resolution is 62.5 ns at 16 MHz, with no
sampling and whatever the emulation speed. The bottom panel gathers the bench devices, one at a time or side by side:

- **Logic analyser and oscilloscope**: frequency and duty cycle, cursors, edge trigger, UART frame decoding, VCD
  export for GTKWave, PulseView or Surfer.
- **Laboratory power supply**: voltage setpoint, current limit, CV/CC indicators.
- **Variable load** and **multimeter**.
- **Signal generator**: sine, square, triangle or arbitrary waveform, with steps scheduled on the MCU clock.

See the [instruments guide](docs/INSTRUMENTS.md) (in French).

![The supply, the load and the multimeter side by side: 5 V and 50 mA into 100 Ω](docs/images/bench-devices.png)

![The 7-segment counter and the serial frame "3 CR LF" decoded by the logic analyser](docs/images/counter.png)

![The oscilloscope: 3.3 V from the potentiometer on A0 and the 7.8 kHz PWM on D6](docs/images/oscilloscope.png)

## TFT screens checked pixel by pixel

Two reference modules are simulated: the **KMRTM28028** (ILI9341, 240 × 320, SPI) and the **MCUFRIEND 3.5"** shield
(ILI9481, 320 × 480, 8-bit parallel bus). The decoder reads the pin levels to the cycle, so firmware using the
hardware SPI and firmware bit-banging the pins are decoded the same way. The panel can be dragged over the
breadboard, and each connector is labelled with the ATmega pin it is wired to.

A bench scenario compares the screen with a reference image in a `screen` step, so an agent can check that a display
driver draws what is expected. A screen that is off, asleep or without backlight stays black and fails the comparison
([format](docs/CIRCUITS.md#écrans-tft), [bench](docs/BANC.md#écran), in French).

![The ILI9341 screen over SPI: the four quadrants painted by the firmware, the logic analyser set on the bus](docs/images/tft-spi.png)

## Change the circuit

A circuit is a JSON file describing the chip, the components plugged in the holes of the board and the wires.
Several circuits are provided: LEDs and a potentiometer, a 7-segment display, an LED and two buttons, a power bench,
a signal generator, SPI and parallel screens, an LCD1602 character display, parallel and over I2C. Load your own with
`--circuit circuit.json`, **Load circuit…** or drag and drop.

The available components are the LED, the resistor, the push button, the potentiometer, the 7-segment display, the
crystal, the programmable supply, the variable load, the multimeter, the signal generator, the two TFT screens and
the LCD1602 character display (HD44780), parallel or behind an I2C backpack (PCF8574). The
[circuits guide](docs/CIRCUITS.md) (in French) explains how to add one. The [circuit editor](#the-circuit-editor) does all of it without
writing that file.

## Check the pins

The **Pinout** view shows physical pins, their functions and their Arduino names. Indicators follow the levels
as the program runs. Click an input to drive it high or low, then release it, and observe how your code responds.

![The Pinout view in the light theme: the functions of each pin and its level while the firmware runs](docs/images/pinout.png)

The pinout also labels functions of the physical chip that are not yet simulated.

## What you can test today

| Feature | Available |
| --- | --- |
| Firmware | Intel HEX and ELF loading, run, pause, single stepping, reset and adjustable speed |
| ATmega328P | Instructions and cycle timings, internal interrupts, sleep and self-programming |
| Memories | 32 KiB flash, 2 KiB SRAM and 1 KiB EEPROM |
| Inputs and outputs | Ports B, C and D, pull-ups, logic levels and analogue voltages |
| PWM and timing | Timer0: normal, CTC, Fast PWM and Phase Correct PWM |
| Serial communication | Asynchronous USART0, sending and receiving through the serial monitor, frames visible bit by bit on TXD |
| SPI | Master mode, clock edges and data timed to the cycle, loss of master mode through SS |
| TWI (I²C) | Master mode, open-drain lines, edges timed to the cycle, repeated START, status codes, arbitration loss |
| Circuits | Resistive electrical model: LEDs, resistors, buttons, potentiometers, 7-segment display, short-circuit detection |
| Bench devices | Current-limited power supply, variable load, multimeter, signal generator (periodic or arbitrary) |
| Screens | ILI9341 over SPI and ILI9481 over a parallel bus: windows, orientation, RGB565 and 18-bit, sleep, backlight; LCD1602 character display (HD44780) in 4 or 8 bits or through a PCF8574 I2C backpack, busy flag, CGRAM, contrast |
| Instruments | Cycle-exact logic analyser and oscilloscope, measurements, cursors, trigger, UART decoder, VCD export |
| Analogue conversion | Single conversions on A0–A5 and the internal reference |
| Bench scenarios | Versioned tests run without a window or in the Bench panel: stimuli scheduled in cycles, bounded waits, measurements with a verdict, screen comparison, reproducible report and trace |
| Agent control | Local MCP server authenticated by token, built-in terminal for Claude Code, Codex, OpenCode and Mistral Vibe, editor with Git differences |
| Automated tests | Control of simulated time, pins, serial communication and circuit components from a C++ test bench |

**Core qualification:** the ATmega328P is **qualified, with documented exceptions**. Its 85 instructions are checked
in three ways:

- against the AVR manual, with the cycles of every case;
- against the simavr simulator, instruction by instruction on random programs: 150,000 instructions on every build,
  74 million in the long campaign;
- by C programs compiled at `-O0`, `-O2` and `-Os`.

See the [qualification matrix (French)](docs/qualification/README.md).

**Other AVR targets:** the ATtiny424 (tinyAVR 2-series, AVRxt core) and the ATmega2560 are chosen at launch
(`--mcu`), by the circuit of a bench project (`chip.mcu`) or through their examples. On the ATtiny424, the ports, the
TCA0 timer and both USARTs are emulated; on the ATmega2560, code beyond 128 KiB of Flash, Timer0, the four USARTs, SPI,
TWI and EEPROM. The matrix publishes, for each target, the coverage of its instructions and peripherals, with their
limits. An unknown target is refused at launch with a message that says where its name comes from (`--mcu` or the
`chip.mcu` of the circuit) and lists the available ones. A session of the service keeps the chosen target: opened
again, it finds its chip, its pinout and its circuit.

**Current limitations:** Timer1/2, the slave modes of SPI and TWI, watchdog, analogue comparator and external
interrupts are not yet emulated. Their labels on the pinout do not mean they are available. ARM and RISC-V targets are
planned.

## Try SiliconForge

The project currently builds from source. You need **CMake 3.31+** and a compiler with a **C++26** standard library
(GCC 16 in Linux CI). Dependencies are downloaded automatically during configuration. Neither Python nor Node.js is
needed: the repository's tools are written in C++ and built with the rest into `build/tools/`
([study, French](docs/PYTHON-STUDY.md)).

On Linux, also install WebKitGTK 6.0 for the native window: `sudo apt install libwebkitgtk-6.0-dev` on Debian/Ubuntu,
or `webkitgtk6.0-devel` on Fedora. Without an available native engine, the application opens the system browser.

From the repository root:

```bash
cmake -S . -B build
cmake --build build -j
./build/apps/siliconforge/siliconforge
```

The files that instantiate the WebFront application or the bridge take gigabytes of memory to compile: 4.4 GB for a
unit of the application with GCC (5.4 GB with MSVC), up to 3 GB for the bridge or a file of its tests. With Ninja
(`-G Ninja`), whatever `-j` says, the units of the application go one at a time, and the bridge and its tests one at a
time beside them; `-DSILICONFORGE_APPLICATION_COMPILE_JOBS=<n>` and `-DSILICONFORGE_HEAVY_COMPILE_JOBS=<n>` change those
numbers on a machine with more memory.

The **Open an example…** menu loads a [prebuilt firmware](firmware/README.md) with its circuit: LEDs and PWM, the
7-segment counter, buttons, serial echo, PWM setpoint, SPI screen, LCD1602 character display (parallel and I2C),
Timer0 interrupts. No AVR compiler is needed.

To try your own code, give the path of your ATmega328P binary on the command line, or use **Load firmware…** in the
application. You do not need to flash a physical board.

### With your agent

Start `siliconforge` from your firmware project's directory. Open the **Terminal** tab and pick your client among
the installed ones. It starts in the project, with the window's MCP tools already configured for Claude Code, Codex
and OpenCode. Mistral Vibe needs a one-off configuration, described in the [guide (French)](docs/AGENT-MCP.md).
Give the agent the requirement, ideally as a scenario in `scenarios/`, and follow its work on the board, in the
**Agent** log and in the **Sources** tab.

### As an online service

`siliconforge --saas` serves the interface without a window, on port 8080, for a public demonstrator
([ADR 0012, French](docs/adr/0012-double-nature-et-mode-saas.md)). Each visit of `/` opens a **session** at the URL
`/s/<id>/`, with its own emulation and its own working directory: keeping the URL is enough to come back, sharing it is
enough to drive the same emulation together. The interface shows that link with a button that copies it, and reminds
that whoever has it drives the session. An unknown or expired identifier leads to a page that offers a new session.

What gives access to the machine is removed or bounded: no **Terminal** tab and no MCP server, an editor and a bench
confined to the directory of the session (`<data>/sessions/<id>/`, at most 16 MiB and 256 files, seeded with the
sources and the scenario of the examples when it is created), bounded uploads (256 KiB of JSON, 1 MiB of firmware), a
speed capped at real time (`--max-speed`) and scenarios limited to 60 simulated seconds. The service bounds its
sessions too:

| Option | Role | Default |
| --- | --- | --- |
| `--data <dir>` | where the sessions are kept | `.siliconforge` |
| `--max-sessions <n>` | emulations in memory; beyond, the "server full" page tries again by itself | number of cores |
| `--grace <s>` | delay before the emulation of a session without a connected page stops | 600 |
| `--max-pending <n>` | sessions handed out and never opened, kept in memory for 10 minutes | 1024 |
| `--max-stored-sessions <n>` | sessions stored on disk | 10000 |
| `--session-days <d>` | a session unused for that long is deleted | 30 |

The circuit, the microcontroller and the firmware of the command line are those of every new session.

The executable embeds the interface and is all a deployment needs. Locally, `siliconforge --saas` serves
<http://localhost:8080/>; on a server, the same executable runs as a hardened systemd service behind Caddy, which
terminates HTTPS, with `--origin https://<domain>`. Every option has an environment variable (`SILICONFORGE_DATA`,
`SILICONFORGE_ORIGIN`…). The [deployment guide](docs/SAAS.md) (in French) describes installing, updating, configuring
and purging the sessions.

A session survives the end of its emulation. Its state is saved in `session.json`, which names the last firmware loaded
and an uploaded MCU description, kept in `.session/` (the editor neither shows nor changes these files), within a second of each change and when
it stops: the microcontroller, the circuit with its components moved, the firmware, the speed, what was set on the
components and the settings of the page (instruments, devices shown, pins driven). The sources of the editor and the
runs of the bench are files of the session already. Whoever comes back to the URL within the grace delay finds the
emulation as it was; later, the session is opened again from its directory and the microcontroller starts from a
reset, its firmware loaded. A state that cannot be read, entirely or in part, or of another version never prevents the
session from opening: it starts from what could be read, and the page says what is missing.

## Automate your checks

You can run firmware headlessly, accelerate simulated time and collect its serial output:

```bash
./build/apps/siliconforge/siliconforge --headless --speed max --duration 5 firmware/prebuilt/uart_echo.hex
```

A [bench scenario](docs/BANC.md) describes a test in a JSON file versioned with the project: circuit, firmware,
stimuli, bounded waits, expected measurements and images. `siliconforge bench` runs it and keeps the report and the
trace in `.siliconforge/runs/`:

```bash
./build/apps/siliconforge/siliconforge bench run scenarios/pwm-setpoint.json
```

The [C++ test bench](include/siliconforge/testing/Bench.hpp) lets you send data, change inputs and check replies
or signal periods reproducibly. Plugged in a circuit, it sees what the user sees: `bench.press("button-d2")`,
`bench.component("led-d13").brightness()`. The [firmware tests](tests/integration/FirmwareTests.cpp) provide examples.
Run the project’s tests with:

```bash
ctest --test-dir build --output-on-failure
```

## Describe a microcontroller

The chip parameters, instruction timings, peripherals and pinouts come from versioned JSON files.
`--mcu-file chip.json` loads a description without recompiling, and `--mcu-path directory` discovers a whole
directory of them. The interface also accepts these files through **Load MCU…** or drag and drop. The
[format and ATDF import guide](docs/MCU-DESCRIPTIONS.md) (in French) details the procedure.

## Next steps

SiliconForge is a demonstrator. The next developments include:

- **Local inference.** Models running on the machine will interpret what the bench captures, sound and images in
  particular. The agent will then be able to reason about what a circuit emits or displays, not only about logic
  levels and voltages.
- **SaaS mode** ([epic #90](https://github.com/ambroise-leclerc/SiliconForge/issues/90)). SiliconForge online, with
  one session per URL that can be found again and shared, with nothing to install.
- **FPGAs next to microcontrollers** ([epic #294](https://github.com/ambroise-leclerc/SiliconForge/issues/294),
  [ADR 0014, French](docs/adr/0014-cibles-programmables-et-fpga.md), [where it stands, French](docs/FPGA.md)). A
  first step is there: the Gowin chip of a Sipeed Tang Nano 4K or 9K is chosen as an environment, plugged into the
  circuit, and runs the design Yosys synthesised from your Verilog, loaded as a firmware is; an example blinks a LED.
  From the window, a design is started for a Tang Nano board, built with the open toolchain (OSS CAD Suite) down to
  the bitstream, its errors are read in the editor, as are what it takes of the chip and the frequency it reaches,
  and its internal signals are watched ([the journey, French](docs/FPGA.md#le-parcours-dans-la-fenêtre)). The
  bitstream is programmed into the board from the window (openFPGALoader), and the project is exported for Gowin EDA,
  the tools of the maker of the chip: neither step was tried on a real board or in Gowin EDA. The engine is checked
  against Icarus Verilog and is still slower than real time at 27 MHz. A design written in VHDL runs too, synthesised
  by GHDL ([checked on Linux, French](docs/FPGA.md#en-vhdl); the Windows distribution of the open toolchain has no
  GHDL). A design makes its clocks with the internal oscillator and the PLLs of the chip
  ([internal clocks, French](docs/FPGA.md#horloges-internes)) ([ADR 0015, French](docs/adr/0015-ihm-environnements.md)).
- **A first physical target** ([#65](https://github.com/ambroise-leclerc/SiliconForge/issues/65)): extending the
  bench to a real board.

## Further reading

- [The agent in the window: MCP tools that load, act and measure in front of you](docs/AGENT-MCP.md) (in French)
- [Agent terminal: Claude Code, Codex, OpenCode or Mistral Vibe in the window](docs/TERMINAL.md) (in French)
- [Source editor: read and edit what the agent changed, with the Git differences](docs/EDITOR.md) (in French)
- [Programmable bench: scenarios and `siliconforge bench`](docs/BANC.md) (in French)
- [The online demonstrator: locally, then on a server over HTTPS](docs/SAAS.md) (in French)
- [The PWM correction loop: from the requirement to a reproducible measurement, with and without the Foundry](docs/FOUNDRY.md) (in French)
- [Instruments and bench devices](docs/INSTRUMENTS.md) (in French)
- [Component and circuit format, TFT screens included](docs/CIRCUITS.md) (in French)
- [Demonstration firmware](firmware/README.md)
- [Microcontroller descriptions and model limitations](docs/MCU-DESCRIPTIONS.md) (in French)
- [Core qualification: method (French)](docs/QUALIFICATION.md) and [matrix per chip](docs/qualification/README.md)
- [Architecture and contributing](docs/ARCHITECTURE.md)
- [WebFront 1.7.0: upgrade, adoption and decisions (French)](docs/WEBFRONT-1.7.md) (earlier reports: [1.5](docs/WEBFRONT-1.5.md), [1.4](docs/WEBFRONT-1.4.md), [1.3](docs/WEBFRONT-1.3.md), [1.2](docs/WEBFRONT-1.2.md), [1.0](docs/WEBFRONT-1.0.md), [0.9](docs/WEBFRONT-0.9.md), [0.8](docs/WEBFRONT-0.8.md), [0.7](docs/WEBFRONT-0.7.md))
- [Changelog: what each version changes](docs/CHANGELOG.md) (in French)
- [Project direction](docs/adr)

## Copyright

© 2026 Ambroise Leclerc. All rights reserved.

The source code of SiliconForge is public so that it can be read, but it is not released under an open-source
licence: no right to use, modify or redistribute it is granted beyond viewing and forking as GitHub's Terms of
Service allow. Third-party components retain their own licences.
