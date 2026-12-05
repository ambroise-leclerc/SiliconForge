// The journey of the recipe (#135, ADR 0013), by gestures only (pointer and keyboard events, never circuitEditor.edit to build
// the circuit): a new circuit on the ATmega328P shows the starters; A, "led", Enter, a click places a LED; the key of the
// resistor and a stretch place it; W draws two wires; the inspector sets 470; the circuit has no issue; undo goes back to
// the bare board and redo restores the same circuit. Then the automatic checks of
// accessibility (a name on every control, no positive tabindex, the contrast of the tokens of the charter, the list of the
// shortcuts). Not covered here: the firmware that blinks, the save and the ATmega2560 (see the PR).
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 90000;  // A journey of gestures, each followed by the draw of the board

describe("Circuit editor, journey", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const world = () => board().querySelector(".bb-world");
  const until = async (predicate, what, timeoutMs = 15000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 25));
    }
  };
  const rowY = {j: 78, i: 96, h: 114, g: 132, f: 150, e: 186, d: 204, c: 222, b: 240, a: 258, "T-": 22, "T+": 40, "B+": 296, "B-": 314};
  const screenOf = (spec) => {
    const [, row, column] = /^([TB][+-]|[a-j])(\d+)$/.exec(spec);
    const point = new DOMPoint(36 + (Number(column) - 1) * 18, rowY[row]).matrixTransform(world().getScreenCTM());
    return {clientX: point.x, clientY: point.y};
  };
  const pointer = (name, at, more = {}) => board().dispatchEvent(new PointerEvent(name, {bubbles: true, cancelable: true, button: 0, pointerId: 51, ...at, ...more}));
  const key = (name, options = {}, target = document.body) => target.dispatchEvent(new KeyboardEvent("keydown", {key: name, bubbles: true, cancelable: true, ...options}));
  const click = async (spec) => { pointer("pointermove", screenOf(spec)); await new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve))); pointer("pointerdown", screenOf(spec)); pointer("pointerup", screenOf(spec)); };
  const circuit = () => sf().circuit();
  const gestures = {count: 0};
  let built = null;

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board", 20000);
  }, 40000);

  it("starts on a bare board that offers its starters", async () => {
    await editor().files.create({name: "Journey", mcu: "atmega328p", columns: 30});
    await until(async () => ((await circuit())?.components ?? []).length === 0 && editor().files.starters.length > 0, "the starters");
    expect(editor().files.starters).toContain("blink");
    gestures.count = 1;  // The click of a starter would make the shortest way: one gesture
  });

  it("places a LED from the palette and a resistor with its key, and wires them to D13 and to the ground", async () => {
    key("a");
    await until(() => editor().palette.isOpen, "the palette");
    const field = document.querySelector('#breadboard .pal-search');
    field.value = "led";
    field.dispatchEvent(new Event("input", {bubbles: true}));
    key("Enter", {}, field);
    await until(() => editor().armed, "the LED armed");
    await click("g24");
    await until(async () => (await circuit()).components.some((part) => part.type === "led"), "the LED placed");
    // The resistor of the dock: its digit arms it, a press and a release on two holes stretch it between two columns.
    document.body.dispatchEvent(new KeyboardEvent("keydown", {key: "2", code: "Digit2", bubbles: true, cancelable: true}));
    await until(() => editor().armed, "the resistor armed");
    pointer("pointermove", screenOf("h12"));
    await new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    pointer("pointerdown", screenOf("h12"));
    pointer("pointermove", screenOf("h16"));
    pointer("pointerup", screenOf("h16"));
    await until(async () => (await circuit()).components.some((part) => part.type === "resistor"), "the resistor placed");
    editor().disarm();
    built = await circuit();
    const led = built.components.find((part) => part.type === "led");
    const resistor = built.components.find((part) => part.type === "resistor");
    const column = (hole) => hole.replace(/^[a-j]/, "");
    // W: from D13 to the resistor, from the resistor to the LED, from the LED to the ground rail.
    const d13 = ["j", "a"].map((row) => `${row}18`).find((hole) => editor().net(hole)?.label === "D13") ?? "j18";
    key("w");
    expect(editor().tool).toBe("wire");
    await click(d13);
    await click(`i${column(resistor.at.a)}`);
    await click(`i${column(resistor.at.b)}`);
    await click(`i${column(led.at.anode)}`);
    await click(`j${column(led.at.cathode)}`);
    await click(`T-${column(led.at.cathode)}`);
    key("Escape");
    await until(async () => (await circuit()).wires.length >= 3, "the wires");
    expect((await circuit()).wires.length).toBe(3);
    built = await circuit();
  });

  it("sets 470 in the inspector, and the circuit has no issue", async () => {
    const resistor = built.components.find((part) => part.type === "resistor");
    editor().select([resistor.id]);
    await until(() => editor().inspector.visible, "the inspector");
    const row = editor().inspector.field("resistance");
    const input = row.querySelector("input");
    input.value = "470";
    input.dispatchEvent(new Event("input", {bubbles: true}));
    input.dispatchEvent(new Event("change", {bubbles: true}));
    editor().inspector.settle();
    await until(async () => (await circuit()).components.find((part) => part.id === resistor.id).properties.resistance === 470, "470");
    await new Promise((resolve) => setTimeout(resolve, 400));
    expect(sf().state.diagnostics.filter((item) => item.severity !== "info")).toEqual([]);
    built = await circuit();
  });

  it("goes back to the bare board with undo and returns to the same circuit with redo", async () => {
    editor().select([]);
    let guard = 0;
    while (editor().canUndo && guard++ < 40) { await editor().undo(); await editor().settled(); }
    await until(async () => { const now = await circuit(); return now.components.length === 0 && now.wires.length === 0; }, "the bare board");
    guard = 0;
    while (editor().canRedo && guard++ < 40) { await editor().redo(); await editor().settled(); }
    const again = await circuit();
    const strip = (value) => ({components: value.components.map(({id, type, at, properties}) => ({id, type, at, properties})), wires: value.wires.map(({from, to}) => ({from, to}))});
    expect(strip(again)).toEqual(strip(built));
  });

  it("has a name on every control, no positive tabindex, and the contrast the charter asks for", () => {
    const named = (element) => element.getAttribute("aria-label") || element.getAttribute("title") || element.textContent.trim() || element.labels?.length
      || element.getAttribute("aria-labelledby") || element.closest("label");
    const controls = [...document.querySelectorAll("#breadboard button, #breadboard [role=button], #breadboard input, #breadboard select, #breadboard [role=slider], #breadboard [role=switch]")]
      .filter((element) => !element.hidden && element.closest("[hidden]") === null);
    const unnamed = controls.filter((element) => !named(element)).map((element) => element.outerHTML.slice(0, 80));
    expect(unnamed).toEqual([]);
    expect([...document.querySelectorAll("[tabindex]")].filter((element) => Number(element.getAttribute("tabindex")) > 0)).toEqual([]);
    const luminance = ([red, green, blue]) => [red, green, blue].map((v) => { v /= 255; return v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; }).reduce((sum, v, i) => sum + v * [0.2126, 0.7152, 0.0722][i], 0);
    const rgb = (text) => text.match(/\d+(\.\d+)?/g).slice(0, 3).map(Number);
    const style = getComputedStyle(document.documentElement);
    const colour = (name) => { const probe = document.createElement("span"); probe.style.color = style.getPropertyValue(name); document.body.append(probe); const value = rgb(getComputedStyle(probe).color); probe.remove(); return value; };
    const ratio = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };
    // The text of the editor on its surface (4.5), and the muted text on the panel (4.5).
    expect(ratio(colour("--text"), colour("--panel"))).toBeGreaterThanOrEqual(4.5);
    expect(ratio(colour("--muted"), colour("--panel"))).toBeGreaterThanOrEqual(4.5);
  });

  it("lists the shortcuts with ?, searches them, and gives the focus back", async () => {
    const opener = document.getElementById("run") ?? document.body;
    opener.focus?.();
    document.body.dispatchEvent(new KeyboardEvent("keydown", {key: "?", bubbles: true, cancelable: true}));
    await until(() => editor().shortcuts.isOpen, "the list");
    const panel = document.querySelector('#breadboard [role="dialog"][aria-label="Keyboard shortcuts"]');
    expect(panel.querySelectorAll("kbd").length).toBeGreaterThanOrEqual(25);
    for (const needed of ["Ctrl+Z", "F8", "Shift+F", "Ctrl+K", "Shift+Tab", "Backspace", "Space", "Run or pause", "Reset the microcontroller"]) expect(panel.textContent).withContext(needed).toContain(needed);
    const search = panel.querySelector("input");
    search.value = "wire";
    search.dispatchEvent(new Event("input", {bubbles: true}));
    expect(panel.textContent).toContain("Wire tool");
    expect(panel.textContent).not.toContain("Undo");
    panel.dispatchEvent(new KeyboardEvent("keydown", {key: "Escape", bubbles: true, cancelable: true}));
    panel.dispatchEvent(new KeyboardEvent("keydown", {key: "Escape", bubbles: true, cancelable: true}));
    expect(editor().shortcuts.isOpen).toBe(false);
  });

  // The load of the recipe (#135): 200 parts and 300 wires. The targets are 500 ms to open and 100 ms to undo on a
  // workstation; the limits leave room for the machine of the CI, and the measures are printed.
  it("draws, then undoes on, a circuit of 200 parts and 300 wires in bounded time", async () => {
    const operations = [{op: "setBoard", board: {columns: 400}}];
    let parts = 0, wires = 0;
    for (const row of ["a", "c", "h", "j"])
      for (let column = 40; column + 2 <= 400 && parts < 200; column += 4)
        operations.push({op: "add", type: "resistor", id: `r-load-${parts++}`, at: {a: `${row}${column}`, b: `${row}${column + 2}`}});
    for (const [from, to] of [["b", "d"], ["g", "i"]])
      for (let column = 40; column <= 400 && wires < 300; column += 2, ++wires)
        operations.push({op: "addWire", from: `${from}${column}`, to: `${to}${column}`});
    expect([parts, operations.filter((operation) => operation.op === "addWire").length]).toEqual([200, 300]);
    const drawn = () => board().querySelectorAll('[data-id^="r-load-"]').length >= 200;
    const open = performance.now();
    await editor().edit({op: "batch", operations});
    await until(drawn, "the 200 parts", 40000);
    board().getBoundingClientRect();
    const opening = performance.now() - open;
    await editor().edit({op: "add", type: "led", id: "one-more", at: {anode: "f21", cathode: "f22"}});
    await editor().settled();
    const start = performance.now();
    await editor().undo();
    await editor().settled();
    const undo = performance.now() - start;
    console.log(`200 parts and 300 wires: ${opening.toFixed(0)} ms to apply and draw, ${undo.toFixed(0)} ms to undo`);
    expect(opening).toBeLessThan(20000);
    expect(undo).toBeLessThan(10000);
  }, 90000);
});
