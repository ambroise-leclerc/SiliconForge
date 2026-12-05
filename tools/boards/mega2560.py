#!/usr/bin/env python3
"""Writes boards/mega2560/board.json: the connectors of a board in the Mega 2560 format (#130).

The table is the public one of the board (the Arduino Mega 2560 Rev3 schematic): each silkscreen name and the port of
the ATmega2560 that it reaches. The pin numbers are looked up in mcus/atmega2560.json by port, so that the TQFP100
numbering has one source; tests/unit/CircuitStandaloneTests.cpp checks the whole table again from the ports.
Run from the root of the repository: python3 tools/boards/mega2560.py
"""
import json

mcu = json.load(open("mcus/atmega2560.json"))
pin_of = {p["port"]: p["n"] for p in mcu["package"]["pins"] if p.get("port")}

digital = {0: "PE0", 1: "PE1", 2: "PE4", 3: "PE5", 4: "PG5", 5: "PE3", 6: "PH3", 7: "PH4", 8: "PH5", 9: "PH6", 10: "PB4", 11: "PB5",
           12: "PB6", 13: "PB7", 14: "PJ1", 15: "PJ0", 16: "PH1", 17: "PH0", 18: "PD3", 19: "PD2", 20: "PD1", 21: "PD0"}
for i in range(8):
    digital[22 + i] = f"PA{i}"      # D22..D29: PA0..PA7
    digital[37 - i] = f"PC{i}"      # D37..D30: PC0..PC7
digital.update({38: "PD7", 39: "PG2", 40: "PG1", 41: "PG0"})
for i in range(8):
    digital[49 - i] = f"PL{i}"      # D49..D42: PL0..PL7
digital.update({50: "PB3", 51: "PB2", 52: "PB1", 53: "PB0"})
analog = {i: f"PF{i}" for i in range(8)} | {8 + i: f"PK{i}" for i in range(8)}

points = []
def add(name, at, **what):
    points.append({"name": name, "at": at, **what})

# Top edge: the header of the SCL/SDA/AREF side, then D7..D0, then the communication header D14..D21.
for x, name in zip(range(3, 13), ["SCL", "SDA", "AREF", "GND-T", "D13", "D12", "D11", "D10", "D9", "D8"]):
    if name == "SCL":
        add(name, [x, 1], sameAs="D21")
    elif name == "SDA":
        add(name, [x, 1], sameAs="D20")
    elif name == "AREF":
        add(name, [x, 1], pin=pin_of["AREF"] if "AREF" in pin_of else 98)
    elif name == "GND-T":
        add(name, [x, 1], net="GND")
    else:
        add(name, [x, 1], pin=pin_of[digital[int(name[1:])]])
for x, d in zip(range(14, 22), range(7, -1, -1)):
    add(f"D{d}", [x, 1], pin=pin_of[digital[d]])
for x, d in zip(range(24, 32), range(14, 22)):
    add(f"D{d}", [x, 1], pin=pin_of[digital[d]])
# Bottom edge: power, then A0..A7 and A8..A15.
add("RESET", [5, 19], pin=30)
add("3V3", [6, 19], net="3V3")
add("5V", [7, 19], net="5V")
add("GND", [8, 19], net="GND")
add("GND-2", [9, 19], net="GND")
add("VIN", [10, 19], net="VIN")
for x, a in zip(range(13, 21), range(0, 8)):
    add(f"A{a}", [x, 19], pin=pin_of[analog[a]])
for x, a in zip(range(22, 30), range(8, 16)):
    add(f"A{a}", [x, 19], pin=pin_of[analog[a]])
# Right edge: two rows of 16, the even pins on the outside.
for row in range(16):
    add(f"D{22 + 2 * row}", [37, 3 + row], pin=pin_of[digital[22 + 2 * row]])
    add(f"D{23 + 2 * row}", [35, 3 + row], pin=pin_of[digital[23 + 2 * row]])
add("5V-2", [35, 19], net="5V")
add("GND-3", [37, 19], net="GND")
# Nodes of the parts soldered on the board.
add("LED-L", None, internal=True)
add("LED-PWR", None, internal=True)
# The two legs of the quartz: on the XTAL pins of the chip (33, 34), which are no port of the emulation.
add("XTAL1", None, internal=True)
add("XTAL2", None, internal=True)
for point in points:
    if point["at"] is None:
        del point["at"]

board = {
    "formatVersion": 1,
    "id": "mega2560",
    "name": "Mega 2560 board",
    "description": "An ATmega2560 soldered on a board in the Mega 2560 format (101.6 x 53.3 mm), laid beside the breadboard: the connectors are wired to it with jumper wires. The LED L is on D13.",
    "mcu": ["atmega2560"],
    "mount": "standalone",
    "size": [40, 21],
    "points": points,
    "components": [
        {"id": "r-l", "type": "resistor", "at": {"a": "@D13", "b": "@LED-L"}, "properties": {"resistance": 1000}},
        {"id": "led-l", "type": "led", "at": {"anode": "@LED-L", "cathode": "@GND"}, "properties": {"color": "yellow", "forwardVoltage": 2.0}},
        {"id": "r-pwr", "type": "resistor", "at": {"a": "@5V", "b": "@LED-PWR"}, "properties": {"resistance": 1000}},
        {"id": "led-pwr", "type": "led", "at": {"anode": "@LED-PWR", "cathode": "@GND"}, "properties": {"color": "green"}},
        {"id": "y-clock", "type": "crystal", "at": {"a": "@XTAL1", "b": "@XTAL2"}, "properties": {"frequency": 16000000}},
    ],
    "catalog": {"category": "boards", "keywords": ["mega", "2560", "arduino", "avr"]},
}

def line(value):
    return json.dumps(value, ensure_ascii=False, separators=(", ", ": "))

with open("boards/mega2560/board.json", "w") as out:
    out.write("{\n")
    for key in ("formatVersion", "id", "name", "description", "mcu", "mount", "size"):
        out.write(f'  "{key}": {line(board[key])},\n')
    out.write('  "points": [\n')
    out.write(",\n".join("    " + line(p) for p in points))
    out.write('\n  ],\n  "components": [\n')
    out.write(",\n".join("    " + line(c) for c in board["components"]))
    out.write(f'\n  ],\n  "catalog": {line(board["catalog"])}\n}}\n')
