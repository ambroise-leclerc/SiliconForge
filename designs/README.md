# Designs shipped with the application

Each directory holds a design for an FPGA: its source, the netlist Yosys made of it (what SiliconForge loads, see
[docs/FPGA.md](../docs/FPGA.md)) and the constraints that place it on a board.

```sh
cd blink
yosys -q -p "read_verilog blink.v; hierarchy -check -top blink; proc; opt; memory -nomap; opt; write_json blink.json"
```

A design written in VHDL goes through GHDL, which writes it as Verilog, then through the same command, which also hides
the wires GHDL numbers (checked with GHDL
6.1.0 on Windows, and on Linux with the GHDL of the OSS CAD Suite; the suite for Windows has none):

```sh
cd blink-vhdl
ghdl synth --std=08 --out=verilog blink.vhd -e blink > blink.v   # Not kept: only the netlist is
yosys -q -p "read_verilog blink.v; rename -hide */w:n[0123456789]*; hierarchy -check -top blink; proc; opt; memory -nomap; opt; write_json blink.json"
```

A design that releases a pin (`assign sda = oe ? 1'b0 : 1'bz;`, a bidirectional port) needs the `tribuf` pass, which
makes a tristate buffer of it: `proc; tribuf; opt; memory -nomap; opt`.

A design may instantiate the I/O buffers of Gowin (`IBUF`, `OBUF`, `TBUF`, `IOBUF`): declare them from the library of
Yosys (`read_verilog -lib +/gowin/cells_sim.v`) and drop the unused ones (`hierarchy -check -top <top> -purge_lib`).

| Design | Board | What it does |
|---|---|---|
| `blink` | Sipeed Tang Nano 4K (`tang-nano-4k.cst`) | The LED of the board (pin 10) blinks with a period of 0.62 s; the key S2 (pin 15) holds it off |
| `blink` | Sipeed Tang Nano 9K (`tang-nano-9k.cst`) | The same netlist on a GW1NR-9: the LED 1 (pin 10, lit when the pin is low), the key S2 (pin 3), the 27 MHz clock of the pin 52. The key held leaves the LED lit |
| `blink-vhdl` | Sipeed Tang Nano 4K (`tang-nano-4k.cst`) | The twin of `blink` written in VHDL (`blink.vhd`): the netlist GHDL made of it counts and blinks as the Verilog one does |
| `counter` | Sipeed Tang Nano 9K (`tang-nano-9k.cst`) | A binary counter on the six LEDs of the board, four counts a second, a lit LED being a 1; the key S1 (pin 4) holds it at zero, the key S2 (pin 3) stops it |
| `pwm` | Sipeed Tang Nano 4K (`tang-nano-4k.cst`) | The LED of the board breathes: a pulse 824 times a second whose width goes up then down in 255 steps, 0.62 s a breath; the key S2 holds the width |
| `segments` | Sipeed Tang Nano 4K (`tang-nano-4k.cst`) | The digits 0 to 9 on a 7-segment display wired to the pins 39, 40, 41, 42, 43, 47 and 48 (the segments a to g), a digit every half second, from a table that Yosys makes a ROM; the key S2 holds the digit |
| `clocks` | Sipeed Tang Nano 4K (`tang-nano-4k.cst`) | Two LEDs blink once a second by clocks made inside the chip: the LED of the board by a PLL, the one on the pin 39 by the internal oscillator; the key S2 resets the PLL. Its command reads the Gowin primitives first, see `docs/FPGA.md`, « Horloges internes » |
| `hello` | Sipeed Tang Nano 4K (`tang-nano-4k.cst`) | "Hello, FPGA!" at 115200 baud on the pin 18, four times a second, read from a ROM; the LED of the board changes at each message; the key S2 holds the next one |

The pin numbers are those of the schematics of Sipeed (see `boards/tang-nano-4k`, `boards/tang-nano-9k` and
[docs/FPGA.md](../docs/FPGA.md)).
