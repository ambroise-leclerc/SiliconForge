// A chip without a processor in the window (ADR 0014, #305): an FPGA is selected like a microcontroller, the frames
// say it executes no program, and what only a processor has (a firmware, a step, breakpoints) is refused or empty
// without an error in the page.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 30000;

describe("A chip without a processor in the window", () => {
  const sf = () => window.siliconForge;
  const call = (name, ...args) => webFront.cppFunction(name)(...args);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  /** The code an sf.* function is refused with. */
  const refusal = async (promise) => {
    try { await promise; } catch (error) { return error.code; }
    return null;
  };

  const errors = [];
  const onError = (event) => errors.push(event.message ?? String(event.reason));
  beforeAll(async () => {
    window.addEventListener("error", onError);
    window.addEventListener("unhandledrejection", onError);
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
  }, 40000);
  afterAll(() => {
    window.removeEventListener("error", onError);
    window.removeEventListener("unhandledrejection", onError);
  });

  it("says that a microcontroller has a processor", async () => {
    expect(sf().state.processor).toBe(true);
    expect(sf().state.arch).toBe("avr");
    expect(Number.isFinite(sf().state.pc)).toBe(true);
    expect(sf().state.registers.length).toBeGreaterThan(30);
  });

  it("selects an FPGA of the catalogue: its frames have pins, no program counter and no register", async () => {
    await sf().selectMcu("gw1nsr-4c");
    await sf().waitFor((state) => state.mcu === "GW1NSR-4C", 10000);
    const state = sf().state;
    expect(state.arch).toBe("fpga");
    expect(state.mcuId).toBe("gw1nsr-4c");
    expect(state.processor).toBe(false);
    expect(state.pc).toBeNull();
    expect(state.symbol).toBe("");
    expect(state.registers).toEqual([]);
    expect(state.pins.length).toBe(39);  // The user I/O of the QFN48
    expect(state.pins.map((pin) => pin.name)).toContain("IOT7A");
    expect(state.clockHz).toBe(54000000);
    // The circuit of the microcontroller is not made for this chip: the board is bare.
    expect(await sf().circuit()).toBeNull();
    const chip = await sf().chip();
    expect(chip.package).toBe("QFN48P");
    expect(chip.pins.length).toBe(48);
  });

  it("refuses what only a processor does, and gives empty lists for what only it has", async () => {
    expect(await refusal(call("sf.addBreakpoint", 0))).toBe("siliconforge.noProcessor");
    expect(await refusal(call("sf.addWatchpoint", 0x100, "write"))).toBe("siliconforge.noProcessor");
    expect(await refusal(call("sf.debug.read", "data", 0, 16))).toBe("siliconforge.noProcessor");
    expect(Array.from(await call("sf.breakpoints"))).toEqual([]);
    expect(JSON.parse(await call("sf.watchpoints"))).toEqual({list: [], hit: null});
    expect(JSON.parse(await call("sf.debug.registers"))).toEqual([]);
    expect(JSON.parse(await call("sf.debug.symbols", [0, 2]))).toEqual(["", ""]);
    // A firmware has nowhere to go.
    const hex = new TextEncoder().encode(":020000000C945E\n:00000001FF\n");  // One instruction: a firmware a processor would take
    expect(await refusal(call("sf.loadFirmware", "empty.hex", Array.from(hex)))).toBe("siliconforge.noProcessor");
    expect(sf().state.firmware ?? "").toBe("");
  });

  it("runs, pauses and steps it without a program: time advances, and the page reports no error", async () => {
    const before = sf().state.cycles;
    await call("sf.run");
    await sf().waitFor((state) => state.running && state.cycles > before, 10000);
    await call("sf.pause");
    await sf().waitFor((state) => !state.running, 10000);
    const paused = sf().state.cycles;
    await call("sf.step");  // Nothing to execute: it stays where it is
    await new Promise((resolve) => setTimeout(resolve, 200));
    expect(sf().state.cycles).toBe(paused);
    expect(sf().state.running).toBe(false);
    await call("sf.reset");
    await sf().waitFor((state) => state.cycles === 0, 10000);
    expect(document.getElementById("status").textContent).not.toContain("NaN");
    expect(errors).toEqual([]);
  });

  it("goes back to a microcontroller, which has its processor again", async () => {
    await sf().selectMcu("atmega328p");
    await sf().waitFor((state) => state.mcu === "ATmega328P" && state.processor === true, 10000);
    expect(Number.isFinite(sf().state.pc)).toBe(true);
    expect(errors).toEqual([]);
  });
});
