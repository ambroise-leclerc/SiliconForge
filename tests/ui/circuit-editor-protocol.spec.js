// The parts that speak a protocol in the real window (#133): the 74HC595, the servo, the relay module, the WS2812 strip, the
// DS18B20 and the LM75 are found in the catalog, placed and undone one after the other, and the two sensors take their
// temperature from the keys of the part. The application starts on arduino-demo with blink.hex.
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
    const {search} = window.SiliconForgePaletteSearch;
    const expected = {"74hc595": "shift-register-74hc595", servo: "servo", relais: "relay-module", neopixel: "ws2812-strip", "1-wire": "ds18b20", lm75: "lm75"};
    for (const [words, type] of Object.entries(expected))
      expect(search(catalog, words).map((result) => result.type)).toContain(type);
  });

  for (const type of Object.keys(placements)) {
    it(`places and undoes ${type} with a drawing and no error`, async () => {
      const count = errors.length;
      const {created: [id]} = await editor().edit({op: "add", type, at: placements[type]});
      await editor().settled();
      await until(() => layer(id) !== null, `${type} drawn`);
      expect(layer(id).getBoundingClientRect().width).toBeGreaterThan(0);
      await editor().undo();
      await editor().settled();
      await until(() => layer(id) === null, `${type} gone`);
      expect(errors.slice(count)).toEqual([]);
    }, 40000);
  }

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

  it("reports no error on the console", () => {
    expect(errors).toEqual([]);
  });
});
