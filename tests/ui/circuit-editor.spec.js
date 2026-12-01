// The circuit editor in the real window (#119, ADR 0013): every part of a circuit is selected, moved from hole to hole
// with the pointer and the arrows, deleted and undone. The page only sends edit operations; the C++ applies them while
// the chip keeps running, and the board draws again only what changed. The application starts on arduino-demo with
// blink.hex.
jasmine.getEnv().configure({random: false});

describe("Circuit editor", () => {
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
  const holesOf = (circuit, id) => {
    const component = circuit.components.find((part) => part.id === id);
    if (component) return component.at;
    const wire = circuit.wires.find((part) => part.id === id);
    return wire && {from: wire.from, to: wire.to};
  };
  const centre = (element) => {
    const box = element.getBoundingClientRect();
    return {clientX: box.x + box.width / 2, clientY: box.y + box.height / 2};
  };
  const pointer = (target, type, at) => target.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 9, ...at}));
  const key = (name, options = {}) => document.body.dispatchEvent(new KeyboardEvent("keydown", {key: name, bubbles: true, cancelable: true, ...options}));
  /** A click on a part, as a person does it: down on its drawing, up on the board. */
  const click = (id) => {
    const target = layer(id).firstElementChild ?? layer(id);
    const at = centre(layer(id));
    pointer(target, "pointerdown", at);
    pointer(board(), "pointerup", at);
  };
  /** Drags a part by (dx, dy) screen pixels. */
  const drag = (id, dx, dy) => {
    const target = layer(id).firstElementChild ?? layer(id);
    const from = centre(layer(id));
    pointer(target, "pointerdown", from);
    pointer(board(), "pointermove", {clientX: from.clientX + Math.sign(dx) * 5, clientY: from.clientY + Math.sign(dy) * 5});
    pointer(board(), "pointermove", {clientX: from.clientX + dx, clientY: from.clientY + dy});
    pointer(board(), "pointerup", {clientX: from.clientX + dx, clientY: from.clientY + dy});
    return {x: from.clientX + dx, y: from.clientY + dy};
  };
  const revision = () => sf().state.circuitRevision;
  /** Waits for a new circuit after an action; false when none came (the editor refused the gesture itself). */
  const changes = async (action, timeoutMs = 800) => {
    const before = revision();
    await action();
    const deadline = performance.now() + timeoutMs;
    while (revision() === before) {
      if (performance.now() > deadline) return false;
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
    return true;
  };
  const drawnFor = async (id) => until(() => layer(id) !== null, `the drawing of ${id}`);
  const pitch = () => 18 * board().getScreenCTM().a;

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board", 20000);
  }, 40000);

  it("selects every part, moves it by one hole with the pointer and with the arrows, and puts it back", async () => {
    for (const name of ["arduino-demo", "seven-segment"]) {
      if ((await sf().circuit()).id !== name) {
        await sf().selectCircuit(name);
        await until(async () => (await sf().circuit()).id === name && document.querySelectorAll("#breadboard [data-id]").length > 3, `the ${name} circuit`);
      }
      const original = await sf().circuit();
      const typeOf = (id) => original.components.find((part) => part.id === id)?.type ?? "wire";
      const ids = [...original.components.map((part) => part.id), ...original.wires.map((wire) => wire.id)];
      const byArrows = new Set(), byPointer = new Set();
      for (const id of ids) {
        await drawnFor(id);
        click(id);
        expect(editor().selection).withContext(id).toEqual([id]);
        expect(layer(id).classList).withContext(id).toContain("bb-selected");
        // With the arrows: the first direction where the part fits (a part boxed in by its neighbours may fit nowhere).
        for (const arrow of ["ArrowRight", "ArrowLeft", "ArrowDown", "ArrowUp"]) {
          if (!(await changes(() => key(arrow)))) continue;
          byArrows.add(typeOf(id));
          expect(holesOf(await sf().circuit(), id)).withContext(id).not.toEqual(holesOf(original, id));
          expect(editor().selection).withContext(`${id} still selected after the edit`).toEqual([id]);
          await changes(() => editor().undo());
          expect(holesOf(await sf().circuit(), id)).withContext(id).toEqual(holesOf(original, id));
          break;
        }
        // With the pointer: one hole to the side.
        for (const [dx, dy] of [[1, 0], [-1, 0], [0, 1], [0, -1]]) {
          await drawnFor(id);
          click(id);
          if (!(await changes(() => drag(id, dx * pitch(), dy * pitch())))) continue;
          byPointer.add(typeOf(id));
          expect(holesOf(await sf().circuit(), id)).withContext(id).not.toEqual(holesOf(original, id));
          await changes(() => editor().undo());
          break;
        }
      }
      // Every type of the circuit moved both ways.
      const types = [...new Set(ids.map(typeOf))].sort();
      expect([...byArrows].sort()).withContext(`${name}, with the arrows`).toEqual(types);
      expect([...byPointer].sort()).withContext(`${name}, with the pointer`).toEqual(types);
      expect(await sf().circuit()).toEqual(original);
      key("Escape");
      expect(editor().selection).toEqual([]);
    }
    await sf().selectCircuit("arduino-demo");
    await until(async () => (await sf().circuit()).id === "arduino-demo" && layer("led-d13") !== null, "the demonstration circuit");
  }, 240000);

  it("draws again only the part that moved", async () => {
    await drawnFor("button-d2");
    const before = new Map([...document.querySelectorAll("#breadboard [data-id]")].map((element) => [element.dataset.id, element]));
    editor().select("button-d2");
    layer("button-d2").focus();
    expect(await changes(() => key("ArrowLeft"))).toBe(true);
    await until(() => layer("button-d2") && layer("button-d2") !== before.get("button-d2"), "the button drawn again");
    expect(document.activeElement).toBe(layer("button-d2"));  // The focus follows the part drawn again
    expect(layer("button-d2").getAttribute("aria-label")).toContain("from c3 to c1");
    for (const [id, element] of before) if (id !== "button-d2") expect(layer(id)).withContext(id).toBe(element);
    await changes(() => editor().undo());
    // Three quick presses move it three holes, not one.
    editor().select("button-d2");
    for (let press = 0; press < 3; ++press) key("ArrowRight");
    await until(async () => (await sf().circuit()).components.find((part) => part.id === "button-d2").at.a === "c7", "three holes to the right", 5000);
    for (let undo = 0; undo < 3; ++undo) await changes(() => editor().undo());
  });

  it("slides the chip by one column, and puts it back when a leg would land on a taken hole", async () => {
    const chip = document.querySelector("#breadboard .bb-chip-body");
    const at = centre(chip);
    pointer(chip, "pointerdown", at);
    pointer(board(), "pointerup", at);
    expect(editor().selection).toEqual([":chip"]);
    // A pin driven from the page stays driven, and shown so, when the chip slides (the board is drawn again).
    document.querySelector('#breadboard .bb-io[data-pin="PD7"]').dispatchEvent(new MouseEvent("click", {bubbles: true}));
    await until(() => document.querySelector('#breadboard .bb-io[data-pin="PD7"]')?.dataset.forced === "high", "PD7 driven high");
    expect(await changes(() => key("ArrowLeft"))).toBe(true);
    expect((await sf().circuit()).chip.column).toBe(5);
    await until(() => Number(document.querySelector("#breadboard .bb-chip-body")?.getAttribute("x")) < 36 + 4 * 18 - 9, () => `the chip drawn in column 5 (x ${document.querySelector("#breadboard .bb-chip-body")?.getAttribute("x")}, ${document.querySelectorAll("#breadboard .bb-chip-body").length} bodies, revision ${sf().state.chipRevision}:${sf().state.circuitRevision})`);
    await sf().waitFor(() => document.querySelector('#breadboard .bb-io[data-pin="PD7"]')?.dataset.forced === "high", 3000);
    expect(sf().pin("PD7").state).toBe(sf().pinState.high);
    for (let click = 0; click < 2; ++click)  // High, low, released
      document.querySelector('#breadboard .bb-io[data-pin="PD7"]').dispatchEvent(new MouseEvent("click", {bubbles: true}));
    await changes(() => editor().undo());
    // The board is drawn again for a chip that moved: wait for the new one.
    await until(async () => (await sf().circuit()).chip.column === 6 && document.querySelector("#breadboard .bb-chip-body")?.isConnected
                && Number(document.querySelector("#breadboard .bb-chip-body").getAttribute("x")) > 36 + 4 * 18, "the chip back in column 6");
    // Three columns to the right, a leg would go in f22, the anode of the LED: the chip comes back, the circuit stays.
    const body = document.querySelector("#breadboard .bb-chip-body");
    const from = centre(body);
    pointer(body, "pointerdown", from);
    pointer(board(), "pointermove", {clientX: from.clientX + 6, clientY: from.clientY});
    pointer(board(), "pointermove", {clientX: from.clientX + 3 * pitch(), clientY: from.clientY});
    expect(await changes(() => pointer(board(), "pointerup", {clientX: from.clientX + 3 * pitch(), clientY: from.clientY}))).toBe(false);
    expect((await sf().circuit()).chip.column).toBe(6);
    expect(document.querySelector("#breadboard .bb-chip").getAttribute("transform")).toBeNull();
    const refused = await sf().circuitEditor.edit({op: "setChip", column: 9}).then(() => null, (error) => error);
    expect(refused.code).toBe("siliconforge.invalidEdit");
    expect(refused.message).toContain("f22, taken by led-d13");
    key("Escape");
  }, 30000);

  it("refuses a move onto taken holes: the circuit stays, the reason shows where the part was dropped and is announced", async () => {
    const before = await sf().circuit();
    click("r-d6");
    // Far beyond the end of the board, after a valid place on the way: no place within two holes.
    const from = centre(layer("r-d6"));
    pointer(layer("r-d6").firstElementChild, "pointerdown", from);
    pointer(board(), "pointermove", {clientX: from.clientX + 5, clientY: from.clientY});
    pointer(board(), "pointermove", {clientX: from.clientX + pitch(), clientY: from.clientY});
    await new Promise((resolve) => requestAnimationFrame(resolve));
    pointer(board(), "pointermove", {clientX: from.clientX + 60 * pitch(), clientY: from.clientY});
    await new Promise((resolve) => requestAnimationFrame(resolve));
    expect(await changes(() => pointer(board(), "pointerup", {clientX: from.clientX + 60 * pitch(), clientY: from.clientY}))).toBe(false);
    expect(await sf().circuit()).toEqual(before);
    const message = [...document.querySelectorAll("#breadboard .ce-toast-at")].at(-1);
    expect(message).toBeDefined();
    expect(message.textContent).toContain("Drop on free holes");
    await until(() => document.querySelector('#breadboard [aria-live="polite"]').textContent.includes("No free place"), "the announcement");
    expect(layer("r-d6").getAttribute("transform")).toBeNull();
    key("Escape");
  });

  it("deletes a part and undoes it with Ctrl+Z, the LED blinking on without a reset", async () => {
    await sf().run();
    const original = await sf().circuit();
    await sf().waitFor((state) => (state.components?.["led-d13"]?.brightness ?? 0) > 0.5, 5000);
    const cycles = sf().state.cycles;
    editor().select("led-d13");
    expect(await changes(() => key("Delete"), 2000)).toBe(true);
    expect((await sf().circuit()).components.some((part) => part.id === "led-d13")).toBe(false);
    expect(document.querySelector("#breadboard .ce-toast:not(.ce-toast-at)").textContent).toContain("Deleted led-d13 · Undo");
    // Another edit: the message goes, so that its Undo cannot take back something else.
    expect(await changes(() => editor().edit({op: "setProperty", id: "r-d13", name: "resistance", value: 330}))).toBe(true);
    await until(() => document.querySelector("#breadboard .ce-toast:not(.ce-toast-at)") === null, "the deletion message gone");
    expect(await changes(() => editor().undo())).toBe(true);
    expect(await changes(() => key("z", {ctrlKey: true}))).toBe(true);
    expect(await sf().circuit()).toEqual(original);
    await sf().waitFor((state) => (state.components?.["led-d13"]?.brightness ?? 1) < 0.1, 5000);
    await sf().waitFor((state) => (state.components?.["led-d13"]?.brightness ?? 0) > 0.5, 5000);
    expect(sf().state.cycles).toBeGreaterThan(cycles);  // No reset: the time of the chip went on
    // Redo deletes it again, the undo button brings it back.
    expect(await changes(() => key("z", {ctrlKey: true, shiftKey: true}))).toBe(true);
    expect(document.querySelector("#breadboard .ce-history button:first-child").disabled).toBe(false);
    expect(await changes(() => document.querySelector("#breadboard .ce-history button:first-child").click())).toBe(true);
    expect(await sf().circuit()).toEqual(original);
  });

  it("keeps the push button pressed by a click, and the chip undeletable", async () => {
    await drawnFor("button-d2");
    const button = layer("button-d2");
    pointer(button, "pointerdown", centre(button));
    await sf().waitFor((state) => state.components?.["button-d2"]?.pressed === true, 3000);
    pointer(button, "pointerup", centre(button));
    pointer(board(), "pointerup", centre(button));
    await sf().waitFor((state) => state.components?.["button-d2"]?.pressed === false, 3000);
    // While another control of the page has the focus, Delete and the arrows leave the selection alone.
    editor().select("r-d13");
    document.getElementById("run").focus();
    for (const name of ["Delete", "ArrowRight"])
      expect(await changes(() => document.getElementById("run").dispatchEvent(new KeyboardEvent("keydown", {key: name, bubbles: true, cancelable: true})))).toBe(false);
    document.getElementById("run").blur();
    // Selected, the button still presses by a click; the potentiometer moves without turning.
    editor().select("button-d2");
    pointer(layer("button-d2"), "pointerdown", centre(layer("button-d2")));
    pointer(board(), "pointerup", centre(layer("button-d2")));
    await sf().waitFor((state) => state.components?.["button-d2"]?.pressed === false, 3000);
    const position = sf().state.components["pot-a0"].position;
    click("pot-a0");
    expect(await changes(async () => { await drawnFor("pot-a0"); drag("pot-a0", 18 * board().getScreenCTM().a, 0); })).toBe(true);
    await sf().waitFor((state) => state.circuitRevision > 0, 1000);
    expect(sf().state.components["pot-a0"].position).toBe(position);
    await changes(() => editor().undo());
    editor().select(":chip");
    expect(await changes(() => key("Delete"))).toBe(false);
    expect(document.querySelector("#breadboard .ce-help").textContent).toContain("cannot be deleted");
    key("Escape");
  });

  it("names every part for assistive technologies, and selects and removes by id", async () => {
    expect(layer("r-d13").getAttribute("aria-label")).toBe("Resistor r-d13, 220 Ω, from h15 to h22");
    // One stop in the order of Tab, the selected part; Tab goes from part to part, and leaves the board after the last.
    editor().select("r-d13");
    expect(layer("r-d13").getAttribute("tabindex")).toBe("0");
    expect(layer("led-d13").getAttribute("tabindex")).toBe("-1");
    layer("r-d13").focus();
    const tab = (shiftKey = false) => document.activeElement.dispatchEvent(new KeyboardEvent("keydown", {key: "Tab", shiftKey, bubbles: true, cancelable: true}));
    expect(tab()).toBe(false);  // Handled: the next part in reading order
    expect(editor().selection.length).toBe(1);
    expect(editor().selection[0]).not.toBe("r-d13");
    expect(document.activeElement.dataset.id).toBe(editor().selection[0]);
    let steps = 0;
    while (steps < 100 && !tab()) ++steps;  // Handled from part to part, up to the last one
    expect(steps).toBeLessThan(100);
    expect(tab()).toBe(true);  // Not handled after the last part: the focus leaves the board
    expect(tab(true)).toBe(false);  // Shift+Tab goes back to the part before
    expect(editor().select(["r-d13", "no-such-part"])).toEqual(["r-d13"]);
    expect(editor().selection).toEqual(["r-d13"]);
    expect(await changes(() => editor().remove(["r-d13"]))).toBe(true);
    expect((await sf().circuit()).components.some((part) => part.id === "r-d13")).toBe(false);
    expect(editor().selection).toEqual([]);
    await changes(() => editor().undo());
    expect(editor().select([])).toEqual([]);
  });
});
