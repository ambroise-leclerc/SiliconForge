// The support of a circuit in the real window (#129, ADR 0013): a mini breadboard from New, the format changed from the
// inspector of the chip with the parts keeping their holes, and the parts that no longer fit listed, then removed with
// the switch in one operation that one undo takes back. The application starts on arduino-demo with blink.hex.
jasmine.getEnv().configure({random: false});

describe("Circuit editor, support of the circuit", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const inspector = () => editor().inspector;
  const $ = (id) => document.getElementById(id);
  const call = (name, ...args) => webFront.cppFunction(name)(...args);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  // The view is built again a moment after the circuit changes: the board to wait for is another one than the one drawn before.
  const drawnAnew = (before) => until(() => {
    const now = document.querySelector("#breadboard svg.breadboard");
    return now !== null && now !== before;
  }, "the board drawn again", 20000);
  const create = async (options) => {
    const before = document.querySelector("#breadboard svg.breadboard");
    await call("sf.circuit.create", JSON.stringify(options));
    await until(async () => (await sf().circuit())?.name === options.name, `the circuit ${options.name}`);
    await drawnAnew(before);
    await editor().settled();
  };
  /** Selects the chip and waits for its inspector, then sets its support. */
  const chooseSupport = async (value) => {
    editor().select([]);  // The card of the chip is built again for the circuit as it is now
    editor().select([":chip"]);
    await until(() => inspector().visible && inspector().element.querySelector("[data-field=support]"), "the support of the chip");
    const select = inspector().element.querySelector("[data-field=support]");
    select.value = value;
    select.dispatchEvent(new Event("change", {bubbles: true}));
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P" && state.circuitOrigin === "builtin", 20000);
    await until(() => document.querySelector("#breadboard svg.breadboard") !== null, "the board", 20000);
    await editor().settled();
  }, 40000);

  it("offers the formats of breadboard in New, and makes a mini one: 17 columns, no rails", async () => {
    $("circuit-new").click();
    await until(() => editor().files.card?.querySelector("input[name=support]"), "the support of the New card");
    const card = editor().files.card;
    expect([...card.querySelectorAll("input[name=support]")].map((radio) => radio.value)).toEqual(["full", "half", "mini"]);
    expect(card.querySelector("input[name=support]:checked").value).toBe("full");
    card.querySelector("input[name=support][value=mini]").click();
    const before = document.querySelector("#breadboard svg.breadboard");
    card.requestSubmit();
    await until(async () => (await sf().circuit())?.name === "Untitled circuit" && (await sf().circuit()).board.layout === "mini", "the mini circuit");
    const circuit = await sf().circuit();
    expect(circuit.board.columns).toBe(17);
    await drawnAnew(before);
    expect(document.querySelectorAll("#breadboard .bb-rail-plus, #breadboard .bb-rail-minus").length).toBe(0);
  }, 30000);

  it("changes a mini breadboard for a half one: the LED keeps its holes", async () => {
    await create({name: "Mini", layout: "mini"});
    await editor().edit({op: "add", type: "led", at: {anode: "b5", cathode: "b6"}});
    await until(async () => (await sf().circuit()).components.some((part) => part.id === "led-1"), "the LED");
    await chooseSupport("half");
    await until(async () => (await sf().circuit()).board.layout === "half" || inspector().element.querySelector(".ins-support-problem:not([hidden])"),
                "the half board, or the reason why not");
    const problem = inspector().element.querySelector(".ins-support-problem:not([hidden])");
    expect(problem?.textContent ?? "").toBe("");
    expect((await sf().circuit()).board.layout).toBe("half");
    const circuit = await sf().circuit();
    expect(circuit.board.columns).toBe(30);
    expect(circuit.components.find((part) => part.id === "led-1").at).toEqual({anode: "b5", cathode: "b6"});
    await until(() => document.querySelectorAll("#breadboard .bb-rail-plus").length > 0, "the rails of a half board");
  }, 30000);

  it("lists the parts that do not fit, removes them with the switch, and undoes the whole in one step", async () => {
    await create({name: "Long", columns: 30});
    await editor().edit({op: "add", type: "led", at: {anode: "f25", cathode: "f26"}});
    await until(async () => (await sf().circuit()).components.some((part) => part.id === "led-1"), "the LED in column 25");
    await chooseSupport("mini");
    await until(() => inspector().element.querySelector(".ins-support-remove"), "the list of the parts that do not fit");
    expect(inspector().element.querySelector(".ins-support-list").textContent).toContain("led-1");
    expect((await sf().circuit()).board.layout ?? "full").toBe("full");  // Nothing was removed without the click
    const revision = sf().state.circuitRevision;
    inspector().element.querySelector(".ins-support-remove").click();
    await until(async () => (await sf().circuit()).board.layout === "mini", "the mini board");
    expect((await sf().circuit()).components.length).toBe(0);
    await until(() => sf().state.circuitRevision > revision, "the revision of the circuit to move on");  // The state follows the edit a moment later
    await editor().undo();
    await until(async () => (await sf().circuit()).components.length === 1, "the LED back");
    const back = await sf().circuit();
    expect(back.board.layout ?? "full").toBe("full");
    expect(back.board.columns).toBe(30);
  }, 30000);

  it("puts an ATtiny424 on the SOIC-14 breakout, which the New card preselects for it", async () => {
    $("circuit-new").click();
    await until(() => editor().files.card?.querySelector("select[name=mcu]"), "the New card");
    const card = editor().files.card;
    card.querySelector("select[name=mcu]").value = "attiny424";
    card.querySelector("select[name=mcu]").dispatchEvent(new Event("change", {bubbles: true}));
    await until(() => card.querySelector("input[name=support][value='board:breakout-soic14']"), "the breakout among the supports");
    expect(card.querySelector("input[name=support]:checked").value).toBe("board:breakout-soic14");
    card.querySelector("input[name=name]").value = "Tiny";
    card.requestSubmit();
    await until(async () => (await sf().circuit())?.name === "Tiny", "the circuit of the ATtiny424");
    const circuit = await sf().circuit();
    expect(circuit.chip.board).toBe("breakout-soic14");
    expect(circuit.chipBoard.points.length).toBe(14);
    await until(() => document.querySelector("#breadboard .bb-chip-board .bb-board-pad") !== null, "the board drawn under the chip");
  }, 30000);

  const press = (target, type, at) => target.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 31, ...at}));

  it("places a LED on a mini breadboard with the pointer, and keeps its holes on a half one", async () => {
    await create({name: "Pointer", layout: "mini"});
    await editor().dock.arm("led");
    const svg = document.querySelector("#breadboard svg.breadboard");
    const {x, y} = window.SiliconForge.breadboardDrawing.hole("b5");
    const point = new DOMPoint(x, y).matrixTransform(svg.querySelector(".bb-world").getScreenCTM());
    const at = {clientX: point.x, clientY: point.y};
    press(svg, "pointermove", at);
    await new Promise((resolve) => setTimeout(resolve, 100));
    press(svg, "pointerdown", at);
    press(svg, "pointerup", at);
    await until(async () => (await sf().circuit()).components.length === 1, "the LED placed by the pointer");
    const placed = (await sf().circuit()).components[0].at;
    await editor().settled();
    await chooseSupport("half");
    await until(async () => (await sf().circuit()).board.layout === "half", "the half board");
    expect((await sf().circuit()).components[0].at).toEqual(placed);
  }, 30000);

  it("lists the boards of the microcontroller in the palette, and mounts the one chosen", async () => {
    await create({name: "Palette", mcu: "attiny424", columns: 30});
    const before = document.querySelector("#breadboard svg.breadboard");
    expect((await editor().palette.search("breakout")).map((result) => result.type)).toContain("board:breakout-soic14");
    await editor().palette.choose("board:breakout-soic14");
    await until(async () => (await sf().circuit()).chip.board === "breakout-soic14", "the board mounted");
    await drawnAnew(before);
  }, 30000);

  it("mounts a board dragged from the palette where it is dropped, and nothing when dropped elsewhere", async () => {
    await create({name: "Dragged", mcu: "attiny424", columns: 30});
    const svg = () => document.querySelector("#breadboard svg.breadboard");
    const pointer = (target, type, at) => target.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 23, ...at}));
    const onScreen = (spec) => {
      const {x, y} = window.SiliconForge.breadboardDrawing.hole(spec);
      const at = new DOMPoint(x, y).matrixTransform(svg().querySelector(".bb-world").getScreenCTM());
      return {clientX: at.x, clientY: at.y};
    };
    /** Takes the row of the adapter in the palette and carries it a few pixels: the palette closes, its drawing follows. */
    const take = async () => {
      await editor().palette.open();
      await until(() => document.querySelector('.pal-row[data-type="board:breakout-soic14"]'), "the row of the adapter");
      const row = document.querySelector('.pal-row[data-type="board:breakout-soic14"]');
      pointer(row, "pointerdown", {clientX: 100, clientY: 100});
      pointer(document, "pointermove", {clientX: 120, clientY: 110});
      expect(editor().palette.isOpen).toBe(false);
      expect(document.querySelector(".pal-carried")).not.toBeNull();
    };
    editor().camera.set({x: 0, y: 0, scale: 1});
    await take();
    pointer(document.body, "pointerup", {clientX: 1, clientY: 1});
    expect(document.querySelector(".pal-carried")).toBeNull();
    await take();
    document.body.dispatchEvent(new KeyboardEvent("keydown", {key: "Escape", bubbles: true, cancelable: true}));
    expect(document.querySelector(".pal-carried")).toBeNull();
    await editor().settled();
    expect((await sf().circuit()).chip.board).toBeUndefined();
    await take();
    pointer(svg(), "pointerup", onScreen("e12"));
    await until(async () => (await sf().circuit()).chip.board === "breakout-soic14", "the adapter mounted");
    expect((await sf().circuit()).chip.column).toBe(9);  // Seven columns wide, centred on column 12
    expect(document.querySelector(".pal-carried")).toBeNull();
  }, 40000);
});
