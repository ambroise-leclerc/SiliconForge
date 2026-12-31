// Starting from nothing, saving and never losing (#126): New and the starters of a bare board, Ctrl+S in the project of
// the test (a directory remade before each run by CircuitFilesProject.cmake, which holds a copy of arduino-demo.json),
// the choice when the agent changed the file, the drafts, and the starters a chip without D13 is offered.
jasmine.getEnv().configure({random: false});

describe("Circuit editor, new circuit and files", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const files = () => editor().files;
  const $ = (id) => document.getElementById(id);
  const call = (name, ...args) => webFront.cppFunction(name)(...args);
  const {until} = specSupport;
  const ctrlS = () => document.body.dispatchEvent(new KeyboardEvent("keydown", {bubbles: true, cancelable: true, key: "s", code: "KeyS", ctrlKey: true}));
  const read = async (path) => JSON.parse(await call("sf.files.read", path));
  const parts = (circuit) => ({name: circuit.name, components: circuit.components.map(({pin, ...part}) => part), wires: circuit.wires});
  const clickCardButton = (text) => [...files().card.querySelectorAll("button")].find((button) => button.textContent === text).click();
  /** Saves the circuit as a new file from the card that asks its name. */
  const saveAsNew = async (name) => {
    ctrlS();
    await until(() => files().card?.querySelector("input[name=file]"), "the card that names the file");
    const input = files().card.querySelector("input[name=file]");
    if (name) input.value = name;
    files().card.requestSubmit();
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P" && state.circuitOrigin === "builtin", 20000);
    await until(() => document.querySelector("#breadboard svg.breadboard") !== null, "the board", 20000);
    await editor().settled();
  }, 40000);

  it("makes a bare board with New, which shows the three starters", async () => {
    $("circuit-new").click();
    await until(() => files().card?.querySelector("input[name=name]"), "the New card");
    const card = files().card;
    expect(card.getAttribute("role")).toBe("dialog");
    expect(card.querySelector("input[name=name]").value).toBe("Untitled circuit");
    expect(card.querySelector("select[name=mcu]").value).toBe("atmega328p");
    expect([...card.querySelectorAll("input[name=board-length]")].map((radio) => radio.value)).toEqual(["30", "60", "custom"]);
    card.requestSubmit();
    await until(async () => (await sf().circuit())?.name === "Untitled circuit", "the new circuit");
    expect(files().card).toBeNull();
    const circuit = await sf().circuit();
    expect(circuit.components).toEqual([]);
    expect(circuit.wires).toEqual([]);
    expect(circuit.board.columns).toBe(30);
    await until(() => files().starters.length === 3, "the starters");
    expect(files().starters).toEqual(["blink", "button-led", "analog-knob"]);
    expect(files().startersElement.textContent).toContain("or press A to browse the catalog, 1–5 for common parts");
    expect($("circuit-title").textContent).toBe("Untitled circuit");
    expect($("circuit-dirty").hidden).toBe(true);
    expect(sf().state.canUndo).toBe(false);
  }, 20000);

  it("names the window after the circuit, with a mark while it has unsaved changes", async () => {
    const expected = () => `${document.title.startsWith("• ") ? "• " : ""}${document.getElementById("circuit-title").textContent} — SiliconForge`;
    await until(() => document.title === expected() && document.title.endsWith(" — SiliconForge"), () => `the title of the page (${document.title})`);
    await until(() => sf().menu, "the menu of the window");
    if (!(await sf().menu.installed)) return;  // A browser: the tab has the title of the page
    await until(async () => (await sf().menu.title()) === expected(), "the title of the native window");
    // A new circuit renames the window.
    $("circuit-new").click();
    await until(() => files().card?.querySelector("input[name=name]"), "the New card");
    files().card.requestSubmit();
    await until(async () => (await sf().circuit())?.name === "Untitled circuit", "the new circuit");
    await until(async () => document.title.includes("Untitled circuit") && (await sf().menu.title()) === document.title, "the window renamed");
    // An edit marks it, its undo takes the mark away.
    const {created} = await editor().edit({op: "add", type: "resistor", at: {a: "a25", b: "a29"}});
    await until(async () => document.title.startsWith("• ") && (await sf().menu.title()) === document.title, "the mark in the title of the window");
    expect(created.length).toBe(1);
    await editor().undo();
    await until(async () => !document.title.startsWith("• ") && (await sf().menu.title()) === document.title, "the mark gone");
  });

  it("builds Blink before the eyes, and the LED blinks with no other action; one undo takes it all back", async () => {
    // The examples are a link away, in the line under the starters.
    const examples = await sf().examples();
    const more = document.querySelector(".ce-starter-more"), strip = files().startersElement;
    expect(more.getBoundingClientRect().bottom).toBeLessThanOrEqual(strip.getBoundingClientRect().bottom + 1);
    const shownCircuit = (await sf().circuit())?.id ?? null;
    more.click();
    // The gallery: a dialog over the window, one card an example, with the parts of its circuit drawn, its name and
    // what it shows. It takes nothing from the board, and scrolls inside the window.
    const gallery = sf().exampleGallery;
    await until(() => gallery.isOpen && gallery.shown.length === examples.length, "the gallery of the examples");
    // The examples of the environment of the window come first (#313): those of the microcontroller, then the others.
    const ordered = [...examples.filter((example) => example.environment === "mcu"), ...examples.filter((example) => example.environment !== "mcu")];
    expect(gallery.shown).toEqual(ordered.map((example) => example.id));
    const panel = gallery.element.getBoundingClientRect();
    expect(panel.top).toBeGreaterThanOrEqual(0);
    expect(panel.bottom).toBeLessThanOrEqual(window.innerHeight);
    expect(panel.right).toBeLessThanOrEqual(window.innerWidth);
    const first = gallery.element.querySelector(".ex-card");
    expect(first.querySelector(".ex-title").textContent).toBe(ordered[0].title);
    expect(first.querySelector(".ex-text").textContent).toBe(examples[0].description);
    // The circuit of the first card, drawn on its breadboard as the Breadboard view draws it; a card out of sight waits.
    await until(() => first.querySelector(".ex-art").dataset.drawn === "board", "the circuit of the first card drawn");
    const drawn = first.querySelector(".ex-art").shadowRoot.querySelector("svg.breadboard");
    expect(drawn.querySelectorAll(".bb-part").length).toBeGreaterThan(2);
    expect(drawn.getBoundingClientRect().height).toBeLessThanOrEqual(first.querySelector(".ex-art").getBoundingClientRect().height + 1);
    const cards = [...gallery.element.querySelectorAll(".ex-card")], body = gallery.element.querySelector(".ex-body").getBoundingClientRect();
    const hidden = cards.filter((card) => card.getBoundingClientRect().top > body.bottom + 200);
    if (hidden.length) expect(hidden.at(-1).querySelector(".ex-art").dataset.drawn).toBeUndefined();
    // Looking at an example changes nothing of the circuit on the board.
    expect((await sf().circuit())?.id ?? null).toBe(shownCircuit);
    // The search narrows the cards; the arrows go from the field to the cards; Escape empties the search, then closes.
    const field = gallery.element.querySelector(".pal-search");
    expect(document.activeElement).toBe(field);
    const word = ordered.at(-1).title.split(/\s+/)[0].toLowerCase();
    field.value = word;
    field.dispatchEvent(new Event("input"));
    expect(gallery.shown.length).toBeLessThanOrEqual(examples.length);
    expect(gallery.shown).toContain(ordered.at(-1).id);
    field.value = "no such example";
    field.dispatchEvent(new Event("input"));
    expect(gallery.shown).toEqual([]);
    const press = (key) => document.activeElement.dispatchEvent(new KeyboardEvent("keydown", {key, bubbles: true, cancelable: true}));
    press("Escape");
    expect(gallery.isOpen).toBe(true);
    expect(gallery.shown.length).toBe(examples.length);
    press("ArrowDown");
    expect(document.activeElement).toBe(gallery.element.querySelector(".ex-card"));
    // A key on a card is not a shortcut of the application: R does not reset the microcontroller.
    const cycles = sf().state.cycles;
    press("r");
    await new Promise((resolve) => setTimeout(resolve, 150));
    expect(sf().state.cycles).toBeGreaterThanOrEqual(cycles);
    press("Tab");
    expect(gallery.element.contains(document.activeElement)).toBe(true);
    press("Escape");
    expect(gallery.isOpen).toBe(false);
    expect(document.activeElement).toBe(more);
    // The Project menu opens it too, in place of a list.
    document.getElementById("example-open").click();
    await until(() => gallery.isOpen, "the gallery from the Project menu");
    gallery.close();
    // A card is opaque: the holes and the chip under it do not show through its text.
    const surface = getComputedStyle(document.querySelector(".ce-starter[data-starter]")).backgroundColor.match(/[\d.]+/g).map(Number);
    expect(surface.length === 3 || surface[3] === 1).withContext(`background ${surface}`).toBe(true);
    const clicked = performance.now();  // From the choice of the circuit: what comes before is the checks of the gallery
    document.querySelector('.ce-starter[data-starter="blink"]').click();
    await until(async () => (await sf().circuit())?.components.length === 2, "the Blink circuit");
    await until(() => (sf().component("led-d13")?.brightness ?? 0) > 0.5, "the LED on", 3000);
    await until(() => (sf().component("led-d13")?.brightness ?? 1) < 0.1, "the LED off", 3000);
    expect(performance.now() - clicked).toBeLessThan(3000);
    expect(sf().state.firmware).toBe("blink.hex");
    await until(() => files().starters.length === 0, "the starters gone with the first parts");
    expect($("circuit-dirty").hidden).toBe(false);
    expect($("circuit-dirty").getAttribute("aria-label")).toBe("Unsaved changes");
    await editor().undo();
    const circuit = await sf().circuit();
    expect(circuit.components).toEqual([]);
    expect(circuit.wires).toEqual([]);
    await until(() => files().starters.length === 3, "the starters again");
    await editor().redo();
    await editor().settled();
  }, 20000);

  it("saves with Ctrl+S in circuits/<name>.json, reads the file back as the same circuit, and saves it again byte for byte", async () => {
    // The name opens the list of the circuits; a double click, F2 or the first entry of the list renames.
    expect($("circuit-select").hidden).toBe(true);
    $("circuit-title").dispatchEvent(new KeyboardEvent("keydown", {bubbles: true, cancelable: true, key: "F2"}));
    expect($("circuit-title-input").hidden).toBe(false);
    $("circuit-title-input").value = "Night light";
    $("circuit-title-input").dispatchEvent(new KeyboardEvent("keydown", {bubbles: true, key: "Enter"}));
    await until(async () => (await sf().circuit())?.name === "Night light", "the circuit renamed");
    const before = parts(await sf().circuit());
    await saveAsNew();
    await until(() => sf().state.circuitFile === "circuits/night-light.json" && !sf().state.circuitModified, "the circuit saved");
    expect($("circuit-dirty").hidden).toBe(true);
    const saved = await read("circuits/night-light.json");
    expect(saved.content).toBe(await call("sf.circuit.text"));
    expect(saved.content).toContain('\n    {"id": "r-d13", "type": "resistor", ');
    await sf().loadCircuit("night-light.json", saved.content);
    await until(async () => (await sf().circuit())?.id === "night-light.json", "the file loaded");
    // Told by a frame too: the one before names the file already, and would pass for the file opened below.
    await until(() => sf().state.circuitOrigin === "loaded" && sf().state.circuitFile === null, "the frame of the file loaded");
    expect(parts(await sf().circuit())).toEqual(before);
    await files().refreshList();  // The list of the circuits names the file of the project
    expect(files().list.project).toContain(jasmine.objectContaining({path: "circuits/night-light.json", name: "Night light"}));
    $("circuit-switch").open = true;
    const entry = () => [...$("circuit-list").querySelectorAll("button")].find((button) => button.dataset.value === "file:circuits/night-light.json");
    await until(() => entry(), "the saved circuit in the list under the name");
    expect($("circuit-list").querySelector("h3").textContent).toBe("Project");
    // The palette finds the circuits of the project among its commands.
    expect(editor().palette.commands("> night light")).toContain(jasmine.objectContaining({command: "circuit:file:circuits/night-light.json"}));
    // The list read again under the focus leaves it where it was.
    $("circuit-list").querySelector("[data-rename]").focus();
    await files().refreshList();
    expect(document.activeElement).toBe($("circuit-list").querySelector("[data-rename]"));
    expect($("circuit-list").querySelectorAll('[aria-checked="true"]').length).toBe(1);
    entry().click();
    expect($("circuit-switch").open).toBe(false);
    await until(() => sf().state.circuitFile === "circuits/night-light.json", "the file opened");
    // The file holds these bytes already, so its version says nothing of when this save ends: the save itself is
    // awaited, and the next test starts with none in flight (one that ended later closed the card of its conflict).
    const again = await files().save();
    expect(again.version).toBe(saved.version);
    expect(files().card).toBeNull();
    expect((await read("circuits/night-light.json")).content).toBe(saved.content);
  }, 20000);

  it("offers Keep mine or Use disk when the file changed on the disk since it was read", async () => {
    const path = "circuits/night-light.json";
    const agentWrites = async (name) => {
      const now = await read(path);
      await call("sf.files.write", path, now.content.replace(/"name": "[^"]*"/, `"name": "${name}"`), now.version);
    };
    await editor().edit({op: "setProperty", id: "r-d13", name: "resistance", value: 330});
    await agentWrites("Night light, by the agent");
    ctrlS();
    await until(() => files().conflict !== null, "the choice");
    expect(files().conflict.path).toBe(path);
    expect([...files().card.querySelectorAll("button")].map((button) => button.textContent)).toEqual(["Keep mine", "Use disk"]);
    clickCardButton("Use disk");
    await until(async () => (await sf().circuit())?.name === "Night light, by the agent", "the version of the disk");
    await until(() => files().toast !== null, "the offer to restore mine");
    expect(files().toast.textContent).toContain("Restore “Night light”");

    await editor().edit({op: "setProperty", id: "r-d13", name: "resistance", value: 470});
    await agentWrites("Night light, again");
    ctrlS();
    await until(() => files().conflict !== null, "the choice again");
    clickCardButton("Keep mine");
    await until(() => files().conflict === null && !sf().state.circuitModified, "mine written");
    expect((await read(path)).content).toBe(await call("sf.circuit.text"));
    expect((await read(path)).content).toContain('"resistance": 470');
  }, 20000);

  it("keeps unsaved changes as a draft when a new circuit is made, and restores them exactly", async () => {
    await editor().edit({op: "setProperty", id: "led-d13", name: "color", value: "green"});
    const mine = parts(await sf().circuit());
    await files().create({columns: 60});
    await until(() => files().toast !== null && files().toast.textContent.includes(`Restore “${mine.name}”`), "the offer to restore");
    expect((await sf().circuit()).board.columns).toBe(60);
    await files().refreshList();
    expect(files().list.drafts[0].name).toBe(mine.name);
    expect([...$("circuit-select").querySelectorAll("optgroup")].map((group) => group.label)).toContain("Drafts");
    files().toast.querySelector("button").click();
    await until(async () => (await sf().circuit())?.board.columns === 30, "the draft restored");
    expect(parts(await sf().circuit())).toEqual(mine);
    await sf().waitFor((state) => state.circuitOrigin === "draft" && state.circuitModified, 5000);
  }, 20000);

  it("saves an embedded circuit it edited as a copy, and leaves the file of circuits/ alone", async () => {
    const original = await read("circuits/arduino-demo.json");
    $("circuit-select").value = "arduino-demo";
    $("circuit-select").dispatchEvent(new Event("change"));
    await until(() => sf().state.circuitOrigin === "builtin", "the demonstration circuit");
    await editor().edit({op: "setProperty", id: "r-d13", name: "resistance", value: 330});
    await until(async () => (await sf().circuit())?.name === "Arduino demo (edited)", "the copy");
    await saveAsNew();
    await until(() => sf().state.circuitFile === "circuits/arduino-demo-edited.json", "the copy saved");
    expect((await read("circuits/arduino-demo.json")).content).toBe(original.content);
    expect((await read("circuits/arduino-demo-edited.json")).content).toContain('"resistance": 330');
  }, 20000);

  it("exports the JSON of the circuit", async () => {
    const exported = await files().download();
    expect(exported.name).toBe("arduino-demo-edited.json");
    expect(exported.text).toBe(await call("sf.circuit.text"));
  }, 20000);

  it("offers on the ATtiny424 only the starters whose pins it has", async () => {
    await files().create({mcu: "attiny424", columns: 30});
    await sf().waitFor((state) => state.mcu === "ATtiny424", 10000);
    await until(() => !files().startersElement.hidden && files().startersElement.isConnected, "the empty state");
    await new Promise((resolve) => setTimeout(resolve, 300));
    expect(files().starters).toEqual([]);
    // Without a starter the line stands alone: it starts its own sentence, on a surface of its own over the board.
    expect(files().startersElement.textContent).toBe("Press A to browse the catalog, 1–5 for common parts, or open an example…");
    const line = files().startersElement.querySelector(".ce-starter-help");
    expect(getComputedStyle(line).backgroundColor).not.toBe("rgba(0, 0, 0, 0)");
  }, 20000);
});
