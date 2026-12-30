// The environments of the page (#313, ADR 0015): what a project is made for. A microcontroller runs a firmware; an FPGA
// is configured by a design. What differs between them in the window is said once, here, and the page is composed from
// the environment of the chip it shows (ui/siliconforge.js): no "if FPGA" elsewhere. A new kind of chip registers its
// own.
//
// An environment: {id, title, detail, glyph, soon,
//   program: {kind, noun, a, start, none, load, hint, accept, together, dialogs},
//   holds: {title, hint}, chip(state), parts, commands, examples(example), json(parsed), starters}.
//
// - `id` is what the state frame calls it (`state.environment`); `title`, `detail` and `glyph` (the inside of a 32 by 32
//   SVG) are its tile in New project. `soon` says when an environment that cannot be chosen yet will come.
// - `program` is what the chip is given: `kind` names the loader of the page ("firmware", "design"), `noun` the thing,
//   `a` the thing in a sentence ("a firmware") and `start` what gives the chip something to do ("run a firmware"),
//   `none` what the status bar says without one, `load` and `hint` the entry of the Project menu, `accept` the
//   extensions of its files, `together` whether they are chosen at once, `dialogs` the dialog of the system each file is
//   asked in from the native window.
// - `holds` names the section of what the chip holds (its processor, its design) and the hint of the Bench tab.
// - `chip(state)` is how the status bar names the chip.
// - `parts` are the optional parts of the window the environment has, among those of `parts` below; the others are
//   absent while it is shown. `commands` likewise, by the id of the control.
// - `examples(example)` says whether an example of the gallery is one of its own.
// - `json(parsed)` says what a JSON file dropped on the window is, when it is something of the environment: the
//   `kind` of its program. A circuit and the description of a chip are recognised before it, for every environment.
// - `starters` is where a new project starts from: "circuit" (the starter circuits of an empty board), "design" (the
//   designs the Build section starts).
"use strict";

window.SiliconForgeEnvironments = (() => {
  const entries = new Map();
  const listeners = new Set();
  let shown = null;  // The id of the environment shown; the first one registered until a frame says

  /** The optional parts of the window, and the elements of each. An environment that does not name one does not have it. */
  const parts = Object.freeze({
    serial: ".panel.serial",
    leds: ".leds",
    signals: '.device-bar [data-device="signals"]',
    debug: "#flags, #debug",  // What a processor has: its flags, its program, its stack, its memory
  });
  /** The controls an environment may be without, by name. */
  const commands = Object.freeze({step: "#step"});

  const text = (value, what, id) => {
    if (typeof value !== "string" || !value) throw new Error(`The environment ${id} needs ${what}`);
    return value;
  };
  /** Adds an environment and returns its id; an id is registered once. */
  function register(entry) {
    const id = text(entry?.id, "an id", "");
    if (entries.has(id)) throw new Error(`The environment ${id} is already registered`);
    text(entry.title, "a title", id);
    const program = entry.program ?? null;
    if (!entry.soon) {
      for (const field of ["kind", "noun", "a", "start", "none", "load", "hint"]) text(program?.[field], `program.${field}`, id);
      if (!Array.isArray(program.accept) || !program.accept.length) throw new Error(`The environment ${id} needs the extensions of its program`);
      text(entry.holds?.title, "holds.title", id);
    }
    for (const part of entry.parts ?? []) if (!(part in parts)) throw new Error(`The environment ${id} names an unknown part: ${part}`);
    for (const command of entry.commands ?? []) if (!(command in commands)) throw new Error(`The environment ${id} names an unknown command: ${command}`);
    entries.set(id, Object.freeze({
      detail: "", glyph: "", soon: null, starters: [], examples: () => false, json: () => null, chip: (state) => state.mcu,
      ...entry,
      program: program && Object.freeze({together: false, dialogs: [program.kind], ...program, accept: Object.freeze([...program.accept])}),
      holds: entry.holds ? Object.freeze({hint: "", ...entry.holds}) : null,
      parts: Object.freeze([...(entry.parts ?? [])]),
      commands: Object.freeze([...(entry.commands ?? [])]),
    }));
    shown ??= id;
    return id;
  }

  const api = {
    register,
    get: (id) => entries.get(id) ?? null,
    has: (id) => entries.has(id),
    /** The environments, in the order they were registered: the order of the tiles of New project. */
    get all() { return [...entries.values()]; },
    get ids() { return [...entries.keys()]; },
    /** The parts and the controls an environment may have, with the elements of each. */
    parts, commands,
    /** The environment shown. */
    get current() { return entries.get(shown); },
    /**
     * Shows the environment `id`, the one of the chip of the window. One that is not registered, or that is still to
     * come, is shown as the first: the window stays usable. Returns whether the environment shown changed.
     */
    show(id) {
      const known = entries.get(id);
      const next = known && !known.soon ? id : entries.keys().next().value;
      if (next === shown) return false;
      const previous = entries.get(shown);
      shown = next;
      for (const listener of [...listeners]) listener(entries.get(shown), previous);
      return true;
    },
    /** `listener(environment, previous)` is called when the environment shown changes. Returns what stops it. */
    onChange(listener) {
      listeners.add(listener);
      return () => listeners.delete(listener);
    },
    /**
     * The key of a preference of the layout, for the environment shown (or `id`): what is shown where is kept for each
     * environment. The first environment keeps the key as it is, the one of before the environments.
     */
    key(base, id = shown) {
      return id === entries.keys().next().value ? base : `${base}@${id}`;
    },
    /** Whether `element` is absent from the window, for the environment shown. */
    absent: (element) => Boolean(element?.closest?.("[data-absent]")),
  };

  // The environments of the application as it is today. Their order is that of the tiles of New project.
  register({
    id: "mcu", title: "Microcontroller", detail: "A chip, its firmware and the circuit around them.",
    glyph: `<rect x="9" y="5" width="14" height="22" rx="2"/><path d="M9 9H5M9 14H5M9 19H5M9 24H5M23 9h4M23 14h4M23 19h4M23 24h4"/>`,
    program: {kind: "firmware", noun: "Firmware", a: "a firmware", start: "run a firmware", none: "no firmware", load: "Load firmware…", hint: "Load an Intel HEX or ELF firmware",
              accept: [".hex", ".ihx", ".elf"]},
    holds: {title: "CPU", hint: "The bench, the serial monitor and the CPU"},
    // The clock of a microcontroller is its own.
    chip: (state) => `${state.mcu} · ${state.clockHz / 1e6} MHz`,
    parts: ["serial", "leds", "debug"], commands: ["step"],
    examples: (example) => (example.environment ?? "mcu") === "mcu",
    starters: ["circuit"],
  });
  register({
    id: "fpga", title: "FPGA",
    detail: "A Gowin chip of a Tang Nano 4K or 9K, the design Yosys made of your Verilog, and the circuit around them.",
    glyph: `<rect x="5" y="5" width="22" height="22" rx="2"/><path d="M12.3 5v22M19.7 5v22M5 12.3h22M5 19.7h22"/>`,
    program: {kind: "design", noun: "Design", a: "a design", start: "load a design", none: "no design", load: "Load design…",
              hint: "Load a design: the netlist Yosys wrote (.json) and its constraints (.cst), chosen together",
              accept: [".json", ".cst"], together: true, dialogs: ["netlist", "constraints"]},
    holds: {title: "Design", hint: "The bench and the design"},
    // An FPGA has the clock its board gives it, which the frame does not say: its clockHz is the time base of the
    // simulation, not a frequency to show.
    chip: (state) => state.mcu,
    parts: ["signals"],  // No processor: nothing to execute one instruction of (no Step), nothing to debug
    examples: (example) => example.environment === "fpga",
    // A netlist Yosys wrote has modules, where a circuit has a board.
    json: (parsed) => (parsed && typeof parsed === "object" && "modules" in parsed ? "design" : null),
    starters: ["design"],
  });
  register({
    id: "riscv", title: "RISC-V", detail: "A 32-bit core and its peripherals.", soon: "Planned",
    glyph: `<rect x="8" y="8" width="16" height="16" rx="2"/><rect x="13" y="13" width="6" height="6"/><path d="M12 8V4M20 8V4M12 28v-4M20 28v-4M8 12H4M8 20H4M28 12h-4M28 20h-4"/>`,
  });

  return api;
})();
