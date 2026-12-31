// The welcome screen (#312, ADR 0015): what the window opens on when it was started with nothing named, over the
// demonstration circuit. The specs follow each other as a person would: the first one sees the window as it opened.
jasmine.getEnv().configure({random: false});

describe("The welcome screen", () => {
  const sf = () => window.siliconForge;
  const {until} = specSupport;
  const welcome = () => sf().welcome;
  const panel = () => document.querySelector(".wl-panel");
  const press = (key, more = {}) => (document.activeElement ?? document.body).dispatchEvent(new KeyboardEvent("keydown", {key, bubbles: true, cancelable: true, ...more}));
  const cards = () => [...panel().querySelectorAll(".wl-cards .ex-card")];
  const errors = [];

  beforeAll(async () => {
    window.addEventListener("error", (event) => errors.push(event.message));
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
  }, 40000);
  const reopen = async () => {
    if (!welcome().isOpen) document.getElementById("welcome-open").click();
    await until(() => panel() && cards().length > 0, "the welcome screen");
  };

  it("greets a window started with nothing named, over the demonstration circuit", async () => {
    await until(() => panel() && cards().length > 0, "the welcome screen", 20000);
    expect(panel().getAttribute("aria-modal")).toBe("true");
    expect(document.getElementById(panel().getAttribute("aria-labelledby")).textContent).toBe("Welcome to SiliconForge");
    expect(panel().contains(document.activeElement)).withContext("the focus is in it").toBe(true);
    expect((await sf().circuit()).id ?? sf().state.circuitFile).withContext("what is under it").toBeTruthy();
    // The environments: those of the application, the one to come shown as such.
    const tiles = [...panel().querySelectorAll(".wl-environment")];
    expect(tiles.map((tile) => [tile.dataset.environment, tile.disabled])).toEqual([["mcu", false], ["fpga", false], ["riscv", true]]);
    expect(document.activeElement).toBe(tiles[0]);
    // Two examples of each environment, on boards that differ, each drawn.
    const examples = await sf().examples();
    const kinds = cards().map((card) => examples.find((example) => example.id === card.dataset.example));
    expect(kinds.map((example) => example.environment ?? "mcu")).toEqual(["mcu", "mcu", "fpga", "fpga"]);
    expect(new Set(kinds.map((example) => example.circuit)).size).toBe(4);
    await until(() => cards().every((card) => card.querySelector(".ex-art").shadowRoot.querySelector(".board > svg")), "the four boards drawn", 20000);
    expect(panel().querySelector(".wl-recent").hidden).withContext("nothing was opened yet").toBe(true);
    const box = panel().getBoundingClientRect();
    expect(box.top).toBeGreaterThanOrEqual(0);
    expect(box.bottom).withContext("in the window").toBeLessThanOrEqual(innerHeight);
    if (window.webFrontCapture) await webFrontCapture.screenshot("welcome");
  }, 60000);

  it("keeps the focus and the keys to itself", async () => {
    const stops = [...panel().querySelectorAll("button, input")].filter((element) => !element.disabled);
    stops.at(-1).focus();
    press("Tab");
    expect(document.activeElement).withContext("after the last, the first").toBe(stops[0]);
    press("Tab", {shiftKey: true});
    expect(document.activeElement).withContext("before the first, the last").toBe(stops.at(-1));
    // The shortcuts of the application do not hear the keys: Space would run or pause.
    const {running} = sf().state;
    press(" ");
    press("a");
    await new Promise((resolve) => setTimeout(resolve, 200));
    expect(sf().state.running).toBe(running);
    expect(document.querySelector(".ce-palette:not([hidden])")).toBeNull();
  });

  it("leaves with Escape, and comes back from the Project menu only", async () => {
    press("Escape");
    expect(panel()).toBeNull();
    expect(welcome().isOpen).toBe(false);
    expect(JSON.parse(await webFront.cppFunction("sf.welcome")())).withContext("a page that is reloaded is not greeted").toBe(false);
    await reopen();
    panel().querySelector(".wl-continue").click();
    expect(panel()).toBeNull();
  });

  it("starts a project of an environment: the New card, on the chips of that environment", async () => {
    await reopen();
    panel().querySelector('.wl-environment[data-environment="fpga"]').click();
    expect(panel()).toBeNull();
    await until(() => document.querySelector(".sf-card input[name=chip]"), "the New card");
    const card = document.querySelector(".sf-card");
    expect(card.querySelector("input[name=environment]:checked").value).toBe("fpga");
    expect(card.querySelector("input[name=chip]:checked").closest("label").dataset.environment).toBe("fpga");
    card.dispatchEvent(new KeyboardEvent("keydown", {key: "Escape", bubbles: true, cancelable: true}));
    await until(() => !document.querySelector(".sf-card"), "the card closed");
  });

  it("opens an example, then offers it among the recent ones", async () => {
    await reopen();
    const card = cards().find((entry) => entry.dataset.example === "counter");
    card.click();
    expect(panel()).toBeNull();
    await sf().waitFor((state) => state.firmware === "counter.hex", 20000);
    await reopen();
    const recent = [...panel().querySelectorAll(".wl-recent button")];
    expect(recent.map((entry) => [entry.dataset.recent, entry.textContent])).toEqual([["example:counter", "7-segment counter"]]);
    expect(panel().querySelector(".wl-recent").hidden).toBe(false);
  }, 40000);

  it("leaves when something else is loaded under it, as an agent does", async () => {
    await reopen();
    await new Promise((resolve) => setTimeout(resolve, 200));  // It has seen what is under it
    await sf().selectCircuit("led-buttons");
    await until(() => !panel(), "the welcome screen gone", 10000);
    // A firmware of the same name as the one there: the names say nothing, the program is new all the same.
    await sf().loadExample("buttons");
    await sf().waitFor((state) => state.firmware === "buttons.hex", 20000);
    await reopen();
    await new Promise((resolve) => setTimeout(resolve, 200));
    await sf().loadExample("buttons");
    await until(() => !panel(), "the welcome screen gone again", 10000);
  });

  it("is not shown at startup any more once the person says so, and can be again", async () => {
    const {Prefs} = sf().modules;
    await reopen();
    const box = panel().querySelector("input[name=welcome]");
    expect(box.checked).toBe(true);
    box.click();
    expect(Prefs.get("siliconforge.welcome")).toBe("off");
    press("Escape");
    await welcome().greet();
    expect(panel()).withContext("the next startup").toBeNull();
    await reopen();
    panel().querySelector("input[name=welcome]").click();
    expect(Prefs.get("siliconforge.welcome")).toBe("on");
    press("Escape");
    await welcome().greet();
    expect(panel()).not.toBeNull();
    press("Escape");
    expect(errors).toEqual([]);
  });
});
