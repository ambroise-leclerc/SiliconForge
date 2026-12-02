#!/usr/bin/env python3
"""Regenerates the SPICE reference tables of the non-linear electrical model (#137).

Each canonical circuit is described once here: the SPICE netlist, and the same circuit as SiliconForge builds it (holes,
parts, probes). ngspice solves the netlist (operating point); the node voltages and branch currents it finds are written
beside the circuit as `tests/fixtures/spice/<name>.json`, with the netlist as `<name>.cir`. The unit tests
(`tests/unit/CircuitNonlinearTests.cpp`) solve the circuit with SiliconForge and compare with these tables.

    tools/spice/generate.py [name ...]      # all the circuits, or the ones named

ngspice is NOT a dependency of the build or of the CI: the tables are committed and the tests only read them. You need
ngspice (`brew install ngspice`, `apt install ngspice`) only to run this script, when the model changes.
The diode and body-diode parameters follow from the data-sheet values the way `include/siliconforge/circuit/Semiconductors.hpp`
does (`diode()` below); the Zener model is an approximation written by hand (its breakdown knee is measured in reverse only).
"""
import json
import math
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
OUT = ROOT / "tests" / "fixtures" / "spice"
VT = 0.025852  # kT/q at 300 K, as the model has it; ngspice is run at 26.85 degrees C (300 K)


def diode(vf, current, n, rs):
    """(Is, Rs) from a forward voltage at a current, as makeDiode does: Rs never takes more than 30 % of the voltage."""
    rs = min(rs, 0.3 * vf / current)
    internal = max(0.05, vf - current * rs)
    return current / (math.exp(internal / (n * VT)) - 1.0), rs


LED, LED_RS = diode(1.8, 0.01, 1.8, 10.0)
GREEN, GREEN_RS = diode(2.1, 0.01, 1.8, 10.0)
SILICON, SILICON_RS = diode(0.72, 0.01, 1.0, 0.5)
CLAMP, CLAMP_RS = diode(0.6, 1e-3, 1.0, 25.0)
BODY, BODY_RS = diode(0.75, 1.0, 1.0, 0.0)  # No series resistance: ngspice level 1 has none for the body diode, and the model's has none either

MODELS = {
    "led": f".model DLED D(IS={LED:.6e} N=1.8 RS={LED_RS:.6e})",
    "green": f".model DGRN D(IS={GREEN:.6e} N=1.8 RS={GREEN_RS:.6e})",
    "silicon": f".model DSI D(IS={SILICON:.6e} N=1 RS={SILICON_RS:.6e})",
    "clamp": f".model DCL D(IS={CLAMP:.6e} N=1 RS={CLAMP_RS:.6e})",
    "zener": ".model DZ D(IS=1e-14 N=1 RS=2 BV=3.3 IBV=5m NBV=1)",
    "npn": ".model QN NPN(IS=1e-14 BF=100 BR=1)",
    "pnp": ".model QP PNP(IS=1e-14 BF=100 BR=1)",
    "nmos": f".model MN NMOS(LEVEL=1 VTO=2 KP=1 LAMBDA=0 IS={BODY:.6e} N=1 CBD=0 CBS=0 PB=0.8)",
    "pmos": f".model MP PMOS(LEVEL=1 VTO=-2 KP=1 LAMBDA=0 IS={BODY:.6e} N=1 CBD=0 CBS=0 PB=0.8)",
}


def part(id, type, at, **properties):
    return {"id": id, "type": type, "at": at, "properties": properties}


def wire(a, b, color="yellow"):
    return {"from": a, "to": b, "color": color}


# Holes: the chip of the tests is an ATmega328P at column 3 of 30; D2 is e6, D3 e7, D4 e8, D6 e14, D7 e15.
# A column is a strip: a part on b18 and another on c18 are on the same net.
CIRCUITS = {
    "led-resistor": dict(
        title="A red LED (1.8 V at 10 mA) behind 220 ohm, 5 V from a probe",
        parts=[part("r", "resistor", {"a": "a6", "b": "a18"}, resistance=220),
               part("led", "led", {"anode": "b18", "cathode": "b20"}, forwardVoltage=1.8, nominalCurrent=0.01)],
        wires=[wire("a20", "B-20")], probes={"D2": 5.0},
        net="V1 n1 0 DC 5\nR1 n1 n2 220\nVled n2 n3 0\nD1 n3 0 DLED", models=["led"],
        nodes={"n2": "c18"}, currents={"Vled": ["led", "current"]}),
    "diode-reverse": dict(
        title="A silicon diode turned round behind 1 kohm: it blocks",
        parts=[part("r", "resistor", {"a": "a6", "b": "a18"}, resistance=1000),
               part("d", "diode", {"anode": "b22", "cathode": "b19"}, kind="silicon", forwardVoltage=0.72, nominalCurrent=0.01)],
        wires=[wire("a22", "B-22"), wire("a19", "e18")], probes={"D2": 5.0},
        net="V1 n1 0 DC 5\nR1 n1 n2 1k\nD1 0 n2 DSI", models=["silicon"],
        nodes={"n2": "c18"}, currents={}),
    "diode-forward": dict(
        title="A silicon diode (0.72 V at 10 mA) behind 470 ohm",
        parts=[part("r", "resistor", {"a": "a6", "b": "a18"}, resistance=470),
               part("d", "diode", {"anode": "b18", "cathode": "b21"}, kind="silicon", forwardVoltage=0.72, nominalCurrent=0.01)],
        wires=[wire("a21", "B-21")], probes={"D2": 5.0},
        net="V1 n1 0 DC 5\nR1 n1 n2 470\nVd n2 n3 0\nD1 n3 0 DSI", models=["silicon"],
        nodes={"n2": "c18"}, currents={"Vd": ["d", "current"]}),
    "zener-divider": dict(
        title="A 3.3 V Zener across the lower resistor of a divider fed with 5 V",
        parts=[part("r1", "resistor", {"a": "a6", "b": "a18"}, resistance=220),
               part("r2", "resistor", {"a": "b18", "b": "b22"}, resistance=1000),
               part("z", "diode", {"anode": "c22", "cathode": "c19"}, kind="zener", forwardVoltage=0.72, nominalCurrent=0.01, breakdownVoltage=3.3)],
        wires=[wire("a22", "B-22"), wire("a19", "d18")], probes={"D2": 5.0},
        net="V1 n1 0 DC 5\nR1 n1 n2 220\nR2 n2 0 1k\nD1 0 n2 DZ", models=["zener"],
        nodes={"n2": "c18"}, currents={}),
    "bjt-switch": dict(
        title="An NPN (beta 100) saturated by 1 kohm of base resistor, 1 kohm of collector load",
        parts=[part("q", "bjt", {"collector": "a20", "base": "a21", "emitter": "a22"}, polarity="npn", gain=100),
               part("rb", "resistor", {"a": "b21", "b": "b17"}, resistance=1000),
               part("rc", "resistor", {"a": "b20", "b": "b26"}, resistance=1000)],
        wires=[wire("b22", "B-22"), wire("a26", "T+26"), wire("d6", "d17")], probes={"D2": 5.0},
        net="V1 n1 0 DC 5\nVcc nc 0 DC 5\nRb n1 nb 1k\nRc nc nco 1k\nVic nco ncol 0\nQ1 ncol nb 0 QN", models=["npn"],
        nodes={"ncol": "c20", "nb": "c21"}, currents={"Vic": ["q", "collectorCurrent"]}),
    "pnp-switch": dict(
        title="A PNP (beta 100) saturated by 1 kohm of base resistor to a pin at 0 V, emitter on the 5 V rail, 1 kohm of collector load",
        parts=[part("q", "bjt", {"collector": "a20", "base": "a21", "emitter": "a22"}, polarity="pnp", gain=100),
               part("rb", "resistor", {"a": "b21", "b": "b17"}, resistance=1000),
               part("rc", "resistor", {"a": "b20", "b": "b26"}, resistance=1000)],
        wires=[wire("b22", "T+22"), wire("a26", "B-26"), wire("d6", "d17")], probes={"D2": 0.0},
        net="V1 n1 0 DC 0\nVcc ne 0 DC 5\nRb n1 nb 1k\nQ1 ncol nb ne QP\nVic ncol nr 0\nRc nr 0 1k", models=["pnp"],
        nodes={"ncol": "c20", "nb": "c21"}, currents={"Vic": ["q", "collectorCurrent"]}),
    "bjt-linear": dict(
        title="An NPN (beta 100) biased by 430 kohm: 10 uA of base current, 1 mA of collector current",
        parts=[part("q", "bjt", {"collector": "a20", "base": "a21", "emitter": "a22"}, polarity="npn", gain=100),
               part("rb", "resistor", {"a": "b21", "b": "b27"}, resistance=430000),
               part("rc", "resistor", {"a": "b20", "b": "b26"}, resistance=2000)],
        wires=[wire("b22", "B-22"), wire("a26", "T+26"), wire("a27", "T+27")], probes={},
        net="Vcc nc 0 DC 5\nRb nc nb 430k\nRc nc nco 2k\nVic nco ncol 0\nQ1 ncol nb 0 QN", models=["npn"],
        nodes={"ncol": "c20", "nb": "c21"}, currents={"Vic": ["q", "collectorCurrent"]}),
    "current-mirror": dict(
        title="A current mirror of two NPN: 10 kohm sets the reference current, 1 kohm loads the copy",
        parts=[part("q1", "bjt", {"collector": "a20", "base": "a21", "emitter": "a22"}, polarity="npn", gain=100),
               part("q2", "bjt", {"collector": "a24", "base": "a25", "emitter": "a26"}, polarity="npn", gain=100),
               part("rref", "resistor", {"a": "b20", "b": "b28"}, resistance=10000),
               part("rl", "resistor", {"a": "b24", "b": "b29"}, resistance=1000)],
        wires=[wire("c20", "c21"), wire("d21", "d25"), wire("b22", "B-22"), wire("b26", "B-26"), wire("a28", "T+28"), wire("a29", "T+29")],
        probes={},
        net="Vcc nc 0 DC 5\nRref nc n1 10k\nQ1 n1 n1 0 QN\nRl nc nco 1k\nVi nco n2 0\nQ2 n2 n1 0 QN", models=["npn"],
        nodes={"n1": "c20", "n2": "c24"}, currents={"Vi": ["q2", "collectorCurrent"]}),
    "mosfet-switch": dict(
        title="An N-channel MOSFET (2 V, K = 1 A/V2) with 5 V on the gate switches 50 ohm",
        parts=[part("m", "mosfet", {"drain": "a20", "gate": "a21", "source": "a22"}, polarity="n", threshold=2, transconductance=1),
               part("rd", "resistor", {"a": "b20", "b": "b26"}, resistance=50),
               part("rg", "resistor", {"a": "b21", "b": "b17"}, resistance=100)],
        wires=[wire("b22", "B-22"), wire("a26", "T+26"), wire("d6", "d17")], probes={"D2": 5.0},
        net="V1 n1 0 DC 5\nVcc nc 0 DC 5\nRg n1 ng 100\nRd nc nd 50\nVid nd nd2 0\nM1 nd2 ng 0 0 MN", models=["nmos"],
        nodes={"nd2": "c20"}, currents={"Vid": ["m", "drainCurrent"]}),
    "mosfet-saturation": dict(
        title="The same MOSFET with 2.5 V on the gate: saturation, 125 mA through 20 ohm",
        parts=[part("m", "mosfet", {"drain": "a20", "gate": "a21", "source": "a22"}, polarity="n", threshold=2, transconductance=1),
               part("rd", "resistor", {"a": "b20", "b": "b26"}, resistance=20),
               part("rg", "resistor", {"a": "b21", "b": "b17"}, resistance=100)],
        wires=[wire("b22", "B-22"), wire("a26", "T+26"), wire("d6", "d17")], probes={"D2": 2.5},
        net="V1 n1 0 DC 2.5\nVcc nc 0 DC 5\nRg n1 ng 100\nRd nc nd 20\nVid nd nd2 0\nM1 nd2 ng 0 0 MN", models=["nmos"],
        nodes={"nd2": "c20"}, currents={"Vid": ["m", "drainCurrent"]}),
    "h-bridge": dict(
        title="An H bridge of two P and two N channel MOSFET driving 100 ohm: left side high, right side low",
        parts=[part("mpl", "mosfet", {"drain": "a18", "gate": "a19", "source": "a20"}, polarity="p", threshold=2, transconductance=1),
               part("mnl", "mosfet", {"drain": "a22", "gate": "a23", "source": "a24"}, polarity="n", threshold=2, transconductance=1),
               part("mpr", "mosfet", {"drain": "f18", "gate": "f19", "source": "f20"}, polarity="p", threshold=2, transconductance=1),
               part("mnr", "mosfet", {"drain": "f22", "gate": "f23", "source": "f24"}, polarity="n", threshold=2, transconductance=1),
               part("load", "resistor", {"a": "b27", "b": "b29"}, resistance=100)],
        wires=[wire("b20", "T+20"), wire("b24", "B-24"), wire("c18", "c22"), wire("c19", "c23"), wire("d19", "d6"),
               wire("g20", "T+21"), wire("g24", "B-25"), wire("h18", "h22"), wire("h19", "h23"), wire("i19", "d7"),
               wire("d18", "c27"), wire("i18", "c29")],
        probes={"D2": 0.0, "D3": 5.0},
        net="Vcc nc 0 DC 5\nVl gl 0 DC 0\nVr gr 0 DC 5\nMpl nl gl nc nc MP\nMnl nl gl 0 0 MN\nMpr nr gr nc nc MP\nMnr nr gr 0 0 MN\nRload nl nr 100",
        models=["nmos", "pmos"], nodes={"nl": "c18", "nr": "i18"}, currents={}),
    "pin-led-resistor": dict(
        title="D7 high (25 ohm of output resistance) through 220 ohm into a red LED",
        parts=[part("r", "resistor", {"a": "a15", "b": "a18"}, resistance=220),
               part("led", "led", {"anode": "b18", "cathode": "b20"}, forwardVoltage=1.8, nominalCurrent=0.01)],
        wires=[wire("a20", "B-20")], probes={}, outputs={"D7": True},
        net="Vpin n0 0 DC 5\nRpin n0 n1 25\nR1 n1 n2 220\nVled n2 n3 0\nD1 n3 0 DLED", models=["led"],
        nodes={"n1": "c15", "n2": "c18"}, currents={"Vled": ["led", "current"]}),
    "pin-led-green": dict(
        title="D7 high through 220 ohm into a green LED (2.1 V at 10 mA)",
        parts=[part("r", "resistor", {"a": "a15", "b": "a18"}, resistance=220),
               part("led", "led", {"anode": "b18", "cathode": "b20"}, forwardVoltage=2.1, nominalCurrent=0.01)],
        wires=[wire("a20", "B-20")], probes={}, outputs={"D7": True},
        net="Vpin n0 0 DC 5\nRpin n0 n1 25\nR1 n1 n2 220\nVled n2 n3 0\nD1 n3 0 DGRN", models=["green"],
        nodes={"n1": "c15", "n2": "c18"}, currents={"Vled": ["led", "current"]}),
    "pin-led-bare": dict(
        title="D7 high straight into a red LED with no resistor: the output resistance alone limits the current",
        parts=[part("led", "led", {"anode": "a15", "cathode": "a17"}, forwardVoltage=1.8, nominalCurrent=0.01)],
        wires=[wire("b17", "B-17")], probes={}, outputs={"D7": True},
        net="Vpin n0 0 DC 5\nRpin n0 n1 25\nVled n1 n3 0\nD1 n3 0 DLED", models=["led"],
        nodes={"n1": "c15"}, currents={"Vled": ["led", "current"]}),
    "outputs-opposed": dict(
        title="D6 high and D7 low joined by a wire: 100 mA between two 25 ohm outputs",
        parts=[], wires=[wire("a14", "a15")], probes={}, outputs={"D6": True, "D7": False},
        net="V1 n1 0 DC 5\nR1 n1 n2 25\nR2 n2 0 25", models=[], nodes={"n2": "c14"}, currents={}),
    "input-clamp": dict(
        title="9 V through 10 kohm into an input: the protection diodes clip it a diode drop above the supply",
        parts=[part("psu", "bench-supply", {"positive": "a22", "negative": "a24"}),
               part("r", "resistor", {"a": "b22", "b": "b17"}, resistance=10000)],
        wires=[wire("b24", "B-24"), wire("d6", "d17")], probes={}, sets=[["psu", "voltage", 9.0], ["psu", "currentLimit", 0.1], ["psu", "enabled", 1.0]],
        net="V1 n1 0 DC 9\nR1 n1 n2 10k\nVcc vcc 0 DC 5\nDup n2 vcc DCL\nDdn 0 n2 DCL", models=["clamp"],
        nodes={"n2": "c6"}, currents={}),
}


def run_ngspice(name, spec):
    models = "\n".join(MODELS[m] for m in spec["models"])
    wanted = [f"v({n})" for n in spec["nodes"]] + [f"i({c.lower()})" for c in spec["currents"]]
    control = "\n".join(["run"] + [f"print {w}" for w in wanted])
    netlist = (f"* {name}: {spec['title']}\n* Generated by tools/spice/generate.py; see tests/unit/CircuitNonlinearTests.cpp\n"
               f".options TNOM=26.85 TEMP=26.85 reltol=1e-9 abstol=1e-15 vntol=1e-9\n{spec['net']}\n{models}\n.op\n"
               f".control\n{control}\n.endc\n.end\n")
    with tempfile.TemporaryDirectory() as folder:
        path = pathlib.Path(folder) / f"{name}.cir"
        path.write_text(netlist)
        done = subprocess.run(["ngspice", "-b", str(path)], capture_output=True, text=True, check=False)
    if done.returncode != 0:
        raise SystemExit(f"{name}: ngspice failed ({done.returncode}):\n{done.stderr or done.stdout}")
    values = {}
    for match in re.finditer(r"^(v\(\w+\)|i\(\w+\))\s*=\s*(\S+)", done.stdout, re.MULTILINE | re.IGNORECASE):
        values[match.group(1).lower()] = float(match.group(2))
    missing = [w for w in wanted if w not in values]
    if missing:
        raise SystemExit(f"{name}: ngspice printed no value for {', '.join(missing)}:\n{done.stdout[-800:]}")
    return netlist, values


def main(argv):
    OUT.mkdir(parents=True, exist_ok=True)
    for name, spec in CIRCUITS.items():
        if argv and name not in argv:
            continue
        netlist, values = run_ngspice(name, spec)
        expect = {"nodes": {}, "currents": {}}
        for node, hole in spec["nodes"].items():
            expect["nodes"][hole] = values[f"v({node})"]
        for source, target in spec["currents"].items():
            expect["currents"][f"{target[0]}.{target[1]}"] = values[f"i({source.lower()})"]
        document = {
            "title": spec["title"],
            "circuit": {"formatVersion": 1, "name": name, "board": {"type": "breadboard", "columns": 30},
                        "chip": {"mcu": "atmega328p", "column": 3}, "components": spec["parts"], "wires": spec["wires"]},
            "probes": spec.get("probes", {}), "outputs": spec.get("outputs", {}), "set": spec.get("sets", []), "expect": expect,
        }
        (OUT / f"{name}.cir").write_text(netlist)
        (OUT / f"{name}.json").write_text(json.dumps(document, indent=2) + "\n")
        print(f"{name}: {expect}")


if __name__ == "__main__":
    main(sys.argv[1:])
