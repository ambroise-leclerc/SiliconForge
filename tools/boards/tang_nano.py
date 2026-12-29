#!/usr/bin/env python3
"""Writes boards/tang-nano-4k/board.json: the headers and the soldered parts of a Sipeed Tang Nano 4K (#343).

The tables are those of the schematic of Sipeed (Tang_Nano_4K_3603_Schematic, headers P6 and P7, 2 x 22 pins at
2.54 mm, the rows 20.32 mm apart): for each position, the pin of the QFN48 or the supply it carries. The board is drawn
with its USB-C socket on the left: position 22 of both headers is at that end, P7 is the upper row, P6 the lower one.
A point is named as the pinout of Sipeed names it: by the number of the pin of the package.
tests/unit/CircuitTangNanoTests.cpp checks the table again from a second copy.
Run from the root of the repository: python3 tools/boards/tang_nano.py
"""
import json

def line(value):
    return json.dumps(value, ensure_ascii=False, separators=(", ", ": "))

def write(board):
    with open(f"boards/{board['id']}/board.json", "w", newline="\n") as out:
        out.write("{\n")
        for key in ("formatVersion", "id", "name", "description", "mcu", "mount", "size", "banks"):
            out.write(f'  "{key}": {line(board[key])},\n')
        out.write('  "points": [\n')
        out.write(",\n".join("    " + line(p) for p in board["points"]))
        out.write('\n  ],\n  "components": [\n')
        out.write(",\n".join("    " + line(c) for c in board["components"]))
        out.write(f'\n  ],\n  "catalog": {line(board["catalog"])}\n}}\n')

def headers(rows, columns):
    """The points of two headers: `rows` is {row: [what each position carries, from position 1]}, `columns` gives
    the column of a position. A number is a pin of the package, a text a supply; a second GND is GND-2."""
    points, seen = [], {}
    for row, carried in rows.items():
        for position, what in enumerate(carried, start=1):
            at = [columns(position), row]
            if isinstance(what, int):
                points.append({"name": str(what), "at": at, "pin": what})
            else:
                seen[what] = seen.get(what, 0) + 1
                points.append({"name": what if seen[what] == 1 else f"{what}-{seen[what]}", "at": at, "net": what})
    return points

# Tang Nano 4K: GW1NSR-LV4CQN48P. P7 above, P6 below; position 1 at the HDMI end (right), 22 at the USB-C end (left).
p7 = [31, 32, 34, 35, 10, 39, 40, 41, 42, 43, 47, 48, 1, 46, 44, "2V5", "3V3", 6, 3, 4, 7, 14]
p6 = [30, 29, 28, 27, 23, 22, 21, 20, 19, 18, 17, 13, 16, 9, 8, 33, 2, "1V8", "GND", "GND", "5V", 15]
points = headers({1: p7, 9: p6}, lambda position: 23 - position)
points.append({"name": "LED-K", "internal": True})
write({
    "formatVersion": 1,
    "id": "tang-nano-4k",
    "name": "Tang Nano 4K",
    "description": "A GW1NSR-4C soldered on a Sipeed Tang Nano 4K (60 x 22.9 mm), laid beside the breadboard: its two headers of 22 pins are wired to it with jumper wires. A 27 MHz oscillator is on pin 45, the LED on pin 10 (lit when the pin is high), the keys S1 and S2 on pins 14 and 15 (low when pressed).",
    "mcu": ["gw1nsr-4c"],
    "mount": "standalone",
    "size": [24, 10],
    # VCCO of the banks 2 (pins 27 to 35) and 3 (pins 13 to 23); the banks 0 and 1 are at 3.3 V, as the chip.
    "banks": {"2": 2.5, "3": 1.8},
    "points": points,
    "components": [
        # DS3 with R32 (330 ohm) to ground, and R48 (1 kohm) that holds the MODE pin low. The LED gets 3.9 mA from a pin at
        # 3.3 V: that is its full brightness here (its colour and its forward voltage are not in the schematic).
        {"id": "led", "type": "led", "at": {"anode": "@10", "cathode": "@LED-K"}, "properties": {"color": "green", "forwardVoltage": 2.0, "nominalCurrent": 0.004}},
        {"id": "r-led", "type": "resistor", "at": {"a": "@LED-K", "b": "@GND"}, "properties": {"resistance": 330}},
        {"id": "r-mode", "type": "resistor", "at": {"a": "@10", "b": "@GND"}, "properties": {"resistance": 1000}},
        # S1 and S2 to ground, each with its pull-up of 100 kohm to 1.8 V (R31, R40).
        {"id": "s1", "type": "push-button", "at": {"a": "@14", "b": "@GND"}},
        {"id": "r-s1", "type": "resistor", "at": {"a": "@1V8", "b": "@14"}, "properties": {"resistance": 100000}},
        {"id": "s2", "type": "push-button", "at": {"a": "@15", "b": "@GND"}},
        {"id": "r-s2", "type": "resistor", "at": {"a": "@1V8", "b": "@15"}, "properties": {"resistance": 100000}},
    ],
    "catalog": {"category": "boards", "keywords": ["tang", "nano", "4k", "sipeed", "gowin", "fpga"]},
})
