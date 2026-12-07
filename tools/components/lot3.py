#!/usr/bin/env python3
"""Generates components/<type>/component.json of the protocol components of lot 3 (#133).

Run from the root of the repository: python3 tools/components/lot3.py. The six files are generated because they repeat
the same blocks (the states of a supply per output of the shift register, 64 pixels of the strip)."""
import json
import pathlib

root = pathlib.Path(__file__).resolve().parents[2] / "components"


def write(type_, data):
    directory = root / type_
    directory.mkdir(exist_ok=True)
    (directory / "component.json").write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n")


def supply_states(name, limit, why):
    return {
        f"{name}.voltage": {"type": "number", "default": 0, "description": f"Setpoint of output {name}, in volts: written by the device."},
        f"{name}.currentLimit": {"type": "number", "default": limit, "description": f"Current limit of the output, in amperes ({why})."},
        f"{name}.enabled": {"type": "boolean", "default": False, "description": "The output is driven (OE low and the device powered)."},
        f"{name}.outputVoltage": {"type": "number", "default": 0, "description": "Voltage obtained on the output."},
        f"{name}.outputCurrent": {"type": "number", "default": 0, "description": "Current delivered by the output."},
        f"{name}.mode": {"type": "number", "default": 0, "description": "0 off, 1 constant voltage, 2 current limited (an output with no resistor to a LED)."},
    }


def load_states():
    return {
        "load.resistance": {"type": "number", "minimum": 0.1, "maximum": 1e9, "default": 1e9, "description": "The supply current of the device as a load between VCC and GND: its resistance, written by the device."},
        "load.voltage": {"type": "number", "default": 0, "description": "Supply voltage seen by the device."},
        "load.current": {"type": "number", "default": 0, "description": "Supply current of the device, in amperes."},
    }


def load_resistor(name, ohms, description):
    return {
        f"{name}.resistance": {"type": "number", "minimum": 0.1, "maximum": 1e9, "default": ohms, "description": description},
        f"{name}.voltage": {"type": "number", "default": 0, "description": "Voltage across it."},
        f"{name}.current": {"type": "number", "default": 0, "description": "Current through it, in amperes."},
    }


def row(names, y, x0=0):
    return {name: [x0 + i, y] for i, name in enumerate(names)}


def terminals(names):
    return [{"name": name} for name in names]


def common(type_, name, description, category, keywords, placement, presets, names, footprint, properties, elements, state, nodes=None):
    write(type_, {
        "formatVersion": 1,
        "type": type_,
        "name": name,
        "description": description,
        "catalog": {"category": category, "keywords": keywords, "placement": placement, "presets": presets},
        "terminals": terminals(names),
        "properties": properties,
        "footprint": footprint,
        "model": {**({"nodes": nodes} if nodes else {}), "elements": elements},
        "state": state,
    })


def fixed(offsets, description):
    return {"kind": "fixed", "rotatable": False, "description": description, "offsets": offsets}


# 74HC595 -----------------------------------------------------------------------------------------------------------
bottom = ["qb", "qc", "qd", "qe", "qf", "qg", "qh", "gnd"]            # Pins 1 to 8, from the notch
top = ["vcc", "qa", "ser", "oe", "rclk", "srclk", "srclr", "qhs"]     # Pins 16 to 9
state = {
    "outputs": {"type": "number", "default": 0, "minimum": 0, "maximum": 255, "description": "The storage register: the byte on QA (bit 0) to QH (bit 7)."},
    "shift": {"type": "number", "default": 0, "minimum": 0, "maximum": 255, "description": "The shift register, whose bit 7 is on QH' (QHS)."},
    "powered": {"type": "boolean", "default": False, "description": "VCC is at least 2 V above GND."},
    "shifts": {"type": "number", "default": 0, "description": "Rising edges of SRCLK acted on."},
    "latches": {"type": "number", "default": 0, "description": "Rising edges of RCLK acted on."},
}
# An output is a voltage source behind its output resistance, like a pin of the microcontroller: from a private node to the
# terminal. The device writes the resistance of the level it drives (TI SCLS041J, 6.5: typical VOH and VOL at VCC 4.5 V).
outputs = [(f"q{i}", f"q{'abcdefgh'[i]}") for i in range(8)] + [("qhs", "qhs")]
elements = [{"type": "shift-register-74hc595", "name": "chip", "between": ["ser", "srclk", "rclk", "oe", "srclr", "vcc", "gnd"]}]
for source, terminal in outputs:
    resistor = "r" + source
    state.update(supply_states(source, 1, "the output does not clip: its resistance sets the current"))
    state.update(load_resistor(resistor, 33, "Output resistance of the level driven, written by the device."))
    elements.append({"type": "supply", "name": source, "between": [f"{source}-drive", "gnd"], "sinks": True})
    elements.append({"type": "variable-resistor", "name": resistor, "between": [f"{source}-drive", terminal]})
placement = {**{n: f"f{i + 1}" for i, n in enumerate(bottom)}, **{n: f"e{i + 1}" for i, n in enumerate(top)}}
common("shift-register-74hc595", "74HC595 shift register",
       "An 8-bit serial-in, parallel-out shift register with output latches (DIP-16). SER is shifted into the register on the rising edge of SRCLK, the register is copied to the outputs on the rising edge of RCLK, SRCLR low clears the register at once and OE high puts the outputs in high impedance; QH' (QHS) chains a second register. Each output is a voltage source behind its output resistance (33 ohm high and 28 low on QA to QH, 50 and 42 on QH'): past 35 mA on an output, or 70 mA through VCC or GND, a diagnostic says so. Not simulated: the propagation delays, the current the outputs draw from VCC, the 6 V limit of the supply, an OE or SRCLR left floating (read as OE low and SRCLR high).",
       "logic", ["74HC595", "595", "shift register", "registre à décalage", "SIPO", "serial", "SPI", "latch", "chenillard", "output expander"],
       placement, [], bottom + top,
       fixed({**row(bottom, 0), **row(top, 1)}, "A DIP-16 across the channel: pins 1 to 8 in row f, pins 16 to 9 in row e."),
       {}, elements, state, nodes=[f"{source}-drive" for source, _ in outputs])

# Servo -------------------------------------------------------------------------------------------------------------
state = {
    "angle": {"type": "number", "default": 90, "minimum": 0, "maximum": 180, "description": "The angle of the horn now, in degrees."},
    "target": {"type": "number", "default": 90, "minimum": 0, "maximum": 180, "description": "The angle the last valid pulse asks for."},
    "pulse": {"type": "number", "default": 0, "description": "The last valid pulse, in microseconds."},
    "powered": {"type": "boolean", "default": False, "description": "VCC is at least 4 V above GND."},
    "moving": {"type": "boolean", "default": False, "description": "The horn is on its way to the target."},
    "errors": {"type": "number", "default": 0, "description": "Pulses refused: outside 500 to 2500 us, or after a period outside 5 to 30 ms."},
}
state.update(load_states())
common("servo", "Servo motor (SG90)",
       "A hobby servo: the width of the pulse on SIGNAL sets the angle (500 to 2500 us for 0 to 180 degrees, 1500 us the middle), repeated every 20 ms (5 to 30 ms tolerated). The horn follows at a finite speed (`speed`: seconds for 60 degrees, 0.12 for an SG90 at 4.8 V) and does not move unpowered. A pulse out of range or a period out of tolerance is counted in `errors` and ignored. It draws 10 mA at rest and 250 mA while moving between VCC and GND: powered from a microcontroller pin instead of the rail it overloads it. Not simulated: the load torque, the dead band, the jitter and the noise of the motor.",
       "outputs/motion", ["servo", "servomoteur", "SG90", "PWM", "motor", "moteur", "horn", "palonnier"],
       {"gnd": "j1", "vcc": "j2", "signal": "j3"}, [{"label": "SG90, 0.12 s per 60° (4.8 V)", "properties": {"speed": 0.12}}, {"label": "Slow servo, 0.30 s per 60°", "properties": {"speed": 0.3}}],
       ["gnd", "vcc", "signal"], fixed(row(["gnd", "vcc", "signal"], 0), "Three pins, 2.54 mm apart, in one row: brown, red, orange."),
       {"speed": {"type": "number", "unit": "s", "default": 0.12, "minimum": 0.02, "maximum": 2, "description": "Seconds for 60 degrees of travel."}},
       [{"type": "servo", "name": "chip", "between": ["signal", "vcc", "gnd"]},
        {"type": "variable-resistor", "name": "load", "between": ["vcc", "gnd"]}], state)

# Relay module ------------------------------------------------------------------------------------------------------
state = {
    "energized": {"type": "boolean", "default": False, "description": "The coil is energized: COM is joined to NO, not to NC."},
    "powered": {"type": "boolean", "default": False, "description": "VCC is at least 3 V above GND."},
    "clicks": {"type": "number", "default": 0, "description": "Times the relay changed over."},
}
state.update(supply_states("drive", 0.02, "the base drive of the transistor"))
state.update(load_resistor("base", 1000, "The base resistor of the transistor."))
state.update({
    "coil.current": {"type": "number", "default": 0, "unit": "A", "description": "Current of the coil, from VCC to the transistor."},
    "coil.voltage": {"type": "number", "default": 0, "description": "Voltage across the coil."},
    "transistor.collectorCurrent": {"type": "number", "default": 0, "description": "Collector current of the transistor, in amperes."},
    "transistor.baseCurrent": {"type": "number", "default": 0, "description": "Base current of the transistor, in amperes."},
    "transistor.vce": {"type": "number", "default": 0, "description": "Collector-emitter voltage, in volts."},
    "transistor.region": {"type": "number", "default": 0, "minimum": 0, "maximum": 2, "description": "0 cut-off, 1 linear, 2 saturation."},
    "flyback.current": {"type": "number", "default": 0, "description": "Current of the flyback diode, in amperes."},
    "flyback.voltage": {"type": "number", "default": 0, "description": "Voltage across the flyback diode, in volts."},
})
common("relay-module", "Relay module",
       "A one-channel relay module: IN drives the LED of an opto-coupler (3.3 kohm, about 1 mA) that turns the relay on, active low by default as on the usual blue modules (`activeLow`). Energized, COM is joined to NO; at rest COM is joined to NC. An IN that nothing drives leaves the relay at rest. The module drives the coil (70 ohm, 71 mA at 5 V) with its transistor, with a flyback diode across it; the contacts pull in at 75 % of the nominal current and let go at 10 %, so both take the time the current needs. Not simulated: the contact bounce, the travel of the armature, the opto-coupler transistor, the contact rating.",
       "outputs/motion", ["relay", "relais", "module relais", "5V relay", "SRD-05VDC", "opto", "switch", "COM", "NO", "NC"],
       {"gnd": "j1", "vcc": "j2", "in": "j3", "com": "j5", "no": "j6", "nc": "j7"},
       [{"label": "Active low", "properties": {"activeLow": True}}, {"label": "Active high", "properties": {"activeLow": False}}],
       ["gnd", "vcc", "in", "com", "no", "nc"],
       fixed({**row(["gnd", "vcc", "in"], 0), **row(["com", "no", "nc"], 0, 4)}, "The three pins of the header, then the three screw terminals, 2.54 mm apart."),
       {"activeLow": {"type": "boolean", "default": True, "description": "IN low energizes the relay (the usual module); false: IN high does."}},
       [{"type": "relay-module", "name": "chip", "between": ["in", "vcc", "gnd"]},
        {"type": "relay-coil", "name": "input", "between": ["in", "vcc", "gnd"]},
        {"type": "supply", "name": "drive", "between": ["driver", "gnd"], "sinks": True},
        {"type": "variable-resistor", "name": "base", "between": ["driver", "gate"]},
        {"type": "bjt", "name": "transistor", "between": ["low", "gate", "gnd"], "polarity": "npn",
         "values": {"gain": 100, "reverseGain": 1, "saturationCurrent": 1e-14}},
        # 70 ohm: Songle SRD-05VDC-SL-C. The data sheet gives no inductance: 100 mH is a choice (L/R = 1.4 ms).
        {"type": "inductor", "name": "coil", "between": ["vcc", "low"], "values": {"inductance": 0.1, "resistance": 70}},
        {"type": "diode", "name": "flyback", "between": ["low", "vcc"], "values": {"forwardVoltage": 0.7, "nominalCurrent": 0.07, "breakdownVoltage": 100}},
        {"type": "switch", "name": "no", "between": ["com", "no"], "state": "energized"},
        {"type": "switch", "name": "nc", "between": ["com", "nc"], "state": "energized", "invert": True}], state, nodes=["driver", "gate", "low"])

# WS2812 strip -------------------------------------------------------------------------------------------------------
state = {
    "errors": {"type": "number", "default": 0, "description": "Bits refused (a high time out of the ranges of the data sheet) and frames cut inside an LED."},
    "frames": {"type": "number", "default": 0, "description": "Frames latched by a low of more than 80 us."},
    "powered": {"type": "boolean", "default": False, "description": "VDD is at least 3.5 V above GND."},
    "current": {"type": "number", "default": 0, "description": "Supply current now, in amperes: 0.6 mA per LED and 12 mA per colour."},
}
for i in range(64):
    state[f"pixel{i}"] = {"type": "number", "default": 0, "minimum": 0, "maximum": 16777215, "description": f"Colour of LED {i + 1} as 0xRRGGBB."}
state.update(supply_states("dout", 0.02, "DOUT drives the next strip"))
state.update(load_states())
common("ws2812-strip", "WS2812B LED strip",
       "A strip of addressable RGB LEDs on one wire (5 V). Each bit is a pulse on DIN: 0.20 to 0.41 us high for a zero, 0.64 to 1.00 us for a one; a low of more than 80 us (the minimum of the reset code) latches the frame. Each LED takes 24 bits (green, red, blue) and passes the following bits to DOUT, to chain a second strip. A high time between the ranges (0.41 to 0.64 us) is refused and counted in `errors`, like a frame cut inside an LED. The logic input needs 0.7 VDD: a 3.3 V signal on a 5 V strip is not read. It draws 0.6 mA per LED at rest and 12 mA per colour, 36 mA per LED at white. Not simulated: the PWM flicker of the LEDs, the regeneration of the signal by each LED (DOUT repeats the bits as they come), the 6000 ns maximum latch time of some revisions, the low times of the bits.",
       "opto/leds", ["WS2812", "WS2812B", "NeoPixel", "addressable LED", "LED adressable", "ruban", "strip", "RGB", "FastLED", "one wire"],
       {"gnd": "j1", "vcc": "j2", "din": "j3", "dout": "j4"},
       [{"label": "8 LEDs", "properties": {"count": 8}}, {"label": "16 LEDs", "properties": {"count": 16}}, {"label": "1 LED", "properties": {"count": 1}}],
       ["gnd", "vcc", "din", "dout"], fixed(row(["gnd", "vcc", "din", "dout"], 0), "Four pins, 2.54 mm apart, in one row: the strip hangs from them on a floating plate."),
       {"count": {"type": "number", "default": 8, "minimum": 1, "maximum": 64, "description": "LEDs on the strip."}},
       [{"type": "ws2812-strip", "name": "chip", "between": ["din", "vcc", "gnd"]},
        {"type": "supply", "name": "dout", "between": ["dout", "gnd"]},
        {"type": "variable-resistor", "name": "load", "between": ["vcc", "gnd"]}], state)

# DS18B20 -----------------------------------------------------------------------------------------------------------
state = {
    "temperature": {"type": "number", "minimum": -55, "maximum": 125, "default": 25, "interactive": True, "description": "The temperature, in degrees Celsius (read at the end of a conversion, in steps of 0.0625 degree)."},
    "errors": {"type": "number", "default": 0, "description": "Slots and lows out of tolerance (a write slot of 15 to 60 us, a low under 1 us or of 120 to 480 us, a slot under 60 us, a recovery under 1 us, less than 480 us after a reset), unsupported commands, and releases slower than 15 us (a pull-up too weak for the bus)."},
    "resets": {"type": "number", "default": 0, "description": "Reset pulses of at least 480 us seen."},
    "converting": {"type": "boolean", "default": False, "description": "A conversion is under way (750 ms at 12 bits)."},
    "powered": {"type": "boolean", "default": False, "description": "VDD is at least 3 V above GND."},
    "riseTime": {"type": "number", "default": 0, "description": "Rise time of the bus, in microseconds: 1.2 times the pull-up resistance times the capacitance of the bus."},
}
common("ds18b20", "DS18B20 temperature sensor",
       "A 1-Wire digital thermometer (TO-92), 12 bits, powered by VDD. The bus is open drain: it needs a pull-up resistor from DQ to VDD (4.7 kohm), without which the line stays low. It answers a reset (480 us or more) with a presence pulse, the ROM commands Read ROM (33h), Match ROM (55h) and Skip ROM (CCh) and the function commands Convert T (44h, 750 ms), Write Scratchpad (4Eh) and Read Scratchpad (BEh), with its CRC. The rise time of the bus, from the pull-up and `busCapacitance`, is simulated: slower than 15 us, the reads fail and `errors` counts every release. Not simulated: parasite power, Search ROM and the alarm commands, the resolutions below 12 bits, the EEPROM.",
       "inputs/sensors", ["DS18B20", "1-Wire", "OneWire", "Dallas", "thermomètre", "temperature sensor", "capteur de température", "digital", "TO-92"],
       {"gnd": "j1", "dq": "j2", "vdd": "j3"},
       [{"label": "Serial 1", "properties": {"serial": 1}}, {"label": "Serial 2", "properties": {"serial": 2}}],
       ["gnd", "dq", "vdd"], fixed(row(["gnd", "dq", "vdd"], 0), "Three legs, 2.54 mm apart, flat side towards you: GND, DQ, VDD."),
       {"busCapacitance": {"type": "number", "unit": "pF", "default": 50, "minimum": 1, "maximum": 5000, "description": "Capacitance of the bus seen by the pull-up."},
        "serial": {"type": "number", "default": 1, "minimum": 1, "maximum": 281474976710655, "description": "The 48-bit serial number of the ROM code: two sensors on a bus need two numbers."}},
       [{"type": "ds18b20", "name": "chip", "between": ["dq", "vdd", "gnd"]}], state)

# LM75 --------------------------------------------------------------------------------------------------------------
state = {
    "temperature": {"type": "number", "minimum": -55, "maximum": 125, "default": 25, "interactive": True, "description": "The temperature, in degrees Celsius (read in steps of 0.5 degree)."},
    "errors": {"type": "number", "default": 0, "description": "Bytes not acknowledged (a pointer that is not a register) and transfers clocked faster than 400 kHz."},
    "transfers": {"type": "number", "default": 0, "description": "Times the address of the sensor was acknowledged."},
    "address": {"type": "number", "default": 72, "description": "The 7-bit address now: 0x48 plus A2 A1 A0."},
    "powered": {"type": "boolean", "default": False, "description": "VCC is at least 2.8 V above GND."},
}
common("lm75", "LM75 temperature sensor",
       "An I2C digital thermometer at 0x48 plus A2 A1 A0 (the three address pins, tied to VCC or GND). A write sets the pointer register (0 temperature, 1 configuration, 2 THYST, 3 TOS); the temperature is read as two bytes, 9 bits in steps of 0.5 degree. A pointer above 3 is not acknowledged, nor is an address clocked faster than 400 kHz: both are counted in `errors`. SDA and SCL are open drain and need pull-up resistors: their rise time, from the pull-up and `busCapacitance`, is simulated, the capacitances of the devices on a wire adding up. Not simulated: the over-temperature output (OS), the comparator and interrupt modes, the shutdown mode.",
       "inputs/sensors", ["LM75", "I2C", "TWI", "temperature sensor", "capteur de température", "thermomètre", "digital", "0x48"],
       {"vcc": "j1", "gnd": "j2", "sda": "j3", "scl": "j4", "a0": "j5", "a1": "j6", "a2": "j7"},
       [{"label": "0x48 (A2 A1 A0 low)", "properties": {}}],
       ["vcc", "gnd", "sda", "scl", "a0", "a1", "a2"], fixed(row(["vcc", "gnd", "sda", "scl", "a0", "a1", "a2"], 0), "The 7 pins of the module, 2.54 mm apart, in one row."),
       {"busCapacitance": {"type": "number", "unit": "pF", "default": 50, "minimum": 1, "maximum": 5000, "description": "Capacitance of the bus seen by the pull-up."}},
       [{"type": "lm75", "name": "chip", "between": ["sda", "scl", "vcc", "gnd", "a0", "a1", "a2"]}], state)
