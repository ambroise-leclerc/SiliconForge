// The entries of the File menu that open a file (ui/menu.js): the application shows a dialog of the system and gives the
// page the file chosen, which the page loads as a file it chose itself. No spec can choose in the dialog of the system:
// SILICONFORGE_TEST_CHOSEN_FILE (set by tests/CMakeLists.txt to the demonstration firmware) answers in its place, so the
// path from the choice to the loaded file is the real one, and the dialog itself is not shown here.
jasmine.getEnv().configure({random: false});

describe("Opening a file from the File menu", () => {
  const sf = () => window.siliconForge;
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P" && state.firmware === "blink.hex", 20000);
    await until(() => sf().menu, "the menu", 20000);
    await sf().menu.installed;
  }, 40000);

  it("has an entry for each kind of file, the firmware under Ctrl+O", () => {
    const file = sf().menu.items.find((item) => item.label === "File").items;
    expect(file.filter((item) => item.id?.startsWith("file.open")).map((item) => [item.id, item.label, item.shortcut ?? ""])).toEqual([
      ["file.openFirmware", "Open Firmware…", "CmdOrCtrl+O"], ["file.openCircuit", "Open Circuit…", ""], ["file.openMcu", "Open MCU Description…", ""]]);
  });

  it("loads the firmware chosen in the dialog of the system, and runs it", async () => {
    expect(await sf().openFile("firmware")).toBe("demo.hex");
    await sf().waitFor((state) => state.firmware === "demo.hex" && state.running, 20000);
  }, 40000);

  it("does the same from the entry of the menu", async () => {
    await sf().loadExample("counter");
    await sf().waitFor((state) => state.firmware === "counter.hex", 20000);
    sf().menu.choose("file.openFirmware");
    await sf().waitFor((state) => state.firmware === "demo.hex", 20000);
  }, 40000);

  it("says why a file of the wrong kind is not loaded, and keeps what was loaded", async () => {
    // The same file answers for a circuit: a firmware image is no circuit description.
    expect(await sf().openFile("circuit")).toBe("demo.hex");
    await until(() => /Cannot load demo\.hex/.test(document.body.textContent), "the reason shown");
    expect(sf().state.firmware).toBe("demo.hex");
    await expectAsync(sf().openFile("picture")).toBeRejectedWithError(/Unknown kind of file/);
  }, 40000);

  it("exports the circuit where the dialog of the system says, and downloads it where there is no native window", async () => {
    // SILICONFORGE_TEST_SAVED_FILE answers in place of the dialog: the application writes there and says the name.
    expect(await sf().saveFile("my-circuit.json", '{"name": "My circuit"}\n')).toBe("exported-circuit.json");
    document.getElementById("circuit-export").click();
    await until(() => sf().circuitEditor.files.lastDownload?.name === "exported-circuit.json", "the circuit exported by the button");
    expect(JSON.parse(sf().circuitEditor.files.lastDownload.text).name).toBe((await sf().circuit()).name);
    // A page with no native window hands the file its own way.
    const real = Object.getOwnPropertyDescriptor(sf().menu, "native");
    Object.defineProperty(sf().menu, "native", {get: () => false, configurable: true});
    try { expect(await sf().saveFile("my-circuit.json", "{}")).toBeUndefined(); } finally { Object.defineProperty(sf().menu, "native", real); }
  });

  it("opens the chooser of the page at once where there is no native window", async () => {
    const real = Object.getOwnPropertyDescriptor(sf().menu, "native");
    const input = document.getElementById("firmware-file");
    let clicked = 0;
    const count = (event) => { ++clicked; event.preventDefault(); };
    input.addEventListener("click", count);
    Object.defineProperty(sf().menu, "native", {get: () => false, configurable: true});
    try {
      const opening = sf().openFile("firmware");
      expect(clicked).withContext("within the call, before anything is awaited").toBe(1);
      expect(await opening).toBeNull();
    } finally {
      Object.defineProperty(sf().menu, "native", real);
      input.removeEventListener("click", count);
    }
  });
});
