# Designs shipped with the application

Each directory holds a design for an FPGA: its source, the netlist Yosys made of it (what SiliconForge loads, see
[docs/FPGA.md](../docs/FPGA.md)) and the constraints that place it on a board.

```sh
cd blink
yosys -q -p "read_verilog blink.v; hierarchy -check -top blink; proc; opt; memory -nomap; opt; write_json blink.json"
```

| Design | Board | What it does |
|---|---|---|
| `blink` | Sipeed Tang Nano 4K (`tang-nano-4k.cst`) | The LED of the pin 10 blinks with a period of 0.62 s; the key of the pin 15 holds it off |
| `blink` | Sipeed Tang Nano 9K (`tang-nano-9k.cst`) | The same netlist on a GW1NR-9: the LED of the pin 10, the key of the pin 3, the 27 MHz clock of the pin 52 |
| `hello` | Sipeed Tang Nano 4K (`tang-nano-4k.cst`) | "Hello, FPGA!" at 115200 baud on the pin 18, four times a second, read from a ROM; the LED of the pin 10 changes at each message; the key of the pin 15 holds the next one |
