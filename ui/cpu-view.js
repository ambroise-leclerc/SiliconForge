// The CPU section of the page: the registers and the flags of a processor, or, for a chip that has none, what its
// design is made of (#352). A frame of the emulation is given to it (ui/siliconforge.js, `consumers`). Taken out of the
// root of the page (#310).
import {Architectures} from "./architectures.js";

/** A value as hexadecimal on `digits` digits: hex(255, 4) is "0x00FF". */
export const hex = (value, digits) => "0x" + value.toString(16).toUpperCase().padStart(digits, "0");

/**
 * The section of the processor. `summarize(text)` says it in a line when the section is folded, and `after(frame)` is
 * called once a frame is drawn (the debug view follows it). Which registers are the general ones, and what the flags
 * are, the architecture says (ui/architectures.js).
 */
export const createCpuView = ({summarize, after}) => {
  const $ = (id) => document.getElementById(id);
  let previousRegisters = new Map();
  let cpuShown = {layout: null};  // What the section shows: the elements of its registers and the values written in them

  /** A clock the design makes inside: "pll.CLKOUT 74.25 MHz", and why it does not run when it cannot. */
  const clockText = ({name, hz, running, problem}) => {
    const frequency = hz === null ? "" : ` ${hz >= 1e6 ? `${Number((hz / 1e6).toPrecision(6))} MHz` : `${Number((hz / 1e3).toPrecision(6))} kHz`}`;
    return `${name}${frequency}${problem ? `, does not run: ${problem}` : running ? "" : ", stopped"}`;
  };

  /** For a chip a design configures: what the design is made of, where the registers of a processor are. */
  function renderDesign(s) {
    const design = s.design;
    const facts = !design ? [["Design", "none loaded"]] : [
      ["Design", design.top], ["Cells", design.cells], ["Registers", `${design.registers} bits`],
      ...(design.latches ? [["Latches", `${design.latches} bits`]] : []),
      ...(design.memoryBits ? [["Memories", `${design.memoryBits} bits`]] : []),
      ["Ports", design.ports], ...(design.clocks ?? []).map((clock) => ["Clock", clockText(clock), clock.problem]), ...(design.settled ? [] : [["State", "does not settle"]]),
    ];
    // The name of the design comes from a file: it is text, never markup.
    $("special").replaceChildren(...facts.map(([name, value, problem]) => {
      const fact = document.createElement("span"), label = document.createElement("b");
      label.textContent = name;
      fact.append(label, String(value));
      if (problem) fact.dataset.problem = "true";
      return fact;
    }));
    summarize(design ? `${design.top} · ${design.cells} cells · ${design.registers} register bits` : "no design");
    $("flags").replaceChildren();
    $("registers").replaceChildren();
    previousRegisters = new Map();
    cpuShown = {layout: null};  // The registers of a processor are made again when one comes back
    after(s);
  }

  /** Draws a frame: the registers of a processor, or what the design of a chip without one is made of. */
  function render(s) {
    $("arch").textContent = s.arch.toUpperCase();
    if (s.processor === false) { renderDesign(s); return; }
    // Which registers are the general ones, and what the flags are, the architecture says (ui/architectures.js): one
    // the page has no provider for shows its registers as the frame gives them.
    const known = Architectures.get(s.arch)?.registers ?? null;
    const general = (name) => Boolean(known?.general(name));
    const special = s.registers.filter(([name]) => !general(name));
    const registers = s.registers.filter(([name]) => general(name));
    const flags = known?.flags ?? null;
    // The elements are made once for the registers the chip has, then written only where a value differs from what is
    // shown (#309): the registers of a firmware that loops cost a frame a few comparisons.
    const layout = `${s.arch}|${s.registers.map(([name]) => name).join(",")}`;
    if (cpuShown.layout !== layout) {
      cpuShown = {layout, values: new Map(), changed: new Set(), symbol: null, flagBits: null};
      $("special").innerHTML = special.map(([name]) => `<span data-register="${name}"><b>${name}</b><span class="value"></span>${name === "PC" ? ' <span class="muted"></span>' : ""}</span>`).join("");
      $("flags").innerHTML = flags ? flags.names.map((flag) => `<span>${flag}</span>`).join("") : "";
      $("registers").innerHTML = registers.map(([name]) => `<div data-register="${name}"><b>${name}</b><span class="value"></span></div>`).join("");
      $("general-title").textContent = known?.generalTitle ?? "";
      cpuShown.elements = new Map([...$("special").children, ...$("registers").children].map((element) => [element.dataset.register, element]));
    }
    for (const [name, value, bits] of special) {
      if (cpuShown.values.get(name) === value) continue;
      cpuShown.values.set(name, value);
      cpuShown.elements.get(name).querySelector(".value").textContent = hex(value, bits / 4);
    }
    if (cpuShown.symbol !== (s.symbol ?? "")) {
      cpuShown.symbol = s.symbol ?? "";
      const where = cpuShown.elements.get("PC")?.querySelector(".muted");
      if (where) where.textContent = cpuShown.symbol;
    }
    const summed = known?.summary.length ? known.summary : ["PC"];
    summarize(special.filter(([name]) => summed.includes(name)).map(([name, value, bits]) => `${name} ${hex(value, bits / 4)}`).join(" · "));
    const flagBits = flags ? special.find(([name]) => name === flags.register)?.[1] ?? 0 : 0;
    if (flags && cpuShown.flagBits !== flagBits) {
      cpuShown.flagBits = flagBits;
      [...$("flags").children].forEach((flag, i) => flag.classList.toggle("on", Boolean(flagBits & (1 << (flags.names.length - 1 - i)))));
    }
    after(s);
    // A general register that changed since the frame before is marked, for that frame.
    for (const [name, value] of registers) {
      if (cpuShown.values.get(name) !== value) {
        cpuShown.values.set(name, value);
        cpuShown.elements.get(name).querySelector(".value").textContent = hex(value, 2).slice(2);
      }
      const marked = previousRegisters.get(name) !== value;
      if (cpuShown.changed.has(name) !== marked) {
        cpuShown.elements.get(name).classList.toggle("changed", marked);
        if (marked) cpuShown.changed.add(name); else cpuShown.changed.delete(name);
      }
    }
    previousRegisters = new Map(registers.map(([name, value]) => [name, value]));
  }

  return {render};
};
