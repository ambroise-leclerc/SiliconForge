# Netlists for the tests of the FPGA engine

Each `<name>.json` here is what Yosys wrote for `<name>.v`, committed so that the tests need no Yosys. They were made
with Yosys 0.72 (OSS CAD Suite of 2026-12-28), from this directory:

```sh
yosys -q -p "read_verilog blink.v; hierarchy -check -top blink; proc; opt; memory -nomap; opt; write_json blink.json"
yosys -q -p "read_verilog hierarchy.v; hierarchy -check -top hierarchy; proc; opt; write_json hierarchy.json"
yosys -q -p "read_verilog values.v; proc; write_json values.json"
```

`proc; opt; memory -nomap; opt` stops at the generic cells of Yosys (`$add`, `$mux`, `$dff`…), word by word, before any
mapping to the cells of a vendor: what the engine runs (ADR 0014).

`values.json` is written before the memories are collected: it shows how Yosys writes texts, ranges and a memory.
