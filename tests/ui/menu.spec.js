// The application menu of the native window (ui/menu.js): the page installs it through WebFront's window service, and a
// choice made in the native menu comes back to the page, which does what its own control does. The specs run in the
// embedded view, where the menu exists; a page in a browser is refused by the service and keeps its buttons.
jasmine.getEnv().configure({random: false});

describe("Application menu of the native window", () => {
  const sf = () => window.siliconForge;
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const menu = () => sf().menu;
  const labels = (items) => items.flatMap((item) => (item.items ? labels(item.items) : item.id ? [item.id] : []));

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
    await until(() => menu(), "the menu", 20000);
  }, 40000);

  it("is installed in the window, with an action for every entry", async () => {
    expect(await menu().installed).withContext("the window shows the menu").toBe(true);
    expect(menu().items.map((item) => item.label)).toEqual(["File", "View", "Simulation", "Help"]);
    const ids = labels(menu().items);
    expect(new Set(ids).size).withContext("unique ids").toBe(ids.length);
    expect(ids.slice().sort()).withContext("every entry has an action, every action an entry").toEqual(menu().ids.slice().sort());
    expect(ids.some((id) => id.startsWith("file.example."))).withContext("the examples").toBe(true);
  });

  it("does what the controls of the page do when an entry is chosen in the native menu", async () => {
    await menu().activate("view.pinout");
    await until(() => document.getElementById("tab-pinout").getAttribute("aria-selected") === "true", "the Pinout view");
    await menu().activate("view.breadboard");
    await until(() => document.getElementById("tab-breadboard").getAttribute("aria-selected") === "true", "the Breadboard view");

    await menu().activate("simulation.speed.2");
    await until(() => document.getElementById("speed").value === "2", "the speed in the list");
    await menu().activate("simulation.speed.1");
    await until(() => document.getElementById("speed").value === "1", "the speed back to real time");

    if (!sf().state.running) await sf().run();
    // The Run button says what it does next, by its label and by its icon.
    const run = document.getElementById("run");
    const icons = () => ["run", "pause"].map((name) => getComputedStyle(run.querySelector(`.icon-${name}`)).display !== "none");
    await menu().activate("simulation.run");
    await until(() => !sf().state.running && run.textContent === "Run", "the pause");
    expect(icons()).withContext("paused: the icon of Run").toEqual([true, false]);
    await menu().activate("simulation.run");
    await until(() => sf().state.running && run.textContent === "Pause", "the run");
    expect(icons()).withContext("running: the icon of Pause").toEqual([false, true]);
    await sf().pause();
    await menu().activate("simulation.reset");
    await until(() => sf().state.cycles < 1000, "the reset");
  });

  it("opens the list of the shortcuts and the card of a new circuit", async () => {
    await menu().activate("help.shortcuts");
    await until(() => sf().circuitEditor.shortcuts?.isOpen, "the list of the shortcuts");
    sf().circuitEditor.shortcuts.close();
    await menu().activate("file.new");
    await until(() => document.querySelector(".sf-card"), "the card of New");
    document.querySelector(".sf-card").dispatchEvent(new KeyboardEvent("keydown", {key: "Escape", bubbles: true, cancelable: true}));
    await until(() => !document.querySelector(".sf-card"), "the card dismissed");
  });

  it("gives the focus back to the menu of the project when a choice closes it, and when its card is dismissed", async () => {
    const project = document.getElementById("project-menu"), summary = project.querySelector("summary");
    const settle = () => new Promise((resolve) => setTimeout(resolve, 30));
    project.open = true;
    const examples = document.getElementById("example-select");
    examples.focus();
    examples.dispatchEvent(new Event("change", {bubbles: true}));  // The placeholder: nothing is loaded
    await until(() => !project.open, "the menu closed by a choice");
    await settle();
    expect(document.activeElement).withContext("after a choice in a list").toBe(summary);

    project.open = true;
    const opener = document.getElementById("circuit-new");
    opener.focus();
    opener.click();
    await until(() => document.querySelector(".sf-card"), "the card of New");
    expect(project.open).withContext("the menu closes under its card").toBe(false);
    const card = document.querySelector(".sf-card").getBoundingClientRect(), under = summary.getBoundingClientRect();
    expect(Math.abs(card.top - under.bottom)).withContext("the card opens under the menu").toBeLessThan(24);
    await settle();
    expect(document.querySelector(".sf-card").contains(document.activeElement) || document.activeElement === summary).withContext("the focus is in the card or on the menu").toBe(true);
    (document.querySelector(".sf-card input") ?? document.querySelector(".sf-card")).dispatchEvent(new KeyboardEvent("keydown", {key: "Escape", bubbles: true, cancelable: true}));
    await until(() => !document.querySelector(".sf-card"), "the card dismissed");
    expect(document.activeElement).withContext("after the card is dismissed").toBe(summary);
    summary.blur();
  });

  it("refuses an entry that does not exist", async () => {
    await expectAsync(menu().activate("no.such.entry")).toBeRejected();
  });
});
