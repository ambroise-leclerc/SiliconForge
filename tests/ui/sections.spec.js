// The sections of the Bench tab (Agent, Bench, Serial monitor, CPU) fold to their header. One that has nothing to show
// folds by itself and its header says why; what the person chooses is kept for the next window.
jasmine.getEnv().configure({random: false});

describe("Sections of the side column", () => {
  const sf = () => window.siliconForge;
  const panel = (name) => document.querySelector(`.side-pane [data-fold=${name}]`);
  const section = (name) => sf().sections.get(name);
  const shown = (element) => element.getClientRects().length > 0;
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
    await until(() => sf().sections.size === 4, "the sections", 20000);
  }, 40000);

  it("folds the CPU by default, with the program counter and the status register in its header", async () => {
    expect(section("cpu").collapsed).toBe(true);
    expect(shown(document.getElementById("registers"))).withContext("the registers").toBe(false);
    await until(() => /^PC 0x[0-9A-F]{4} · SREG 0x[0-9A-F]{2}$/.test(panel("cpu").querySelector(".section-summary").textContent), "the summary of the CPU");
    expect(section("cpu").toggle.getAttribute("aria-expanded")).toBe("false");
  });

  it("shows a section and folds it again with its button, and keeps the choice", () => {
    section("cpu").toggle.click();
    expect(section("cpu").collapsed).toBe(false);
    expect(shown(document.getElementById("registers"))).withContext("the registers").toBe(true);
    expect(section("cpu").toggle.getAttribute("aria-expanded")).toBe("true");
    expect(JSON.parse(localStorage.getItem("siliconforge.sections")).cpu).toBe(false);
    section("cpu").toggle.click();
    expect(section("cpu").collapsed).toBe(true);
    expect(JSON.parse(localStorage.getItem("siliconforge.sections")).cpu).toBe(true);
  });

  it("folds a bench with no scenario and no run by itself, and says why", async () => {
    await until(() => !panel("bench").querySelector(":scope > [data-readout=empty]").hidden, "the empty bench");
    expect(section("bench").collapsed).toBe(true);
    expect(panel("bench").querySelector(".section-summary").textContent).toBe("no scenario, no run");
    expect(shown(panel("bench").querySelector("[data-action=refresh]"))).withContext("Refresh stays in the header").toBe(true);
  });

  it("leaves the serial monitor shown, with the height the folded sections gave back", () => {
    expect(section("serial").collapsed).toBe(false);
    expect(document.getElementById("serial-output").getBoundingClientRect().height).toBeGreaterThan(200);
  });
});
