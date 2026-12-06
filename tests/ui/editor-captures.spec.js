// The pictures of the stories of the circuit editor, in both themes (#154): the dock (#124), the inspector (#122), several
// parts selected and a part turned (#120), a new circuit and the card that saves (#126), the wiring (#121), an issue and
// the shortcuts. Each picture is taken in the dark theme, then in the light one, from the same state, and is backed by an
// assertion. tools/editor-captures.sh runs this spec and copies the images to docs/images/editor/.
// Images: build/tests/webfront-jasmine/UI-EditorCaptures/captures/. The application starts on arduino-demo with blink.hex.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 60000;

describe("Pictures of the circuit editor in both themes", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const layer = (id) => document.querySelector(`#breadboard [data-id="${CSS.escape(id)}"]`);
  const settle = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
  const until = async (predicate, what, timeoutMs = 20000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await settle(25);
    }
  };
  const rowY = {j: 78, i: 96, h: 114, g: 132, f: 150, e: 186, d: 204, c: 222, b: 240, a: 258, "T-": 22, "T+": 40, "B+": 296, "B-": 314};
  const at = (spec) => {
    const [, row, column] = /^([TB][+-]|[a-j])(\d+)$/.exec(spec);
    const point = new DOMPoint(36 + (Number(column) - 1) * 18, rowY[row]).matrixTransform(board().getScreenCTM());
    return {clientX: point.x, clientY: point.y};
  };
  const pointer = (name, where) => board().dispatchEvent(new PointerEvent(name, {bubbles: true, cancelable: true, button: 0, pointerId: 71, ...where}));
  const key = (name, more = {}, target = document.body) => target.dispatchEvent(new KeyboardEvent("keydown", {key: name, bubbles: true, cancelable: true, ...more}));
  const frame = () => new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  const circuit = () => sf().circuit();
  /** The same state in both themes: `name-dark.png` then `name-light.png`. */
  const shoot = async (name) => {
    for (const theme of ["dark", "light"]) {
      document.documentElement.dataset.theme = theme;
      await settle(500);
      await webFrontCapture.screenshot(`${name}-${theme}`);
    }
    document.documentElement.dataset.theme = "dark";
  };
  const empty = async (name) => {
    await editor().files.create({name, mcu: "atmega328p", columns: 30});
    await until(async () => (await circuit())?.name === name && (await circuit()).components.length === 0, "a bare board");
    await editor().settled();
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    document.documentElement.dataset.theme = "dark";
    await until(() => layer("pot-a0") !== null && layer("r-d13") !== null, "the demonstration board", 30000);
    document.getElementById("breadboard").scrollIntoView({block: "start"});
    await sf().pause();
    await sf().waitFor((state) => !state.running, 5000);
  }, 60000);

  it("pictures the dock with a part armed above the holes it will take", async () => {
    await until(() => editor().dock.tiles.length >= 5, "the tiles");
    const tile = document.querySelector('#breadboard .ce-dock-tile[data-type="led"]');
    const box = tile.getBoundingClientRect();
    const where = {clientX: box.x + box.width / 2, clientY: box.y + box.height / 2, pointerId: 71, bubbles: true, cancelable: true, button: 0};
    tile.dispatchEvent(new PointerEvent("pointerdown", where));
    tile.dispatchEvent(new PointerEvent("pointerup", where));
    await until(() => editor().armed, "the LED armed");
    pointer("pointermove", at("g27"));
    await frame();
    await settle(300);
    expect(document.querySelectorAll("#breadboard .ce-dock-tile").length).toBeGreaterThanOrEqual(5);
    await shoot("dock");
    key("Escape");
    expect(editor().armed).toBe(false);
  });

  it("pictures the inspector of a resistor and of an LED", async () => {
    editor().select(["r-d13"]);
    await until(() => editor().inspector.visible, "the inspector");
    await settle(500);
    expect(document.querySelector("#breadboard .ins-thumb svg")).not.toBeNull();
    await shoot("inspector");
  });

  it("pictures several parts selected, then a part turned a quarter", async () => {
    editor().select(["r-d13", "led-d13", "wire-5"]);
    await until(() => editor().selection.length === 3, "three parts selected");
    await settle(400);
    await shoot("multi-select");
    editor().select(["pot-a0"]);
    const before = JSON.stringify((await circuit()).components.find((part) => part.id === "pot-a0").at);
    editor().rotate();
    await until(async () => (await circuit()).components.find((part) => part.id === "pot-a0").rotation === 90, "the turned part");
    await editor().settled();
    await until(() => layer("pot-a0")?.getAttribute("aria-label").includes("e2"), "the turned part drawn");
    expect(JSON.stringify((await circuit()).components.find((part) => part.id === "pot-a0").at)).not.toBe(before);
    await settle(400);
    await shoot("rotate");
    editor().undo();
    await editor().settled();
    editor().select([]);
  });

  it("pictures a new circuit with its starters and the card that saves", async () => {
    await empty("Night light");
    await until(() => editor().files.starters.length > 0, "the starters");
    await settle(500);
    await shoot("new");
    document.activeElement?.blur();
    key("s", {ctrlKey: true});
    await until(() => editor().files.card, "the card that names the file");
    await settle(400);
    expect(editor().files.card.querySelector("input")).not.toBeNull();
    await shoot("save");
    key("Escape", {}, editor().files.card.querySelector("input"));
    await until(() => !editor().files.card, "the card closed");
  });

  it("pictures a wire drawn, selected, the net under the pointer and a wire too long", async () => {
    await editor().edit({op: "batch", operations: [
      {op: "add", type: "led", id: "led-1", at: {anode: "f24", cathode: "f25"}, properties: {color: "red"}},
      {op: "add", type: "resistor", id: "resistor-1", at: {a: "h25", b: "h28"}, properties: {resistance: 220}}]});
    await until(() => layer("led-1") !== null && layer("resistor-1") !== null, "the LED and its resistor");
    const tag = () => document.querySelector("#breadboard .ce-wiring .ce-net-label text")?.textContent ?? "";
    const click = (spec) => { pointer("pointerdown", at(spec)); pointer("pointerup", at(spec)); };
    const d13 = Array.from({length: 30}, (_, index) => index + 1).find((column) => editor().net(`j${column}`)?.label === "D13");
    expect(d13).toBeDefined();
    editor().setTool("wire");
    click(`j${d13}`);
    pointer("pointermove", at("j24"));
    await frame();
    await settle(300);
    expect(document.querySelector("#breadboard .ce-preview path")).not.toBeNull();
    await shoot("wire-drawing");
    click("j24");
    await until(async () => (await circuit()).wires.length === 1, "the first wire");
    click("j28");
    click("T-28");
    await until(async () => (await circuit()).wires.length === 2, "the second wire");
    editor().setTool("select");
    key("Escape");
    const wire = (await circuit()).wires[0].id;
    await until(() => layer(wire) !== null, "the wire drawn");
    await until(() => editor().select([wire]).length === 1, `the wire ${wire} selected`);
    await settle(400);
    await shoot("wire-selected");
    editor().select([]);
    pointer("pointermove", at(`i${d13}`));
    await frame();
    await settle(400);
    expect(tag()).toBe("D13");
    await shoot("net-hover");
    editor().setTool("wire");
    click("a1");
    pointer("pointermove", at("a27"));
    await frame();
    await settle(300);
    expect(tag()).toBe("Too long: 26 of 24 holes");
    await shoot("wire-too-long");
    key("Escape");
    key("Escape");
    expect(editor().tool).toBe("select");
  });

  it("pictures an issue with its fix and the list of the shortcuts", async () => {
    await empty("Issue");
    await editor().edit({op: "batch", operations: [{op: "add", type: "led", id: "led-1", at: {anode: "f24", cathode: "f25"}},
      {op: "addWire", from: "j24", to: "T+23"}, {op: "addWire", from: "j25", to: "T-25"}]});
    await until(() => editor().diagnostics.diagnostics.some((item) => item.rule === "led-without-resistor"), "the issue");
    editor().diagnostics.open(editor().diagnostics.diagnostics.findIndex((item) => item.rule === "led-without-resistor"));
    await until(() => editor().diagnostics.bubble, "its bubble");
    await settle(600);
    await shoot("diagnostics");
    document.activeElement?.blur();
    key("?");
    await until(() => editor().shortcuts.isOpen, "the shortcuts");
    await settle(500);
    await shoot("shortcuts");
    editor().shortcuts.close();
  });
});
