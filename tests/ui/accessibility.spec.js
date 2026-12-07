// What the audit of #135 left open (#200): the size of the pointer targets, with a mouse and with a finger, and the contrast
// of the text drawn in SVG (board, parts, instruments, pinout), in both themes.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 90000;

describe("Accessibility of the window", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const until = async (predicate, what, timeoutMs = 20000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const settle = () => new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  const click = (selector) => document.querySelector(selector)?.click();

  // Targets -------------------------------------------------------------------------------------------------------
  const controls = "button, a[href], summary, input, select, textarea, label.button, [role=button], [role=tab], [role=switch]";
  /** What a press lands on: a box or a radio inside its label is pressed anywhere on the label. */
  const targetOf = (element) => element.matches("input[type=checkbox], input[type=radio]") ? element.closest("label") ?? element : element;
  const visible = (element) => {
    const style = getComputedStyle(element);
    const box = element.getBoundingClientRect();
    return box.width > 1 && box.height > 1 && style.visibility !== "hidden" && style.display !== "none" && !element.closest("[hidden], [inert]");
  };
  /** The controls drawn now and smaller than `size`, as one line each. Those of the board are SVG shapes, zoomed with it. */
  const small = (size) => [...document.querySelectorAll(controls)]
    .filter((element) => element.type !== "file" && !element.closest("svg, .xterm, .visually-hidden"))
    .map(targetOf).filter(visible)
    .flatMap((element) => {
      const {width, height} = element.getBoundingClientRect();
      if (width >= size - 0.5 && height >= size - 0.5) return [];
      const name = element.id ? `#${element.id}` : `${element.localName}.${[...element.classList].join(".")}`;
      return [`${name} "${(element.getAttribute("aria-label") ?? element.textContent).trim().slice(0, 24)}" ${width.toFixed(0)}x${height.toFixed(0)}`];
    });

  /** Each part of the window that has controls of its own, one after the other. */
  const surfaces = [
    ["the breadboard and its inspector", async () => {
      click("#tab-breadboard");
      editor().select(["r-d13"]);
      await until(() => editor().inspector.visible, "the inspector");
    }, () => editor().select([])],
    ["the card of New", async () => {
      click("#circuit-new");
      await until(() => document.querySelector(".sf-card"), "the card");
    }, () => document.querySelector(".sf-card")?.dispatchEvent(new KeyboardEvent("keydown", {key: "Escape", code: "Escape", bubbles: true}))],
    ...["logic", "scope", "supply", "generator", "load", "multimeter"].map((device) =>
      [`the ${device} device`, () => click(`.device-bar [data-device="${device}"]`), () => {}]),
    ["the pins", () => click("#tab-pins"), () => {}],
    ["the pinout", () => click("#tab-pinout"), () => click("#tab-breadboard")],
    // Shown only for a run compared with another one: shown here by hand.
    ["the differences of two runs", () => [...document.querySelectorAll('[data-section="details"], [data-section="changes"]')]
      .forEach((section) => { section.dataset.shownByHand = section.hidden; section.hidden = false; }),
    () => document.querySelectorAll("[data-shown-by-hand]").forEach((section) => {
      section.hidden = section.dataset.shownByHand === "true";
      delete section.dataset.shownByHand;
    })],
    ["the terminal tab", () => click("#terminal-toggle"), () => click("#bench-tab")],
    ["the sources tab", () => click("#editor-toggle"), () => click("#bench-tab")],
  ];

  const measure = async (size) => {
    const found = [];
    for (const [name, open, close] of surfaces) {
      await open();
      await settle();
      found.push(...small(size).map((line) => `${name}: ${line}`));
      await close();
      await settle();
    }
    // A control seen on several surfaces is reported once.
    return [...new Map(found.map((line) => [line.slice(line.indexOf(": ") + 2), line])).values()];
  };

  /** The rules of `@media (pointer: coarse)`, applied whatever the pointer of the machine; the returned function undoes it. */
  const asWithAFinger = () => {
    const rules = [...document.styleSheets].flatMap((sheet) => [...sheet.cssRules])
      .filter((rule) => rule instanceof CSSMediaRule && rule.media.mediaText.includes("pointer: coarse"))
      .flatMap((rule) => [...rule.cssRules].map((inner) => inner.cssText));
    expect(rules.length).toBeGreaterThan(0);
    const style = document.createElement("style");
    style.textContent = rules.join("\n");
    document.head.append(style);
    return () => style.remove();
  };

  // Contrast ------------------------------------------------------------------------------------------------------
  const canvas = document.createElement("canvas").getContext("2d", {willReadFrequently: true});
  /** `value` as the engine paints it over `under`, with `opacity`. */
  const painted = (value, under, opacity = 1) => {
    canvas.globalAlpha = 1;
    canvas.fillStyle = `rgb(${under.join(" ")})`;
    canvas.fillRect(0, 0, 1, 1);
    canvas.globalAlpha = opacity;
    canvas.fillStyle = value;
    canvas.fillRect(0, 0, 1, 1);
    return [...canvas.getImageData(0, 0, 1, 1).data].slice(0, 3);
  };
  const luminance = (colour) => colour.map((v) => { v /= 255; return v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; })
    .reduce((sum, v, i) => sum + v * [0.2126, 0.7152, 0.0722][i], 0);
  const ratio = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };

  const opacityOf = (element) => {
    let opacity = 1;
    for (let at = element; at instanceof Element; at = at.parentElement) opacity *= Number(getComputedStyle(at).opacity);
    return opacity;
  };
  /** The colours of the fill of a shape: one, or those of the stops of its gradient. */
  const fillsOf = (shape) => {
    const fill = getComputedStyle(shape).fill;
    const gradient = /url\(["']?#([^"')]+)/.exec(fill);
    if (!gradient) return fill === "none" ? [] : [fill];
    return [...document.getElementById(gradient[1])?.querySelectorAll("stop") ?? []].map((stop) => getComputedStyle(stop).stopColor);
  };
  /** The colour of the page behind an element: the backgrounds of its HTML ancestors, painted from the root down. */
  const pageBehind = (element) => {
    const chain = [];
    for (let at = element; at; at = at.parentElement) if (at instanceof HTMLElement) chain.unshift(getComputedStyle(at).backgroundColor);
    return chain.reduce((under, colour) => painted(colour, under), [255, 255, 255]);
  };
  /**
   * The colours a label can be read on: what is painted under its middle, from the page up. A gradient gives one ground per
   * stop; the worst of them counts.
   */
  const groundsOf = (text) => {
    const box = text.getBoundingClientRect();
    const stack = document.elementsFromPoint(box.x + box.width / 2, box.y + box.height / 2);
    const svg = text.ownerSVGElement;
    const below = stack.slice(stack.indexOf(text) + 1)
      .filter((element) => element instanceof SVGGeometryElement && element.ownerSVGElement === svg
        && (text.compareDocumentPosition(element) & Node.DOCUMENT_POSITION_PRECEDING)).reverse();
    // A halo painted under the letters (paint-order: stroke) is their ground.
    const style = getComputedStyle(text);
    if (style.paintOrder.startsWith("stroke") && style.stroke !== "none" && Number.parseFloat(style.strokeWidth) >= 2)
      return [painted(style.stroke, pageBehind(svg))];
    let grounds = [pageBehind(svg)];
    for (const shape of below) {
      const fills = fillsOf(shape);
      if (!fills.length) continue;
      const alpha = opacityOf(shape) * Number(getComputedStyle(shape).fillOpacity);
      grounds = grounds.flatMap((under) => fills.map((fill) => painted(fill, under, alpha)));
      grounds = [...new Map(grounds.map((colour) => [colour.join(), colour])).values()];
    }
    return grounds;
  };
  /** The SVG labels drawn now whose contrast is under 4.5, or 3 for large text (18.66 px bold, 24 px). */
  const faint = () => [...document.querySelectorAll("svg text")].flatMap((text) => {
    const content = text.textContent.trim();
    if (!content || !visible(text) || text.closest("[aria-hidden=true] .visually-hidden, defs")) return [];
    const box = text.getBoundingClientRect();
    if (box.x + box.width / 2 < 0 || box.y + box.height / 2 < 0 || box.x + box.width / 2 > innerWidth || box.y + box.height / 2 > innerHeight) return [];
    const style = getComputedStyle(text);
    const opacity = opacityOf(text) * Number(style.fillOpacity);
    if (!opacity || style.fill === "none") return [];
    const size = Number.parseFloat(style.fontSize) * Math.hypot(text.getScreenCTM().a, text.getScreenCTM().b);
    const needed = size >= 24 || (size >= 18.66 && Number(style.fontWeight) >= 700) ? 3 : 4.5;
    const worst = Math.min(...groundsOf(text).map((ground) => ratio(painted(style.fill, ground, opacity), ground)));
    return worst >= needed ? [] : [`.${[...text.classList].join(".")} "${content.slice(0, 12)}" ${worst.toFixed(2)} < ${needed}`];
  });

  const circuits = ["arduino-demo", "atmega2560-demo", "bench-demo", "seven-segment", "lcd1602-demo", "thermostat", "transistor-switch", "shift-register-chase"];

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board");
  });

  it("gives every control 28 px with a mouse", async () => {
    expect(await measure(28)).toEqual([]);
  });

  it("gives every control 44 px with a finger", async () => {
    const restore = asWithAFinger();
    try {
      expect(await measure(44)).toEqual([]);
    } finally {
      restore();
    }
  });

  it("keeps the text drawn in SVG readable in both themes", async () => {
    const theme = document.documentElement.dataset.theme;
    const found = new Set();
    for (const name of ["dark", "light"]) {
      document.documentElement.dataset.theme = name;
      for (const circuit of circuits) {
        await sf().selectCircuit(circuit);
        await editor().settled();
        click("#tab-breadboard");
        await settle();
        for (const line of faint()) found.add(`${name}, ${circuit}: ${line}`);
      }
      click("#tab-pinout");
      await settle();
      for (const line of faint()) found.add(`${name}, pinout: ${line}`);
      click("#tab-breadboard");
    }
    if (theme) document.documentElement.dataset.theme = theme; else delete document.documentElement.dataset.theme;
    expect([...found]).toEqual([]);
  });
});
