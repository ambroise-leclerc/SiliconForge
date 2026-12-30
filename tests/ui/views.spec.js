// The views in a window of their own (ui/views.js): the instruments and the side column leave the main window, which
// gives their place to the board, and come back when their window closes. A spec has one page only, the one under test:
// what opens the windows is replaced by a stand-in, and the page of a detached view is this page asked for one view.
jasmine.getEnv().configure({random: false});
// A window behind others has its timers slowed to one a second: the waits of a case then outlast the default 5 s.
jasmine.DEFAULT_TIMEOUT_INTERVAL = 60000;

describe("Views in a window of their own", () => {
  const sf = () => window.siliconForge;
  const views = () => sf().views;
  const box = (selector) => document.querySelector(selector).getBoundingClientRect();
  const shown = (selector) => box(selector).width > 0 && box(selector).height > 0;
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  /** What the window of a view of this main window tells it, as the application relays it. */
  const told = (topic, value) => sf().onTold(topic, JSON.stringify({owner: views().owner, value}));
  const kept = async (key) => { const [found, text] = await webFront.cppFunction("webfront.services.preferences.get")(key); return found ? text : null; };
  // The stand-in of the window service: it notes what is opened, and closes as the person closes a window.
  const windows = {open: [], closed: null, refuse: false};
  const opener = {
    async open(name) { if (windows.refuse) throw new Error("no window"); windows.open.push(name); },
    async close(name) { windows.open = windows.open.filter((other) => other !== name); },
    onClosed(handler) { windows.closed = handler; },
  };

  beforeAll(async () => {
    await sf().waitFor((state) => state.cycles > 0, 20000);
    await sf().waitFor(() => sf().menu, 20000);
    await views().ready;
    await window.siliconForge.modules.Prefs.ready;
    views().opener = opener;
    views().patience = 50;  // No other window answers here
  });

  it("offers each view from a button of its panel and from the View menu", () => {
    expect(views().names).toEqual(["instruments", "side", "bench", "terminal", "editor", "serial"]);
    expect(views().tabs).toEqual(["bench", "terminal", "editor"]);
    expect(views().only).toBeNull();
    for (const id of ["detach-instruments", "detach-tab"]) {
      const button = document.getElementById(id);
      expect(shown(`#${id}`)).withContext(id).toBe(true);
      expect(button.getAttribute("aria-label")).toContain("window of");
    }
    expect(document.getElementById("detach-instruments").getAttribute("aria-pressed")).toBe("false");
    for (const id of ["view.detachBench", "view.detachTerminal", "view.detachSources"]) expect(sf().menu.ids).toContain(id);
    expect(sf().menu.ids).toContain("view.detachInstruments");
    expect(sf().menu.ids).toContain("view.detachSide");
  });

  it("gives the place of the instruments to the board, and brings them back when their window is closed", async () => {
    const before = {board: box(".board").height, instruments: box(".instruments").height};
    document.getElementById("detach-instruments").click();
    await until(() => views().isDetached("instruments"), "the instruments detached");
    expect(windows.open).toEqual(["instruments"]);
    expect(shown(".instruments")).toBe(false);
    expect(shown(".side")).toBe(true);
    await until(() => box(".board").height > before.board + before.instruments - 4, "the board grown");
    expect(document.getElementById("detach-instruments").getAttribute("aria-pressed")).toBe("true");
    await until(async () => await kept("siliconforge.detached") === '["instruments"]', "the detached view kept by the application");
    // The person closes the window of the view.
    windows.open = [];
    windows.closed("instruments");
    await until(() => shown(".instruments"), "the instruments back");
    expect(views().detached).toEqual([]);
    await until(() => Math.abs(box(".board").height - before.board) < 2, "the board as it was");
    await until(async () => await kept("siliconforge.detached") === "[]", "nothing detached kept");
  });

  it("detaches the side column from the menu, and attaches it again from the same entry", async () => {
    const before = box(".board").width;
    sf().menu.choose("view.detachSide");
    await until(() => views().isDetached("side"), "the side column detached");
    expect(shown(".side")).toBe(false);
    expect(shown(".instruments")).toBe(true);
    await until(() => box(".board").width > before + 200, "the board widened");
    // The window of the column says the tab it shows: the column comes back on it.
    if (!document.getElementById("editor-toggle").hidden) {
      told("side.selected", ("editor"));
    }
    sf().menu.choose("view.detachSide");
    await until(() => !views().isDetached("side"), "the side column back");
    if (!document.getElementById("editor-toggle").hidden) {
      expect(document.getElementById("editor-toggle").getAttribute("aria-selected")).toBe("true");
      document.getElementById("bench-tab").click();
      await until(() => document.getElementById("bench-tab").getAttribute("aria-selected") === "true", "the Bench tab again");
    }
    expect(windows.open).toEqual([]);
    await until(() => Math.abs(box(".board").width - before) < 2, "the board as it was");
  });

  it("keeps the whole work area for the board in focus, whatever is detached", async () => {
    const area = () => { const style = getComputedStyle(document.querySelector(".workspace")), at = box(".workspace");
      return {width: at.width - parseFloat(style.paddingLeft) - parseFloat(style.paddingRight), height: at.height - parseFloat(style.paddingTop) - parseFloat(style.paddingBottom)}; };
    for (const name of ["instruments", "side"]) {
      await views().detach(name);
      document.getElementById("focus-toggle").click();
      await until(() => Math.abs(box(".board").width - area().width) < 2 && Math.abs(box(".board").height - area().height) < 2, `the board in the whole area, ${name} detached`);
      document.getElementById("focus-toggle").click();
      await views().attach(name);
    }
    await until(() => shown(".instruments") && shown(".side"), "the panels back");
  });

  it("gives the board the whole work area when both views are detached, and hears no other main window", async () => {
    const area = () => { const style = getComputedStyle(document.querySelector(".workspace")), at = box(".workspace");
      return {width: at.width - parseFloat(style.paddingLeft) - parseFloat(style.paddingRight), height: at.height - parseFloat(style.paddingTop) - parseFloat(style.paddingBottom)}; };
    await views().detach("instruments");
    await views().detach("side");
    await until(() => Math.abs(box(".board").width - area().width) < 2 && Math.abs(box(".board").height - area().height) < 2, "the board in the whole area");
    // In every arrangement of the panels.
    for (const choice of ["compact", "wide", "auto"]) {
      sf().layout.arrangement.choose(choice);
      await until(() => Math.abs(box(".board").width - area().width) < 2 && Math.abs(box(".board").height - area().height) < 2, `the board in the whole area, ${choice}`);
    }
    // What the views of another main window tell is not drawn here.
    sf().onTold("channels", JSON.stringify({owner: "another", value: {name: "Logic analyser", channels: [{pin: sf().state.pins[0].name, colour: "#e3b505", number: 1}]}}));
    await new Promise((resolve) => setTimeout(resolve, 150));
    expect(document.querySelectorAll("#breadboard .bb-channel-mark").length).toBe(0);
    await views().attach("side");
    await views().attach("instruments");
    await until(() => shown(".instruments") && shown(".side"), "the panels back");
  });

  it("leaves the panel where it is when its window does not open", async () => {
    windows.refuse = true;
    await expectAsync(views().detach("instruments")).toBeRejected();
    windows.refuse = false;
    expect(views().detached).toEqual([]);
    expect(shown(".instruments")).toBe(true);
  });

  it("draws on the board the channels the window of the instruments tells, while they are detached", async () => {
    const marks = () => [...document.querySelectorAll("#breadboard .bb-channel-mark")].map((mark) => mark.dataset.pin);
    await until(() => marks().length > 0, "the rings of the channels of this window");
    const pin = marks()[0];
    await views().detach("instruments");
    await until(() => marks().length === 0, "no ring while the other window has told nothing");
    told("channels", ({name: "Logic analyser", channels: [{pin, colour: "#e3b505", number: 1}]}));
    await until(() => marks().join() === pin, "the ring of the channel told");
    told("channel.lit", (pin));
    await until(() => document.querySelector(`#breadboard .bb-channel-mark[data-pin="${pin}"]`).classList.contains("lit"), "the leg lit from the other window");
    // What the other window had when it closes is what the panel shows when it is back: here, one channel of the two.
    told("settings", ({devices: ["logic"], instruments: {mode: "logic", auto: false, span: 0.5, channels: [pin],
                                                                            trigger: {source: null, rising: true, single: false}, uart: {source: null, baud: 0}}}));
    await views().attach("instruments");
    await until(() => shown(".instruments"), "the instruments back");
    await until(() => marks().join() === pin, "the channels the other window had");
  });

  it("marks among the channels the pins on the nets of what is selected on the board, in this window or in the other", async () => {
    const editor = sf().circuitEditor, instruments = sf().instruments;
    // A part wired to a pin the analyser shows.
    const shownPins = instruments.channels().map((channel) => channel.pin);
    const circuit = await sf().circuit();
    const part = [...circuit.components, ...(circuit.wires ?? [])].map((component) => component.id).find((id) => {
      editor.select([id]);
      return editor.selectionPins.some((pin) => shownPins.includes(pin));
    });
    expect(part).withContext("a part on the net of a channel").toBeDefined();
    const pins = editor.selectionPins.filter((pin) => shownPins.includes(pin));
    await until(() => instruments.marked.join() === pins.join(), "the channels of the selection marked");
    expect(document.querySelectorAll("#instruments .channel-chip.picked").length).toBe(pins.length);
    editor.select([]);
    await until(() => instruments.marked.length === 0, "no channel marked without a selection");
    // Detached: the other window marks what it is told, and the panel marks the selection again when it is back.
    editor.select([part]);
    await views().detach("instruments");
    expect(instruments.marked).toEqual([]);
    await views().attach("instruments");
    await until(() => instruments.marked.join() === pins.join(), "the selection marked again in the panel back");
    editor.select([]);
  });

  it("hands the cursors with the panel, from a window to the other", async () => {
    const instruments = sf().instruments;
    const pin = instruments.channels()[0].pin;
    await views().detach("instruments");
    told("settings", ({devices: ["logic"], cursors: [0.001, 0.003], instruments: {mode: "logic", auto: false, span: 0.5, channels: [pin],
                       trigger: {source: null, rising: true, single: false}, uart: {source: null, baud: 0}}}));
    await views().attach("instruments");
    await until(() => instruments.view.cursors.join() === "0.001,0.003", "the cursors the other window had");
    expect(sf().settings().cursors).toBeUndefined();  // Not kept by the session
    instruments.set({cursors: [null, null]});
  });

  it("gives a tab of the side column a window of its own, and the column its other tabs", async () => {
    const tab = (name) => document.getElementById({bench: "bench-tab", terminal: "terminal-toggle", editor: "editor-toggle"}[name]);
    const here = (name) => !tab(name).hidden && !tab(name).hasAttribute("data-away");
    const offered = views().tabs.filter((name) => !tab(name).hidden);
    const width = box(".board").width;
    // The button of the column detaches the tab shown.
    sf().side.select("bench");
    document.getElementById("detach-tab").click();
    await until(() => views().isDetached("bench"), "the Bench tab detached");
    expect(windows.open).toEqual(["bench"]);
    expect(shown("#bench-tab")).toBe(false);
    if (offered.length > 1) {
      // The column stays, on another of its tabs.
      expect(shown(".side")).toBe(true);
      expect(sf().side.selected).not.toBe("bench");
      expect(shown("#side-bench")).toBe(false);
      // The arrows go over the tabs this window has.
      const first = tab(offered[1]);
      first.focus();
      first.dispatchEvent(new KeyboardEvent("keydown", {key: "Home", bubbles: true}));
      expect(sf().side.selected).toBe(offered[1]);
    }
    // Every tab away: the column gives its place to the board, as when it is detached whole.
    for (const name of offered.slice(1)) await views().detach(name);
    await until(() => !shown(".side") && box(".board").width > width + 200, "the board in the place of the column");
    expect(views().gone("side")).toBe(true);
    expect(views().isDetached("side")).toBe(false);
    await until(async () => await kept("siliconforge.detached") === JSON.stringify(offered), "the detached tabs kept");
    // The person closes the window of the Bench: the column is back with that tab.
    windows.open = windows.open.filter((name) => name !== "bench");
    windows.closed("bench");
    await until(() => shown(".side") && here("bench") && sf().side.selected === "bench", "the Bench tab back and shown");
    await until(() => shown("#side-bench"), "the bench shown");
    // The whole column and its tabs exclude each other.
    await views().detach("side");
    expect(views().detached).toEqual(["side"]);
    expect(windows.open).toEqual(["side"]);
    for (const name of offered) expect(here(name)).withContext(name).toBe(true);
    sf().menu.choose("view.detachBench");
    await until(() => views().isDetached("bench") && !views().isDetached("side"), "the tab detached, the column back");
    expect(windows.open).toEqual(["bench"]);
    sf().menu.choose("view.detachBench");
    await until(() => views().detached.length === 0 && shown(".side"), "everything back");
    await until(() => Math.abs(box(".board").width - width) < 2, "the board as it was");
    sf().side.select("bench");
  });

  it("gives the serial monitor a window of its own, and takes it back with the tab or the column that holds it", async () => {
    const serial = '.side-pane [data-fold="serial"]';
    const button = document.getElementById("detach-serial");
    sf().side.select("bench");
    expect(shown(serial)).toBe(true);
    expect(shown("#detach-serial")).toBe(true);
    expect(sf().menu.ids).toContain("view.detachSerial");
    const others = [...document.querySelectorAll(".side-pane > [data-fold]")].filter((section) => section.dataset.fold !== "serial" && !section.hidden).length;
    button.click();
    await until(() => views().isDetached("serial"), "the serial monitor detached");
    expect(windows.open).toEqual(["serial"]);
    expect(button.getAttribute("aria-pressed")).toBe("true");
    // It leaves the Bench tab, whose other sections stay.
    expect(shown(serial)).toBe(false);
    expect(shown(".side")).toBe(true);
    expect([...document.querySelectorAll(".side-pane > [data-fold]")].filter((section) => section.dataset.fold !== "serial" && !section.hidden).length).toBe(others);
    // The Bench tab holds it, and the column holds the tab: detaching either takes the serial monitor back first.
    await views().detach("bench");
    expect(views().detached).toEqual(["bench"]);
    expect(windows.open).toEqual(["bench"]);
    await views().detach("serial");
    expect(views().detached).toEqual(["serial"]);
    await views().detach("side");
    expect(views().detached).toEqual(["side"]);
    sf().menu.choose("view.detachSerial");
    await until(() => views().isDetached("serial") && !views().isDetached("side"), "the serial monitor detached, the column back");
    // The person closes its window: the section is back in the Bench tab.
    windows.open = [];
    windows.closed("serial");
    await until(() => shown(serial), "the serial monitor back");
    expect(button.getAttribute("aria-pressed")).toBe("false");
    // In the page asked for it: that section alone, unfolded, in the whole window.
    const root = document.documentElement;
    const section = document.querySelector(serial);
    section.classList.add("collapsed");
    Object.assign(root.dataset, {only: "side", tab: "bench", part: "serial"});
    await until(() => !shown(".board") && !shown(".side-tabs") && shown("#serial-output"), "the serial monitor alone");
    expect([...document.querySelectorAll(".side-pane > [data-fold]")].filter((other) => other !== section && other.getBoundingClientRect().height > 0)).toEqual([]);
    expect(box(serial).width).toBeGreaterThan(root.clientWidth - 40);
    expect(box(serial).height).toBeGreaterThan(root.clientHeight - 40);
    expect(shown("#detach-serial")).toBe(false);
    expect(box("#serial-text").width).toBeGreaterThan(box("#serial-form").width / 2);  // The field keeps its room, folded or not
    for (const name of ["only", "tab", "part"]) delete root.dataset[name];
    section.classList.remove("collapsed");
    await until(() => shown(".board") && shown(".side-tabs"), "the window back");
  });

  it("shows one tab and no other in the page asked for it", async () => {
    const root = document.documentElement;
    root.dataset.only = "side";
    root.dataset.tab = "bench";
    await until(() => !shown(".board") && !shown(".side-tabs") && shown("#side-bench"), "the bench alone");
    // The tab of the window is the one shown, whatever is asked.
    sf().side.select("editor");
    expect(sf().side.selected).toBe("bench");
    expect(box("#side-bench").width).toBeGreaterThan(root.clientWidth - 40);
    delete root.dataset.only;
    delete root.dataset.tab;
    await until(() => shown(".board") && shown(".side-tabs"), "the window back");
  });

  it("shows one view and nothing else in the page asked for it", async () => {
    const root = document.documentElement;
    const window = () => ({width: root.clientWidth, height: root.clientHeight});
    for (const [only, selector, hidden] of [["instruments", ".instruments", ".side"], ["side", ".side", ".instruments"]]) {
      root.dataset.only = only;
      await until(() => !shown(".board") && !shown(".appbar") && !shown(".statusbar"), `the rest of the window gone for ${only}`);
      expect(shown(hidden)).withContext(only).toBe(false);
      expect(shown("#detach-instruments") || shown("#detach-tab")).withContext(only).toBe(false);
      await until(() => box(selector).width > window().width - 40 && box(selector).height > window().height - 40, `${only} in the whole window`);
    }
    delete root.dataset.only;
    await until(() => shown(".board") && shown(".appbar"), "the window back");
  });
});
