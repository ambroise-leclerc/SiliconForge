// The diagnostics of the circuit in the real window (#128, ADR 0013): a badge on the part in trouble, the correction in
// its bubble (previewed, then one edit, undone as one), the counter, F8, the short-circuit alert, no badge during a drag.
// The application starts on arduino-demo with blink.hex, which the spec spoils: the resistor of D13 becomes a wire.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 60000;  // The issues need 150 ms of simulated time to hold, and the board is drawn after each edit

describe("Circuit editor, diagnostics", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().circuitEditor;
  const diagnostics = () => editor().diagnostics;
  const board = () => document.querySelector("#breadboard svg.breadboard");
  const world = () => board().querySelector(".bb-world");
  const layer = (id) => document.querySelector(`#breadboard [data-id="${CSS.escape(id)}"]`);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${typeof what === "function" ? what() : what}`);
      await new Promise((resolve) => setTimeout(resolve, 25));
    }
  };
  const badge = (rule) => document.querySelector(`#breadboard .ce-diag[data-rule="${rule}"]`);
  const key = (name, options = {}) => document.body.dispatchEvent(new KeyboardEvent("keydown", {key: name, bubbles: true, cancelable: true, ...options}));
  const pointer = (target, type, at) => target.dispatchEvent(new PointerEvent(type, {bubbles: true, cancelable: true, button: 0, pointerId: 21, ...at}));
  const centre = (element) => {
    const box = element.getBoundingClientRect();
    return {clientX: box.x + box.width / 2, clientY: box.y + box.height / 2};
  };
  const parts = async () => (await sf().circuit()).components;

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => document.querySelector("#breadboard .bb-led") !== null, "the board", 20000);
  }, 40000);

  it("has nothing to say about the demonstration circuit that blinks", async () => {
    await sf().run();
    await new Promise((resolve) => setTimeout(resolve, 600));
    expect(sf().state.diagnostics.filter((item) => item.severity !== "info")).toEqual([]);
  });

  it("shows a badge on a LED wired straight between D13 and the ground, with the message in its name", async () => {
    await editor().edit({op: "batch", operations: [{op: "remove", ids: ["r-d13"]}, {op: "addWire", from: "j15", to: "j22"}]});
    await editor().settled();
    await until(() => badge("led-without-resistor"), "the badge of the LED", 15000);
    const found = badge("led-without-resistor");
    expect(found.getAttribute("aria-label")).toContain("led-d13");
    expect(found.getAttribute("aria-label")).toContain("without a series resistor");
    expect(found.getBoundingClientRect().width).toBeCloseTo(14, 0);
    expect(layer("led-d13").classList.contains("ce-diag-halo-warning")).toBe(true);
    expect(diagnostics().counter.textContent).toContain("issue");
  });

  it("offers the correction in a bubble: hovered it is a ghost, clicked it adds the resistor in one edit, undone it comes back", async () => {
    const found = badge("led-without-resistor");
    found.dispatchEvent(new PointerEvent("pointerenter", {bubbles: false}));
    await until(() => diagnostics().bubble, "the bubble");
    let fix = diagnostics().bubble.querySelector(".ce-diag-fix");
    expect(fix.textContent).toBe("Add a 220 Ω resistor");
    fix.dispatchEvent(new PointerEvent("pointerenter", {bubbles: false}));
    // A new drawing of the board closes the bubble and its ghost: hover again, as a pointer that stayed there would.
    await until(() => {
      if (diagnostics().previewing && document.querySelector("#breadboard .ce-diag-preview [data-type='resistor']")) return true;
      if (!diagnostics().bubble) badge("led-without-resistor")?.dispatchEvent(new PointerEvent("pointerenter", {bubbles: false}));
      else if (!diagnostics().previewing) {
        fix = diagnostics().bubble.querySelector(".ce-diag-fix");
        fix.dispatchEvent(new PointerEvent("pointerenter", {bubbles: false}));
      }
      return false;
    }, "the ghost of the resistor");
    fix.dispatchEvent(new PointerEvent("pointerleave", {bubbles: false}));
    expect(diagnostics().previewing).toBe(false);
    const before = (await parts()).filter((part) => part.type === "resistor").length;
    const revision = sf().state.circuitRevision;
    fix.click();
    await until(async () => (await parts()).filter((part) => part.type === "resistor").length === before + 1, "the resistor added");
    await until(() => badge("led-without-resistor") === null, "the badge gone", 15000);
    // The LED still lights while the pin blinks.
    await sf().waitFor((state) => (state.components?.["led-d13"]?.brightness ?? 0) > 0.5, 8000);
    // One undo takes the whole correction back: the resistor goes, the badge comes back.
    await editor().undo();
    await editor().settled();
    expect(sf().state.circuitRevision).toBeGreaterThan(revision);
    expect((await parts()).filter((part) => part.type === "resistor").length).toBe(before);
    await until(() => badge("led-without-resistor"), "the badge back", 15000);
  });

  it("goes from one issue to the next with F8, and lists them from the counter", async () => {
    await editor().edit({op: "addWire", from: "T+20", to: "T-20", color: "red"});
    await editor().settled();
    await until(() => badge("short-circuit"), "the badge of the short", 15000);
    expect(diagnostics().diagnostics.map((item) => item.rule)).toEqual(jasmine.arrayContaining(["short-circuit", "led-without-resistor"]));
    const first = diagnostics().diagnostics.length;
    key("F8");
    await until(() => diagnostics().bubble, "the bubble of the first");
    const one = diagnostics().bubble.textContent;
    key("F8");
    await until(() => diagnostics().bubble && diagnostics().bubble.textContent !== one, "the bubble of the next");
    key("F8", {shiftKey: true});
    await until(() => diagnostics().bubble && diagnostics().bubble.textContent === one, "the previous again");
    diagnostics().counter.click();
    const rows = document.querySelectorAll("#breadboard .ce-diag-list .ce-diag-row");
    expect(rows.length).toBe(first);
    rows[0].click();
    await until(() => diagnostics().bubble, "the bubble of the chosen row");
  });

  it("announces a short circuit by role=alert and names the wire in fault", async () => {
    const banner = document.getElementById("shorts");
    expect(banner.getAttribute("role")).toBe("alert");
    await until(() => !banner.hidden, "the banner");
    const short = diagnostics().diagnostics.find((item) => item.rule === "short-circuit");
    expect(short.components.length).toBe(1);
    expect(banner.textContent).toContain(short.components[0]);
    expect(layer(short.components[0])).not.toBeNull();  // The wire in fault is on the board (its halo is a class the page puts on it)
    await editor().undo();
    await editor().settled();
    await until(() => badge("short-circuit") === null, "the short gone", 15000);
  });

  it("hides the badges while a part is dragged and brings them back 300 ms after", async () => {
    const holder = document.querySelector("#breadboard .ce-diags");
    expect(holder.classList.contains("ce-diags-hidden")).toBe(false);
    // The list and F8 left the view zoomed on an issue: back to the whole board, or the part pressed may be out of sight
    // and the drag would scroll the view by itself, dropping the part elsewhere.
    editor().camera.set({x: 0, y: 0, scale: 1});
    await new Promise((resolve) => setTimeout(resolve, 400));
    const start = centre(layer("led-d13"));
    const grip = layer("led-d13").firstElementChild ?? layer("led-d13");  // The press is on the part, not on the board
    pointer(grip, "pointerdown", start);
    pointer(board(), "pointermove", {clientX: start.clientX + 40, clientY: start.clientY + 30});
    await until(() => holder.classList.contains("ce-diags-hidden"), "the badges hidden");
    pointer(board(), "pointermove", start);
    pointer(board(), "pointerup", start);
    await new Promise((resolve) => setTimeout(resolve, 150));
    expect(holder.classList.contains("ce-diags-hidden")).toBe(true);
    await until(() => !holder.classList.contains("ce-diags-hidden"), "the badges back", 3000);
    expect((await parts()).find((part) => part.id === "led-d13").at).toEqual({anode: "f22", cathode: "f23"});  // Dropped where it was
  });

  it("ignores a rule for a component, which the circuit keeps and an undo takes back", async () => {
    await until(() => badge("led-without-resistor"), "the badge of the LED", 20000);
    badge("led-without-resistor").dispatchEvent(new PointerEvent("pointerenter", {bubbles: false}));
    await until(() => diagnostics().bubble?.querySelector(".ce-diag-ignore"), "the bubble");
    diagnostics().bubble.querySelector(".ce-diag-ignore").click();
    await until(() => badge("led-without-resistor") === null, "the badge gone", 15000);
    expect((await parts()).find((part) => part.id === "led-d13").view.ignored).toEqual(["led-without-resistor"]);
    await editor().undo();
    await editor().settled();
    await until(() => badge("led-without-resistor"), "the badge back", 15000);
  });
});
