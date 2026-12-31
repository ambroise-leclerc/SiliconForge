#!/usr/bin/env python3
"""Writes the description of a Gowin FPGA (fpgas/<name>.json, schemas/fpga.schema.json) from the chip database of
Project Apicula: the package pins with their names, their bank and their special functions, and the count of the
logic resources.

    python3 apicula2json.py GW1NS-4 GW1NSR-4C QFN48P --oscillator 45:27000000 --clocking clocking/gw1nsr-4c.json > ../../fpgas/gw1nsr-4c.json
    python3 apicula2json.py GW1N-9C GW1NR-9C QFN88P --name GW1NR-9 --oscillator 52:27000000 --clocking clocking/gw1nr-9.json > ../../fpgas/gw1nr-9.json

`--oscillator PIN:HZ` is the clock the reference board of the chip feeds to a pin: the 27 MHz crystal of the Sipeed Tang
Nano 4K is on the pin 45 of its GW1NSR-4C, that of the Tang Nano 9K on the pin 52 of its GW1NR-9.

It needs the `apycula` Python package (it is in OSS CAD Suite). Nothing of the bitstream is read: only what the
simulation and the pinout need.
"""
import argparse
import json
import os
import sys
import warnings

warnings.simplefilter("ignore")
import apycula  # noqa: E402
from apycula.chipdb import load_chipdb  # noqa: E402

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("family", help="the database of Apicula: GW1NS-4, GW1N-9C")
    parser.add_argument("device", help="the device in that family: GW1NSR-4C, GW1NR-9C")
    parser.add_argument("package", help="QFN48P, QFN88P")
    parser.add_argument("--name", help="the name of the description, when it is not the device")
    parser.add_argument("--oscillator", action="append", default=[], metavar="PIN:HZ", help="a clock the reference board feeds to a pin")
    parser.add_argument("--clocking", metavar="FILE", help="how the chip makes clocks inside, from its data sheet: see schemas/fpga.schema.json")
    parser.add_argument("--clock-hz", type=int, default=54_000_000, help="time base of the simulation")
    args = parser.parse_args()

    db = load_chipdb(os.path.join(os.path.dirname(apycula.__file__), args.family + ".msgpack.xz"))
    pinout = db.pinout[args.device][args.package]
    counts = {}
    for row in db.grid:
        for ttyp in row:
            for bel in db.tiles[ttyp].bels:
                kind = "".join(c for c in bel if not c.isdigit())
                counts[kind] = counts.get(kind, 0) + 1

    # The database lists the user I/O only. The other pins of the package are supplies, grounds or pins that are not
    # connected: nothing here tells them apart, and the simulation does not need to.
    count = int("".join(c for c in args.package if c.isdigit()))
    pins = []
    for n in range(1, count + 1):
        if str(n) in pinout or n in pinout:
            name, functions = pinout.get(str(n)) or pinout.get(n)
            pins.append({"n": n, "port": name, "label": "", "labels": [name] + [f + ":function" for f in functions], "functions": list(functions),
                         "bank": db.pin_bank[name]})
        else:
            pins.append({"n": n, "port": None, "label": "", "labels": ["supply:power"], "functions": []})

    description = {
        "formatVersion": 1,
        "name": args.name or args.device,
        "architecture": "fpga",
        "family": "gowin." + args.family.lower(),
        "clockHz": args.clock_hz,
        "supplyVoltage": 3.3,
        "resources": {"luts": counts.get("LUT", 0), "registers": counts.get("DFF", 0), "blockRams": counts.get("BSRAM", 0), "plls": counts.get("RPLLA", 0) + counts.get("PLLVR", 0)},
        "package": {"name": args.package, "pins": pins, "slotKinds": ["port", "function", "function", "function"]},
    }
    if args.clocking:
        # Not in the database: what the data sheet of the chip says of its oscillator and of its PLLs, written by hand.
        with open(args.clocking, encoding="utf-8") as source:
            description["clocking"] = json.load(source)
    if args.oscillator:
        description["oscillators"] = [{"pin": pin, "hz": int(hz)} for pin, hz in (entry.split(":") for entry in args.oscillator)]
    json.dump(description, sys.stdout, indent=2)
    sys.stdout.write("\n")
    print(f"{args.device} {args.package}: {len(pinout)} I/O of {count} pins; resources {counts}", file=sys.stderr)


if __name__ == "__main__":
    main()
