// Inputs and sensors in the real window (#132): the slide switch, the DIP switches, the keypad, the photoresistor and the
// thermistor are placed and undone, and handled on the part itself. The application starts on arduino-demo with blink.hex.
jasmine.getEnv().configure({random: false});

describe("Circuit editor, inputs and sensors", () => {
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
  const part = async (id) => (await sf().circuit()).components.find((item) => item.id === id);

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board", 20000);
    const original = console.error;
    console.error = (...args) => { errors.push(args.join(" ")); original.apply(console, args); };
    const demo = await sf().circuit();
    await editor().edit({op: "remove", ids: [...demo.components.map((item) => item.id), ...demo.wires.map((wire) => wire.id)]});
  }, 40000);

  it("finds the six types in the catalog by their words, the three DIP types as variants of a search", async () => {
    const catalog = await sf().catalog();
    const {search} = window.SiliconForgePaletteSearch;
    expect(search(catalog, "dip").map((result) => result.type).filter((type) => type.startsWith("dip-switch")).sort()).toEqual(["dip-switch-2", "dip-switch-4", "dip-switch-8"]);
    expect(search(catalog, "dip").slice(0, 3).map((result) => result.type).sort()).toEqual(["dip-switch-2", "dip-switch-4", "dip-switch-8"]);  // And they come first
    expect(search(catalog, "ldr")[0].type).toBe("photoresistor");
    expect(search(catalog, "ntc")[0].type).toBe("thermistor-ntc");
    expect(search(catalog, "clavier")[0].type).toBe("keypad-4x4");
    expect(search(catalog, "inverseur")[0].type).toBe("slide-switch");
  });

  it("places and undoes each type without an error", async () => {
    const count = errors.length;
    const placements = {
      "slide-switch": {a: "f2", common: "f3", b: "f4"},
      "dip-switch-4": {a1: "f8", a2: "f9", a3: "f10", a4: "f11", b1: "e8", b2: "e9", b3: "e10", b4: "e11"},
      "keypad-4x4": {r1: "f14", r2: "f15", r3: "f16", r4: "f17", c1: "f18", c2: "f19", c3: "f20", c4: "f21"},
      photoresistor: {a: "h24", b: "h25"},
      "thermistor-ntc": {a: "h27", b: "h28"},
    };
    for (const [type, at] of Object.entries(placements)) {
      const {created: [id]} = await editor().edit({op: "add", type, at});
      await editor().settled();
      await until(() => layer(id) !== null, `${type} drawn`);
      await editor().undo();
      await editor().settled();
      await until(() => layer(id) === null, `${type} gone`);
    }
    expect(errors.slice(count)).toEqual([]);
  });

  it("is handled on the part: the slide switch flips, a DIP lever flips, a key sinks, and the states survive a move", async () => {
    const {created: [slide]} = await editor().edit({op: "add", type: "slide-switch", at: {a: "f2", common: "f3", b: "f4"}});
    await editor().settled();
    await until(() => layer(slide) !== null, "the slide switch");
    layer(slide).dispatchEvent(new MouseEvent("click", {bubbles: true}));
    await sf().waitFor((state) => state.components?.[slide]?.position === true || state.components?.[slide]?.position === 1, 5000);
    await editor().edit({op: "move", id: slide, holes: {a: "f6", common: "f7", b: "f8"}});
    await editor().settled();
    expect(sf().state.components[slide].position).toBeTruthy();  // Kept through the edit
    const {created: [dip]} = await editor().edit({op: "add", type: "dip-switch-4", at: {a1: "f12", a2: "f13", a3: "f14", a4: "f15", b1: "e12", b2: "e13", b3: "e14", b4: "e15"}});
    await editor().settled();
    await until(() => layer(dip)?.querySelector('[data-lever="3"]') !== null, "the lever");
    layer(dip).querySelector('[data-lever="3"]').dispatchEvent(new MouseEvent("click", {bubbles: true}));
    await sf().waitFor((state) => Boolean(state.components?.[dip]?.on3) && !state.components?.[dip]?.on1, 5000);
    const {created: [pad]} = await editor().edit({op: "add", type: "keypad-4x4", at: {r1: "f18", r2: "f19", r3: "f20", r4: "f21", c1: "f22", c2: "f23", c3: "f24", c4: "f25"}});
    await editor().settled();
    await until(() => layer(pad) !== null, "the keypad");
    layer(pad).focus();
    layer(pad).dispatchEvent(new KeyboardEvent("keydown", {key: "5", bubbles: true, cancelable: true}));
    await sf().waitFor((state) => Boolean(state.components?.[pad]?.key5), 5000);
    layer(pad).dispatchEvent(new KeyboardEvent("keyup", {key: "5", bubbles: true, cancelable: true}));
    await sf().waitFor((state) => !state.components?.[pad]?.key5, 5000);
    expect((await part(pad)).type).toBe("keypad-4x4");
  });

  it("sets the light and the temperature on the part, which the model turns into a resistance", async () => {
    const {created: [ldr]} = await editor().edit({op: "add", type: "photoresistor", at: {a: "h24", b: "h25"}});
    const {created: [ntc]} = await editor().edit({op: "add", type: "thermistor-ntc", at: {a: "h27", b: "h28"}});
    await editor().settled();
    await until(() => layer(ldr) !== null && layer(ntc) !== null, "the sensors");
    layer(ldr).focus();
    layer(ldr).dispatchEvent(new KeyboardEvent("keydown", {key: "ArrowRight", shiftKey: true, bubbles: true, cancelable: true}));
    await sf().waitFor((state) => state.components?.[ldr]?.light > 0.7, 5000);
    expect(sf().state.components[ldr].resistance).toBeLessThan(31622);
    expect(layer(ldr).getAttribute("role")).toBe("slider");
    layer(ntc).focus();
    layer(ntc).dispatchEvent(new KeyboardEvent("keydown", {key: "ArrowRight", shiftKey: true, bubbles: true, cancelable: true}));
    await sf().waitFor((state) => state.components?.[ntc]?.temperature > 29, 5000);
    expect(sf().state.components[ntc].resistance).toBeLessThan(10000);
  });
});
