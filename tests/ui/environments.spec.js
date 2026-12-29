// The New card by environment (#312, #337, ADR 0015): what a project is made for is chosen first, among tiles, then its
// chip, among tiles that say what each chip is. The microcontroller and the FPGA are the environments there are; RISC-V is
// shown as what is coming. The list of the chips stays in the card as the model of the tiles.
jasmine.getEnv().configure({random: false});

describe("New card by environment", () => {
  const sf = () => window.siliconForge;
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const card = () => document.querySelector(".sf-card");
  const radios = (name) => [...card().querySelectorAll(`input[name=${name}]`)];
  const tileOf = (radio) => radio.closest("label");
  const open = async () => {
    if (!card()) document.getElementById("circuit-new").click();
    await until(() => card()?.querySelector("input[name=chip]"), "the tiles of the chips");
  };
  const close = async () => {
    card()?.dispatchEvent(new KeyboardEvent("keydown", {key: "Escape", bubbles: true, cancelable: true}));
    await until(() => !card(), "the card closed");
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
  }, 40000);
  afterEach(close);

  it("says what each chip of the catalogue is", async () => {
    const targets = await sf().targets();
    expect(targets.map((target) => target.id)).toEqual(await sf().mcus());
    for (const target of targets) {
      // A chip that runs a program is a microcontroller; the others are FPGAs.
      expect(["mcu", "fpga"]).withContext(target.id).toContain(target.environment);
      expect(target.architecture).withContext(target.id).toBe(target.environment === "mcu" ? "avr" : "fpga");
      expect(target.name.toLowerCase()).withContext(target.id).toBe(target.id);
      expect(target.package).withContext(target.id).not.toBe("");
      expect(target.pins).withContext(target.id).toBeGreaterThan(0);
      expect(target.clockHz).withContext(target.id).toBeGreaterThan(0);
    }
    expect(targets.find((target) => target.id === "atmega328p")).toEqual(jasmine.objectContaining({name: "ATmega328P", environment: "mcu", package: "PDIP28", pins: 28, clockHz: 16000000}));
    expect(targets.find((target) => target.id === "gw1nsr-4c")).toEqual(jasmine.objectContaining({name: "GW1NSR-4C", environment: "fpga", package: "QFN48P", pins: 48}));
    expect(targets.find((target) => target.id === "gw1nr-9")).toEqual(jasmine.objectContaining({name: "GW1NR-9", environment: "fpga", package: "QFN88P", pins: 88}));
  });

  it("offers the environments as tiles: the microcontroller, the FPGA, and the one to come shown as such", async () => {
    await open();
    const environments = radios("environment");
    expect(environments.map((radio) => radio.value)).toEqual(["mcu", "fpga", "riscv"]);
    expect(environments.map((radio) => radio.checked)).toEqual([true, false, false]);
    expect(environments.map((radio) => radio.disabled)).withContext("what is to come cannot be chosen").toEqual([false, false, true]);
    expect(tileOf(environments[0]).textContent).toContain("Microcontroller");
    expect(tileOf(environments[1]).textContent).toContain("FPGA");
    expect(tileOf(environments[2]).title).withContext("what RISC-V will be").toMatch(/32-bit/);
    for (const radio of environments) {
      const box = tileOf(radio).getBoundingClientRect(), within = card().getBoundingClientRect();
      expect(box.width).withContext(`${radio.value} is drawn`).toBeGreaterThan(40);
      expect(box.right).withContext(`${radio.value} stays in the card`).toBeLessThanOrEqual(within.right + 0.5);
      expect(tileOf(radio).querySelector("svg")).withContext(`${radio.value} has a drawing`).not.toBeNull();
      const title = tileOf(radio).querySelector(".sf-choice-title");
      expect(title.scrollWidth).withContext(`${radio.value}: its name is not cut`).toBeLessThanOrEqual(title.clientWidth + 1);
    }
    // The card stays in the window: what would not fit is scrolled to, the button that creates included.
    expect(card().getBoundingClientRect().bottom).withContext("the card ends in the window").toBeLessThanOrEqual(window.innerHeight + 0.5);
    expect(getComputedStyle(card()).overflowY).toBe("auto");
    // The name is still the first field: typing a name is what the person does first.
    expect(document.activeElement).toBe(card().querySelector("input[name=name]"));
    // What the card is told in one line, under the tiles, is what the environment chosen is.
    expect(card().querySelector(".sf-choice-about").textContent).toMatch(/firmware/);
    await Promise.all(card().getAnimations().map((animation) => animation.finished.catch(() => {})));
    if (window.webFrontCapture) await webFrontCapture.screenshot("new-card-environments");
  });

  it("offers a tile per chip, which says what the chip is", async () => {
    await open();
    const targets = await sf().targets();
    const chips = radios("chip");
    expect(chips.map((radio) => radio.value)).toEqual(targets.map((target) => target.id));
    // Only the chips of the environment chosen are shown.
    for (const target of targets)
      expect(tileOf(chips.find((radio) => radio.value === target.id)).hidden).withContext(target.id).toBe(target.environment !== "mcu");
    const select = card().querySelector("select[name=mcu]");
    expect(select.closest("label").hidden).withContext("the list gives its place to the tiles").toBe(true);
    expect(chips.find((radio) => radio.checked).value).toBe(select.value);
    for (const target of targets) {
      const text = tileOf(chips.find((radio) => radio.value === target.id)).textContent;
      expect(text).toContain(target.name);
      expect(text).toContain(target.package);
      expect(text).toContain(`${target.pins} pins`);
    }
    expect(tileOf(chips.find((radio) => radio.value === "atmega328p")).textContent).toContain("16 MHz");
  });

  it("chooses in the list of the microcontrollers from a tile, and the other way round", async () => {
    await open();
    const select = card().querySelector("select[name=mcu]");
    const tiny = radios("chip").find((radio) => radio.value === "attiny424");
    tiny.click();
    expect(select.value).toBe("attiny424");
    // The supports are those of the chip chosen: the adapter of the ATtiny424.
    await until(() => card().querySelector('input[name=support][value^="board:"]'), "the board of the ATtiny424");
    select.value = "atmega328p";
    select.dispatchEvent(new Event("change", {bubbles: true}));
    expect(radios("chip").find((radio) => radio.checked).value).toBe("atmega328p");
    await until(() => !card().querySelector('input[name=support][value^="board:"]'), "the supports of the ATmega328P");
  });

  it("creates the circuit of the chip chosen by its tile", async () => {
    await open();
    radios("chip").find((radio) => radio.value === "attiny424").click();
    card().querySelector("input[name=name]").value = "By a tile";
    card().querySelector("button[type=submit]").click();
    await sf().waitFor((state) => state.mcu === "ATtiny424", 20000);
    expect((await sf().circuit()).name).toBe("By a tile");
    // Back to the chip of the other specs of this run.
    await open();
    radios("chip").find((radio) => radio.value === "atmega328p").click();
    card().querySelector("button[type=submit]").click();
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
  });
});
