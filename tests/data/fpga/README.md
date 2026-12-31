# Netlists and reference traces for the tests of the FPGA engine

Each `<name>.json` here is what Yosys wrote for `<name>.v`, committed so that the tests need no Yosys. They were made
with Yosys 0.72 and Icarus Verilog 14.0 (OSS CAD Suite of 2026-12-28). With `yosys`, `iverilog` and `vvp` on the PATH:

```sh
node regenerate.js            # every design; or: node regenerate.js alu wide
yosys -q -p "read_verilog values.v; proc; write_json values.json"
```

`regenerate.js` lists the designs and the Yosys commands of each netlist. The nominal one, `proc; opt; memory -nomap;
opt`, stops at the generic cells of Yosys (`$add`, `$mux`, `$dff`…), word by word, before any mapping to the cells of
a vendor: what the engine runs (ADR 0014). `alu` is also mapped to gates (`alu.gates.json`) and to lookup tables
(`alu.lut.json`).

`vhdl_twin.ghdl.json` and `vhdl_twin.plugin.json` are made from `vhdl_twin.vhd` (the commands are at its head): the
first through the Verilog `ghdl synth` writes (GHDL 6.1.0, the release for Windows), the second through the Yosys
plugin of GHDL (7.0.0-dev, OSS CAD Suite for Linux of 2026-12-28). `vhdl_twin.v` says the same in Verilog:
`regenerate.js` makes its netlist and its trace as for the others, and both replay that trace too (#299).

`tristate.json` is `tristate.v` through the `tribuf` pass, which makes tristate buffers of the pins that are released
(the command is at the head of the source); it has no trace: its pins are checked on the chip (#345).

`gowin_io.json` is `gowin_io.v`, which instantiates the I/O buffers of Gowin: they stay black boxes in the netlist,
and a Gowin chip runs its own model of each (`fpgas/primitives/gowin.v`, #344). The command is at the head of the
source.

`gowin_clocks.v` and `gowin_cascade.v` make their clocks inside the chip, with its oscillator and its PLL (#344). The
command is at the head of each; the paths of the Yosys of the machine are shortened to `+/gowin/...` in the netlists.


`usage/blink.json` and `usage/ram.json` are not netlists: they are what Yosys reports with `stat -json` once
`designs/blink/blink.v` and `usage/ram.v` are synthesized for a Gowin chip (`synth_gowin`; the command is at the head
of `usage/ram.v`). They are read as what a design uses of a chip (`tests/integration/BuildTests.cpp`, #346).

`timing/blink-tang-nano-4k.json` and `timing/blink-tang-nano-9k.json` are what nextpnr-himbaechel reports
(`--report`) once `designs/blink/blink.v` is placed and routed for each board, at 27 MHz (the commands are in
`docs/PROJECT.md`). Their critical paths are left out: they name the sources by their path on the machine that ran
the tools. They are read as what place and route says of a design (`tests/integration/BuildTests.cpp`, #381).

`values.json` is written before the memories are collected: it shows how Yosys writes texts, ranges and a memory.

## Traces

`<name>.trace` is what Icarus Verilog computes for `<name>.v`, the reference the engine is compared with
(`tests/unit/FpgaDesignTests.cpp`). Its inputs are drawn by `regenerate.js`, from a generator of its own:

```text
clock clk                  the port that is the clock, or -
inputs button:1 d:8        the other inputs and their widths
outputs led:1 count:4
> 1 00101100               a step: the value of each input, most significant bit first
A 0 0000                   the outputs once the inputs are applied
R 0 0001                   after the rising edge of the clock
F 0 0001                   after its falling edge
```

A design without a clock has only the `A` lines. An `x` in an output is a bit the reference does not define (a
division by zero, a register before its first edge): it is not compared.
