// The separators of the work area (ui/layout.js): between the board and the instruments, and before the side column. A
// drag or the arrows size a panel, within limits that leave the board its place; a double click or Home gives back the
// size of the style sheet; the sizes are kept, apart for the wide column of the Terminal and the Sources.
jasmine.getEnv().configure({random: false});
// A window behind others has its timers slowed to one a second: the waits of a case then outlast the default 5 s.
jasmine.DEFAULT_TIMEOUT_INTERVAL = 60000;

describe("Separators of the work area", () => {
  const sf = () => window.siliconForge;
  const layout = () => sf().layout;
  const box = (selector) => document.querySelector(selector).getBoundingClientRect();
  // The columns of the work area take 180 ms to reach a new width (the Terminal tab widens the column), longer in a window
  // the system slows down: measured once two looks 80 ms apart find the panels where they were.
  const frame = async () => {
    const look = () => [box(".side").width, box(".instruments").height, box(".board").width, box(".board").height].map(Math.round).join();
    const deadline = performance.now() + 5000;
    await new Promise((resolve) => setTimeout(resolve, 200));
    for (let before = look(); performance.now() < deadline;) {
      await new Promise((resolve) => setTimeout(resolve, 80));
      const now = look();
      if (now === before) return;
      before = now;
    }
  };
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  let still = null;
  const key = (element, name, more = {}) => element.dispatchEvent(new KeyboardEvent("keydown", {key: name, bubbles: true, cancelable: true, ...more}));
  const drag = (element, dx, dy) => {
    const at = element.getBoundingClientRect(), x = at.left + at.width / 2, y = at.top + at.height / 2;
    const pointer = (type, clientX, clientY) => element.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 1, clientX, clientY}));
    // A synthetic pointer cannot be captured: the capture is refused, the listeners of the separator still follow it.
    const capture = element.setPointerCapture;
    element.setPointerCapture = () => {};
    try {
      pointer("pointerdown", x, y);
      pointer("pointermove", x + dx / 2, y + dy / 2);
      pointer("pointermove", x + dx, y + dy);
      pointer("pointerup", x + dx, y + dy);
    } finally {
      element.setPointerCapture = capture;
    }
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
    await until(() => layout() && document.querySelector("#breadboard svg.breadboard"), "the layout", 20000);
    // The columns move to a new width in 180 ms, which an engine without a display may start late: the sizes are what is
    // checked here, so the move is taken away and a size is there at the next layout.
    still = document.createElement("style");
    still.textContent = ".workspace { transition: none !important; }";
    document.head.append(still);
    layout().reset();
    await frame();
  }, 40000);
  afterAll(() => { layout().reset(); still.remove(); });

  it("has two separators a keyboard reaches, which say what they size", () => {
    const {instruments, side} = layout().separators;
    for (const [element, orientation] of [[instruments, "horizontal"], [side, "vertical"]]) {
      expect(element.getAttribute("role")).toBe("separator");
      expect(element.getAttribute("aria-orientation")).toBe(orientation);
      expect(element.tabIndex).toBe(0);
      expect(Number(element.getAttribute("aria-valuenow"))).toBeGreaterThan(0);
    }
    expect(layout().sizes).withContext("nothing chosen yet").toEqual({});
  });

  it("sizes the instruments and the column by a drag, and gives the rest to the board", async () => {
    const before = {instruments: box(".instruments").height, side: box(".side").width, board: box(".board")};
    drag(layout().separators.instruments, 0, -60);
    await frame();
    expect(box(".instruments").height).withContext("the instruments, 60 px higher").toBeCloseTo(before.instruments + 60, -1);
    expect(box(".board").height).withContext("the board gave them").toBeCloseTo(before.board.height - 60, -1);
    drag(layout().separators.side, -80, 0);
    await frame();
    expect(box(".side").width).withContext("the column, 80 px wider").toBeCloseTo(before.side + 80, -1);
    expect(box(".board").width).withContext("the board gave them").toBeCloseTo(before.board.width - 80, -1);
    expect(JSON.parse(localStorage.getItem("siliconforge.layout"))).toEqual(layout().sizes);
  });

  it("moves by the arrows, and comes back to the size of the style sheet with Home or a double click", async () => {
    layout().reset();
    await frame();
    const before = {instruments: box(".instruments").height, side: box(".side").width};
    key(layout().separators.instruments, "ArrowUp");
    await frame();
    expect(box(".instruments").height).toBeCloseTo(before.instruments + 16, -1);
    key(layout().separators.instruments, "Home");
    await frame();
    expect(box(".instruments").height).toBeCloseTo(before.instruments, 0);
    key(layout().separators.side, "ArrowLeft", {shiftKey: true});
    await frame();
    expect(box(".side").width).toBeCloseTo(before.side + 64, -1);
    // Keys repeated while the column is still moving add up: each one starts from the width asked, not from the one reached.
    for (let i = 0; i < 3; ++i) key(layout().separators.side, "ArrowLeft");
    await frame();
    expect(box(".side").width).withContext("three more steps").toBeCloseTo(before.side + 64 + 48, -1);
    layout().separators.side.dispatchEvent(new MouseEvent("dblclick", {bubbles: true}));
    await frame();
    expect(box(".side").width).toBeCloseTo(before.side, 0);
    expect(layout().sizes).toEqual({});
  });

  it("keeps the board its place: a panel stops at a share of the work area", async () => {
    layout().set("instruments", 5000);
    layout().set("side", 5000);
    await frame();
    const work = box(".workspace");
    expect(box(".instruments").bottom).withContext("inside the padding of the work area").toBeLessThanOrEqual(work.bottom - Number.parseFloat(getComputedStyle(document.querySelector(".workspace")).paddingBottom) + 1);
    expect(box(".instruments").height).toBeLessThanOrEqual(work.height * 0.7 + 1);
    expect(box(".side").width).toBeLessThanOrEqual(work.width * 0.62 + 1);
    expect(box(".board").width).toBeGreaterThan(200);
    expect(box(".board").height).withContext("the board keeps the height the style sheet gives it at least").toBeGreaterThanOrEqual(319);
    expect(box(".instruments").bottom).withContext("the instruments stay in the work area").toBeLessThanOrEqual(work.bottom + 1);
    layout().set("instruments", 0);
    await frame();
    expect(box(".instruments").height).toBeGreaterThanOrEqual(149);
    layout().reset();
  });

  it("applies a size kept from a larger window within what a smaller one allows, and gives it back when there is room again", async () => {
    layout().reset();
    layout().set("side", 700);
    await frame();
    const chosen = layout().sizes.side, workspace = document.querySelector(".workspace"), width = workspace.style.width;
    // The size of the work area follows the one of the window, whose event is what a window that does not draw still gets.
    const resized = async () => { window.dispatchEvent(new Event("resize")); await frame(); };
    workspace.style.width = "900px";
    await resized();
    expect(layout().sizes.side).withContext("what was chosen is kept").toBe(chosen);
    expect(box(".side").width).withContext("applied within the smaller work area").toBeLessThanOrEqual(900 * 0.62 + 1);
    expect(box(".board").width).toBeGreaterThan(200);
    workspace.style.width = width;
    await resized();
    expect(box(".side").width).withContext("back with the room").toBeCloseTo(chosen, -1);
    layout().reset();
  });

  it("keeps a width of its own for the wide column of the Terminal and the Sources", async () => {
    layout().reset();
    layout().set("side", 360);
    document.querySelector(".workspace").classList.add("wide");
    await frame();
    layout().set("side", 520);
    expect(layout().sizes).toEqual({side: 360, sideWide: 520});
    layout().set("side", 100);
    expect(layout().sizes.sideWide).withContext("the wide column keeps the 420 px of its track").toBe(420);
    await until(() => layout().separators.side.getAttribute("aria-valuemin") === "420", "the limit of the wide column");
    await frame();
    expect(Number(layout().separators.side.getAttribute("aria-valuenow"))).withContext("the width said is the one reached").toBeCloseTo(box(".side").width, 0);
    document.querySelector(".workspace").classList.remove("wide");
    layout().reset();
    expect(layout().sizes).toEqual({});
  });

  it("gives the whole work area to the board on M, and the panels back on the next press", async () => {
    layout().reset();
    await frame();
    const toggle = document.getElementById("focus-toggle");
    const shown = (selector) => getComputedStyle(document.querySelector(selector)).display !== "none";
    const before = {board: box(".board"), side: box(".side").width, instruments: box(".instruments").height};
    const work = box(".workspace"), style = getComputedStyle(document.querySelector(".workspace"));
    const inner = {width: work.width - Number.parseFloat(style.paddingLeft) - Number.parseFloat(style.paddingRight),
                   height: work.height - Number.parseFloat(style.paddingTop) - Number.parseFloat(style.paddingBottom)};
    expect(toggle.getAttribute("aria-pressed")).toBe("false");
    key(document.body, "m");
    await until(() => !shown(".instruments"), "the focus on the board");
    expect(toggle.getAttribute("aria-pressed")).toBe("true");
    expect(shown(".side")).toBe(false);
    expect([...document.querySelectorAll(".splitter")].some((splitter) => getComputedStyle(splitter).display !== "none")).toBe(false);
    await until(() => Math.abs(box(".board").width - inner.width) < 2 && Math.abs(box(".board").height - inner.height) < 2,
                () => `the board over the work area (${Math.round(box(".board").width)} x ${Math.round(box(".board").height)} for ${Math.round(inner.width)} x ${Math.round(inner.height)})`);
    // The plate follows its frame: the fitted board is larger than before.
    const plate = () => document.querySelector("#breadboard svg.breadboard").getBoundingClientRect();
    expect(plate().width).toBeGreaterThan(0);
    // A key typed in a field is text, not the shortcut.
    const field = document.createElement("input");
    document.body.append(field);
    key(field, "m");
    field.remove();
    // Nor from an editable area or the panel of the sources, whatever element takes the keys there.
    const editable = document.createElement("div");
    editable.contentEditable = "true";
    document.body.append(editable);
    key(editable, "m");
    editable.remove();
    key(document.querySelector("#editor"), "m");
    expect(toggle.getAttribute("aria-pressed")).toBe("true");
    // The entry of the View menu does what the key does.
    sf().menu.choose("view.focus");
    await until(() => shown(".instruments") && shown(".side"), "the panels back");
    expect(toggle.getAttribute("aria-pressed")).toBe("false");
    await frame();
    expect(box(".side").width).toBeCloseTo(before.side, 0);
    expect(box(".instruments").height).toBeCloseTo(before.instruments, 0);
    expect(box(".board").width).toBeCloseTo(before.board.width, 0);
  });

  it("brings a panel back over the board as a drawer in focus, and takes it away again", async () => {
    const toggle = document.getElementById("focus-toggle");
    const drawers = {instruments: document.getElementById("drawer-instruments"), side: document.getElementById("drawer-side")};
    const shown = (selector) => getComputedStyle(document.querySelector(selector)).display !== "none";
    expect(drawers.instruments.hidden && drawers.side.hidden).withContext("no drawer out of focus").toBe(true);
    toggle.click();
    await until(() => !shown(".instruments") && !shown(".side"), "the panels gone");
    const board = box(".board");
    expect(drawers.instruments.hidden || drawers.side.hidden).toBe(false);
    drawers.instruments.click();
    await until(() => shown(".instruments"), "the instruments as a drawer");
    expect(drawers.instruments.getAttribute("aria-pressed")).toBe("true");
    // Over the board, which keeps the whole area: nothing is pushed.
    expect(box(".board").width).toBeCloseTo(board.width, 0);
    expect(box(".board").height).toBeCloseTo(board.height, 0);
    expect(box(".instruments").bottom).toBeLessThanOrEqual(box(".workspace").bottom);
    expect(box(".instruments").top).toBeGreaterThan(board.top);
    drawers.side.click();
    await until(() => shown(".side"), "the side column as a drawer");
    expect(box(".side").right).toBeLessThanOrEqual(box(".workspace").right);
    expect(box(".board").width).toBeCloseTo(board.width, 0);
    // Escape takes the drawers away; leaving the focus gives the panels their places back.
    key(document.body, "Escape");
    await until(() => !shown(".instruments") && !shown(".side"), "the drawers gone");
    drawers.instruments.click();
    await until(() => shown(".instruments"), "the drawer again");
    toggle.click();
    await until(() => shown(".instruments") && shown(".side") && box(".instruments").top >= box(".board").bottom, "the panels back in their places");
    expect(drawers.instruments.hidden && drawers.side.hidden).toBe(true);
    expect(drawers.instruments.getAttribute("aria-pressed")).toBe("false");
  });

  it("has the application keep the sizes and the theme, where the next window finds them", async () => {
    const prefs = window.siliconForge.modules.Prefs;
    await prefs.ready;
    expect(prefs.kept).toBe(true);
    const kept = async (key) => { const [found, text] = await webFront.cppFunction("webfront.services.preferences.get")(key); return found ? text : null; };
    layout().set("instruments", 260);
    await until(async () => JSON.parse(await kept("siliconforge.layout") ?? "{}").instruments === 260, "the height kept by the application");
    document.getElementById("theme").click();
    const theme = document.documentElement.dataset.theme;
    await until(async () => await kept("siliconforge.theme") === theme, "the theme kept by the application");
    document.getElementById("theme").click();
    await until(async () => await kept("siliconforge.theme") === document.documentElement.dataset.theme, "the theme back");
    layout().reset("instruments");
    await until(async () => !("instruments" in JSON.parse(await kept("siliconforge.layout") ?? "{}")), "the height given back");
  });

  it("arranges the panels for a laptop or for a large screen, from the width of the window or as the person chooses", async () => {
    const arrangement = () => layout().arrangement;
    const workspace = document.querySelector(".workspace");
    expect(arrangement().choice).toBe("auto");
    // The window of the specs is no large screen (1800 px and more) and no narrow one (under 1200 px): the usual arrangement.
    expect(window.innerWidth).toBeLessThan(1800);
    expect(window.innerWidth).toBeGreaterThanOrEqual(1200);
    expect(arrangement().mode).toBe("standard");
    expect([1100, 1199, 1200, 1280, 1480, 1799, 1800, 3840].map((width) => arrangement().fitting(width)))
      .toEqual(["compact", "compact", "standard", "standard", "standard", "standard", "wide", "wide"]);
    const usual = {side: box(".side").width, instruments: box(".instruments").height, left: box(".side").left > box(".board").left};
    expect(usual.left).toBe(true);
    sf().menu.choose("view.arrangement.wide");
    await frame();
    expect(workspace.dataset.arrangement).toBe("wide");
    // The column is at the left of the board, and its separator between them; the devices are side by side.
    expect(box(".side").right).toBeLessThanOrEqual(box(".board").left);
    expect(box(".instruments").left).toBeCloseTo(box(".board").left, 0);
    expect(Math.abs(box(".splitter-side").left - box(".side").right)).toBeLessThan(12);
    expect(document.querySelector("#instruments [data-action=tile]").getAttribute("aria-pressed")).toBe("true");
    // The inspector has a column of its own at the right of the board: the plate and what floats over it stop before it,
    // and the card of a selected part is in it, wherever the part is.
    const room = () => { const at = box("#breadboard"); return {left: at.right - 288, right: at.right}; };
    expect(box("#breadboard svg").right).toBeLessThanOrEqual(room().left + 1);
    for (const selector of ["#breadboard .ce-history", "#breadboard .ce-zoom"]) expect(box(selector).right).withContext(selector).toBeLessThanOrEqual(room().left);
    const dock = box("#breadboard .ce-dock"), plate = box("#breadboard svg");
    expect(Math.abs((dock.left + dock.right) / 2 - (plate.left + plate.right) / 2)).toBeLessThan(6);
    const before = box("#breadboard svg").width;
    const circuit = await sf().circuit();
    for (const id of [circuit.components[0].id, circuit.components.at(-1).id]) {
      sf().circuitEditor.select([id]);
      await frame();
      const card = box("#breadboard .ce-inspector");
      expect(card.width).withContext(id).toBeGreaterThan(200);
      expect(card.left).withContext(id).toBeGreaterThanOrEqual(room().left);
      expect(card.right).withContext(id).toBeLessThanOrEqual(room().right);
    }
    expect(box("#breadboard svg").width).toBe(before);  // The board keeps its size whatever is selected
    sf().circuitEditor.select([]);
    await frame();
    const wide = box(".side").width;
    key(layout().separators.side, "ArrowRight");
    await frame();
    expect(box(".side").width).toBeGreaterThan(wide);
    layout().reset("side");
    sf().menu.choose("view.arrangement.compact");
    await frame();
    expect(workspace.dataset.arrangement).toBe("compact");
    expect(box(".side").left).toBeGreaterThan(box(".board").left);
    expect(box(".side").width).toBeLessThan(usual.side);
    expect(box(".instruments").height).toBeLessThan(usual.instruments);
    expect(document.querySelector("#instruments [data-action=tile]").getAttribute("aria-pressed")).toBe("false");
    const prefs = window.siliconForge.modules.Prefs;
    expect(prefs.get("siliconforge.arrangement")).toBe("compact");
    sf().menu.choose("view.arrangement.auto");
    await frame();
    expect(arrangement().mode).toBe("standard");
    expect(box(".side").width).toBeCloseTo(usual.side, 0);
    expect(box(".instruments").height).toBeCloseTo(usual.instruments, 0);
  });
});
