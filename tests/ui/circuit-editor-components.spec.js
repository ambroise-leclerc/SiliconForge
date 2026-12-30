// The first batch of discrete components in the real window (#131): the RGB LED shows the additive mix of its channels while
// the firmware fades them, the buzzer writes the note it hears, and the capacitor, the inductor, the RGB LED and the buzzer
// are placed, set and undone like any part. The application starts on arduino-demo with blink.hex.
jasmine.getEnv().configure({random: false});

describe("Circuit editor, first batch of components", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const layer = (id) => document.querySelector(`#breadboard [data-id="${CSS.escape(id)}"]`);
  const until = async (predicate, what, timeoutMs = 15000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${typeof what === "function" ? what() : what}`);
      await new Promise((resolve) => setTimeout(resolve, 25));
    }
  };
  const errors = [];

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board", 20000);
    const original = console.error;
    console.error = (...args) => { errors.push(args.join(" ")); original.apply(console, args); };
    window.addEventListener("error", (event) => errors.push(String(event.message)));
  }, 40000);

  it("lists the four types in the catalog, with a variant each, and finds them by their words", async () => {
    const catalog = await sf().catalog();
    for (const type of ["capacitor", "inductor", "rgb-led", "buzzer"]) {
      const entry = catalog.types.find((item) => item.type === type);
      expect(entry).withContext(type).toBeDefined();
      expect(entry.catalog.presets.length).withContext(type).toBeGreaterThan(0);
    }
    const {search} = window.siliconForge.modules.PaletteSearch;
    expect(search(catalog, "rgb")[0].type).toBe("rgb-led");
    expect(search(catalog, "buzzer")[0].type).toBe("buzzer");
    expect(search(catalog, "condensateur")[0].type).toBe("capacitor");
    expect(search(catalog, "bobine")[0].type).toBe("inductor");
  });

  it("places, sets and undoes each part", async () => {
    const demo = await sf().circuit();
    await editor().edit({op: "remove", ids: [...demo.components.map((part) => part.id), ...demo.wires.map((wire) => wire.id)]});
    const count = errors.length;
    const placements = {
      capacitor: {a: "h20", b: "h21"},
      inductor: {a: "h24", b: "h28"},
      "rgb-led": {red: "f2", common: "f3", green: "f4", blue: "f5"},
      buzzer: {plus: "f8", minus: "f11"},
    };
    for (const [type, at] of Object.entries(placements)) {
      const {created: [id]} = await editor().edit({op: "add", type, at});
      await editor().settled();
      await until(() => layer(id) !== null, `${type} drawn`);
      expect(layer(id).getBoundingClientRect().width).toBeGreaterThan(4);
      const property = {capacitor: ["capacitance", 1e-5], inductor: ["inductance", 1e-3], "rgb-led": ["redForwardVoltage", 2.2], buzzer: ["resonance", 3000]}[type];
      await editor().edit({op: "setProperty", id, name: property[0], value: property[1]});
      expect((await sf().circuit()).components.find((part) => part.id === id).properties[property[0]]).toBe(property[1]);
      await editor().undo();
      await editor().undo();
      await editor().settled();
      await until(() => layer(id) === null, `${type} gone`);
    }
    expect(errors.slice(count)).toEqual([]);
    // A polarized capacitor shows its band, and a reversed or too high voltage its ring.
    const {created: [cap]} = await editor().edit({op: "add", type: "capacitor", at: {a: "h20", b: "h21"}, properties: {polarized: true, ratedVoltage: 16}});
    await editor().settled();
    await until(() => layer(cap)?.querySelector(".bb-capacitor-band") !== null, "the band of the electrolytic");
    expect(layer(cap).dataset.polarized).toBe("true");
    await editor().undo();
  });

  it("fades an RGB LED: the dome takes the additive mix of its three channels", async () => {
    await sf().selectCircuit("rgb-fade");
    await sf().loadExample("rgb_fade");
    await until(() => document.querySelector("#breadboard .bb-rgb-led") !== null, "the RGB LED");
    const mixes = new Set();
    await sf().setSpeed(0);
    const deadline = performance.now() + 15000;
    while (performance.now() < deadline && mixes.size < 3) {
      const mix = document.querySelector("#breadboard .bb-rgb-led")?.dataset.mix;
      if (mix && mix !== "off") mixes.add(mix);
      await new Promise((resolve) => setTimeout(resolve, 150));
    }
    expect(mixes.size).toBeGreaterThanOrEqual(3);
    const dome = document.querySelector("#breadboard .bb-rgb-led .bb-led-lens");
    expect(dome.getAttribute("fill")).toMatch(/^rgb\(|^#/);
    await sf().setSpeed(1);
  });

  it("writes the note the buzzer hears, and its waves move", async () => {
    await sf().selectCircuit("buzzer-melody");
    await sf().loadExample("buzzer_melody");
    await until(() => document.querySelector("#breadboard .bb-buzzer") !== null, "the buzzer");
    await until(() => document.querySelector("#breadboard .bb-buzzer")?.dataset.sounding === "true", "the buzzer sounding", 20000);
    await until(() => /\d+ Hz · [A-G]/.test(document.querySelector("#breadboard .bb-buzzer-note")?.textContent ?? ""), "the note written");
    expect(document.querySelector("#breadboard .bb-buzzer-note").textContent).toMatch(/^(440|521|665|868) Hz/);
  });
});
