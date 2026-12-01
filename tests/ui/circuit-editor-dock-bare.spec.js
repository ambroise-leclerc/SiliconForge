// The dock on a bare board (#124): the first part placed makes a circuit for the chip; a press and a drag on the board
// place a resistor from the hole pressed to the hole released. The application starts with --circuit none.
jasmine.getEnv().configure({random: false});

describe("Circuit editor, dock on a bare board", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const screenOf = (spec) => {
    const rowY = {j: 78, i: 96, h: 114, g: 132, f: 150, e: 186, d: 204, c: 222, b: 240, a: 258};
    const [, row, column] = /^([a-j])(\d+)$/.exec(spec);
    const point = new DOMPoint(36 + (Number(column) - 1) * 18, rowY[row]).matrixTransform(board().getScreenCTM());
    return {clientX: point.x, clientY: point.y};
  };
  const pointer = (type, at) => board().dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 17, ...at}));
  const key = (init) => document.body.dispatchEvent(new KeyboardEvent("keydown", {bubbles: true, cancelable: true, ...init}));

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
    await until(() => document.querySelector("#breadboard .ce-dock") !== null && board() !== null, "the dock", 20000);
    await editor().dock.ready;
  }, 40000);

  it("makes a valid circuit with the first LED placed, and the bare board again with its undo", async () => {
    expect(await sf().circuit()).toBeNull();
    key({key: "&", code: "Digit3"});
    await until(() => editor().dock.armed === "led", "the LED armed");
    pointer("pointermove", screenOf("h24"));
    pointer("pointerdown", screenOf("h24"));
    pointer("pointerup", screenOf("h24"));
    await until(async () => (await sf().circuit()) !== null, "a circuit");
    const circuit = await sf().circuit();
    expect(circuit.components.map((part) => [part.type, part.at])).toEqual([["led", {anode: "h24", cathode: "h25"}]]);
    expect(circuit.board.columns).toBe(30);
    await until(() => document.querySelector('#breadboard [data-id="led-1"]') !== null, "the LED drawn");
    await editor().undo();
    await until(async () => (await sf().circuit()) === null, "the bare board again");
  });

  it("draws a wire as the first part of a bare board", async () => {
    await editor().settled();
    await until(() => board() !== null, "the bare board");
    editor().setTool("wire");
    for (const spec of ["h10", "h14"]) {
      pointer("pointermove", screenOf(spec));
      pointer("pointerdown", screenOf(spec));
      pointer("pointerup", screenOf(spec));
      board().dispatchEvent(new MouseEvent("click", {bubbles: true, cancelable: true, ...screenOf(spec)}));
    }
    await until(async () => (await sf().circuit())?.wires.length === 1, "the wire");
    expect((await sf().circuit()).wires[0]).toEqual(jasmine.objectContaining({from: "h10", to: "h14"}));
    editor().setTool("select");
    await editor().undo();
    await until(async () => (await sf().circuit()) === null, "the bare board again");
  }, 20000);

  it("places a resistor from the hole pressed to the hole released", async () => {
    await editor().settled();
    await until(() => board() !== null, "the bare board drawn again");
    key({key: "é", code: "Digit2"});
    await until(() => editor().dock.armed === "resistor", "the resistor armed");
    pointer("pointermove", screenOf("h10"));
    pointer("pointerdown", screenOf("h10"));
    expect(editor().armed).toBe(true);
    for (const column of [12, 14, 16]) pointer("pointermove", screenOf(`h${column}`));
    expect(editor().dragging).withContext(document.querySelectorAll("#breadboard .ce-target.invalid").length + " invalid targets").toBe(true);
    await new Promise((resolve) => requestAnimationFrame(resolve));
    pointer("pointerup", screenOf("h16"));
    await until(async () => (await sf().circuit())?.components.length === 1, `the resistor (${JSON.stringify(await sf().circuit())?.slice(0, 300)} / ${document.querySelector('#breadboard [aria-live="polite"]')?.textContent} / ${[...document.querySelectorAll("#breadboard .ce-toast")].map((t) => t.textContent)})`);
    expect((await sf().circuit()).components[0].at).toEqual({a: "h10", b: "h16"});
  }, 20000);
});
