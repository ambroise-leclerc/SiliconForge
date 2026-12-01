// The transient electrical model in the real window (#136), on the "rc-demo" circuit: 10 kohm from the supply rail charge
// 10 uF on A0, a time constant of 100 ms, from the moment the MCU starts. The oscilloscope shows the charge curve (a point
// per integration step of the model), not a square, and the capacitor reports its voltage in the frames.
jasmine.getEnv().configure({random: false});

describe("Transient model", () => {
  const sf = () => window.siliconForge;
  const scope = () => sf().instruments;
  const simulated = (state) => state.cycles / state.clockHz;
  const settle = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P" && state.firmware === "demo.hex", 20000);
    // A reset discharges the capacitor: the curve starts at cycle 0, in a capture that starts there too.
    await sf().pause();
    await sf().reset();
    await sf().waitFor((state) => !state.running && state.cycles === 0, 5000);
    await sf().setSpeed(0);
    await sf().run();
    await sf().waitFor((state) => simulated(state) > 0.8, 30000);
    await sf().pause();
    await sf().waitFor((state) => !state.running, 5000);
    await scope().sync();
  }, 60000);  // Wall-clock limits for a loaded machine; the measurements themselves are in simulated time

  it("records the charge of the RC on A0 as a curve through at least ten values", () => {
    const {t, v} = scope().samples("A0");
    const between = new Set(v.filter((volts) => volts > 0.01 && volts < 4.99).map((volts) => volts.toFixed(2)));
    expect(between.size).toBeGreaterThanOrEqual(10);
    // The analytical charge, 5 (1 - exp(-t / 100 ms)): 63 % at one time constant, settled after eight.
    const at = (time) => v[Math.max(0, t.findIndex((instant) => instant > time) - 1)];
    expect(at(0.1)).toBeCloseTo(5 * (1 - Math.exp(-1)), 1);
    expect(at(0.05)).toBeCloseTo(5 * (1 - Math.exp(-0.5)), 1);
    expect(at(0.79)).toBeGreaterThan(4.99);
  });

  it("reports the voltage of the capacitor in the frames", () => {
    expect(sf().component("c-a0").voltage).toBeGreaterThan(4.99);
  });

  it("draws the curve on the oscilloscope, in both themes", async () => {
    document.querySelector("[data-device=scope]")?.click();
    scope().set({mode: "scope", live: false, right: 0.5, span: 0.5, cursors: [null, null]});
    await settle(300);
    document.documentElement.dataset.theme = "dark";
    await settle(100);
    await webFrontCapture.screenshot("transient-rc-dark");
    document.documentElement.dataset.theme = "light";
    await settle(100);
    await webFrontCapture.screenshot("transient-rc-light");
    delete document.documentElement.dataset.theme;
  });
});
