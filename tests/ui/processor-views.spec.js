// What the window shows of a processor comes from its architecture and from the description of its chip (#315, ADR
// 0015): the registers and the flags of the CPU section, the listing and the call stack of the Debug view are those of
// the provider of the architecture (ui/architectures.js, AVR being the first); the lamp of the LED of the board is the
// one the description of the chip names; a chip without a processor has neither flags nor Debug view.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 30000;

describe("The views of a processor", () => {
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
  const choose = async (chip) => {
    await sf().selectMcu(chip);
    await sf().waitFor((state) => state.mcuId === chip, 20000);
    // The lamp follows the description of the chip, read after the frame that names it.
    const described = await sf().chip();
    await until(() => $("led-l").hasAttribute("data-absent") === !described.led, `the lamp of ${chip}`);
  };
  const level = () => Number($("led-l").querySelector(".lamp").style.getPropertyValue("--level"));

  const errors = [];
  const onError = (event) => errors.push(event.message ?? String(event.reason));
  beforeAll(async () => {
    window.addEventListener("error", onError);
    window.addEventListener("unhandledrejection", onError);
    await webFront.ready;
    await sf().waitFor((state) => state.firmware === "blink.hex" && state.circuitRevision > 0, 20000);
    await until(() => !$("led-l").hasAttribute("data-absent"), "the lamp of the board");
  }, 40000);
  afterAll(async () => {
    window.removeEventListener("error", onError);
    window.removeEventListener("unhandledrejection", onError);
    if (sf().state.mcuId !== "atmega328p") await choose("atmega328p");
  });

  it("has a provider for the AVR architecture, registered once", () => {
    const architectures = window.siliconForge.modules.Architectures;
    expect(architectures.ids).toEqual(["avr"]);
    const avr = architectures.get("avr");
    expect(avr.registers.general("R17")).toBe(true);
    expect(avr.registers.general("SREG")).toBe(false);
    expect(avr.registers.flags).toEqual({register: "SREG", names: ["I", "T", "H", "S", "V", "N", "Z", "C"]});
    expect(avr.registers.summary).toEqual(["PC", "SREG"]);
    expect(avr.unit).toBe(2);
    // ldi r16, 0x2A; call 0x0100: an instruction says its size, and whether it calls.
    const [load, call] = avr.disassemble([0x0A, 0xE2, 0x0E, 0x94, 0x80, 0x00], 0);
    expect([load.address, load.size, load.text]).toEqual([0, 2, "ldi r16, 0x2A"]);
    expect([call.address, call.size, call.target]).toEqual([2, 4, 0x100]);
    expect(avr.isCall(load)).toBe(false);
    expect(avr.isCall(call)).toBe(true);
    // A return address of two bytes, as it is on the stack: the high byte first, counting words.
    expect(avr.stack.address([0x00, 0x03])).toBe(6);
    expect(avr.stack.returnBytes([["SPL", 0x5D, 0xFF]])).toBe(2);
    expect(avr.stack.returnBytes([["EIND", 0x5C, 0]])).toBe(3);
    expect(architectures.get("riscv")).toBeNull();
    expect(() => architectures.register({id: "avr", registers: {general: () => false}})).toThrowError(/already has a provider/);
    expect(() => architectures.register({id: "bare"})).toThrowError(/which registers are general/);
    expect(architectures.ids).toEqual(["avr"]);
  });

  it("shows the registers and the flags its architecture names", async () => {
    expect(sf().state.arch).toBe("avr");
    await until(() => $("flags").children.length === 8, "the flags");
    expect([...$("flags").children].map((flag) => flag.textContent).join("")).toBe("ITHSVNZC");
    expect($("general-title").textContent).toBe("r0 to r31");
    expect($("registers").children.length).toBe(32);
    expect([...$("special").querySelectorAll("b")].map((name) => name.textContent)).toContain("SREG");
    expect([...$("special").querySelectorAll("b")].some((name) => /^R\d+$/.test(name.textContent))).toBe(false);
    // The flag I is the most significant bit of SREG.
    const sreg = sf().state.registers.find(([name]) => name === "SREG")[1];
    expect($("flags").children[0].classList.contains("on")).toBe(Boolean(sreg & 0x80));
    expect($("flags").children[7].classList.contains("on")).toBe(Boolean(sreg & 0x01));
  });

  it("shows the registers of an architecture it has no provider for as the frame gives them", async () => {
    await sf().pause();
    await sf().waitFor((state) => !state.running, 10000);
    // A frame of another architecture, as the application would send it: read at once, before the next one comes.
    const other = {...sf().state, arch: "other", serial: ""};
    sf().onState(JSON.stringify(other));
    expect($("flags").children.length).toBe(0);
    expect($("general-title").textContent).toBe("");
    expect($("registers").children.length).toBe(0);
    expect($("special").querySelectorAll("b").length).toBe(other.registers.length);
    expect($("arch").textContent).toBe("OTHER");
    // The next frame of the application is of the AVR again.
    await until(() => $("flags").children.length === 8 && $("registers").children.length === 32, "the AVR again");
    await sf().run();
    await sf().waitFor((state) => state.running, 10000);
  });

  it("lights the lamp of the LED the description of the chip names", async () => {
    const chip = await sf().chip();
    expect(chip.led).toEqual({port: "PB5", name: "L"});
    const lamp = $("led-l");
    expect(shown(lamp)).toBe(true);
    expect(lamp.querySelector("[data-led=name]").textContent).toBe("L");
    expect(lamp.querySelector("small").textContent).toBe("D13");
    // blink.hex drives it: lit, then dark.
    await until(() => level() > 0.5, "the lamp lit", 5000);
    await until(() => level() < 0.5, "the lamp dark", 5000);
  });

  it("has no lamp for a chip whose description names no LED", async () => {
    await choose("attiny424");
    expect((await sf().chip()).led).toBeUndefined();
    expect(shown($("led-l"))).toBe(false);
    // The lamps of the serial port are those of every microcontroller.
    expect(shown($("led-tx"))).toBe(true);
    await choose("atmega328p");
    expect(shown($("led-l"))).toBe(true);
    expect($("led-l").querySelector("small").textContent).toBe("D13");
  });

  it("has neither flags nor Debug view for a chip without a processor", async () => {
    // The section is shown, in each environment (each keeps whether it is folded), and left as it was found.
    const section = $("debug").closest(".panel"), toggle = section.querySelector(".section-toggle");
    const unfold = () => { const folded = section.classList.contains("collapsed"); if (folded) toggle.click(); return folded; };
    const wasFolded = unfold();
    expect(shown($("flags"))).toBe(true);
    expect(shown($("debug"))).toBe(true);
    await choose("gw1nsr-4c");
    await until(() => document.body.dataset.environment === "fpga", "the window of the FPGA");
    const wasFoldedThere = unfold();
    expect($("cpu-title").textContent).toBe("Design");
    expect(shown($("special"))).toBe(true);  // What the design is made of
    expect(shown($("flags"))).toBe(false);
    expect(shown($("debug"))).toBe(false);
    expect(shown($("led-l"))).toBe(false);
    if (window.webFrontCapture) await window.webFrontCapture.screenshot("design-section");
    if (wasFoldedThere) toggle.click();
    await choose("atmega328p");
    await until(() => document.body.dataset.environment === "mcu", "the window of the microcontroller");
    expect(shown($("flags"))).toBe(true);
    expect(shown($("debug"))).toBe(true);
    if (wasFolded) toggle.click();
  });

  it("raised no error in the page", () => {
    expect(errors).toEqual([]);
  });
});
