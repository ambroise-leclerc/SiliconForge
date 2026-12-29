// The pinout follows the package (#314, ADR 0015): pins on two sides for a DIP, on four for a flat pack (QFN, QFP),
// numbered round the package from the corner that has the dot. And, for an FPGA, the panel of the processor says what
// its design is made of (#300).
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 30000;

describe("Pinout by package", () => {
  const sf = () => window.siliconForge;
  const $ = (id) => document.getElementById(id);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const pinout = () => document.querySelector("#pinout svg.pinout");
  /** The pinout of a chip, drawn. */
  const show = async (id, name) => {
    await sf().selectMcu(id);
    await sf().waitFor((state) => state.mcu === name, 20000);
    $("tab-pinout").click();
    await until(() => pinout()?.getAttribute("aria-label") === `${name} pinout`, `the pinout of ${name}`);
  };
  /** Where the number of a pin is drawn, and the middle of the package. */
  const numberBox = (n) => [...pinout().querySelectorAll(".po-number")].find((text) => text.textContent === String(n)).getBoundingClientRect();
  const middle = (box) => ({x: (box.left + box.right) / 2, y: (box.top + box.bottom) / 2});
  const body = () => pinout().querySelector(".po-chip").getBoundingClientRect();
  const overlap = (a, b) => a.left < b.right - 0.5 && b.left < a.right - 0.5 && a.top < b.bottom - 0.5 && b.top < a.bottom - 0.5;

  const errors = [];
  const onError = (event) => errors.push(event.message ?? String(event.reason));
  beforeAll(async () => {
    window.addEventListener("error", onError);
    window.addEventListener("unhandledrejection", onError);
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
  }, 40000);
  afterAll(() => {
    window.removeEventListener("error", onError);
    window.removeEventListener("unhandledrejection", onError);
  });

  it("draws a DIP with its pins on two sides", async () => {
    await show("atmega328p", "ATmega328P");
    expect(pinout().classList.contains("po-flat")).toBe(false);
    expect(pinout().querySelectorAll(".po-number").length).toBe(28);
    const chip = body();
    // 1 to 14 down the left side, 15 to 28 up the right side.
    expect(middle(numberBox(1)).x).toBeLessThan(middle(chip).x);
    expect(middle(numberBox(14)).x).toBeLessThan(middle(chip).x);
    expect(middle(numberBox(15)).x).toBeGreaterThan(middle(chip).x);
    expect(middle(numberBox(1)).y).toBeLessThan(middle(numberBox(14)).y);
    expect(Math.abs(middle(numberBox(1)).y - middle(numberBox(28)).y)).toBeLessThan(1);
    expect(pinout().querySelector(".po-notch")).not.toBeNull();
  });

  it("draws a QFN with its pins on four sides, numbered round the package", async () => {
    await show("gw1nsr-4c", "GW1NSR-4C");
    expect(pinout().classList.contains("po-flat")).toBe(true);
    expect(pinout().querySelectorAll(".po-number").length).toBe(48);
    expect(pinout().querySelector(".po-chip-package").textContent).toBe("QFN48P");
    const chip = body(), centre = middle(chip);
    // A square package.
    expect(Math.abs(chip.width - chip.height)).toBeLessThan(1);
    // Twelve pins a side: the left side going down, the bottom going right, the right side going up, the top going left.
    const at = (n) => middle(numberBox(n));
    expect(at(1).x).toBeLessThan(centre.x);
    expect(at(12).y).toBeGreaterThan(at(1).y);
    expect(Math.abs(at(1).x - at(12).x)).withContext("the left side is in line").toBeLessThan(1);
    expect(at(13).y).toBeGreaterThan(centre.y);
    expect(at(24).x).toBeGreaterThan(at(13).x);
    expect(Math.abs(at(13).y - at(24).y)).withContext("the bottom is in line").toBeLessThan(2);  // Turned text: its box follows its digits
    expect(at(25).x).toBeGreaterThan(centre.x);
    expect(at(36).y).toBeLessThan(at(25).y);
    expect(Math.abs(at(25).x - at(36).x)).withContext("the right side is in line").toBeLessThan(1);
    expect(at(37).y).toBeLessThan(centre.y);
    expect(at(48).x).toBeLessThan(at(37).x);
    expect(Math.abs(at(37).y - at(48).y)).withContext("the top is in line").toBeLessThan(2);
    // The numbers are inside the package, the labels outside, and the dot is in the corner of the pin 1.
    for (const n of [1, 13, 25, 37]) {
      const box = numberBox(n);
      expect(box.left >= chip.left - 1 && box.right <= chip.right + 1 && box.top >= chip.top - 1 && box.bottom <= chip.bottom + 1).withContext(`the number ${n} is on the package`).toBe(true);
    }
    const dot = middle(pinout().querySelector(".po-dot").getBoundingClientRect());
    expect(dot.x).toBeLessThan(centre.x);
    expect(dot.y).toBeLessThan(centre.y);
    // Every pin has its label, by its name; a pin that is not an I/O is said to be a supply.
    const labels = [...pinout().querySelectorAll(".po-box")].filter((group) => !group.closest(".po-legend"));
    expect(pinout().querySelectorAll(".po-io").length).toBe(39);
    expect(labels.filter((group) => group.classList.contains("po-power")).length).toBe(9);
    expect(pinout().querySelector('.po-io[data-pin="IOT7A"]')).not.toBeNull();
    // No label lies over another, nor over the package.
    const boxes = labels.map((group) => group.querySelector("rect").getBoundingClientRect());
    let collisions = 0;
    for (let i = 0; i < boxes.length; ++i) {
      if (overlap(boxes[i], chip)) ++collisions;
      for (let j = i + 1; j < boxes.length; ++j) if (overlap(boxes[i], boxes[j])) ++collisions;
    }
    expect(collisions).toBe(0);
    // It is drawn at its size, so that its labels can be read: a label is as high as on a DIP, in a panel of any width.
    expect(boxes[0].height).toBeGreaterThan(17);
    const panel = $("pinout"), wide = panel.style.width;
    panel.style.width = "420px";
    expect(pinout().querySelector(".po-box rect").getBoundingClientRect().height).withContext("in a narrow panel").toBeGreaterThan(17);
    expect(panel.scrollWidth).withContext("the narrow panel scrolls sideways").toBeGreaterThan(panel.clientWidth);
    panel.style.width = wide;
    // The whole drawing is in its view box: nothing is cut.
    const frame = pinout().getBoundingClientRect();
    for (const box of boxes) expect(box.left >= frame.left - 1 && box.right <= frame.right + 1 && box.top >= frame.top - 1 && box.bottom <= frame.bottom + 1).toBe(true);
    // A name is written whole in its label, beside the mark of its level.
    for (const name of ["IOT10A", "IOR17B", "IOB13A"]) {
      const label = pinout().querySelector(`.po-io[data-pin="${name}"]`);
      const text = label.querySelector("text").getBoundingClientRect(), mark = label.querySelector(".po-level").getBoundingClientRect();
      const frameOf = label.querySelector("rect").getBoundingClientRect();
      expect(overlap(text, mark)).withContext(`${name} is not under its mark`).toBe(false);
      expect(text.left >= frameOf.left - 0.5 && text.right <= frameOf.right + 0.5 && text.top >= frameOf.top - 0.5 && text.bottom <= frameOf.bottom + 0.5).withContext(`${name} is in its label`).toBe(true);
    }
    // The picture of the whole package: the board alone in the window.
    $("focus-toggle").click();
    await new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    await Promise.all(document.getAnimations().map((animation) => animation.finished.catch(() => {})));
    if (window.webFrontCapture) await webFrontCapture.screenshot("pinout-qfn48");
    $("focus-toggle").click();
  });

  it("drives a pin of the QFN by a click on its label, whatever its side", async () => {
    // One pin of each side: 10 (left), 13 (bottom), 27 (right), 45 (top).
    for (const name of ["IOT7A", "IOB4A", "IOR17B", "IOT13A"]) {
      const label = pinout().querySelector(`.po-io[data-pin="${name}"]`);
      expect(label).withContext(name).not.toBeNull();
      expect(sf().state.pins.find((pin) => pin.name === name).state).withContext(`${name} floats`).toBe(2);
      label.dispatchEvent(new MouseEvent("click", {bubbles: true}));
      await sf().waitFor((state) => state.pins.find((pin) => pin.name === name).state !== 2, 10000);
      await until(() => label.dataset.state !== "2", `the level of ${name} drawn`);
    }
  });

  it("says what the design of an FPGA is made of, where the registers of a processor are", async () => {
    const facts = () => [...$("special").querySelectorAll("span")].map((fact) => fact.textContent);
    await until(() => facts().includes("Designnone loaded"), "no design said");
    expect($("flags").children.length).toBe(0);
    expect($("registers").children.length).toBe(0);
    await sf().loadExample("fpga_blink");
    await sf().waitFor((state) => state.design?.top === "blink", 20000);
    await until(() => facts().includes("Designblink"), "the design named");
    expect(facts()).toEqual(["Designblink", "Cells2", "Registers24 bits", "Ports3"]);
    expect($("arch").textContent).toBe("FPGA");
    // The section is named after what it shows, for who reads it and for who hears it (#352).
    expect($("cpu-title").textContent).toBe("Design");
    expect($("cpu-title").closest(".panel").getAttribute("aria-label")).toBe("Design");
    expect(sf().sections.get("cpu").toggle.getAttribute("aria-label")).toBe("Design: show or fold");
    expect($("bench-tab").title).toBe("The bench and the design");
    await webFront.cppFunction("sf.pause")();
  });

  it("draws the 100 pins of a TQFP on four sides too, and a DIP again after it", async () => {
    await show("atmega2560", "ATmega2560");
    await until(() => $("cpu-title").textContent === "CPU", "the section named CPU again");
    expect($("cpu-title").closest(".panel").getAttribute("aria-label")).toBe("CPU");
    expect(sf().sections.get("cpu").toggle.getAttribute("aria-label")).toBe("CPU: show or fold");
    expect(pinout().classList.contains("po-flat")).toBe(true);
    expect(pinout().querySelectorAll(".po-number").length).toBe(100);
    const chip = body(), at = (n) => middle(numberBox(n));
    expect(at(1).x).toBeLessThan(middle(chip).x);
    expect(at(26).y).toBeGreaterThan(middle(chip).y);
    expect(at(51).x).toBeGreaterThan(middle(chip).x);
    expect(at(76).y).toBeLessThan(middle(chip).y);
    // Back to the registers of a processor, and to a package with two sides.
    await show("atmega328p", "ATmega328P");
    expect(pinout().classList.contains("po-flat")).toBe(false);
    await until(() => $("special").textContent.includes("PC"), "the registers of the processor");
    $("tab-breadboard").click();
    expect(errors).toEqual([]);
  });
});
