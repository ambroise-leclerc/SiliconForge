// The inspector of the circuit editor in the real window (#122, ADR 0013): the properties of the selection, generated
// from the description of its type, set while the chip keeps running; a burst of changes undone at once; the id of a
// part renamed; several parts set by one batch. The application starts on arduino-demo with blink.hex.
jasmine.getEnv().configure({random: false});

describe("Circuit editor inspector", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const inspector = () => editor().inspector;
  const card = () => inspector().element;
  const layer = (id) => document.querySelector(`#breadboard [data-id="${CSS.escape(id)}"]`);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${typeof what === "function" ? what() : what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const pause = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
  const revision = () => sf().state.circuitRevision;
  /** Waits for a new circuit after an action; false when none came. */
  const changes = async (action, timeoutMs = 1500) => {
    const before = revision();
    await action();
    const deadline = performance.now() + timeoutMs;
    while (revision() === before) {
      if (performance.now() > deadline) return false;
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
    return true;
  };
  const part = async (id) => {
    const circuit = await sf().circuit();
    return circuit.components.find((component) => component.id === id) ?? circuit.wires.find((wire) => wire.id === id);
  };
  const propertyOf = async (id, name) => (await part(id))?.properties?.[name];
  /** Selects parts and waits for the inspector to show them. */
  const inspect = async (ids) => {
    editor().select(ids);
    await until(() => inspector().visible, `the inspector of ${ids}`);
  };
  const input = (name) => inspector().field(name).querySelector("input:not([type=radio]), select");
  /** Types into a field as a person does: the text, an input event; then it loses the focus when `leave` is true. */
  const type = (element, text, {leave = true} = {}) => {
    element.focus();
    element.value = text;
    element.dispatchEvent(new Event("input", {bubbles: true}));
    if (leave) {
      element.dispatchEvent(new Event("change", {bubbles: true}));
      element.blur();
    }
  };
  const key = (target, name, options = {}) => target.dispatchEvent(new KeyboardEvent("keydown", {key: name, bubbles: true, cancelable: true, ...options}));
  const consoleErrors = [];

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board", 20000);
    const error = console.error.bind(console);
    console.error = (...args) => { consoleErrors.push(args.map(String).join(" ")); error(...args); };
    window.addEventListener("error", (event) => consoleErrors.push(String(event.message)));
  }, 40000);
  afterEach(() => inspector().settle());

  it("shows what the pins of the chip carry, and the sum of each port", async () => {
    await inspect([":chip"]);
    // blink.hex drives D13 (PB5), where the demonstration has a LED: it carries current half of the time.
    const rows = () => card().querySelector(".ins-currents").textContent;
    await until(() => rows().includes("D13") && rows().includes("Port B"), () => `the current of D13, got ${rows()}`);
    expect(rows()).toMatch(/gives \d+\.\d+ mA/);
    editor().select([]);
  });

  it("reads the values a person types", () => {
    const {parse, format} = inspector();
    expect(parse("4k7")).toBe(4700);
    expect(parse("100n")).toBe(1e-7);
    expect(parse("2,2k")).toBe(2200);
    expect(parse("16M")).toBe(16000000);
    expect(parse("4700")).toBe(4700);
    expect(parse("4.7k")).toBe(4700);
    expect(parse("10 µ")).toBe(1e-5);
    expect(parse("4.7 kΩ", "Ω")).toBe(4700);
    expect(parse("16MHz", "Hz")).toBe(16000000);
    for (const refused of ["abc", "4k7k", "", "  ", "4.7k7", "k", "1..2"]) expect(parse(refused)).withContext(refused).toBeNaN();
    expect(format(4700)).toBe("4.7 k");
    expect(format(1e-7)).toBe("100 n");
    expect(format(16000000)).toBe("16 M");
    expect(format(220)).toBe("220");
    expect(format(1.8)).toBe("1.8");
    expect(format(0.01)).toBe("10 m");
    expect(inspector().neighbour(220, 1)).toBe(270);
    expect(inspector().neighbour(220, -1)).toBe(180);
    expect(inspector().neighbour(220, 1, 24)).toBe(240);
  });

  it("appears with a selection, at the right edge, and goes with it", async () => {
    editor().select([]);
    expect(inspector().visible).toBe(false);
    await inspect(["r-d13"]);
    expect(card().parentElement).toBe(document.getElementById("breadboard"));
    expect(card().querySelector(".ins-type").textContent).toBe("Resistor");
    expect(card().querySelector("#ins-id").value).toBe("r-d13");
    const description = (await sf().circuit()).types.resistor.description;
    expect(card().querySelector(".ins-description")?.textContent ?? "").toBe(description);
    expect(inspector().fields).toEqual(["resistance"]);
    expect(input("resistance").value).toBe("220");
    expect([...inspector().field("resistance").querySelectorAll(".ins-neighbour")].map((button) => button.textContent)).toEqual(["180", "220", "270"]);
    // The terminals: their hole and the name of their net; hovering one lights the net on the board.
    const rows = [...card().querySelectorAll(".ins-terminal")];
    expect(rows.map((row) => row.querySelector(".ins-terminal-hole").textContent)).toEqual(["h15", "h22"]);
    expect(rows[0].querySelector(".ins-terminal-net").textContent).toBe("D13");
    rows[0].dispatchEvent(new PointerEvent("pointerenter"));
    expect(document.querySelectorAll("#breadboard .ins-net-hole").length).toBeGreaterThan(4);
    rows[0].dispatchEvent(new PointerEvent("pointerleave"));
    expect(document.querySelectorAll("#breadboard .ins-net-hole").length).toBe(0);
    // The cathode of the LED goes to the ground rail through a wire.
    await inspect(["led-d13"]);
    expect(card().querySelector('[data-terminal="cathode"] .ins-terminal-net').textContent).toBe("GND");
    editor().select([]);
    expect(inspector().visible).toBe(false);
  });

  it("dims the LED at once when its resistor goes from 220 Ω to 10 kΩ, without a reset or a pause", async () => {
    await sf().run();
    await sf().waitFor((state) => (state.components?.["led-d13"]?.brightness ?? 0) > 0.5, 5000);
    const cycles = sf().state.cycles;
    await inspect(["r-d13"]);
    const thirdBand = () => inspector().thumbnail.querySelectorAll("rect")[3].getAttribute("fill");
    expect(thirdBand()).toBe("#7a4a1f");  // Brown: × 10
    expect(await changes(() => type(input("resistance"), "10k"))).toBe(true);
    expect(thirdBand()).toBe("#ec7a1c");  // Orange: × 1 000, drawn while typing
    expect(await propertyOf("r-d13", "resistance")).toBe(10000);
    expect(input("resistance").value).toBe("10 k");
    await sf().waitFor((state) => {
      const brightness = state.components?.["led-d13"]?.brightness ?? 0;
      return brightness > 0 && brightness < 0.2;
    }, 5000);
    expect(sf().state.running).toBe(true);
    expect(sf().state.cycles).toBeGreaterThan(cycles);
    expect(await changes(() => editor().undo())).toBe(true);
    expect(await propertyOf("r-d13", "resistance")).toBe(220);
    await sf().waitFor((state) => (state.components?.["led-d13"]?.brightness ?? 0) > 0.5, 5000);
  });

  it("changes the colour of an LED on the board and in the thumbnail", async () => {
    await inspect(["led-d13"]);
    const swatches = inspector().field("color").querySelectorAll("input[type=radio]");
    expect([...swatches].map((radio) => radio.value)).toEqual(["red", "green", "yellow", "blue"]);
    expect([...swatches].find((radio) => radio.checked).value).toBe("red");
    const green = [...swatches].find((radio) => radio.value === "green");
    expect(await changes(() => { green.checked = true; green.dispatchEvent(new Event("change", {bubbles: true})); })).toBe(true);
    expect(await propertyOf("led-d13", "color")).toBe("green");
    await until(() => layer("led-d13")?.querySelector(".bb-led-lens")?.getAttribute("fill") === "#34d058", "the green LED on the board");
    expect(inspector().thumbnail.querySelector(".bb-led-lens").getAttribute("fill")).toBe("#34d058");
    expect(inspector().field("color").querySelector(".ins-reset").hidden).toBe(false);
    expect(await changes(() => inspector().field("color").querySelector(".ins-reset").click())).toBe(true);
    expect(await propertyOf("led-d13", "color")).toBe("red");
    expect(inspector().field("color").querySelector(".ins-reset").hidden).toBe(true);
    await changes(() => editor().undo());
    await changes(() => editor().undo());
    expect(await propertyOf("led-d13", "color")).toBe("red");
  });

  it("undoes a scrub from 220 Ω to 1 kΩ at once", async () => {
    await inspect(["r-d13"]);
    const before = await sf().circuit();
    const label = inspector().field("resistance").querySelector("label");
    expect(getComputedStyle(label).cursor).toBe("ew-resize");
    const box = label.getBoundingClientRect();
    const at = (dx) => ({bubbles: true, cancelable: true, button: 0, pointerId: 7, clientX: box.x + 10 + dx, clientY: box.y + box.height / 2});
    label.dispatchEvent(new PointerEvent("pointerdown", at(0)));
    const seen = new Set();
    // Eight steps of the E12 series: 270, 330, 390, 470, 560, 680, 820, 1000.
    for (let step = 1; step <= 8; ++step) {
      label.dispatchEvent(new PointerEvent("pointermove", at(step * 6 + 1)));
      await pause(60);
      seen.add(await propertyOf("r-d13", "resistance"));
    }
    label.dispatchEvent(new PointerEvent("pointerup", at(8 * 6 + 1)));
    await until(async () => (await propertyOf("r-d13", "resistance")) === 1000, "1 kΩ");
    expect(seen.size).toBeGreaterThan(2);  // The circuit followed the scrub
    expect(input("resistance").value).toBe("1 k");
    expect(await changes(() => editor().undo())).toBe(true);
    expect(await sf().circuit()).toEqual(before);
  });

  it("refuses a forward voltage out of bounds under the field, and leaves the circuit as it is", async () => {
    await inspect(["led-d13"]);
    const before = await sf().circuit();
    const field = inspector().field("forwardVoltage");
    expect(field.querySelector("label").textContent).toBe("Forward voltage");
    type(input("forwardVoltage"), "6", {leave: false});
    expect(field.classList).toContain("ins-invalid");
    expect(field.querySelector(".ins-error").hidden).toBe(false);
    expect(field.querySelector(".ins-error").textContent).toBe("Between 0.5 V and 5 V.");
    expect(input("forwardVoltage").getAttribute("aria-describedby")).toContain(field.querySelector(".ins-error").id);
    expect(getComputedStyle(input("forwardVoltage")).borderTopColor).toBe(getComputedStyle(field.querySelector(".ins-error")).color);
    type(input("forwardVoltage"), "abc", {leave: false});
    expect(field.querySelector(".ins-error").textContent).toContain("Type a value");
    await pause(300);
    expect(await sf().circuit()).toEqual(before);
    // A value within bounds goes through and clears the message.
    expect(await changes(() => type(input("forwardVoltage"), "2.1"))).toBe(true);
    expect(field.querySelector(".ins-error").hidden).toBe(true);
    expect(await propertyOf("led-d13", "forwardVoltage")).toBe(2.1);
    await changes(() => editor().undo());
    expect(await sf().circuit()).toEqual(before);
  });

  it("renames led-1 to status-led, and refuses a name taken or malformed as it is typed", async () => {
    const before = await sf().circuit();
    const added = await editor().edit({op: "add", type: "led", at: {anode: "h26", cathode: "h27"}});
    expect(added.created).toEqual(["led-1"]);
    await until(() => layer("led-1") !== null, "the new LED");
    await inspect(["led-1"]);
    const id = card().querySelector("#ins-id");
    const error = card().querySelector("#ins-id-error");
    expect(id.labels[0].textContent).toBe("Id");
    type(id, "r-d13", {leave: false});
    expect(error.hidden).toBe(false);
    expect(error.textContent).toBe("r-d13 is taken. Choose another id.");
    type(id, "Status LED", {leave: false});
    expect(error.textContent).toContain("Start with a lowercase letter");
    expect(await changes(() => key(id, "Enter"))).toBe(false);
    expect((await part("led-1"))).toBeDefined();
    type(id, "status-led", {leave: false});
    expect(error.hidden).toBe(true);
    expect(await changes(() => key(id, "Enter"))).toBe(true);
    expect(await part("status-led")).toEqual(jasmine.objectContaining({type: "led", at: {anode: "h26", cathode: "h27"}}));
    expect(await part("led-1")).toBeUndefined();
    await until(() => editor().selection.join() === "status-led" && card().querySelector("#ins-id")?.value === "status-led", "the renamed LED in the inspector");
    await changes(() => editor().undo());
    expect(await part("led-1")).toBeDefined();
    await changes(() => editor().undo());
    expect(await sf().circuit()).toEqual(before);
  });

  it("shows Mixed for two resistors of different values, sets both with 1k and undoes both at once", async () => {
    await changes(() => editor().edit({op: "setProperty", id: "r-d6", name: "resistance", value: 330}));
    const before = await sf().circuit();
    await inspect(["r-d13", "r-d6"]);
    expect(card().querySelector(".ins-type").textContent).toBe("Resistor");
    expect(card().querySelector(".ins-id-text").textContent).toBe("2 selected");
    expect(input("resistance").value).toBe("");
    expect(input("resistance").placeholder).toBe("Mixed");
    expect(card().querySelector(".ins-terminals")).toBeNull();
    expect(await changes(() => type(input("resistance"), "1k"))).toBe(true);
    expect(await propertyOf("r-d13", "resistance")).toBe(1000);
    expect(await propertyOf("r-d6", "resistance")).toBe(1000);
    await until(() => input("resistance").placeholder === "", "one value");
    expect(input("resistance").value).toBe("1 k");
    expect(await changes(() => editor().undo())).toBe(true);
    expect(await sf().circuit()).toEqual(before);
    await changes(() => editor().undo());
    expect(await propertyOf("r-d6", "resistance")).toBe(220);
    // Parts of different types: their count by type, and no field.
    await inspect(["r-d13", "led-d13", "r-d6"]);
    expect(card().querySelector(".ins-type").textContent).toBe("3 parts");
    expect(card().querySelector(".ins-counts").textContent).toBe("2 Resistor · 1 LED");
    expect(inspector().fields).toEqual([]);
    editor().select([]);
  });

  it("is used from the keyboard: Enter goes to the first field, Escape back to the board, and every field has a name", async () => {
    await inspect(["led-d13"]);
    layer("led-d13").focus();
    key(layer("led-d13"), "Enter");
    expect(card().contains(document.activeElement)).toBe(true);
    expect(document.activeElement.name || document.activeElement.id).toBeTruthy();
    expect(inspector().field("color").contains(document.activeElement)).toBe(true);
    key(document.activeElement, "Escape");
    expect(document.activeElement).toBe(layer("led-d13"));
    expect(editor().selection).toEqual(["led-d13"]);
    // Arrows on a value with a unit: the next value of the series; Shift: of E24.
    const resistance = async () => propertyOf("r-d13", "resistance");
    await inspect(["r-d13"]);
    input("resistance").focus();
    expect(await changes(() => key(input("resistance"), "ArrowUp"))).toBe(true);
    expect(await resistance()).toBe(270);
    expect(await changes(() => key(input("resistance"), "ArrowDown", {shiftKey: true}))).toBe(true);
    expect(await resistance()).toBe(240);
    input("resistance").blur();
    await changes(() => editor().undo());
    expect(await resistance()).toBe(220);
    for (const element of card().querySelectorAll("input, select, button, [tabindex]")) {
      const name = element.getAttribute("aria-label") || element.labels?.[0]?.textContent || element.textContent.trim()
        || document.getElementById(element.getAttribute("aria-labelledby") ?? "")?.textContent;
      expect(name).withContext(element.outerHTML).toBeTruthy();
    }
    expect(card().tagName).toBe("FORM");
    expect(card().querySelectorAll('section[role="group"]').length).toBe(3);
    editor().select([]);
  });

  it("opens every type of components/ without an error, from a form generated with no type in its code", async () => {
    const seen = new Set();
    const circuits = ["arduino-demo", "bench-demo", "generator-demo", "lcd1602-demo", "lcd1602-i2c-demo", "seven-segment", "tft-parallel-demo", "tft-spi-demo"];
    consoleErrors.length = 0;
    for (const name of circuits) {
      if ((await sf().circuit()).id !== name) {
        await sf().selectCircuit(name);
        await until(async () => (await sf().circuit()).id === name && document.querySelectorAll("#breadboard [data-id]").length > 1, `the ${name} circuit`, 20000);
      }
      const circuit = await sf().circuit();
      // The board drawn for this circuit, not the one before it (two circuits may name a part alike).
      await until(() => document.querySelector("#breadboard svg.breadboard")?.getAttribute("aria-label").endsWith(`: ${circuit.name}`), `the board of ${name}`, 20000);
      const ids = [...circuit.components.map((component) => component.id), ...circuit.wires.slice(0, 1).map((wire) => wire.id)];
      for (const id of ids) {
        await until(() => layer(id) !== null, `the drawing of ${id}`);
        await inspect([id]);
        const component = circuit.components.find((entry) => entry.id === id);
        const typeName = component?.type ?? "wire";
        seen.add(typeName);
        const description = circuit.types[typeName];
        expect(card().querySelector(".ins-type").textContent).withContext(id).toBe(description.name);
        expect(inspector().fields).withContext(id).toEqual(Object.keys(description.properties ?? {}));
        expect(inspector().thumbnail?.childElementCount).withContext(`${id}: its thumbnail`).toBeGreaterThan(0);
        if (!component) expect(card().querySelector(".ins-fact-value").textContent).withContext(id).toMatch(/^\d+\.\d holes$/);
      }
      await inspect([":chip"]);
      expect(inspector().fields).toEqual(["column"]);
      expect([...card().querySelectorAll(".ins-properties .ins-fact-value")].map((value) => value.textContent)).toEqual(["ATmega328P", "PDIP28"]);
    }
    expect(consoleErrors).toEqual([]);
    expect(seen.size).toBe(15);
    // No component type in the code of the inspector, as a string.
    const source = await (await fetch("inspector.js")).text();
    for (const name of seen) expect(source).withContext(name).not.toMatch(new RegExp(`["'\`]${name}["'\`]`));
    editor().select([]);
    await sf().selectCircuit("arduino-demo");
    await until(async () => (await sf().circuit()).id === "arduino-demo" && layer("led-d13") !== null, "the demonstration circuit", 20000);
  }, 240000);
});
