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

# Tang Nano 9K: GW1NR-LV9QN88P (Tang_nano_9K_3674_schematics, headers J5 and J6, 2 x 24 pins, the rows 22.86 mm
# apart). J6 above, J5 below; position 1 at the USB-C end (left), 24 at the HDMI end (right). The back of the board
# prints the number of the pin beside each position. The LEDs, the keys and the 1.8 V they hang on have no header pin.
j6 = [63, 86, 85, 84, 83, 82, 81, 80, 79, 77, 76, 75, 74, 73, 72, 71, 70, "5V", 48, 49, 31, 32, "GND", "3V3"]
j5 = [38, 37, 36, 39, 25, 26, 27, 28, 29, 30, 33, 34, 40, 35, 41, 42, 51, 53, 54, 55, 56, 57, 68, 69]
points = headers({1: j6, 10: j5}, lambda position: position + 2)
led_pins = [10, 11, 13, 14, 15, 16]
key_pins = {"s1": 4, "s2": 3}
points.append({"name": "1V8", "net": "1V8", "internal": True})
points += [{"name": str(pin), "pin": pin, "internal": True} for pin in led_pins + sorted(key_pins.values())]
components = []
for number, pin in enumerate(led_pins, start=1):
    # LED1 to LED6: the anode on the 1.8 V of the bank, the cathode on the pin, no resistor on the schematic. Their
    # colour and their forward voltage are not in it: 1.6 V leaves 8 mA through the 25 ohm of a pin driven low.
    components.append({"id": f"led{number}", "type": "led", "at": {"anode": "@1V8", "cathode": f"@{pin}"},
                       "properties": {"color": "yellow", "forwardVoltage": 1.6}})
for key, pin in key_pins.items():
    # A key to ground with its pull-up of 10 kohm to 1.8 V.
    components.append({"id": key, "type": "push-button", "at": {"a": f"@{pin}", "b": "@GND"}})
    components.append({"id": f"r-{key}", "type": "resistor", "at": {"a": "@1V8", "b": f"@{pin}"}, "properties": {"resistance": 10000}})
write({
    "formatVersion": 1,
    "id": "tang-nano-9k",
    "name": "Tang Nano 9K",
    "description": "A GW1NR-9 soldered on a Sipeed Tang Nano 9K (70 x 26 mm), laid beside the breadboard: its two headers of 24 pins are wired to it with jumper wires. A 27 MHz oscillator is on pin 52, six LEDs on pins 10, 11, 13, 14, 15 and 16 (lit when the pin is low), the keys S1 and S2 on pins 4 and 3 (low when pressed).",
    "mcu": ["gw1nr-9"],
    "mount": "standalone",
    "size": [28, 11],
    # VCCO of the bank 3 (pins 3 to 16 and 79 to 88: the LEDs, the keys and eight header pins); the banks 1 and 2 are at 3.3 V.
    "banks": {"3": 1.8},
    "points": points,
    "components": components,
    "catalog": {"category": "boards", "keywords": ["tang", "nano", "9k", "sipeed", "gowin", "fpga"]},
})
