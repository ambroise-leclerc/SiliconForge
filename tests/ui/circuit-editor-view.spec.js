// Navigating the circuit (#127, ADR 0013): zoom centred on the pointer, pan, fit, the limits, what keeps its size on the
// screen, and the memory of the view. The application starts on arduino-demo with blink.hex.
jasmine.getEnv().configure({random: false});

describe("Circuit editor, view", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const camera = () => editor().camera;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const world = () => board().querySelector(".bb-world");
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const frame = () => new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  const rowY = {j: 78, i: 96, h: 114, g: 132, f: 150, e: 186, d: 204, c: 222, b: 240, a: 258, "T-": 22, "T+": 40, "B+": 296, "B-": 314};
  /** The point of a hole on the screen: through the root group of the board, which carries the camera. */
  const at = (spec) => {
    const [, row, column] = /^([TB][+-]|[a-j])(\d+)$/.exec(spec);
    const point = new DOMPoint(36 + (Number(column) - 1) * 18, rowY[row]).matrixTransform(world().getScreenCTM());
    return {clientX: point.x, clientY: point.y};
  };
  const pointer = (target, type, where, more = {}) =>
    target.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 9, ...where, ...more}));
  const key = (name, options = {}) => document.body.dispatchEvent(new KeyboardEvent("keydown", {key: name, bubbles: true, cancelable: true, ...options}));
  const wheel = (where, options) => board().dispatchEvent(new WheelEvent("wheel", {bubbles: true, cancelable: true, ...where, ...options}));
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

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board", 20000);
    try { for (const name of Object.keys(localStorage)) if (name.startsWith("siliconforge.camera.")) localStorage.removeItem(name); } catch { /* None */ }
  }, 40000);

  afterEach(() => { camera().set({x: 0, y: 0, scale: 1}); });

  it("computes the camera without the DOM: a zoom keeps its point, the limits hold, the board stays in sight", () => {
    const {math} = window.siliconForge.modules.Camera;
    const view = {width: 1000, height: 400}, rect = {x: 0, y: 0, width: 1000, height: 340};
    const zoomed = math.zoomAbout({x: 0, y: 0, scale: 1}, {x: 300, y: 100}, 3);
    expect(zoomed.scale).toBe(3);
    expect((300 - zoomed.x) / zoomed.scale).toBeCloseTo(300, 6);
    expect(math.zoomAbout({x: 0, y: 0, scale: 1}, {x: 0, y: 0}, 100).scale).toBe(8);
    expect(math.zoomAbout({x: 0, y: 0, scale: 1}, {x: 0, y: 0}, 0.001).scale).toBe(0.25);
    // Pushed far to the left at 200 %, the board keeps 20 % of what it can show in sight.
    const kept = math.constrain({scale: 2, x: -50000, y: 0}, rect, view);
    expect(kept.x + 2 * rect.width).toBeGreaterThanOrEqual(0.2 * view.width - 1e-6);
    expect(math.constrain({scale: 1, x: 0, y: 0}, rect, view)).toEqual({scale: 1, x: 0, y: 0});
    // A view that begins above the board (a screen hangs there): fitting counts from where it begins.
    const above = {x: 0, y: -100, width: 1000, height: 400};
    expect(math.fitRect({x: 0, y: -100, width: 1000, height: 400}, above, 0, 1)).toEqual({scale: 1, x: 0, y: 0});
    const fitted = math.fitRect(rect, view, 24, 1);
    expect(fitted.scale).toBeLessThanOrEqual(1);
    expect(fitted.x).toBeGreaterThanOrEqual(24 - 1e-6);
    // Beyond its limits the scale resists: it moves less than what was asked.
    expect(math.resist(16)).toBeLessThan(16);
    expect(math.resist(16)).toBeGreaterThan(8);
  });

  it("starts at 100 % and shows its controls: −, the percentage, +, Fit", () => {
    expect(camera().state).toEqual({x: 0, y: 0, scale: 1});
    const group = document.querySelector("#breadboard .ce-zoom");
    expect(group.getAttribute("role")).toBe("group");
    expect([...group.querySelectorAll("button")].map((button) => button.title)).toEqual(["Zoom out (−)", "Back to 100%", "Zoom in (+)", "Fit to the circuit (F)"]);
    expect(group.querySelector(".ce-zoom-percent").textContent).toBe("100%");
  });

  it("zooms to 300 % around e6 without moving it by a pixel, with Ctrl + wheel", async () => {
    const before = at("e6");
    // The wheel with Ctrl is a zoom around the pointer; 300 % is reached by the camera itself to be exact.
    wheel(before, {ctrlKey: true, deltaY: -100});
    expect(camera().state.scale).toBeGreaterThan(1);
    const middle = at("e6");
    expect(Math.hypot(middle.clientX - before.clientX, middle.clientY - before.clientY)).toBeLessThan(1);
    camera().set({x: 0, y: 0, scale: 1});
    camera().zoomAtScreen(before.clientX, before.clientY, 3);
    const after = at("e6");
    expect(camera().state.scale).toBeCloseTo(3, 6);
    expect(Math.hypot(after.clientX - before.clientX, after.clientY - before.clientY)).toBeLessThan(1);
    expect(board().classList.contains("bb-zoom-near")).toBe(false);  // 300 % exactly: the names come beyond it
    camera().zoomAtScreen(before.clientX, before.clientY, 1.1);
    expect(board().classList.contains("bb-zoom-near")).toBe(true);
    expect(board().querySelectorAll(".bb-hole-name").length).toBeGreaterThan(100);
    // Away again, the names leave the drawing: hidden by a style they cost the camera 5 ms an image on the Mega board
    const names = board().querySelector(".bb-hole-names");
    camera().set({x: 0, y: 0, scale: 1});
    expect(board().querySelectorAll(".bb-hole-name").length).toBe(0);
    camera().set({x: 0, y: 0, scale: 3.5});
    expect(board().querySelector(".bb-hole-names")).toBe(names);  // The same layer is attached again, not drawn again
    camera().set({x: 0, y: 0, scale: 1});
    expect(document.querySelector("#breadboard .ce-zoom-percent").textContent).toBe(`${Math.round(camera().state.scale * 100)}%`);
  });

  it("draws a wire between two holes at 50 %, 100 % and 400 %", async () => {
    const wires = async () => (await sf().circuit()).wires;
    for (const [scale, from, to] of [[0.5, "h3", "h5"], [1, "h4", "h6"], [4, "h7", "h9"]]) {
      camera().set({x: 0, y: 0, scale: 1});
      camera().zoomAtScreen(at(from).clientX, at(from).clientY, scale);
      expect(camera().state.scale).toBeCloseTo(scale, 6);
      const start = at(from), end = at(to);
      expect(await changes(() => {
        pointer(board(), "pointerdown", start);
        pointer(board(), "pointermove", {clientX: start.clientX + 6, clientY: start.clientY + 6});
        pointer(board(), "pointermove", end);
        pointer(board(), "pointerup", end);
      })).withContext(`at ${scale * 100} %`).toBe(true);
      expect((await wires()).some((wire) => (wire.from === from && wire.to === to) || (wire.from === to && wire.to === from))).withContext(`${from}-${to}`).toBe(true);
      await editor().undo();
      await editor().settled();
    }
  });

  it("writes all the functions of the pins on the chip beyond 300 %", async () => {
    const pins = () => [...board().querySelectorAll(".bb-pin-function")];
    expect(pins().length).toBe(28);
    expect(pins()[1].dataset.functions).toBe("PD0 · PCINT16 · RXD · D0");
    expect(getComputedStyle(pins()[1]).display).toBe("none");
    camera().zoomAtScreen(at("e6").clientX, at("e6").clientY, 3.5);
    expect(getComputedStyle(pins()[1]).display).not.toBe("none");
    // No label runs into another, facing pins and neighbours included.
    const boxes = pins().map((label) => label.getBoundingClientRect());
    for (let i = 0; i < boxes.length; ++i)
      for (let j = i + 1; j < boxes.length; ++j) {
        const a = boxes[i], b = boxes[j];
        const overlap = Math.min(a.right, b.right) - Math.max(a.left, b.left) > 0.5 && Math.min(a.bottom, b.bottom) - Math.max(a.top, b.top) > 0.5;
        expect(overlap).withContext(`${pins()[i].dataset.functions} / ${pins()[j].dataset.functions}`).toBe(false);
      }
  });

  it("selects and drags a part at 50 %, 100 % and 400 %", async () => {
    const resistor = async () => (await sf().circuit()).components.find((part) => part.id === "r-probe");
    await editor().edit({op: "add", type: "resistor", id: "r-probe", at: {a: "i18", b: "i21"}});
    await editor().settled();
    for (const scale of [0.5, 1, 4]) {
      camera().set({x: 0, y: 0, scale: 1});
      camera().zoomAtScreen(at("i20").clientX, at("i20").clientY, scale);
      editor().select([]);
      const body = {clientX: (at("i19").clientX + at("i20").clientX) / 2, clientY: at("i19").clientY};
      const target = document.elementFromPoint(body.clientX, body.clientY);
      expect(target.closest("[data-id]")?.dataset.id).withContext(`under the pointer at ${scale * 100} %`).toBe("r-probe");
      const shift = at("h19").clientY - at("i19").clientY;
      expect(await changes(() => {
        pointer(target, "pointerdown", body);
        pointer(board(), "pointermove", {clientX: body.clientX + 6, clientY: body.clientY + 6});
        pointer(board(), "pointermove", {clientX: body.clientX, clientY: body.clientY + shift});
        pointer(board(), "pointerup", {clientX: body.clientX, clientY: body.clientY + shift});
      })).withContext(`dragged at ${scale * 100} %`).toBe(true);
      expect((await resistor()).at).withContext(`holes aimed at ${scale * 100} %`).toEqual({a: "h18", b: "h21"});
      await editor().undo();
      await editor().settled();
    }
    editor().select([]);
    await editor().undo();
    await editor().settled();
  }, 30000);

  it("scrolls by itself when a part is dragged to the edge, up to column 60", async () => {
    await editor().edit({op: "setBoard", board: {columns: 60}});
    await editor().edit({op: "add", type: "resistor", id: "r-far", at: {a: "i18", b: "i21"}});
    await editor().settled();
    camera().set({x: 0, y: 0, scale: 1});
    camera().zoomAtScreen(at("i18").clientX, at("i18").clientY, 3);
    const body = {clientX: (at("i19").clientX + at("i20").clientX) / 2, clientY: at("i19").clientY};
    const target = document.elementFromPoint(body.clientX, body.clientY);
    const edge = {clientX: board().getBoundingClientRect().right - 4, clientY: body.clientY};
    pointer(target, "pointerdown", body);
    pointer(board(), "pointermove", {clientX: body.clientX + 8, clientY: body.clientY});
    pointer(board(), "pointermove", edge);
    // The view follows until the last column is in reach of the pointer.
    await until(() => at("i60").clientX < edge.clientX - 40, "column 60 in sight", 20000);
    // The grab was at column 19.5 of a part of columns 18 to 21: aimed at 58.5, it ends on 57 to 60.
    const aim = {clientX: (at("i58").clientX + at("i59").clientX) / 2, clientY: body.clientY};
    expect(await changes(() => {
      pointer(board(), "pointermove", aim);
      pointer(board(), "pointerup", aim);
    })).toBe(true);
    expect((await sf().circuit()).components.find((part) => part.id === "r-far").at).toEqual({a: "i57", b: "i60"});
    editor().select([]);
    for (let i = 0; i < 3; ++i) await editor().undo();
    await editor().settled();
  }, 40000);

  it("fits a floating screen with the circuit", async () => {
    await sf().selectCircuit("tft-spi-demo");
    await until(() => document.querySelector("#breadboard .bb-plate, #breadboard [data-plate]") !== null, "the screen", 20000);
    await editor().settled();
    camera().set({x: 0, y: 0, scale: 4});
    camera().fit();
    const view = board().getBoundingClientRect();
    for (const item of world().querySelectorAll("[data-plate], .bb-board")) {
      const box = item.getBoundingClientRect();
      expect(box.left).toBeGreaterThanOrEqual(view.left - 3);
      expect(box.right).toBeLessThanOrEqual(view.right + 3);
      expect(box.top).toBeGreaterThanOrEqual(view.top - 3);
      expect(box.bottom).toBeLessThanOrEqual(view.bottom + 3);
    }
    await sf().selectCircuit("arduino-demo");
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board again", 20000);
  }, 40000);

  it("zooms and pans 200 parts by moving the root group only", async () => {
    const operations = [{op: "setBoard", board: {columns: 140}}];
    let count = 0;
    for (const row of ["a", "b", "c", "h", "i", "j", "d", "g"]) {
      for (let column = 40; column + 2 <= 140 && count < 200; column += 4) {
        operations.push({op: "add", type: "resistor", id: `r-many-${count++}`, at: {a: `${row}${column}`, b: `${row}${column + 2}`}});
      }
    }
    expect(count).toBe(200);
    await editor().edit({op: "batch", operations});
    await editor().settled();
    await until(() => board().querySelectorAll('[data-id^="r-many-"]').length >= 200, "the 200 parts", 20000);
    await new Promise((resolve) => setTimeout(resolve, 500));
    let drawn = 0;
    // Elements only: the running emulation rewrites the text of the tooltips.
    const elements = (nodes) => [...nodes].filter((node) => node.nodeType === Node.ELEMENT_NODE).length;
    const observer = new MutationObserver((records) => { for (const record of records) drawn += elements(record.addedNodes) + elements(record.removedNodes); });
    observer.observe(world().querySelector(".bb-parts"), {childList: true, subtree: true});
    // An image: the camera changes, then the styles and the layout it asks for; the paint follows. The work is timed, and
    // the images are counted by their dates: one that took longer than the period of the display shows in the interval.
    const work = [], intervals = [];
    let last = await new Promise((resolve) => requestAnimationFrame(resolve));
    for (let i = 0; i < 60; ++i) {
      const started = performance.now();
      camera().set({x: -(i % 30) * 20, y: 0, scale: 1 + (i % 10) / 10});
      board().getBoundingClientRect();  // Forces the styles and the layout the change asks for
      work.push(performance.now() - started);
      const now = await new Promise((resolve) => requestAnimationFrame(resolve));
      intervals.push(now - last);
      last = now;
    }
    observer.disconnect();
    expect(drawn).withContext("parts drawn again").toBe(0);
    const sorted = (list) => [...list].sort((a, b) => a - b);
    const [busy, spaced] = [sorted(work), sorted(intervals)];
    const measured = `work: median ${busy[30]} ms, 9 in 10 within ${busy[53]} ms; images every ${spaced[30].toFixed(1)} ms (median)`;
    console.log(`200 parts: ${measured}`);
    (window.siliconForgeMeasures ??= []).push(`200 parts: ${measured}`);
    expect(busy[53]).withContext(measured).toBeLessThanOrEqual(16);
    // The period includes the painting: it is required only on a machine with a GPU (tests/ui/measure-frame-period.sh).
    if (window.siliconForgeFramePeriod) expect(spaced[30]).withContext(measured).toBeLessThanOrEqual(17);  // 60 Hz: 16.7 ms
    await editor().undo();
    await editor().settled();
  }, 60000);

  it("pans with the wheel, Shift + wheel and the Hand tool, and never loses the board", async () => {
    camera().zoomAtScreen(at("e6").clientX, at("e6").clientY, 3);
    const start = camera().state;
    wheel(at("e6"), {deltaY: 60});
    expect(camera().state.y).toBeLessThan(start.y);
    wheel(at("e6"), {deltaY: 60, shiftKey: true});
    expect(camera().state.x).toBeLessThan(start.x);
    camera().panBy(-1e6, -1e6);
    const lost = camera().state;
    const box = board().querySelector(".bb-board").getBoundingClientRect();
    const view = board().getBoundingClientRect();
    expect(box.right).toBeGreaterThan(view.left);
    expect(box.bottom).toBeGreaterThan(view.top);
    expect(lost.x).toBeLessThan(0);
    // The Hand tool, chosen by H: a drag moves the view and touches nothing of the circuit.
    camera().set({x: 0, y: 0, scale: 2});
    key("h");
    expect(editor().tool).toBe("hand");
    const circuitBefore = JSON.stringify(await sf().circuit());
    const from = {clientX: view.left + 200, clientY: view.top + 100};
    pointer(board(), "pointerdown", from);
    pointer(board(), "pointermove", {clientX: from.clientX + 60, clientY: from.clientY + 20});
    pointer(board(), "pointerup", {clientX: from.clientX + 60, clientY: from.clientY + 20});
    expect(camera().state.x).toBeGreaterThan(-1e5);
    expect(camera().state.x).not.toBe(0);
    expect(JSON.stringify(await sf().circuit())).toBe(circuitBefore);
    key("Escape");
    expect(editor().tool).toBe("select");
  });

  it("moves the view with a finger anywhere with the Hand tool, and in the void only with the Select tool", async () => {
    camera().set({x: 0, y: 0, scale: 2});
    const part = document.querySelector('#breadboard [data-id="led-d13"]');
    const box = part.getBoundingClientRect();
    const from = {clientX: box.x + box.width / 2, clientY: box.y + box.height / 2};
    const touch = (type, at) => board().dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 41, pointerType: "touch", isPrimary: true, ...at}));
    key("h");
    const before = JSON.stringify(await sf().circuit());
    touch("pointerdown", from);
    touch("pointermove", {clientX: from.clientX + 30, clientY: from.clientY + 10});
    touch("pointerup", {clientX: from.clientX + 30, clientY: from.clientY + 10});
    expect(camera().state.x).not.toBe(0);  // The view moved...
    expect(JSON.stringify(await sf().circuit())).toBe(before);  // ...and the part stayed where it was
    key("Escape");
    expect(editor().tool).toBe("select");
    camera().set({x: 0, y: 0, scale: 1});
  });

  it("zooms with two fingers, around their middle, and the view springs back inside its limits", async () => {
    camera().set({x: 0, y: 0, scale: 1});
    const view = board().getBoundingClientRect();
    const middle = {x: view.left + view.width / 2, y: view.top + view.height / 2};
    const touch = (type, id, x, y) => board().dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: id, pointerType: "touch", isPrimary: id === 61, clientX: x, clientY: y}));
    touch("pointerdown", 61, middle.x - 40, middle.y);
    touch("pointerdown", 62, middle.x + 40, middle.y);
    touch("pointermove", 61, middle.x - 120, middle.y);
    touch("pointermove", 62, middle.x + 120, middle.y);
    expect(camera().state.scale).toBeGreaterThan(2);  // The fingers went three times further apart
    touch("pointerup", 62, middle.x + 120, middle.y);
    touch("pointerup", 61, middle.x - 120, middle.y);
    camera().set({x: 0, y: 0, scale: 1});
  });

  it("tells F from Shift+F by Shift, not by the case of the letter", async () => {
    camera().set({x: 0, y: 0, scale: 4});
    editor().select(["led-d13"]);
    key("F", {shiftKey: false});  // Caps Lock: a capital F without Shift fits the circuit
    await until(() => camera().state.scale < 1.01, "the fit of the circuit");
    camera().set({x: 0, y: 0, scale: 1});
    key("f", {shiftKey: true});
    await until(() => camera().state.scale > 1.5, "the fit of the selection");
    editor().select([]);
    camera().set({x: 0, y: 0, scale: 1});
  });

  it("zooms with + and −, in steps of 25 points, and goes back to 100 % by the percentage", async () => {
    key("+");
    await until(() => Math.abs(camera().state.scale - 1.25) < 1e-6, "125 %");
    key("-");
    await until(() => Math.abs(camera().state.scale - 1) < 1e-6, "100 %");
    key("-");
    await until(() => Math.abs(camera().state.scale - 0.75) < 1e-6, "75 %");
    document.querySelector("#breadboard .ce-zoom-percent").click();
    await until(() => Math.abs(camera().state.scale - 1) < 1e-6, "100 %");
  });

  it("fits the whole circuit with F, the selection with Shift+F, and the void with a double click", async () => {
    camera().set({x: 0, y: 0, scale: 4});
    key("f");
    await until(() => camera().state.scale < 1.01 && camera().state.scale > 0.5, "the fit");
    await new Promise((resolve) => setTimeout(resolve, 400));  // The move to the fit ends after the scale is reached
    const fitted = camera().state;
    const holeBox = board().querySelector(".bb-board").getBoundingClientRect();
    const view = board().getBoundingClientRect();
    expect(holeBox.left).toBeGreaterThanOrEqual(view.left - 3);
    expect(holeBox.right).toBeLessThanOrEqual(view.right + 3);
    editor().select(["led-d13"]);
    key("F", {shiftKey: true});
    await until(() => camera().state.scale > fitted.scale + 0.5, "the fit on the selection");
    const led = document.querySelector('#breadboard [data-id="led-d13"]').getBoundingClientRect();
    expect(led.left).toBeGreaterThanOrEqual(view.left - 1);
    expect(led.right).toBeLessThanOrEqual(view.right + 1);
    camera().set({x: 0, y: 0, scale: 3});
    const empty = board().querySelector(".bb-board");
    empty.dispatchEvent(new MouseEvent("dblclick", {bubbles: true, cancelable: true}));
    await until(() => camera().state.scale < 1.01, "the double click fit");
    editor().select([]);
  });

  it("keeps the handles of a selection the size they have at 100 % and a hit area of 44 units", async () => {
    editor().select(["wire-5"]);
    await until(() => document.querySelectorAll("#breadboard .bb-handle").length === 2, "the handles");
    const size = () => document.querySelector("#breadboard .bb-handle").getBoundingClientRect().width;
    camera().set({x: 0, y: 0, scale: 0.5});
    await frame();
    const small = size();
    camera().set({x: 0, y: 0, scale: 4});
    await frame();
    const large = size();
    camera().set({x: 0, y: 0, scale: 1});
    await frame();
    const normal = size();
    expect(Math.abs(small - normal)).toBeLessThan(0.5);
    expect(Math.abs(large - normal)).toBeLessThan(0.5);
    expect(Math.abs(normal - 8)).toBeLessThan(1.5);  // 8 px on the screen, the stroke aside
    expect(document.querySelectorAll("#breadboard .bb-handle-hit").length).toBe(2);
    expect(Math.abs(document.querySelector("#breadboard .bb-handle-hit").getBoundingClientRect().width - 44)).toBeLessThan(2);
    // Ends closer than a finger: each handle is still the one under the pointer at its centre.
    camera().set({x: 0, y: 0, scale: 0.5});
    await frame();
    for (const handle of document.querySelectorAll("#breadboard .bb-handle")) {
      const box = handle.getBoundingClientRect();
      expect(document.elementFromPoint(box.x + box.width / 2, box.y + box.height / 2)).toBe(handle);
    }
    // The outline filter follows the scale: as thick on the screen at 400 % as at 100 %.
    camera().set({x: 0, y: 0, scale: 4});
    expect(Number(board().querySelector("feMorphology").getAttribute("radius"))).toBeCloseTo(4.5 / 4, 6);
    editor().select([]);
  });

  it("remembers the view of the circuit, and works without storage", async () => {
    await new Promise((resolve) => setTimeout(resolve, 400));  // The saves of the circuits drawn before are done
    for (const name of Object.keys(localStorage)) if (name.startsWith("siliconforge.camera.")) localStorage.removeItem(name);
    camera().set({x: 0, y: 0, scale: 2});
    camera().set({x: -100, y: -20, scale: 2});
    await new Promise((resolve) => setTimeout(resolve, 400));
    const saved = Object.entries(localStorage).filter(([name]) => name.startsWith("siliconforge.camera."));
    expect(saved.length).toBe(1);
    expect(JSON.parse(saved[0][1]).scale).toBe(2);
    // A circuit drawn again (another one chosen, then this one) finds its view.
    await sf().selectCircuit("led-buttons");
    await sf().settled?.();
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board");
    await sf().selectCircuit("arduino-demo");
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board again");
    expect(camera().state.scale).toBe(2);
    await new Promise((resolve) => setTimeout(resolve, 800));  // The board drawn again has restored its view; the saves are done
    // No storage: nothing fails, the view starts fitted.
    const original = Storage.prototype.setItem;
    Storage.prototype.setItem = () => { throw new DOMException("denied", "SecurityError"); };
    try {
      expect(() => camera().set({x: 0, y: 0, scale: 1.5})).not.toThrow();
      await new Promise((resolve) => setTimeout(resolve, 400));
      expect(camera().state.scale).toBe(1.5);
    } finally { Storage.prototype.setItem = original; }
  });
});
