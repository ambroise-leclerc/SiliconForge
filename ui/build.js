// Building the project from the window (#346, ADR 0014 decision 7): the commands its manifest names (siliconforge.json)
// are shown before they run the first time, and again whenever they change; their output and the messages of the tools
// that name a place in a source are shown, and a message opens its file at its line in the editor.
import {answerOf, h} from "./dom.js";
import {Prefs} from "./prefs.js";

export const createBuild = (root, host) => {
  const $ = (selector) => root.querySelector(selector);
  const approval = document.getElementById("build-approval");
  const starting = document.getElementById("build-start");
  const exporting = document.getElementById("build-gowin");
  const usageNames = {luts: "LUTs", registers: "Registers", blockRams: "Block RAMs", plls: "PLLs"};
  const prefs = Prefs;
  const approvedKey = "siliconforge.build.approved";  // {root of a project: the commands agreed to for it}

  let project = null;   // What sf.project last said: {file, manifest, problem}
  let reading = 0;      // The last read of the manifest that was asked for: an answer to an earlier one is left aside
  let result = null;    // What the last build that ran answered
  let builtFrom = null; // The manifest it was built from, as text: a result is of that manifest and of no other
  let building = false;
  let programming = false;  // The board is being programmed (sf.program)
  let programmed = null;    // What the last programming answered: {status, steps, manifest, toolchain}
  let running = false;   // The commands are running in the application: the build can be asked to stop
  let stopping = false;  // It was asked to: the command it is at is being ended
  let asked = 0;         // The requests to build made of the application: a stop is for the one it was asked of
  let templates = [];   // What a design can be started for, in a project without a manifest: [{board, name, chip, files}]
  let chain = null;     // The synthesis programs of the machine (sf.toolchain): {ready, problem, tools: [{name, found, version}]}
  let offered = null;   // The chip of the window the board offered first was chosen for
  let chosen = false;   // The person chose a board: it is no longer changed with the chip of the window
  let started = null;   // What the last start created and kept: {board, created, kept}
  let failure = "";     // Why the last build could not be asked for; kept until the next build or another manifest
  let exported = "";    // What the last export for Gowin EDA wrote
  let unread = "";      // Why the manifest could not be read

  // The commands the person agreed to run, as they were shown, for each project: asked again when the manifest of the
  // project names others, and for another project whatever its commands. Without the place of the project, the
  // agreement lasts as long as the page.
  let agreed = null;
  const kept = () => { try { return JSON.parse(prefs.get(approvedKey) ?? "{}") ?? {}; } catch { return {}; } };
  const approved = () => (project?.root ? kept()[project.root] ?? null : agreed);
  const approve = (commands) => {
    agreed = commands;
    if (!project?.root) return;
    const all = kept();
    if (commands) all[project.root] = commands; else delete all[project.root];
    prefs.set(approvedKey, JSON.stringify(all));
  };
  // The commands that program the board are agreed to by themselves: the agreement to build is not one to write in a
  // chip. Kept as the other is, for each project.
  const programKey = "siliconforge.program.approved";
  let agreedProgram = null;
  const keptPrograms = () => { try { return JSON.parse(prefs.get(programKey) ?? "{}") ?? {}; } catch { return {}; } };
  const approvedProgram = () => (project?.root ? keptPrograms()[project.root] ?? null : agreedProgram);
  const approveProgram = (commands) => {
    agreedProgram = commands;
    if (!project?.root) return;
    const all = keptPrograms();
    all[project.root] = commands;
    prefs.set(programKey, JSON.stringify(all));
  };
  /** What a command did, as a line that opens on what it printed; the one that did not end well is open. */
  const stepElement = (step) => {
    const ended = !step.started ? "could not be started" : step.timedOut ? "ended at its time limit" : step.stopped ? "stopped" : `exit ${step.exitCode}`;
    const ok = step.started && !step.timedOut && !step.stopped && step.exitCode === 0;
    return h("details", {class: `build-step ${ok ? "ok" : "failed"}`, open: !ok},
      h("summary", {}, h("code", {}, step.command), " ", h("span", {class: "muted"}, `${ended} · ${step.seconds.toFixed(1)} s`)),
      h("pre", {}, step.output + (step.truncated ? "\n[the rest of the output was not kept]" : "")));
  };

  function render() {
    const manifest = project?.manifest ?? null;
    const commands = manifest?.build ?? [];
    const loads = manifest?.declared && !project?.problem ? manifest.program ?? [] : [];  // What programs the board
    // The section is there for a project that says how it is built, on a session that may run commands.
    // ...and stays while it has something to say: the outcome of a build whose commands were since removed, or why a
    // build was refused.
    // A project without a manifest is offered a design to start, when the chip of the window is an FPGA.
    const offer = Boolean(project && !project.problem && manifest && !manifest.declared && templates.length && host.fpga?.());
    root.hidden = !host.canBuild() || !project || !(project.problem || (manifest?.declared && commands.length) || result || failure || unread || offer || exportable() || loads.length || programmed);
    if (root.hidden) return;
    $("[data-section=start]").hidden = !offer;
    // A design for a board whose chip Gowin makes is also written as a project for its tools (#301): the section is
    // there for it even when the manifest names no command, for a project that is built with those tools only.
    $("[data-section=export]").hidden = !exportable();
    $("[data-readout=exported]").textContent = exported;
    // The synthesis programs of the machine, said before a build is tried: for a design, built or to be started.
    const tools = $("[data-readout=tools]");
    const design = offer || manifest?.environment === "fpga";
    tools.hidden = !(design && chain);
    if (!tools.hidden) {
      const found = chain.tools.filter((tool) => tool.found), absent = chain.tools.filter((tool) => !tool.found);
      // "Yosys 0.72+141 (git sha1 …)" is said as "Yosys 0.72+141".
      const named = (tool) => (tool.version ? `${tool.name} (${tool.version.split(" (")[0]})` : tool.name);
      tools.dataset.state = chain.ready ? "ready" : "missing";
      tools.textContent = [
        chain.ready ? `Toolchain: ${found.map(named).join(", ")}.`
          // The commands of a manifest are its own: only those of the open toolchain need it.
          : "Yosys was not found on this machine: commands that use the open toolchain will fail. Install OSS CAD Suite, or name an unpacked one with SILICONFORGE_OSS_CAD_SUITE.",
        // Every program that is missing is named, Yosys aside when it was just said: the others are needed to go to
        // the bitstream, and are best installed with it.
        ((others) => (others.length ? `${chain.ready ? "Not" : "Also not"} on this machine: ${others.map((tool) => tool.name).join(", ")}.` : ""))(
          absent.filter((tool) => chain.ready || !tool.needed)),
        !chain.ready && found.length ? `Found: ${found.map(named).join(", ")}.` : "",
        chain.problem ?? "",
      ].filter(Boolean).join(" ");
    }
    if (offer) {
      const select = $("[data-select=board]");
      if (select.options.length !== templates.length) select.replaceChildren(...templates.map((template) => new Option(template.name, template.board)));
      // The board that carries the chip of the window comes first to hand, and follows that chip until the person
      // chooses a board.
      const chip = host.chip?.() ?? null;
      if (!chosen && chip !== offered) {
        offered = chip;
        const mine = templates.find((template) => template.chip === chip);
        if (mine) select.value = mine.board;
      }
    }
    // What a start created, and what it found there and kept: the design is then not all the one that was shown.
    const said = $("[data-readout=started]");
    said.hidden = !started;
    if (started) {
      said.textContent = [started.created.length ? `Created: ${started.created.join(", ")}.` : "Nothing was created.",
                          started.kept.length ? `Already there and kept as ${started.kept.length > 1 ? "they were" : "it was"}: ${started.kept.join(", ")}.` : ""].filter(Boolean).join(" ");
      said.dataset.kept = String(started.kept.length);
    }
    const button = $("[data-action=build]");
    // While its commands run, the button stops the build: a synthesis may last minutes. The board is not programmed
    // while the project is built, nor the project built while the board is programmed.
    const stops = building && running;
    button.disabled = building ? !running || stopping : programming || Boolean(project.problem) || commands.length === 0;
    button.textContent = building ? (stopping ? "Stopping…" : running ? "Stop" : "Building…") : "Build";
    button.title = stops ? "Stop the build: the command that runs is ended, and those after it do not run"
      : "Run the commands of the manifest of the project, then load what it names";
    button.classList.toggle("primary", !stops);
    // Putting what was built in the real chip (#301), for a manifest that says how: asked for and stopped as a build.
    const loader = $("[data-action=program]");
    loader.hidden = loads.length === 0 && !programming;
    loader.disabled = programming ? !running || stopping : building;
    loader.textContent = programming ? (stopping ? "Stopping…" : running ? "Stop" : "Programming…") : "Program";
    loader.title = programming && running ? "Stop: the command that runs is ended, and those after it do not run"
      : "Run the commands of the manifest that put what was built in the chip of the board";
    const board = $("[data-section=program]");
    board.hidden = !programmed;
    if (programmed) {
      const verdict = $("[data-readout=program-verdict]");
      verdict.textContent = programmed.status;
      verdict.dataset.status = programmed.stale ? "stale" : programmed.status;
      $("[data-readout=program-said]").textContent = programmed.stale ? "The manifest has changed since: these are the commands it named before." : {
        programmed: "The commands that program the board ended well.",
        failed: "A command that programs the board failed: what it printed says why.",
        stopped: "Programming was stopped.",
      }[programmed.status] ?? "";
      $("[data-list=program-steps]").replaceChildren(...programmed.steps.map(stepElement));
    }
    $("[data-readout=commands]").textContent = project.problem ? "" : !manifest?.declared ? "no manifest" : commands.length === 0 ? "no command" : commands.length === 1 ? "1 command" : `${commands.length} commands`;
    const error = $("[data-readout=error]");
    const wrong = project.problem ? `${project.file}${project.problem.path ? ` ${project.problem.path}` : ""}: ${project.problem.message}` : failure || unread;
    error.hidden = !wrong;
    error.textContent = wrong;
    const details = $("[data-section=details]");
    details.hidden = !result;
    let summary = offer ? "no manifest" : "not built yet";
    if (building) summary = stopping ? "stopping…" : "building…";
    else if (result) {
      const errors = result.diagnostics.filter((entry) => entry.severity === "error").length;
      const warnings = result.diagnostics.length - errors;
      const seconds = result.steps.reduce((sum, step) => sum + step.seconds, 0);
      const said = {built: "built", failed: "failed", stopped: "stopped", notLoaded: "built, not loaded"}[result.status] ?? result.status;
      // The manifest was changed since: what is shown is the outcome of the one before, and says so.
      const stale = builtFrom !== JSON.stringify(manifest);
      summary = [said, `${seconds.toFixed(1)} s`, errors ? `${errors} error${errors > 1 ? "s" : ""}` : null, warnings ? `${warnings} warning${warnings > 1 ? "s" : ""}` : null,
                 stale ? "before the manifest changed" : null].filter(Boolean).join(" · ");
      const verdict = $("[data-readout=verdict]");
      verdict.textContent = said;
      verdict.dataset.status = stale ? "stale" : result.status;
      $("[data-readout=stale]").hidden = !stale;
      $("[data-readout=loaded]").textContent = result.loaded
        ? `Loaded ${result.loaded.design ?? result.loaded.firmware}${result.loaded.constraints ? ` with ${result.loaded.constraints}` : ""}.`
        : result.problem ?? (result.status === "failed" ? "Nothing was loaded." : result.status === "stopped" ? "The build was stopped: nothing was loaded." : "");
      // What the design uses of the chip, when the manifest names the report of the synthesis: each resource the chip
      // counts with what it holds, one that does not fit said so; the cells by type a click away.
      const usage = result.usage ?? null;
      $("[data-section=usage]").hidden = !usage;
      if (usage) {
        $("[data-readout=usage-file]").textContent = usage.file;
        $("[data-readout=usage-age]").hidden = usage.written !== false || Boolean(usage.problem);  // Said: it may not be of this design
        const problem = $("[data-readout=usage-problem]");
        problem.hidden = !usage.problem;
        problem.textContent = usage.problem ? `${usage.file}: ${usage.problem}` : "";
        $("[data-list=usage]").replaceChildren(...usage.resources.map((resource) => {
          const known = resource.available !== null;
          const share = known && resource.available > 0 ? 100 * resource.used / resource.available : null;
          const row = h("tr", {class: resource.over ? "over" : ""},
            h("th", {scope: "row"}, usageNames[resource.name] ?? resource.name),
            h("td", {class: "value"}, known ? `${resource.used} / ${resource.available}` : String(resource.used)),
            h("td", {class: "value"}, share === null ? "" : `${resource.used === 0 ? "0" : share.toFixed(share < 10 ? 1 : 0)} %`));
          const bar = h("td", {class: "bar"});
          if (known && resource.available > 0)
            bar.append(h("meter", {min: 0, max: resource.available, value: Math.min(resource.used, resource.available), "aria-label": `${usageNames[resource.name] ?? resource.name} used`}));
          row.append(bar, h("td", {class: "note"}, resource.over ? "does not fit" : ""));
          return row;
        }));
        const cells = Object.entries(usage.cells ?? {}).sort(([a], [b]) => a.localeCompare(b));
        $("[data-section=cells]").hidden = cells.length === 0;
        $("[data-list=cells]").replaceChildren(...cells.map(([type, count]) => h("tr", {}, h("th", {scope: "row"}, type), h("td", {class: "value"}, String(count)))));
        const luts = usage.resources.find((resource) => resource.name === "luts");
        if (luts && !stale && usage.written !== false) summary += luts.available !== null ? ` · ${luts.used} / ${luts.available} LUT` : ` · ${luts.used} LUT`;
      }
      // What place and route says, when the manifest names the report of nextpnr: the frequency each clock reaches
      // against the one asked for, one that does not reach it said so; what the placed design takes a click away.
      const timing = result.timing ?? null;
      $("[data-section=timing]").hidden = !timing;
      if (timing) {
        const mhz = (value) => `${value.toFixed(value < 100 ? 2 : 1)} MHz`;
        $("[data-readout=timing-file]").textContent = timing.file;
        $("[data-readout=timing-age]").hidden = timing.written !== false || Boolean(timing.problem);
        const problem = $("[data-readout=timing-problem]");
        problem.hidden = !timing.problem;
        problem.textContent = timing.problem ? `${timing.file}: ${timing.problem}` : "";
        $("[data-readout=no-clock]").hidden = Boolean(timing.problem) || timing.clocks.length > 0;
        $("[data-list=clocks]").replaceChildren(...timing.clocks.map((clock) => h("tr", {class: clock.met ? "" : "over"},
          h("th", {scope: "row"}, clock.name),
          h("td", {class: "value"}, mhz(clock.achieved)),
          h("td", {class: "value"}, clock.constraint === null ? "" : `${mhz(clock.constraint)} asked`),
          h("td", {class: "note"}, clock.constraint === null ? "" : clock.met ? "met" : "not met"))));
        $("[data-section=placed]").hidden = timing.placed.length === 0;
        $("[data-list=placed]").replaceChildren(...timing.placed.map((resource) => h("tr", {class: resource.over ? "over" : ""},
          h("th", {scope: "row"}, resource.name),
          h("td", {class: "value"}, resource.available === null ? String(resource.used) : `${resource.used} / ${resource.available}`))));
        // The header says the clock that is closest to what was asked of it, or the slowest one.
        const tightest = [...timing.clocks].sort((a, b) => (a.constraint === null ? Infinity : a.achieved / a.constraint) - (b.constraint === null ? Infinity : b.achieved / b.constraint) || a.achieved - b.achieved)[0];
        if (tightest && !stale && timing.written !== false) summary += ` · ${mhz(tightest.achieved)}${tightest.met ? "" : " (not met)"}`;
      }
      // The messages of the tools: one that names a file opens it at its line.
      $("[data-list=diagnostics]").replaceChildren(...result.diagnostics.map((entry) => {
        const place = entry.file ? `${entry.file}${entry.line ? `:${entry.line}` : ""}${entry.column ? `:${entry.column}` : ""}` : "";
        const item = h("li", {class: `build-diagnostic ${entry.severity}`}, h("span", {class: "build-severity"}, entry.severity));
        if (place && entry.path) {  // A file of the project: the editor opens it by its path from the project
          const link = h("button", {type: "button", class: "link", title: "Open the file at this line in the editor"}, place);
          link.addEventListener("click", () => host.reveal?.(entry.path, entry.line));
          item.append(" ", link);
        } else if (place) {  // A file of the tool, outside the project: named, with nothing to open
          item.append(" ", h("span", {class: "build-place"}, place));
        }
        item.append(" ", h("span", {class: "build-message"}, entry.message));
        return item;
      }));
      $("[data-readout=no-diagnostics]").hidden = result.diagnostics.length > 0;
      // What each command printed, the one that failed open.
      $("[data-list=steps]").replaceChildren(...result.steps.map(stepElement));
    }
    host.summarize?.(summary);
  }

  /** Reads the manifest of the project again: the editor, the agent or the terminal may have changed it. */
  async function refresh() {
    if (!host.canBuild()) { project = null; render(); return null; }
    // Asked for when the manifest is saved, when the tab is shown, when the window is come back to: two reads may
    // cross, and only the answer to the last one asked for says what the project is.
    const mine = ++reading;
    try {
      const read = JSON.parse(await host.call("sf.project"));
      if (mine !== reading) return project;
      // The boards a design is started for: offered to a project without a manifest, and those a project is written
      // for Gowin EDA for.
      if (templates.length === 0 && read.manifest) templates = JSON.parse(await host.call("sf.project.templates"));
      if (mine !== reading) return project;
      // Asked once, when there is a design to speak of (it runs Yosys to know its version), then again when Refresh is
      // pressed and after each build. A microcontroller project is not asked.
      if (chain === null && (read.manifest?.environment === "fpga" || host.fpga?.())) await tools();
      if (mine !== reading) return project;
      if (JSON.stringify(read.manifest ?? null) !== JSON.stringify(project?.manifest ?? null)) failure = "";  // It was said of the manifest before
      // What a programming said is of its commands: with others, or none, it is said no more.
      if (JSON.stringify(read.manifest?.program ?? []) !== JSON.stringify(project?.manifest?.program ?? [])) programmed = null;
      project = read;
      unread = "";
    } catch (error) {
      if (mine !== reading) return project;
      unread = error.message ?? String(error);
      if (!project) project = {file: "siliconforge.json", manifest: null, problem: null};
    }
    render();
    return project;
  }

  /** Looks for the synthesis programs of the machine again. */
  async function tools() {
    try {
      chain = JSON.parse(await host.call("sf.toolchain"));
    } catch {
      chain = null;  // Not said: the build will say what it could not run
    }
    return chain;
  }

  /** Shows the commands and resolves to whether the person agreed to run them. */
  function ask(commands) {
    approval.querySelector("[data-list=commands]").replaceChildren(...commands.map((command) => h("li", {}, h("code", {}, command))));
    return answerOf(approval).then((answer) => answer === "run");
  }

  /** Builds the project: asks before commands the person has not agreed to yet, runs them, shows what they said. */
  async function build() {
    if (building) return result;
    building = true;
    failure = "";
    render();
    try {
      await refresh();  // The project as it is now: its place names the agreement
      /** Asks the application to build with the commands agreed to; while it answers, the build can be stopped. */
      const run = async (commands) => {
        running = true;
        ++asked;
        render();
        try { return JSON.parse(await host.call("sf.build", JSON.stringify({approve: commands}))); }
        finally { running = false; stopping = false; render(); }
      };
      let answer = await run(approved());
      // The commands are not those agreed to (or none were): shown, and run only with a yes. Asked again if the manifest
      // changes meanwhile.
      while (answer.status === "approval") {
        if (!(await ask(answer.commands))) return answer;  // Nothing ran: what the build before showed stays
        approve(answer.commands);
        answer = await run(answer.commands);
      }
      builtFrom = JSON.stringify(answer.manifest ?? null);  // The manifest the bridge read to run them, not one read since
      result = answer;
      host.diagnosed?.(answer.diagnostics);  // The editor marks the lines they name, in place of those of the build before
    } catch (error) {
      // Nothing was built: what an earlier build showed is not the outcome of this one.
      result = null;
      failure = error.message ?? String(error);
    } finally {
      // The build is not over until what it leaves is read: another one started meanwhile would mix its outcome with
      // this one's.
      await tools();    // What the build found may have been installed, or removed, since the section was drawn
      await refresh();  // The manifest as it is now: changed while the commands ran, the result says it is of the one before
      building = false;
      render();
    }
    return result;
  }

  /**
   * Programs the board (#301): asks before commands the person has not agreed to yet, runs them, and shows what they
   * printed. Resolves to the answer of sf.program ({status: "programmed", "failed" or "stopped", steps}), to {status:
   * "approval", commands} when the person did not agree, to null when it was refused.
   */
  async function program() {
    if (building || programming) return programmed;
    programming = true;
    failure = "";
    render();
    try {
      await refresh();
      const run = async (commands) => {
        running = true;
        ++asked;
        render();
        try { return JSON.parse(await host.call("sf.program", JSON.stringify({approve: commands}))); }
        finally { running = false; stopping = false; render(); }
      };
      let answer = await run(approvedProgram());
      while (answer.status === "approval") {
        if (!(await ask(answer.commands))) return answer;  // Nothing ran
        approveProgram(answer.commands);
        answer = await run(answer.commands);
      }
      // The manifest was changed while the commands ran: what they did is said, as that of the commands it named before.
      await refresh();
      const now = JSON.stringify(project?.manifest?.program ?? []);
      programmed = {...answer, stale: JSON.stringify(answer.manifest?.program ?? []) !== now};
    } catch (error) {
      programmed = null;
      failure = error.message ?? String(error);
    } finally {
      programming = false;
      render();
    }
    return programmed;
  }

  /**
   * Stops the build that runs: the command it is at is ended, with what it started, and those after it do not run. The
   * build then answers "stopped". Resolves to whether a build was running in the application.
   */
  async function stop() {
    if (!running || stopping) return false;
    stopping = true;
    render();
    try {
      // Asked again until the application has the build: it may not have reached it yet (its worker is busy), and
      // the request would be lost. The build that ends meanwhile needs no stopping, and one asked for after it (the
      // same commands, once agreed to) is not the one that was stopped.
      const mine = asked;
      while (running && asked === mine) {
        if (JSON.parse(await host.call("sf.build.stop")).stopping) return true;
        await new Promise((resolve) => setTimeout(resolve, 100));
      }
      return false;
    } catch (error) {
      stopping = false;
      failure = error.message ?? String(error);
      render();
      return false;
    }
  }

  /**
   * Starts a design for a board in a project without a manifest: shows the files that will be created, and creates
   * them with a yes. Resolves to {board, created, kept}, to null when the person did not agree.
   */
  async function start(board = $("[data-select=board]").value, language = $("[data-select=language]").value) {
    const template = templates.find((entry) => entry.board === board);
    if (!template) throw new Error(`No design is started for the board ${board}`);
    const files = template.languages?.[language];
    if (!files) throw new Error(`No design is started in ${language}`);
    starting.querySelector("[data-list=files]").replaceChildren(...files.map((file) => h("li", {}, h("code", {}, file))));
    // VHDL is built through GHDL, which the OSS CAD Suite does not have on every system: said before the design is
    // started, with where to get it, when the machine was looked at and has none.
    const vhdl = language === "vhdl";
    starting.querySelector("[data-readout=needs]").textContent = vhdl
      ? "The design blinks the LED of the board. Building it needs the OSS CAD Suite (Yosys, nextpnr, Apicula) and GHDL."
      : "The design blinks the LED of the board. Building it needs the OSS CAD Suite (Yosys, nextpnr, Apicula).";
    const missing = starting.querySelector("[data-readout=missing]");
    const absent = vhdl && chain?.tools.some((tool) => tool.name === "ghdl" && !tool.found);
    missing.hidden = !absent;
    missing.textContent = absent ? `GHDL was not found on this machine: the design is created, and its build fails until GHDL is there. The OSS CAD Suite for Windows does not have it: unpack a release of github.com/ghdl/ghdl and put it in the PATH, or name its folder with ${chain.ghdlVariable}.` : "";
    if (await answerOf(starting) !== "create") return null;
    failure = "";
    started = null;
    let refused = "";
    try {
      started = JSON.parse(await host.call("sf.project.start", vhdl ? JSON.stringify({board, language}) : board));
    } catch (error) {
      refused = error.message ?? String(error);
    }
    await refresh();
    // Why it was refused stays said, even when the manifest read now is another one (one that came meanwhile): the
    // refusal names the files that were written before it.
    if (refused) { failure = refused; render(); }
    host.started?.(started);
    return started;
  }

  /** Whether the project is one that is written for Gowin EDA: an FPGA project for a board a design is started for. */
  function exportable() {
    const manifest = project?.manifest ?? null;
    return Boolean(manifest?.declared && !project.problem && manifest.environment === "fpga" && templates.some((template) => template.board === manifest.board));
  }

  /**
   * Writes the project as one for Gowin EDA (#301): shows the files that will be written, what the project leaves out
   * and what is wrong with its pins, and writes them with a yes. Resolves to what sf.project.gowin.write answers
   * ({written, unchanged, project, left, problems}), to null when the person did not agree.
   */
  async function exportGowin() {
    failure = "";
    exported = "";
    const given = JSON.parse(await host.call("sf.project.gowin"));
    const files = [given.project, given.timing].filter(Boolean);
    // A file that is there with another text may be one the person wrote: said before it is replaced.
    const said = {new: "", same: " (there already, unchanged)", replaces: " (replaces the file that is there)"};
    exporting.querySelector("[data-list=files]").replaceChildren(
      ...files.map((file) => h("li", {"data-state": file.state}, h("code", {}, file.path), said[file.state] ?? "")));
    const replaced = files.filter((file) => file.state === "replaces");
    const warning = exporting.querySelector("[data-readout=replaces]");
    warning.hidden = replaced.length === 0;
    warning.textContent = replaced.length ? `${replaced.map((file) => file.path).join(" and ")} ${replaced.length > 1 ? "are" : "is"} there with another text, and will be lost.` : "";
    exporting.querySelector("button[value=write]").textContent = replaced.length ? "Replace" : "Write";
    exporting.querySelector("[data-readout=device]").textContent =
      `For the ${given.device.series} (${given.device.partNumber}). The project lists ${given.files.join(", ")}.`
      + (given.clocks.length ? ` Clock${given.clocks.length > 1 ? "s" : ""}: ${given.clocks.map((clock) => `${clock.port} at ${clock.hz / 1e6} MHz`).join(", ")}.` : "");
    // The project file does not say the top module: Gowin EDA finds it when the sources hold one, and is told otherwise.
    const top = exporting.querySelector("[data-readout=top]");
    top.hidden = !given.top;
    top.textContent = given.top ? `Top module: ${given.top}. The project file does not name it: when the sources hold several, set it in the configuration of the project in Gowin EDA (Synthesize, Top Module/Entity).` : "";
    const left = exporting.querySelector("[data-readout=left]");
    left.hidden = given.left.length === 0;
    left.textContent = given.left.length ? `Left out, Gowin EDA has no kind for ${given.left.length > 1 ? "them" : "it"}: ${given.left.join(", ")}.` : "";
    const problems = exporting.querySelector("[data-list=problems]");
    problems.hidden = given.problems.length === 0;
    problems.replaceChildren(...given.problems.map((problem) => h("li", {class: "error"},
      `${problem.file}${problem.line ? `, line ${problem.line}` : ""}: ${problem.message}`)));
    render();
    if (await answerOf(exporting) !== "write") return null;
    // What is written is what was shown: a project, or a file, that changed meanwhile is refused, and looked at again.
    const done = JSON.parse(await host.call("sf.project.gowin.write", JSON.stringify({project: given.project, timing: given.timing, left: given.left, problems: given.problems})));
    exported = done.written.length ? `Written: ${done.written.join(", ")}. Open ${done.project} in Gowin EDA.` : `${done.project} is up to date.`;
    render();
    return done;
  }

  root.addEventListener("change", (event) => { if (event.target.matches("[data-select=board]")) chosen = true; });
  root.addEventListener("click", (event) => {
    if (event.target.closest("[data-action=start]")) start().catch((error) => { failure = error.message ?? String(error); render(); });
    else if (event.target.closest("[data-action=build]")) { if (running) stop(); else build(); }
    else if (event.target.closest("[data-action=program]")) { if (running) stop(); else program(); }
    else if (event.target.closest("[data-action=export-gowin]")) exportGowin().catch((error) => { failure = error.message ?? String(error); render(); });
    else if (event.target.closest("[data-action=build-refresh]")) tools().then(refresh);
  });

  return {
    /** Reads the manifest again; resolves to {file, manifest, problem}, null in a session that cannot build. */
    refresh,
    /**
     * Builds the project; resolves to the answer of sf.build ({status, steps, diagnostics, loaded, problem}), to
     * {status: "approval", commands} when the person did not agree to run them, to null when the build was refused.
     */
    build,
    get project() { return project; },
    /** What the last build that ran answered; null before any, and after one that was refused. */
    get result() { return result; },
    get building() { return building; },
    /** Whether the commands are running in the application, and the build can be stopped. */
    get running() { return running; },
    /** Stops the build that runs; resolves to whether one was running. */
    stop,
    /** Programs the board with the commands of the manifest, once agreed to; see program(). */
    program,
    get programming() { return programming; },
    /** What the last programming answered; null before any, and after one that was refused. */
    get programmed() { return programmed; },
    /** The dialog that shows the commands before they run. */
    approval,
    /** Writes the project as one for Gowin EDA, with a yes; see exportGowin(). */
    exportGowin,
    /** The dialog that shows what is written for Gowin EDA. */
    exporting,
    /** The synthesis programs of the machine, as sf.toolchain last said them; null before it was asked. */
    get toolchain() { return chain; },
    /** What a design can be started for in a project without a manifest: [{board, name, chip, files}]. */
    get templates() { return templates; },
    /** Starts a design for a board, in a language ("verilog" or "vhdl"): those chosen in the section by default; see start(). */
    start,
    /** What the last start created and kept: {board, created, kept}, or null. */
    get started() { return started; },
    /** The dialog that shows the files a started design creates. */
    starting,
    /** Draws the section again: what it offers depends on the chip of the window. */
    update() {
      render();
      // The chip became an FPGA: the synthesis programs are now worth looking for.
      if (chain === null && host.canBuild() && host.fpga?.()) tools().then(render);
    },
    /** Forgets the commands agreed to: the next build shows them again. */
    forget: () => approve(null),
  };
};
