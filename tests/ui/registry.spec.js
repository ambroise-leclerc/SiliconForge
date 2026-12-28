// The registry of the page (ui/registry.js, #307): a panel and a command are declared once, and the windows of the views
// (ui/views.js), the application menu (ui/menu.js) and the commands of the palette are drawn from what it holds.
jasmine.getEnv().configure({random: false});

describe("Registry of panels and commands", () => {
  const sf = () => window.siliconForge;
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const registry = () => sf().registry;
  const entries = (items) => items.flatMap((item) => (item.items ? entries(item.items) : item.id ? [item] : []));

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
    await until(() => sf().menu, "the menu", 20000);
  }, 40000);

  it("declares the panels the views are made of", () => {
    const windowed = registry().panels.all.filter((panel) => panel.window);
    expect(windowed.map((panel) => panel.id)).withContext("a view per panel that has a window").toEqual(sf().views.names);
    expect(windowed.filter((panel) => panel.tab).map((panel) => panel.id)).withContext("the tabs of the side column").toEqual(sf().views.tabs);
    for (const panel of registry().panels.all) {
      expect(typeof panel.title).withContext(`${panel.id} has a title`).toBe("string");
      for (const held of panel.holds) expect(registry().panels.has(held)).withContext(`${panel.id} holds ${held}`).toBe(true);
      for (const id of [panel.tab, panel.button].filter(Boolean)) expect(document.getElementById(id)).withContext(`${panel.id}: #${id}`).not.toBeNull();
    }
  });

  it("declares the commands the application menu shows, and no other entry", () => {
    const shown = entries(sf().menu.items);
    for (const item of shown) {
      const command = registry().commands.get(item.id);
      expect(command).withContext(item.id).not.toBeNull();
      expect(command.label).withContext(item.id).toBe(item.label);
      expect(command.shortcut).withContext(`${item.id}: shortcut`).toBe(item.shortcut);
      expect(typeof command.run).withContext(`${item.id} does something`).toBe("function");
    }
    expect(registry().commands.all.filter((command) => command.menu).map((command) => command.id).sort())
      .withContext("every command of the menu is one of its entries").toEqual(shown.map((item) => item.id).sort());
  });

  it("draws the entries that show or detach a panel from that panel", () => {
    for (const panel of registry().panels.all) {
      for (const entry of [panel.show, panel.detach].filter(Boolean)) {
        expect(sf().menu.ids).withContext(`${panel.id}: ${entry.command}`).toContain(entry.command);
        expect(registry().commands.get(entry.command).label).toBe(entry.label);
      }
    }
  });

  it("registers an id once, and keeps what it was given", () => {
    const first = registry().panels.all[0];
    expect(() => registry().panels.register({id: first.id, title: "Again"})).toThrowError(/already registered/);
    expect(() => registry().commands.register({label: "No id"})).toThrowError(/needs an id/);
    expect(Object.isFrozen(first)).toBe(true);
    expect(registry().panels.get("no-such-panel")).toBeNull();
  });

  it("does what a command does when it is chosen by its id", async () => {
    sf().menu.choose("view.pinout");
    await until(() => document.getElementById("tab-pinout").getAttribute("aria-selected") === "true", "the pinout");
    registry().commands.get("view.breadboard").run();
    await until(() => document.getElementById("tab-breadboard").getAttribute("aria-selected") === "true", "the breadboard");
  });
});
