// The design of an FPGA opened from the native window (#337): the entry of the File menu that opens a firmware opens a
// design when the chip is an FPGA, in two dialogs of the system, the netlist then the constraints. No spec can choose
// in a dialog of the system: SILICONFORGE_TEST_CHOSEN_NETLIST and SILICONFORGE_TEST_CHOSEN_CONSTRAINTS answer in their
// place (designs/blink).
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 30000;

describe("A design opened from the dialogs of the system", () => {
  const sf = () => window.siliconForge;
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
    await until(() => sf().menu, "the menu of the window");
  }, 40000);

  it("asks for the netlist, then for the constraints, and configures the FPGA", async () => {
    if (!(await sf().menu.installed)) { pending("a native window only"); return; }
    await sf().selectMcu("gw1nsr-4c");
    await sf().waitFor((state) => state.mcu === "GW1NSR-4C" && state.design === null, 20000);
    expect(await sf().openFile("firmware")).toBe("blink.json");
    await sf().waitFor((state) => state.design?.top === "blink", 10000);
    expect(sf().state.firmware).toBe("blink.json");
    expect(sf().state.design).toEqual(jasmine.objectContaining({cells: 2, registers: 24, ports: 3, settled: true}));
    // Placed by the constraints that were chosen: the LED is the pin 10, which the design drives.
    expect(sf().state.pins.find((pin) => pin.name === "IOT7A").output).toBe(true);
    await webFront.cppFunction("sf.pause")();
  });
});
