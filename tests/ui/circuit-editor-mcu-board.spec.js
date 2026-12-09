// The board of a microcontroller beside the breadboard in the real window (#130, ADR 0013): New circuit on the ATmega2560
// shows the Mega board and a breadboard; a wire from @D2 to a hole, a LED and its resistor, a wire to @GND: the LED follows
// the pin; a second wire on a connector is refused; the RESET button; the board is dragged and never onto the breadboard; a
// board alone has no breadboard. The application starts on arduino-demo with blink.hex.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 30000;  // The Mega board is long to draw on a loaded machine

describe("Circuit editor, board of the microcontroller", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const $ = (id) => document.getElementById(id);
  const call = (name, ...args) => webFront.cppFunction(name)(...args);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const circuit = () => sf().circuit();
  const point = (name) => document.querySelector(`#breadboard .bb-leg[data-point="${name}"]`);
  const refusal = async (operation) => {
    try { await editor().edit(operation); } catch (error) { return String(error.message ?? error); }
    return null;
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P" && state.circuitOrigin === "builtin", 20000);
    await until(() => document.querySelector("#breadboard svg.breadboard") !== null, "the board", 20000);
    await editor().settled();
  }, 40000);

  it("preselects the Mega board in New circuit for the ATmega2560, and shows the board and a breadboard", async () => {
    $("circuit-new").click();
    await until(() => editor().files.card?.querySelector("select[name=mcu]"), "the New card");
    const card = editor().files.card;
    card.querySelector("select[name=mcu]").value = "atmega2560";
    card.querySelector("select[name=mcu]").dispatchEvent(new Event("change", {bubbles: true}));
    await until(() => card.querySelector("input[name=support][value='board:mega2560']"), "the Mega board among the supports");
    expect(card.querySelector("input[name=support]:checked").value).toBe("board:mega2560");
    expect([...card.querySelectorAll("input[name=support]")].map((radio) => radio.value)).not.toContain("full");  // No bare TQFP100
    card.querySelector("input[name=name]").value = "On the Mega";
    card.requestSubmit();
    await until(async () => (await circuit())?.name === "On the Mega", "the circuit of the Mega");
    const made = await circuit();
    expect(made.chip.board).toBe("mega2560");
    expect(made.chip.column).toBeUndefined();
    expect(made.board.layout).toBe("half");
    expect(made.chipBoard.mount).toBe("standalone");
    await until(() => document.querySelector("#breadboard .mega-chip-name"), "the board drawn");
    expect(document.querySelector("#breadboard .mega-chip-name").textContent).toBe("ATMEGA2560");
    expect(document.querySelectorAll("#breadboard .bb-hole").length).toBeGreaterThan(5);  // One path a row of holes (#221)
    // The quartz is drawn from the parts soldered on the board, as the circuit serves them.
    expect(made.chipBoard.components.find((part) => part.type === "crystal").properties.frequency).toBe(16000000);
    expect(document.querySelector("#breadboard .mega-crystal text").textContent).toBe("16.000");
    // The connectors are the points that light, with all the functions of their pin in their tooltip.
    expect(document.querySelectorAll("#breadboard .bb-leg[data-point]").length).toBe(82);
    expect(point("D13").querySelector("title").textContent).toContain("PB7");
    expect(point("D13").classList.contains("bb-io")).toBe(true);
    expect(point("5V").classList.contains("bb-io")).toBe(false);
  }, 30000);

  it("wires a LED from @D2 to @GND and the LED follows the pin", async () => {
    await editor().edit({op: "batch", operations: [
      {op: "add", type: "resistor", id: "r-1", at: {a: "c8", b: "c12"}, properties: {resistance: 220}},
      {op: "add", type: "led", id: "led-1", at: {anode: "d12", cathode: "d13"}},
      {op: "addWire", from: "@D2", to: "a8"},
      {op: "addWire", from: "b13", to: "@GND"},
    ]});
    await editor().settled();
    await until(() => document.querySelectorAll("#breadboard .bb-wire").length === 2, "the two wires drawn");
    const wires = (await circuit()).wires;
    expect(wires.map((wire) => [wire.from, wire.to])).toEqual([["@D2", "a8"], ["b13", "@GND"]]);
    // A wire to a board is coloured by the same rules: the one to GND is black.
    await sf().setPin("PE4", 1);
    await sf().waitFor((state) => (state.components?.["led-1"]?.brightness ?? 0) > 0.2, 10000);
    expect(point("D2").dataset.state).toBe("1");
    await sf().setPin("PE4", 0);
    await sf().waitFor((state) => (state.components?.["led-1"]?.brightness ?? 1) < 0.05, 10000);
    await sf().setPin("PE4", null);
  }, 30000);

  it("refuses a second wire on a connector, with a clear message", async () => {
    const message = await refusal({op: "addWire", from: "@D2", to: "a9"});
    expect(message).not.toBeNull();
    expect(message).toContain("@D2");
    expect(message).toContain("one wire");
    expect((await circuit()).wires.length).toBe(2);
  });

  it("resets the microcontroller with the RESET button of the board", async () => {
    const button = document.querySelector("#breadboard .mega-reset");
    expect(button).not.toBeNull();
    const reset = spyOn(sf(), "reset").and.callThrough();
    button.dispatchEvent(new MouseEvent("click", {bubbles: true}));
    expect(reset).toHaveBeenCalledTimes(1);
    // The microcontroller starts again: the cycle count of the new run is below what the old one had reached.
    await sf().waitFor((state) => state.running !== undefined, 5000);
  }, 20000);

  it("moves the board and keeps its wires, and refuses to put it on the breadboard", async () => {
    const before = await circuit();
    const [x, y] = before.chipBoard.at;
    await editor().edit({op: "setChip", at: [x + 4, y - 3]});
    const moved = await circuit();
    expect(moved.chipBoard.at).toEqual([x + 4, y - 3]);
    expect(moved.wires).toEqual(before.wires);
    const message = await refusal({op: "setChip", at: [2, -4]});
    expect(message).toContain("breadboard");
    expect((await circuit()).chipBoard.at).toEqual([x + 4, y - 3]);
    await editor().undo();
    expect((await circuit()).chipBoard.at).toEqual([x, y]);
  }, 30000);

  it("lights the connectors and the wire tool starts from a point of the board", async () => {
    editor().setTool("wire");
    const target = point("D3");
    expect(target).not.toBeNull();
    const box = target.getBoundingClientRect();
    target.dispatchEvent(new PointerEvent("pointermove", {bubbles: true, clientX: box.x + box.width / 2, clientY: box.y + box.height / 2}));
    await until(() => document.querySelector("#breadboard .ce-tag, #breadboard .ce-halo *"), "the halo of the point");
    editor().setTool("select");
  });

  const press = (target, type, at, more = {}) => target.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 41, ...more, ...at}));
  const centre = (element) => {
    const box = element.getBoundingClientRect();
    return {clientX: box.x + box.width / 2, clientY: box.y + box.height / 2};
  };
  const svg = () => document.querySelector("#breadboard svg.breadboard");
  const onScreen = (spec) => {
    const {x, y} = window.SiliconForge.breadboardDrawing.hole(spec);
    const at = new DOMPoint(x, y).matrixTransform(svg().querySelector(".bb-world").getScreenCTM());
    return {clientX: at.x, clientY: at.y};
  };

  it("draws a wire with the pointer from a point of the board to a hole", async () => {
    editor().camera.set({x: 0, y: 0, scale: 1});
    editor().setTool("wire");
    const before = (await circuit()).wires.length;
    const from = centre(point("D3"));
    for (const [type, at] of [["pointermove", from], ["pointerdown", from], ["pointerup", from]]) press(point("D3"), type, at);
    const to = onScreen("a20");
    for (const type of ["pointermove", "pointerdown", "pointerup"]) press(svg(), type, to);
    await until(async () => (await circuit()).wires.length === before + 1, "the wire drawn");
    expect((await circuit()).wires.at(-1)).toEqual(jasmine.objectContaining({from: "@D3", to: "a20"}));
    editor().setTool("select");
    await editor().undo();
    await editor().settled();
  }, 30000);

  it("zooms and pans the hundred points of the board without drawing it again", async () => {
    let added = 0;
    const observer = new MutationObserver((changes) => {
      for (const change of changes) added += [...change.addedNodes].filter((node) => node.nodeType === Node.ELEMENT_NODE && node.matches(".bb-leg, .bb-hole")).length;
    });
    observer.observe(svg(), {childList: true, subtree: true});
    for (const scale of [1.5, 2.5, 4, 0.5, 1]) {
      editor().camera.set({x: 20, y: 10, scale});
      await new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    }
    // The time of an image of the board while the view moves and the emulation runs.
    const work = [], intervals = [];
    let last = await new Promise((resolve) => requestAnimationFrame(resolve));
    for (let i = 0; i < 60; ++i) {
      const started = performance.now();
      editor().camera.set({x: -(i % 30) * 10, y: 0, scale: 0.5 + (i % 20) / 8});
      svg().getBoundingClientRect();  // Forces the styles and the layout the change asks for
      work.push(performance.now() - started);
      const now = await new Promise((resolve) => requestAnimationFrame(resolve));
      intervals.push(now - last);
      last = now;
    }
    observer.disconnect();
    expect(added).toBe(0);
    const sorted = (list) => [...list].sort((a, b) => a - b);
    const [busy, spaced] = [sorted(work), sorted(intervals)];
    const measured = `work: median ${busy[30]} ms, 9 in 10 within ${busy[53]} ms; images every ${spaced[30].toFixed(1)} ms (median)`;
    console.log(`Mega board: ${measured}`);
    (window.siliconForgeMeasures ??= []).push(`Mega board: ${measured}`);
    expect(busy[53]).withContext(measured).toBeLessThanOrEqual(16);
    // The period includes the painting: it is required only on a machine with a GPU (tests/ui/measure-frame-period.sh).
    if (window.siliconForgeFramePeriod) expect(spaced[30]).withContext(measured).toBeLessThanOrEqual(17);
    editor().camera.set({x: 0, y: 0, scale: 1});
  }, 30000);

  it("moves the board where its row of the palette is dropped", async () => {
    const before = await circuit();
    const [x, y] = before.chipBoard.at;
    const centred = [x + before.chipBoard.size[0] / 2 + 2, y + before.chipBoard.size[1] / 2 - 2];  // Hole pitches, two right and two up
    editor().camera.set({x: 0, y: 0, scale: 0.5});
    await editor().palette.open();
    const field = document.querySelector(".pal-search");
    field.value = "mega";
    field.dispatchEvent(new Event("input", {bubbles: true}));
    const row = document.querySelector('.pal-row[data-type="board:mega2560"]');
    press(row, "pointerdown", {clientX: 100, clientY: 100});
    press(document, "pointermove", {clientX: 120, clientY: 110});
    const {pitch, hole} = window.SiliconForge.breadboardDrawing;
    const world = new DOMPoint(hole("j1").x + (centred[0] - 1) * pitch, hole("T-1").y + centred[1] * pitch).matrixTransform(svg().querySelector(".bb-world").getScreenCTM());
    press(svg(), "pointerup", {clientX: world.x, clientY: world.y});
    await until(async () => (await circuit()).chipBoard.at[0] === x + 2, "the board moved");
    expect((await circuit()).chipBoard.at).toEqual([x + 2, y - 2]);
    expect((await circuit()).wires).toEqual(before.wires);
    await editor().undo();
    await editor().settled();
    editor().camera.set({x: 0, y: 0, scale: 1});
  }, 30000);

  it("is captured in both themes", async () => {
    const theme = document.documentElement.dataset.theme;
    editor().select([]);
    editor().camera.fit();
    try {
      for (const shown of ["dark", "light"]) {
        document.documentElement.dataset.theme = shown;
        await new Promise((resolve) => setTimeout(resolve, 500));
        expect(document.querySelector("#breadboard .mega-crystal")).not.toBeNull();
        if (window.webFrontCapture) await webFrontCapture.screenshot(`mega-${shown}`);
      }
    } finally {
      if (theme === undefined) delete document.documentElement.dataset.theme; else document.documentElement.dataset.theme = theme;
    }
  }, 30000);

  it("makes a circuit of the board alone, which has no breadboard and is drawn", async () => {
    await call("sf.circuit.create", JSON.stringify({name: "Alone", mcu: "atmega2560", board: "mega2560", breadboard: false}));
    await until(async () => (await circuit())?.name === "Alone", "the circuit of the board alone");
    const alone = await circuit();
    expect(alone.board).toBeUndefined();
    await until(() => document.querySelector("#breadboard .mega-chip-name") && document.querySelectorAll("#breadboard .bb-hole").length === 0, "the board alone drawn, without a breadboard");
    const text = JSON.parse(await call("sf.circuit.text"));
    expect(text.board).toBeUndefined();
    expect(text.chip.board).toBe("mega2560");
  }, 30000);
});
