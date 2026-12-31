// Starting a design from the window (#384): in a project directory without a manifest, the Build section offers a design
// for a board when the chip of the window is an FPGA, shows the files it creates, creates them, and the project is one
// the window builds. The test runs in an empty directory made by tests/EmptyProject.cmake.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 60000;

describe("Starting a design from the window", () => {
  const sf = () => window.siliconForge;
  const build = () => sf().build;
  const panel = () => document.getElementById("build");
  const readout = (name) => panel().querySelector(`[data-readout=${name}]`);
  const offer = () => panel().querySelector("[data-section=start]");
  const dialog = () => build().starting;
  const call = (name, ...args) => webFront.cppFunction(name)(...args);
  const files = async () => JSON.parse(await call("sf.files.list")).files.map((file) => file.path).sort();
  const {until} = specSupport;
  const {refusal} = specSupport;

  beforeAll(async () => {
    await until(() => sf().mode !== null && build() !== null && sf().state !== null, "the session");
    await build().refresh();
  });

  it("offers nothing to a microcontroller project without a manifest", async () => {
    expect(readout("tools").hidden).toBe(true);  // Nor a word of the synthesis programs: it has no design...
    expect(build().toolchain).toBeNull();        // ...and they are not even looked for
    expect(build().project.manifest.declared).toBe(false);
    expect(sf().state.environment).toBe("mcu");
    expect(panel().hidden).toBe(true);
    expect(await files()).toEqual([".gitignore"]);  // What the project holds: a file of its own, which a start keeps
  });

  it("offers a design for a board when the chip of the window is an FPGA, the board of that chip first", async () => {
    await sf().selectMcu("gw1nr-9");
    await until(() => !panel().hidden && !offer().hidden, "the offer");
    expect(build().templates.map((template) => [template.board, template.name, template.chip]))
      .toEqual([["tang-nano-4k", "Tang Nano 4K", "gw1nsr-4c"], ["tang-nano-9k", "Tang Nano 9K", "gw1nr-9"]]);
    const select = panel().querySelector("[data-select=board]");
    expect([...select.options].map((option) => option.textContent)).toEqual(["Tang Nano 4K", "Tang Nano 9K"]);
    expect(select.value).toBe("tang-nano-9k");
    expect(readout("commands").textContent).toBe("no manifest");
    expect(panel().querySelector("[data-action=build]").disabled).toBe(true);
    // Before a design is started, the section says whether this machine can build one (#391).
    const chain = JSON.parse(await call("sf.toolchain"));
    await until(() => build().toolchain !== null && !readout("tools").hidden, "the synthesis programs looked for");
    expect(build().toolchain.ready).toBe(chain.ready);
    expect(readout("tools").hidden).toBe(false);
    if (chain.ready) {
      expect(readout("tools").dataset.state).toBe("ready");
      expect(readout("tools").textContent).toMatch(/^Toolchain: yosys \(Yosys [^)]+\)/);
    } else {
      expect(readout("tools").dataset.state).toBe("missing");
      expect(readout("tools").textContent).toContain("Install OSS CAD Suite, or name an unpacked one with SILICONFORGE_OSS_CAD_SUITE.");
    }
    // Every program that is not found is named, whether Yosys is there or not.
    for (const tool of chain.tools.filter((entry) => !entry.found && !entry.needed)) expect(readout("tools").textContent).toContain(tool.name);
    expect(panel().querySelector(".section-summary").textContent).toBe("no manifest");
    // Back to a microcontroller, the offer goes; to the other FPGA, it comes back with the board of that one.
    await sf().selectMcu("atmega328p");
    await until(() => panel().hidden, "the offer gone");
    await sf().selectMcu("gw1nsr-4c");
    await until(() => !panel().hidden && !offer().hidden && select.value === "tang-nano-4k", "the offer back, for the board of the chip");
    // From one FPGA straight to the other, the board offered follows.
    await sf().selectMcu("gw1nr-9");
    await until(() => select.value === "tang-nano-9k", "the board of the other chip");
    await sf().selectMcu("gw1nsr-4c");
    await until(() => select.value === "tang-nano-4k", "the board of the first chip again");
    // A board the person chose stays chosen when the chip changes.
    select.value = "tang-nano-9k";
    select.dispatchEvent(new Event("change", {bubbles: true}));
    await sf().selectMcu("gw1nr-9");
    await sf().waitFor((state) => state.mcuId === "gw1nr-9", 20000);
    await sf().selectMcu("gw1nsr-4c");
    await sf().waitFor((state) => state.mcuId === "gw1nsr-4c", 20000);
    await until(() => !offer().hidden, "the offer");
    expect(select.value).toBe("tang-nano-9k");
    select.value = "tang-nano-4k";
    select.dispatchEvent(new Event("change", {bubbles: true}));
  });

  it("offers the design in Verilog or in VHDL, and says what VHDL needs", async () => {
    const language = panel().querySelector("[data-select=language]");
    expect([...language.options].map((option) => option.value)).toEqual(["verilog", "vhdl"]);
    expect(language.value).toBe("verilog");
    const dialog = build().starting;
    const files = () => [...dialog.querySelectorAll("[data-list=files] code")].map((code) => code.textContent);
    // In VHDL: its source, and a word of GHDL, which is not on every machine.
    language.value = "vhdl";
    const asked = build().start();
    await until(() => dialog.open, "the files shown");
    const board = panel().querySelector("[data-select=board]").value;
    expect(files()).toEqual(["rtl/blink.vhd", `${board}.cst`, ".gitignore", "siliconforge.json"]);
    expect(dialog.querySelector("[data-readout=needs]").textContent).toContain("GHDL");
    const ghdl = build().toolchain?.tools.find((tool) => tool.name === "ghdl");
    const missing = dialog.querySelector("[data-readout=missing]");
    expect(missing.hidden).toBe(Boolean(!ghdl || ghdl.found));
    if (!missing.hidden) expect(missing.textContent).toContain("SILICONFORGE_GHDL");  // Where to get it, and how to name it
    if (window.webFrontCapture) await webFrontCapture.screenshot("start-design-vhdl");
    dialog.querySelector("button[value=cancel]").click();
    expect(await asked).toBeNull();
    // In Verilog nothing is said of GHDL.
    language.value = "verilog";
    const again = build().start();
    await until(() => dialog.open, "the files shown");
    expect(files()[0]).toBe("rtl/blink.v");
    expect(dialog.querySelector("[data-readout=needs]").textContent).not.toContain("GHDL");
    expect(dialog.querySelector("[data-readout=missing]").hidden).toBe(true);
    dialog.querySelector("button[value=cancel]").click();
    expect(await again).toBeNull();
  });

  it("shows the files it will create, and creates none without a yes", async () => {
    const started = build().start();
    await until(() => dialog().open, "the files shown");
    expect([...dialog().querySelectorAll("[data-list=files] code")].map((code) => code.textContent))
      .toEqual(["rtl/blink.v", "tang-nano-4k.cst", ".gitignore", "siliconforge.json"]);
    if (window.webFrontCapture) await webFrontCapture.screenshot("start-design");
    dialog().querySelector("button[value=cancel]").click();
    expect(await started).toBeNull();
    expect(await files()).toEqual([".gitignore"]);
    expect(offer().hidden).toBe(false);
  });

  it("creates the project with a yes: a manifest the window builds, the source and the constraints of the board", async () => {
    panel().querySelector("[data-action=start]").click();
    await until(() => dialog().open, "the files shown");
    dialog().querySelector("button[value=create]").click();
    await until(() => build().project?.manifest?.declared === true, "the manifest read");
    // What was created is said, and what was there already and kept: the .gitignore of the project.
    expect(build().started).toEqual({board: "tang-nano-4k", language: "verilog", created: ["rtl/blink.v", "tang-nano-4k.cst", "siliconforge.json"], kept: [".gitignore"]});
    expect(readout("started").hidden).toBe(false);
    expect(readout("started").textContent).toBe("Created: rtl/blink.v, tang-nano-4k.cst, siliconforge.json. Already there and kept as it was: .gitignore.");
    expect(readout("started").dataset.kept).toBe("1");
    const manifest = build().project.manifest;
    expect(manifest.environment).toBe("fpga");
    expect(manifest.board).toBe("tang-nano-4k");
    expect(manifest.chip).toBe("gw1nsr-4c");
    expect(manifest.sources).toEqual(["rtl/blink.v"]);
    expect(manifest.top).toBe("blink");
    expect(manifest.build.length).toBe(4);
    expect(manifest.build[2]).toContain("--device GW1NSR-LV4CQN48PC6/I5 --vopt family=GW1NS-4 --vopt cst=tang-nano-4k.cst --freq 27");
    expect(manifest.build[3]).toBe("gowin_pack -d GW1NS-4 -o build/blink.fs build/pnr.json");
    expect(manifest.program).toEqual(["openFPGALoader -b tangnano4k build/blink.fs"]);  // What puts the bitstream in the board
    expect([manifest.design, manifest.constraints, manifest.usage, manifest.timing]).toEqual(["build/blink.json", "tang-nano-4k.cst", "build/usage.json", "build/timing.json"]);
    expect(build().project.problem).toBeNull();
    // The section is now the one of a project that says how it is built.
    expect(offer().hidden).toBe(true);
    expect(readout("commands").textContent).toBe("4 commands");
    expect(panel().querySelector("[data-action=build]").disabled).toBe(false);
    expect((await files()).filter((path) => !path.startsWith("."))).toEqual(["rtl/blink.v", "siliconforge.json", "tang-nano-4k.cst"]);
    expect(JSON.parse(await call("sf.files.read", ".gitignore")).content).toBe("*.log\n");  // Kept as it was
    expect(JSON.parse(await call("sf.files.read", "rtl/blink.v")).content).toContain("module blink(");
    expect(JSON.parse(await call("sf.files.read", "tang-nano-4k.cst")).content).toContain('IO_LOC "led" 10;');
    // The Sources tab lists them.
    await until(() => sf().editor.files.some((file) => file.path === "rtl/blink.v"), "the files listed in the Sources tab");
  });

  it("starts nothing in a project that has a manifest", async () => {
    const refused = await refusal(call("sf.project.start", "tang-nano-9k"));
    expect(refused.code).toBe("siliconforge.projectExists");
    expect((await files()).includes("tang-nano-9k.cst")).toBe(false);
    expect((await refusal(call("sf.project.start", "arduino-uno"))).code).toBe("siliconforge.projectExists");
    // Asked through the section all the same, the refusal is said there.
    const again = build().start("tang-nano-9k");
    await until(() => dialog().open, "the files shown");
    dialog().querySelector("button[value=create]").click();
    expect(await again).toBeNull();
    expect(readout("error").hidden).toBe(false);
    expect(readout("error").textContent).toContain("has a manifest already");
    expect(readout("started").hidden).toBe(true);
  });

  it("builds the project it started, or says that the toolchain is not on this machine", async () => {
    const pending = build().build();
    await until(() => build().approval.open, "the commands shown");
    expect(build().approval.querySelectorAll("[data-list=commands] li").length).toBe(4);
    build().approval.querySelector("button[value=run]").click();
    const result = await pending;
    // The machines of the CI have no Yosys: the build fails at its first command, and the section says why.
    if (!result.toolchain.ready) {
      expect(result.status).toBe("failed");
      expect(result.steps.length).toBe(1);
      expect(readout("tools").dataset.state).toBe("missing");
    } else if (["nextpnr-himbaechel", "gowin_pack"].every((name) => build().toolchain.tools.find((tool) => tool.name === name)?.found)) {
      // With the open toolchain on this machine, the Build button takes the design down to the bitstream and loads it.
      expect(result.status).toBe("built");
      expect(result.steps.map((step) => step.exitCode)).toEqual([0, 0, 0, 0]);
      expect(result.loaded).toEqual({design: "build/blink.json", constraints: "tang-nano-4k.cst"});
      // What the tools report depends on their version: the reports are those of this build, and are shown.
      expect(result.usage.written).toBe(true);
      const luts = result.usage.resources[0];
      expect([luts.name, luts.available, luts.over]).toEqual(["luts", 4608, false]);
      expect(luts.used).toBeGreaterThan(0);
      expect(result.timing.written).toBe(true);
      expect(result.timing.clocks.length).toBe(1);
      expect(result.timing.clocks[0].achieved).toBeGreaterThan(0);
      await sf().waitFor((state) => state.design?.top === "blink", 20000);
      expect(panel().querySelector(".section-summary").textContent).toContain(`${luts.used} / 4608 LUT`);
      expect(panel().querySelector("[data-list=clocks] tr").textContent).toContain("27.00 MHz asked");
      panel().scrollIntoView({block: "start"});
      if (window.webFrontCapture) await webFrontCapture.screenshot("start-design-built");
    } else {
      expect(["built", "notLoaded", "failed"]).toContain(result.status);
    }
    // The directory of what the manifest says is written was made for the commands.
    expect(result.manifest.design).toBe("build/blink.json");
  });
});
