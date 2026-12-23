// The list of the shortcuts (#135): every row that `?` shows is pressed once and its effect checked; a row without a check
// fails. The application starts on arduino-demo with blink.hex.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 120000;

describe("Circuit editor, shortcuts", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const camera = () => editor().camera;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const until = async (predicate, what, timeoutMs = 20000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline)
        throw new Error(`timeout waiting for ${what} (toast ${document.querySelector("#breadboard .ce-toast")?.textContent}, selection ${editor().selection}, armed ${editor().armed})`);
      await new Promise((resolve) => setTimeout(resolve, 25));
    }
  };
  const circuit = () => sf().circuit();
  const count = async () => (await circuit()).components.length;
  const press = (key, options = {}) =>
    (document.activeElement ?? document.body).dispatchEvent(new KeyboardEvent("keydown", {key, bubbles: true, cancelable: true, ...options}));
  const ctrl = (key, more = {}) => press(key, {ctrlKey: true, ...more});
  const rest = () => { document.activeElement?.blur(); editor().disarm(); editor().select([]); };
  const revision = () => sf().state.circuitRevision;
  /** `action` makes one edit: waits until it is drawn. */
  const edited = async (action, what) => {
    const before = revision();
    await action();
    await until(() => revision() > before, what);
    await editor().settled();
  };
  const at = async (id) => Object.values((await circuit()).components.find((part) => part.id === id).at).join();
  const view = () => ({...camera().state});

  // One check by key of the list, under "<group>: <keys> <what>".
  const checks = {
    "Parts: A": async () => {
      press("a");
      await until(() => editor().palette.isOpen, "the palette");
      editor().palette.close();
      ctrl("k");
      await until(() => editor().palette.isOpen, "the palette with Ctrl+K");
      editor().palette.close();
    },
    "Parts: 1–9": async () => {
      for (let digit = 2; digit <= 5; ++digit) {  // The first of the dock, the wire, arms the Wire tool
        press(String(digit), {code: `Digit${digit}`});
        await until(() => editor().armed, `the part of rank ${digit}`);
        editor().disarm();
        document.activeElement?.blur();
      }
      press("1", {code: "Digit1"});
      await until(() => editor().tool === "wire", "the wire of the dock");
      editor().setTool("select");
    },
    "Parts: Enter": async () => {
      const before = await count();
      press("3", {code: "Digit3"});
      await until(() => editor().armed, "the LED armed");
      for (let i = 0; i < 2; ++i) press("ArrowRight", {shiftKey: true});  // Ten columns right of the middle, free
      await edited(() => press("Enter"), "the part placed");
      expect(await count()).toBe(before + 1);
      await edited(() => editor().undo(), "the undo");
    },
    "Parts: Esc": async () => {
      editor().select(["r-d13"]);
      press("Escape");
      expect(editor().selection).toEqual([]);
      press("3", {code: "Digit3"});
      await until(() => editor().armed, "the LED armed");
      press("Escape");
      expect(editor().armed).toBeFalsy();
      editor().setTool("hand");
      press("Escape");
      expect(editor().tool).toBe("select");
    },
    "Parts: Del Backspace": async () => {
      for (const key of ["Delete", "Backspace"]) {
        const before = await count();
        editor().select(["r-d13"]);
        await edited(() => press(key), key);
        expect(await count()).toBe(before - 1);
        await edited(() => editor().undo(), "the undo");
      }
    },
    "Parts: Tab Shift+Tab": async () => {
      board().querySelector('[tabindex="0"]').focus();
      const first = editor().selection[0];
      press("Tab");
      const second = editor().selection[0];
      expect(second).not.toBe(first);
      press("Tab", {shiftKey: true});
      expect(editor().selection[0]).toBe(first);
    },
    "Parts: Ctrl+D": async () => {
      const before = await count();
      editor().select(["r-d13"]);
      await edited(() => ctrl("d"), "the copy");
      expect(await count()).toBe(before + 1);
      await edited(() => editor().undo(), "the undo");
    },
    "Parts: Shift+R": async () => {
      // A resistor or an LED stays in its row: a wire turns by a quarter turn.
      let id;
      await edited(async () => { [id] = (await editor().edit({op: "addWire", from: "h27", to: "h29", color: "green"})).created; }, "a wire");
      const ends = async () => { const wire = (await circuit()).wires.at(-1); return `${wire.from},${wire.to}`; };
      editor().select([id]);
      await edited(() => press("R", {shiftKey: true}), "the turn");
      expect(await ends()).not.toBe("h27,h29");
      await edited(() => editor().undo(), "the undo");
      await edited(() => editor().undo(), "the undo");
    },
    "Parts: Arrows": async () => {
      await edited(() => editor().edit({op: "add", type: "led", id: "moved", at: {anode: "h24", cathode: "h25"}}), "a LED");
      editor().select(["moved"]);
      await edited(() => press("ArrowRight"), "one hole");
      expect(await at("moved")).toBe("h25,h26");
      await edited(() => press("ArrowLeft", {shiftKey: true}), "five holes");
      expect(await at("moved")).toBe("h20,h21");
      for (let i = 0; i < 3; ++i) await edited(() => editor().undo(), "the undo");
    },
    "Parts: Ctrl+A": async () => {
      ctrl("a");
      expect(editor().selection.length).toBe((await circuit()).components.length + (await circuit()).wires.length);
    },
    "Wires: W": async () => { press("w"); expect(editor().tool).toBe("wire"); editor().setTool("select"); },
    "Wires: V": async () => { editor().setTool("wire"); press("v"); expect(editor().tool).toBe("select"); },
    "Wires: Enter": async () => {
      const before = (await circuit()).wires.length;
      press("w");
      const to = async (columns) => { for (let i = 0; i < Math.abs(columns); ++i) press(columns > 0 ? "ArrowRight" : "ArrowLeft"); };
      for (let i = 0; i < 20; ++i) press("ArrowUp");  // The first row, then down to the rows of the parts
      for (let i = 0; i < 30; ++i) press("ArrowLeft");
      for (let i = 0; i < 2; ++i) press("ArrowDown");
      await to(26);
      press("Enter");
      await to(2);
      await edited(() => press("Enter"), "the wire");
      expect((await circuit()).wires.length).toBe(before + 1);
      editor().setTool("select");
      await edited(() => editor().undo(), "the undo");
    },
    "History: Ctrl+Z": async () => {
      editor().select(["r-d13"]);
      const before = await count();
      await edited(() => press("Delete"), "the deletion");
      await edited(() => ctrl("z"), "Ctrl+Z");
      expect(await count()).toBe(before);
    },
    "History: Ctrl+Shift+Z": async () => {
      const before = await count();
      await edited(() => ctrl("Z", {shiftKey: true}), "Ctrl+Shift+Z");
      expect(await count()).toBe(before - 1);
      await edited(() => ctrl("z"), "Ctrl+Z");
      await edited(() => ctrl("y"), "Ctrl+Y");
      expect(await count()).toBe(before - 1);
      await edited(() => ctrl("z"), "Ctrl+Z");
    },
    "Clipboard: Ctrl+C": async () => {
      editor().select(["r-d13"]);
      ctrl("c");
      await until(() => editor().clipboard?.components?.length === 1, "the copy");
    },
    "Clipboard: Ctrl+X": async () => {
      const before = await count();
      editor().select(["r-d13"]);
      await edited(() => ctrl("x"), "the cut");
      expect(await count()).toBe(before - 1);
      expect(editor().clipboard.components.length).toBe(1);
      await edited(() => editor().undo(), "the undo");
    },
    "Clipboard: Ctrl+V": async () => {
      const before = await count();
      // With the pointer away from the board, the fragment goes to the first free place (a ghost follows it otherwise).
      await edited(() => {
        ctrl("v");
        // The browser follows the key with the event that carries the clipboard.
        const transfer = new DataTransfer();
        transfer.setData("text/plain", JSON.stringify(editor().clipboard));
        document.body.dispatchEvent(new ClipboardEvent("paste", {clipboardData: transfer, bubbles: true, cancelable: true}));
      }, "the paste");
      expect(await count()).toBe(before + 1);
      await edited(() => editor().undo(), "the undo");
    },
    "View: H": async () => { press("h"); expect(editor().tool).toBe("hand"); editor().setTool("select"); },
    "View: +": async () => { const before = camera().percent; press("+"); await until(() => camera().percent === before + 25, "zoom in"); },
    "View: −": async () => { const before = camera().percent; press("-"); await until(() => camera().percent === before - 25, "zoom out"); },
    "View: F": async () => {
      // The fit of the whole circuit depends on the size of the window: what the camera itself fits is the reference.
      camera().fit();
      await new Promise((resolve) => setTimeout(resolve, 400));
      const fitted = view();
      camera().set({x: -300, y: -50, scale: 3});
      press("f");
      await until(() => Object.keys(fitted).every((name) => Math.abs(view()[name] - fitted[name]) < 0.5), "the whole circuit");
    },
    "View: Shift+F": async () => {
      camera().set({x: 0, y: 0, scale: 1});
      editor().select(["r-d13"]);
      press("F", {shiftKey: true});
      await until(() => camera().state.scale > 1.2, "the selection");
    },
    "View: M": async () => {
      const focused = () => document.querySelector(".workspace").classList.contains("focus");
      expect(focused()).toBe(false);
      press("m");
      await until(focused, "the focus on the board");
      expect(getComputedStyle(document.querySelector(".instruments")).display).toBe("none");
      press("m");
      await until(() => !focused(), "the panels back");
    },
    "View: Ctrl+wheel": async () => {
      const box = board().getBoundingClientRect();
      const before = camera().state.scale;
      board().dispatchEvent(new WheelEvent("wheel", {bubbles: true, cancelable: true, ctrlKey: true, deltaY: -100, clientX: box.left + box.width / 2, clientY: box.top + box.height / 2}));
      await until(() => camera().state.scale > before, "zoom around the pointer");
    },
    "View: Wheel": async () => {
      camera().set({x: 0, y: 0, scale: 3});
      const box = board().getBoundingClientRect();
      const wheel = (more) => board().dispatchEvent(new WheelEvent("wheel", {bubbles: true, cancelable: true, clientX: box.left + 100, clientY: box.top + 100, ...more}));
      const start = view();
      wheel({deltaY: 60});
      await until(() => camera().state.y !== start.y, "the view moved");
      const moved = view();
      wheel({deltaY: 60, shiftKey: true});
      await until(() => camera().state.x !== moved.x, "sideways");
    },
    "Issues: F8": async () => {
      await edited(() => editor().edit({op: "add", type: "led", id: "alone", at: {anode: "h27", cathode: "h28"}}), "a LED on its own");
      await until(() => editor().diagnostics.diagnostics.length > 1, "its issues");
      press("F8");
      await until(() => editor().diagnostics.bubble, "the bubble of an issue");
    },
    "Issues: Shift+F8": async () => {
      const first = editor().diagnostics.bubble.textContent;
      press("F8", {shiftKey: true});
      await until(() => editor().diagnostics.bubble && editor().diagnostics.bubble.textContent !== first, "the previous issue");
      press("Escape");
      await edited(() => editor().undo(), "the undo");
    },
    "Simulation: Space": async () => {
      const running = sf().state.running;
      press(" ");
      await until(() => sf().state.running !== running, "run or pause");
      press(" ");
      await until(() => sf().state.running === running, "back");
    },
    "Simulation: S": async () => {
      await sf().pause();
      await until(() => !sf().state.running, "paused");
      const cycles = sf().state.cycles;
      press("s");
      await until(() => sf().state.cycles > cycles, "a step");
    },
    "Simulation: R": async () => { press("r"); await until(() => sf().state.cycles === 0, "the reset"); },
    "File: Ctrl+S": async () => {
      ctrl("s");
      await until(() => editor().files.card?.querySelector("input[name=file]"), "the card that names the file");
      editor().files.card.querySelector("input").dispatchEvent(new KeyboardEvent("keydown", {key: "Escape", bubbles: true, cancelable: true}));
      expect(editor().files.card).toBeNull();
    },
    "File: Ctrl+Shift+S": async () => {
      document.activeElement?.blur();
      ctrl("S", {shiftKey: true});
      await until(() => editor().files.card?.querySelector("input[name=file]"), "the card of Save as");
      editor().files.card.querySelector("input").dispatchEvent(new KeyboardEvent("keydown", {key: "Escape", bubbles: true, cancelable: true}));
    },
    "Help: ?": async () => {
      press("?");
      await until(() => editor().shortcuts.isOpen, "the list");
      editor().shortcuts.close();
    },
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board");
    // The system clipboard of the test machine is not this page's: copies reach a stand-in, pastes come as paste events.
    try { Object.defineProperty(navigator, "clipboard", {configurable: true, value: {writeText: async () => {}, readText: async () => ""}}); } catch { /* Kept */ }
    try { for (const name of Object.keys(localStorage)) if (name.startsWith("siliconforge.camera.")) localStorage.removeItem(name); } catch { /* None */ }
  }, 40000);

  const rows = () => editor().shortcuts.groups.flatMap((group) => group.rows.map((row) => `${group.title}: ${row.keys}`));

  it("has a check for every row of the list", () => {
    expect(Object.keys(checks).sort()).toEqual(rows().sort());
  });

  for (const name of Object.keys(checks)) {
    it(name, async () => {
      expect(rows()).toContain(name);
      // F8 then Shift+F8 and Ctrl+Z then Ctrl+Shift+Z follow one another: the state of the first is that of the second.
      if (!/Shift\+F8|Ctrl\+Shift\+Z/.test(name)) rest();
      await checks[name]();
    }, 40000);
  }
});
