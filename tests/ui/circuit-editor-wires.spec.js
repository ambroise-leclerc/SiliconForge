// Wiring with the pointer and the keyboard in the real window (#121, ADR 0013): wires drawn from hole to hole with the
// Select and Wire tools, their colour offered and changed, an end plugged elsewhere, the nets lit with what they carry.
// The application starts on arduino-demo with blink.hex; the spec empties the board by one edit, then places an LED and
// its resistor by circuitEditor.edit, and wires them to D13 and to the ground with the pointer.
jasmine.getEnv().configure({random: false});

describe("Circuit editor wiring", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const layer = (id) => document.querySelector(`#breadboard [data-id="${CSS.escape(id)}"]`);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const frame = () => new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  /** The point of a hole on the screen, from the geometry of ui/breadboard.js. */
  const at = (spec) => {
    const rowY = {j: 78, i: 96, h: 114, g: 132, f: 150, e: 186, d: 204, c: 222, b: 240, a: 258, "T-": 22, "T+": 40, "B+": 296, "B-": 314};
    const [, row, column] = /^([TB][+-]|[a-j])(\d+)$/.exec(spec);
    const point = new DOMPoint(36 + (Number(column) - 1) * 18, rowY[row]).matrixTransform(board().getScreenCTM());
    return {clientX: point.x, clientY: point.y};
  };
  const pointer = (target, type, where, more = {}) =>
    target.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 7, ...where, ...more}));
  const key = (name, options = {}) => document.body.dispatchEvent(new KeyboardEvent("keydown", {key: name, bubbles: true, cancelable: true, ...options}));
  const keys = (name, times) => { for (let i = 0; i < times; ++i) key(name); };
  /** A click on a hole: down and up at its point. */
  const clickHole = (spec) => { pointer(board(), "pointerdown", at(spec)); pointer(board(), "pointerup", at(spec)); };
  const moveTo = (spec) => pointer(board(), "pointermove", at(spec));
  /** A drag from a hole to another with the Select tool. */
  const dragWire = (from, to) => {
    const start = at(from);
    pointer(board(), "pointerdown", start);
    pointer(board(), "pointermove", {clientX: start.clientX + 6, clientY: start.clientY + 6});
    moveTo(to);
    pointer(board(), "pointerup", at(to));
  };
  const revision = () => sf().state.circuitRevision;
  const changes = async (action, timeoutMs = 800) => {
    const before = revision();
    await action();
    const deadline = performance.now() + timeoutMs;
    while (revision() === before) {
      if (performance.now() > deadline) return false;
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
    return true;
  };
  const wires = async () => (await sf().circuit()).wires;
  const wireBetween = async (a, b) => (await wires()).find((wire) => (wire.from === a && wire.to === b) || (wire.from === b && wire.to === a));
  const tag = () => document.querySelector("#breadboard .ce-wiring .ce-net-label text")?.textContent ?? "";

  let led = null;

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board", 20000);
    // A bare board: everything of the demonstration removed by one edit (a new circuit cannot start from none).
    const demo = await sf().circuit();
    await editor().edit({op: "remove", ids: [...demo.components.map((part) => part.id), ...demo.wires.map((wire) => wire.id)]});
    // An LED with its anode in the strip of f24 and its resistor from its cathode (f25) to h28.
    ({created: [led]} = await editor().edit({op: "add", type: "led", at: {anode: "f24", cathode: "f25"}, properties: {color: "red"}}));
    await editor().edit({op: "add", type: "resistor", at: {a: "h25", b: "h28"}, properties: {resistance: 220}});
    await until(() => layer(led) !== null && document.querySelectorAll("#breadboard [data-id]").length === 2, "the LED and its resistor");
  }, 40000);

  it("wires the LED to D13 and to the ground with the pointer, and the LED blinks", async () => {
    expect(editor().tool).toBe("select");
    expect(editor().net("j15").label).toBe("D13");  // The strip of the leg of D13 (PB5, pin 19)
    // With the Select tool, a drag from a free hole of the strip of D13 to the strip of the anode.
    expect(await changes(() => dragWire("j15", "j24"))).toBe(true);
    expect(await wireBetween("j15", "j24")).toBeDefined();
    expect(editor().net("f24").label).toBe("D13");
    // With the Wire tool, chosen by its button: a click on each end. The tool stays armed.
    document.querySelector('#breadboard .ce-tools [data-tool="wire"]').click();
    expect(editor().tool).toBe("wire");
    expect(document.querySelector("#breadboard .ce-help").textContent).toBe("Click a hole to start a wire · Esc to cancel");
    clickHole("j28");
    moveTo("T-28");
    await frame();
    expect(tag()).toBe("GND");
    expect(await changes(() => clickHole("T-28"))).toBe(true);
    expect((await wireBetween("j28", "T-28")).color).toBe("black");
    expect(editor().tool).toBe("wire");
    expect(document.querySelectorAll("#breadboard .ce-flashes rect").length).toBeGreaterThan(0);  // The two strips lit
    key("Escape");
    expect(editor().tool).toBe("select");
    await sf().run();
    await sf().waitFor((state) => (state.components?.[led]?.brightness ?? 0) > 0.5, 5000);
    await sf().waitFor((state) => (state.components?.[led]?.brightness ?? 1) < 0.1, 5000);
    await sf().waitFor((state) => (state.components?.[led]?.brightness ?? 0) > 0.5, 5000);
  }, 40000);  // Three waits of up to 5 s: the default 5 s of Jasmine is the whole test

  it("offers red from a positive rail and black from a negative one", async () => {
    editor().setTool("wire");
    clickHole("T+2");
    expect(await changes(() => clickHole("j2"))).toBe(true);
    expect((await wireBetween("T+2", "j2")).color).toBe("red");
    clickHole("i3");
    expect(await changes(() => clickHole("B-3"))).toBe(true);
    expect((await wireBetween("i3", "B-3")).color).toBe("black");
    await changes(() => editor().undo());
    await changes(() => editor().undo());
    editor().setTool("select");
  });

  it("refuses a wire of 26 holes with the reason, and Esc leaves nothing", async () => {
    const before = await sf().circuit();
    const history = editor().canUndo;
    const was = revision();
    editor().setTool("wire");
    clickHole("a1");
    moveTo("a27");
    await frame();
    expect(tag()).toBe("Too long: 26 of 24 holes");
    expect(document.querySelector("#breadboard .ce-wiring .ce-tag .ce-cross")).not.toBeNull();
    expect(await changes(() => clickHole("a27"))).toBe(false);
    // A taken hole is refused as well.
    moveTo("f24");
    await frame();
    expect(tag()).toBe(`Taken by ${led}`);
    expect(await changes(() => clickHole("f24"))).toBe(false);
    // Esc drops the wire being drawn, then goes back to the Select tool.
    moveTo("a5");
    await frame();
    expect(document.querySelector("#breadboard .ce-preview path")).not.toBeNull();
    key("Escape");
    expect(document.querySelector("#breadboard .ce-preview path")).toBeNull();
    expect(editor().tool).toBe("wire");
    key("Escape");
    expect(editor().tool).toBe("select");
    expect(await sf().circuit()).toEqual(before);
    expect(revision()).toBe(was);
    expect(editor().canUndo).toBe(history);
  });

  it("paints, plugs elsewhere and deletes a wire, each undone on its own", async () => {
    const original = await wireBetween("j15", "j24");
    const id = original.id;
    editor().select(id);
    const swatches = [...document.querySelectorAll("#breadboard .ce-pill .ce-swatch")];
    expect(swatches.map((swatch) => swatch.getAttribute("aria-label"))).toEqual(["Red", "Black", "Yellow", "Green", "Blue", "Orange", "White"]);
    expect(swatches.find((swatch) => swatch.getAttribute("aria-pressed") === "true").dataset.color).toBe(original.color);
    expect(await changes(() => document.querySelector('#breadboard .ce-pill .ce-swatch[data-color="blue"]').click())).toBe(true);
    expect((await wires()).find((wire) => wire.id === id).color).toBe("blue");
    // The end "to" dragged by its handle from j24 to i24.
    await until(() => document.querySelector('#breadboard .bb-handle[data-terminal="to"]') !== null, "the handles");
    const handle = document.querySelector('#breadboard .bb-handle[data-terminal="to"]');
    pointer(handle, "pointerdown", at("j24"));
    pointer(board(), "pointermove", at("i24"));
    expect(await changes(() => pointer(board(), "pointerup", at("i24")))).toBe(true);
    expect((await wires()).find((wire) => wire.id === id).to).toBe("i24");
    editor().select(id);
    expect(await changes(() => key("Delete"), 2000)).toBe(true);
    expect((await wires()).some((wire) => wire.id === id)).toBe(false);
    expect(await changes(() => editor().undo())).toBe(true);
    expect((await wires()).find((wire) => wire.id === id)).toEqual({...original, color: "blue", to: "i24"});
    expect(await changes(() => editor().undo())).toBe(true);
    expect((await wires()).find((wire) => wire.id === id)).toEqual({...original, color: "blue"});
    expect(await changes(() => editor().undo())).toBe(true);
    expect((await wires()).find((wire) => wire.id === id)).toEqual(original);
    key("Escape");
  });

  it("labels a strip wired to D13 through two wires, lights its net, and selects the wires of a net", async () => {
    const {created: [first]} = await editor().edit({op: "addWire", from: "g24", to: "c24", color: "yellow"});
    const {created: [second]} = await editor().edit({op: "addWire", from: "b24", to: "b27", color: "green"});
    await until(() => layer(first) !== null && layer(second) !== null, "the two wires drawn");  // The page computes the net of what it drew
    const net = editor().net("d27");
    expect(net.label).toBe("D13");
    expect(net.holes).toContain("j15");
    expect(net.holes).toContain("a24");
    expect(editor().net("T-5").label).toBe("GND");
    expect(editor().net("B+5").label).toBe("5 V");
    expect(editor().net("a3").label).toBeNull();
    // The Wire tool lights the strip under the pointer and says what it carries.
    editor().setTool("wire");
    moveTo("d27");
    await frame();
    expect(tag()).toBe("D13");
    expect(document.querySelectorAll("#breadboard .ce-halo rect").length).toBe(1);
    editor().setTool("select");
    // The Select tool lights the whole net after 300 ms.
    moveTo("e27");
    await until(() => document.querySelectorAll("#breadboard .ce-halo rect").length === 4, "the net lit");
    expect(tag()).toBe("D13");
    // So does a leg of the chip: the one of D13, at its edge away from its hole.
    const leg = document.querySelector('#breadboard .bb-leg[data-pin="PB5"]');
    const box = leg.getBoundingClientRect();
    pointer(leg, "pointermove", {clientX: box.x + box.width / 2, clientY: box.y + 1});
    await until(() => document.querySelectorAll("#breadboard .ce-halo rect").length === 4 && tag() === "D13", "the net of the leg lit");
    // A wire dragged onto that leg, at the same edge, ends in the free hole beside it, g15.
    const edge = {clientX: box.x + box.width / 2, clientY: box.y + 1};
    const start = at("a3");
    pointer(board(), "pointerdown", start);
    pointer(board(), "pointermove", {clientX: start.clientX + 6, clientY: start.clientY});
    pointer(board(), "pointermove", edge);
    expect(await changes(() => pointer(board(), "pointerup", edge))).toBe(true);
    const toLeg = await wireBetween("a3", "g15");
    expect(toLeg).toBeDefined();
    await changes(() => editor().remove([toLeg.id]));
    // A double click on a wire selects every wire of its net.
    layer(second).firstElementChild.dispatchEvent(new MouseEvent("dblclick", {bubbles: true}));
    const dragged = (await wireBetween("j15", "j24")).id;
    expect([...editor().selection].sort()).toEqual([dragged, first, second].sort());
    key("Escape");
    await changes(() => editor().remove([first, second]));
  });

  it("draws a wire with the keyboard alone", async () => {
    key("w");
    expect(editor().tool).toBe("wire");
    // To the corner T-1, then down to j3: Enter; two holes to the right: Enter.
    keys("ArrowLeft", 40);
    keys("ArrowUp", 20);
    keys("ArrowDown", 2);
    keys("ArrowRight", 2);
    expect(document.querySelector("#breadboard .ce-hole-cursor")).not.toBeNull();
    key("Enter");
    keys("ArrowRight", 2);
    await until(() => document.querySelector('#breadboard [aria-live="polite"]').textContent.startsWith("Hole j5"), "the hole announced");
    expect(await changes(() => key("Enter"))).toBe(true);
    expect(await wireBetween("j3", "j5")).toBeDefined();
    // An arrow on another control of the page is its own: the cursor stays.
    const ring = () => document.querySelector("#breadboard .ce-hole-cursor").getAttribute("x");
    const before = ring();
    document.getElementById("run").dispatchEvent(new KeyboardEvent("keydown", {key: "ArrowRight", bubbles: true, cancelable: true}));
    expect(ring()).toBe(before);
    key("v");
    expect(editor().tool).toBe("select");
    expect(document.querySelector("#breadboard .ce-hole-cursor")).toBeNull();
  });

  it("draws the wires above the parts and below the chip, and exposes the tool", () => {
    const parts = document.querySelector("#breadboard .bb-parts");
    const drawn = document.querySelector("#breadboard .bb-wires");
    expect(parts.compareDocumentPosition(drawn) & Node.DOCUMENT_POSITION_FOLLOWING).toBeTruthy();
    // Below the chip (appended after them), which they end next to.
    expect(drawn.compareDocumentPosition(document.querySelector("#breadboard .bb-chip")) & Node.DOCUMENT_POSITION_FOLLOWING).toBeTruthy();
    expect(editor().setTool("wire")).toBe("wire");
    expect(document.querySelector('#breadboard .ce-tools [data-tool="wire"]').getAttribute("aria-pressed")).toBe("true");
    expect(() => editor().setTool("pen")).toThrow();
    expect(editor().setTool("select")).toBe("select");
    expect(editor().net("no-hole")).toBeNull();
    expect(editor().net("a999")).toBeNull();  // Beyond the board
    expect(editor().net("T-6")).toBeNull();   // A gap of a rail
  });
});
