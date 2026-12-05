// Several parts at once in the circuit editor (#120, ADR 0013): lasso and Shift+click, a group moved as one batch,
// duplicate, copy and paste through a ghost under the pointer, and quarter turns. The application starts on arduino-demo
// with blink.hex.
jasmine.getEnv().configure({random: false});

describe("Circuit editor, several parts", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const layer = (id) => document.querySelector(`#breadboard [data-id="${CSS.escape(id)}"]`);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${typeof what === "function" ? what() : what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const centre = (element) => {
    const box = element.getBoundingClientRect();
    return {clientX: box.x + box.width / 2, clientY: box.y + box.height / 2};
  };
  /** The point of the screen of a hole ("h18"), as ui/breadboard.js places it. */
  const screenOf = (spec) => {
    const rowY = {j: 78, i: 96, h: 114, g: 132, f: 150, e: 186, d: 204, c: 222, b: 240, a: 258};
    const [, row, column] = /^([a-j])(\d+)$/.exec(spec);
    const point = new DOMPoint(36 + (Number(column) - 1) * 18, rowY[row]).matrixTransform(board().getScreenCTM());
    return {clientX: point.x, clientY: point.y};
  };
  const pointer = (target, type, at, options = {}) => target.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 11, ...at, ...options}));
  const key = (name, options = {}) => document.body.dispatchEvent(new KeyboardEvent("keydown", {key: name, bubbles: true, cancelable: true, ...options}));
  /** Waits for the circuit to change after an action; false when it did not (the editor or the C++ refused). */
  const changes = async (action, timeoutMs = 6000) => {
    const before = JSON.stringify(await sf().circuit());
    await action();
    const deadline = performance.now() + timeoutMs;
    while (JSON.stringify(await sf().circuit()) === before) {
      if (performance.now() > deadline) return false;
      await new Promise((resolve) => setTimeout(resolve, 30));
    }
    await editor().settled();
    return true;
  };
  const part = async (id) => (await sf().circuit()).components.find((component) => component.id === id);
  const warnings = [];

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => layer("led-d13") !== null && layer("wire-5") !== null, "the board", 20000);
    for (const level of ["warn", "error"]) {
      const original = console[level];
      console[level] = (...args) => { warnings.push(args.join(" ")); original.apply(console, args); };
    }
    window.addEventListener("error", (event) => warnings.push(String(event.message)));
    // The system clipboard of the test machine is not this page's: copies reach a stand-in, pastes come as paste events.
    try { Object.defineProperty(navigator, "clipboard", {configurable: true, value: {writeText: async () => {}, readText: async () => ""}}); } catch { /* Kept */ }
  }, 40000);

  it("selects with a lasso exactly the parts it touches, and Shift+click takes one out", async () => {
    // The blinking LED changes its outline (its glow): paused, every part keeps the box the lasso and the test measure.
    await sf().pause();
    await sf().waitFor((state) => !state.running, 5000);
    // From the channel of the board (no hole there: a drag from a free hole draws a wire, #121) to below the LED of D6.
    const led = layer("led-d6").getBoundingClientRect();
    const channel = new DOMPoint(36 + 22 * 18 - 9, 168).matrixTransform(board().getScreenCTM());
    const start = {clientX: Math.min(channel.x, led.left - 4), clientY: channel.y};
    const end = {clientX: led.right + 4, clientY: led.bottom + 2};
    pointer(board(), "pointerdown", start);
    pointer(board(), "pointermove", {clientX: start.clientX + 6, clientY: start.clientY + 6});
    pointer(board(), "pointermove", end);
    await new Promise((resolve) => requestAnimationFrame(resolve));
    pointer(board(), "pointerup", end);
    const touched = [...document.querySelectorAll("#breadboard [data-id]")].filter((element) => {
      const box = element.getBBox();
      const from = new DOMPoint(start.clientX, start.clientY).matrixTransform(board().getScreenCTM().inverse());
      const to = new DOMPoint(end.clientX, end.clientY).matrixTransform(board().getScreenCTM().inverse());
      return box.x <= to.x && box.x + box.width >= from.x && box.y <= to.y && box.y + box.height >= from.y;
    }).map((element) => element.dataset.id).sort();
    expect(touched).toContain("led-d6");
    expect([...editor().selection].sort()).toEqual(touched);
    expect(document.querySelector("#breadboard .ce-group-frame") !== null || touched.length === 1).toBe(true);
    // Shift+click on the LED takes it out.
    const at = centre(layer("led-d6"));
    pointer(layer("led-d6").firstElementChild, "pointerdown", at, {shiftKey: true});
    pointer(board(), "pointerup", at, {shiftKey: true});
    expect(editor().selection).not.toContain("led-d6");
    expect(editor().selection.length).toBe(touched.length - 1);
    key("Escape");
    expect(editor().selection).toEqual([]);
  });

  it("moves two resistors by one column, each into the old hole of the other, and takes them back with one undo", async () => {
    const original = await sf().circuit();
    expect(await changes(() => editor().edit({op: "batch", operations: [
      {op: "add", id: "ra", type: "resistor", at: {a: "i24", b: "i26"}},
      {op: "add", id: "rb", type: "resistor", at: {a: "i25", b: "i27"}}]}))).toBe(true);
    await until(() => layer("ra") && layer("rb"), "the two resistors");
    const added = await sf().circuit();
    editor().select(["ra", "rb"]);
    expect(document.querySelector("#breadboard .ce-pill .bb-limits").textContent).toBe("2 components");
    // Dragged by one hole: one batch of moves.
    const from = centre(layer("ra"));
    const step = 18 * board().getScreenCTM().a;
    pointer(layer("ra").firstElementChild, "pointerdown", from);
    pointer(board(), "pointermove", {clientX: from.clientX + 5, clientY: from.clientY});
    pointer(board(), "pointermove", {clientX: from.clientX + step, clientY: from.clientY});
    expect(await changes(() => pointer(board(), "pointerup", {clientX: from.clientX + step, clientY: from.clientY}))).toBe(true);
    expect((await part("ra")).at).toEqual({a: "i25", b: "i27"});
    expect((await part("rb")).at).toEqual({a: "i26", b: "i28"});
    expect(await changes(() => editor().undo())).toBe(true);
    expect(await sf().circuit()).toEqual(added);
    // The arrows and Delete act on the group as one edit too.
    editor().select(["ra", "rb"]);
    expect(await changes(() => key("ArrowLeft"))).withContext(`${editor().selection} / ${document.querySelector('#breadboard [aria-live="polite"]').textContent} / ${document.activeElement?.tagName} / sel "${window.getSelection()?.toString().slice(0, 60)}" / revision ${sf().state.circuitRevision}`).toBe(true);
    expect((await part("ra")).at).toEqual({a: "i23", b: "i25"});
    expect(await changes(() => key("Delete"), 2000)).toBe(true);
    expect(await part("ra")).toBeUndefined();
    expect(await part("rb")).toBeUndefined();
    await changes(() => editor().undo());
    await changes(() => editor().undo());
    expect(await sf().circuit()).toEqual(added);
    await changes(() => editor().undo());
    expect(await sf().circuit()).toEqual(original);
  }, 60000);

  it("copies an LED, its resistor and their wire, and pastes them three columns further: the copy lights with its pin", async () => {
    editor().select(["r-d13", "led-d13", "wire-5"]);
    key("c", {ctrlKey: true});
    const fragment = editor().clipboard;
    expect(fragment.siliconforge).toBe("circuit-fragment");
    expect(fragment.components.map((component) => component.type)).toEqual(["resistor", "led"]);
    expect(fragment.wires.length).toBe(1);
    // A paste from the system clipboard arms the ghost under the pointer; a click there places it.
    const target = screenOf("h18");
    pointer(board(), "pointermove", target);
    const transfer = new DataTransfer();
    transfer.setData("text/plain", JSON.stringify(fragment));
    document.body.dispatchEvent(new ClipboardEvent("paste", {clipboardData: transfer, bubbles: true, cancelable: true}));
    await until(() => editor().armed && document.querySelector("#breadboard .ce-ghost [data-type='led']") !== null, "the ghost");
    pointer(board(), "pointermove", target);
    await new Promise((resolve) => requestAnimationFrame(resolve));
    expect(await changes(() => { pointer(board(), "pointerdown", target); pointer(board(), "pointerup", target); })).toBe(true);
    expect(editor().armed).toBe(false);
    await until(() => editor().selection.includes("led-1"), "the copy selected");
    const circuit = await sf().circuit();
    const copy = circuit.components.find((component) => component.id === "led-1");
    expect(copy.at).toEqual({anode: "f25", cathode: "f26"});
    expect(circuit.components.find((component) => component.id === "resistor-1").at).toEqual({a: "h18", b: "h25"});
    expect(circuit.wires.at(-1)).toEqual(jasmine.objectContaining({from: "j26", to: "T-26"}));
    expect(copy.properties.color).toBe("red");
    expect([...editor().selection].sort()).toEqual(["led-1", "resistor-1", circuit.wires.at(-1).id].sort());
    // D10 high: the copied LED lights.
    await sf().run();
    await sf().setPin("D10", 1);
    await sf().waitFor((state) => (state.components?.["led-1"]?.brightness ?? 0) > 0.5, 5000);
    await sf().setPin("D10", 2);
    await changes(() => editor().undo());
  }, 30000);

  it("leaves Ctrl+A, Ctrl+C and Ctrl+X to the rest of the page when another control has the focus", async () => {
    editor().select("r-d13");
    const before = editor().clipboard;
    document.getElementById("run").focus();
    for (const letter of ["a", "c", "x"])
      document.getElementById("run").dispatchEvent(new KeyboardEvent("keydown", {key: letter, ctrlKey: true, bubbles: true, cancelable: true}));
    document.getElementById("run").blur();
    expect(editor().selection).toEqual(["r-d13"]);
    expect(editor().clipboard).toBe(before);
    expect((await sf().circuit()).components.some((part) => part.id === "r-d13")).toBe(true);
    key("Escape");
  });

  it("pastes nothing from a clipboard that holds any other text, without an error", async () => {
    const before = await sf().circuit();
    const count = warnings.length;
    for (const text of ["hello", "{\"siliconforge\": \"circuit-fragment\", \"components\": [{\"type\": 3}]}", "[1, 2]"]) {
      const transfer = new DataTransfer();
      transfer.setData("text/plain", text);
      document.body.dispatchEvent(new ClipboardEvent("paste", {clipboardData: transfer, bubbles: true, cancelable: true}));
    }
    await new Promise((resolve) => setTimeout(resolve, 300));
    expect(editor().armed).toBe(false);
    expect(await sf().circuit()).toEqual(before);
    expect(warnings.slice(count)).toEqual([]);
  });

  it("pastes the last copy of the page over an older fragment, waits for a pending copy and says why it pastes nothing (#153)", async () => {
    const original = Object.getOwnPropertyDescriptor(navigator, "clipboard");
    const stub = (writeText, readText) => Object.defineProperty(navigator, "clipboard", {configurable: true, value: {writeText, readText}});
    const refused = async () => { throw new DOMException("refused", "NotAllowedError"); };
    const pasteText = (text) => {
      const transfer = new DataTransfer();
      transfer.setData("text/plain", text);
      document.body.dispatchEvent(new ClipboardEvent("paste", {clipboardData: transfer, bubbles: true, cancelable: true}));
    };
    const said = () => [...document.querySelectorAll(".ce-toast")].map((toast) => toast.textContent).join(" / ");
    const armedTypes = () => [...document.querySelectorAll("#breadboard .ce-ghost [data-type]")].map((part) => part.dataset.type);
    try {
      // The LED is copied, then the resistor while the system refuses: it still holds the LED, the resistor is pasted.
      stub(async () => {}, async () => "");
      editor().select("led-d13");
      key("c", {ctrlKey: true});
      const older = JSON.stringify(editor().clipboard);
      let refuse;
      stub(() => new Promise((resolve, reject) => { refuse = () => reject(new DOMException("refused", "NotAllowedError")); }), async () => older);
      editor().select("r-d13");
      key("c", {ctrlKey: true});
      pointer(board(), "pointermove", screenOf("h18"));
      // Pasted before the refusal is known: nothing yet, then the resistor, and a message meanwhile.
      pasteText(older);
      await until(() => said().includes("Waiting for the system clipboard"), () => `the waiting message, got "${said()}"`);
      expect(editor().armed).toBe(false);
      refuse();
      await until(() => editor().armed && armedTypes().length > 0, "the ghost of the last copy");
      expect(armedTypes()).toEqual(["resistor"]);
      editor().disarm();
      // Escape while a paste waits drops it: the answer of the clipboard arms nothing.
      stub(() => new Promise((resolve, reject) => { refuse = () => reject(new DOMException("refused", "NotAllowedError")); }), async () => older);
      editor().select("r-d13");
      key("c", {ctrlKey: true});
      pasteText(older);
      key("Escape");
      refuse();
      await new Promise((resolve) => setTimeout(resolve, 300));
      expect(editor().armed).toBe(false);
      // A paste that waited for a write which succeeds pastes that copy, not the text it came with; a redraw of the
      // circuit meanwhile does not drop it.
      let accept;
      stub(() => new Promise((resolve) => { accept = resolve; }), async () => older);
      editor().select("r-d13");
      key("c", {ctrlKey: true});
      pointer(board(), "pointermove", screenOf("h18"));
      pasteText(older);
      expect(await changes(() => editor().edit({op: "add", id: "redraw", type: "resistor", at: {a: "i24", b: "i26"}}))).toBe(true);
      expect(editor().armed).toBe(false);
      accept();
      await until(() => editor().armed && armedTypes().length > 0, "the ghost of the copy just written");
      expect(armedTypes()).toEqual(["resistor"]);
      editor().disarm();
      await changes(() => editor().undo());
      // Other text copied elsewhere: nothing is pasted, and the page says so.
      pasteText("copied elsewhere");
      await until(() => said().includes("Nothing pasted"), () => `the message, got "${said()}"`);
      expect(editor().armed).toBe(false);
      // The same after a copy that reached the system clipboard.
      stub(async () => {}, refused);
      key("c", {ctrlKey: true});
      await new Promise((resolve) => setTimeout(resolve, 100));
      pasteText("hello");
      await until(() => said().includes("Nothing pasted"), () => `the message, got "${said()}"`);
      expect(editor().armed).toBe(false);
    } finally {
      if (original) Object.defineProperty(navigator, "clipboard", original);
      else stub(async () => {}, async () => "");
      editor().disarm();
      key("Escape");
    }
  });

  it("pastes the fragment of the page over other text after a copy the system clipboard refused, and only then (#153)", async () => {
    const original = Object.getOwnPropertyDescriptor(navigator, "clipboard");
    const holding = {text: "hello"};
    const refuse = (before) => Object.defineProperty(navigator, "clipboard", {configurable: true, value: {
      writeText: async () => { throw new DOMException("refused", "NotAllowedError"); }, readText: async () => before}});
    const pasteText = (text) => {
      const transfer = new DataTransfer();
      transfer.setData("text/plain", text);
      document.body.dispatchEvent(new ClipboardEvent("paste", {clipboardData: transfer, bubbles: true, cancelable: true}));
    };
    try {
      // The copy is refused while the system clipboard holds "hello": pasting does something.
      refuse(holding.text);
      editor().select("led-d13");
      key("c", {ctrlKey: true});
      await new Promise((resolve) => setTimeout(resolve, 100));
      pointer(board(), "pointermove", screenOf("h18"));
      pasteText("hello");
      await until(() => editor().armed, "the ghost of the fragment of the page");
      editor().disarm();
      // Something else was copied elsewhere since: that text is not the one of the refusal, and nothing happens.
      pasteText("another text");
      await new Promise((resolve) => setTimeout(resolve, 300));
      expect(editor().armed).toBe(false);
      // Refused, and the clipboard cannot be read either: what is there cannot be compared, the fragment of the page is pasted.
      Object.defineProperty(navigator, "clipboard", {configurable: true, value: {
        writeText: async () => { throw new DOMException("refused", "NotAllowedError"); }, readText: async () => { throw new DOMException("refused", "NotAllowedError"); }}});
      key("c", {ctrlKey: true});
      await new Promise((resolve) => setTimeout(resolve, 100));
      pasteText("whatever was there");
      await until(() => editor().armed, "the ghost of the fragment of the page, the clipboard being unreadable");
      editor().disarm();
      // A copy that reached the system clipboard leaves other text alone, as before.
      Object.defineProperty(navigator, "clipboard", {configurable: true, value: {writeText: async () => {}, readText: async () => ""}});
      key("c", {ctrlKey: true});
      await new Promise((resolve) => setTimeout(resolve, 100));
      pasteText("hello");
      await new Promise((resolve) => setTimeout(resolve, 300));
      expect(editor().armed).toBe(false);
    } finally {
      if (original) Object.defineProperty(navigator, "clipboard", original);
      else Object.defineProperty(navigator, "clipboard", {configurable: true, value: {writeText: async () => {}, readText: async () => ""}});
      editor().disarm();
      key("Escape");
    }
  });

  it("duplicates an LED ten times without overlap, then says when the board is full", async () => {
    const original = await sf().circuit();
    editor().select("led-d13");
    for (let copy = 0; copy < 10; ++copy) {
      const before = editor().selection[0];
      expect(await changes(() => key("d", {ctrlKey: true}))).withContext(`copy ${copy + 1}`).toBe(true);
      await until(() => editor().selection.length === 1 && editor().selection[0] !== before, `copy ${copy + 1} selected`);
    }
    let circuit = await sf().circuit();
    const leds = circuit.components.filter((component) => component.type === "led");
    expect(leds.length).toBe(original.components.filter((component) => component.type === "led").length + 10);
    const holes = leds.flatMap((led) => Object.values(led.at));
    expect(new Set(holes).size).toBe(holes.length);
    expect(editor().selection.length).toBe(1);
    expect(editor().selection[0]).toMatch(/^led-\d+$/);
    // Until the board is full: a message, and nothing more.
    let full = false;
    for (let copy = 0; copy < 400 && !full; ++copy) {
      const before = editor().selection[0];
      if (await changes(() => key("d", {ctrlKey: true}), 800)) { await until(() => editor().selection[0] !== before, "the copy selected"); continue; }
      full = [...document.querySelectorAll("#breadboard .ce-toast")].some((toast) => toast.textContent.includes("No free place left"));
    }
    expect(full).toBe(true);
    // A last copy may still be looking for its place (it waits for the board to be drawn): let it finish first.
    await new Promise((resolve) => setTimeout(resolve, 2500));
    await sf().selectCircuit("arduino-demo");
    await until(async () => (await sf().circuit()).components.length === original.components.length && layer("led-d13") !== null, "the demonstration circuit again");
    await editor().settled();
    await until(() => layer("pot-a0") !== null && layer("r-d13") !== null, "every part drawn");
  }, 120000);

  it("turns a part a quarter turn with Shift+R, and the ghost of a paste too", async () => {
    await until(() => editor().select("pot-a0").length === 1, "the potentiometer selected");
    expect(await changes(() => editor().rotate())).toBe(true);
    const turned = await part("pot-a0");
    expect(turned.rotation).toBe(90);
    expect(turned.at).toEqual({a: "g2", wiper: "f2", b: "e2"});
    // Turned, it still moves: its footprint is checked turned.
    await until(() => layer("pot-a0")?.getAttribute("aria-label").includes("e2"), "the turned potentiometer drawn");
    editor().select("pot-a0");
    expect(await changes(() => key("ArrowLeft"))).toBe(true);
    expect((await part("pot-a0")).at).toEqual({a: "g1", wiper: "f1", b: "e1"});
    await changes(() => editor().undo());
    await changes(() => editor().undo());
    // A resistor stays in its row: the refusal says so.
    editor().select("r-d13");
    expect(await changes(() => key("R", {shiftKey: true}), 1500)).toBe(false);
    await until(() => document.querySelector('#breadboard [aria-live="polite"]').textContent.includes("half turns only"), "the refusal");
    // The ghost of an LED does not turn by a quarter turn, as the rotate operation would refuse it.
    pointer(board(), "pointermove", screenOf("h27"));
    await editor().arm({siliconforge: "circuit-fragment", components: [{type: "led", at: {anode: "h27", cathode: "h28"}}], wires: []});
    key("R", {shiftKey: true});
    await until(() => document.querySelector('#breadboard [aria-live="polite"]').textContent.includes("does not turn by a quarter turn"), "the refusal");
    editor().disarm();
    // The ghost of a wire turns before it is placed.
    pointer(board(), "pointermove", screenOf("h27"));
    await editor().arm({siliconforge: "circuit-fragment", components: [], wires: [{from: "h27", to: "h29", color: "green"}]});
    key("R", {shiftKey: true});
    pointer(board(), "pointermove", screenOf("h27"));
    await new Promise((resolve) => requestAnimationFrame(resolve));
    expect(await changes(() => { pointer(board(), "pointerdown", screenOf("h27")); pointer(board(), "pointerup", screenOf("h27")); })).toBe(true);
    expect((await sf().circuit()).wires.at(-1)).toEqual(jasmine.objectContaining({from: "h27", to: "f27", color: "green"}));
    await changes(() => editor().undo());
    key("Escape");
  }, 30000);

  it("draws every rendering module in the orientations its footprint allows, without an error", async () => {
    // The types of the built-in circuits, with their footprints and the names of their terminals.
    const types = {};
    for (const name of await sf().circuits()) {
      if (name === "lcd1602-tipiduino") continue;  // A circuit of a working copy, not of the repository
      await sf().selectCircuit(name);
      await until(async () => (await sf().circuit())?.id === name, `the ${name} circuit`, 20000);
      const circuit = await sf().circuit();
      for (const component of circuit.components) types[component.type] ??= {footprint: circuit.types[component.type].footprint, terminals: Object.keys(component.at)};
      if (circuit.wires.length) types.wire ??= {footprint: circuit.types.wire.footprint, terminals: ["from", "to"]};
    }
    await sf().selectCircuit("arduino-demo");
    await until(async () => (await sf().circuit())?.id === "arduino-demo" && layer("led-d13") !== null, "the demonstration circuit");
    await editor().settled();
    const count = warnings.length;
    const rows = ["j", "i", "h", "g", "f", "e", "d", "c", "b", "a"];
    let drawn = 0;
    for (const [type, {footprint, terminals}] of Object.entries(types)) {
      // Where the terminals are, before any turn: the offsets of a fixed footprint, else a row at the shortest span.
      const offsets = footprint.kind === "fixed" ? footprint.offsets
        : Object.fromEntries(terminals.map((name, index) => [name, [index * (footprint.minimum ?? 3), 0]]));
      const turns = footprint.kind === "fixed" && footprint.rotatable === false ? [0] : [0, 1, 2, 3];
      for (const turn of turns) {
        const [x0, y0] = offsets[terminals[0]] ?? Object.values(offsets)[0];
        const at = {};
        let inside = true;
        for (const [name, [x, y]] of Object.entries(offsets)) {
          let [dx, dy] = [x - x0, y - y0];
          for (let k = 0; k < turn; ++k) [dx, dy] = [-dy, dx];
          const row = rows[3 + dy];
          if (!row || 20 + dx < 1) { inside = false; break; }
          at[name] = `${row}${20 + dx}`;
        }
        if (!inside) continue;
        const fragment = type === "wire"
          ? {siliconforge: "circuit-fragment", components: [], wires: [{from: at.from, to: at.to}]}
          : {siliconforge: "circuit-fragment", components: [{type, at, properties: {}, ...(turn && footprint.kind === "fixed" ? {rotation: 90 * turn} : {})}], wires: []};
        await editor().arm(fragment);
        // The board may still be drawn again for the chip the last circuit chose: the ghost follows it there.
        await until(() => document.querySelector("#breadboard .ce-ghost") !== null, `the ghost of ${type}`, 5000);
        expect(document.querySelector("#breadboard .ce-ghost")?.children.length).withContext(`${type} turned ${turn}`).toBe(1);
        expect(document.querySelector("#breadboard .ce-ghost [data-type]")?.children.length).withContext(`${type} turned ${turn} draws something`).toBeGreaterThan(0);
        editor().disarm();
        ++drawn;
      }
    }
    expect(Object.keys(types).length).toBeGreaterThan(12);
    expect(drawn).toBeGreaterThan(30);
    expect(warnings.slice(count)).toEqual([]);
  }, 120000);

  // Last: it leaves an empty circuit on the board.
  it("drops a paste waiting for the clipboard when another circuit is loaded meanwhile (#153)", async () => {
    const original = Object.getOwnPropertyDescriptor(navigator, "clipboard");
    let accept;
    try {
      Object.defineProperty(navigator, "clipboard", {configurable: true, value: {
        writeText: () => new Promise((resolve) => { accept = resolve; }), readText: async () => ""}});
      editor().select((await sf().circuit()).components.find((component) => component.type === "resistor").id);
      key("c", {ctrlKey: true});
      const transfer = new DataTransfer();
      transfer.setData("text/plain", "held before the copy");
      document.body.dispatchEvent(new ClipboardEvent("paste", {clipboardData: transfer, bubbles: true, cancelable: true}));
      const epoch = sf().state.circuitEpoch;
      await sf().loadCircuit("other.json", JSON.stringify({formatVersion: 1, name: "Other", board: {type: "breadboard", columns: 30},
        chip: {mcu: "atmega328p", column: 6}, components: [], wires: []}));
      await sf().waitFor((state) => state.circuitEpoch !== epoch, 5000);
      await until(async () => (await sf().circuit())?.name === "Other", "the empty circuit");
      await editor().settled();
      accept();
      await new Promise((resolve) => setTimeout(resolve, 300));
      expect(editor().armed).toBe(false);
      expect((await sf().circuit()).components).toEqual([]);
    } finally {
      if (original) Object.defineProperty(navigator, "clipboard", original);
      editor().disarm();
    }
  });
});
