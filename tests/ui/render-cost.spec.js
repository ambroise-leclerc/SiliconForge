// The cost of a frame (#308): the page is sent its whole state about thirty times a second, and gives it to each of its
// consumers (ui/siliconforge.js, `render`). This spec measures the time the page spends on a frame, by consumer, with the
// demonstration circuit and with a circuit of 200 parts, on each view of the board. It is the reference the state by
// topics (#309) is measured against: docs/benchmarks/ui-render-cost.json keeps the figures. No limit in time is required
// here: the figures depend on the machine that runs the spec.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 90000;

describe("Cost of a frame", () => {
  const sf = () => window.siliconForge;
  const frames = 60;
  const until = async (predicate, what, timeoutMs = 40000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 5));
    }
  };
  const view = async (name) => {
    document.getElementById(`tab-${name}`).click();
    await until(() => document.getElementById(`tab-${name}`).getAttribute("aria-selected") === "true", `the ${name} view`);
  };
  const loaded = () => {
    const components = [], wires = [];
    for (const row of ["a", "c", "h", "j"])
      for (let column = 40; column + 2 <= 400 && components.length < 200; column += 4)
        components.push({id: `r-load-${components.length}`, type: "resistor", at: {a: `${row}${column}`, b: `${row}${column + 2}`}, properties: {resistance: 220}});
    for (const [from, to] of [["b", "d"], ["g", "i"]])
      for (let column = 40; column <= 400 && wires.length < 300; column += 2)
        wires.push({from: `${from}${column}`, to: `${to}${column}`, color: "green"});
    return JSON.stringify({formatVersion: 1, name: "Load", board: {type: "breadboard", columns: 400}, chip: {mcu: "atmega328p", column: 6}, components, wires});
  };
  /** Measures `frames` frames and keeps the figures under `label`. */
  const measure = async (label) => {
    sf().renderCost.start();
    // The frames this page rendered are counted, not the numbers they bear: a page that falls behind is sent fewer.
    await until(() => sf().renderCost.frames >= frames, `${frames} frames`);
    const measured = sf().renderCost.stop();
    const each = Object.fromEntries(Object.entries(measured.cost).map(([name, total]) => [name, Number((total / measured.frames).toFixed(3))]));
    const line = `${label}: ${measured.perFrame.toFixed(2)} ms per frame over ${measured.frames} frames ${JSON.stringify(each)}`;
    console.log(line);
    (window.siliconForgeMeasures ??= []).push(line);
    return measured;
  };
  const check = (measured) => {
    expect(measured.frames).toBeGreaterThanOrEqual(frames);
    expect(Object.keys(measured.cost).sort()).withContext("a figure per consumer").toEqual(["parse", ...sf().renderCost.consumers].sort());
    // No limit in time here: the figures depend on the machine, and are read in docs/benchmarks/ui-render-cost.json.
    const total = Object.values(measured.cost).reduce((sum, value) => sum + value, 0);
    expect(measured.perFrame).withContext("the sum of the consumers, for one frame").toBeCloseTo(total / measured.frames, 6);
    expect(Object.values(measured.cost).every((value) => Number.isFinite(value) && value >= 0)).toBe(true);
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board");
    if (!sf().state.running) document.getElementById("run").click();
    await sf().waitFor((state) => state.running, 10000);
  });

  it("measures nothing outside a measure", () => {
    expect(sf().renderCost.stop()).toEqual({frames: 0, cost: {}, perFrame: 0});
    expect(sf().renderCost.consumers).toContain("pins");
    expect(sf().renderCost.frames).toBe(0);
  });

  for (const name of ["breadboard", "pinout", "pins"]) {
    it(`is measured on the ${name} view, with the demonstration circuit`, async () => {
      await view(name);
      check(await measure(`demonstration circuit, ${name}`));
    });
  }

  it("is measured with 200 parts and 300 wires", async () => {
    await view("breadboard");
    await sf().loadCircuit("load.json", loaded());
    await until(() => document.querySelectorAll('#breadboard [data-id^="r-load-"]').length >= 200, "the 200 parts");
    if (!sf().state.running) document.getElementById("run").click();
    await sf().waitFor((state) => state.running, 10000);
    check(await measure("200 parts, breadboard"));
    await view("pins");
    check(await measure("200 parts, pins"));
    await view("breadboard");
  });
});
