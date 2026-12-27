// The Debug view of the CPU section: the program around the program counter, as the assembler writes it, with the
// breakpoints; the registers the description of the MCU names; a window on the memory. It reads the emulation through
// sf.debug.* and changes nothing of it but the breakpoints and the watchpoints. "Step over" runs a call to its return.
// The call stack is read from the stack of the chip: return addresses that follow a call instruction. It reads while the section is shown: at each step when the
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
  const stack = $("[data-debug=stack]"), stackList = $("[data-debug=stack-list]");
  const watch = $("[data-debug=watch]"), watchList = $("[data-debug=watch-list]"), watchProblem = $("[data-debug=watch-problem]");
  const watchAddress = $("[data-debug=watch-address]"), watchAccess = $("[data-debug=watch-access]");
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
  let stepping = null;       // {next, added, cycles, started}: a call being run to its return
  let frames = [];           // The calls found on the stack: [{from, target, back, name}]
  let watched = {list: [], hit: 0};
  const program = new Map(); // Chunks of the program read for the call stack: number of the chunk -> bytes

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

  const isCall = (line) => /^(call|rcall|icall|eicall)\b/.test(line?.text ?? "");
  /** One instruction; a call runs to the instruction after it, through a breakpoint of its own that is removed there. */
  let preparing = false;  // A step over is reading what it needs: a second one asked meanwhile does nothing
  const stepOver = async () => {
    if (stepping || preparing || !state) return false;
    preparing = true;
    try { return await beginStep(); } finally { preparing = false; }
  };
  const beginStep = async () => {
    // While the emulation runs, the program counter shown is already behind: one step, as Step does, which stops it.
    if (state.arch !== "avr" || state.running) { await call("sf.step"); return true; }
    const pc = pcOf(state);
    // The instruction at the program counter, read now: the listing may be of another instant.
    const line = window.SiliconForgeAvr.disassemble([...await call("sf.debug.read", "program", pc, 4)], pc)[0];
    if (!isCall(line)) { await call("sf.step"); return true; }
    const next = pc + 2 * line.words.length;
    // A breakpoint the person has there stays theirs: the set is read now, not taken from the listing.
    breakpoints = new Set([...await call("sf.breakpoints")]);
    const added = !breakpoints.has(next);
    // The stack as it is before the call, read before anything is set: the call is back when the program is at the
    // next instruction with the stack as it was, not when a deeper call of a recursive function comes back there.
    const {sp} = await readSp();
    if (added) await call("sf.addBreakpoint", next);
    stepping = {next, added, sp, cycles: state.cycles, started: performance.now()};
    try { await call("sf.run"); } catch (error) { await endStep(); throw error; }
    return true;
  };
  /** The emulation stopped during a step over: at the return of a deeper call it runs on, anywhere else the step is done. */
  const landed = async (at) => {
    const step = stepping;
    step.checking = true;
    try {
      // Only where the breakpoint is the one of this step: one the person has there stops at each passage.
      if (step.added && at.stop === "breakpoint" && at.pc === step.next && (await readSp()).sp < step.sp) {
        step.cycles = at.cycles;
        step.started = performance.now();
        await call("sf.run");
        return;
      }
    } catch (error) { console.warn(`debug: ${error.message ?? error}`); }
    finally { step.checking = false; }
    await endStep();
    refresh(true);
  };
  const endStep = async () => {
    const done = stepping;
    stepping = null;
    if (done?.added) await call("sf.removeBreakpoint", done.next).catch(() => {});
  };

  /** A word of the program at a byte address, read by chunks of 1024 bytes kept until another firmware is loaded. */
  const wordAt = async (address) => {
    if (address < 0) return null;
    const chunk = Math.floor(address / 1024);
    if (!program.has(chunk)) program.set(chunk, [...await call("sf.debug.read", "program", chunk * 1024, 1024)]);
    const bytes = program.get(chunk), offset = address - chunk * 1024;
    return offset + 1 < bytes.length ? bytes[offset] | (bytes[offset + 1] << 8) : null;
  };
  /** The stack pointer, read now (it moves at each call), and the registers it was read from. */
  const readSp = async () => {
    const list = JSON.parse(await call("sf.debug.registers"));
    const value = (name) => list.find(([other]) => other === name)?.[2];
    // The registers the description names, else where every classic AVR has it.
    let low = value("SPL"), high = value("SPH") ?? 0;
    if (low === undefined) [low, high] = [...await call("sf.debug.read", "data", 0x5D, 2)];
    return {sp: (high << 8) | low, list};
  };
  const readStack = async () => {
    const {sp, list} = await readSp();
    const size = list.some(([name]) => name === "EIND") ? 3 : 2;  // Bytes of a return address: three beyond 128 KiB of program
    const bytes = [...await call("sf.debug.read", "data", sp + 1, 256)];
    const found = [];
    for (let index = 0; index + size <= bytes.length && found.length < 16; ++index) {
      // A return address is pushed low byte first on a stack that grows down: its high byte is the first met.
      const back = bytes.slice(index, index + size).reduce((sum, byte) => sum * 256 + byte, 0) * 2;
      if (back < 4) continue;
      const first = await wordAt(back - 4), second = await wordAt(back - 2);
      if (second === null) continue;
      let frame = null;
      if (first !== null && (first & 0xFE0E) === 0x940E) frame = {from: back - 4, target: ((((first >> 3) & 0x3E) | (first & 1)) * 0x10000 + second) * 2};
      else if ((second & 0xF000) === 0xD000) frame = {from: back - 2, target: back + ((second & 0xFFF) - (second & 0x800 ? 0x1000 : 0)) * 2};
      else if (second === 0x9509 || second === 0x9519) frame = {from: back - 2, target: null};
      if (!frame) continue;
      found.push({...frame, back});
      index += size - 1;
    }
    let names = [];
    try { names = found.length ? JSON.parse(await call("sf.debug.symbols", found.map((frame) => frame.from))) : []; } catch { names = []; }
    frames = found.map((frame, index) => ({...frame, name: names[index] ?? ""}));
    renderStack();
  };
  const renderStack = () => {
    const pc = pcOf(state);
    const row = (text, note, current) => {
      const element = document.createElement("div");
      element.className = `debug-frame${current ? " current" : ""}`;
      element.setAttribute("role", "listitem");
      const where = document.createElement("span");
      where.textContent = text;
      const more = document.createElement("span");
      more.className = "muted";
      more.textContent = note;
      element.append(where, more);
      return element;
    };
    stackList.replaceChildren(row(hex(pc ?? 0, 4), state?.symbol ? `in ${state.symbol}` : "the program counter", true),
      ...frames.map((frame) => row(hex(frame.from, 4), `${frame.name ? `in ${frame.name}, ` : ""}called ${frame.target === null ? "through Z" : hex(frame.target, 4)}`, false)));
    $("[data-debug=stack-count]").textContent = frames.length ? `${frames.length} call${frames.length === 1 ? "" : "s"}` : "no call found";
  };

  /** Where the program is, and what stopped it when a watchpoint did. */
  const renderWhere = () => {
    if (!state || !supported) return;
    const stoppedOn = state.stop === "watchpoint" && !state.running ? `stopped: ${hex(watched.hit, 4)}${nameOf(watched.hit) ? ` ${nameOf(watched.hit)}` : ""} was accessed` : "";
    where.textContent = state.arch !== "avr" ? `no listing for ${state.arch}` : [state.symbol ? `in ${state.symbol}` : "", stoppedOn].filter(Boolean).join(" · ");
    // The row of the watchpoint that stopped it says so with the same frame as the message.
    for (const row of watchList.children) row.classList.toggle("current", Boolean(stoppedOn) && Number(row.dataset.address) === watched.hit);
  };
  const accessText = {write: "written", read: "read", access: "read or written"};
  const nameOf = (address) => registers.find(([, at]) => at === address)?.[0] ?? "";
  const renderWatch = () => {
    const stopped = state?.stop === "watchpoint" && !state.running;
    watchList.replaceChildren(...watched.list.map(([address, access]) => {
      const element = document.createElement("div");
      element.className = `debug-frame${stopped && watched.hit === address ? " current" : ""}`;
      element.setAttribute("role", "listitem");
      element.dataset.address = String(address);
      const where = document.createElement("span");
      where.textContent = `${hex(address, 4)}${nameOf(address) ? ` ${nameOf(address)}` : ""}`;
      const more = document.createElement("span");
      more.className = "muted";
      more.textContent = `when ${accessText[access] ?? access}`;
      const remove = document.createElement("button");
      remove.type = "button";
      remove.className = "small";
      remove.textContent = "Remove";
      remove.setAttribute("aria-label", `Remove the watchpoint at ${hex(address, 4)}`);
      element.append(where, more, remove);
      return element;
    }));
    $("[data-debug=watch-count]").textContent = watched.list.length ? String(watched.list.length) : "";
  };
  const readWatch = async () => {
    if (!registers.length) registers = JSON.parse(await call("sf.debug.registers"));
    watched = JSON.parse(await call("sf.watchpoints"));
    renderWatch();
    renderWhere();
  };
  /** Watches a register (by name) or an address of the data space: the emulation stops when it is `access`ed. */
  const addWatch = async (text, access = "write") => {
    if (!registers.length) registers = JSON.parse(await call("sf.debug.registers"));
    const wanted = String(text).trim();
    const named = registers.find(([name]) => name === wanted.toUpperCase());
    const address = named ? named[1] : /^0x[0-9a-f]+$/i.test(wanted) ? Number.parseInt(wanted.slice(2), 16) : /^\d+$/.test(wanted) ? Number(wanted) : NaN;
    watchProblem.hidden = Number.isFinite(address);
    watchAddress.setAttribute("aria-invalid", String(!Number.isFinite(address)));
    if (!Number.isFinite(address)) { watchProblem.textContent = "A register by its name, or an address: PORTB, 0x0100, 256"; return false; }
    try { await call("sf.addWatchpoint", address, access); } catch (error) { watchProblem.hidden = false; watchProblem.textContent = String(error.message ?? error); return false; }
    await readWatch();
    return true;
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
    renderWhere();
    if (state.arch !== "avr") { if (lines.length) { lines = []; code.replaceChildren(); } shownAt = null; }
    busy = true;
    try {
      if (state.arch === "avr" && (force || key !== shownAt)) { await readCode(pc); shownAt = key; }
      if (io.open && (force || !state.running || now - lastRead >= 250)) await readRegisters();
      if (memory.open && (force || !state.running || now - lastRead >= 250)) await readMemory();
      // The stack of a running program changes at every call: read when it stops, or when asked.
      if (stack.open && state.arch === "avr" && (force || !state.running)) await readStack();
      if (watch.open || state.stop === "watchpoint") await readWatch();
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
      // Where a step over has its own breakpoint, the breakpoint asked for is that one, which becomes the person's.
      if (stepping?.added && stepping.next === address) stepping.added = false;
      else await call(breakpoints.has(address) ? "sf.removeBreakpoint" : "sf.addBreakpoint", address);
      breakpoints = new Set([...await call("sf.breakpoints")]);
      renderCode(pcOf(state));
      code.querySelector(`.debug-line[data-address="${address}"] .debug-break`)?.focus();
    } catch (error) { console.warn(`debug: ${error.message ?? error}`); }
  });
  $("[data-debug=step-over]").addEventListener("click", () => stepOver().catch((error) => console.warn(`debug: ${error.message ?? error}`)));
  $("[data-debug=watch-add]").addEventListener("click", async () => { if (await addWatch(watchAddress.value, watchAccess.value)) watchAddress.value = ""; });
  watchAddress.addEventListener("keydown", (event) => { if (event.key === "Enter") { event.preventDefault(); $("[data-debug=watch-add]").click(); } });
  watchList.addEventListener("click", async (event) => {
    const row = event.target.closest("button")?.closest(".debug-frame");
    if (!row) return;
    await call("sf.removeWatchpoint", Number(row.dataset.address)).catch(() => {});
    await readWatch();
  });
  stack.addEventListener("toggle", () => { if (stack.open) refresh(true); });
  watch.addEventListener("toggle", () => { if (watch.open) refresh(true); });
  $("[data-debug=clear]").addEventListener("click", async () => {
    stepping = null;  // Its breakpoint goes with the others: the step is over, wherever the program is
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
      // The program read for the call stack is read again after a reset too: a firmware built again keeps its name.
      if (next.firmware !== state?.firmware || next.chipRevision !== state?.chipRevision || next.serialRevision !== state?.serialRevision) program.clear();
      if (next.chipRevision !== state?.chipRevision || next.mcuId !== state?.mcuId) { registers = []; previous = new Map(); }  // Another chip: other registers
      state = next;
      // The call stepped over came back (or the emulation stopped elsewhere): its breakpoint goes.
      if (stepping && !stepping.checking && !next.running && (next.cycles !== stepping.cycles || performance.now() - stepping.started > 500)) landed(next);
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
    /** One instruction; a call runs to its return. Resolved once the emulation was asked. */
    stepOver,
    /** Whether a call is being run to its return. */
    get stepping() { return stepping !== null; },
    /** The calls found on the stack, the latest first: [{from, target, back, name}]. */
    get stack() { return frames.map((frame) => ({...frame})); },
    /** The watchpoints: {list: [[address, access]], hit}. */
    get watchpoints() { return {list: watched.list.map((entry) => [...entry]), hit: watched.hit}; },
    watch: addWatch,
    unwatch: async (address) => { await call("sf.removeWatchpoint", address); await readWatch(); },
  };
};
