// What the agent builds shows on the board like what the person builds (#134, ADR 0013): the line of its journal says it
// in words with an Undo, the parts come in with a halo that fades, hovering the line lights them, Ctrl+Z takes the edit
// back, and the view keeps still while the person handles it. The calls of the tools themselves are tested by the bridge
// tests (tests/integration/WebBridgeTests.cpp); here the application pushes what each call reports, as it does.
jasmine.getEnv().configure({random: false});

describe("Circuit editor, edits of the agent", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const layer = (id) => document.querySelector(`#breadboard [data-id="${CSS.escape(id)}"]`);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${typeof what === "function" ? what() : what}`);
      await new Promise((resolve) => setTimeout(resolve, 25));
    }
  };
  const lines = () => [...document.querySelectorAll('#agent [data-list="activity"] li')];
  let created = [];

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board", 20000);
  }, 40000);

  it("shows an edit of the agent in words, with an Undo, a halo that fades and the parts lit under the pointer", async () => {
    // What circuit_edit does in the C++, done by the editor; the application then reports the call to every page.
    const made = await editor().edit({op: "batch", operations: [
      {op: "add", type: "resistor", at: {a: "h4", b: "h8"}, properties: {resistance: 330}},
      {op: "addWire", from: "j8", to: "T-8", color: "red"}]});
    created = made.created;
    sf().onAgent(JSON.stringify({tool: "circuit_edit", arguments: {operations: []}, ok: true, summary: "{}", created, note: "Added resistor-1 and 1 wire", edit: made.revision}));
    await until(() => lines().length > 0 && lines()[0].dataset.tool === "circuit_edit", "the line of the journal");
    const line = lines()[0];
    expect(line.querySelector(".agent-result").textContent).toBe("Added resistor-1 and 1 wire");
    expect(line.querySelector(".agent-undo")).not.toBeNull();
    await editor().settled();
    await until(() => created.every((id) => layer(id)?.classList.contains("ce-agent-new") || layer(id)?.classList.contains("ce-agent-pending") === false), "the parts shown");
    // The halo goes away by itself (1.2 s).
    await until(() => created.every((id) => !layer(id)?.classList.contains("ce-agent-new")), "the halo faded", 5000);
    // Hovering the line lights what it made.
    line.dispatchEvent(new PointerEvent("pointerenter", {bubbles: false}));
    expect(created.every((id) => layer(id)?.classList.contains("ce-agent-lit"))).toBe(true);
    line.dispatchEvent(new PointerEvent("pointerleave", {bubbles: false}));
    expect(created.some((id) => layer(id)?.classList.contains("ce-agent-lit"))).toBe(false);
  });

  it("takes the edit back with Undo on the line, and with Ctrl+Z, from the same history", async () => {
    const parts = async () => (await sf().circuit()).components.map((part) => part.id);
    expect(await parts()).toContain("resistor-1");
    lines()[0].querySelector(".agent-undo").click();
    await until(async () => !(await parts()).includes("resistor-1"), "the resistor undone");
    await editor().redo();
    await editor().settled();
    expect(await parts()).toContain("resistor-1");
    document.body.dispatchEvent(new KeyboardEvent("keydown", {key: "z", ctrlKey: true, bubbles: true, cancelable: true}));
    await until(async () => !(await parts()).includes("resistor-1"), "the resistor undone by Ctrl+Z");
  });

  it("disables the Undo of a line once another edit came after it: the history is shared", async () => {
    const first = await editor().edit({op: "add", type: "resistor", at: {a: "h12", b: "h16"}});
    sf().onAgent(JSON.stringify({tool: "circuit_edit", arguments: {}, ok: true, summary: "{}", created: first.created, note: "Added a resistor", edit: first.revision}));
    await until(() => lines()[0]?.dataset.tool === "circuit_edit" && lines()[0].querySelector(".agent-undo"), "the line");
    await until(() => lines()[0].querySelector(".agent-undo").disabled === false, "its Undo enabled");
    await editor().edit({op: "setName", name: "Edited by hand"});
    await until(() => lines()[0].querySelector(".agent-undo").disabled === true, "its Undo disabled by the edit that came after");
    await editor().undo();
    await editor().undo();
  });

  it("leaves the view alone while the person handles it", async () => {
    editor().camera.set({x: -200, y: -40, scale: 3});
    const before = editor().camera.state;
    const made = await editor().edit({op: "add", type: "resistor", at: {a: "h20", b: "h24"}});
    // A pan in progress: the camera says it is touched.
    const down = new PointerEvent("pointerdown", {bubbles: true, cancelable: true, button: 1, pointerId: 31, clientX: 300, clientY: 200});
    board().dispatchEvent(down);
    sf().onAgent(JSON.stringify({tool: "circuit_edit", arguments: {}, ok: true, summary: "{}", created: made.created, note: "Added a resistor"}));
    await new Promise((resolve) => setTimeout(resolve, 600));
    board().dispatchEvent(new PointerEvent("pointerup", {bubbles: true, cancelable: true, button: 1, pointerId: 31, clientX: 300, clientY: 200}));
    expect(editor().camera.state.scale).toBe(before.scale);
    await editor().undo();
    editor().camera.set({x: 0, y: 0, scale: 1});
  });
});
