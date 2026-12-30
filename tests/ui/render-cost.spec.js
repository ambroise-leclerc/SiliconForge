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
    const line = `${label}: ${measured.perFrame.toFixed(2)} ms per frame over ${measured.frames} frames of ${measured.size} characters ${JSON.stringify(each)}`;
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
    expect(measured.size).withContext("the characters of a frame").toBeGreaterThan(1000);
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
    expect(sf().renderCost.stop()).toEqual({frames: 0, cost: {}, perFrame: 0, size: 0});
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

// What is not shown is not drawn (#309): a view of the board catches up when it is shown again; the list of the pins and
// the registers of the CPU stay up to date, shown or not, and write in the page only where a value differs.
describe("A frame is given to what is shown", () => {
  const sf = () => window.siliconForge;
  const $ = (id) => document.getElementById(id);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 5));
    }
  };
  const io = () => document.querySelector('.po-io[data-pin="PD2"]');
  const leg = () => document.querySelector('#breadboard [data-pin="PD2"]');
  const row = () => document.querySelector('.pin[data-pin="PD2"]');
  const frames = async (count) => {
    const from = sf().state.frame;
    await sf().waitFor((state) => state.frame >= from + count, 10000);
  };

  afterAll(async () => {
    await sf().setPin("D2", null);
    $("tab-breadboard").click();
  });

  it("does not draw a view of the board that is not shown, which catches up when it is shown again", async () => {
    // The pinout is shown while the pin is low.
    $("tab-pinout").click();
    await sf().setPin("D2", 0);
    await until(() => io().dataset.state === "0", "the pin low on the pinout");
    // The board is shown while the pin rises: it follows, the pinout does not.
    $("tab-breadboard").click();
    await sf().setPin("D2", 1);
    await sf().waitForPin("D2", sf().pinState.high, 10000);
    await until(() => leg()?.dataset.state === "1", "the pin high on the board");
    await frames(3);
    expect(io().dataset.state).withContext("the pinout, not shown").toBe("0");
    // Shown again, it is drawn at once with the frame of the moment.
    $("tab-pinout").click();
    expect(io().dataset.state).withContext("the pinout, shown again").toBe("1");
    // And the other way round.
    await sf().setPin("D2", 0);
    await until(() => io().dataset.state === "0", "the pin low on the pinout again");
    await frames(3);
    expect(leg().dataset.state).withContext("the board, not shown").toBe("1");
    $("tab-breadboard").click();
    expect(leg().dataset.state).withContext("the board, shown again").toBe("0");
  });

  it("keeps the list of the pins up to date while it is not shown, in the same rows", async () => {
    expect($("view-pins").classList.contains("selected")).toBe(false);
    const before = row();
    await sf().setPin("D2", 1);
    await until(() => row().dataset.state === "1", "the row of the pin high");
    await sf().setPin("D2", 0);
    await until(() => row().dataset.state === "0", "the row of the pin low");
    expect(row()).toBe(before);
  });

  it("writes the registers of the CPU where they change, in the same elements", async () => {
    if (!sf().state.running) await sf().run();
    await until(() => $("registers").children.length === 32, "the registers");
    const first = $("registers").firstElementChild, counter = $("special").querySelector("[data-register=PC] .value");
    const shown = counter.textContent;
    await until(() => counter.textContent !== shown, "the program counter moving");
    await frames(5);
    expect($("registers").firstElementChild).toBe(first);
    expect($("special").querySelector("[data-register=PC] .value")).toBe(counter);
    expect(first.querySelector(".value").textContent).toMatch(/^[0-9A-F]{2}$/);
  });
});
