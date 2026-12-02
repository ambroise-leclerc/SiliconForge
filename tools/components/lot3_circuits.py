#!/usr/bin/env python3
"""Generates the four circuits of the examples of lot 3 (#133) in circuits/: python3 tools/components/lot3_circuits.py.

The ATmega328P sits in column 6, as in the other demonstrations; its supply pins feed the rails."""
import json
import pathlib

circuits = pathlib.Path(__file__).resolve().parents[2] / "circuits"
BASE = [("b12", "B+12", "red"), ("a13", "B-13", "black"), ("i14", "T+14", "red"), ("j12", "T-12", "black")]


def wires(items):
    return [{"from": a, "to": b, "color": c} for a, b, c in items]


def write(name, title, description, columns, components, extra):
    data = {"formatVersion": 1, "name": title, "description": description,
            "board": {"type": "breadboard", "columns": columns},
            "chip": {"mcu": "atmega328p", "column": 6},
            "components": components, "wires": wires(BASE + extra)}
    (circuits / f"{name}.json").write_text(json.dumps(data, indent=2) + "\n")


# 74HC595 chaser: SER D11, SRCLK D13, RCLK D10; the eight outputs through 330 ohm to LEDs.
outputs = ["d23", "g22", "g23", "g24", "g25", "g26", "g27", "g28"]
parts = [{"id": "u1", "type": "shift-register-74hc595",
          "at": {"qb": "f22", "qc": "f23", "qd": "f24", "qe": "f25", "qf": "f26", "qg": "f27", "qh": "f28", "gnd": "f29",
                 "vcc": "e22", "qa": "e23", "ser": "e24", "oe": "e25", "rclk": "e26", "srclk": "e27", "srclr": "e28", "qhs": "e29"}}]
extra = [("a22", "B+22", "red"), ("j29", "T-29", "black"), ("a25", "B-25", "black"), ("a28", "B+28", "red"),
         ("i17", "a24", "blue"), ("i15", "a27", "green"), ("i18", "a26", "yellow")]
for k, source in enumerate(outputs):
    # Even outputs on the upper half of the board, odd ones on the lower half, 6 columns apart on each half.
    c = 30 + 3 * k
    top = k % 2 == 0
    rows = ("g", "h", "i", "T-", "j") if top else ("d", "c", "b", "B-", "a")
    parts.append({"id": f"r{k}", "type": "resistor", "at": {"a": f"{rows[1]}{c}", "b": f"{rows[1]}{c + 2}"}, "properties": {"resistance": 330}})
    parts.append({"id": f"led{k}", "type": "led", "at": {"anode": f"{rows[2]}{c + 2}", "cathode": f"{rows[2]}{c + 3}"},
                  "properties": {"color": "red", "forwardVoltage": 1.8}, "view": {"offset": [0, -26 if top else 26]}})
    extra += [(source, f"{rows[0]}{c}", "yellow"), (f"{rows[4]}{c + 3}", f"{rows[3]}{c + 3}", "black")]
write("shift-register-chase", "74HC595 chaser",
      "An ATmega328P and a 74HC595 on a breadboard: SER on D11, SRCLK on D13, RCLK on D10, eight LEDs on QA to QH through 330 ohm resistors. With shift_register_chase.hex the hardware SPI walks one lit LED up and down the outputs every 100 ms.",
      54, parts, extra)

# Servo: signal D9, potentiometer on A0.
write("servo-sweep", "Servo and potentiometer",
      "An ATmega328P, a servo on D9 and a potentiometer on A0. With servo_sweep.hex the horn follows the potentiometer from 45 to 135 degrees (pulses of 1 to 2 ms every 20 ms).",
      30,
      [{"id": "servo", "type": "servo", "at": {"gnd": "j22", "vcc": "j23", "signal": "j24"}},
       {"id": "pot-a0", "type": "potentiometer", "at": {"a": "g26", "wiper": "g27", "b": "g28"}, "properties": {"resistance": 10000}, "view": {"offset": [0, -27]}}],
      [("h22", "T-22", "black"), ("h23", "T+23", "red"), ("i19", "h24", "orange"), ("h11", "h27", "blue"), ("h26", "T-26", "black"), ("h28", "T+28", "red")])

# WS2812: DIN on D6.
write("ws2812-rainbow", "WS2812 rainbow",
      "An ATmega328P and a strip of eight WS2812B LEDs on D6. With ws2812_rainbow.hex the colours go round the strip, a step every 50 ms.",
      30,
      [{"id": "strip", "type": "ws2812-strip", "at": {"gnd": "j22", "vcc": "j23", "din": "j24", "dout": "j25"}, "properties": {"count": 8}}],
      [("h22", "T-22", "black"), ("h23", "T+23", "red"), ("b17", "h24", "green")])

# Thermostat: DS18B20 on D4 with its pull-up, relay module on D5 switching a heater LED.
write("thermostat", "Thermostat",
      "An ATmega328P, a DS18B20 on D4 with its 4.7 kohm pull-up, a relay module on D5 (active low) that lights a heater LED below 23.5 degrees. With thermostat.hex the temperature goes to the serial port every second. Turn the sensor in the inspector to see the relay follow.",
      45,
      [{"id": "sensor", "type": "ds18b20", "at": {"gnd": "j22", "dq": "j23", "vdd": "j24"}, "properties": {"serial": 1}},
       {"id": "pullup", "type": "resistor", "at": {"a": "h23", "b": "h26"}, "properties": {"resistance": 4700}},
       {"id": "relay", "type": "relay-module", "at": {"gnd": "j30", "vcc": "j31", "in": "j32", "com": "j34", "no": "j35", "nc": "j36"}, "properties": {"activeLow": True}},
       {"id": "r-heater", "type": "resistor", "at": {"a": "h35", "b": "h38"}, "properties": {"resistance": 330}},
       {"id": "heater", "type": "led", "at": {"anode": "g38", "cathode": "g39"}, "properties": {"color": "red", "forwardVoltage": 1.8}, "view": {"offset": [0, -26]}}],
      [("h22", "T-22", "black"), ("h24", "T+24", "red"), ("g26", "T+26", "red"), ("b11", "i23", "yellow"),
       ("h30", "T-30", "black"), ("h31", "T+31", "red"), ("b16", "h32", "orange"), ("h34", "T+34", "red"), ("h39", "T-39", "black")])
