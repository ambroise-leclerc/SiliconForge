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
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const refusal = async (promise) => {
    try { await promise; } catch (error) { return error; }
    return null;
  };

  beforeAll(async () => {
    await until(() => sf().mode !== null && build() !== null && sf().state !== null, "the session");
    await build().refresh();
  });

  it("offers nothing to a microcontroller project without a manifest", async () => {
    expect(build().project.manifest.declared).toBe(false);
    expect(sf().state.environment).toBe("mcu");
    expect(panel().hidden).toBe(true);
    expect(await files()).toEqual([]);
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
    expect(panel().querySelector(".section-summary").textContent).toBe("no manifest");
    // Back to a microcontroller, the offer goes; to the other FPGA, it comes back.
    await sf().selectMcu("atmega328p");
    await until(() => panel().hidden, "the offer gone");
    await sf().selectMcu("gw1nsr-4c");
    await until(() => !panel().hidden && !offer().hidden, "the offer back");
    select.value = "tang-nano-4k";
  });

  it("shows the files it will create, and creates none without a yes", async () => {
    const started = build().start();
    await until(() => dialog().open, "the files shown");
    expect([...dialog().querySelectorAll("[data-list=files] code")].map((code) => code.textContent))
      .toEqual(["rtl/blink.v", "tang-nano-4k.cst", ".gitignore", "siliconforge.json"]);
    if (window.webFrontCapture) await webFrontCapture.screenshot("start-design");
    dialog().querySelector("button[value=cancel]").click();
    expect(await started).toBeNull();
    expect(await files()).toEqual([]);
    expect(offer().hidden).toBe(false);
  });

  it("creates the project with a yes: a manifest the window builds, the source and the constraints of the board", async () => {
    panel().querySelector("[data-action=start]").click();
    await until(() => dialog().open, "the files shown");
    dialog().querySelector("button[value=create]").click();
    await until(() => build().project?.manifest?.declared === true, "the manifest read");
    const manifest = build().project.manifest;
    expect(manifest.environment).toBe("fpga");
    expect(manifest.board).toBe("tang-nano-4k");
    expect(manifest.chip).toBe("gw1nsr-4c");
    expect(manifest.sources).toEqual(["rtl/blink.v"]);
    expect(manifest.top).toBe("blink");
    expect(manifest.build.length).toBe(4);
    expect(manifest.build[2]).toContain("--device GW1NSR-LV4CQN48PC6/I5 --vopt family=GW1NS-4 --vopt cst=tang-nano-4k.cst --freq 27");
    expect(manifest.build[3]).toBe("gowin_pack -d GW1NS-4 -o build/blink.fs build/pnr.json");
    expect([manifest.design, manifest.constraints, manifest.usage, manifest.timing]).toEqual(["build/blink.json", "tang-nano-4k.cst", "build/usage.json", "build/timing.json"]);
    expect(build().project.problem).toBeNull();
    // The section is now the one of a project that says how it is built.
    expect(offer().hidden).toBe(true);
    expect(readout("commands").textContent).toBe("4 commands");
    expect(panel().querySelector("[data-action=build]").disabled).toBe(false);
    expect((await files()).filter((path) => !path.startsWith("."))).toEqual(["rtl/blink.v", "siliconforge.json", "tang-nano-4k.cst"]);
    expect(JSON.parse(await call("sf.files.read", ".gitignore")).content).toContain("build/");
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
  });

  it("builds the project it started, or says that the toolchain is not on this machine", async () => {
    const pending = build().build();
    await until(() => build().approval.open, "the commands shown");
    expect(build().approval.querySelectorAll("[data-list=commands] li").length).toBe(4);
    build().approval.querySelector("button[value=run]").click();
    const result = await pending;
    // The machines that run this test have no Yosys: the build fails at its first command, and the section says why.
    if (!result.toolchain.ready) {
      expect(result.status).toBe("failed");
      expect(result.steps.length).toBe(1);
      expect(readout("toolchain").hidden).toBe(false);
    } else {
      expect(["built", "notLoaded", "failed"]).toContain(result.status);
    }
    // The directory of what the manifest says is written was made for the commands.
    expect(result.manifest.design).toBe("build/blink.json");
  });
});
