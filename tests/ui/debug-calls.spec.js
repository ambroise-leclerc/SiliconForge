// The Debug view on a firmware that calls functions (ui/debug.js): a call stepped over runs to its return, the calls
// found on the stack of the chip, and the watchpoints that stop the emulation when a register or a byte is accessed.
jasmine.getEnv().configure({random: false});
// A window behind others has its timers slowed to one a second: the waits of a case then outlast the default 5 s.
jasmine.DEFAULT_TIMEOUT_INTERVAL = 60000;

describe("Debug view, calls and watchpoints", () => {
  const sf = () => window.siliconForge;
  const debug = () => sf().debug;
  const root = () => document.getElementById("debug");
  const panel = () => document.querySelector('.side-pane [data-fold="cpu"]');
  const cpp = (name, ...values) => webFront.cppFunction(name)(...values);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  let calls = [];  // The call instructions of the program, by address: the first is the call of main, which never returns

  /** Runs from a reset to the instruction at `address`, through a breakpoint removed there. */
  const runTo = async (address) => {
    await sf().pause();
    await sf().reset();
    await cpp("sf.clearBreakpoints");
    await cpp("sf.addBreakpoint", address);
    await sf().run();
    await sf().waitFor((state) => !state.running && state.pc === address, 10000);
    await cpp("sf.removeBreakpoint", address);
    await debug().refresh();
  };

  beforeAll(async () => {
    await sf().waitFor((state) => state.cycles > 0, 20000);
    await sf().pause();
    await sf().waitFor((state) => !state.running, 5000);
    if (panel().classList.contains("collapsed")) panel().querySelector(".section-toggle").click();
    const bytes = [];
    for (let at = 0; at < 2048; at += 1024) bytes.push(...await cpp("sf.debug.read", "program", at, 1024));
    calls = window.siliconForge.modules.Avr.disassemble(bytes, 0).filter((line) => /^call /.test(line.text));
  });
  afterAll(async () => { await cpp("sf.clearBreakpoints"); await cpp("sf.clearWatchpoints"); });

  it("runs a call to its return when it is stepped over, and leaves no breakpoint behind", async () => {
    expect(calls.length).withContext("calls in the firmware").toBeGreaterThan(1);
    const call = calls[1];
    await runTo(call.address);
    const cycles = sf().state.cycles;
    root().querySelector("[data-debug=step-over]").click();
    await sf().waitFor((state) => !state.running && state.pc === call.address + 4, 10000);
    await until(() => !debug().stepping, "the step over done");
    // The function ran: more than the few cycles of the call instruction alone.
    expect(sf().state.cycles - cycles).toBeGreaterThan(8);
    expect([...await cpp("sf.breakpoints")]).toEqual([]);
    // A breakpoint the person has at the return address stays: set behind the back of the view, it is still theirs.
    await runTo(call.address);
    await cpp("sf.addBreakpoint", call.address + 4);
    await debug().stepOver();
    await sf().waitFor((state) => !state.running && state.pc === call.address + 4, 10000);
    await until(() => !debug().stepping, "the step over done");
    expect([...await cpp("sf.breakpoints")]).toEqual([call.address + 4]);
    await cpp("sf.clearBreakpoints");
    // While the emulation runs, it is one step that stops it, as Step does.
    await sf().run();
    await sf().waitFor((state) => state.running, 5000);
    await debug().stepOver();
    await sf().waitFor((state) => !state.running, 5000);
    expect(debug().stepping).toBe(false);
    expect([...await cpp("sf.breakpoints")]).toEqual([]);
    // An instruction that calls nothing is one step.
    const before = sf().state.pc;
    await debug().stepOver();
    await sf().waitFor((state) => state.pc !== before, 5000);
    expect(debug().stepping).toBe(false);
  });

  it("lists the calls found on the stack, the latest first", async () => {
    const [main, inner] = calls;
    await runTo(inner.target);
    const fold = root().querySelector("[data-debug=stack]");
    fold.open = true;
    await debug().refresh();
    await until(() => debug().stack.length >= 2, "the calls on the stack");
    const stack = debug().stack;
    expect(stack[0].from).toBe(inner.address);
    expect(stack[0].target).toBe(inner.target);
    expect(stack[0].back).toBe(inner.address + 4);
    expect(stack[1].from).toBe(main.address);
    expect(stack[1].target).toBe(main.target);
    const rows = [...root().querySelectorAll("[data-debug=stack-list] .debug-frame")];
    expect(rows.length).toBe(stack.length + 1);
    expect(rows[0].classList.contains("current")).toBe(true);
    expect(rows[0].textContent).toContain(inner.target.toString(16).toUpperCase().padStart(4, "0"));
    expect(rows[1].textContent).toContain("called");
    expect(root().querySelector("[data-debug=stack-count]").textContent).toMatch(/^\d+ calls$/);
    fold.open = false;
  });

  it("stops the emulation when a watched register is written, and says which", async () => {
    const fold = root().querySelector("[data-debug=watch]");
    fold.open = true;
    await sf().pause();
    await sf().reset();
    await debug().refresh();
    // Not an address, not a register: said, and nothing is watched.
    expect(await debug().watch("nowhere")).toBe(false);
    expect(root().querySelector("[data-debug=watch-problem]").hidden).toBe(false);
    expect(debug().watchpoints.list).toEqual([]);
    // The register the firmware sets its PWM duty cycle in, by its name, from the field of the view.
    const field = root().querySelector("[data-debug=watch-address]");
    field.value = "ocr0a";
    root().querySelector("[data-debug=watch-add]").click();
    await until(() => debug().watchpoints.list.length === 1, "the watchpoint listed");
    const ocr0a = debug().registers.find(([name]) => name === "OCR0A")[1];
    expect(debug().watchpoints.list).toEqual([[ocr0a, "write"]]);
    expect(root().querySelector("[data-debug=watch-list]").textContent).toContain("OCR0A");
    await sf().run();
    await sf().waitFor((state) => !state.running && state.stop === "watchpoint", 15000);
    await until(() => debug().watchpoints.hit === ocr0a, "the register that was accessed");
    await until(() => root().querySelector("[data-debug=where]").textContent.includes("OCR0A"), "the stop told");
    expect(root().querySelector(`[data-debug=watch-list] .debug-frame[data-address="${ocr0a}"]`).classList.contains("current")).toBe(true);
    // Removed from its row: the emulation runs on.
    root().querySelector("[data-debug=watch-list] button").click();
    await until(() => debug().watchpoints.list.length === 0, "no watchpoint");
    const cycles = sf().state.cycles;
    await sf().run();
    // Far beyond the next write of the register: nothing stops it.
    await sf().waitFor((state) => state.cycles > cycles + 4000000 || (!state.running && state.cycles > cycles), 15000);
    expect(sf().state.stop).withContext("what stopped the emulation").toBeNull();
    expect(sf().state.running).toBe(true);
    await sf().pause();
    await expectAsync(cpp("sf.addWatchpoint", 0x100, "sometimes")).toBeRejected();
    fold.open = false;
  });
});
