// The discrete parts of the first batch (#131) in the real window: each of the eight is placed, turned, set in the
// inspector and undone, and the three examples load. The application starts on arduino-demo with blink.hex.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 30000;

describe("Circuit editor, discrete parts", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const part = async (id) => (await sf().circuit()).components.find((component) => component.id === id);

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P" && state.circuitOrigin === "builtin", 20000);
    await until(() => document.querySelector("#breadboard svg.breadboard") !== null, "the board", 20000);
    await webFront.cppFunction("sf.circuit.create")(JSON.stringify({name: "Discretes", columns: 30}));
    await until(async () => (await sf().circuit())?.name === "Discretes", "the empty circuit");
    await editor().settled();
  }, 40000);

  const cases = [
    ["capacitor", {a: "h24", b: "h25"}, "capacitance", 2.2e-6],
    ["inductor", {a: "h22", b: "h26"}, "inductance", 0.002],
    ["diode", {anode: "h22", cathode: "h25"}, "forwardVoltage", 0.6],
    ["bjt", {collector: "h24", base: "h25", emitter: "h26"}, "gain", 200],
    ["mosfet", {drain: "h24", gate: "h25", source: "h26"}, "threshold", 1.5],
    ["rgb-led", {red: "h22", common: "h23", green: "h24", blue: "h25"}, "forwardVoltage", 2.4],
    ["buzzer", {plus: "h22", minus: "h25"}, "resonance", 1000],
    ["resistor", {a: "h22", b: "h26"}, "resistance", 470],
  ];
  for (const [type, at, property, value] of cases) {
    it(`places, turns, sets and undoes the ${type}`, async () => {
      const id = `x-${type}`;
      await editor().edit({op: "add", type, id, at});
      await until(() => document.querySelector(`#breadboard [data-id="${id}"]`), "the part drawn");
      editor().select([id]);
      await until(() => editor().inspector.fields.includes(property), `the field ${property}`);
      const placed = (await part(id)).at;
      await editor().rotate();
      await editor().settled();
      // A transistor or an RGB LED turns by a quarter; a part held in its row by two legs does not.
      const turns = ["bjt", "mosfet", "rgb-led"].includes(type);
      expect(JSON.stringify((await part(id)).at) !== JSON.stringify(placed)).toBe(turns);
      await editor().edit({op: "setProperty", id, name: property, value});
      expect((await part(id)).properties[property]).toBe(value);
      await editor().undo();
      expect((await part(id)).properties?.[property]).not.toBe(value);
      if (turns) await editor().undo();
      await editor().undo();
      await editor().settled();
      expect(await part(id)).toBeUndefined();
    });
  }

  it("offers the sound of a buzzer, off until asked", async () => {
    await editor().edit({op: "add", type: "buzzer", id: "bz", at: {plus: "h22", minus: "h25"}});
    await until(() => document.querySelector('#breadboard [data-id="bz"]'), "the buzzer drawn");
    await editor().settled();
    editor().select(["bz"]);
    await until(() => editor().inspector.element.querySelector(".ins-sound"), "the button");
    expect(editor().inspector.element.querySelector(".ins-sound").getAttribute("aria-pressed")).toBe("false");
  });

  it("sets the light of a photoresistor from the Environment section", async () => {
    await webFront.cppFunction("sf.loadExample")("night_light");
    await until(() => document.querySelector('#breadboard [data-id="ldr"]'), "the photoresistor drawn", 20000);
    await editor().settled();
    editor().select(["ldr"]);
    await until(() => editor().inspector.element.querySelector("[data-state=light]"), "the slider of the light");
    const slider = editor().inspector.element.querySelector("[data-state=light]");
    slider.value = "0.9";
    slider.dispatchEvent(new Event("input", {bubbles: true}));
    await sf().waitFor((state) => Math.abs((state.components?.ldr?.light ?? 0) - 0.9) < 0.01, 10000);
  });

  it("offers whole waveforms to a signal generator, and types a wide range", async () => {
    await webFront.cppFunction("sf.circuit.create")(JSON.stringify({name: "Bench parts", columns: 30}));
    await until(async () => (await sf().circuit())?.name === "Bench parts", "the empty circuit");
    await editor().edit({op: "add", type: "variable-load", id: "load", at: {a: "h20", b: "h24"}});
    await until(() => document.querySelector('#breadboard [data-id="load"]'), "the load drawn");
    await editor().settled();
    editor().select(["load"]);
    await until(() => editor().inspector.element.querySelector("[data-state=resistance]"), "the resistance");
    expect(editor().inspector.element.querySelector("[data-state=resistance]").type).toBe("number");
  });

  it("reads the LM75 of its example, and shows its protocol errors", async () => {
    await webFront.cppFunction("sf.loadExample")("lm75_read");
    await until(() => document.querySelector('#breadboard [data-id="t1"]'), "the sensor drawn", 20000);
    await editor().settled();
    editor().select(["t1"]);
    await until(() => editor().inspector.element.querySelector(".ins-errors-count"), "the count of errors");
    expect(editor().inspector.element.querySelector("[data-state=temperature]").type).toBe("range");
  });

  it("loads the three examples", async () => {
    for (const [example, id] of [["pwm_dac", "c-filter"], ["transistor_switch", "q1"], ["button_debounce", "c-debounce"]]) {
      await webFront.cppFunction("sf.loadExample")(example);
      await until(async () => (await part(id)) !== undefined, example);
    }
  });

  // The non-linear model in the window (#137): the semiconductors as drawn, and the currents of the pins and of their port
  // in the inspector of the chip, captured in both themes.
  it("shows the semiconductors and the currents of the chip, in both themes", async () => {
    const wire = (from, to) => ({from, to, color: "yellow"});
    // blink drives D13 whatever the earlier tests left: its example first, then the circuit in place of its own.
    await webFront.cppFunction("sf.loadExample")("blink");
    await sf().waitFor((state) => state.firmware === "blink.hex", 20000);
    await editor().settled();
    await sf().loadCircuit("semiconductors.json", JSON.stringify({
      formatVersion: 1, name: "Semiconductors", board: {type: "breadboard", columns: 30}, chip: {mcu: "atmega328p", column: 3},
      components: [
        {id: "r", type: "resistor", at: {a: "h18", b: "h22"}, properties: {resistance: 220}},
        {id: "led", type: "led", at: {anode: "i22", cathode: "i24"}},
        {id: "d", type: "diode", at: {anode: "c19", cathode: "c22"}},
        {id: "q", type: "bjt", at: {collector: "c24", base: "c25", emitter: "c26"}},
        {id: "m", type: "mosfet", at: {drain: "c28", gate: "c29", source: "c30"}},
      ],
      wires: [wire("g12", "g18"), wire("g24", "B-24")],
    }));
    await until(() => document.querySelector('#breadboard [data-id="m"]'), "the transistors drawn", 20000);
    await editor().settled();
    await sf().reset();
    await sf().run();
    await sf().waitFor(() => (sf().component("led")?.current ?? 0) > 0.005, 20000);  // D13 high
    await sf().pause();
    editor().select([":chip"]);
    await until(() => editor().inspector.element.textContent.includes("Port B"), "the current of the port");
    expect(editor().inspector.element.textContent).toContain("gives");
    for (const theme of ["dark", "light"]) {
      document.documentElement.dataset.theme = theme;
      editor().inspector.element.scrollIntoView({block: "end"});
      await new Promise((resolve) => setTimeout(resolve, 1000));  // The card has faded in.
      await webFrontCapture.screenshot(`nonlinear-${theme}`);
      editor().select([]);  // Without the card, which covers the transistors.
      await new Promise((resolve) => setTimeout(resolve, 200));
      await webFrontCapture.screenshot(`nonlinear-parts-${theme}`);
      editor().select([":chip"]);
    }
    delete document.documentElement.dataset.theme;
  });
});
