// The layout of the window does not depend on what the board shows (the charter of #116: no permanent panel crops the board).
// At four window sizes, with 20 parts, with 200 parts of a wide board, with 20 of them selected, and with a bare board and its
// starters: the board keeps a height of its own (at least 45 % of the work area and 320 px), the instruments and the side
// column stay inside the window, the starters float over the board, the card of Save does not cover the tabs of the side
// column. A size is given to the page by its root element: the rules of the layout are in percentages of it, not in units of
// the window.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 90000;

describe("Circuit editor, layout of the window", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const $ = (id) => document.getElementById(id);
  const root = document.documentElement;
  const frame = () => new Promise((resolve) => requestAnimationFrame(resolve));
  const until = async (predicate, what, timeoutMs = 20000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const circuitText = (count) => {
    const components = [], wires = [];
    for (const row of ["a", "c", "h", "j"])
      for (let column = 40; column + 2 <= 400 && components.length < count; column += 4)
        components.push({id: `r-lay-${components.length}`, type: "resistor", at: {a: `${row}${column}`, b: `${row}${column + 2}`}, properties: {resistance: 220}});
    for (const [from, to] of [["b", "d"], ["g", "i"]])
      for (let column = 40; column <= 400 && wires.length < count * 1.5; column += 2) wires.push({from: `${from}${column}`, to: `${to}${column}`, color: "green"});
    return JSON.stringify({formatVersion: 1, name: "Layout", board: {type: "breadboard", columns: 400}, chip: {mcu: "atmega328p", column: 6}, components, wires});
  };
  const load = async (count) => {
    await sf().selectCircuit("arduino-demo");
    await until(() => !document.querySelector('#breadboard [data-id^="r-lay-"]'), "the demonstration circuit");
    await sf().loadCircuit("layout.json", circuitText(count));
    await until(() => document.querySelectorAll('#breadboard [data-id^="r-lay-"]').length >= count, `the ${count} parts`);
    await editor().settled();
  };
  const sizes = [[1110, 750], [1280, 960], [1024, 640], [1366, 768]];
  const sizeTo = async ([width, height]) => {
    root.style.cssText = `width: ${width}px; height: ${height}px; overflow: hidden;`;
    await frame();
    await frame();
  };
  const box = (selector) => document.querySelector(selector).getBoundingClientRect();
  // The heights the board took in each size: the same whatever the content.
  const heights = new Map();
  const check = async (label, [width, height]) => {
    if (width === 1110 && typeof webFrontCapture !== "undefined") await webFrontCapture.screenshot(`layout-${label.replace(/[^a-z0-9]+/gi, "-")}`);
    const work = box(".workspace"), board = box(".board"), instruments = box(".instruments"), side = box(".side");
    const minimum = Math.max(320, Math.round((work.height - 16) * 0.45)) - 1;
    expect(board.height).withContext(`${label}: the board is at least ${minimum} px high`).toBeGreaterThanOrEqual(minimum);
    expect(instruments.bottom - box(".device:not([hidden])").bottom).withContext(`${label}: no empty band under the instrument`).toBeLessThanOrEqual(14);
    const plate = box("#breadboard svg.breadboard");
    expect(plate.height).withContext(`${label}: the plate`).toBeGreaterThanOrEqual(minimum - 120);
    for (const [name, rect] of [["workspace", work], ["board", board], ["instruments", instruments], ["side column", side]]) {
      expect(rect.bottom).withContext(`${label}: the ${name} stays in the window`).toBeLessThanOrEqual(height + 0.5);
      expect(rect.right).withContext(`${label}: the ${name} stays in the window`).toBeLessThanOrEqual(width + 0.5);
    }
    expect(document.body.scrollHeight).withContext(`${label}: the page does not scroll`).toBeLessThanOrEqual(height + 1);
    if (width === 1110) {
      // A media query follows the real window, not the size given to the page: the rules of "max-width: 1200px" are applied by hand.
      const narrow = document.createElement("style");
      narrow.textContent = ".brand span, .appbar .firmware { display: none; } .appbar .circuit-title { max-width: 14ch; }";
      document.head.append(narrow);
      expect(box(".appbar").height).withContext(`${label}: the top bar keeps to one line`).toBeLessThan(60);
      narrow.remove();
    }
    // The charter: one line says what the next click does. A second one takes its height from the plate.
    expect(box("#breadboard .ce-help").height).withContext(`${label}: the help keeps to one line`).toBeLessThan(24);
    const key = `${width}x${height}`;
    if (!heights.has(key)) heights.set(key, board.height);
    expect(board.height).withContext(`${label}: the height of the board is the one of the other contents`).toBeCloseTo(heights.get(key), 0);
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board");
  });
  afterAll(() => { root.style.cssText = ""; });

  it("keeps the size of the board from one instrument to the next", async () => {
    const heightsByTab = ["scope", "supply", "generator", "load", "multimeter", "logic"].map((device) => {
      document.querySelector(`.device-bar [data-device="${device}"]`).click();
      return Math.round(box(".board").height);
    });
    expect(new Set(heightsByTab).size).withContext(heightsByTab.join(" ")).toBe(1);
  });

  for (const [count, selected] of [[20, 0], [200, 0], [200, 20]]) {
    it(`keeps the height of the board with ${count} parts${selected ? ` and ${selected} selected` : ""}`, async () => {
      await load(count);
      if (selected) expect(editor().select(Array.from({length: selected}, (_, index) => `r-lay-${index}`)).length).toBe(selected);
      for (const size of sizes) {
        await sizeTo(size);
        await check(`${count} parts${selected ? `, ${selected} selected` : ""}, ${size.join("x")}`, size);
      }
      editor().select([]);
    });
  }

  it("shows the starters over a bare board without changing its height", async () => {
    await sf().selectCircuit("arduino-demo");
    $("circuit-new").click();
    await until(() => editor().files.card?.querySelector("input[name=name]"), "the New card");
    const card = editor().files.card;
    card.querySelector("input[name=name]").value = "Bare";
    card.requestSubmit();
    await until(async () => (await sf().circuit())?.name === "Bare", "the bare circuit");
    await until(() => !editor().files.startersElement.hidden, "the starters");
    for (const size of sizes) {
      await sizeTo(size);
      await check(`bare board, ${size.join("x")}`, size);
      const starters = editor().files.startersElement.getBoundingClientRect(), board = box(".board");
      expect(starters.top).withContext(`${size.join("x")}: the starters are inside the board`).toBeGreaterThanOrEqual(board.top - 0.5);
      expect(starters.bottom).withContext(`${size.join("x")}: the starters are inside the board`).toBeLessThanOrEqual(board.bottom + 0.5);
    }
  });

  it("opens the card of Save without covering the tabs of the side column", async () => {
    for (const size of sizes) {
      await sizeTo(size);
      $("circuit-save").click();
      await until(() => editor().files.card, "the card");
      const card = editor().files.card.getBoundingClientRect(), tabs = box(".side-tabs");
      const covers = card.left < tabs.right && card.right > tabs.left && card.top < tabs.bottom && card.bottom > tabs.top;
      expect(covers).withContext(`${size.join("x")}: the card ${JSON.stringify(card)} and the tabs ${JSON.stringify(tabs)}`).toBe(false);
      document.activeElement?.dispatchEvent(new KeyboardEvent("keydown", {key: "Escape", bubbles: true}));
      await until(() => !editor().files.card, "the card closed");
    }
  });

  /** The `max-width` rules of a window of this width, applied whatever the window of the test; returns what undoes it. */
  const asWide = (width) => {
    const blocks = [...document.styleSheets].flatMap((sheet) => [...sheet.cssRules])
      .filter((rule) => rule instanceof CSSMediaRule && width <= Number(/max-width: (\d+)px/.exec(rule.media.mediaText)?.[1] ?? 0))
      .map((rule) => [rule, rule.media.mediaText]);
    for (const [rule] of blocks) rule.media.mediaText = "all";
    return () => { for (const [rule, text] of blocks) rule.media.mediaText = text; };
  };
  const floating = [".ce-tools", ".ce-history", ".ce-zoom", ".ce-dock", ".ce-inspector", ".ce-pill", ".ce-diag-count"];
  const meet = (a, b) => Math.min(a.right, b.right) - Math.max(a.left, b.left) > 0.5 && Math.min(a.bottom, b.bottom) - Math.max(a.top, b.top) > 0.5;
  /** The floating elements shown over the board, each with its box. */
  const shownFloating = () => floating.flatMap((name) => {
    const element = document.querySelector(`#breadboard ${name}`);
    if (!element || element.hidden || getComputedStyle(element).display === "none") return [];
    if (element.classList.contains("ce-dock-aside")) return [];  // Seen through, and the pointer passes
    const around = element.getBoundingClientRect();
    return around.width > 1 && around.height > 1 ? [[name, around]] : [];
  });

  /** What a part covers: its box, or for a wire the points along it (the box of a curve holds much it does not touch). */
  const boxesOf = (layer) => {
    const path = layer.classList.contains("bb-wire") ? (layer.matches("path") ? layer : layer.querySelector("path")) : null;
    if (!path) return [layer.getBoundingClientRect()];
    const matrix = path.getScreenCTM(), length = path.getTotalLength();
    const steps = Math.max(1, Math.ceil(length * Math.hypot(matrix.a, matrix.b) / 2));
    return Array.from({length: steps + 1}, (_, i) => {
      const at = path.getPointAtLength(length * i / steps).matrixTransform(matrix);
      return {left: at.x - 2, right: at.x + 2, top: at.y - 2, bottom: at.y + 2};
    });
  };

  // The charter and the recipe (#135): nothing floating covers the selection or another floating element, with the view
  // fitted to the circuit (a view zoomed or panned by hand puts parts wherever the user wants them).
  for (const name of ["arduino-demo", "atmega2560-demo"]) {
    it(`covers neither the selection nor each other with the floating elements of ${name}`, async () => {
      root.style.cssText = "";
      await sf().selectCircuit(name);
      await editor().settled();
      const circuit = await sf().circuit();
      await until(() => document.querySelector(`#breadboard [data-id="${circuit.components[0].id}"]`), name);
      const parts = circuit.components.map((component) => component.id);
      const wires = [...document.querySelectorAll("#breadboard .bb-wire[data-id]")].map((wire) => wire.dataset.id);
      const selections = [[], ...parts.map((id) => [id]), [":chip"], wires.slice(0, 1), parts.slice(0, 3)].filter((ids, i) => !i || ids.length);
      const covered = new Set();
      for (const [width, height] of [[720, 960], [1280, 960], [1920, 1080]]) {
        const restore = asWide(width);
        try {
          editor().select([]);
          await sizeTo([width, height]);
          for (const ids of selections) {
            expect(editor().select(ids).length).toBe(ids.length);
            window.dispatchEvent(new Event("resize"));  // The card of the inspector chooses its side
            await until(() => editor().inspector.visible === ids.length > 0, "the inspector");
            // The elements appear in 220 ms, moving: measured once there.
            await new Promise((resolve) => setTimeout(resolve, 260));
            await frame();
            const shown = shownFloating();
            expect(shown.length).withContext(`${width} px, ${ids}`).toBeGreaterThanOrEqual(4);
            for (let i = 0; i < shown.length; ++i)
              for (let j = i + 1; j < shown.length; ++j)
                if (meet(shown[i][1], shown[j][1])) covered.add(`${width} px, [${ids}]: ${shown[i][0]} over ${shown[j][0]}`);
            for (const id of ids) {
              const boxes = boxesOf(document.querySelector(id === ":chip" ? "#breadboard .bb-chip" : `#breadboard [data-id="${id}"]`));
              for (const [element, around] of shown) {
                // A selection wider than what is left beside the card has no side to give it: a board beside the plate.
                const host = document.getElementById("breadboard").getBoundingClientRect();
                if (element === ".ce-inspector" && width > 720 && boxes[0].width > host.width - 2 * (around.width + 12)) continue;
                if (boxes.some((box) => meet(box, around))) covered.add(`${width} px: ${element} over ${id}`);
              }
            }
          }
        } finally {
          editor().select([]);
          restore();
        }
      }
      expect([...covered]).toEqual([]);
    });
  }

  it("takes the dock out of the way of a group as the view moves, and gives it back", async () => {
    root.style.cssText = "";
    await sf().selectCircuit("arduino-demo");
    await editor().settled();
    await until(() => document.querySelector('#breadboard [data-id="r-d13"]'), "the board");
    const dock = document.querySelector("#breadboard .ce-dock");
    expect(editor().select(["r-d13", "led-d13"]).length).toBe(2);
    await until(() => editor().inspector.visible, "the inspector");
    editor().camera.fit();
    await frame();
    expect(dock.classList).not.toContain("ce-dock-aside");
    // The view moves the group under the dock, then back: nothing else tells the editor.
    const part = () => document.querySelector('#breadboard [data-id="r-d13"]').getBoundingClientRect();
    const middle = (box) => [box.left + box.width / 2, box.top + box.height / 2];
    const [x, y] = middle(part()), [dockX, dockY] = middle(dock.getBoundingClientRect());
    editor().camera.panBy(dockX - x, dockY - y);
    await until(() => dock.classList.contains("ce-dock-aside"), "the dock out of the way");
    // A drag under the dock hides it whole, see-through as it already is.
    dock.classList.add("ce-dock-hidden");
    await until(() => getComputedStyle(dock).opacity === "0", "the dock hidden by a drag");
    dock.classList.remove("ce-dock-hidden");
    editor().camera.fit();
    await until(() => !dock.classList.contains("ce-dock-aside"), "the dock back");
    // A window of another size moves the plate and the dock: the dock stays out of the way exactly when the group is under it.
    const under = () => ["r-d13", "led-d13"].some((id) => meet(document.querySelector(`#breadboard [data-id="${id}"]`).getBoundingClientRect(), dock.getBoundingClientRect()))
      || meet(document.querySelector("#breadboard .ce-pill").getBoundingClientRect(), dock.getBoundingClientRect());
    editor().camera.panBy(dockX - x, dockY - y);
    for (const size of [[1366, 768], [1024, 640], [1280, 960]]) {
      await sizeTo(size);
      await until(() => dock.classList.contains("ce-dock-aside") === under(), `the dock as the group is, at ${size.join("x")}`);
    }
    editor().select([]);
  });

  it("keeps the pill on the board and off the controls as the selection nears each edge", async () => {
    root.style.cssText = "";
    await sf().selectCircuit("arduino-demo");
    await editor().settled();
    await until(() => document.querySelector('#breadboard [data-id="r-d13"]'), "the board");
    editor().select(["r-d13"]);
    await until(() => editor().inspector.visible, "the inspector");
    editor().camera.fit();
    await frame();
    const part = () => document.querySelector('#breadboard [data-id="r-d13"]').getBoundingClientRect();
    const host = box("#breadboard"), zoom = box("#breadboard .ce-zoom");
    const targets = {top: [host.left + host.width / 2, host.top + 4], bottom: [host.left + host.width / 2, host.bottom - 12],
                     left: [host.left + 40, host.top + host.height / 2], "zoom controls": [zoom.left + zoom.width / 2, zoom.top + zoom.height + 8]};
    for (const [where, [x, y]] of Object.entries(targets)) {
      editor().camera.fit();
      await frame();
      const around = part();
      editor().camera.panBy(x - (around.left + around.width / 2), y - (around.top + around.height / 2));
      await frame();
      await frame();
      const pill = box("#breadboard .ce-pill");
      expect(pill.left >= host.left - 0.5 && pill.right <= host.right + 0.5 && pill.top >= host.top - 0.5 && pill.bottom <= host.bottom + 0.5)
        .withContext(`${where}: the pill ${JSON.stringify(pill)} is on the board ${JSON.stringify(host)}`).toBe(true);
      expect(meet(pill, box("#breadboard .ce-zoom"))).withContext(`${where}: over the zoom controls`).toBe(false);
    }
    editor().select([]);
    editor().camera.fit();
  });

  it("keeps the pill on the board when the selection is under the drawer of a narrow window", async () => {
    root.style.cssText = "";
    await sf().selectCircuit("arduino-demo");
    await editor().settled();
    await until(() => document.querySelector('#breadboard [data-id="r-d13"]'), "the board");
    const restore = asWide(720);
    try {
      await sizeTo([720, 960]);
      editor().select(["r-d13"]);
      await until(() => editor().inspector.visible, "the drawer");
      await new Promise((resolve) => setTimeout(resolve, 260));
      const drawer = () => document.querySelector("#breadboard .ce-inspector").getBoundingClientRect();
      const part = document.querySelector('#breadboard [data-id="r-d13"]').getBoundingClientRect();
      editor().camera.panBy(0, drawer().top + 60 - part.top);
      await frame();
      await frame();
      const pill = document.querySelector("#breadboard .ce-pill").getBoundingClientRect(), host = box("#breadboard");
      expect(pill.left).toBeGreaterThanOrEqual(host.left - 0.5);
      expect(pill.right).toBeLessThanOrEqual(host.right + 0.5);
      expect(meet(pill, drawer())).withContext("the pill is over the drawer").toBe(false);
    } finally {
      editor().select([]);
      editor().camera.fit();
      restore();
    }
  });
});
