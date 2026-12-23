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
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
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

  it("builds Blink before the eyes, and the LED blinks with no other action; one undo takes it all back", async () => {
    const clicked = performance.now();
    // The examples are cards too, under the starters: every example of the list, with the parts of its circuit drawn.
    await until(() => document.querySelectorAll(".ce-starter[data-example]").length > 0, "the cards of the examples");
    const examples = await sf().examples();
    const exampleCards = [...document.querySelectorAll(".ce-starter[data-example]")];
    expect(exampleCards.map((card) => card.dataset.example)).toEqual(examples.slice(0, 3).map((example) => example.id));
    expect(exampleCards[0].querySelector(".ce-starter-title").textContent).toBe(examples[0].title);
    await until(() => exampleCards[0].querySelector(".ce-starter-art").shadowRoot?.querySelector("svg"), "the parts of the first example drawn");
    // They fit over the board without scrolling; the rest of the list is in the palette of the commands.
    const stripBox = files().startersElement.getBoundingClientRect(), more = document.querySelector(".ce-starter-more");
    expect(more.getBoundingClientRect().bottom).toBeLessThanOrEqual(stripBox.bottom + 1);
    expect(more.textContent).toBe(`All ${examples.length} examples…`);
    more.click();
    const palette = editor().palette;
    await until(() => palette.isOpen && palette.element.dataset.mode === "commands", "the palette on the examples");
    expect(palette.rows).toEqual(examples.map((example) => `file.example.${example.id}`));
    palette.close();
    // A card is opaque: the holes and the chip under it do not show through its text.
    const surface = getComputedStyle(exampleCards[0]).backgroundColor.match(/[\d.]+/g).map(Number);
    expect(surface.length === 3 || surface[3] === 1).withContext(`background ${surface}`).toBe(true);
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
    $("circuit-title").click();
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
    expect(parts(await sf().circuit())).toEqual(before);
    await files().refreshList();  // The list of the circuits names the file of the project
    expect(files().list.project).toContain(jasmine.objectContaining({path: "circuits/night-light.json", name: "Night light"}));
    $("circuit-select").value = "file:circuits/night-light.json";
    $("circuit-select").dispatchEvent(new Event("change"));
    await until(() => sf().state.circuitFile === "circuits/night-light.json", "the file opened");
    ctrlS();
    await until(async () => (await read("circuits/night-light.json")).version === saved.version && !files().card, "the save again");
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
    expect(files().startersElement.textContent).toContain("press A to browse the catalog");
  }, 20000);
});
