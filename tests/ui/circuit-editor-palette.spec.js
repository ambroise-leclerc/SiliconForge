// The palette of the catalog (#125, ADR 0013): A and Ctrl+K open it, a search finds a part in three keystrokes, the list
// and the preview show it live, and the choice arms the part under the pointer as the dock does. The application starts
// on arduino-demo with blink.hex.
jasmine.getEnv().configure({random: false});

describe("Circuit editor, palette", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const palette = () => editor().palette;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const world = () => board().querySelector(".bb-world");
  const dialog = () => document.querySelector('#breadboard [role="dialog"].pal-panel');
  const field = () => dialog().querySelector(".pal-search");
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const key = (name, options = {}, target = document.body) => target.dispatchEvent(new KeyboardEvent("keydown", {key: name, bubbles: true, cancelable: true, ...options}));
  const type = (text) => { field().value = text; field().dispatchEvent(new Event("input", {bubbles: true})); };
  const screenOf = (spec) => {
    const rowY = {j: 78, i: 96, h: 114, g: 132, f: 150, e: 186, d: 204, c: 222, b: 240, a: 258};
    const [, row, column] = /^([a-j])(\d+)$/.exec(spec);
    const point = new DOMPoint(36 + (Number(column) - 1) * 18, rowY[row]).matrixTransform(world().getScreenCTM());
    return {clientX: point.x, clientY: point.y};
  };
  const pointer = (target, name, at) => target.dispatchEvent(new PointerEvent(name, {bubbles: true, cancelable: true, button: 0, pointerId: 5, ...at}));
  const errors = [];
  let catalog = null;

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board", 20000);
    catalog = await sf().catalog();
    const original = console.error;
    console.error = (...args) => { errors.push(args.join(" ")); original.apply(console, args); };
    window.addEventListener("error", (event) => errors.push(String(event.message)));
  }, 40000);

  it("searches without the DOM: abbreviations, accents, values, variants, and the order of the ranking", () => {
    const {search} = window.siliconForge.modules.PaletteSearch;
    const top = (query, count = 1) => search(catalog, query).slice(0, count);
    expect(top("ptm")[0].type).toBe("potentiometer");
    expect(top("resistance")[0].type).toBe("resistor");
    expect(top("résistance")[0].type).toBe("resistor");
    expect(top("RESISTANCE")[0].type).toBe("resistor");
    expect(top("hd44780", 2).map((result) => result.type).sort()).toEqual(["lcd1602", "lcd1602-i2c"]);
    const value = top("4k7")[0];
    expect(value.type).toBe("resistor");
    expect(value.properties).toEqual({resistance: 4700});
    expect(value.label).toBe("Resistor · 4.7 kΩ");
    expect(top("220")[0].properties).toEqual({resistance: 220});
    expect(top("10k")[0].properties).toEqual({resistance: 10000});
    const red = top("red led")[0];
    expect(red.type).toBe("led");
    expect(red.properties).toEqual({color: "red"});
    // The name before a keyword before the category before the description.
    const rank = search(catalog, "led").map((result) => result.type);
    expect(rank[0]).toBe("led");
    expect(search(catalog, "xyzzy")).toEqual([]);
    // The matching letters of the name are lit.
    expect(top("ptm")[0].marks.length).toBe(3);
    expect(top("pot")[0].marks).toEqual([0, 1, 2]);
    // An empty query lists the whole catalog, and the counters of the categories add up.
    expect(search(catalog, "").length).toBe(catalog.types.length);
    const rows = window.siliconForge.modules.PaletteSearch.countByCategory(catalog, search(catalog, ""));
    expect(rows[0].count).toBe(catalog.types.length);
    expect(rows.filter((row) => row.depth === 0 && row.id).reduce((sum, row) => sum + row.count, 0)).toBe(catalog.types.length);
  });

  it("opens with A, with the focus in the search field, and closes with Escape giving the focus back", async () => {
    const button = document.querySelector("#breadboard .ce-dock-catalog");
    expect(button.disabled).toBe(false);
    button.focus();
    key("a", {}, button);
    await until(() => dialog() && !dialog().closest("[hidden]"), "the palette");
    expect(dialog().getAttribute("role")).toBe("dialog");
    expect(dialog().getAttribute("aria-modal")).toBe("true");
    expect(document.activeElement).toBe(field());
    key("Escape", {}, field());
    await until(() => !palette().isOpen, "the palette closed");
    expect(document.activeElement).toBe(button);
    // Ctrl+K opens it too; Escape empties the search first, then closes.
    key("k", {ctrlKey: true});
    await until(() => palette().isOpen, "the palette");
    type("led");
    key("Escape", {}, field());
    expect(field().value).toBe("");
    expect(palette().isOpen).toBe(true);
    key("Escape", {}, field());
    expect(palette().isOpen).toBe(false);
  });

  it("types led, Enter, then a click on the board places an LED", async () => {
    key("a");
    await until(() => palette().isOpen, "the palette");
    type("led");
    expect(palette().rows[0]).toBe("led");
    expect(dialog().querySelector(".pal-row mark")).not.toBeNull();
    expect(field().getAttribute("aria-activedescendant")).toBe("pal-row-0");
    key("Enter", {}, field());
    await until(() => editor().armed, "the part armed");
    expect(palette().isOpen).toBe(false);
    const before = (await sf().circuit()).components.filter((part) => part.type === "led").length;
    const target = screenOf("h4");
    pointer(board(), "pointermove", target);
    await new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    pointer(board(), "pointerdown", target);
    pointer(board(), "pointerup", target);
    await until(async () => (await sf().circuit()).components.filter((part) => part.type === "led").length === before + 1, "the LED placed");
    editor().disarm();
    await editor().undo();
    await editor().settled();
  });

  it("arms for one place with Enter, and for several with Shift+Enter (Shift+click then keeps it armed)", async () => {
    const place = async (spec, shiftKey) => {
      const target = screenOf(spec);
      pointer(board(), "pointermove", target);
      await new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
      board().dispatchEvent(new PointerEvent("pointerdown", {bubbles: true, cancelable: true, button: 0, pointerId: 6, shiftKey, ...target}));
      board().dispatchEvent(new PointerEvent("pointerup", {bubbles: true, cancelable: true, button: 0, pointerId: 6, shiftKey, ...target}));
      await new Promise((resolve) => setTimeout(resolve, 300));
    };
    key("a");
    await until(() => palette().isOpen, "the palette");
    type("led");
    key("Enter", {}, field());
    await until(() => editor().armed, "armed");
    await place("h4", true);
    expect(editor().armed).toBe(false);
    await editor().undo();
    key("a");
    await until(() => palette().isOpen, "the palette again");
    type("led");
    key("Enter", {shiftKey: true}, field());
    await until(() => editor().armed, "armed for several");
    await place("h4", true);
    expect(editor().armed).toBe(true);
    editor().disarm();
    await editor().undo();
    await editor().settled();
  });

  it("runs through the whole list with the arrows, and the counters are exact with and without a search", async () => {
    key("a");
    await until(() => palette().isOpen, "the palette");
    const first = palette().active;
    key("ArrowDown", {}, field());
    expect(palette().active).not.toBe(first);
    key("ArrowUp", {}, field());
    expect(palette().active).toBe(first);
    const count = (id) => Number(dialog().querySelector(`.pal-category[data-category="${CSS.escape(id)}"] .pal-count`).textContent);
    expect(count("")).toBe(catalog.types.length);
    const inCategory = (id) => catalog.types.filter((entry) => entry.catalog.category === id || entry.catalog.category.startsWith(`${id}/`)).length;
    for (const category of catalog.categories) expect(count(category.id)).withContext(category.id).toBe(inCategory(category.id));
    type("led");
    const found = window.siliconForge.modules.PaletteSearch.search(catalog, "led");
    expect(count("")).toBe(found.length);
    expect(count("opto/leds")).toBe(found.filter((result) => catalog.types.find((entry) => entry.type === result.type).catalog.category === "opto/leds").length);
    // Tab passes from one category to the next.
    key("Tab", {}, field());
    expect(dialog().querySelector(".pal-category.current").dataset.category).not.toBe("");
    key("Escape", {}, field());
    key("Escape", {}, field());
  });

  it("draws the preview of every type without an error, and lists the circuit that uses the 7-segment display", async () => {
    const count = errors.length;
    const undrawn = [];
    key("a");
    await until(() => palette().isOpen, "the palette");
    for (const type of palette().rows) {
      key("ArrowDown", {}, field());
      expect(dialog().querySelector(".pal-title")).not.toBeNull();
      const drawn = await until(() => Boolean(dialog().querySelector(".pal-big")?.shadowRoot?.querySelector("svg")), `the preview of ${type}`, 3000).then(() => true, () => false);
      // A type that cannot be drawn would show the initials of its name: none may.
      if (!drawn || dialog().querySelector(".pal-big").shadowRoot.querySelector("[data-fallback], .bb-preview-fallback")) undrawn.push(type);
    }
    expect(errors.slice(count)).toEqual([]);
    expect(undrawn).toEqual([]);
    type("7-segment");
    await until(() => palette().active === "seven-segment", "the 7-segment display");
    await until(() => dialog().querySelector(".pal-used"), "the circuits that use it");
    expect(dialog().querySelector(".pal-used").textContent).toContain("seven-segment");
    key("Escape", {}, field());
    key("Escape", {}, field());
  }, 60000);

  it("animates the preview of the parts that light, switch or turn", async () => {
    const drawn = () => dialog().querySelector(".pal-big")?.shadowRoot?.querySelector("svg")?.outerHTML.replace(/bb-preview-glow-\d+/g, "glow");
    key("a");
    await until(() => palette().isOpen, "the palette");
    for (const [query, name] of [["led", "led"], ["rgb", "rgb-led"], ["7-segment", "seven-segment"], ["dip", "dip-switch-2"], ["keypad", "keypad-4x4"], ["servo", "servo"], ["relay", "relay-module"], ["ws2812", "ws2812-strip"]]) {
      type(query);
      await until(() => palette().active === name, name);
      await until(() => dialog().querySelector(".pal-title") && drawn(), `the preview of ${name}`);
      const first = drawn();
      if (!window.matchMedia("(prefers-reduced-motion: reduce)").matches) {
        await until(() => drawn() && drawn() !== first, `${name} moving`, 4000);
      }
    }
    key("Escape", {}, field());
    key("Escape", {}, field());
  }, 40000);

  it("reaches the variants, the circuits and the suggestions from the keyboard", async () => {
    key("a");
    await until(() => palette().isOpen, "the palette");
    type("resistor");
    await until(() => dialog().querySelector(".pal-preset"), "the variants");
    field().setSelectionRange(field().value.length, field().value.length);
    key("ArrowRight", {}, field());
    expect(document.activeElement.className).toBe("pal-preset");
    key("ArrowDown", {}, document.activeElement);
    expect(document.activeElement).toBe(field());
    key("ArrowUp", {}, field());
    key("ArrowRight", {}, field());
    expect(document.activeElement.className).toBe("pal-preset");
    key("ArrowLeft", {}, document.activeElement);
    expect(document.activeElement).toBe(field());
    type("xyzzy");
    field().setSelectionRange(5, 5);
    key("ArrowRight", {}, field());
    expect(document.activeElement.className).toBe("pal-near");
    key("Tab", {}, document.activeElement);
    expect(document.activeElement.className).toBe("pal-near");
    key("Escape", {}, document.activeElement);
    key("Escape", {}, field());
    expect(palette().isOpen).toBe(false);
  });

  it("answers a search without a result with a message and three suggestions", async () => {
    key("a");
    await until(() => palette().isOpen, "the palette");
    type("xyzzy");
    expect(dialog().querySelector(".pal-none").textContent).toContain("No component matches “xyzzy”.");
    expect(dialog().querySelectorAll(".pal-near").length).toBe(3);
    expect(dialog().querySelector(".pal-doc").getAttribute("href")).toContain("docs/CIRCUITS.md#ajouter-un-type-de-composant");
    key("Escape", {}, field());
    key("Escape", {}, field());
  });

  it("opens and searches within the budget with a catalog of 500 types", async () => {
    const original = await sf().catalog();
    const big = {categories: original.categories, types: []};
    for (let i = 0; i < 500; ++i) {
      const base = original.types[i % original.types.length];
      const type = {...structuredClone(base), type: `${base.type}-${i}`, name: `${base.name} ${i}`};
      delete type.catalog?.family;  // Each of the 500 is a row of its own, not the variant of a family
      big.types.push(type);
    }
    palette().useCatalog(big);
    // Each time includes the layout: what is on the screen, not only the elements made.
    const laidOut = () => dialog().querySelector(".pal-list").getBoundingClientRect();
    const painted = () => new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    const opening = performance.now();
    palette().open();
    await until(() => palette().isOpen && dialog().querySelectorAll(".pal-row").length > 0, "the rows");
    laidOut();
    const opened = performance.now() - opening;
    // The slowest of three keystrokes, each once the list before it is on the screen. Each is the median of three runs: one
    // interruption of a shared CI machine is not the time of the palette.
    const queries = ["r", "re", "res"], times = queries.map(() => []);
    for (let run = 0; run < 3; ++run) {
      type("");
      for (const [index, query] of queries.entries()) {
        await painted();
        const typing = performance.now();
        type(query);
        laidOut();
        times[index].push(performance.now() - typing);
      }
    }
    const typed = Math.max(...times.map((runs) => runs.sort((a, b) => a - b)[1]));
    console.log(`palette of 500 types: opened in ${opened.toFixed(0)} ms, a keystroke in ${typed.toFixed(0)} ms at worst`);
    // The 500 are listed, those in sight are built; the others come as the list is scrolled or the keyboard goes there.
    expect(dialog().querySelector(".pal-list").classList.contains("pal-windowed")).toBe(true);
    type("");
    expect(palette().rows.length).toBe(500);
    const built = () => dialog().querySelectorAll(".pal-row").length;
    expect(built()).toBeLessThan(500);
    const before = built();
    const list = dialog().querySelector(".pal-list");
    list.scrollTop = list.scrollHeight;
    await until(() => built() > before, "more rows as the list is scrolled");
    key("ArrowUp", {}, field());  // From the first row to the last
    expect(built()).toBe(500);
    expect(dialog().querySelector("#pal-row-499").getAttribute("aria-selected")).toBe("true");
    // A list taller than the rows built first has no scroll to ask for the others: it is filled until it overflows.
    type("");
    list.style.flex = "none";
    list.style.height = "3000px";
    await until(() => list.scrollHeight > list.clientHeight, "a tall list filled until it scrolls");
    expect(built()).toBeLessThan(500);
    list.style.flex = list.style.height = "";
    expect(opened).withContext("opening").toBeLessThanOrEqual(100);
    expect(typed).withContext("a keystroke").toBeLessThanOrEqual(16);
    expect(palette().rows.length).toBeGreaterThan(0);
    palette().close();
    palette().useCatalog(original);
  }, 30000);

  it("scrolls the categories: the wheel is theirs and not the board's, Tab keeps the current one in sight, the bar shows", async () => {
    const camera = editor().camera;
    const before = {...camera.state};
    camera.set({x: 0, y: 0, scale: 3});  // The board does not fit: over it, the wheel moves the view
    try {
      await palette().open();
      const column = dialog().querySelector(".pal-categories");
      const list = dialog().querySelector(".pal-list");
      const wheel = (target, more = {}) => {
        const event = new WheelEvent("wheel", {bubbles: true, cancelable: true, deltaY: 60, ...more});
        target.dispatchEvent(event);
        return event.defaultPrevented;
      };
      const view = JSON.stringify(camera.state);
      expect(column.scrollHeight).withContext("more categories than the column shows").toBeGreaterThan(column.clientHeight);
      expect(column.getBoundingClientRect().bottom).withContext("the column ends above the foot").toBeLessThanOrEqual(dialog().querySelector(".pal-foot").getBoundingClientRect().top + 1);
      expect(wheel(column.children[1])).withContext("the wheel left to the categories").toBe(false);
      expect(wheel(list.querySelector(".pal-row"))).withContext("the wheel left to the list").toBe(false);
      wheel(dialog().querySelector(".pal-head"));
      wheel(dialog().parentElement);
      wheel(column, {ctrlKey: true, deltaY: -100});
      expect(JSON.stringify(camera.state)).withContext("the view of the board").toBe(view);
      expect(column.offsetWidth - column.clientWidth).withContext("the width of the scroll bar, with the border").toBeGreaterThan(5);
      // Once around the categories with Tab: the current one is always whole in the column.
      const inSight = () => {
        const box = column.getBoundingClientRect(), item = column.querySelector(".current").getBoundingClientRect();
        return item.top >= box.top - 1 && item.bottom <= box.bottom + 1;
      };
      for (let step = 0; step < column.children.length; ++step) {
        key("Tab", {}, field());
        expect(inSight()).withContext(`Tab to ${column.querySelector(".current").dataset.category || "All"}`).toBe(true);
      }
      key("Tab", {shiftKey: true}, field());  // From All to the last one
      expect(inSight()).withContext("Shift+Tab to the last category").toBe(true);
      expect(column.scrollTop).toBeGreaterThan(0);
      palette().close();
      wheel(board());
      expect(JSON.stringify(camera.state)).withContext("the wheel over the board, the palette closed").not.toBe(view);
    } finally {
      palette().close();
      camera.set(before);
    }
  }, 30000);

  it("is captured in both themes", async () => {
    const theme = document.documentElement.dataset.theme;
    await palette().open();
    type("");
    try {
      for (const shown of ["dark", "light"]) {
        document.documentElement.dataset.theme = shown;
        await new Promise((resolve) => setTimeout(resolve, 600));  // The thumbnails and the preview are drawn
        expect(dialog().querySelectorAll(".pal-row").length).toBeGreaterThan(20);
        if (window.webFrontCapture) await webFrontCapture.screenshot(`palette-${shown}`);
      }
    } finally {
      palette().close();
      if (theme === undefined) delete document.documentElement.dataset.theme; else document.documentElement.dataset.theme = theme;
    }
  }, 30000);

  it("exposes open, close, search and choose", async () => {
    for (const name of ["open", "close", "search", "choose"]) expect(typeof palette()[name]).toBe("function");
    const results = await palette().search("4k7");
    expect(results[0].properties).toEqual({resistance: 4700});
    await palette().choose("resistor", {resistance: 4700});
    await until(() => editor().armed, "the resistor armed");
    editor().disarm();
  });
});
