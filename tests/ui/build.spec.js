// Building the project from the window (#346): the Build section of a project that says how it is built, the commands
// shown before they run, the messages of the tools and what each command printed, and a message that opens its file at
// its line. The test runs in a project directory made by tests/BuildProject.cmake: a design for a Tang Nano 4K, already
// synthesized, and a manifest whose command only prints what a tool would.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 60000;

describe("Building the project from the window", () => {
  const sf = () => window.siliconForge;
  const build = () => sf().build;
  const panel = () => document.getElementById("build");
  const readout = (name) => panel().querySelector(`[data-readout=${name}]`);
  const approval = () => build().approval;
  const shown = () => [...approval().querySelectorAll("[data-list=commands] code")].map((code) => code.textContent);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  /** Answers the dialog that shows the commands, once it is open. */
  const answer = async (value) => {
    await until(() => approval().open, "the commands shown");
    approval().querySelector(`button[value=${value}]`).click();
  };
  /** Builds the project, agreeing to its commands if they are shown. */
  const run = async () => {
    const pending = build().build();
    await until(() => approval().open || !build().building, "the build asked or done");
    if (approval().open) approval().querySelector("button[value=run]").click();
    return pending;
  };
  /** Rewrites the manifest as the person would in the Sources tab. */
  const manifest = async (change) => {
    await sf().editor.open("siliconforge.json");
    const text = sf().editor.text;
    sf().editor.text = typeof change === "function" ? JSON.stringify(change(JSON.parse(text)), null, 2) : change;
    await sf().editor.save();
    return text;
  };
  /** Writes a file of the project as a tool would. */
  const write = async (path, text) => {
    const version = JSON.parse(await webFront.cppFunction("sf.files.version")(path)).version;
    await webFront.cppFunction("sf.files.write")(path, text, version);
  };
  /** Rewrites the manifest as a terminal or an agent would, then comes back to the Bench tab, where it is read again. */
  const outside = async (project) => {
    await write("siliconforge.json", JSON.stringify(project));
    document.getElementById("editor-toggle").click();
    document.getElementById("bench-tab").click();
  };
  const first = "echo rtl/top.v:9: Warning: the counter is wider than it needs";

  it("is offered for a project whose manifest names commands", async () => {
    await until(() => sf().mode !== null && build() !== null, "the session");
    const project = await build().refresh();
    expect(project.manifest.build).toEqual([first]);
    expect(panel().hidden).toBe(false);
    expect(readout("commands").textContent).toBe("1 command");
    expect(panel().querySelector("[data-action=build]").disabled).toBe(false);
    expect(panel().querySelector("[data-section=details]").hidden).toBe(true);
    expect(sf().mode.build).toBe(true);
    build().forget();
  });

  it("writes the project for Gowin EDA, with a yes: its sources, its pins and the clock of the board", async () => {
    const offer = panel().querySelector("[data-section=export]");
    expect(offer.hidden).toBe(false);
    const dialog = build().exporting;
    const listed = async () => JSON.parse(await webFront.cppFunction("sf.files.list")()).files.map((file) => file.path);
    expect(await listed()).not.toContain("blink.gprj");
    // Shown first, and nothing is written without a yes.
    offer.querySelector("[data-action=export-gowin]").click();
    await until(() => dialog.open, "what is written for Gowin EDA");
    expect([...dialog.querySelectorAll("[data-list=files] code")].map((code) => code.textContent)).toEqual(["blink.gprj", "blink.sdc"]);
    expect([...dialog.querySelectorAll("[data-list=files] li")].map((item) => item.dataset.state)).toEqual(["new", "new"]);
    expect(dialog.querySelector("[data-readout=replaces]").hidden).toBe(true);
    expect(dialog.querySelector("button[value=write]").textContent).toBe("Write");
    expect(dialog.querySelector("[data-readout=device]").textContent)
      .toBe("For the GW1NSR-4C (GW1NSR-LV4CQN48PC6/I5). The project lists rtl/top.v, tang-nano-4k.cst, blink.sdc. Clock: clk at 27 MHz.");
    expect(dialog.querySelector("[data-readout=top]").textContent).toContain("Top module: blink.");
    expect(dialog.querySelector("[data-readout=left]").hidden).toBe(true);
    expect(dialog.querySelector("[data-list=problems]").hidden).toBe(true);
    if (window.webFrontCapture) await webFrontCapture.screenshot("build-gowin");
    dialog.querySelector("button[value=cancel]").click();
    await until(() => !dialog.open, "the dialog closed");
    expect(await listed()).not.toContain("blink.gprj");
    expect(readout("exported").textContent).toBe("");
    // With a yes: the project file and the constraints of time, as Gowin EDA reads them.
    const written = build().exportGowin();
    await until(() => dialog.open, "what is written for Gowin EDA");
    dialog.querySelector("button[value=write]").click();
    const done = await written;
    expect(done.written).toEqual(["blink.sdc", "blink.gprj"]);
    expect(readout("exported").textContent).toBe("Written: blink.sdc, blink.gprj. Open blink.gprj in Gowin EDA.");
    const project = JSON.parse(await webFront.cppFunction("sf.files.read")("blink.gprj")).content;
    expect(project).toContain('<Device name="GW1NSR-4C" pn="GW1NSR-LV4CQN48PC6/I5">gw1nsr4c-000</Device>');
    expect(project).toContain('<File path="rtl/top.v" type="file.verilog" enable="1"/>');
    expect(project).toContain('<File path="tang-nano-4k.cst" type="file.cst" enable="1"/>');
    expect(project).toContain('<File path="blink.sdc" type="file.sdc" enable="1"/>');
    expect(JSON.parse(await webFront.cppFunction("sf.files.read")("blink.sdc")).content)
      .toContain("create_clock -name clk -period 37.037 -waveform {0 18.519} [get_ports {clk}]");
    // Written again as it is: nothing changes, and the section says so.
    const again = build().exportGowin();
    await until(() => dialog.open, "what is written for Gowin EDA");
    expect([...dialog.querySelectorAll("[data-list=files] li")].map((item) => item.dataset.state)).toEqual(["same", "same"]);
    dialog.querySelector("button[value=write]").click();
    expect((await again).written).toEqual([]);
    expect(readout("exported").textContent).toBe("blink.gprj is up to date.");
    // A project file that says something else, as one the person changed: said before it is replaced, and kept without a yes.
    await write("blink.gprj", "<Project/>\n");
    const changed = build().exportGowin();
    await until(() => dialog.open, "what is written for Gowin EDA");
    expect([...dialog.querySelectorAll("[data-list=files] li")].map((item) => item.dataset.state)).toEqual(["replaces", "same"]);
    expect(dialog.querySelector("[data-list=files] li").textContent).toBe("blink.gprj (replaces the file that is there)");
    expect(dialog.querySelector("[data-readout=replaces]").textContent).toBe("blink.gprj is there with another text, and will be lost.");
    expect(dialog.querySelector("button[value=write]").textContent).toBe("Replace");
    dialog.querySelector("button[value=cancel]").click();
    expect(await changed).toBeNull();
    expect(JSON.parse(await webFront.cppFunction("sf.files.read")("blink.gprj")).content).toBe("<Project/>\n");
    const replacing = build().exportGowin();
    await until(() => dialog.open, "what is written for Gowin EDA");
    dialog.querySelector("button[value=write]").click();
    expect((await replacing).written).toEqual(["blink.gprj"]);
    expect(JSON.parse(await webFront.cppFunction("sf.files.read")("blink.gprj")).content).toContain("gw1nsr4c-000");
  });

  it("programs the board with the commands the manifest names, once agreed to", async () => {
    const button = panel().querySelector("[data-action=program]");
    const board = panel().querySelector("[data-section=program]");
    expect(button.hidden).toBe(true);  // The manifest names no such command
    // What a loader says when no board answers, then fails: commands the two command interpreters read alike.
    await manifest((project) => ({...project, program: ["echo unable to open ftdi device", "exit 2", "echo never"]}));
    document.getElementById("bench-tab").click();
    await until(() => !button.hidden && !button.disabled, "the Program button");
    expect(button.textContent).toBe("Program");
    // Shown first, and nothing runs without a yes: writing in a chip is agreed to by itself.
    const declined = build().program();
    await until(() => approval().open, "the commands shown");
    expect(shown()).toEqual(["echo unable to open ftdi device", "exit 2", "echo never"]);
    await answer("cancel");
    expect((await declined).status).toBe("approval");
    expect(board.hidden).toBe(true);
    button.click();
    await answer("run");
    await until(() => !board.hidden, "what the programming said");
    expect(build().programmed.status).toBe("failed");
    expect(readout("program-verdict").textContent).toBe("failed");
    expect(readout("program-verdict").dataset.status).toBe("failed");
    const steps = () => [...board.querySelectorAll("[data-list=program-steps] details")];
    expect(steps().map((step) => step.open)).toEqual([false, true]);  // The third did not run
    expect(steps()[0].querySelector("pre").textContent).toContain("unable to open ftdi device");
    expect(steps()[1].querySelector("summary").textContent).toContain("exit 2");
    expect(build().result?.status ?? null).toBeNull();  // Nothing was built, and nothing of the emulation changed
    // Other commands are asked for again; these end well.
    await manifest((project) => ({...project, program: ["echo write to SRAM"]}));
    document.getElementById("bench-tab").click();
    await until(() => board.hidden, "what was said of the commands before gone");
    const programming = build().program();
    await until(() => approval().open, "the commands shown");
    expect(shown()).toEqual(["echo write to SRAM"]);
    await answer("run");
    expect((await programming).status).toBe("programmed");
    expect(readout("program-verdict").dataset.status).toBe("programmed");
    expect(readout("program-said").textContent).toBe("The commands that program the board ended well.");
    panel().scrollIntoView({block: "start"});
    if (window.webFrontCapture) await webFrontCapture.screenshot("build-program");
    // The same commands are not asked for again.
    const again = await build().program();
    expect(again.status).toBe("programmed");
    expect(approval().open).toBe(false);
    // The manifest changes while its commands run: what they did is said as that of the commands before.
    const slow = document.documentElement.dataset.platform === "windows" ? "ping -n 3 127.0.0.1 >nul" : "sleep 2";
    await manifest((project) => ({...project, program: [slow]}));
    document.getElementById("bench-tab").click();
    await until(() => !button.hidden && !button.disabled && build().project.manifest.program[0] === slow, "the slow command read");
    const late = build().program();
    await answer("run");
    await until(() => build().running, "the command running");
    await outside({...build().project.manifest, declared: undefined, chip: undefined, program: ["echo another"]});
    expect((await late).stale).toBe(true);
    expect(readout("program-verdict").dataset.status).toBe("stale");
    expect(readout("program-said").textContent).toContain("has changed since");
    // Without such a command there is nothing to program, and nothing left to say.
    await manifest((project) => { const {program, ...rest} = project; return rest; });
    document.getElementById("bench-tab").click();
    await until(() => button.hidden && board.hidden, "the Program button gone");
  });

  it("shows the commands before they run, and runs nothing without a yes", async () => {
    panel().querySelector("[data-action=build]").click();
    await answer("cancel");
    await until(() => !build().building, "the build given up");
    expect(shown()).toEqual([first]);
    expect(build().result).toBeNull();
    expect(panel().querySelector("[data-section=details]").hidden).toBe(true);
    // Asked by the page, the answer says what was not agreed to.
    const asked = build().build();
    await answer("cancel");
    expect(await asked).toEqual({status: "approval", commands: [first]});
  });

  it("runs them with a yes, and says that the design is for another chip than the one of the window", async () => {
    // The window opens on a microcontroller: the project is built, and nothing is loaded in it.
    const built = build().build();
    await answer("run");
    const result = await built;
    expect(result.status).toBe("notLoaded");
    expect(result.problem).toContain("The project targets gw1nsr-4c");
    expect(readout("verdict").textContent).toBe("built, not loaded");
    expect(readout("loaded").textContent).toContain("nothing was loaded");
    expect(panel().querySelector("[data-section=details]").hidden).toBe(false);
  });

  it("does not ask again for the same commands, loads the design and shows the messages of the tools", async () => {
    await sf().selectMcu("gw1nsr-4c");
    await sf().waitFor((state) => state.mcu === "GW1NSR-4C", 20000);
    const result = await build().build();
    expect(approval().open).toBe(false);
    expect(result.status).toBe("built");
    expect(result.loaded).toEqual({design: "top.json", constraints: "tang-nano-4k.cst"});
    await sf().waitFor((state) => state.design?.top === "blink", 20000);
    expect(readout("verdict").textContent).toBe("built");
    expect(readout("loaded").textContent).toBe("Loaded top.json with tang-nano-4k.cst.");
    const messages = [...panel().querySelectorAll("[data-list=diagnostics] li")];
    expect(messages.length).toBe(1);
    expect(messages[0].classList.contains("warning")).toBe(true);
    expect(messages[0].querySelector("button").textContent).toBe("rtl/top.v:9");
    expect(result.diagnostics[0].path).toBe("rtl/top.v");
    expect(messages[0].querySelector(".build-message").textContent).toBe("the counter is wider than it needs");
    expect(readout("no-diagnostics").hidden).toBe(true);
    // The synthesis programs of the machine are said for a design, whatever became of the build (#391).
    const chain = build().toolchain;
    expect(readout("tools").hidden).toBe(false);
    expect(readout("tools").dataset.state).toBe(chain.ready ? "ready" : "missing");
    if (chain.ready) expect(readout("tools").textContent).toContain("Toolchain: yosys (Yosys ");
    else expect(readout("tools").textContent).toContain("Yosys was not found on this machine: commands that use the open toolchain will fail.");
    // What the design uses of the chip, from the report the manifest names: 24 adders and 2 tables of the 4608 of a
    // GW1NSR-4C, 24 of its 3456 flip-flops.
    const usage = [...panel().querySelectorAll("[data-section=usage] > .build-usage tr")].map((row) => [...row.children].slice(0, 3).map((cell) => cell.textContent));
    expect(panel().querySelector("[data-section=usage]").hidden).toBe(false);
    expect(readout("usage-file").textContent).toBe("usage.json");
    // The command of this project writes no report: those shown were there before, and the section says so.
    expect(result.usage.written).toBe(false);
    expect(readout("usage-age").hidden).toBe(false);
    expect(usage).toEqual([["LUTs", "26 / 4608", "0.6 %"], ["Registers", "24 / 3456", "0.7 %"], ["Block RAMs", "0 / 10", "0 %"], ["PLLs", "0 / 2", "0 %"]]);
    expect(panel().querySelector("[data-list=usage] meter").value).toBe(26);
    expect(panel().querySelectorAll("[data-list=usage] .over").length).toBe(0);
    expect(readout("usage-problem").hidden).toBe(true);
    expect([...panel().querySelectorAll("[data-list=cells] tr")].map((row) => row.textContent)).toEqual(["ALU24", "DFFR24", "GND1", "IBUF2", "LUT12", "OBUF1", "VCC1"]);
    expect(panel().querySelector(".section-summary").textContent).not.toContain("LUT");  // Not of this build: not in the header
    // What place and route says, from the report the manifest names: the clock reaches 198.6 MHz for the 27 asked.
    expect(panel().querySelector("[data-section=timing]").hidden).toBe(false);
    expect(readout("timing-file").textContent).toBe("timing.json");
    expect(readout("timing-age").hidden).toBe(false);
    expect(readout("timing-problem").hidden).toBe(true);
    expect(readout("no-clock").hidden).toBe(true);
    expect([...panel().querySelectorAll("[data-list=clocks] tr")].map((row) => [...row.children].map((cell) => cell.textContent)))
      .toEqual([["clk_IBUF_I_O", "198.6 MHz", "27.00 MHz asked", "met"]]);
    expect(panel().querySelectorAll("[data-list=clocks] .over").length).toBe(0);
    const placed = [...panel().querySelectorAll("[data-list=placed] tr")].map((row) => row.textContent);
    expect(placed).toContain("ALU26 / 3456");
    expect(placed).toContain("DFF24 / 3456");
    expect(placed).toContain("IOB3 / 39");
    expect(placed.some((row) => row.startsWith("BSRAM"))).toBe(false);  // None is used
    expect(panel().querySelector(".section-summary").textContent).not.toContain("MHz");
    panel().scrollIntoView({block: "start"});
    if (window.webFrontCapture) await webFrontCapture.screenshot("build-usage");
    const steps = [...panel().querySelectorAll("[data-list=steps] details")];
    expect(steps.length).toBe(1);
    expect(steps[0].open).toBe(false);  // It succeeded: its output is a click away
    expect(steps[0].querySelector("code").textContent).toBe(first);
    expect(steps[0].querySelector("pre").textContent).toContain("rtl/top.v:9: Warning");
  });

  it("opens the file of a message at its line", async () => {
    const area = document.querySelector("#editor [data-view=text]");
    const selected = () => area.value.slice(area.selectionStart, area.selectionEnd);
    panel().querySelector("[data-list=diagnostics] button").click();
    await until(() => sf().editor.state.path === "rtl/top.v" && !document.getElementById("editor").hidden && area.selectionEnd > area.selectionStart, "the source shown at its line");
    expect(selected()).toBe("    always @(posedge clk)");
    // The Sources tab was showing the changes of the file: the message shows its text, where the line is.
    area.setSelectionRange(0, 0);
    await sf().editor.view("diff");
    expect(sf().editor.state.view).toBe("diff");
    document.getElementById("bench-tab").click();
    panel().querySelector("[data-list=diagnostics] button").click();
    await until(() => sf().editor.state.view === "edit" && area.selectionEnd > area.selectionStart, "the text shown at its line");
    expect(selected()).toBe("    always @(posedge clk)");
    expect(document.getElementById("editor").hidden).toBe(false);
  });

  it("says which resource of the chip a design does not fit in, and what is wrong with a report", async () => {
    const report = await webFront.cppFunction("sf.files.read")("usage.json");
    // A synthesis that needs more tables than the chip has.
    await write("usage.json", JSON.stringify({design: {num_cells_by_type: {LUT4: 5000, DFFE: 100}}}));
    expect((await build().build()).usage.resources[0]).toEqual({name: "luts", used: 5000, available: 4608, over: true});
    const rows = [...panel().querySelectorAll("[data-list=usage] tr")];
    expect(rows[0].classList.contains("over")).toBe(true);
    expect(rows[0].textContent).toContain("does not fit");
    expect(rows[0].querySelector("meter").value).toBe(4608);  // Full, and no more
    expect(rows[1].classList.contains("over")).toBe(false);
    // What is not a report of Yosys: said where the usage would be, and the build stands.
    await write("usage.json", "{}");
    const built = await build().build();
    expect(built.status).toBe("built");
    expect(readout("usage-problem").hidden).toBe(false);
    expect(readout("usage-problem").textContent).toContain("usage.json: Not a report of Yosys stat -json");
    expect(panel().querySelectorAll("[data-list=usage] tr").length).toBe(0);
    expect(panel().querySelector("[data-section=cells]").hidden).toBe(true);
    await write("usage.json", JSON.parse(report).content);
  });

  it("says which clock does not reach the frequency asked of it, and what is wrong with a report of place and route", async () => {
    const report = JSON.parse(await webFront.cppFunction("sf.files.read")("timing.json")).content;
    await write("timing.json", JSON.stringify({fmax: {fast: {achieved: 81.25, constraint: 100}, free: {achieved: 140}}, utilization: {LUT4: {used: 5000, available: 4608}}}));
    const built = await build().build();
    expect(built.timing.clocks.map((clock) => clock.met)).toEqual([false, true]);
    const rows = [...panel().querySelectorAll("[data-list=clocks] tr")];
    expect([...rows[0].children].map((cell) => cell.textContent)).toEqual(["fast", "81.25 MHz", "100.0 MHz asked", "not met"]);
    expect(rows[0].classList.contains("over")).toBe(true);
    expect([...rows[1].children].map((cell) => cell.textContent)).toEqual(["free", "140.0 MHz", "", ""]);
    expect(rows[1].classList.contains("over")).toBe(false);
    expect(panel().querySelector("[data-list=placed] tr").classList.contains("over")).toBe(true);
    expect(readout("timing-age").hidden).toBe(false);
    // A design without a clock, then what is not a report of nextpnr.
    await write("timing.json", JSON.stringify({fmax: {}, utilization: {}}));
    await build().build();
    expect(readout("no-clock").hidden).toBe(false);
    expect(panel().querySelector("[data-section=placed]").hidden).toBe(true);
    // A build that fails says nothing of a report it did not write: the one of the build before is not its own. (A
    // report it did write is shown: tests/integration/WebBridgeTests.cpp, where a command can write one.)
    const built1 = build().project.manifest.build;
    await outside({...build().project.manifest, declared: undefined, chip: undefined, build: ["exit 1"]});
    await until(() => build().project.manifest.build[0] === "exit 1", "the failing command read");
    const failed = await run();
    expect(failed.status).toBe("failed");
    expect(failed.timing).toBeNull();
    expect(failed.usage).toBeNull();
    expect(panel().querySelector("[data-section=timing]").hidden).toBe(true);
    expect(panel().querySelector("[data-section=usage]").hidden).toBe(true);
    await outside({...build().project.manifest, declared: undefined, chip: undefined, build: built1});
    await until(() => build().project.manifest.build[0] === built1[0], "the command back");
    await write("timing.json", "{}");
    expect((await run()).status).toBe("built");
    expect(readout("timing-problem").textContent).toContain("timing.json: Not a report of nextpnr --report");
    expect(readout("no-clock").hidden).toBe(true);
    await write("timing.json", report);
  });

  it("asks again when the commands change, stops at the one that fails and shows what it printed", async () => {
    const commands = ["echo rtl/top.v:2: ERROR: syntax error", "exit 3", "echo never"];
    expect(readout("stale").hidden).toBe(true);
    await manifest((project) => ({...project, build: commands}));
    // The result shown is of the manifest before: it says so until the project is built again.
    await until(() => !readout("stale").hidden, "the result said to be of the manifest before");
    expect(readout("verdict").dataset.status).toBe("stale");
    expect(panel().querySelector(".section-summary").textContent).toContain("before the manifest changed");
    document.getElementById("bench-tab").click();
    const built = build().build();
    await until(() => approval().open, "the commands shown");
    expect(shown()).toEqual(commands);
    if (window.webFrontCapture) await webFrontCapture.screenshot("build-approval");
    await answer("run");
    const result = await built;
    expect(result.status).toBe("failed");
    expect(result.steps.map((step) => step.exitCode)).toEqual([0, 3]);
    expect(result.manifest).toEqual(build().project.manifest);  // The manifest it was built from: the one of now
    expect(readout("verdict").textContent).toBe("failed");
    expect(readout("verdict").dataset.status).toBe("failed");
    expect(readout("stale").hidden).toBe(true);
    expect(readout("tools").hidden).toBe(false);
    expect(build().toolchain.ready).toBe(result.toolchain.ready);  // Asked again after the build
    expect(readout("commands").textContent).toBe("3 commands");
    const steps = [...panel().querySelectorAll("[data-list=steps] details")];
    expect(steps.map((step) => step.open)).toEqual([false, true]);
    expect(steps[1].querySelector("summary").textContent).toContain("exit 3");
    const messages = [...panel().querySelectorAll("[data-list=diagnostics] li")];
    expect(messages.map((message) => message.classList.contains("error"))).toEqual([true]);
    expect(messages[0].querySelector(".build-message").textContent).toBe("syntax error");
    panel().scrollIntoView({block: "start"});
    if (window.webFrontCapture) await webFrontCapture.screenshot("build");
  });

  it("stops a build that runs: the command it is at is ended, and nothing more runs", async () => {
    // A command that lasts, as a synthesis does, read alike by the command interpreter of Windows and by sh.
    const waits = document.documentElement.dataset.platform === "windows" ? "ping -n 30 127.0.0.1 >nul" : "sleep 30";
    const commands = ["echo before", waits, "echo never"];
    await manifest((project) => ({...project, build: commands}));
    document.getElementById("bench-tab").click();
    const button = panel().querySelector("[data-action=build]");
    await until(() => button.textContent === "Build" && !button.disabled, "the build offered");
    expect(await build().stop()).toBe(false);  // Nothing runs yet
    const built = build().build();
    await answer("run");
    // While the commands run, the button stops them.
    await until(() => build().running && button.textContent === "Stop", "the build running");
    expect(button.disabled).toBe(false);
    expect(button.classList.contains("primary")).toBe(false);
    expect(panel().querySelector(".section-summary").textContent).toBe("building…");
    await new Promise((resolve) => setTimeout(resolve, 700));  // Into the command that lasts
    if (window.webFrontCapture) await webFrontCapture.screenshot("build-stop");
    const asked = performance.now();
    button.click();
    const result = await built;
    expect(performance.now() - asked).toBeLessThan(10000);
    expect(result.status).toBe("stopped");
    expect(result.steps.map((step) => step.stopped)).toEqual([false, true]);
    expect(result.steps[0].exitCode).toBe(0);
    expect(result.loaded).toBeNull();
    expect(readout("verdict").textContent).toBe("stopped");
    expect(readout("verdict").dataset.status).toBe("stopped");
    expect(readout("loaded").textContent).toBe("The build was stopped: nothing was loaded.");
    await until(() => button.textContent === "Build" && !button.disabled, "the build offered again");
    expect(button.classList.contains("primary")).toBe(true);
    expect(build().running).toBe(false);
    expect(await build().stop()).toBe(false);
  });

  it("says what is wrong in a manifest, and offers nothing to run", async () => {
    await manifest((project) => ({...project, formatVersion: 2}));
    await build().refresh();
    expect(readout("error").hidden).toBe(false);
    expect(readout("error").textContent).toContain("siliconforge.json");
    expect(readout("error").textContent).toContain("formatVersion");
    expect(panel().querySelector("[data-action=build]").disabled).toBe(true);
    // Asked all the same, the build is refused: what the build before it showed is no longer shown as its outcome.
    expect(await build().build()).toBeNull();
    expect(build().result).toBeNull();
    expect(panel().querySelector("[data-section=details]").hidden).toBe(true);
    expect(readout("error").textContent).toContain("formatVersion");
  });

  it("is not there for a project that names no command, unless it can be written for Gowin EDA", async () => {
    // A design for a board, with no command: built with the tools of the maker only, it is still exported for them.
    await manifest((project) => ({formatVersion: 1, environment: project.environment, board: project.board}));
    await until(() => readout("commands").textContent === "no command", "the commands gone");  // Saved in the Sources tab: read again without being asked
    expect(panel().hidden).toBe(false);
    expect(panel().querySelector("[data-section=export]").hidden).toBe(false);
    expect(panel().querySelector("[data-action=build]").disabled).toBe(true);
    // A chip without a board has no part to export for: nothing to build, nothing to show.
    await manifest(() => ({formatVersion: 1, environment: "fpga", chip: "gw1nsr-4c"}));
    await until(() => panel().hidden, "the section gone");
    await manifest(() => ({formatVersion: 1, environment: "fpga", board: "tang-nano-4k"}));
    await until(() => !panel().hidden, "the section back");
  });

  it("comes with the commands a manifest gains, without the window being opened again", async () => {
    await manifest((project) => ({...project, build: ["echo built"]}));
    await until(() => !panel().hidden && readout("commands").textContent === "1 command", "the section back");
    expect(panel().querySelector("[data-action=build]").disabled).toBe(false);
    // Written by something else than the Sources tab (a terminal, an agent): read when the Bench tab is shown.
    await outside({formatVersion: 1, environment: "fpga", board: "tang-nano-4k", build: ["echo one", "echo two"]});
    await until(() => readout("commands").textContent === "2 commands", "the commands read again");
  });

  it("keeps the outcome of a build in view when its commands are removed, and says why nothing more is built", async () => {
    const built = build().build();
    await answer("run");
    expect((await built).status).toBe("built");
    expect((await built).loaded).toBeNull();  // The manifest names nothing to load
    // Commands that are shown and not agreed to change nothing of what the build before showed.
    await outside({formatVersion: 1, environment: "fpga", board: "tang-nano-4k", build: ["echo three"]});
    await until(() => !readout("stale").hidden, "the outcome said to be of the manifest before");
    const declined = build().build();
    await answer("cancel");
    expect((await declined).status).toBe("approval");
    expect(build().result.status).toBe("built");
    expect(panel().querySelector("[data-section=details]").hidden).toBe(false);
    await outside({formatVersion: 1, environment: "fpga", board: "tang-nano-4k"});
    await until(() => readout("commands").textContent === "no command", "the commands gone");
    expect(readout("stale").hidden).toBe(false);
    expect(panel().hidden).toBe(false);
    expect(panel().querySelector("[data-section=details]").hidden).toBe(false);
    expect(panel().querySelector("[data-action=build]").disabled).toBe(true);
    expect(readout("commands").textContent).toBe("no command");
    // Asked all the same: refused, and the reason stays in view though the manifest is read again.
    expect(await build().build()).toBeNull();
    expect(panel().hidden).toBe(false);
    expect(readout("error").hidden).toBe(false);
    expect(readout("error").textContent).toContain("names no command");
    await build().refresh();
    expect(readout("error").textContent).toContain("names no command");
    // Another manifest: what was said of the one before is said no more, and there is nothing left to show.
    await outside({formatVersion: 1, environment: "fpga", chip: "gw1nr-9"});
    await until(() => panel().hidden, "the section gone");
  });
});
