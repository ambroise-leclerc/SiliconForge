// Inputs and sensors in the real window (#132): the slide switch, the DIP switches, the keypad, the photoresistor and the
// thermistor and the rotary encoder are placed, handled, moved and undone, one spec per type, and handled on the part itself. The application starts on arduino-demo with blink.hex.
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
  const pointer = (element, type, x, y, init = {}) => element.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, composed: true,
    pointerId: 7, isPrimary: true, button: 0, buttons: type === "pointerup" ? 0 : 1, clientX: x, clientY: y, ...init}));
  const press = (element, key, init = {}) => element.dispatchEvent(new KeyboardEvent("keydown", {key, bubbles: true, cancelable: true, ...init}));
  const lift = (element, key) => element.dispatchEvent(new KeyboardEvent("keyup", {key, bubbles: true, cancelable: true}));
  const click = (element) => element.dispatchEvent(new MouseEvent("click", {bubbles: true}));
  const lever = (id) => click(layer(id).querySelector('[data-lever="2"]'));
  const right = (id) => { layer(id).focus(); press(layer(id), "ArrowRight", {shiftKey: true}); };
  const dip = (count) => {
    const at = (column) => Object.fromEntries(Array.from({length: count}, (_, i) => [[`a${i + 1}`, `f${column + i}`], [`b${i + 1}`, `e${column + i}`]]).flat());
    return {at: at(30), moved: at(32), state: "on2", manipulate: lever, expected: true};
  };
  const row = (names, hole, column) => Object.fromEntries(names.map((name, i) => [name, `${hole}${column + i}`]));
  const pins = ["r1", "r2", "r3", "r4", "c1", "c2", "c3", "c4"], knob = ["a", "common", "b", "sw1", "sw2"];
  // Where each type goes, where it is moved to, the state a gesture on the part sets, and what it then is.
  const cases = {
    "slide-switch": {at: row(["a", "common", "b"], "f", 30), moved: row(["a", "common", "b"], "f", 33), state: "position",
                     manipulate: (id) => { click(layer(id).querySelector(".bb-slide-body")); click(layer(id).querySelector(".bb-slide-handle")); }, expected: true},
    "dip-switch-2": dip(2), "dip-switch-4": dip(4), "dip-switch-8": dip(8),
    "rotary-encoder": {at: row(knob, "f", 30), moved: row(knob, "f", 33), state: "steps", manipulate: (id) => { layer(id).focus(); press(layer(id), "ArrowRight"); }, expected: 1},
    // A key is momentary: the state kept is the one set from outside, as an agent holds it.
    "keypad-4x4": {at: row(pins, "f", 30), moved: row(pins, "f", 31), state: "key", manipulate: async (id) => {
      layer(id).focus();
      press(layer(id), "5");
      await sf().waitFor((s) => s.components?.[id]?.key === 6, 5000);
      lift(layer(id), "5");
      await sf().waitFor((s) => s.components?.[id]?.key === 0, 5000);
      layer(id).blur();
      await sf().setComponent(id, "key", 6);
    }, expected: 6},
    photoresistor: {at: {a: "h30", b: "h31"}, moved: {a: "h33", b: "h34"}, state: "light", manipulate: right, expected: 0.75},
    "thermistor-ntc": {at: {a: "h30", b: "h31"}, moved: {a: "h33", b: "h34"}, state: "temperature", manipulate: right, expected: 30},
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
    await webFront.cppFunction("sf.circuit.create")(JSON.stringify({name: "Inputs", columns: 60}));
    await until(async () => (await sf().circuit())?.name === "Inputs", "the empty circuit");
    await editor().settled();
  }, 40000);

  it("finds the eight types in the catalog by their words, the three DIP types as variants of one entry", async () => {
    const catalog = await sf().catalog();
    const {search} = window.siliconForge.modules.PaletteSearch;
    expect(search(catalog, "dip").map((result) => result.type).filter((type) => type.startsWith("dip-switch")).sort()).toEqual(["dip-switch-2", "dip-switch-4", "dip-switch-8"]);
    expect(search(catalog, "dip").slice(0, 3).map((result) => result.type).sort()).toEqual(["dip-switch-2", "dip-switch-4", "dip-switch-8"]);  // And they come first
    expect(search(catalog, "ldr")[0].type).toBe("photoresistor");
    expect(search(catalog, "ntc")[0].type).toBe("thermistor-ntc");
    expect(search(catalog, "clavier")[0].type).toBe("keypad-4x4");
    expect(search(catalog, "inverseur")[0].type).toBe("slide-switch");
    expect(search(catalog, "encodeur")[0].type).toBe("rotary-encoder");
    const types = catalog.types.map((entry) => entry.type);
    for (const type of Object.keys(cases)) expect(types).toContain(type);
  });

  for (const [type, {at, moved, state, manipulate, expected}] of Object.entries(cases)) {
    it(`places, handles, moves and undoes a ${type}`, async () => {
      const count = errors.length;
      const {created: [id]} = await editor().edit({op: "add", type, at});
      await editor().settled();
      await until(() => layer(id) !== null, `${type} drawn`);
      await manipulate(id);
      const set = () => sf().state.components?.[id]?.[state];
      await sf().waitFor(() => set() === expected, 5000);
      // Kept through another edit and its undo, through a move and its undo.
      const kept = async (what) => {
        await editor().settled();
        await until(() => layer(id) !== null, `${type} drawn ${what}`);
        await new Promise((resolve) => setTimeout(resolve, 250));
        expect(set()).withContext(what).toBe(expected);
      };
      await editor().edit({op: "add", type: "resistor", at: {a: "b36", b: "b40"}});
      await kept("after another edit");
      await editor().undo();
      await kept("after its undo");
      await editor().edit({op: "move", id, holes: moved});
      await kept("after a move");
      expect((await part(id)).at).toEqual(moved);
      await editor().undo();
      await kept("after the undo of the move");
      expect((await part(id)).at).toEqual(at);
      await editor().undo();  // The part itself
      await editor().settled();
      await until(() => layer(id) === null, `${type} gone`);
      expect(document.querySelector(`#breadboard [data-plate="${id}"]`)).toBeNull();
      expect(errors.slice(count)).toEqual([]);
    });
  }

  it("shows the DIP types as the variants of one entry of the palette", async () => {
    const palette = () => editor().palette;
    const dialog = () => document.querySelector('#breadboard [role="dialog"].pal-panel');
    document.activeElement?.blur?.();
    press(document.body, "a");
    await until(() => palette().isOpen, "the palette");
    const field = dialog().querySelector(".pal-search");
    field.value = "dip";
    field.dispatchEvent(new Event("input", {bubbles: true}));
    await until(() => dialog().querySelectorAll('.pal-row[data-type^="dip-switch"]').length === 1, "one entry");
    await until(() => dialog().querySelectorAll('.pal-preset[data-type^="dip-switch"]').length === 3, "its three variants");
    expect([...dialog().querySelectorAll('.pal-preset[data-type^="dip-switch"]')].map((pill) => pill.textContent)).toEqual(["2 levers", "4 levers", "8 levers"]);
    press(field, "Escape");
    press(field, "Escape");
    await until(() => !palette().isOpen, "the palette closed");
  });

  it("is handled on the part: the slide switch flips, a DIP lever flips, a key sinks, and the states survive a move", async () => {
    const {created: [slide]} = await editor().edit({op: "add", type: "slide-switch", at: {a: "f2", common: "f3", b: "f4"}});
    await editor().settled();
    await until(() => layer(slide) !== null, "the slide switch");
    layer(slide).querySelector(".bb-slide-handle").dispatchEvent(new MouseEvent("click", {bubbles: true}));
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
    await sf().waitFor((state) => state.components?.[pad]?.key === 6, 5000);
    layer(pad).dispatchEvent(new KeyboardEvent("keyup", {key: "5", bubbles: true, cancelable: true}));
    await sf().waitFor((state) => state.components?.[pad]?.key === 0, 5000);
    expect((await part(pad)).type).toBe("keypad-4x4");
  });

  it("sets the light and the temperature on the part, which the model turns into a resistance", async () => {
    const {created: [ldr]} = await editor().edit({op: "add", type: "photoresistor", at: {a: "h24", b: "h25"}});
    const {created: [ntc]} = await editor().edit({op: "add", type: "thermistor-ntc", at: {a: "h27", b: "h28"}});
    await editor().settled();
    await until(() => layer(ldr) !== null && layer(ntc) !== null, "the sensors");
    layer(ldr).focus();
    layer(ldr).dispatchEvent(new KeyboardEvent("keydown", {key: "ArrowRight", shiftKey: true, bubbles: true, cancelable: true}));
    // The setting is there at once, the resistance follows it with the response time of the part: both are waited for.
    await sf().waitFor((state) => state.components?.[ldr]?.light > 0.7 && state.components[ldr].resistance < 31622, 5000);
    expect(layer(ldr).getAttribute("role")).toBe("slider");
    layer(ntc).focus();
    layer(ntc).dispatchEvent(new KeyboardEvent("keydown", {key: "ArrowRight", shiftKey: true, bubbles: true, cancelable: true}));
    await sf().waitFor((state) => state.components?.[ntc]?.temperature > 29 && state.components[ntc].resistance < 9999, 5000);
  });

  it("keeps the keys of the computer to the keypad that has the focus, away from the shortcuts of the editor", async () => {
    const pad = (await sf().circuit()).components.find((item) => item.type === "keypad-4x4").id;
    layer(pad).blur();
    press(document.body, "7");
    await new Promise((resolve) => setTimeout(resolve, 200));
    expect(sf().state.components[pad].key).toBe(0);  // Not focused: not heard
    layer(pad).focus();
    const heard = [];
    const spy = (event) => heard.push(event.key);
    document.addEventListener("keydown", spy);
    press(layer(pad), "A");
    await sf().waitFor((state) => state.components?.[pad]?.key === 4, 5000);
    lift(layer(pad), "A");
    document.removeEventListener("keydown", spy);
    expect(heard).toEqual([]);  // The document, where the shortcuts listen, heard nothing
    // The keys sink under the pointer too, on the floating plate; the part is not moved by it.
    const before = (await part(pad)).at;
    const key = document.querySelector(`#breadboard [data-plate="${pad}"] [data-key="9"]`);
    const box = key.getBoundingClientRect();
    pointer(key, "pointerdown", box.x + 4, box.y + 4);
    await sf().waitFor((state) => state.components?.[pad]?.key === 11, 5000);
    pointer(key, "pointerup", box.x + 4, box.y + 4);
    await sf().waitFor((state) => state.components?.[pad]?.key === 0, 5000);
    expect((await part(pad)).at).toEqual(before);
    await editor().settled();
    editor().select([pad]);
    await until(() => editor().inspector.element.querySelector("select[data-state=key]"), "the key in the Environment section");
    const select = editor().inspector.element.querySelector("select[data-state=key]");
    expect(select.options.length).toBe(17);  // The default layout, the part giving none
  });

  it("flips the levers a drag passes over, turns the knob and slides a sensor on the selected part", async () => {
    const {created: [levers]} = await editor().edit({op: "add", type: "dip-switch-4", at: {a1: "f40", a2: "f41", a3: "f42", a4: "f43", b1: "e40", b2: "e41", b3: "e42", b4: "e43"}});
    const {created: [encoder]} = await editor().edit({op: "add", type: "rotary-encoder", at: row(knob, "f", 46)});
    const {created: [ldr]} = await editor().edit({op: "add", type: "photoresistor", at: {a: "h55", b: "h56"}});
    await editor().settled();
    await until(() => layer(levers) && layer(encoder) && layer(ldr), "the parts");
    const centre = (element) => { const box = element.getBoundingClientRect(); return [box.x + box.width / 2, box.y + box.height / 2]; };
    const knobs = [1, 2, 3].map((i) => layer(levers).querySelector(`[data-lever="${i}"]`));
    pointer(knobs[0], "pointerdown", ...centre(knobs[0]));
    pointer(knobs[1], "pointermove", ...centre(knobs[1]));
    pointer(knobs[2], "pointermove", ...centre(knobs[2]));
    pointer(knobs[2], "pointerup", ...centre(knobs[2]));
    await sf().waitFor((state) => [1, 2, 3].every((i) => state.components?.[levers]?.[`on${i}`]) && !state.components?.[levers]?.on4, 5000);
    const control = layer(encoder).querySelector(".bb-encoder-control");
    control.dispatchEvent(new WheelEvent("wheel", {deltaY: -100, bubbles: true, cancelable: true}));
    await sf().waitFor((state) => state.components?.[encoder]?.steps === 1, 5000);
    const [x, y] = centre(control);
    pointer(control, "pointerdown", x, y - 12);
    pointer(control, "pointermove", x + 12, y);  // A quarter of a turn: five of the twenty detents
    pointer(control, "pointerup", x + 12, y);
    await sf().waitFor((state) => state.components?.[encoder]?.steps >= 5, 5000);
    pointer(control, "pointerdown", x, y);
    pointer(control, "pointerup", x, y);  // A click without a turn presses it
    await sf().waitFor((state) => Boolean(state.components?.[encoder]?.pressed), 5000);
    await sf().waitFor((state) => !state.components?.[encoder]?.pressed, 5000);
    editor().select([ldr]);
    const slider = layer(ldr).querySelector(".bb-env-slider");
    await until(() => getComputedStyle(slider).display !== "none", "the slider of the selected part");
    const track = slider.querySelector(".bb-env-track").getBoundingClientRect();
    pointer(slider, "pointerdown", track.right + 2, track.y);
    pointer(slider, "pointerup", track.right + 2, track.y);
    await sf().waitFor((state) => state.components?.[ldr]?.light === 1, 5000);
    expect((await part(ldr)).at).toEqual({a: "h55", b: "h56"});
    editor().select([]);
    expect(getComputedStyle(slider).display).toBe("none");
  });

  // Captured in both themes, then one frame after each gesture, for an animation.
  it("shows the inputs, in both themes, and their gestures frame by frame", async () => {
    // The chip at the left end, the parts clear of it and wired enough to stay quiet.
    await sf().loadCircuit("shown.json", JSON.stringify({formatVersion: 1, name: "Inputs shown", board: {type: "breadboard", columns: 48},
      chip: {mcu: "atmega328p", column: 1}, components: [], wires: []}));
    await until(async () => (await sf().circuit())?.name === "Inputs shown", "the empty circuit");
    const add = async (type, at, id) => editor().edit({op: "add", type, at, id});
    await add("slide-switch", row(["a", "common", "b"], "h", 18), "sw");
    await add("dip-switch-4", {a1: "f22", a2: "f23", a3: "f24", a4: "f25", b1: "e22", b2: "e23", b3: "e24", b4: "e25"}, "dip");
    await add("rotary-encoder", row(knob, "c", 28), "knob");
    await add("keypad-4x4", row(pins, "h", 31), "pad");
    await add("photoresistor", {a: "c36", b: "c37"}, "ldr");
    await add("thermistor-ntc", {a: "c42", b: "c43"}, "ntc");
    await editor().settled();
    await until(() => ["sw", "dip", "knob", "pad", "ldr", "ntc"].every((id) => layer(id)), "the parts drawn", 20000);
    const rest = () => new Promise((resolve) => setTimeout(resolve, 500));
    for (const theme of ["dark", "light"]) {
      document.documentElement.dataset.theme = theme;
      await rest();
      await webFrontCapture.screenshot(`inputs-${theme}`);
    }
    let frame = 0;
    const shot = async () => { await rest(); await webFrontCapture.screenshot(`inputs-gesture-${String(frame++).padStart(2, "0")}`); };
    editor().select([]);
    await shot();
    click(layer("sw").querySelector(".bb-slide-handle"));
    await shot();
    for (const i of [1, 2, 3]) { click(layer("dip").querySelector(`[data-lever="${i}"]`)); await shot(); }
    for (let i = 0; i < 3; ++i) { layer("knob").focus(); press(layer("knob"), "ArrowRight"); await shot(); }
    layer("pad").focus();
    for (const key of ["1", "5", "9"]) { press(layer("pad"), key); await shot(); lift(layer("pad"), key); }
    for (const id of ["ldr", "ntc"]) {
      editor().select([id]);
      await shot();
      for (let i = 0; i < 2; ++i) { layer(id).focus(); press(layer(id), "ArrowRight", {shiftKey: true}); await shot(); }
    }
    delete document.documentElement.dataset.theme;
  }, 90000);

  // Loaded from the page, then worked by the gestures of the parts, the firmware answering.
  it("loads the three examples, which work from their parts", async () => {
    const load = async (example, id) => {
      await webFront.cppFunction("sf.loadExample")(example);
      await sf().waitFor((state) => state.firmware === `${example}.hex`, 20000);
      await until(() => layer(id) !== null, example);
      await editor().settled();
      await sf().run();
    };
    const lit = (on) => sf().waitFor((state) => ((state.components?.led?.brightness ?? 0) > 0.05) === on, 20000);
    await load("encoder", "encoder");
    await sf().waitForSerial("value 0", 20000);
    layer("encoder").focus();
    press(layer("encoder"), "ArrowRight");
    await sf().waitForSerial("value 1", 20000);
    await load("keypad", "pad");
    layer("pad").focus();
    for (const [index, key] of ["1", "2", "3", "4"].entries()) {
      await new Promise((resolve) => setTimeout(resolve, 150));
      press(layer("pad"), key);
      await sf().waitFor((state) => state.components?.pad?.key === [1, 2, 3, 5][index], 5000);
      await new Promise((resolve) => setTimeout(resolve, 150));
      lift(layer("pad"), key);
    }
    await sf().waitForSerial("open", 20000);
    await lit(true);
    await load("night_light", "ldr");
    await lit(false);
    layer("ldr").focus();
    for (let i = 0; i < 10; ++i) press(layer("ldr"), "ArrowLeft", {shiftKey: true});
    await lit(true);
    await sf().pause();
  }, 90000);
});
