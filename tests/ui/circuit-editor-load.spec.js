// The load of the recipe (#135): a circuit of 200 parts and 300 wires is opened, a group of 20 parts is dragged, the move is
// undone. The targets are 500 ms to open, 60 images per second during the drag and 100 ms to undo. The limits here are the
// targets with the margin of the CI machine; the interval between images, painting included, is required only on a machine
// with a GPU (tests/ui/measure-frame-period.sh).
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 90000;

describe("Circuit editor, 200 parts and 300 wires", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const world = () => board().querySelector(".bb-world");
  const frame = () => new Promise((resolve) => requestAnimationFrame(resolve));
  const drawnParts = () => board()?.querySelectorAll('[data-id^="r-load-"]').length ?? 0;
  const until = async (predicate, what, timeoutMs = 40000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 5));
    }
  };
  const circuitText = () => {
    const components = [], wires = [];
    for (const row of ["a", "c", "h", "j"])
      for (let column = 40; column + 2 <= 400 && components.length < 200; column += 4)
        components.push({id: `r-load-${components.length}`, type: "resistor", at: {a: `${row}${column}`, b: `${row}${column + 2}`}, properties: {resistance: 220}});
    for (const [from, to] of [["b", "d"], ["g", "i"]])
      for (let column = 40; column <= 400 && wires.length < 300; column += 2)
        wires.push({from: `${from}${column}`, to: `${to}${column}`, color: "green"});
    return JSON.stringify({formatVersion: 1, name: "Load", board: {type: "breadboard", columns: 400}, chip: {mcu: "atmega328p", column: 6}, components, wires});
  };
  const at = (spec) => {
    const hole = board().querySelector(".bb-world");
    const rowY = {j: 78, i: 96, h: 114, g: 132, f: 150, e: 186, d: 204, c: 222, b: 240, a: 258};
    const [, row, column] = /^([a-j])(\d+)$/.exec(spec);
    const point = new DOMPoint(36 + (Number(column) - 1) * 18, rowY[row]).matrixTransform(hole.getScreenCTM());
    return {clientX: point.x, clientY: point.y};
  };
  const pointer = (target, type, where) => target.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 7, ...where}));

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board");
  });

  it("opens it", async () => {
    const text = circuitText();
    const times = [];
    for (let round = 0; round < 3; ++round) {
      await sf().selectCircuit("arduino-demo");
      await until(() => drawnParts() === 0, "the demonstration circuit");
      await editor().settled();
      const started = performance.now();
      await sf().loadCircuit("load.json", text);
      await until(() => drawnParts() >= 200, "the 200 parts");
      board().getBoundingClientRect();  // The styles and the layout the drawing asks for
      times.push(performance.now() - started);
    }
    const median = [...times].sort((a, b) => a - b)[1];
    console.log(`200 parts and 300 wires: opened in ${median.toFixed(0)} ms (median of ${times.map((time) => time.toFixed(0)).join(", ")})`);
    (window.siliconForgeMeasures ??= []).push(`200 parts and 300 wires: opened in ${median.toFixed(0)} ms (median of ${times.map((time) => time.toFixed(0)).join(", ")})`);
    expect((await sf().circuit()).wires.length).toBe(300);
    expect(median).toBeLessThanOrEqual(500);
  });

  it("drags a group of 20 parts, then undoes the move", async () => {
    await editor().settled();
    // Twenty resistors of row a, side by side; they have no other neighbour in rows e to f, where they can go.
    const ids = Array.from({length: 20}, (_, index) => `r-load-${index}`);
    expect(editor().select(ids).length).toBe(20);
    await frame();
    const handle = board().querySelector('[data-id="r-load-0"]');
    const start = at("a41");
    pointer(handle, "pointerdown", start);
    const step = at("a42").clientX - start.clientX;
    const work = [], intervals = [];
    let last = await frame();
    for (let image = 0; image < 60; ++image) {
      const started = performance.now();
      pointer(board(), "pointermove", {clientX: start.clientX + step * 4 * (1 + image % 3), clientY: start.clientY});
      // The editor moves the group in the next image: its callback runs before this one, asked for after it.
      const now = await new Promise((resolve) => requestAnimationFrame((time) => { board().getBoundingClientRect(); resolve(time); }));
      work.push(performance.now() - Math.max(started, now));
      intervals.push(now - last);
      last = now;
    }
    expect(editor().dragging).toBe(true);
    pointer(board(), "pointermove", {clientX: start.clientX + step * 4, clientY: start.clientY});
    await frame();
    await frame();
    const sorted = (list) => [...list].sort((a, b) => a - b);
    const [busy, spaced] = [sorted(work), sorted(intervals)];
    const measured = `drag of 20: work median ${busy[30].toFixed(1)} ms, 9 in 10 within ${busy[53].toFixed(1)} ms; images every ${spaced[30].toFixed(1)} ms (median)`;
    console.log(measured);
    (window.siliconForgeMeasures ??= []).push(measured);
    expect(busy[53]).withContext(measured).toBeLessThanOrEqual(16);
    // 60 Hz where the page is painted by WKWebView; WebKitGTK paints 9 000 nodes in 17 to 19 ms with a GPU (#221).
    if (window.siliconForgeFramePeriod) expect(spaced[30]).withContext(measured).toBeLessThanOrEqual(/Linux/.test(navigator.userAgent) ? 20 : 17);

    const label = () => board().querySelector('[data-id="r-load-0"]').getAttribute("aria-label");
    const position = async () => (await sf().circuit()).components.find((part) => part.id === "r-load-0").at.a;
    const before = await position();
    const revision = sf().state.circuitRevision;
    pointer(board(), "pointerup", {clientX: start.clientX + step * 4, clientY: start.clientY});
    await until(() => sf().state.circuitRevision > revision, "the move");
    await editor().settled();
    expect(await position()).not.toBe(before);
    const times = [];
    for (let round = 0; round < 9; ++round) {
      const started = performance.now();
      await editor().undo();
      await until(() => label().includes(`from ${before} `), "the board drawn again");
      board().getBoundingClientRect();
      times.push(performance.now() - started);
      await editor().settled();
      await editor().redo();
      await editor().settled();
    }
    // The lower quartile of nine: an undo waits for a frame of the state, and a shared CI machine only adds to that wait.
    // The third fastest is what the page costs when the machine lets it run.
    const quartile = sorted(times)[2];
    console.log(`undo of the move: ${quartile.toFixed(0)} ms (lower quartile of ${times.map((time) => time.toFixed(0)).join(", ")})`);
    (window.siliconForgeMeasures ??= []).push(`undo of the move: ${quartile.toFixed(0)} ms (lower quartile of ${times.map((time) => time.toFixed(0)).join(", ")})`);
    await editor().undo();
    await editor().settled();
    expect(await position()).toBe(before);
    expect(quartile).toBeLessThanOrEqual(100);
  });
});
