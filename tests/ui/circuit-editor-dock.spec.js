// The dock of the common parts (#124, ADR 0013): a tile, a digit or a drag arms a part as a ghost under the pointer, a
// click places it, selected, with the inspector open on it. The application starts on arduino-demo with blink.hex.
jasmine.getEnv().configure({random: false});

describe("Circuit editor, dock", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const dock = () => editor().dock;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const tile = (type) => document.querySelector(`#breadboard .ce-dock-tile[data-type="${CSS.escape(type)}"]`);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${typeof what === "function" ? what() : what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const screenOf = (spec) => {
    const rowY = {j: 78, i: 96, h: 114, g: 132, f: 150, e: 186, d: 204, c: 222, b: 240, a: 258};
    const [, row, column] = /^([a-j])(\d+)$/.exec(spec);
    const point = new DOMPoint(36 + (Number(column) - 1) * 18, rowY[row]).matrixTransform(board().getScreenCTM());
    return {clientX: point.x, clientY: point.y};
  };
  const pointer = (target, type, at, options = {}) => target.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 13, ...at, ...options}));
  const key = (init, target = document.body) => target.dispatchEvent(new KeyboardEvent("keydown", {bubbles: true, cancelable: true, ...init}));
  const changes = async (action, timeoutMs = 6000) => {
    const before = JSON.stringify(await sf().circuit());
    await action();
    const deadline = performance.now() + timeoutMs;
    while (JSON.stringify(await sf().circuit()) === before) {
      if (performance.now() > deadline) return false;
      await new Promise((resolve) => setTimeout(resolve, 30));
    }
    await editor().settled();
    return true;
  };
  /** A click of a tile, as a person does it: down and up on it. */
  const clickTile = (type) => {
    const box = tile(type).getBoundingClientRect();
    const at = {clientX: box.x + box.width / 2, clientY: box.y + box.height / 2};
    pointer(tile(type), "pointerdown", at);
    pointer(tile(type), "pointerup", at);
  };
  /** A click on the board where the ghost is held: the pointer moves there, presses and lets go. */
  const clickBoard = (spec, options = {}) => {
    pointer(board(), "pointermove", screenOf(spec));
    pointer(board(), "pointerdown", screenOf(spec), options);
    pointer(board(), "pointerup", screenOf(spec), options);
  };
  const added = async (type, before) => (await sf().circuit()).components.filter((part) => part.type === type && !before.some((old) => old.id === part.id));

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .ce-dock") !== null, "the dock", 20000);
    await dock().ready;
  }, 40000);

  it("shows the five common parts in the order of their rank, each with a thumbnail and a name with its key", async () => {
    expect(dock().tiles.slice(0, 5)).toEqual(["wire", "resistor", "led", "push-button", "potentiometer"]);
    const thumbOf = (element) => element.querySelector(".ce-dock-thumb-host")?.shadowRoot?.querySelector("svg.ce-dock-thumb");
    await until(() => [...document.querySelectorAll("#breadboard .ce-dock-tile")].slice(0, 5).every(thumbOf), "the thumbnails");
    for (const element of [...document.querySelectorAll("#breadboard .ce-dock-tile")].slice(0, 5)) {
      expect(thumbOf(element).getBoundingClientRect().width).withContext(element.dataset.type).toBeGreaterThan(0);
      expect(thumbOf(element).dataset.fallback).withContext(element.dataset.type).toBeUndefined();
      expect(thumbOf(element).querySelector("[data-type]")?.children.length).withContext(element.dataset.type).toBeGreaterThan(0);
    }
    // The parts the thumbnails draw are not parts of the board.
    expect(document.querySelectorAll("#breadboard .bb-resistor").length).toBe(document.querySelectorAll("#breadboard svg.breadboard .bb-resistor").length);
    expect(tile("led").getAttribute("aria-label")).toBe("LED, key 3");
    expect(document.querySelector("#breadboard .ce-dock").getAttribute("role")).toBe("toolbar");
    expect(document.querySelector("#breadboard .ce-dock-catalog").disabled).toBe(false);  // The palette of the catalog opens from it (#125)
  });

  it("places an LED with a click of its tile and a click on the board: selected, the inspector open on it", async () => {
    const before = (await sf().circuit()).components;
    clickTile("led");
    await until(() => editor().armed && dock().armed === "led", "the LED armed");
    expect(tile("led").classList).toContain("armed");
    pointer(board(), "pointermove", screenOf("h26"));
    await until(() => document.querySelectorAll("#breadboard .ce-target:not(.invalid)").length === 2, "the holes lit under the ghost");
    expect(await changes(() => clickBoard("h26"))).toBe(true);
    const [led] = await added("led", before);
    expect(led.at).toEqual({anode: "h26", cathode: "h27"});
    expect(editor().armed).toBe(false);  // A plain click places one
    await until(() => editor().selection.includes(led.id) && editor().inspector?.visible, "the LED selected and inspected");
    await changes(() => editor().undo());
  });

  it("arms the resistor with the key of rank 2 read on event.code, even when event.key is é", async () => {
    key({key: "é", code: "Digit2"});
    await until(() => dock().armed === "resistor", "the resistor armed");
    key({key: "Escape"});
    expect(editor().armed).toBe(false);
    expect(dock().armed).toBe(null);
  });

  it("places three parts with Shift+click, then Escape disarms without placing more", async () => {
    const before = (await sf().circuit()).components;
    key({key: "&", code: "Digit3"});
    await until(() => dock().armed === "led", "the LED armed");
    for (const spec of ["h26", "h28", "i26"]) expect(await changes(() => clickBoard(spec, {shiftKey: true}))).withContext(spec).toBe(true);
    expect(editor().armed).toBe(true);
    key({key: "Escape"});
    expect(editor().armed).toBe(false);
    expect((await added("led", before)).length).toBe(3);
    for (let undo = 0; undo < 3; ++undo) await changes(() => editor().undo());
  });

  it("refuses a click where the part does not fit, and says why where it was clicked", async () => {
    const before = await sf().circuit();
    // An LED stretched beyond its footprint fits nowhere.
    await editor().arm({siliconforge: "circuit-fragment", components: [{type: "led", at: {anode: "h20", cathode: "h29"}}], wires: []});
    expect(await changes(() => clickBoard("h20"), 800)).toBe(false);
    expect(await sf().circuit()).toEqual(before);
    expect(document.querySelector("#breadboard .ce-toast-at")?.textContent).toContain("Move to free holes");
    editor().disarm();
  });

  it("offers the variants of a tile on a right click, places the one chosen, and keeps it as the default of the tile", async () => {
    const before = (await sf().circuit()).components;
    tile("resistor").dispatchEvent(new MouseEvent("contextmenu", {bubbles: true, cancelable: true}));
    const choice = () => [...document.querySelectorAll("#breadboard .ce-dock-presets button")].find((button) => button.textContent === "10 kΩ");
    await until(() => choice(), "the variants");
    choice().click();
    await until(() => dock().armed === "resistor", "the 10 kΩ resistor armed");
    expect(await changes(() => clickBoard("i24"))).toBe(true);
    const [first] = await added("resistor", before);
    expect(first.properties.resistance).toBe(10000);
    // The tile now places 10 kΩ by default.
    key({key: "é", code: "Digit2"});
    await until(() => dock().armed === "resistor", "the resistor armed again");
    const middle = (await sf().circuit()).components;
    expect(await changes(() => clickBoard("j24"))).toBe(true);
    const [second] = await added("resistor", middle);
    expect(second.properties.resistance).toBe(10000);
    await changes(() => editor().undo());
    await changes(() => editor().undo());
    try { localStorage.removeItem("siliconforge.dock.variant.resistor"); } catch { /* Storage may be unavailable */ }
  });

  it("lists among the recents a type placed by circuitEditor.edit, and works without localStorage", async () => {
    expect(await changes(() => editor().edit({op: "add", type: "crystal", at: {a: "j27", b: "j28"}}))).toBe(true);
    await until(() => dock().recents.includes("crystal") && dock().tiles.includes("crystal"), "the crystal among the recents");
    await changes(() => editor().undo());
    // A browser without storage: the dock still arms and places.
    let replaced = false;
    try { Object.defineProperty(window, "localStorage", {configurable: true, get() { throw new Error("no storage"); }}); replaced = true; } catch { /* Not configurable here */ }
    try {
      key({key: "'", code: "Digit4"});
      await until(() => dock().armed === "push-button", "the button armed without storage");
      key({key: "Escape"});
    } finally {
      if (replaced) delete window.localStorage;
    }
  });

  it("places a wire dragged from its tile onto the board", async () => {
    const before = (await sf().circuit()).wires.length;
    const box = tile("wire").getBoundingClientRect();
    const from = {clientX: box.x + box.width / 2, clientY: box.y + box.height / 2};
    pointer(tile("wire"), "pointerdown", from);
    const to = screenOf("h26");
    for (const at of [{clientX: from.clientX + 10, clientY: from.clientY - 10}, to]) document.dispatchEvent(new PointerEvent("pointermove", {bubbles: true, pointerId: 13, ...at}));
    await until(() => editor().armed, "the wire carried");
    document.dispatchEvent(new PointerEvent("pointermove", {bubbles: true, pointerId: 13, ...to}));
    expect(await changes(() => document.dispatchEvent(new PointerEvent("pointerup", {bubbles: true, pointerId: 13, ...to})))).toBe(true);
    expect((await sf().circuit()).wires.length).toBe(before + 1);
    expect(editor().tool).toBe("select");
    await changes(() => editor().undo());
  });

  it("is used entirely with the keyboard: the arrows go from tile to tile, Enter arms, then the arrows and Enter place", async () => {
    const before = (await sf().circuit()).components;
    tile("wire").focus();
    key({key: "ArrowRight"}, document.activeElement);
    key({key: "ArrowRight"}, document.activeElement);
    expect(document.activeElement).toBe(tile("led"));
    key({key: "Enter"}, document.activeElement);
    await until(() => dock().armed === "led", "the LED armed from the keyboard");
    await until(() => document.activeElement === board(), "the board taking the keys");
    for (const arrow of ["ArrowDown", "ArrowRight", "ArrowRight"]) key({key: arrow}, document.activeElement);
    await until(() => document.querySelectorAll("#breadboard .ce-target").length > 0, "the ghost on the board");
    expect(await changes(() => key({key: "Enter"}, document.activeElement))).toBe(true);
    expect((await added("led", before)).length).toBe(1);
    await changes(() => editor().undo());
  });
});
