// The interface served by `siliconforge --saas` (ADR 0012, #92): the session says what it may do (sf.mode()), and the
// page hides the Terminal tab and the speeds beyond its limit instead of leaving controls that fail. The functions it
// lacks are not registered at all, and what goes beyond its limits is refused with a message that names them.
jasmine.getEnv().configure({random: false});

describe("The interface of the service", () => {
  const sf = () => window.siliconForge;
  const $ = (id) => document.getElementById(id);
  const rejection = async (promise) => {
    try {
      await promise;
    } catch (error) {
      return error;
    }
    throw new Error("the call was not refused");
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().terminal.ready;
    while (!sf().mode) await new Promise((resolve) => setTimeout(resolve, 20));
    // The first state may come after the mode, and the page sets the speed from it once the board is built
    // (keepSettings): the speeds are checked against both.
    await sf().waitFor(() => sf().state && Number($("speed").value) === sf().state.speed, 15000);
  }, 20000);

  it("knows the mode of the session and its limits", () => {
    expect(sf().mode.mode).toBe("saas");
    expect(sf().mode.terminal).toBe(false);
    expect(sf().mode.agent).toBe(false);
    expect(sf().mode.maxSpeed).toBe(1);
    expect(document.body.dataset.session).toBe("saas");
  });

  it("hides the Terminal tab and stays on the bench when it is asked for", () => {
    expect($("terminal-toggle").hidden).toBe(true);
    sf().side.select("terminal");
    expect(sf().side.selected).toBe("bench");
    expect($("terminal").hidden).toBe(true);
    expect(sf().terminal.enabled).toBe(false);
  });

  it("offers no speed beyond real time", () => {
    const factors = [...$("speed").options].map((option) => Number(option.value));
    expect(factors).toEqual([0.1, 0.5, 1]);
    expect(Number($("speed").value)).toBe(sf().state.speed);
  });

  it("has no terminal and no agent on the C++ side", async () => {
    const error = await rejection(webFront.cppFunction("sf.terminal.clients")());
    expect(error.code).toBe("webfront.notFound");
    expect((await rejection(webFront.cppFunction("sf.agent.drive")(true))).code).toBe("webfront.notFound");
    expect(JSON.parse(await webFront.cppFunction("sf.agent.state")()).enabled).toBe(false);
  });

  it("refuses as fast as possible", async () => {
    const error = await rejection(sf().setSpeed(0));
    expect(error.code).toBe("siliconforge.overLimit");
    expect(error.message).toContain("at most at x1 real time");
  });

  it("refuses a firmware larger than its limit with a clear message", async () => {
    const error = await rejection(sf().load("big.hex", new Uint8Array(1024 * 1024 + 1).fill(58)));
    expect(error.code).toBe("siliconforge.overLimit");
    expect(error.message).toBe("The firmware is 1048577 bytes, more than the 1 MiB this session accepts");
  });

  it("refuses a circuit larger than its limit", async () => {
    const error = await rejection(sf().loadCircuit("big", " ".repeat(256 * 1024 + 1)));
    expect(error.code).toBe("siliconforge.overLimit");
    expect(error.message).toContain("256 KiB");
  });

  it("offers the seeded sources to the editor and the seeded scenario to the bench", async () => {
    const files = JSON.parse(await webFront.cppFunction("sf.files.list")()).files.map((file) => file.path);
    expect(files).toContain("src/blink.c");
    expect((await sf().bench.list()).scenarios).toEqual(["pwm-setpoint.json"]);
  });

  it("keeps the emulation: an example runs", async () => {
    await sf().loadExample("blink");
    await sf().waitFor((state) => state.running && state.firmware === "blink.hex");
  });
  it("saves the circuit with the session: no file is touched, Ctrl+S and Export download the JSON (#126)", async () => {
    const files = sf().circuitEditor.files;
    const called = [];
    const original = webFront.cppFunction;
    webFront.cppFunction = (name) => { called.push(name); return original.call(webFront, name); };
    try {
      await sf().waitFor((state) => state.circuitModified !== undefined, 5000);
      await sf().circuitEditor.edit({op: "setName", name: "Saved with the session"});
      await sf().waitFor((state) => state.circuitModified, 5000);
      expect($("circuit-dirty").hidden).toBe(true);
      expect($("circuit-saved").textContent).toBe("Saved");
      expect($("circuit-save-as").hidden).toBe(true);
      document.body.dispatchEvent(new KeyboardEvent("keydown", {bubbles: true, cancelable: true, key: "s", code: "KeyS", ctrlKey: true}));
      while (files.lastDownload?.name !== "saved-with-the-session.json") await new Promise((resolve) => setTimeout(resolve, 20));
      const text = await webFront.cppFunction("sf.circuit.text")();
      expect(files.lastDownload.text).toBe(text);
      expect(JSON.parse(text).name).toBe("Saved with the session");
      $("circuit-export").click();
      expect(files.card).toBeNull();
      expect(called.filter((name) => name.startsWith("sf.files.") || name === "sf.circuit.save" || name === "sf.circuit.open")).toEqual([]);
      expect((await rejection(original.call(webFront, "sf.circuit.save")("circuits/x.json", ""))).code).toBe("webfront.notFound");
    } finally {
      webFront.cppFunction = original;
    }
  }, 20000);
});
