// The Debug view of the CPU section (ui/debug.js): the program around the program counter as the assembler writes it,
// breakpoints that stop the emulation, the registers the description of the MCU names, a window on the memory.
jasmine.getEnv().configure({random: false});
// A window behind others has its timers slowed to one a second: the waits of a case then outlast the default 5 s.
jasmine.DEFAULT_TIMEOUT_INTERVAL = 60000;

describe("Debug view", () => {
  const sf = () => window.siliconForge;
  const debug = () => sf().debug;
  const root = () => document.getElementById("debug");
  const panel = () => document.querySelector('.side-pane [data-fold="cpu"]');
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const row = (address) => root().querySelector(`.debug-line[data-address="${address}"]`);

  beforeAll(async () => {
    await sf().waitFor((state) => state.cycles > 0, 20000);
    await sf().pause();
    await sf().waitFor((state) => !state.running, 5000);
    if (panel().classList.contains("collapsed")) panel().querySelector(".section-toggle").click();
    await debug().refresh();
  });
  afterAll(async () => { await webFront.cppFunction("sf.clearBreakpoints")(); });

  it("lists the program around the program counter, as the assembler writes it", async () => {
    await until(() => debug().lines.some((line) => line.address === sf().state.pc), "the instruction at the program counter");
    const current = root().querySelector(".debug-line.current");
    expect(Number(current.dataset.address)).toBe(sf().state.pc);
    expect(current.getAttribute("aria-current")).toBe("true");
    // Each line: an address, the words of the instruction, its text; the addresses follow one another.
    const lines = debug().lines;
    expect(lines.length).toBeGreaterThan(8);
    for (let index = 1; index < lines.length; ++index) expect(lines[index].address).toBe(lines[index - 1].address + 2 * lines[index - 1].words.length);
    expect(current.querySelector(".debug-text").textContent).toMatch(/^[a-z.]+( |$)/);
    // Where an instruction starts is known from the program counter on; a line before it that is only a guess takes no breakpoint.
    expect(debug().certainFrom).toBeLessThanOrEqual(sf().state.pc);
    for (const line of root().querySelectorAll(".debug-line")) {
      const guessed = Number(line.dataset.address) < debug().certainFrom;
      expect(line.classList.contains("guessed")).toBe(guessed);
      expect(line.querySelector(".debug-break").disabled).toBe(guessed);
    }
    // The vectors of an AVR firmware are jumps: the listing at address 0 starts with one.
    const first = window.siliconForge.modules.Avr.disassemble([...await webFront.cppFunction("sf.debug.read")("program", 0, 8)], 0);
    expect(first[0].text).toMatch(/^(jmp|rjmp) 0x[0-9A-F]{4}$/);
    expect(first[0].target).toBeGreaterThan(0);
  });

  it("follows the program counter at each step", async () => {
    const before = sf().state.pc;
    await sf().step();
    await sf().waitFor((state) => state.pc !== before, 5000);
    await until(() => Number(root().querySelector(".debug-line.current")?.dataset.address) === sf().state.pc, "the listing at the new program counter");
  });

  it("stops the emulation at a breakpoint set on a line, and clears it", async () => {
    // A breakpoint on the instruction the program is at: a loop comes back to it.
    await sf().pause();
    await sf().reset();
    await sf().waitFor((state) => !state.running && state.pc === 0, 5000);
    await debug().refresh();
    await until(() => debug().lines[0]?.address === 0, "the listing from the reset vector");
    const target = debug().lines[0].target;
    expect(target).toBeGreaterThan(0);
    await webFront.cppFunction("sf.addBreakpoint")(target);
    await debug().refresh();
    expect(debug().breakpoints).toContain(target);
    await sf().run();
    await sf().waitFor((state) => !state.running && state.pc === target, 10000);
    await until(() => row(target)?.classList.contains("current"), "the line of the breakpoint shown as the current one");
    const stop = row(target).querySelector(".debug-break");
    expect(stop.getAttribute("aria-pressed")).toBe("true");
    // A click on the mark of the line removes it; a click again sets it.
    stop.click();
    await until(() => !debug().breakpoints.includes(target), "the breakpoint removed");
    expect(row(target).querySelector(".debug-break").getAttribute("aria-pressed")).toBe("false");
    row(target).querySelector(".debug-break").click();
    await until(() => debug().breakpoints.includes(target), "the breakpoint set again");
    root().querySelector("[data-debug=clear]").click();
    await until(() => debug().breakpoints.length === 0, "no breakpoint");
  });

  it("shows the registers the description names, with their values, and filters them by name", async () => {
    const io = root().querySelector("[data-debug=io]");
    io.open = true;
    await until(() => debug().registers.length > 20, "the named registers");
    const names = debug().registers.map(([name]) => name);
    for (const name of ["PORTB", "DDRB", "SREG", "SPL"]) expect(names).toContain(name);
    // By address, and with the value the emulation holds: SREG is the status register of the frame.
    const addresses = debug().registers.map(([, address]) => address);
    expect(addresses).toEqual([...addresses].sort((a, b) => a - b));
    const sreg = sf().state.registers.find(([name]) => name === "SREG")[1];
    expect(debug().registers.find(([name]) => name === "SREG")[2]).toBe(sreg);
    const filter = root().querySelector("[data-debug=io-filter]");
    filter.value = "ddr";
    filter.dispatchEvent(new Event("input"));
    const shown = [...root().querySelectorAll(".debug-register b")].map((label) => label.textContent);
    expect(shown.length).toBeGreaterThan(0);
    expect(shown.every((name) => name.includes("DDR"))).toBe(true);
    filter.value = "";
    filter.dispatchEvent(new Event("input"));
    io.open = false;
  });

  it("shows the bytes of a memory at an address, and says when the address is none", async () => {
    const memory = root().querySelector("[data-debug=memory]");
    const dump = () => root().querySelector("[data-debug=memory-dump]").textContent;
    const address = root().querySelector("[data-debug=memory-address]");
    memory.open = true;
    root().querySelector("[data-debug=memory-space]").value = "program";
    address.value = "0x0000";
    address.dispatchEvent(new Event("change"));
    await until(() => /^0x0000 {2}/.test(dump()), "the program memory at 0");
    const bytes = [...await webFront.cppFunction("sf.debug.read")("program", 0, 16)];
    expect(dump().split("\n")[0]).toContain(bytes.map((byte) => byte.toString(16).toUpperCase().padStart(2, "0")).join(" "));
    expect(dump().split("\n").length).toBe(8);
    address.value = "here";
    address.dispatchEvent(new Event("change"));
    await until(() => dump().startsWith("An address"), "the word on the address");
    expect(address.getAttribute("aria-invalid")).toBe("true");
    await expectAsync(webFront.cppFunction("sf.debug.read")("nowhere", 0, 16)).toBeRejected();
    await expectAsync(webFront.cppFunction("sf.debug.read")("data", 0, 4096)).toBeRejected();
    memory.open = false;
  });
});
