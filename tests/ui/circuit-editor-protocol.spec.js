// The parts that speak a protocol in the real window (#133): the 74HC595, the servo, the relay module, the WS2812 strip, the
// DS18B20 and the LM75 are found in the catalog, placed, set, moved and undone one after the other, drawn with their
// states, and the four examples are loaded and run. The application starts on arduino-demo with blink.hex.
jasmine.getEnv().configure({random: false});

describe("Circuit editor, parts with a protocol", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const layer = (id) => document.querySelector(`#breadboard [data-id="${CSS.escape(id)}"]`);
  const until = async (predicate, what, timeoutMs = 15000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 25));
    }
  };
  const errors = [];
  const row = (names, hole, first) => Object.fromEntries(names.map((name, i) => [name, `${hole}${first + i}`]));
  // Where each type goes on the free columns of the board, from its footprint
  const placements = {
    "shift-register-74hc595": {...row(["qb", "qc", "qd", "qe", "qf", "qg", "qh", "gnd"], "f", 22), ...row(["vcc", "qa", "ser", "oe", "rclk", "srclk", "srclr", "qhs"], "e", 22)},
    servo: row(["gnd", "vcc", "signal"], "f", 22),
    "relay-module": {...row(["gnd", "vcc", "in"], "f", 22), ...row(["com", "no", "nc"], "f", 26)},
    "ws2812-strip": row(["gnd", "vcc", "din", "dout"], "f", 22),
    ds18b20: row(["gnd", "dq", "vdd"], "f", 22),
    lm75: row(["vcc", "gnd", "sda", "scl", "a0", "a1", "a2"], "f", 22),
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board", 20000);
    const original = console.error;
    console.error = (...args) => { errors.push(args.join(" ")); original.apply(console, args); };
    const demo = await sf().circuit();
    await editor().edit({op: "remove", ids: [...demo.components.map((item) => item.id), ...demo.wires.map((wire) => wire.id)]});
  }, 40000);

  it("finds the six types in the catalog by their words", async () => {
    const catalog = await sf().catalog();
    const {search} = window.siliconForge.modules.PaletteSearch;
    const expected = {"74hc595": "shift-register-74hc595", servo: "servo", relais: "relay-module", neopixel: "ws2812-strip", "1-wire": "ds18b20", lm75: "lm75"};
    for (const [words, type] of Object.entries(expected))
      expect(search(catalog, words).map((result) => result.type)).toContain(type);
  });

  const part = async (id) => (await sf().circuit()).components.find((item) => item.id === id);
  // Where each type is moved to, and what is set on it: a state of the environment, or a property of the part.
  const moved = {
    "shift-register-74hc595": {...row(["qb", "qc", "qd", "qe", "qf", "qg", "qh", "gnd"], "f", 12), ...row(["vcc", "qa", "ser", "oe", "rclk", "srclk", "srclr", "qhs"], "e", 12)},
    servo: row(["gnd", "vcc", "signal"], "f", 12),
    "relay-module": {...row(["gnd", "vcc", "in"], "f", 12), ...row(["com", "no", "nc"], "f", 16)},
    "ws2812-strip": row(["gnd", "vcc", "din", "dout"], "f", 12),
    ds18b20: row(["gnd", "dq", "vdd"], "f", 12),
    lm75: row(["vcc", "gnd", "sda", "scl", "a0", "a1", "a2"], "f", 12),
  };
  const settings = {servo: {speed: 0.3}, "relay-module": {activeLow: false}, "ws2812-strip": {count: 16}, ds18b20: {busCapacitance: 200}, lm75: {busCapacitance: 200}};

  for (const type of Object.keys(placements)) {
    it(`places, sets, moves and undoes a ${type}`, async () => {
      const count = errors.length;
      const {created: [id]} = await editor().edit({op: "add", type, at: placements[type]});
      const drawn = async (what) => {
        await editor().settled();
        await until(() => layer(id) !== null, `${type} drawn ${what}`);
      };
      await drawn("");
      expect(layer(id).getBoundingClientRect().width).toBeGreaterThan(0);
      if (settings[type]) {  // The 74HC595 has no property to set
        await editor().edit({op: "setProperty", id, name: Object.keys(settings[type])[0], value: Object.values(settings[type])[0]});
        await drawn("set");
        expect((await part(id)).properties).toEqual(jasmine.objectContaining(settings[type]));
        await editor().undo();
        await drawn("after the undo of the setting");
        expect((await part(id)).properties ?? {}).not.toEqual(jasmine.objectContaining(settings[type]));
      }
      await editor().edit({op: "move", id, holes: moved[type]});
      await drawn("moved");
      expect((await part(id)).at).toEqual(moved[type]);
      await editor().undo();
      await drawn("after the undo of the move");
      expect((await part(id)).at).toEqual(placements[type]);
      await editor().undo();
      await editor().settled();
      await until(() => layer(id) === null, `${type} gone`);
      expect(document.querySelector(`#breadboard [data-plate="${id}"]`)).toBeNull();
      expect(errors.slice(count)).toEqual([]);
    }, 60000);
  }

  it("draws the pin names of the 74HC595, the LEDs of a strip with their halos and the slider of a sensor", async () => {
    const {created: [chip]} = await editor().edit({op: "add", type: "shift-register-74hc595", at: placements["shift-register-74hc595"]});
    const {created: [strip]} = await editor().edit({op: "add", type: "ws2812-strip", at: row(["gnd", "vcc", "din", "dout"], "h", 3), properties: {count: 12}});
    const {created: [sensor]} = await editor().edit({op: "add", type: "ds18b20", at: row(["gnd", "dq", "vdd"], "h", 12)});
    await editor().settled();
    await until(() => layer(chip) && layer(sensor) && document.querySelector(`#breadboard [data-plate="${strip}"]`), "the parts");
    expect([...layer(chip).querySelectorAll(".bb-595-pin")].map((text) => text.textContent)).toContain("SRCLK");
    expect(layer(chip).querySelectorAll(".bb-595-pin").length).toBe(16);
    expect(layer(chip).querySelectorAll(".bb-595-lamp").length).toBe(8);
    const plate = document.querySelector(`#breadboard [data-plate="${strip}"]`);
    expect(plate.querySelectorAll("[data-led]").length).toBe(12);
    expect(plate.querySelectorAll(".bb-ws2812-halo").length).toBe(12);
    editor().select([sensor]);
    const slider = layer(sensor).querySelector(".bb-env-slider");
    await until(() => getComputedStyle(slider).display !== "none", "the slider of the selected sensor");
    const track = slider.querySelector(".bb-env-track").getBoundingClientRect();
    const pointer = (type) => slider.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, pointerId: 7, isPrimary: true, button: 0,
      clientX: track.right + 4, clientY: track.y}));
    pointer("pointerdown");
    pointer("pointerup");
    await sf().waitFor((state) => state.components?.[sensor]?.temperature === 125, 5000);
    await until(() => editor().inspector.element.querySelector('.ins-environment [data-state="temperature"]'), "the Environment section");
    editor().select([]);
    for (let i = 0; i < 3; ++i) await editor().undo();
    await editor().settled();
  }, 60000);

  for (const type of ["ds18b20", "lm75"]) {
    it(`sets the temperature of the ${type} with the keys of the part`, async () => {
      const {created: [id]} = await editor().edit({op: "add", type, at: placements[type]});
      await editor().settled();
      await until(() => layer(id) !== null, `${type} drawn`);
      layer(id).focus();
      layer(id).dispatchEvent(new KeyboardEvent("keydown", {key: "ArrowUp", shiftKey: true, bubbles: true, cancelable: true}));
      await sf().waitFor((state) => state.components?.[id]?.temperature === 30, 5000);
      expect(layer(id).getAttribute("aria-valuenow")).toBe("30");
      await editor().undo();
      await editor().settled();
    }, 40000);
  }

  it("shows the parts in both themes", async () => {
    await sf().loadCircuit("shown.json", JSON.stringify({formatVersion: 1, name: "Protocol parts", board: {type: "breadboard", columns: 48},
      chip: {mcu: "atmega328p", column: 1}, components: [], wires: []}));
    await until(async () => (await sf().circuit())?.name === "Protocol parts", "the empty circuit");
    const add = async (type, at, id, properties) => editor().edit({op: "add", type, at, id, properties});
    await add("shift-register-74hc595", {...row(["qb", "qc", "qd", "qe", "qf", "qg", "qh", "gnd"], "f", 19), ...row(["vcc", "qa", "ser", "oe", "rclk", "srclk", "srclr", "qhs"], "e", 19)}, "u1");
    await add("relay-module", {...row(["gnd", "vcc", "in"], "c", 30), ...row(["com", "no", "nc"], "c", 34)}, "relay");
    await add("ds18b20", row(["gnd", "dq", "vdd"], "c", 42), "wire1");
    await add("lm75", row(["vcc", "gnd", "sda", "scl", "a0", "a1", "a2"], "h", 40), "i2c");
    await add("servo", row(["gnd", "vcc", "signal"], "j", 30), "servo");
    await add("ws2812-strip", row(["gnd", "vcc", "din", "dout"], "j", 20), "strip");
    await editor().settled();
    await until(() => ["u1", "relay", "wire1", "i2c"].every((id) => layer(id)), "the parts drawn", 20000);
    editor().select([]);
    for (const theme of ["dark", "light"]) {
      document.documentElement.dataset.theme = theme;
      await new Promise((resolve) => setTimeout(resolve, 500));
      await webFrontCapture.screenshot(`protocol-${theme}`);
    }
    delete document.documentElement.dataset.theme;
  }, 60000);

  it("loads the four examples, which run", async () => {
    const load = async (example, id) => {
      await webFront.cppFunction("sf.loadExample")(example);
      await sf().waitFor((state) => state.firmware === `${example}.hex`, 20000);
      await until(() => layer(id) !== null, example);
      await editor().settled();
      await sf().run();
    };
    const state = (id) => sf().state.components?.[id] ?? {};
    await load("shift_register_chase", "u1");
    await sf().waitFor(() => state("u1").latches > 2 && state("u1").outputs > 0, 20000);
    expect(layer("u1").querySelector('.bb-595-lamp[fill="#ffd84a"]')).not.toBeNull();
    await load("servo_sweep", "servo");
    await sf().setComponent("pot-a0", "position", 1);
    await sf().waitFor(() => Math.abs(state("servo").angle - 135) < 1, 30000);
    const plate = (id) => document.querySelector(`#breadboard [data-plate="${id}"]`);
    await until(() => Math.abs(Number(plate("servo").querySelector(".bb-servo-module").dataset.angle) - 135) < 2, "the horn");
    await load("ws2812_rainbow", "strip");
    await sf().waitFor(() => state("strip").frames > 2, 20000);
    expect(state("strip").errors).toBe(0);
    await until(() => [...plate("strip").querySelectorAll(".bb-ws2812-halo")].some((halo) => Number(halo.getAttribute("opacity")) > 0), "the halos");
    await load("thermostat", "sensor");
    await sf().waitForSerial("T=25.0000", 30000);
    await sf().setComponent("sensor", "temperature", 18);
    await sf().waitFor(() => Boolean(state("relay").energized), 30000);
    await until(() => layer("relay").dataset.contact === "no", "the contact drawn on NO");
  }, 120000);

  it("reports no error on the console", () => {
    expect(errors).toEqual([]);
  });
});
