// The component catalog of the editor (ADR 0013, decision 9): siliconForge.catalog() serves the categories of
// components/catalog.json and every type of components/, and SiliconForge.components.preview draws each type with its
// own rendering module on its reference placement. Images: build/tests/webfront-jasmine/UI-Catalog/captures/catalog-*.png,
// one per theme.
jasmine.getEnv().configure({random: false});

describe("Catalog", () => {
  const sf = () => window.siliconForge;
  const components = () => window.SiliconForge.components;
  const settle = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
  // What the page reports while a spec runs: console errors and warnings, uncaught errors and rejections.
  let problems = [];
  const original = {error: console.error, warn: console.warn};
  const uncaught = (event) => problems.push(`uncaught: ${event.message ?? event.reason}`);

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
  }, 30000);

  beforeEach(() => {
    problems = [];
    console.error = (...args) => { problems.push(`error: ${args.join(" ")}`); original.error.apply(console, args); };
    console.warn = (...args) => { problems.push(`warning: ${args.join(" ")}`); original.warn.apply(console, args); };
    window.addEventListener("error", uncaught);
    window.addEventListener("unhandledrejection", uncaught);
  });

  afterEach(() => {
    console.error = original.error;
    console.warn = original.warn;
    window.removeEventListener("error", uncaught);
    window.removeEventListener("unhandledrejection", uncaught);
  });

  it("serves the categories and every type, filed, sorted and fetched once", async () => {
    const catalog = await sf().catalog();
    expect(catalog.categories.map((category) => category.id))
      .toEqual(["passives", "opto", "semiconductors", "inputs", "outputs", "boards", "logic", "communication", "connections", "instruments"]);
    expect(catalog.categories[0].subcategories.map((category) => category.id)).toEqual(["resistors", "capacitors", "others"]);
    expect(catalog.categories.every((category) => category.label && category.description)).toBe(true);
    expect(new Set(catalog.types.map((type) => type.type)).size).toBe(catalog.types.length);
    expect(catalog.types.map((type) => type.type)).toEqual(jasmine.arrayContaining(["wire", "resistor", "led", "capacitor", "lcd1602", "multimeter"]));
    expect(catalog.types.filter((type) => type.catalog.category === "uncategorized")).toEqual([]);
    expect(catalog.types[0].type).toBe("resistor");
    const led = catalog.types.find((type) => type.type === "led");
    expect(led.catalog.placement).toEqual({anode: "f1", cathode: "f2"});
    expect(led.catalog.presets.map((preset) => preset.properties.color)).toEqual(["red", "green", "yellow", "blue"]);
    expect(led.properties.color.default).toBe("red");
    expect(led.footprint.kind).toBe("span");
    expect(led.terminals.map((terminal) => terminal.name)).toEqual(["anode", "cathode"]);
    const common = catalog.types.filter((type) => type.catalog.common).sort((a, b) => a.catalog.common - b.catalog.common);
    expect(common.map((type) => type.type)).toEqual(["wire", "resistor", "led", "push-button", "potentiometer"]);
    expect(await sf().catalog()).toBe(catalog);
    expect(problems).toEqual([]);
  });

  it("draws a preview of every type, of a size of its own, without a console error", async () => {
    const {types} = await sf().catalog();
    const gallery = document.createElement("div");
    document.body.append(gallery);
    try {
      for (const {type, name} of types) {
        const svg = await components().preview(type);
        gallery.append(svg);
        expect(svg.tagName.toLowerCase()).withContext(type).toBe("svg");
        expect(svg.dataset.fallback).withContext(type).toBeUndefined();
        expect(svg.getAttribute("aria-label")).withContext(type).toBe(name);
        expect(Number(svg.getAttribute("width"))).withContext(type).toBeGreaterThan(8);
        expect(Number(svg.getAttribute("height"))).withContext(type).toBeGreaterThan(8);
        const box = svg.getBoundingClientRect();
        expect(box.width * box.height).withContext(type).toBeGreaterThan(0);
        expect(svg.querySelector(`[data-type="${type}"]`).childElementCount).withContext(type).toBeGreaterThan(0);
        expect(svg.querySelector("[tabindex]")).withContext(type).toBeNull();
      }
      await settle(600);  // Past the first tick of the timers of a module (the blink of the LCD)
    } finally {
      gallery.remove();
    }
    expect(problems).toEqual([]);
  });

  it("shows the state and the properties it is given", async () => {
    const dark = await components().preview("led", {}, {state: {brightness: 0}});
    const lit = await components().preview("led", {}, {state: {brightness: 1}});
    expect(lit.outerHTML).not.toEqual(dark.outerHTML);
    expect(lit.querySelector(".bb-led").dataset.level).toBe("1.00");
    expect(dark.querySelector(".bb-led").dataset.level).toBe("0.00");
    const blue = await components().preview("led", {color: "blue"});
    expect(blue.querySelector(".bb-led-lens").getAttribute("fill")).toBe("#3d8bff");
    const resistor = await components().preview("resistor", {resistance: 10000});
    expect(resistor.querySelector(".bb-resistor > title").textContent).toContain("10 kΩ");
    expect(problems).toEqual([]);
  });

  it("draws the holes of the board under a preview, for scale", async () => {
    const plain = await components().preview("resistor");
    const svg = await components().preview("resistor", {}, {holes: true});
    expect(plain.querySelector(".bb-preview-holes")).toBeNull();
    const holes = svg.querySelectorAll(".bb-preview-holes rect");
    expect(holes.length).toBeGreaterThanOrEqual(6);  // h1 to h6 at least, under the leads
    expect(svg.querySelector(".bb-preview-holes").nextElementSibling.dataset.type).toBe("resistor");  // Under the component
    document.body.append(svg);
    try {
      const edge = getComputedStyle(document.documentElement).getPropertyValue("--panel-edge").trim();
      const probe = document.createElement("div");
      probe.style.color = edge;
      document.body.append(probe);
      expect(getComputedStyle(holes[0]).fill).toBe(getComputedStyle(probe).color);
      probe.remove();
    } finally {
      svg.remove();
    }
    expect(problems).toEqual([]);
  });

  it("falls back to the initials of the type when it cannot be drawn, with a warning", async () => {
    const crystal = await components().load("crystal");
    components().define("crystal", {create() { throw new Error("broken on purpose"); }});
    let broken;
    try {
      broken = await components().preview("crystal");
    } finally {
      components().define("crystal", crystal);
    }
    expect(broken.dataset.fallback).toBe("true");
    expect(broken.querySelector("text").textContent).toBe("C");
    expect(broken.getAttribute("aria-label")).toBe("Crystal");
    expect(Number(broken.getAttribute("width"))).toBeGreaterThan(0);
    const unknown = await components().preview("flux-capacitor");
    expect(unknown.dataset.fallback).toBe("true");
    expect(unknown.querySelector("text").textContent).toBe("FC");
    expect(problems.length).toBe(2);
    expect(problems[0]).toContain('preview("crystal"): broken on purpose');
    expect(problems[1]).toContain('preview("flux-capacitor")');
    expect((await components().preview("crystal")).dataset.fallback).toBeUndefined();
  });

  it("shows every preview in both themes", async () => {
    const {types} = await sf().catalog();
    const sheet = document.createElement("div");
    sheet.style.cssText = "position: fixed; inset: 0; z-index: 1000; overflow: auto; padding: 16px; display: flex; flex-wrap: wrap;"
      + " gap: 12px; align-content: flex-start; background: var(--bg); color: var(--text); font: 12px var(--sans)";
    for (const {type, name} of types) {
      const cell = document.createElement("figure");
      cell.style.cssText = "margin: 0; padding: 8px; display: grid; justify-items: center; gap: 6px; border: 1px solid var(--panel-edge);"
        + " border-radius: 10px; background: var(--panel)";
      const svg = await components().preview(type, {}, {holes: true, state: type === "led" ? {brightness: 1} : undefined});
      const scale = Math.min(1, 150 / Number(svg.getAttribute("width")), 110 / Number(svg.getAttribute("height")));
      svg.setAttribute("width", Number(svg.getAttribute("width")) * scale);
      svg.setAttribute("height", Number(svg.getAttribute("height")) * scale);
      const caption = document.createElement("figcaption");
      caption.textContent = name;
      cell.append(svg, caption);
      sheet.append(cell);
    }
    document.body.append(sheet);
    const theme = document.documentElement.dataset.theme;
    try {
      for (const shown of ["dark", "light"]) {
        document.documentElement.dataset.theme = shown;
        await settle(300);
        expect(sheet.querySelectorAll("svg.bb-preview:not([data-fallback])").length).toBe(types.length);
        if (window.webFrontCapture) await webFrontCapture.screenshot(`catalog-${shown}`);
      }
    } finally {
      sheet.remove();
      if (theme === undefined) delete document.documentElement.dataset.theme; else document.documentElement.dataset.theme = theme;
    }
    expect(problems).toEqual([]);
  }, 30000);
});
