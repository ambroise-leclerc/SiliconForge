// The journey of the recipe (#135), by gestures only (pointer and keyboard events; the circuit is never built with
// circuitEditor.edit): new circuit, LED from the palette, resistor from the dock, two wires, 470 in the inspector,
// blink.hex, 1 Hz in simulated time without an issue, undo to the bare board and redo, Ctrl+S and reload. It is played with
// the pointer, with the keyboard alone, and on the ATmega2560 and its board. Then the shortest ways to a blinking LED are
// counted in gestures, and the automatic checks of accessibility are run. The application starts on arduino-demo in a
// project directory of its own (tests/CircuitFilesProject.cmake).
//
// A synthetic event does not act by default. For the keyboard, `press` therefore does what the browser would: Enter
// activates the button or label focused and submits the form of a field; `tabTo` focuses an element only if Tab reaches it.
// The file chooser of the system cannot be driven: the file is given to the input, as in files.spec.js.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 90000;

describe("Circuit editor, journey", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const $ = (id) => document.getElementById(id);
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const world = () => board().querySelector(".bb-world");
  const until = async (predicate, what, timeoutMs = 15000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      // What the page was doing, for the report of a failure on a machine that cannot be watched.
      if (performance.now() > deadline)
        throw new Error(`timeout waiting for ${what} (focus ${document.activeElement?.outerHTML.slice(0, 60)}, armed ${editor().armed}, `
          + `tool ${editor().tool}, selection ${editor().selection}, card ${editor().files.card?.textContent.replace(/\s+/g, " ").slice(0, 400)}, `
          + `circuit ${sf().state.circuitRevision}, running ${sf().state.running}, cycles ${sf().state.cycles})`);
      await new Promise((resolve) => setTimeout(resolve, 25));
    }
  };
  const frames = () => new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  const circuit = () => sf().circuit();
  const part = async (type) => (await circuit()).components.find((item) => item.type === type);
  const rowY = {j: 78, i: 96, h: 114, g: 132, f: 150, e: 186, d: 204, c: 222, b: 240, a: 258, "T-": 22, "T+": 40, "B+": 296, "B-": 314};
  const parse = (spec) => /^([TB][+-]|[a-j])(\d+)$/.exec(spec).slice(1);
  const columnOf = (spec) => Number(parse(spec)[1]);
  /** The point of a hole, or of a connector "@D13" of the board of the microcontroller, on the screen. */
  const screenOf = (spec) => {
    if (spec.startsWith("@")) {
      const box = document.querySelector(`#breadboard .bb-leg[data-point="${spec.slice(1)}"]`).getBoundingClientRect();
      return {clientX: box.left + box.width / 2, clientY: box.top + box.height / 2};
    }
    const [row, column] = parse(spec);
    const point = new DOMPoint(36 + (Number(column) - 1) * 18, rowY[row]).matrixTransform(world().getScreenCTM());
    return {clientX: point.x, clientY: point.y};
  };
  const targetOf = (spec) => spec.startsWith("@") ? document.querySelector(`#breadboard .bb-leg[data-point="${spec.slice(1)}"]`) : board();

  // Gestures: a click, a drag, a key or a key chord, a word typed, a file chosen. Each counts for one.
  let gestures = 0;
  const pointer = (target, name, at) => target.dispatchEvent(new PointerEvent(name, {bubbles: true, cancelable: true, button: 0, pointerId: 51, ...at}));
  const clickAt = async (spec) => {
    ++gestures;
    const target = targetOf(spec);
    pointer(target, "pointermove", screenOf(spec));
    await frames();
    pointer(target, "pointerdown", screenOf(spec));
    pointer(target, "pointerup", screenOf(spec));
    await frames();
  };
  const drag = async (from, to) => {
    ++gestures;
    pointer(board(), "pointermove", screenOf(from));
    await frames();
    pointer(board(), "pointerdown", screenOf(from));
    pointer(board(), "pointermove", screenOf(to));
    await frames();
    pointer(board(), "pointerup", screenOf(to));
    await frames();
  };
  const click = (element) => { ++gestures; element.click(); };
  const press = (name, options = {}) => {
    ++gestures;
    const target = document.activeElement ?? document.body;
    const code = /^[1-9]$/.test(name) ? `Digit${name}` : "";
    const event = new KeyboardEvent("keydown", {key: name, code, bubbles: true, cancelable: true, ...options});
    target.dispatchEvent(event);
    if (event.defaultPrevented || name !== "Enter") return;
    if (target.matches("button, label.button")) target.click();
    else if (target.matches("input") && target.form) target.form.requestSubmit();
  };
  const type = (field, text) => {
    ++gestures;
    field.value = text;
    field.dispatchEvent(new Event("input", {bubbles: true}));
  };
  const choose = (input, name, text) => {
    ++gestures;
    const data = new DataTransfer();
    data.items.add(new File([text], name));
    input.files = data.files;
    input.dispatchEvent(new Event("change", {bubbles: true}));
  };
  /** Stands for Tab: the element must be one the order of Tab reaches. */
  const tabTo = (element) => {
    expect(element.tabIndex).withContext(`reached by Tab: ${element.outerHTML.slice(0, 80)}`).toBeGreaterThanOrEqual(0);
    expect(element.getBoundingClientRect().width).toBeGreaterThan(0);
    element.focus({preventScroll: true});
    expect(document.activeElement).toBe(element);
  };

  /** Opens the menu of the project, where the circuit, the firmware and the microcontroller are chosen: reached by Tab,
      and opened by Enter or Space on its summary, which the engine does itself for a real key. */
  const openProject = (keyboard) => {
    const menu = $("project-menu");
    if (keyboard) tabTo(menu.querySelector("summary"));
    ++gestures;
    menu.open = true;
  };

  /** Resets and lets two and a half simulated seconds run: the LED lights and goes out, and `pin` has half-periods of 0.5 s. */
  const blinks = async (pin, led) => {
    await sf().pause();
    await sf().reset();
    await until(() => sf().state.cycles === 0, "the reset", 20000);
    let lit = false, dark = false;
    await sf().setSpeed(1);
    await sf().run();
    await sf().waitFor((state) => {
      const brightness = state.components?.[led]?.brightness;
      lit ||= brightness > 0.2;
      dark ||= brightness < 0.01;
      return state.cycles / state.clockHz > 2.3;
    }, 30000);
    await sf().instruments.sync();
    const {t, s} = sf().instruments.samples(pin);
    const edges = t.filter((time, index) => index > 0 && s[index] !== s[index - 1] && s[index] <= 1 && s[index - 1] <= 1);
    const halves = edges.slice(1).map((time, index) => time - edges[index]);
    expect(halves.length).withContext(`edges of ${pin}`).toBeGreaterThanOrEqual(2);
    for (const half of halves) expect(Math.abs(half - 0.5)).withContext(`half-period ${half} s`).toBeLessThan(0.005);
    expect([lit, dark]).withContext("the LED lit, then went out").toEqual([true, true]);
  };
  const noIssue = async () => {
    await new Promise((resolve) => setTimeout(resolve, 600));
    expect(sf().state.diagnostics.filter((item) => item.severity !== "info")).toEqual([]);
  };
  const shape = (value) => ({
    components: value.components.map((item) => ({id: item.id, type: item.type, at: item.at, properties: item.properties})),
    wires: value.wires.map((wire) => ({from: wire.from, to: wire.to, color: wire.color})),
  });
  const bare = async () => { const now = await circuit(); return now.components.length === 0 && now.wires.length === 0; };
  /** Ctrl+Z down to the bare board, then Ctrl+Y: the same circuit. The history ends with a load, so this comes before it. */
  const undoAll = async (built) => {
    if (document.activeElement !== document.body) document.activeElement.blur();
    for (let guard = 0; editor().canUndo && guard < 40; ++guard) {
      const revision = sf().state.circuitRevision;
      press("z", {ctrlKey: true});
      await until(() => sf().state.circuitRevision > revision, "the undo");
      await editor().settled();
    }
    expect(await bare()).toBe(true);
    for (let guard = 0; editor().canRedo && guard < 40; ++guard) {
      const revision = sf().state.circuitRevision;
      press("y", {ctrlKey: true});
      await until(() => sf().state.circuitRevision > revision, "the redo");
      await editor().settled();
    }
    expect(shape(await circuit())).toEqual(shape(built));
  };
  /** Ctrl+S under the name of the circuit, another circuit chosen, then the file chosen again in the list. */
  const saveAndReload = async (file, built, keyboard) => {
    if (document.activeElement !== document.body) document.activeElement.blur();
    press("s", {ctrlKey: true});
    await until(() => editor().files.card?.querySelector("input[name=file]"), "the card that names the file");
    const input = editor().files.card.querySelector("input[name=file]");
    input.value = file;
    if (keyboard) { tabTo(input); press("Enter"); } else click(editor().files.card.querySelector("button[type=submit]"));
    await until(() => sf().state.circuitFile === `circuits/${file}.json` && !sf().state.circuitModified, "the file saved");
    await sf().selectCircuit("arduino-demo");
    await until(() => sf().state.circuitOrigin === "builtin", "another circuit");
    // The name of the circuit, in the bar, opens the list: reached by Tab, opened by Enter or Space as a summary is.
    const switcher = $("circuit-switch");
    if (keyboard) tabTo(switcher.querySelector("summary"));
    ++gestures;
    switcher.open = true;
    const entry = () => [...$("circuit-list").querySelectorAll("button")].find((button) => button.dataset.value === `file:circuits/${file}.json`);
    await until(() => entry(), "the file in the list");
    if (keyboard) { tabTo(entry()); press("Enter"); } else click(entry());
    await until(() => sf().state.circuitOrigin === "file", "the file opened");
    await until(async () => (await circuit()).components.length === built.components.length, "its parts");
    await editor().settled();
    expect(shape(await circuit())).toEqual(shape(built));
  };

  /** The column of the chip pin named `label`, above the groove. */
  const columnOfPin = (label) => Array.from({length: 30}, (_, index) => index + 1).find((column) => editor().net(`j${column}`)?.label === label);

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board", 20000);
  }, 40000);

  const newBoard = async (name, mcu, keyboard) => {
    const opener = $("circuit-new");
    openProject(keyboard);
    if (keyboard) { tabTo(opener); press("Enter"); } else click(opener);
    await until(() => editor().files.card?.querySelector("input[name=name]"), "the New card");
    const card = editor().files.card;
    type(card.querySelector("input[name=name]"), name);
    const select = card.querySelector("select[name=mcu]");
    select.value = mcu;
    select.dispatchEvent(new Event("change", {bubbles: true}));
    if (mcu === "atmega2560") await until(() => card.querySelector("input[name=support][value='board:mega2560']:checked"), "the Mega board");
    if (keyboard) { tabTo(card.querySelector("input[name=name]")); press("Enter"); } else click(card.querySelector("button[type=submit]"));
    await until(async () => (await circuit())?.name === name && await bare(), "the new circuit");
    await editor().settled();
    await until(() => editor().files.starters.length > 0 || mcu !== "atmega328p", "the starters");
  };

  it("with the pointer: builds the blinking LED, sets 470, undoes and redoes, saves and reloads", async () => {
    await newBoard("Journey", "atmega328p", false);
    expect(editor().files.starters).toContain("blink");
    press("a");
    await until(() => editor().palette.isOpen, "the palette");
    type(document.querySelector("#breadboard .pal-search"), "led");
    press("Enter");
    await until(() => editor().armed, "the LED armed");
    await clickAt("g24");
    await until(() => part("led"), "the LED placed");
    await editor().settled(20000);  // Drawn before the next gesture, as a person sees it
    const led = await part("led");
    const anode = columnOf(led.at.anode), cathode = columnOf(led.at.cathode);
    press("2");  // The rank of the resistor in the dock
    await until(() => editor().armed, "the resistor armed");
    await drag(`i${anode - 4}`, `i${anode}`);  // Placed in two steps: one end where pressed, the other where released
    await until(() => part("resistor"), "the resistor placed");
    const resistor = await part("resistor");
    expect([resistor.at.a, resistor.at.b]).toEqual([`i${anode - 4}`, `i${anode}`]);
    await editor().settled();
    press("w");
    await clickAt(`j${columnOfPin("D13")}`);
    await clickAt(`j${anode - 4}`);
    await until(async () => (await circuit()).wires.length === 1, "the wire to D13");
    const ground = [cathode, cathode - 1].find((column) => editor().net(`T-${column}`));
    await clickAt(`j${cathode}`);
    await clickAt(`T-${ground}`);
    await until(async () => (await circuit()).wires.length === 2, "the wire to the ground");
    press("Escape");
    press("Escape");
    await editor().settled();
    // The inspector of the resistor.
    const drawn = board().querySelector(`[data-id="${resistor.id}"]`);
    const box = drawn.getBoundingClientRect();
    const middle = {clientX: box.left + box.width / 2, clientY: box.top + box.height / 2};
    pointer(drawn, "pointerdown", middle);
    pointer(drawn, "pointerup", middle);
    await until(() => editor().inspector.visible && editor().selection.join() === resistor.id, "the inspector");
    const value = editor().inspector.field("resistance").querySelector("input");
    value.focus();
    type(value, "470");
    press("Enter");
    value.blur();
    await until(async () => (await part("resistor")).properties.resistance === 470, "470");
    await sf().pause();
    await until(() => !sf().state.running, "the pause");
    choose($("firmware-file"), "blink.hex", window.sfJourney.blink);
    await until(() => sf().state.firmware === "blink.hex" && sf().state.running, "the firmware");
    await blinks("D13", led.id);
    await noIssue();
    const built = await circuit();
    expect(built.wires.length).toBe(2);
    await undoAll(built);
    await saveAndReload("journey", built, false);
    await blinks("D13", led.id);
    await noIssue();
  }, 150000);

  /** Moves the armed ghost, or the selection, with the arrows until `where()` is `wanted` ({row, column} of the screen). */
  const arrowsTo = async (spec, current) => {
    for (let guard = 0; guard < 80; ++guard) {
      const goal = screenOf(spec);  // The view follows the cursor
      const here = current();
      const pitch = screenOf("a2").clientX - screenOf("a1").clientX;
      const dx = goal.clientX - here.clientX, dy = goal.clientY - here.clientY;
      if (Math.abs(dx) < pitch / 2 && Math.abs(dy) < pitch / 2) return;
      // The rows first: a rail has no hole every sixth column, which the strips have.
      press(Math.abs(dy) >= pitch / 2 ? (dy > 0 ? "ArrowDown" : "ArrowUp") : (dx > 0 ? "ArrowRight" : "ArrowLeft"));
      await frames();
    }
    const here = current(), goal = screenOf(spec);
    throw new Error(`the arrows did not reach ${spec}: ${(goal.clientX - here.clientX).toFixed(1)}, ${(goal.clientY - here.clientY).toFixed(1)} px away `
      + `(pitch ${(screenOf("a2").clientX - screenOf("a1").clientX).toFixed(1)}, tool ${editor().tool}, selection ${editor().selection})`);
  };
  /** The wire tool and its cursor: the arrows to a hole, Enter. */
  const wireEnd = async (spec) => {
    const cursor = () => {
      const box = board().querySelector(".ce-hole-cursor").getBoundingClientRect();
      return {clientX: box.left + box.width / 2, clientY: box.top + box.height / 2};
    };
    await arrowsTo(spec, cursor);
    press("Enter");
    await frames();
  };
  /** Moves the selected part, one arrow at a time, until its terminal `terminal` is in `spec`. */
  const nudgeTo = async (id, terminal, spec) => {
    const rows = ["j", "i", "h", "g", "f"];
    for (let guard = 0; guard < 60; ++guard) {
      const [row, column] = parse((await circuit()).components.find((item) => item.id === id).at[terminal]);
      const [toRow, toColumn] = parse(spec);
      if (row === toRow && column === toColumn) return;
      const revision = sf().state.circuitRevision;
      press(column !== toColumn ? (Number(toColumn) > Number(column) ? "ArrowRight" : "ArrowLeft") : (rows.indexOf(toRow) > rows.indexOf(row) ? "ArrowDown" : "ArrowUp"));
      await until(() => sf().state.circuitRevision > revision, `a step of ${id}`);
      await editor().settled();
    }
    throw new Error(`${id} did not reach ${spec}`);
  };

  it("with the keyboard alone: the same journey", async () => {
    await newBoard("Journey keys", "atmega328p", true);
    pointer(board(), "pointerleave", {});  // The mouse is elsewhere: the keyboard cursor starts at the middle of the board
    tabTo(board().querySelector(".bb-chip"));
    press("a");
    await until(() => editor().palette.isOpen, "the palette");
    type(document.querySelector("#breadboard .pal-search"), "led");
    press("Enter");
    await until(() => editor().armed, "the LED armed");
    press("ArrowRight", {shiftKey: true});
    press("ArrowRight", {shiftKey: true});
    press("Enter");
    await until(() => part("led"), "the LED placed");
    await editor().settled();
    const led = await part("led");
    const anode = columnOf(led.at.anode), cathode = columnOf(led.at.cathode);
    press("2");
    await until(() => editor().armed, "the resistor armed");
    for (let i = 0; i < 3; ++i) press("ArrowUp");
    press("ArrowLeft", {shiftKey: true});
    await frames();
    press("Enter");
    await until(() => part("resistor"), "the resistor placed");
    await editor().settled();
    const resistor = await part("resistor");
    expect(editor().selection).toEqual([resistor.id]);
    // The arrows bring its second end into the strip of the anode.
    const free = ["j", "i", "h"].find((row) => row !== parse(led.at.anode)[0]);
    await nudgeTo(resistor.id, "b", `${free}${anode}`);
    const placed = (await part("resistor")).at;
    const start = columnOf(placed.a);
    const rowFree = (column) => ["j", "i", "h", "g"].find((row) => ![placed.a, placed.b, led.at.anode, led.at.cathode].includes(`${row}${column}`));
    press("w");
    await wireEnd(`j${columnOfPin("D13")}`);
    await wireEnd(`${rowFree(start)}${start}`);
    await until(async () => (await circuit()).wires.length === 1, "the wire to D13");
    const ground = [cathode, cathode - 1].find((column) => editor().net(`T-${column}`));
    await wireEnd(`${rowFree(cathode)}${cathode}`);
    await wireEnd(`T-${ground}`);
    await until(async () => (await circuit()).wires.length === 2, "the wire to the ground");
    press("Escape");
    await editor().settled();
    // Tab from part to part up to the resistor, Enter into its inspector.
    tabTo(board().querySelector('[tabindex="0"]'));
    for (let guard = 0; editor().selection.join() !== resistor.id && guard < 12; ++guard) press(guard < 6 ? "Tab" : "Tab", {shiftKey: guard >= 6});
    expect(editor().selection).toEqual([resistor.id]);
    press("Enter");
    await until(() => editor().inspector.element.contains(document.activeElement), "the focus in the inspector");
    const value = editor().inspector.field("resistance").querySelector("input");
    tabTo(value);
    type(value, "470");
    press("Enter");
    await until(async () => (await part("resistor")).properties.resistance === 470, "470");
    press("Escape");
    const load = $("firmware-file").closest("label");
    openProject(true);
    tabTo(load);
    const chooser = spyOn($("firmware-file"), "click");
    press("Enter");
    expect(chooser).toHaveBeenCalled();
    await sf().pause();
    await until(() => !sf().state.running, "the pause");
    choose($("firmware-file"), "blink.hex", window.sfJourney.blink);
    await until(() => sf().state.firmware === "blink.hex" && sf().state.running, "the firmware");
    await blinks("D13", led.id);
    await noIssue();
    const built = await circuit();
    await undoAll(built);
    await saveAndReload("journey-keys", built, true);
    await blinks("D13", led.id);
  }, 180000);

  it("on the ATmega2560 and its board: the same montage from the connectors", async () => {
    await newBoard("Journey Mega", "atmega2560", false);
    await until(() => document.querySelector('#breadboard .bb-leg[data-point="D13"]'), "the connectors");
    press("3");  // The LED of the dock
    await until(() => editor().armed, "the LED armed");
    await clickAt("g20");
    await until(() => part("led"), "the LED placed");
    await editor().settled(20000);  // Drawn before the next gesture, as a person sees it
    const led = await part("led");
    const anode = columnOf(led.at.anode), cathode = columnOf(led.at.cathode);
    press("2");
    await until(() => editor().armed, "the resistor armed");
    await drag(`i${anode - 4}`, `i${anode}`);
    await until(() => part("resistor"), "the resistor placed");
    await editor().settled();
    press("w");
    await clickAt("@D13");
    await clickAt(`j${anode - 4}`);
    await until(async () => (await circuit()).wires.length === 1, "the wire from D13");
    await clickAt(`j${cathode}`);
    await clickAt("@GND");
    await until(async () => (await circuit()).wires.length === 2, "the wire to GND");
    press("Escape");
    await editor().settled();
    choose($("firmware-file"), "blink_mega.hex", window.sfJourney.blinkMega);
    await until(() => sf().state.firmware === "blink_mega.hex" && sf().state.running, "the firmware");
    await blinks("PB7", led.id);
    await noIssue();
    const built = await circuit();
    await undoAll(built);
    await saveAndReload("journey-mega", built, false);
  }, 150000);

  // The shortest ways from a bare ATmega328P board to a blinking LED. A count that grows fails.
  it("takes one click from the starter, and at most twelve gestures by hand", async () => {
    await newBoard("Starter", "atmega328p", false);
    await sf().pause();
    gestures = 0;
    click(editor().files.startersElement.querySelector('[data-starter="blink"]'));
    await until(() => part("led"), "the starter");
    await sf().waitFor((state) => state.running && state.firmware === "blink.hex", 20000);
    const starter = gestures;
    await blinks("D13", (await part("led")).id);
    expect(starter).toBe(1);

    await newBoard("By hand", "atmega328p", false);
    gestures = 0;
    press("3");
    await until(() => editor().armed, "the LED armed");
    await clickAt("g24");
    await until(() => part("led"), "the LED placed");
    await editor().settled(20000);  // Drawn before the next gesture, as a person sees it
    const led = await part("led");
    const anode = columnOf(led.at.anode), cathode = columnOf(led.at.cathode);
    press("2");
    await until(() => editor().armed, "the resistor armed");
    await clickAt(`i${anode - 5}`);  // Its other end, five holes on, falls in the strip of the anode
    await until(() => part("resistor"), "the resistor placed");
    await editor().settled();
    const resistor = await part("resistor");
    const [low, high] = [columnOf(resistor.at.a), columnOf(resistor.at.b)].sort((a, b) => a - b);
    expect(high === anode || low === anode).withContext(`the resistor shares the strip of the anode: ${JSON.stringify(resistor.at)}`).toBe(true);
    const other = high === anode ? low : high;
    await drag(`j${columnOfPin("D13")}`, `j${other}`);  // A drag from a free hole draws a wire, without the Wire tool
    await until(async () => (await circuit()).wires.length === 1, "the wire to D13");
    await drag(`j${cathode}`, `T-${[cathode, cathode - 1].find((column) => editor().net(`T-${column}`))}`);
    await until(async () => (await circuit()).wires.length === 2, "the wire to the ground");
    await sf().pause();
    await until(() => !sf().state.running, "the pause");
    click($("firmware-file").closest("label"));
    choose($("firmware-file"), "blink.hex", window.sfJourney.blink);
    await until(() => sf().state.running, "the firmware");
    const byHand = gestures;
    await blinks("D13", led.id);
    console.log(`Gestures to a blinking LED: ${starter} from the starter, ${byHand} by hand`);
    expect(byHand).toBeLessThanOrEqual(8);  // Measured; the recipe allows twelve
  }, 120000);

  it("names every control, has no positive tabindex, and the tokens of the charter contrast in both themes", async () => {
    await sf().selectCircuit("arduino-demo");
    await until(() => document.querySelector('#breadboard [data-id="r-d13"]'), "the board");
    await editor().settled(20000);
    editor().select(["r-d13"]);
    await until(() => editor().inspector.visible, "the inspector");
    const named = (element) => element.getAttribute("aria-label") || element.getAttribute("title") || element.labels?.length
      || element.getAttribute("aria-labelledby") || (element.matches("input, select, textarea") ? element.closest("label") : element.textContent.trim());
    const controls = [...document.querySelectorAll("button, a[href], summary, input, select, textarea, [role=button], [role=slider], [role=switch], [role=tab], [tabindex]")]
      .filter((element) => element.closest("[hidden]") === null && element.type !== "file");
    expect(controls.length).toBeGreaterThan(50);
    expect(controls.filter((element) => !named(element)).map((element) => element.outerHTML.slice(0, 90))).toEqual([]);
    expect([...document.querySelectorAll("[tabindex]")].filter((element) => Number(element.getAttribute("tabindex")) > 0)).toEqual([]);
    for (const label of document.querySelectorAll("label.button")) expect(label.tabIndex).withContext(label.textContent.trim()).toBe(0);

    const luminance = (colour) => colour.map((v) => { v /= 255; return v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; }).reduce((sum, v, i) => sum + v * [0.2126, 0.7152, 0.0722][i], 0);
    const canvas = document.createElement("canvas").getContext("2d", {willReadFrequently: true});
    /** The token as the engine paints it over `under`. */
    const colour = (name, under = [0, 0, 0]) => {
      const probe = document.createElement("span");
      probe.style.color = `var(${name})`;
      document.body.append(probe);
      const value = getComputedStyle(probe).color;
      probe.remove();
      canvas.fillStyle = `rgb(${under.join(" ")})`;
      canvas.fillRect(0, 0, 1, 1);
      canvas.fillStyle = value;
      canvas.fillRect(0, 0, 1, 1);
      return [...canvas.getImageData(0, 0, 1, 1).data].slice(0, 3);
    };
    const ratio = (a, b) => { const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x); return (hi + 0.05) / (lo + 0.05); };
    const theme = document.documentElement.dataset.theme;
    for (const name of ["dark", "light"]) {
      document.documentElement.dataset.theme = name;
      const grounds = {"--bg": colour("--bg"), "--panel": colour("--panel"), "--panel-raised": colour("--panel-raised")};
      grounds["--edit-surface"] = colour("--edit-surface", grounds["--bg"]);
      for (const [ground, back] of Object.entries(grounds)) {
        // Text: 4.5. The selection outline and the focus ring are graphics: 3.
        for (const token of ["--text", "--muted", "--error", "--accent-ink"])
          expect(ratio(colour(token), back)).withContext(`${name}: ${token} on ${ground}`).toBeGreaterThanOrEqual(4.5);
        for (const token of ["--edit-select", "--edit-valid", "--edit-invalid"])
          expect(ratio(colour(token), back)).withContext(`${name}: ${token} on ${ground}`).toBeGreaterThanOrEqual(3);
      }
    }
    if (theme) document.documentElement.dataset.theme = theme; else delete document.documentElement.dataset.theme;
    editor().select([]);
  });
});
