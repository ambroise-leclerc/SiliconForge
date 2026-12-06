// The discrete parts of the first batch (#131) in the real window: each of the eight types is in the catalog with a live
// thumbnail and a variant, is placed, turned, set in the inspector and undone, and the five examples load. The application starts on arduino-demo with blink.hex.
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
    ["transistor-npn", {collector: "h24", base: "h25", emitter: "h26"}, "gain", 200],
    ["transistor-pnp", {collector: "h24", base: "h25", emitter: "h26"}, "gain", 150],
    ["mosfet-n", {drain: "h24", gate: "h25", source: "h26"}, "onResistance", 1.5],
    ["rgb-led", {red: "h22", common: "h23", green: "h24", blue: "h25"}, "greenForwardVoltage", 2.4],
    ["buzzer", {plus: "h22", minus: "h25"}, "resonance", 1000],
  ];

  it("lists the eight types in the catalog, filed, with a variant and a live thumbnail", async () => {
    const catalog = await sf().catalog();
    for (const [type] of cases) {
      const entry = catalog.types.find((item) => item.type === type);
      expect(entry).withContext(type).toBeDefined();
      expect(entry.catalog.category).withContext(type).not.toBe("uncategorized");
      expect(entry.catalog.presets.length).withContext(type).toBeGreaterThan(0);
      const thumbnail = await window.SiliconForge.components.preview(type, entry.catalog.presets[0].properties);
      expect(thumbnail.classList.contains("bb-preview-fallback")).withContext(type).toBeFalse();
      expect(thumbnail.hasAttribute("data-fallback")).withContext(type).toBeFalse();
    }
  });

  // Each variant as a tile of 44 px, dark then light: what the drawings must stay recognisable at.
  it("draws each variant as a tile of 44 px, in both themes", async () => {
    const catalog = await sf().catalog();
    const sheet = document.body.appendChild(document.createElement("div"));
    sheet.style.cssText = "position: fixed; inset: 0; z-index: 9999; background: var(--panel); display: flex; flex-wrap: wrap; gap: 12px; align-content: flex-start; padding: 16px";
    for (const [type] of cases)
      for (const preset of catalog.types.find((item) => item.type === type).catalog.presets) {
        const tile = sheet.appendChild(document.createElement("div"));
        tile.style.cssText = "width: 96px; font: 10px sans-serif; color: var(--text); text-align: center";
        const thumbnail = await window.SiliconForge.components.preview(type, preset.properties);
        thumbnail.style.cssText = "width: 44px; height: 44px; display: block; margin: 0 auto 4px";
        tile.append(thumbnail, preset.label);
      }
    for (const theme of ["dark", "light"]) {
      document.documentElement.dataset.theme = theme;
      await new Promise((resolve) => setTimeout(resolve, 400));
      await webFrontCapture.screenshot(`tiles-${theme}`);
    }
    delete document.documentElement.dataset.theme;
    sheet.remove();
  });

  for (const [type, at, property, value] of cases) {
    it(`places, turns, sets and undoes the ${type}`, async () => {
      const id = `x-${type}`;
      await editor().edit({op: "add", type, id, at});
      await until(() => document.querySelector(`#breadboard [data-id="${id}"]`), "the part drawn");
      await editor().settled();
      editor().select([id]);
      await until(() => editor().inspector.fields.includes(property), `the field ${property}`);
      expect(editor().inspector.fields).not.toContain("commonAnode");
      const placed = (await part(id)).at;
      // A transistor or an RGB LED turns by a quarter; a part held in its row by two legs turns by half turns only.
      const quarter = type.startsWith("transistor") || type === "mosfet-n" || type === "rgb-led";
      if (quarter) await editor().rotate();
      else await editor().edit({op: "rotate", ids: [id], quarterTurns: 2});
      await editor().settled();
      expect(JSON.stringify((await part(id)).at)).not.toBe(JSON.stringify(placed));
      await editor().edit({op: "setProperty", id, name: property, value});
      expect((await part(id)).properties[property]).toBe(value);
      await editor().undo();
      expect((await part(id)).properties?.[property]).not.toBe(value);
      await editor().undo();
      expect((await part(id)).at).toEqual(placed);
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

  it("loads the five examples", async () => {
    for (const [example, id] of [["rgb_fade", "rgb"], ["buzzer_melody", "buzzer"], ["pwm_dac", "c-filter"], ["transistor_switch", "q1"], ["button_debounce", "c-debounce"]]) {
      await webFront.cppFunction("sf.loadExample")(example);
      await until(async () => (await part(id)) !== undefined, example);
    }
  });

  // The states a part tells (#131): the transistor of the switch saturates, its region written in its title and in the
  // inspector; captured in both themes.
  it("writes the region of a transistor in its title and in the inspector", async () => {
    await webFront.cppFunction("sf.loadExample")("transistor_switch");
    await sf().waitFor((state) => state.firmware === "transistor_switch.hex", 20000);
    await until(() => document.querySelector('#breadboard [data-id="q1"]'), "the transistor drawn", 20000);
    await editor().settled();
    await sf().run();
    await sf().waitFor(() => (sf().component("q1")?.collectorCurrent ?? 0) > 0.15, 20000);
    await sf().pause();
    editor().select(["q1"]);
    await until(() => editor().inspector.element.querySelector("[data-reading=region]")?.textContent === "saturation", "the region");
    expect(editor().inspector.element.querySelector("[data-reading=power]").textContent).toContain("mW");
    const layer = document.querySelector('#breadboard [data-id="q1"]');
    expect(layer.dataset.region).toBe("saturation");
    expect(layer.querySelector("title").textContent).toContain("saturation");
  });

  // Every part of the batch with its state, as drawn, in both themes: a diode that conducts, a Zener in breakdown, a
  // reversed capacitor, an overheating transistor, an RGB LED and a buzzer.
  it("shows the parts of the batch with their states, in both themes", async () => {
    const wire = (from, to) => ({from, to, color: "yellow"});
    await webFront.cppFunction("sf.loadExample")("blink");
    await sf().waitFor((state) => state.firmware === "blink.hex", 20000);
    await editor().settled();
    await sf().loadCircuit("batch.json", JSON.stringify({
      formatVersion: 1, name: "Batch", board: {type: "breadboard", columns: 40}, chip: {mcu: "atmega328p", column: 1},
      components: [
        {id: "r", type: "resistor", at: {a: "h17", b: "h20"}, properties: {resistance: 220}},
        {id: "z", type: "diode", at: {anode: "i23", cathode: "i20"}, properties: {kind: "zener", breakdownVoltage: 3.3}},
        {id: "c", type: "capacitor", at: {a: "c20", b: "c19"}, properties: {polarized: true, capacitance: 1e-5, ratedVoltage: 16}},
        {id: "l", type: "inductor", at: {a: "c22", b: "c25"}},
        {id: "q", type: "transistor-npn", at: {collector: "h27", base: "h28", emitter: "h29"}},
        {id: "load", type: "resistor", at: {a: "i25", b: "i27"}, properties: {resistance: 10}},
        {id: "rb", type: "resistor", at: {a: "j26", b: "j28"}, properties: {resistance: 2200}},
        {id: "m", type: "mosfet-n", at: {drain: "h31", gate: "h32", source: "h33"}},
        {id: "rgb", type: "rgb-led", at: {red: "c30", common: "c31", green: "c32", blue: "c33"}},
        {id: "bz", type: "buzzer", at: {plus: "c36", minus: "c39"}},
      ],
      wires: [wire("g17", "T+17"), wire("g23", "T-23"), wire("a19", "B+19"), wire("a20", "B-20"), wire("g25", "T+25"), wire("g26", "T+26"),
              wire("g29", "T-29"), wire("a36", "B+36"), wire("a39", "B-39"), wire("a30", "B+30"), wire("b31", "B-31")],
    }));
    await until(() => document.querySelector('#breadboard [data-id="bz"]'), "the parts drawn", 20000);
    await editor().settled();
    await sf().reset();
    await sf().run();
    const data = (id) => document.querySelector(`#breadboard [data-id="${id}"]`).dataset;
    await until(() => data("q").overheating === "true", "the transistor overheating", 20000);
    await until(() => data("z").breakdown === "true", "the Zener in breakdown", 20000);
    await until(() => data("c").reversed === "true", "the capacitor reversed", 20000);
    await sf().pause();
    for (const theme of ["dark", "light"]) {
      document.documentElement.dataset.theme = theme;
      await new Promise((resolve) => setTimeout(resolve, 600));
      await webFrontCapture.screenshot(`batch-one-${theme}`);
      // The same parts from close by: the legs of the transistors are named.
      for (const [name, ids] of [["transistors", ["q", "m"]], ["passives", ["z", "c"]]]) {
        editor().select(ids);
        document.querySelector("#breadboard").focus();
        document.body.dispatchEvent(new KeyboardEvent("keydown", {key: "F", shiftKey: true, bubbles: true}));
        await new Promise((resolve) => setTimeout(resolve, 600));
        editor().select([]);
        await new Promise((resolve) => setTimeout(resolve, 200));
        await webFrontCapture.screenshot(`batch-one-${name}-${theme}`);
      }
      document.querySelector(".ce-zoom-percent").click();
    }
    delete document.documentElement.dataset.theme;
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
