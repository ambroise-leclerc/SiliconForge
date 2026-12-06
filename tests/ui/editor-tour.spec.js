// The circuit editor, captured from the real window (#135): the animation of the README (the palette, the pose, the wiring,
// the LED that blinks, in less than fifteen seconds) and one picture for each section of the guide of
// docs/CIRCUIT-EDITOR.md. Each picture is backed by an assertion. The application starts on arduino-demo with blink.hex.
// Images: build/tests/webfront-jasmine/UI-EditorTour/captures/.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 90000;

describe("Tour of the circuit editor", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const settle = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
  const until = async (predicate, what, timeoutMs = 20000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await settle(25);
    }
  };
  const circuit = () => sf().circuit();
  const rowY = {j: 78, i: 96, h: 114, g: 132, f: 150, "T-": 22};
  const at = (spec) => {
    const [, row, column] = /^(T-|[f-j])(\d+)$/.exec(spec);
    const point = new DOMPoint(36 + (Number(column) - 1) * 18, rowY[row]).matrixTransform(board().querySelector(".bb-world").getScreenCTM());
    return {clientX: point.x, clientY: point.y};
  };
  const pointer = (name, where) => board().dispatchEvent(new PointerEvent(name, {bubbles: true, cancelable: true, button: 0, pointerId: 61, ...where}));
  const key = (name, more = {}, target = document.body) => target.dispatchEvent(new KeyboardEvent("keydown", {key: name, bubbles: true, cancelable: true, ...more}));
  /** The pointer travels from where it was to `spec`, for the eye. */
  let hand = "g15";
  const travel = async (spec) => {
    const from = at(hand), to = at(spec);
    for (let step = 1; step <= 6; ++step) {
      pointer("pointermove", {clientX: from.clientX + (to.clientX - from.clientX) * step / 6, clientY: from.clientY + (to.clientY - from.clientY) * step / 6});
      await settle(50);
    }
    hand = spec;
  };
  const click = async (spec) => { await travel(spec); pointer("pointerdown", at(spec)); pointer("pointerup", at(spec)); await settle(250); };
  const empty = async (name) => {
    await editor().files.create({name, mcu: "atmega328p", columns: 30});
    await until(async () => (await circuit())?.name === name && (await circuit()).components.length === 0, "a bare board");
    await editor().settled();
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    document.documentElement.dataset.theme = "dark";
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board");
  }, 40000);

  it("animates the journey in less than fifteen seconds: palette, pose, wiring, a LED that blinks", async () => {
    await empty("Night light");
    await until(() => editor().files.starters.length > 0, "the starters");
    await webFrontCapture.screenshot("guide-new");
    document.getElementById("breadboard").scrollIntoView({block: "start"});
    const started = performance.now();
    await webFrontCapture.startRecording("editor", 8);
    await settle(500);
    key("a");
    await until(() => editor().palette.isOpen, "the palette");
    const field = document.querySelector("#breadboard .pal-search");
    for (const text of ["l", "le", "led"]) { field.value = text; field.dispatchEvent(new Event("input", {bubbles: true})); await settle(200); }
    await settle(500);
    key("Enter", {}, field);
    await until(() => editor().armed, "the LED armed");
    await click("g24");
    await until(async () => (await circuit()).components.length === 1, "the LED");
    const led = (await circuit()).components[0];
    const anode = Number(led.at.anode.slice(1)), cathode = Number(led.at.cathode.slice(1));
    key("2", {code: "Digit2"});
    await until(() => editor().armed, "the resistor armed");
    await travel(`i${anode - 4}`);
    pointer("pointerdown", at(`i${anode - 4}`));
    await travel(`i${anode}`);
    pointer("pointerup", at(`i${anode}`));
    await until(async () => (await circuit()).components.length === 2, "the resistor");
    await editor().settled();
    key("w");
    const d13 = Array.from({length: 30}, (_, index) => index + 1).find((column) => editor().net(`j${column}`)?.label === "D13");
    await click(`j${d13}`);
    await click(`j${anode - 4}`);
    await click(`j${cathode}`);
    await click(`T-${[cathode, cathode - 1].find((column) => editor().net(`T-${column}`))}`);
    await until(async () => (await circuit()).wires.length === 2, "the two wires");
    key("Escape");
    editor().select([]);
    await sf().run();
    await sf().waitFor((state) => (state.components?.[led.id]?.brightness ?? 0) > 0.2, 5000);
    await sf().waitFor((state) => (state.components?.[led.id]?.brightness ?? 1) < 0.05, 5000);
    await sf().waitFor((state) => (state.components?.[led.id]?.brightness ?? 0) > 0.2, 5000);
    await settle(400);
    const frames = await webFrontCapture.stopRecording();
    const seconds = (performance.now() - started) / 1000;
    expect(frames).toBeGreaterThan(10);
    expect(frames / 8).withContext(`${frames} images at 8 a second`).toBeLessThan(15);
    expect(seconds).withContext(`${seconds.toFixed(1)} s`).toBeLessThan(40);  // A loaded machine records fewer images
    await webFrontCapture.screenshot("guide-wiring");
  }, 80000);

  it("pictures the palette, the inspector and the card that saves", async () => {
    key("a");
    await until(() => editor().palette.isOpen, "the palette");
    await settle(600);
    await webFrontCapture.screenshot("guide-place");
    editor().palette.close();
    const resistor = (await circuit()).components.find((part) => part.type === "resistor");
    editor().select([resistor.id]);
    await until(() => editor().inspector.visible, "the inspector");
    await settle(500);
    expect(document.querySelector("#breadboard .ins-thumb svg").getAttribute("viewBox")).withContext("the thumbnail is framed").not.toBeNull();
    await webFrontCapture.screenshot("guide-inspector");
    editor().select([]);
    document.activeElement?.blur();
    key("s", {ctrlKey: true});
    await until(() => editor().files.card, "the card that names the file");
    await settle(400);
    await webFrontCapture.screenshot("guide-save");
    key("Escape", {}, editor().files.card.querySelector("input"));
  });

  it("pictures a board of its own, an issue and the list of the shortcuts", async () => {
    await sf().selectCircuit("atmega2560-demo");
    await until(() => document.querySelector("#breadboard .mega-chip-name"), "the Mega board", 30000);
    await settle(800);
    await webFrontCapture.screenshot("guide-supports");
    await empty("Issue");
    await editor().edit({op: "batch", operations: [{op: "add", type: "led", id: "led-1", at: {anode: "f24", cathode: "f25"}},
      {op: "addWire", from: "j24", to: "T+23"}, {op: "addWire", from: "j25", to: "T-25"}]});
    await until(() => editor().diagnostics.diagnostics.some((item) => item.rule === "led-without-resistor"), "the issue");
    editor().diagnostics.open(editor().diagnostics.diagnostics.findIndex((item) => item.rule === "led-without-resistor"));
    await until(() => editor().diagnostics.bubble, "its bubble");
    await settle(600);
    await webFrontCapture.screenshot("guide-diagnostics");
    document.activeElement?.blur();
    key("?");
    await until(() => editor().shortcuts.isOpen, "the shortcuts");
    await settle(500);
    await webFrontCapture.screenshot("guide-shortcuts");
    editor().shortcuts.close();
  });
});
