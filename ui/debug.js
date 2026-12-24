// The Debug view of the CPU section: the program around the program counter, as the assembler writes it, with the
// breakpoints; the registers the description of the MCU names; a window on the memory. It reads the emulation through
// sf.debug.* and changes nothing of it but the breakpoints. It reads while the section is shown: at each step when the
// emulation is paused, a few times a second while it runs.
"use strict";

window.SiliconForgeDebug = (root, {call, panel}) => {
  const avr = window.SiliconForgeAvr;
  const $ = (selector) => root.querySelector(selector);
  const hex = avr.hex;
  const code = $("[data-debug=code]"), where = $("[data-debug=where]");
  const io = $("[data-debug=io]"), ioList = $("[data-debug=io-list]"), ioFilter = $("[data-debug=io-filter]");
  const memory = $("[data-debug=memory]"), memoryDump = $("[data-debug=memory-dump]");
  const memoryAddress = $("[data-debug=memory-address]"), memorySpace = $("[data-debug=memory-space]");
  const before = 16, after = 28;  // Bytes of program read before and after the program counter
  let state = null;
  let shownAt = null;        // "pc:firmware" the listing was read for
  let lines = [];            // The instructions listed
  let breakpoints = new Set();
  let registers = [];        // [[name, address, value]]
  let previous = new Map();  // name -> value, of the reading before
  let lastRead = 0;
  let certainFrom = 0;       // The first address of the listing where an instruction is known to start
  const seen = new Set();    // Addresses the program was seen at: instructions start there
  let stale = false;         // A frame came while a reading was under way
  let busy = false;
  let supported = true;
  let resolveAgain = null;

  const visible = () => !panel.classList.contains("collapsed") && root.getClientRects().length > 0;
  const pcOf = (s) => (Number.isFinite(s?.pc) ? s.pc : null);

  const renderCode = (pc) => {
    code.replaceChildren(...lines.map((line) => {
      const row = document.createElement("div");
      row.className = "debug-line";
      row.setAttribute("role", "listitem");
      row.dataset.address = String(line.address);
      if (line.address === pc) { row.classList.add("current"); row.setAttribute("aria-current", "true"); }
      const guessed = line.address < certainFrom;
      if (guessed) row.classList.add("guessed");
      const stop = document.createElement("button");
      stop.type = "button";
      stop.className = "debug-break";
      const set = breakpoints.has(line.address);
      stop.setAttribute("aria-pressed", String(set));
      stop.setAttribute("aria-label", `Breakpoint at ${hex(line.address, 4)}`);
      stop.title = guessed ? "Where this instruction starts is a guess: no breakpoint here" : set ? "Remove the breakpoint" : "Stop the emulation when the program reaches this instruction";
      stop.disabled = guessed && !set;
      const address = document.createElement("span");
      address.className = "debug-address";
      address.textContent = hex(line.address, 4);
      const words = document.createElement("span");
      words.className = "debug-words";
      words.textContent = line.words.map((word) => word.toString(16).toUpperCase().padStart(4, "0")).join(" ");
      const text = document.createElement("span");
      text.className = "debug-text";
      text.textContent = line.text;
      row.append(stop, address, words, text);
      return row;
    }));
  };

  const readCode = async (pc) => {
    const from = Math.max(0, pc - before);
    const bytes = [...await call("sf.debug.read", "program", from, before + after)];
    // Where an instruction starts is known at the program counter, at every address the program was seen at, and at the
    // start of the function the program is in (its symbol). Before the first of those in the window, the start is a
    // guess: one that leads to the program counter. What is listed from a guess is marked, and takes no breakpoint.
    const known = [...seen].filter((address) => address >= from && address <= pc);
    const offset = /\+0x([0-9a-f]+)$/i.exec(state.symbol ?? "");
    if (state.symbol) { const start = pc - (offset ? Number.parseInt(offset[1], 16) : 0); if (start >= from && start <= pc) known.push(start); }
    certainFrom = Math.min(pc, ...known);
    let listed = [];
    for (let start = from; start <= certainFrom; start += 2) {
      listed = avr.disassemble(bytes.slice(start - from), start).filter((line) => line.address < certainFrom);
      const last = listed.at(-1);
      if (!last ? start === certainFrom : last.address + 2 * last.words.length === certainFrom) break;
      listed = [];
    }
    // From a known start to the next one, and from the program counter on: what is read from one known start may not
    // lead to the next (a branch over data), and an instruction that would run into it is not one.
    const starts = [...new Set([...known, pc])].sort((a, b) => a - b);
    starts.forEach((start, index) => {
      const end = starts[index + 1] ?? Infinity;
      for (const line of avr.disassemble(bytes.slice(start - from), start)) {
        if (line.address + 2 * line.words.length > end) break;
        listed.push(line);
      }
    });
    lines = listed;
    breakpoints = new Set([...await call("sf.breakpoints")]);
    renderCode(pc);
  };

  const renderRegisters = () => {
    const filter = ioFilter.value.trim().toUpperCase();
    const shown = registers.filter(([name]) => !filter || name.includes(filter));
    ioList.replaceChildren(...shown.map(([name, address, value]) => {
      const row = document.createElement("div");
      row.className = "debug-register";
      if (previous.has(name) && previous.get(name) !== value) row.classList.add("changed");
      const label = document.createElement("b");
      label.textContent = name;
      const at = document.createElement("span");
      at.className = "muted";
      at.textContent = hex(address, 2);
      const number = document.createElement("span");
      number.textContent = `${hex(value)}  ${value.toString(2).padStart(8, "0")}`;
      row.append(label, at, number);
      return row;
    }));
    io.querySelector("[data-debug=io-count]").textContent = filter ? `${shown.length} of ${registers.length}` : `${registers.length}`;
  };
  const readRegisters = async () => {
    const next = JSON.parse(await call("sf.debug.registers"));
    previous = new Map(registers.map(([name, , value]) => [name, value]));
    registers = next;
    renderRegisters();
  };

  const readMemory = async () => {
    const text = memoryAddress.value.trim();
    const address = /^0x[0-9a-f]+$/i.test(text) ? Number.parseInt(text.slice(2), 16) : /^\d+$/.test(text) ? Number(text) : NaN;
    memoryAddress.setAttribute("aria-invalid", String(!Number.isFinite(address)));
    if (!Number.isFinite(address)) { memoryDump.textContent = "An address: 0x0100, or 256"; return; }
    const bytes = [...await call("sf.debug.read", memorySpace.value, address, 128)];
    const rows = [];
    for (let offset = 0; offset < bytes.length; offset += 16) {
      const row = bytes.slice(offset, offset + 16);
      const ascii = row.map((byte) => (byte >= 0x20 && byte < 0x7F ? String.fromCharCode(byte) : ".")).join("");
      rows.push(`${hex(address + offset, 4)}  ${row.map((byte) => byte.toString(16).toUpperCase().padStart(2, "0")).join(" ")}  ${ascii}`);
    }
    memoryDump.textContent = rows.join("\n");
  };

  let again = null;  // A reading asked for while another was under way: done after it, so that what is shown is the latest
  const refresh = async (force = false) => {
    if (busy && force) { again ??= new Promise((resolve) => { resolveAgain = resolve; }); return again; }
    if (busy) { stale = true; return; }
    if (!supported || !state || !visible()) return;
    const pc = pcOf(state);
    if (pc === null) return;
    const now = performance.now();
    // While it runs the program counter moves at every frame: read a few times a second, not thirty.
    if (!force && state.running && now - lastRead < 250) return;
    const key = `${pc}:${state.firmware ?? ""}:${state.chipRevision ?? ""}:${state.serialRevision ?? ""}`;
    // The function of the firmware the program counter is in, when the firmware came with its symbols.
    where.textContent = state.arch !== "avr" ? `no listing for ${state.arch}` : state.symbol ? `in ${state.symbol}` : "";
    if (state.arch !== "avr") { if (lines.length) { lines = []; code.replaceChildren(); } shownAt = null; }
    busy = true;
    try {
      if (state.arch === "avr" && (force || key !== shownAt)) { await readCode(pc); shownAt = key; }
      if (io.open && (force || !state.running || now - lastRead >= 250)) await readRegisters();
      if (memory.open && (force || !state.running || now - lastRead >= 250)) await readMemory();
      lastRead = now;
    } catch (error) {
      // An application that has no such function (an older service): the view says so once and stays quiet.
      if (/unknown|not registered|no such/i.test(String(error.message ?? error))) { supported = false; where.textContent = "not available"; }
      else console.warn(`debug: ${error.message ?? error}`);
    } finally { busy = false; }
    if (stale && !again) { stale = false; refresh(); }
    if (again) {
      const done = resolveAgain;
      again = null;
      resolveAgain = null;
      await refresh(true);
      done();
    }
  };

  code.addEventListener("click", async (event) => {
    const stop = event.target.closest(".debug-break");
    if (!stop) return;
    const address = Number(stop.closest(".debug-line").dataset.address);
    try {
      await call(breakpoints.has(address) ? "sf.removeBreakpoint" : "sf.addBreakpoint", address);
      breakpoints = new Set([...await call("sf.breakpoints")]);
      renderCode(pcOf(state));
      code.querySelector(`.debug-line[data-address="${address}"] .debug-break`)?.focus();
    } catch (error) { console.warn(`debug: ${error.message ?? error}`); }
  });
  $("[data-debug=clear]").addEventListener("click", async () => {
    await call("sf.clearBreakpoints").catch(() => {});
    refresh(true);
  });
  ioFilter.addEventListener("input", renderRegisters);
  io.addEventListener("toggle", () => { if (io.open) refresh(true); });
  memory.addEventListener("toggle", () => { if (memory.open) refresh(true); });
  memoryAddress.addEventListener("change", () => refresh(true));
  memorySpace.addEventListener("change", () => refresh(true));
  // The section shown again reads at once.
  new MutationObserver(() => refresh(true)).observe(panel, {attributes: true, attributeFilter: ["class"]});

  return {
    /** Called on every state frame. */
    update(next) {
      if (next.firmware !== state?.firmware || next.chipRevision !== state?.chipRevision) seen.clear();  // Another program
      state = next;
      if (Number.isFinite(next.pc)) { if (seen.size > 4096) seen.clear(); seen.add(next.pc); }
      refresh();
    },
    /** The first address of the listing where an instruction is known to start (the lines before are a guess). */
    get certainFrom() { return certainFrom; },
    /** Reads again now; resolved once the view shows it (the specs). */
    refresh: () => refresh(true),
    get lines() { return lines.map((line) => ({...line})); },
    get breakpoints() { return [...breakpoints]; },
    get registers() { return registers.map((entry) => [...entry]); },
  };
};
