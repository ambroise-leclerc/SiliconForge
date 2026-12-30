// The window composed from the environment of its chip (#313, ADR 0015): what differs between a microcontroller and an
// FPGA is said once (ui/environments.js), and the window follows the chip it shows without being loaded again. The layout
// (the view of the board, the sections, the tab of the side column, the devices of the bench) is kept for each
// environment; the gallery of the examples and the files dropped on the window follow it too.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 30000;

describe("The window of an environment", () => {
  const sf = () => window.siliconForge;
  const $ = (id) => document.getElementById(id);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const shown = (element) => getComputedStyle(element).display !== "none";
  const view = () => document.querySelector(".tabs [data-view][aria-selected=true]")?.dataset.view;
  const choose = async (chip, environment) => {
    await sf().selectMcu(chip);
    await sf().waitFor((state) => state.mcuId === chip && state.environment === environment, 20000);
    await until(() => document.body.dataset.environment === environment, `the window of ${environment}`);
  };
  // out = NOT in, as Yosys writes it.
  const inverter = JSON.stringify({modules: {inverter: {attributes: {top: "00000000000000000000000000000001"},
    ports: {in: {direction: "input", bits: [2]}, out: {direction: "output", bits: [3]}},
    cells: {not: {type: "$not", parameters: {A_SIGNED: "0", A_WIDTH: "1", Y_WIDTH: "1"}, connections: {A: [2], Y: [3]}}}, netnames: {}}}});
  const placement = "IO_LOC \"in\" 13;\nIO_LOC \"out\" 14;\n";

  const errors = [];
  const onError = (event) => errors.push(event.message ?? String(event.reason));
  beforeAll(async () => {
    window.addEventListener("error", onError);
    window.addEventListener("unhandledrejection", onError);
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
    // A run before this one may have left a layout: each environment starts from none.
    const environments = sf().environments;
    for (const id of environments.ids)
      for (const name of ["view", "sections", "side", "devices"]) window.siliconForge.modules.Prefs.remove(environments.key(`siliconforge.${name}`, id));
    $("tab-breadboard").click();
    sf().devices.show(["logic"]);
  }, 40000);
  afterAll(async () => {
    window.removeEventListener("error", onError);
    window.removeEventListener("unhandledrejection", onError);
    if (sf().state.environment !== "mcu") await choose("atmega328p", "mcu");
  });

  it("says what the environments are, each once", () => {
    const environments = sf().environments;
    expect(environments.ids).toEqual(["mcu", "fpga", "riscv"]);
    expect(environments.current.id).toBe("mcu");
    expect(environments.get("mcu").program).toEqual(jasmine.objectContaining({kind: "firmware", noun: "Firmware", accept: [".hex", ".ihx", ".elf"], together: false}));
    expect(environments.get("fpga").program).toEqual(jasmine.objectContaining({kind: "design", noun: "Design", accept: [".json", ".cst"], together: true, dialogs: ["netlist", "constraints"]}));
    expect(environments.get("riscv").soon).toBe("Planned");
    expect(environments.get("none")).toBeNull();
    // The key of a preference of the layout: the first environment keeps the one of before the environments.
    expect(environments.key("siliconforge.view")).toBe("siliconforge.view");
    expect(environments.key("siliconforge.view", "fpga")).toBe("siliconforge.view@fpga");
    // An environment is registered once, with what the window needs of it, and names only the parts there are.
    expect(() => environments.register({id: "mcu", title: "Again"})).toThrowError(/already registered/);
    expect(() => environments.register({id: "bare", title: "Bare"})).toThrowError(/program\.kind/);
    expect(() => environments.register({id: "odd", title: "Odd", soon: "Later", parts: ["turbine"]})).toThrowError(/unknown part: turbine/);
    expect(environments.ids).toEqual(["mcu", "fpga", "riscv"]);
    // One that is not registered, or still to come, is shown as the first: the window stays usable.
    expect(environments.show("riscv")).toBe(false);
    expect(environments.show("unknown")).toBe(false);
    expect(environments.current.id).toBe("mcu");
  });

  it("is composed for a microcontroller", () => {
    expect(document.body.dataset.environment).toBe("mcu");
    expect($("firmware-file").accept).toBe(".hex,.ihx,.elf");
    expect($("firmware-file").multiple).toBe(false);
    expect($("firmware-file").parentElement.textContent).toContain("Load firmware…");
    expect($("step").disabled).toBe(false);
    expect($("cpu-title").textContent).toBe("CPU");
    expect($("project-menu").querySelector("summary").title).toBe("The circuit, the firmware and the chip");
    expect($("drop-veil").textContent).toContain("A firmware (.hex, .ihx, .elf), a circuit or the description of a chip (.json)");
    expect($("chip").textContent).toMatch(/^ATmega328P · 16 MHz$/);
    expect(shown(document.querySelector(".panel.serial"))).toBe(true);
    expect(shown(document.querySelector(".leds"))).toBe(true);
    // The signals of a design are a device of the FPGA.
    expect(shown(document.querySelector('.device-bar [data-device="signals"]'))).toBe(false);
  });

  it("is composed again for an FPGA, without being loaded again", async () => {
    window.sameWindow = {};
    const mark = window.sameWindow;
    await choose("gw1nsr-4c", "fpga");
    expect(window.sameWindow).toBe(mark);
    expect(sf().environments.current.id).toBe("fpga");
    expect($("firmware-file").accept).toBe(".json,.cst");
    expect($("firmware-file").multiple).toBe(true);
    expect($("firmware-file").parentElement.textContent).toContain("Load design…");
    expect($("firmware-file").parentElement.closest(".project-group").querySelector("h3").textContent).toBe("Design");
    expect($("firmware").textContent).toBe("no design");
    expect($("step").disabled).toBe(true);
    expect($("cpu-title").textContent).toBe("Design");
    expect($("bench-tab").title).toBe("The bench and the design");
    expect($("project-menu").querySelector("summary").title).toBe("The circuit, the design and the chip");
    expect($("drop-veil").textContent).toContain("A design (.json, .cst), a circuit or the description of a chip (.json)");
    expect(sf().environments.current.program.start).toBe("load a design");
    expect($("chip").textContent).toBe(sf().state.mcu);
    expect(shown(document.querySelector(".panel.serial"))).toBe(false);
    expect(shown(document.querySelector(".leds"))).toBe(false);
    expect(shown(document.querySelector('.device-bar [data-device="signals"]'))).toBe(true);
    // And back.
    await choose("atmega328p", "mcu");
    expect($("firmware-file").accept).toBe(".hex,.ihx,.elf");
    expect($("step").disabled).toBe(false);
    expect($("cpu-title").textContent).toBe("CPU");
    expect($("bench-tab").title).toBe("The bench, the serial monitor and the CPU");
    expect(shown(document.querySelector(".panel.serial"))).toBe(true);
    expect(shown(document.querySelector('.device-bar [data-device="signals"]'))).toBe(false);
  });

  it("lists the chips of the Project menu by environment, in the place of a native selector", async () => {
    const list = $("chip-list"), select = $("mcu-select");
    const rows = () => [...list.querySelectorAll("button[data-chip]")];
    const pressed = () => rows().filter((row) => row.getAttribute("aria-pressed") === "true").map((row) => row.dataset.chip);
    await until(() => list.querySelector("small"), "what each chip is");
    expect(shown(select)).toBe(false);
    $("project-menu").open = true;
    expect(shown(list)).toBe(true);
    expect([...list.querySelectorAll(".chip-kind")].map((heading) => heading.textContent)).toEqual(["Microcontroller", "FPGA"]);
    // The menu stays in the window, whatever it lists: it scrolls when it is taller.
    const menu = $("project-menu").querySelector(".project-popover"), box = menu.getBoundingClientRect();
    expect(box.bottom).toBeLessThanOrEqual(window.innerHeight);
    expect(getComputedStyle(menu).overflowY).toBe("auto");
    const last = [...menu.querySelectorAll("label.button")].at(-1);
    last.scrollIntoView({block: "nearest"});
    expect(last.getBoundingClientRect().bottom).toBeLessThanOrEqual(window.innerHeight);
    // Every chip of the model, with what it is.
    expect(rows().map((row) => row.dataset.chip)).toEqual(jasmine.arrayWithExactContents([...select.options].map((option) => option.value).filter(Boolean)));
    const uno = rows().find((row) => row.dataset.chip === "atmega328p");
    expect(uno.textContent).toContain("ATmega328P");
    expect(uno.querySelector("small").textContent).toBe("PDIP28 · 28 pins");
    expect(pressed()).toEqual(["atmega328p"]);
    // A row chooses its chip, as the selector did; the window follows. The menu closes on the choice, as on any of its
    // actions, and the focus goes back to its button: it is never left nowhere. The rows are the same ones after it.
    const fpga = rows().find((row) => row.dataset.chip === "gw1nsr-4c");
    fpga.focus();
    fpga.click();
    await sf().waitFor((state) => state.mcuId === "gw1nsr-4c", 20000);
    await until(() => pressed().join() === "gw1nsr-4c", "the row of the FPGA chosen");
    expect(select.value).toBe("gw1nsr-4c");
    expect($("project-menu").open).toBe(false);
    expect(document.activeElement).toBe($("project-menu").querySelector("summary"));
    expect(rows().find((row) => row.dataset.chip === "gw1nsr-4c")).toBe(fpga);
    await until(() => document.body.dataset.environment === "fpga", "the window of the FPGA");
    rows().find((row) => row.dataset.chip === "atmega328p").click();
    await sf().waitFor((state) => state.mcuId === "atmega328p", 20000);
    await until(() => pressed().join() === "atmega328p" && document.body.dataset.environment === "mcu", "the microcontroller again");
    $("project-menu").open = false;
  });

  it("keeps the layout of each environment", async () => {
    // The microcontroller: the Pins view, the Sources in the side column.
    $("tab-pins").click();
    sf().side.select("editor");
    expect(view()).toBe("pins");
    // Two devices side by side, which the person chose.
    const tile = document.querySelector(".device-bar [data-action=tile]");
    if (tile.getAttribute("aria-pressed") !== "true") tile.click();
    expect(JSON.parse(window.siliconForge.modules.Prefs.get("siliconforge.devices")).tileChosen).toBe(true);
    // The FPGA has no layout yet: it starts from the one of the start, not from the one just left. Then its own: the
    // pinout, the signals of its design.
    await choose("gw1nsr-4c", "fpga");
    expect(view()).toBe("breadboard");
    expect(sf().side.selected).toBe("bench");
    expect(sf().devices.visible).toEqual(["logic"]);
    expect(JSON.parse(window.siliconForge.modules.Prefs.get("siliconforge.devices@fpga")).tileChosen).toBe(false);
    $("tab-pinout").click();
    sf().devices.show(["signals"]);
    const serial = document.querySelector('.side-pane [data-fold="cpu"]');
    const folded = serial.classList.contains("collapsed");
    serial.querySelector(".section-toggle").click();
    expect(serial.classList.contains("collapsed")).toBe(!folded);
    // Each finds its own again.
    await choose("atmega328p", "mcu");
    expect(view()).toBe("pins");
    expect(sf().side.selected).toBe("editor");
    expect(sf().devices.visible).toEqual(["logic"]);
    expect(sf().devices.tile).toBe(true);
    expect(serial.classList.contains("collapsed")).toBe(folded);
    await choose("gw1nsr-4c", "fpga");
    expect(view()).toBe("pinout");
    expect(sf().side.selected).toBe("bench");
    expect(sf().devices.visible).toEqual(["signals"]);
    expect(serial.classList.contains("collapsed")).toBe(!folded);
    // What is kept is kept under the key of the environment.
    expect(window.siliconForge.modules.Prefs.get("siliconforge.view")).toBe("pins");
    expect(window.siliconForge.modules.Prefs.get("siliconforge.view@fpga")).toBe("pinout");
    await choose("atmega328p", "mcu");
    sf().side.select("bench");
    $("tab-breadboard").click();
    tile.click();
  });

  it("shows the examples of its environment first", async () => {
    const gallery = sf().exampleGallery;
    const examples = await sf().examples();
    const kinds = () => [...gallery.element.querySelectorAll(".ex-kind")].map((heading) => heading.textContent);
    const environmentOf = (id) => examples.find((example) => example.id === id).environment;
    await gallery.open();
    await until(() => gallery.shown.length === examples.length, "the gallery");
    expect(kinds()).toEqual(["Microcontroller", "FPGA"]);
    expect(environmentOf(gallery.shown[0])).toBe("mcu");
    expect(gallery.shown).toEqual([...examples.filter((example) => example.environment === "mcu"), ...examples.filter((example) => example.environment === "fpga")].map((example) => example.id));
    // A search that leaves one kind names it still: the other kind is in the application.
    const field = gallery.element.querySelector(".pal-search");
    field.value = "fpga";
    field.dispatchEvent(new Event("input"));
    expect(gallery.shown.length).toBeGreaterThan(0);
    expect(gallery.shown.every((id) => environmentOf(id) === "fpga")).toBe(true);
    expect(kinds()).toEqual([]);
    gallery.close();
    await choose("gw1nsr-4c", "fpga");
    await gallery.open();
    await until(() => gallery.shown.length === examples.length, "the gallery of the FPGA");
    expect(kinds()).toEqual(["FPGA", "Microcontroller"]);
    expect(environmentOf(gallery.shown[0])).toBe("fpga");
    if (window.webFrontCapture) await window.webFrontCapture.screenshot("examples-fpga");
    gallery.close();
  });

  it("takes the files dropped on it as its environment says", async () => {
    expect(sf().state.environment).toBe("fpga");
    // The files of a design, together.
    await sf().dropFiles([new File([inverter], "inverter.json"), new File([placement], "inverter.cst")]);
    await sf().waitFor((state) => state.design?.top === "inverter", 10000);
    expect($("firmware-error").hidden).toBe(true);
    expect($("firmware").textContent).toBe("inverter.json");
    // A netlist alone is the netlist of a design, not the description of a chip: the page says what is missing.
    await sf().dropFiles([new File([inverter], "inverter.json")]);
    await until(() => !$("firmware-error").hidden, "what a design is made of");
    expect($("firmware-error").textContent).toMatch(/two files chosen together/);
    expect($("mcu-error")?.hidden ?? true).toBe(true);
    // Dropped with its constraints, a file that is no netlist is still a design to its loader, which says what is wrong.
    $("mcu-error").hidden = true;
    await sf().dropFiles([new File(["{}"], "broken.json"), new File([placement], "broken.cst")]);
    await until(() => /netlist/.test($("firmware-error").textContent), "the netlist refused as a design");
    expect($("mcu-error").hidden).toBe(true);
    // For a microcontroller, the same file is not a design: it is read as the description of a chip, and refused as one.
    await choose("atmega328p", "mcu");
    await sf().dropFiles([new File([inverter], "inverter.json")]);
    await until(() => $("mcu-error") && !$("mcu-error").hidden, "the netlist refused as a chip");
    expect(sf().state.mcuId).toBe("atmega328p");
    // A circuit is a circuit in every environment.
    const circuit = JSON.stringify({formatVersion: 1, name: "Dropped", board: {type: "breadboard", columns: 30}, chip: {mcu: "atmega328p", column: 6}, components: [], wires: []});
    await sf().dropFiles([new File([circuit], "dropped.json")]);
    await until(async () => (await sf().circuit())?.name === "Dropped", "the circuit dropped");
  });

  it("raised no error in the page", () => {
    expect(errors).toEqual([]);
  });
});
