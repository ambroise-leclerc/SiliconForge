// SiliconForge web interface. The C++ side (apps/siliconforge/WebBridge.hpp) pushes the state of the MCU and of the
// components of its circuit about 30 times per second through siliconForge.onState(json) and exposes the controls as
// sf.* C++ functions. The circuit is computed in C++ (ADR 0005): this page draws it and forwards the interactions.
//
// window.siliconForge is also the automation API used by UI tests (tests/ui): it can drive the firmware like a user,
// and wait for serial output or pin states in simulated time.
//
// This file is the root of the page (#310): index.html loads it as a module, and every other file of ui/ is a module it
// imports, directly or not. What a file offers is what it exports; nothing is a global of the window but
// window.siliconForge, and window.SiliconForge, the contract of the drawings of components and boards (ui/breadboard.js),
// which are loaded by their name as the circuit needs them.
import {createAgent} from "./agent.js";
import {Architectures} from "./architectures.js";
import {Avr} from "./avr-disasm.js";  // Registers the AVR views of a processor with Architectures
import {createBench} from "./bench.js";
import {createBreadboardView} from "./breadboard.js";
import {createBuild} from "./build.js";
import {Camera} from "./camera.js";
import {createCatalog} from "./catalog.js";
import {createCircuitEditor} from "./circuit-editor.js";
import {createCircuitFiles} from "./circuit-files.js";
import {createDebug} from "./debug.js";
import {createDesignSignals} from "./design-signals.js";
import {createDevices} from "./devices.js";
import {createDiagnostics} from "./diagnostics.js";
import {createEditor} from "./editor.js";
import {Environments} from "./environments.js";
import {createExamples} from "./examples.js";
import {createInspector} from "./inspector.js";
import {createInstruments} from "./instruments.js";
import {createLayout} from "./layout.js";
import {createMenu} from "./menu.js";
import {PaletteSearch} from "./palette-search.js";
import {createPinoutView} from "./pinout.js";
import {Prefs} from "./prefs.js";
import {Registry} from "./registry.js";
import {createShortcuts} from "./shortcuts.js";
import "./supports.js";  // window.SiliconForge.supports, for the drawings of boards
import {createTerminal} from "./terminal.js";
import {createWindows} from "./views.js";

(() => {
  const call = (name, ...args) => webFront.cppFunction(name)(...args);
  const $ = (id) => document.getElementById(id);
  const prefs = Prefs;
  const environments = Environments;  // What differs between a microcontroller and an FPGA (ui/environments.js)
  /** The key of a preference of the layout: what is shown where is kept for each environment (#313). */
  const layoutKey = (name, environment) => environments.key(`siliconforge.${name}`, environment);
  /** `apply(text)` is given a preference of the layout that arrives from the application, when it is the one of the environment shown. */
  const onLayoutRestore = (name, apply) => {
    for (const id of environments.ids) {
      const key = layoutKey(name, id);
      prefs.onRestore(key, (text) => { if (key === layoutKey(name)) apply(text); });
    }
  };
  const eol = {"": "", "\\n": "\n", "\\r": "\r", "\\r\\n": "\r\n"};
  const pinState = {low: 0, high: 1, floating: 2};

  let state = null;
  let serial = "";
  let previousRegisters = new Map();
  let lastRate = null;  // Cycles and wall time of the last speed measurement
  let circuit = null;  // The circuit the chip is plugged in (sf.circuit()), null for a bare board
  let catalog = null;  // The promise of the component catalog (sf.catalog()), fetched once
  let instruments = null;
  let projectBuild = null;   // Building the project from its manifest (ui/build.js, #346)
  let shownChip;             // The chip the Build section was last drawn for
  let designSignals = null;  // The signals of the design of an FPGA, as a device of the bench (ui/design-signals.js, #347)
  let devices = null;
  let bench = null;
  let terminal = null;
  let editor = null;
  let circuitFiles = null;  // New, save, export, drafts and the starters of an empty board (ui/circuit-files.js)
  let side = null;
  let debug = null;
  let windowViews = null;
  const told = {channels: [], channelName: "", settings: null, side: null, edits: [], parts: new Map(), latest: 0, until: 0};  // What the window of the detached instruments tells: its channels, its settings
  let settingsTaken = false;  // In the window of the instruments: the settings of the main window are applied
  let toldSettings = "";
  /** The settings of the instruments of this page, as a session keeps them, without the levels forced on the pins. */
  // The cursors go with the panel from a window to the other, and are not kept by the session.
  const instrumentSettings = () => { const {instruments: view, devices: shown} = pageSettings(); return {instruments: view, devices: shown, cursors: [...instruments.view.cursors]}; };
  let selectedPins = [];  // The pins on the nets of the selection of the board, which the instruments mark
  const markSelection = (pins) => {
    selectedPins = pins;
    if (windowViews?.isDetached("instruments")) tell("selection", pins); else instruments?.mark(pins);
  };
  /** Tells the other pages of this simulation (sf.tell); nothing where the application has no such relay. */
  const tell = (topic, value) => { call("sf.tell", topic, JSON.stringify({owner: windowViews?.owner ?? "", value: value ?? null})).catch(() => {}); };
  let toldChannels = "";
  /** The detached instruments tell the main window the channels they show, when they change or when it asks. */
  const tellChannels = (always) => {
    const channels = devices?.analyserVisible ? instruments?.channels() ?? [] : [];
    const value = {channels, name: instruments?.view.mode === "scope" ? "Oscilloscope" : "Logic analyser"};
    const text = JSON.stringify(value);
    if (!always && text === toldChannels) return;
    toldChannels = text;
    tell("channels", value);
  };
  /** What the window of the sources had not saved is put back in the files of this one, as it was there. */
  const takeEdits = () => {
    const edits = told.edits;
    told.edits = [];
    if (!edits.length || !editor) return;
    adopting = editor.adopt(edits).then((kept) => {
      if (!kept) return false;
      side.select("editor");
      editor.say("The sources are back with what their window had not saved.");
      return true;
    }).catch((error) => { console.warn(error.message ?? error); return false; });
  };
  let adopting = Promise.resolve(false);  // Whether the last return of the sources brought unsaved text
  let exampleGallery = null;  // The examples as cards, in a dialog (ui/examples.js)
  let askedEdits = null;  // In the window of the sources: hands its edits now, as the answer to the question `id`
  let asking = null;      // In the main window: {id, resolve}, the answer awaited before the window of the sources is closed
  let agent = null;
  let menu = null;  // The application menu of the native window (ui/menu.js)
  let fileRequests = 0;            // sf.chooseFile: the number of the last request
  const filesAwaited = new Map();  // Request -> what resolves it with the file chosen
  const fileLoaders = {};          // Kind -> what loads a File of the kind, as the page does for a file it chose itself
  let wantedTitle = null;  // The title of the window (the document and its state), given once the menu is there
  let layout = null;  // The separators of the work area (ui/layout.js)
  let mode = null;  // What the session may do (sf.mode()): {mode, terminal, agent, maxSpeed, ...}
  const forced = new Map();  // Pin name -> level forced from this page (0, 1)
  let session = null;  // What the session of the service gave back (sf.session.restore): {origin, warnings, page}
  const waiters = new Set();

  let latestRevision = 0;  // The newest circuit revision an edit, an undo or a redo returned
  let probe = null;  // The measure of the cost of the frames being taken (api.renderCost), or null
  const known = (result) => { latestRevision = Math.max(latestRevision, result?.revision ?? 0); return result; };

  const clearSerial = () => { serial = ""; $("serial-output").textContent = ""; };
  /** A call that starts the serial stream again: cleared on its answer, unless a frame of the new stream already did. */
  const restarting = async (...args) => {
    const before = state?.serialRevision;
    await call(...args);
    if (state?.serialRevision === before) clearSerial();
  };

  // Automation API ------------------------------------------------------------------------------------------------
  const api = {
    get state() { return state; },
    get output() { return serial; },
    onState(json) {
      const started = probe ? performance.now() : 0;
      const next = JSON.parse(json);
      if (probe) { probe.cost.parse += performance.now() - started; probe.characters += json.length; }
      if (!state) performance.mark("siliconforge:first-frame");  // The start of the page is measured to here (#310)
      // The stream started again (reset, new firmware, new chip): what a frame sent before left here goes.
      if (state && (state.chipRevision !== next.chipRevision || state.serialRevision !== next.serialRevision)) clearSerial();
      state = next;
      serial += state.serial;
      render(state);
      for (const waiter of [...waiters]) waiter();
    },
    chip: async () => JSON.parse(await call("sf.chip")),
    mcus: () => call("sf.mcus"),
    /** What each chip of the catalogue is (#312): `[{id, name, environment, architecture, package, pins, clockHz}]`, in the order of `mcus()`. */
    targets: async () => JSON.parse(await call("sf.targets")),
    // The functions that load or select something reject with an Error whose `code` is one of the siliconforge.* codes
    // of WebBridge.hpp; for a description the message starts with the JSON path of the fault.
    loadMcu: (text) => call("sf.loadMcu", text),
    /** Configures the FPGA in use: the netlist Yosys wrote (JSON text) and the constraints that place it (.cst text). */
    loadDesign: (name, netlist, constraints) => call("sf.loadDesign", name, netlist, constraints),
    selectMcu: (name) => call("sf.selectMcu", name),
    /** The circuit the chip is plugged in, with the MCU pin of each component; null for a bare board. */
    circuit: async () => JSON.parse(await call("sf.circuit")),
    circuits: () => call("sf.circuits"),
    /** The boards that carry a chip (boards/), for the microcontroller `mcu` (all of them when omitted): [{id, name, description, mcu, mount, size, points, catalog}]. */
    boards: async (mcu = "") => JSON.parse(await call("sf.boards", mcu)),
    /** Chooses a circuit of the application; whatever asked for it (the list, the catalog, the New card), it is noted as opened (#312). */
    selectCircuit: async (name) => { await call("sf.selectCircuit", name); circuitFiles?.noteOpened("circuit", name); },
    loadCircuit: (name, text) => call("sf.loadCircuit", name, text),
    examples: async () => JSON.parse(await call("sf.examples")),
    /** What the circuit of an example looks like, without loading it: {chip, circuit}, as the breadboard view draws them. */
    exampleView: async (id) => JSON.parse(await call("sf.example.view", id)),
    /**
     * The component catalog of the editor, fetched once: {categories: [{id, label, description, subcategories?}],
     * types: [{type, name, description, catalog, terminals, properties, footprint}]}, sorted by category then by name.
     * SiliconForge.components.preview(type, properties, options) draws a type on its catalog.placement.
     */
    catalog: () => (catalog ??= call("sf.catalog").then(JSON.parse).catch((error) => { catalog = null; throw error; })),
    /** Loads a built-in firmware with its circuit and runs it. */
    loadExample: async (id) => {
      await restarting("sf.loadExample", id);
      circuitFiles?.noteOpened("example", id);  // The New card offers it again (#312)
      await watchWithAnalyser(id);
    },
    /** State of a component of the circuit in the last frame: {brightness}, {pressed}, {position, voltage}... */
    component: (id) => state?.components?.[id],
    /** What the user does to a component: setComponent("button-d2", "pressed", 1), ("pot-a0", "position", 0.5). */
    setComponent: (id, name, value) => call("sf.component.set", id, name, Number(value)),
    /** The pixels of a display: {width, height, revision, rgb565 (base64)}, null for another component. */
    screen: async (id) => JSON.parse(await call("sf.screen", id)),
    /**
     * Moves terminals of a component, or of a wire ("wire-3"), to other holes: moveComponent("r-d13", {b: "h20"}).
     * The terminals not named stay. Rejects with siliconforge.invalidPlacement and the rule broken (length, hole taken...).
     */
    moveComponent: (id, holes) => call("sf.component.move", id, JSON.stringify(holes)),
    /**
     * Edits of the circuit, applied and validated in C++ (circuit::apply, ADR 0013), with the undo history of the
     * session: `edit(operation)` resolves to {revision, created} (the ids given to what it added) or rejects with
     * siliconforge.invalidEdit ("<JSON pointer>: <rule>") or siliconforge.unknownComponent; `undo()` and `redo()` resolve
     * to {revision} and do nothing on an empty history; `canUndo` and `canRedo` come from the last frame.
     */
    circuitEditor: {
      edit: async (operation) => {
        const result = known(JSON.parse(await call("sf.circuit.edit", JSON.stringify(operation))));
        dock?.noteOperation(operation);  // The types it added go to the recents of the dock
        return result;
      },
      /**
       * Like edit, but joins the edit that returned `revision` in the history while the circuit is still at that revision
       * (one undo takes both back): a burst of changes of one field of the inspector is one entry of the history.
       */
      amend: async (operation, revision) => known(JSON.parse(await call("sf.circuit.amend", JSON.stringify(operation), Number(revision)))),
      undo: async () => known(JSON.parse(await call("sf.circuit.undo"))),
      redo: async () => known(JSON.parse(await call("sf.circuit.redo"))),
      /** The latest circuit revision the bridge returned or pushed: the board catches up with it. */
      get revision() { return Math.max(latestRevision, state?.circuitRevision ?? 0); },
      get canUndo() { return Boolean(state?.canUndo); },
      get canRedo() { return Boolean(state?.canRedo); },
      /** The ids of the selected parts on the breadboard (":chip" for the chip, which no part id can be). */
      get selection() { return circuitEditor?.selection ?? []; },
      /** The pins of the chip on the nets of the selected parts: what the instruments mark among their channels. */
      get selectionPins() { return circuitEditor?.selectionPins ?? []; },
      /** Selects parts by id (an id, an array, or [] to deselect); returns the selection. */
      select: (ids) => circuitEditor?.select(ids) ?? [],
      /** Removes parts (the selection when no id is given), as one edit that can be undone. */
      remove: (ids) => circuitEditor?.remove(ids),
      /** Duplicates the selection to the first free place on its right, then below; the copy becomes the selection. */
      duplicate: () => circuitEditor?.duplicate(),
      /** Turns the selection, or the ghost being placed, by a quarter turn clockwise. */
      rotate: () => circuitEditor?.rotate(),
      /** The fragment copied in this page (Ctrl+C): {siliconforge: "circuit-fragment", components, wires}; null before. */
      get clipboard() { return circuitEditor?.clipboard ?? null; },
      /** Arms a fragment as a ghost under the pointer, placed by a click; `options.sticky` keeps it armed on Shift+click. */
      arm: (fragment, options) => circuitEditor?.arm(fragment, options),
      disarm: () => circuitEditor?.disarm(),
      /** Whether a ghost is armed under the pointer. */
      get armed() { return circuitEditor?.armed ?? false; },
      /** The entries of the context menu being shown on a part, or null. */
      get contextMenu() { return circuitEditor?.contextMenu ?? null; },
      /** Whether a part is dragged on the board, a dipole stretched, or a ghost carried over it. */
      get dragging() { return circuitEditor?.dragging ?? false; },
      /** Resolves once the board shows the circuit of the last frame (an edit is drawn asynchronously). */
      settled: (timeoutMs = 5000) => api.waitFor((s) => boardRevision === `${s.chipRevision}:${s.circuitRevision}` && pendingRevision === null
                                                         && s.circuitRevision >= latestRevision, timeoutMs),
      /** The active tool of the breadboard: "select" (the default) or "wire". */
      /** New, save, export, drafts and starters (#126): see tests/ui/README.md. */
      get files() { return circuitFiles; },
      get tool() { return circuitEditor?.tool ?? "select"; },
      /** Chooses the tool ("select" or "wire"), as V and W do; returns it. */
      setTool: (name) => circuitEditor?.setTool(name),
      /**
       * The net of a hole ("j24"): {holes, label}, every hole joined to it by the strips and the wires, and what it carries
       * ("D13", "5 V", "GND", or null); null for a hole that is not one.
       */
      net: (hole) => circuitEditor?.net(hole) ?? null,
      /** The inspector of the selection (ui/inspector.js): `visible`, `fields`, `field(name)`, `parse(text)`... */
      get inspector() { return inspector; },
      /** The camera of the board (ui/camera.js, #127): `state`, `set`, `zoomAtScreen`, `fit`, `fitSelection`, `stepIn`, `stepOut`, `reset`, `panBy`. */
      get camera() { return circuitEditor?.camera; },
      /** The dock of the common parts (ui/catalog.js): `tiles`, `recents`, `armed`, `arm(type, properties)`, `element`, `ready`. */
      get dock() { return dock; },
      /** The palette of the whole catalog (ui/palette.js): `open()`, `close()`, `search(text)`, `choose(type, properties)`. */
      get palette() { return dock?.palette; },
      /** The issues of the circuit (ui/diagnostics.js, #128): `diagnostics`, `badges`, `bubble`, `counter`, `open(i)`, `next()`. */
      get diagnostics() { return diagnostics; },
      /** The list of the shortcuts (ui/shortcuts.js, #135): `open()`, `close()`, `isOpen`, `groups`. */
      get shortcuts() { return shortcuts; },
    },
    get instruments() { return instruments; },
    /** The signals of the design of an FPGA (#347): `watch(names)`, `signals()`, `sync()`, `lanes()`, `samples(name)`, `bitsAt(name, s)`, `set`, `view`. */
    get designSignals() { return designSignals; },
    /** Building the project (#346): `refresh()`, `build()`, `project`, `result`, `building`, `approval` (its dialog), `forget()`. */
    get build() { return projectBuild; },
    /**
     * The cost of the frames (#308): `start()` begins a measure, `frames` counts the frames rendered since, `stop()` ends it and returns `{frames, cost, perFrame, size}`,
     * `cost` being the milliseconds spent since `start()` in the reading of the frames (`parse`) and in each consumer
     * (`consumers`), `perFrame` their sum for one frame, and `size` the characters of a frame as the application
     * sent it, on average. Nothing is measured outside a measure.
     */
    renderCost: {
      get consumers() { return consumers.map(([name]) => name); },
      /** The frames rendered since `start()`; 0 outside a measure. */
      get frames() { return probe?.frames ?? 0; },
      start() { probe = {frames: 0, characters: 0, cost: Object.fromEntries([["parse", 0], ...consumers.map(([name]) => [name, 0])])}; },
      stop() {
        const measured = probe ?? {frames: 0, characters: 0, cost: {}};
        probe = null;
        const total = Object.values(measured.cost).reduce((sum, value) => sum + value, 0);
        return {frames: measured.frames, cost: measured.cost, perFrame: measured.frames ? total / measured.frames : 0,
                size: measured.frames ? Math.round(measured.characters / measured.frames) : 0};
      },
    },
    /** The registry of the page (ui/registry.js, #307): `panels` and `commands`, each with `all`, `ids`, `get(id)`, `has(id)` and `register(entry)`. */
    get registry() { return Registry; },
    /**
     * What the modules of the page share with no instance of their own, for the tests: the preferences (ui/prefs.js),
     * the search of the palette (ui/palette-search.js), the camera of the board (ui/camera.js), the views of a
     * processor by architecture (ui/architectures.js) and the AVR disassembler (ui/avr-disasm.js).
     */
    modules: Object.freeze({Prefs, PaletteSearch, Camera, Architectures, Avr}),
    /** The application menu of the native window (ui/menu.js): `installed`, `items`, `ids`, `choose(id)`, `activate(id)`; null until the examples are known. */
    get menu() { return menu; },
    /** The native context menu of the window (ui/menu.js): the id chosen, null when dismissed, undefined without one. */
    get nativeMenus() { return Boolean(menu?.native); },
    /** Gives the native window its title; the menu, which holds the service of the window, may come after the first title. */
    setWindowTitle: (text) => {
      wantedTitle = text;
      menu?.setTitle(text);
    },
    get windowTitle() { return wantedTitle; },
    contextMenu: (entries, x, y) => menu?.contextMenu(entries, x, y),
    /** The separators of the work area (ui/layout.js): `sizes`, `separators`, `set(name, pixels)`, `reset(name?)`. */
    get layout() { return layout; },
    /** The Debug view of the CPU section (ui/debug.js): lines, breakpoints, registers, refresh(). */
    get debug() { return debug; },
    /** The views in a window of their own (ui/views.js): detach(name), attach(name), detached, only, opener. */
    get views() { return windowViews; },
    /** The gallery of the examples (ui/examples.js): `open()`, `close()`, `isOpen`, `shown`. */
    get exampleGallery() { return exampleGallery; },
    /** The question the window of the sources is being asked before it is closed (its id), or null. */
    get sourcesAsked() { return asking?.id ?? null; },
    /** The sections of the Bench tab, by name (agent, bench, build, serial, cpu): `collapsed`, `toggle` (its button), `summarize(text)`, `suggest(collapsed)`. */
    get sections() { return sections; },
    /** The bench devices of the bottom panel: `show([...])`, `visible`, `faceplate(id)`; see ui/devices.js. */
    get devices() { return devices; },
    /** The bench: `list()`, `run(scenarioFile)`, `open(runName)`, the shown `result`; see ui/bench.js. */
    get bench() { return bench; },
    /** The agent terminal: `clients`, `open(id)`, `hangUp()`, `state`; see ui/terminal.js. */
    get terminal() { return terminal; },
    /** The editor of the project sources: `files`, `open(path)`, `save()`, `state`; see ui/editor.js. */
    get editor() { return editor; },
    /** The tabs of the side column: `select("bench" | "terminal" | "editor")`, `selected`. */
    get side() { return side; },
    /**
     * What the session may do, from sf.mode() once connected: `mode` ("workstation" or "saas"), `terminal`, `agent`, and
     * the limits (`maxSpeed`, `jsonLimit`, `firmwareLimit`...; null when there is none). Null before the connection.
     */
    get mode() { return mode; },
    /**
     * The session of the service once its settings are back (null before, and on the workstation): `origin` ("new",
     * "disk" for a session started again from what it saved, "memory" for one whose emulation kept running), and
     * `warnings`, what could not be read back. The settings of the page are saved with the session within a second.
     */
    get session() { return session; },
    /** The settings of the page that the session keeps: instruments, devices shown, pins driven from the page. */
    settings: () => pageSettings(),
    /** Hands the settings of the page to the session now, rather than within a second; resolves once it has them. */
    saveSettings: () => saveSettings(),
    /** The calls of the agent's MCP tools: `entries`, `drives`, `setDrives(bool)`; see ui/agent.js. */
    get agent() { return agent; },
    /** The environments of the page and the one shown: `all`, `current`, `get(id)`, `key(preference)`; see ui/environments.js. */
    get environments() { return environments; },
    /** Takes files as when they are dropped on the window: a circuit, the description of a chip, or what the chip is given. */
    dropFiles: async (files) => { await fileLoaders.dropped?.([...files]); },
    /**
     * Opens a file of a kind ("firmware", "circuit", "mcu") as its entry of the File menu does: in the native window, a
     * dialog of the system, whose file is loaded as one chosen in the page; elsewhere, the file chooser of the page.
     * Resolves with the name of the file loaded, or null when nothing was chosen.
     */
    openFile: async (kind) => {
      const input = {firmware: "firmware-file", circuit: "circuit-file", mcu: "mcu-file"}[kind];
      if (!input) throw new Error(`Unknown kind of file: ${kind}`);
      // Without a native window, the chooser of the page, at once: a browser opens it only within the gesture of the person.
      if (!menu?.native) { $(input).click(); return null; }
      /** What the dialog of the system gave for a kind of file; undefined when the chooser of the page opened instead. */
      const choose = async (wanted) => {
        const request = ++fileRequests;
        const chosen = new Promise((resolve) => filesAwaited.set(request, resolve));
        try {
          await call("sf.chooseFile", wanted, request);
        } catch (error) {
          filesAwaited.delete(request);
          if (error.code !== "siliconforge.notInWindow") throw error;
          $(input).click();  // A browser: its own chooser, which a gesture of the person opens
          return undefined;
        }
        return chosen;
      };
      const refused = (name, problem) => (kind === "firmware" ? showFirmwareError : kind === "circuit" ? showCircuitError : showMcuError)(new Error(`Cannot load ${name}: ${problem}`));
      // An FPGA takes a design where a microcontroller takes a firmware: its netlist, then its constraints, each in its
      // own dialog, since a dialog of the system gives one file. The environment says which files its program is made of.
      const program = environments.current.program;
      if (kind === "firmware" && program.together) {
        const files = [];
        for (const part of program.dialogs) {
          const file = await choose(part);
          if (!file?.name) return null;
          if (file.problem) { refused(file.name, file.problem); return null; }
          files.push(new File([file.bytes], file.name));
        }
        await fileLoaders[program.kind]?.(files);
        return files[0].name;
      }
      const file = await choose(kind);
      if (!file?.name) return null;
      if (file.problem) { refused(file.name, file.problem); return null; }
      await fileLoaders[kind]?.(new File([file.bytes], file.name));
      return file.name;
    },
    /**
     * Writes `text` where the person says, in a dialog of the system that proposes `name` (sf.saveFile). Resolves with
     * the name of the file written, with null when the dialog was dismissed, and with undefined where there is no such
     * dialog (a browser, the service): the page then hands the file its own way.
     */
    saveFile: async (name, text) => {
      if (!menu?.native) return undefined;
      const request = ++fileRequests;
      const saved = new Promise((resolve) => filesAwaited.set(request, resolve));
      try {
        await call("sf.saveFile", request, name, text);
      } catch (error) {
        filesAwaited.delete(request);
        if (error.code === "siliconforge.notInWindow") return undefined;
        throw error;
      }
      const {name: written, problem} = await saved;
      if (problem) throw new Error(`Cannot write ${written}: ${problem}`);
      return written || null;
    },
    /** Called by the application once the file of sf.saveFile is written, or its dialog dismissed. */
    onFileSaved(request, name, problem) {
      const resolve = filesAwaited.get(request);
      filesAwaited.delete(request);
      resolve?.({name, problem});
    },
    /** Called by the application with the file chosen in a dialog of the system (sf.chooseFile). */
    onFileChosen(request, name, bytes, problem) {
      const resolve = filesAwaited.get(request);
      filesAwaited.delete(request);
      resolve?.({name, bytes: new Uint8Array(bytes), problem});
    },
    /** Called by the application with what another page of this simulation tells (sf.tell): a detached view and the main window. */
    onTold(topic, text) {
      let value = null;
      try {
        const message = JSON.parse(text);
        // A main window and its views bear one name: what another main page and its views tell is not for this page.
        if (!message || message.owner !== (windowViews?.owner ?? "")) return;
        value = message.value;
      } catch { return; }
      if (topic === "sources.ask") { askedEdits?.(value); return; }
      if (windowViews?.only === "instruments") {
        if (topic === "channel.hover") instruments?.hover(value);
        else if (topic === "channel.toggle") { if (devices?.analyserVisible) instruments?.toggleChannel(value); tellChannels(true); }
        else if (topic === "channels.ask") tellChannels(true);
        // The pins on the nets of what is selected on the board of the main window.
        else if (topic === "selection") instruments?.mark(value);
        // The settings of the analyser the main window had (channels, time base, trigger): this window goes on from them.
        else if (topic === "settings" && value && typeof value === "object") { applySettings(value); settingsTaken = true; }
      } else if (!windowViews?.only) {
        if (topic === "settings.ask") { if (windowViews?.isDetached("instruments")) { tell("settings", instrumentSettings()); tell("selection", selectedPins); } return; }
        // What the window of the instruments has now: taken back with the panel when that window closes.
        // Heard only by the window that has the view detached: another main page of this simulation has its own panels.
        // The window that has the sources hands its unsaved edits, in parts (sf.tell carries 16 KiB): they come back
        // with the panel when that window closes, however it is closed.
        if (topic === "sources.edits") {
          const theirs = windowViews?.isDetached("side") || windowViews?.isDetached("editor");
          if (!theirs && performance.now() > told.until) return;  // A late part, just after the window closed, still counts
          if (!value || !Number.isInteger(value.index) || !Number.isInteger(value.count) || typeof value.part !== "string") return;
          // Each batch is put together by itself (two may cross), and an older one never replaces a newer one.
          const id = Number(value.id);
          if (!Number.isFinite(id) || id <= told.latest) return;
          if (!told.parts.has(id)) told.parts.set(id, []);
          const list = told.parts.get(id);
          list[value.index] = value.part;
          if (list.filter((part) => typeof part === "string").length !== value.count) return;
          try { told.edits = JSON.parse(list.join("")); } catch { told.edits = []; }
          told.latest = id;
          for (const other of [...told.parts.keys()]) if (other <= id) told.parts.delete(other);
          // The answer to what this window asked before closing that one.
          if (asking && value.answer === asking.id) { asking.resolve(); asking = null; }
          if (!theirs) takeEdits();
          return;
        }
        if (topic === "side.selected") { if (typeof value === "string" && windowViews?.isDetached("side")) told.side = value; return; }
        if (!windowViews?.isDetached("instruments")) return;
        if (topic === "settings" && value && typeof value === "object") { told.settings = value; return; }
        if (topic === "channel.lit") { breadboardView?.board.lightChannel(value); circuitEditor?.lightPinNet(value); }
        else if (topic === "channels" && value && Array.isArray(value.channels)) { told.channels = value.channels; told.channelName = String(value.name ?? ""); }
      }
    },
    /** Called by the application for each call of a tool of the agent (JSON text). */
    onAgent(json) {
      agent?.onActivity(JSON.parse(json));
    },
    run: () => call("sf.run"),
    pause: () => call("sf.pause"),
    step: () => call("sf.step"),
    reset: async () => {
      clearSerial();
      await call("sf.reset");
    },
    setSpeed: (factor) => call("sf.setSpeed", factor),
    send: (text) => call("sf.serialSend", text),
    setPin: (name, level) => call("sf.setPin", name, level === undefined || level === null ? -1 : Number(level)),
    setVoltage: (name, volts) => call("sf.setVoltage", name, volts),
    /** Voltage on a pin in the last frame. */
    voltage: (name) => api.pin(name)?.volts ?? 0,
    load: async (name, bytes) => {
      await restarting("sf.loadFirmware", name, bytes);
    },
    pin: (name) => state?.pins.find((pin) => pin.name === name || pin.label === name),
    /** Resolves when predicate(state) holds on a received frame, rejects after timeoutMs of wall time. */
    waitFor(predicate, timeoutMs = 5000) {
      return new Promise((resolve, reject) => {
        const check = () => {
          if (state && predicate(state)) {
            waiters.delete(check);
            clearTimeout(timer);
            resolve(state);
          }
        };
        const timer = setTimeout(() => {
          waiters.delete(check);
          reject(new Error(`siliconForge.waitFor: timeout after ${timeoutMs} ms`));
        }, timeoutMs);
        waiters.add(check);
        check();
      });
    },
    waitForSerial(text, timeoutMs) { return api.waitFor(() => serial.includes(text), timeoutMs); },
    waitForPin(name, level, timeoutMs) { return api.waitFor(() => api.pin(name)?.state === level, timeoutMs); },
    pinState,
  };
  window.siliconForge = api;
  performance.mark("siliconforge:ready");  // The page can be driven: its modules are loaded and run

  // Rendering -----------------------------------------------------------------------------------------------------
  function formatTime(seconds) {
    return `${seconds.toFixed(6)} s`;
  }

  function renderStatus(s) {
    const status = $("status");
    if (s.running) {
      status.textContent = "running";
      status.dataset.state = "running";
    } else if (s.stop && s.stop !== "budget") {
      // A chip without a processor stops nowhere in a program.
      status.textContent = Number.isFinite(s.pc) ? `stopped: ${s.stop} at ${hex(s.pc, 4)}${s.symbol ? ` (${s.symbol})` : ""}` : `stopped: ${s.stop}`;
      status.dataset.state = "stopped";
    } else {
      status.textContent = "paused";
      status.dataset.state = "paused";
    }
    $("run-label").textContent = s.running ? "Pause" : "Run";
    $("run").dataset.state = s.running ? "running" : "paused";
    // The window is composed for the environment of its chip (composeEnvironment), which then says how things are named.
    environments.show(s.environment ?? "mcu");
    const environment = environments.current;
    $("chip").textContent = environment.chip(s);
    syncMcuSelection(s);
    // What the Build section offers depends on the chip of the window: whether it is an FPGA, and which one.
    if (shownChip !== s.mcuId) {
      shownChip = s.mcuId;
      queueMicrotask(() => projectBuild?.update());
    }
    // A chip that a design configures has no firmware: the same place says its design, and loads one.
    $("firmware").textContent = s.firmware || environment.program.none;
    $("time").textContent = formatTime(s.cycles / s.clockHz);
    $("cycles").textContent = `${s.cycles.toLocaleString()} cycles`;

    const now = performance.now();
    if (!lastRate || s.cycles < lastRate.cycles) {
      lastRate = {cycles: s.cycles, at: now};
    } else if (now - lastRate.at > 500) {
      const ratio = (s.cycles - lastRate.cycles) / s.clockHz / ((now - lastRate.at) / 1000);
      $("rate").textContent = s.running && ratio > 0 ? `×${ratio.toFixed(ratio < 10 ? 2 : 0)} real time` : "";
      lastRate = {cycles: s.cycles, at: now};
    }
  }

  function pinElement(pin, analog) {
    const element = document.createElement("div");
    element.className = "pin";
    element.dataset.pin = pin.name;
    for (const [kind, text] of [["label", pin.label || pin.name], ["port", pin.name], ["mode", ""], ["level", ""]]) {
      const span = document.createElement("span"); span.className = kind; span.textContent = text; element.append(span);
    }
    element.title = "Click to drive this input";
    element.addEventListener("click", (event) => {
      if (event.target.tagName === "INPUT") return;
      cycleInput(pin.name);
    });
    if (analog) {
      const slider = document.createElement("input");
      slider.type = "range";
      slider.min = 0;
      slider.max = 5;
      slider.step = 0.01;
      slider.value = 0;
      slider.title = "Analog voltage";
      slider.addEventListener("input", () => {
        delete pinRows.get(pin.name)?.shown.volts;  // The hand moved it: the next frame says where the pin is
        forced.delete(pin.name);
        api.setVoltage(pin.name, Number(slider.value));
        slider.title = `${Number(slider.value).toFixed(2)} V`;
      });
      element.append(slider);
    }
    return element;
  }

  /** Drives an input pin in turn high, low, then releases it; outputs are left alone. */
  function cycleInput(name) {
    if (api.pin(name)?.output) return;
    const current = forced.get(name);
    const next = current === undefined ? 1 : current === 1 ? 0 : undefined;
    if (next === undefined) forced.delete(name);
    else forced.set(name, next);
    api.setPin(name, next);
  }

  /** Sets the logic analyser of an example that says what to watch: its channels, a single trigger and a time base. */
  async function watchWithAnalyser(id) {
    try {
      const example = (await api.examples()).find((entry) => entry.id === id);
      const wanted = example?.analyser;
      if (!wanted || !instruments) return;
      // The state of the new chip and circuit comes with a later frame: its pins are the ones to look up.
      for (let wait = 0; wait < 60 && state?.firmware !== example.firmware; ++wait) await new Promise((resolve) => setTimeout(resolve, 50));
      const pins = state?.pins;
      if (!pins) return;
      const index = (name) => pins.findIndex((pin) => pin.name === name || pin.label === name);  // "D9" or "PB1"
      const channels = wanted.pins.map(index).filter((i) => i >= 0).sort((a, b) => a - b);
      instruments.set({mode: "logic", auto: false, channels, span: wanted.span, live: true, triggered: null, cursors: [null, null],
                       trigger: {source: index(wanted.trigger), rising: wanted.rising !== false, single: true}});
    } catch (error) {
      console.warn(error.message ?? error);
    }
  }

  // Board views (breadboard, pinout) built from the chip description and the circuit, once a state names them -----
  const viewContext = {
    pin: (name) => api.pin(name),
    cycle: cycleInput,
    forced: (name) => (forced.has(name) ? (forced.get(name) ? "high" : "low") : ""),
    setPin: (name, level) => api.setPin(name, level),
    // While the instruments are in a window of their own, the channels are those that window tells, and what is
    // pointed at or asked on a leg is told to it.
    channels: () => (windowViews?.isDetached("instruments") ? told.channels : devices?.analyserVisible ? instruments?.channels() : []),
    channelName: () => (windowViews?.isDetached("instruments") ? told.channelName : instruments?.view.mode === "scope" ? "Oscilloscope" : "Logic analyser"),
    hoverChannel: (pin) => { if (windowViews?.isDetached("instruments")) tell("channel.hover", pin); else instruments?.hover(pin); },
    toggleChannel: (pin) => {
      if (windowViews?.isDetached("instruments")) tell("channel.toggle", pin);
      else if (devices?.analyserVisible) instruments?.toggleChannel(pin);
    },
    setComponent: (id, name, value) => api.setComponent(id, name, value).catch((error) => console.warn(error.message)),
    screen: (id) => api.screen(id),
    setView: (id, view) => api.circuitEditor.edit({op: "setView", id, view}),
    moveBoard: (at) => api.circuitEditor.edit({op: "setChip", at}),
    reset: () => api.reset(),
  };
  let views = null;
  let circuitEditor = null;  // Selection and gestures on the breadboard (ui/circuit-editor.js), kept across its drawings
  let inspector = null;  // Properties of the selection (ui/inspector.js), driven by the circuit editor
  let dock = null;       // The common parts at the bottom of the breadboard (ui/catalog.js)
  let shortcuts = null;  // The list of the shortcuts, opened by ? (ui/shortcuts.js, #135)
  let diagnostics = null;  // The issues of the circuit, badges and corrections (ui/diagnostics.js, #128)
  let breadboardView = null;
  let rebuild = false;  // The next drawing builds the board again (the chip slid), even for the same chip

  let boardRevision = null;  // Chip and circuit revisions the views were built for
  let boardEpoch = null;  // The circuit loaded or chosen (state.circuitEpoch): an edit of it keeps the probes
  let chipRequest = 0;
  let pendingRevision = null;
  let deferred = 0;  // The timer that draws the board again once a drag of the person has ended (#134)
  let chipRetryAt = 0;
  function renderViews(s) {
    const revision = `${s.chipRevision}:${s.circuitRevision}`;
    const sameChip = boardRevision && boardRevision.split(":")[0] === String(s.chipRevision);
    // An edit that arrives while the person drags (the agent's, another page's) waits for the drag to end: the board is
    // not drawn again under it, and what it then asks is checked by the C++ like any placement.
    if (boardRevision !== revision && circuitEditor?.busy) {
      deferred ||= setTimeout(() => { deferred = 0; renderViews(state); }, 50);
      updateViews(s);
      circuitEditor.update(s);
      return;
    }
    // An edit of the circuit (same chip, same circuit epoch): only the parts that changed are drawn again (ADR 0013).
    if (boardRevision !== revision && pendingRevision !== revision && sameChip && boardEpoch === s.circuitEpoch && breadboardView && circuit && !rebuild) {
      pendingRevision = revision;
      const request = ++chipRequest;
      api.circuit().then((plugged) => {
        if (request !== chipRequest || `${state?.chipRevision}:${state?.circuitRevision}` !== revision || circuitEditor?.busy) return;
        const changed = breadboardView.setCircuit(plugged);
        // The board itself changed (the chip slid): built again on the next frame, for the same chip, so that the pins
        // driven from this page stay driven (the C++ keeps them too).
        if (!changed) { boardRevision = `${s.chipRevision}:stale`; rebuild = true; return; }
        circuit = plugged;
        boardRevision = revision;
        circuitEditor?.refresh(changed, s.circuitRevision);
        diagnostics?.refresh();
        syncCircuitSelection(plugged);
      }).catch((error) => {
        if (request === chipRequest) showCircuitError(error);
      }).finally(() => {
        if (request === chipRequest) pendingRevision = null;
      });
    }
    if (boardRevision !== revision && pendingRevision !== revision && performance.now() >= chipRetryAt) {
      pendingRevision = revision;
      const request = ++chipRequest;
      const chipChanged = !boardRevision || boardRevision.split(":")[0] !== String(s.chipRevision);
      rebuild = false;
      views = [];
      // The C++ keeps the probes through an edit of the circuit (and its undo), not through another circuit or chip.
      if (chipChanged || boardEpoch !== s.circuitEpoch) forced.clear();
      boardEpoch = s.circuitEpoch;
      if (chipChanged) {
        $("digital").replaceChildren();
        $("analog").replaceChildren();
      }
      for (const name of ["breadboard", "pinout"]) {
        const container = $(name);
        container.querySelectorAll(":scope > svg").forEach((svg) => svg.remove());  // Not the icons of the editor
        container.querySelector(".hint").textContent = "Loading chip description…";
        container.querySelector(".hint").hidden = false;
      }
      Promise.all([api.chip(), api.circuit()]).then(([chip, plugged]) => {
        if (request !== chipRequest || `${state?.chipRevision}:${state?.circuitRevision}` !== revision) return;
        circuit = plugged;
        showBoardLed(chip);
        // What the circuit is goes beside the tabs, on demand: a line above the plate went under the tools of the editor.
        const about = !chip ? "" : plugged ? `${plugged.description || plugged.name} Click a chip pin to drive it.`
          : "A bare board: no circuit is plugged for this microcontroller. Click a chip pin to drive it.";
        const hint = $("breadboard").querySelector(".hint");
        hint.textContent = chip ? about : `No package description for ${s.mcu}: see the Pins tab.`;
        hint.hidden = Boolean(chip);
        $("circuit-about").textContent = about;
        $("circuit-info").hidden = !about;
        $("circuit-info").open = false;
        $("pinout").querySelector(".hint").textContent = chip
          ? "Click a port to drive it: released → high → low → released." : `No package description for ${s.mcu}: see the Pins tab.`;
        breadboardView = null;
        if (chip) {
          breadboardView = createBreadboardView($("breadboard"), chip, viewContext, plugged);
          views.push({root: $("breadboard"), view: breadboardView, behind: true});
          if (!circuitEditor) {
            circuitEditor = createCircuitEditor(api);
            circuitEditor.onSelection = markSelection;
            inspector = createInspector(api, circuitEditor);
            circuitEditor.inspector = inspector;
            dock = createCatalog(api, circuitEditor);
            diagnostics = createDiagnostics({api, editor: circuitEditor, camera: circuitEditor.camera});
            shortcuts = createShortcuts({board: () => breadboardView?.board, typing: (event) => event.target.closest?.("input, textarea, select, [contenteditable], .terminal, .editor, .cm-editor, .xterm")});
          }
          circuitEditor.attach(breadboardView.board, s.circuitRevision);
          dock.attach(breadboardView.board);
          diagnostics.attach(breadboardView.board);
          circuitFiles.attach(breadboardView.board, plugged);
          views.push({root: $("pinout"), view: createPinoutView($("pinout"), chip, viewContext), behind: true});
        }
        syncCircuitSelection(plugged);
        boardRevision = revision;
        chipRetryAt = 0;
        showMcuError(null);
        updateViews(state);
      }).catch((error) => {
        if (request !== chipRequest) return;
        chipRetryAt = performance.now() + 1000;
        showMcuError(error);
      }).finally(() => {
        if (request === chipRequest) pendingRevision = null;
      });
    }
    updateViews(s);
    circuitEditor?.update(s);
  }

  /**
   * Gives a frame to the views of the board (#309): the one shown is drawn; one that is not is left behind, and drawn
   * with the frame of the moment when it is shown again (selectView).
   */
  function updateViews(s) {
    for (const entry of views || []) {
      entry.behind = !entry.root.classList.contains("selected");
      if (!entry.behind) entry.view.update(s);
    }
  }

  function syncCircuitSelection(plugged) {
    $("circuit-name").textContent = plugged?.name ?? "";
    circuitFiles.sync(plugged);
  }

  function showShorts(shorts) {
    const banner = $("shorts");
    const text = (shorts ?? []).join(" · ");
    banner.hidden = !text;
    if (banner.textContent !== text) banner.textContent = text;
  }

  function syncMcuSelection(s) {
    const select = $("mcu-select");
    const known = s.mcuId === null ? null : [...select.options].find((option) => !option.dataset.loaded && option.value === s.mcuId);
    let loaded = select.querySelector("option[data-loaded]");
    if (known) {
      loaded?.remove();
      if (select.value !== known.value) select.value = known.value;
    } else {
      if (!loaded) {
        loaded = new Option(`${s.mcu} (loaded)`, "__loaded__");
        loaded.dataset.loaded = "true";
        loaded.disabled = true;
        select.add(loaded);
      }
      const label = `${s.mcu} (loaded)`;
      if (loaded.textContent !== label) loaded.textContent = label;
      if (select.value !== loaded.value) select.value = loaded.value;
    }
    // The list of the chips follows its model: drawn again when what it offers or what is chosen changes.
    const offered = `${select.value}|${[...select.options].map((option) => `${option.value}=${option.textContent}`).join("|")}|${chipTargets.length}`;
    if (offered !== chipsOffered) { chipsOffered = offered; renderChipList(); }
  }
  let chipTargets = [];     // What each chip of the catalogue is (sf.targets), once it is known
  let chipsOffered = null;  // What the list of the chips was last drawn from

  /**
   * The chips of the Project menu (#311): a list in the place of a native selector, by environment, each chip with its
   * name, its package and its pins. The hidden selector stays the model: a row chooses in it, as a tile of New does.
   */
  function renderChipList() {
    const select = $("mcu-select"), list = $("chip-list");
    const options = [...select.options].filter((option) => option.value);
    // The same chips as before: the choice alone moved. The rows stay, and the focus with them.
    const offering = `${options.map((option) => `${option.value}=${option.textContent}`).join("|")}|${chipTargets.length}`;
    if (list.dataset.offering === offering) {
      for (const row of list.querySelectorAll("button[data-chip]")) row.setAttribute("aria-pressed", String(row.dataset.chip === select.value));
      return;
    }
    list.dataset.offering = offering;
    const focused = list.contains(document.activeElement) ? document.activeElement.dataset.chip : null;
    const described = (id) => chipTargets.find((target) => target.id === id) ?? null;
    const rowOf = (option) => {
      const target = option.dataset.loaded ? null : described(option.value);
      const row = document.createElement("button");
      row.type = "button";
      row.className = "chip-choice";
      row.dataset.chip = option.value;
      row.setAttribute("aria-pressed", String(select.value === option.value));
      const name = document.createElement("span");
      name.textContent = target?.name ?? option.textContent;
      row.append(name);
      if (target) {
        const what = document.createElement("small");
        what.textContent = [target.package, `${target.pins} pins`].filter(Boolean).join(" · ");
        row.append(what);
      }
      return row;
    };
    const rows = [];
    const placed = new Set();
    for (const environment of environments.all) {
      const own = options.filter((option) => !option.dataset.loaded && (described(option.value)?.environment ?? environments.all[0].id) === environment.id);
      if (!own.length) continue;
      const heading = document.createElement("span");
      heading.className = "chip-kind";
      heading.textContent = environment.title;
      rows.push(heading, ...own.map(rowOf));
      for (const option of own) placed.add(option);
    }
    // A chip of an environment the page does not know, and the description the person loaded, which is no chip of the catalogue.
    rows.push(...options.filter((option) => !placed.has(option)).map(rowOf));
    list.replaceChildren(...rows);
    // The row that had the focus is made again: the focus goes to the one that stands for the same chip.
    if (focused !== null) (rows.find((row) => row.dataset?.chip === focused) ?? rows.find((row) => row.dataset?.chip))?.focus();
  }

  function showMcuError(error) {
    $("mcu-error").hidden = !error;
    $("mcu-error").textContent = error?.message ?? "";
  }

  function showFirmwareError(error) {
    $("firmware-error").hidden = !error;
    $("firmware-error").textContent = error?.message ?? "";
  }

  function showCircuitError(error) {
    $("circuit-error").hidden = !error;
    $("circuit-error").textContent = error?.message ?? "";
  }

  function applyTheme(theme) {
    document.documentElement.dataset.theme = theme;
  }

  function selectView(name) {
    for (const element of document.querySelectorAll("[data-view]")) {
      const selected = element.dataset.view === name;
      element.classList.toggle("selected", selected);
      if (element.getAttribute("role") === "tab") element.setAttribute("aria-selected", selected);
    }
    if (prefs.get(layoutKey("view")) !== name) prefs.set(layoutKey("view"), name);
    // What was not drawn while it was not shown is drawn now, with the frame of the moment.
    if (!state) return;
    for (const entry of views || []) if (entry.behind && entry.root.dataset.view === name) { entry.view.update(state); entry.behind = false; }
  }

  function renderPins(pins) {
    const digital = $("digital");
    const analog = $("analog");
    if (!digital.childElementCount) {
      const analogLabel = (pin) => /^A\d+$/.test(pin.label);
      const labels = new Intl.Collator(undefined, {numeric: true});
      const order = (a, b) => labels.compare(a.label || a.name, b.label || b.name);
      pinRows.clear();
      const add = (list, analogPin) => (p) => {
        const element = pinElement(p, analogPin);
        list.append(element);
        pinRows.set(p.name, {element, mode: element.querySelector(".mode"), slider: element.querySelector("input[type=range]"), shown: {}});
      };
      pins.filter((p) => !analogLabel(p)).sort(order).forEach(add(digital, false));
      pins.filter(analogLabel).sort(order).forEach(add(analog, true));
    }
    // A frame is read for every pin, and written in the page only where it differs from what the row shows (#309): a
    // frame in which a pin did not move costs it a few comparisons, shown or not.
    for (const pin of pins) {
      const row = pinRows.get(pin.name);
      if (!row) continue;
      const {element, shown} = row;
      const pwm = pin.output && pin.edges >= 2;  // Several edges in one frame: show the average level
      const set = (name, value, write) => { if (shown[name] !== value) { shown[name] = value; write(value); } };
      set("state", pin.state, (value) => { element.dataset.state = value; });
      set("output", pin.output, (value) => { element.dataset.output = value; });
      set("pwm", pwm, (value) => { element.dataset.pwm = value; });
      set("duty", `${(pin.duty * 100).toFixed(1)}%`, (value) => element.style.setProperty("--duty", value));
      set("forced", forced.has(pin.name) ? (forced.get(pin.name) ? "high" : "low") : "", (value) => { element.dataset.forced = value; });
      // The slider follows the pin, except under the hand that moves it: what it then misses is given once it is let go.
      if (row.slider && document.activeElement !== row.slider && !pin.output)
        set("volts", pin.volts, (value) => { row.slider.value = value; row.slider.title = `${value.toFixed(2)} V`; });
      set("mode", pin.output ? (pwm ? `OUT ${Math.round(pin.duty * 100)}%` : "OUT") : pin.pullUp ? "IN pull-up" : "IN", (value) => { row.mode.textContent = value; });
    }
  }
  const pinRows = new Map();  // Name of a pin -> its row of the Pins view, and what it shows

  /** The lamp of the LED of the boards of the chip, when its description names one (showBoardLed). */
  function renderLamp(pins) {
    const led = boardLed && pins.find((pin) => pin.name === boardLed.port);
    if (led) $("led-l").querySelector(".lamp").style.setProperty("--level", led.output ? led.duty : 0);
  }

  /**
   * The lamp of the LED the boards of the chip carry (#315): the description of the chip says the port it is on and its
   * name (`led` of sf.chip), and the lamp says the pin as the board labels it. A chip that names none has no lamp.
   */
  let boardLed = null;  // {port, name} of the chip shown
  function showBoardLed(chip) {
    const led = chip?.led && typeof chip.led.port === "string" ? chip.led : null;
    boardLed = led;
    const lamp = $("led-l");
    lamp.toggleAttribute("data-absent", !led);
    lamp.querySelector(".lamp").style.setProperty("--level", 0);
    if (!led) return;
    const pin = (chip.pins ?? []).find((candidate) => candidate.port === led.port);
    lamp.querySelector("[data-led=name]").textContent = led.name;
    lamp.querySelector("small").textContent = pin?.label || led.port;
  }

  function hex(value, digits) {
    return "0x" + value.toString(16).toUpperCase().padStart(digits, "0");
  }

  /** For a chip a design configures: what the design is made of, where the registers of a processor are. */
  function renderDesign(s) {
    const design = s.design;
    const facts = !design ? [["Design", "none loaded"]] : [
      ["Design", design.top], ["Cells", design.cells], ["Registers", `${design.registers} bits`],
      ...(design.latches ? [["Latches", `${design.latches} bits`]] : []),
      ...(design.memoryBits ? [["Memories", `${design.memoryBits} bits`]] : []),
      ["Ports", design.ports], ...(design.settled ? [] : [["State", "does not settle"]]),
    ];
    // The name of the design comes from a file: it is text, never markup.
    $("special").replaceChildren(...facts.map(([name, value]) => {
      const fact = document.createElement("span"), label = document.createElement("b");
      label.textContent = name;
      fact.append(label, String(value));
      return fact;
    }));
    sections.get("cpu")?.summarize(design ? `${design.top} · ${design.cells} cells · ${design.registers} register bits` : "no design");
    $("flags").replaceChildren();
    $("registers").replaceChildren();
    previousRegisters = new Map();
    cpuShown = {layout: null};  // The registers of a processor are made again when one comes back
    debug?.update(s);
  }

  /** The section is the CPU of a microcontroller, or the design of a chip that has no processor (#352): its environment names it. */
  function nameCpuSection({title, hint}) {
    $("cpu-title").textContent = title;
    $("cpu-title").closest(".panel").setAttribute("aria-label", title);
    sections.get("cpu")?.toggle.setAttribute("aria-label", `${title}: show or fold`);
    $("bench-tab").title = hint;
  }

  /**
   * Composes the window for an environment (#313): what its chip is given and how it is asked for, the parts and the
   * controls it has, the name of what the chip holds, and the layout the person left this environment with. Called at
   * the start and each time the chip of the window is of another environment: nothing is loaded again.
   */
  function composeEnvironment(environment, restore = true) {
    document.body.dataset.environment = environment.id;
    const program = environment.program;
    $("firmware").title = program.noun;
    const input = $("firmware-file"), label = input.parentElement;
    input.accept = program.accept.join(",");
    input.multiple = program.together;
    label.firstChild.textContent = `${program.load}\n            `;
    label.title = program.hint;
    label.closest(".project-group").querySelector("h3").textContent = program.noun;
    $("project-menu").querySelector("summary").title = `The circuit, the ${program.noun.toLowerCase()} and the chip`;
    $("drop-veil").querySelector("span").textContent = `${program.a[0].toUpperCase()}${program.a.slice(1)} (${program.accept.join(", ")}), a circuit or the description of a chip (.json)`;
    for (const [name, selector] of Object.entries(environments.commands))
      for (const control of document.querySelectorAll(selector)) control.disabled = !environment.commands.includes(name);
    for (const [name, selector] of Object.entries(environments.parts))
      for (const element of document.querySelectorAll(selector)) element.toggleAttribute("data-absent", !environment.parts.includes(name));
    nameCpuSection(environment.holds);
    if (restore) for (const again of layoutRestorers) again();
  }
  /** What gives each part of the layout back as it was kept for the environment shown: the view, the sections, the tab, the devices. */
  const layoutRestorers = [];

  function renderCpu(s) {
    $("arch").textContent = s.arch.toUpperCase();
    if (s.processor === false) { renderDesign(s); return; }
    // Which registers are the general ones, and what the flags are, the architecture says (ui/architectures.js): one
    // the page has no provider for shows its registers as the frame gives them.
    const known = Architectures.get(s.arch)?.registers ?? null;
    const general = (name) => Boolean(known?.general(name));
    const special = s.registers.filter(([name]) => !general(name));
    const registers = s.registers.filter(([name]) => general(name));
    const flags = known?.flags ?? null;
    // The elements are made once for the registers the chip has, then written only where a value differs from what is
    // shown (#309): the registers of a firmware that loops cost a frame a few comparisons.
    const layout = `${s.arch}|${s.registers.map(([name]) => name).join(",")}`;
    if (cpuShown.layout !== layout) {
      cpuShown = {layout, values: new Map(), changed: new Set(), symbol: null, flagBits: null};
      $("special").innerHTML = special.map(([name]) => `<span data-register="${name}"><b>${name}</b><span class="value"></span>${name === "PC" ? ' <span class="muted"></span>' : ""}</span>`).join("");
      $("flags").innerHTML = flags ? flags.names.map((flag) => `<span>${flag}</span>`).join("") : "";
      $("registers").innerHTML = registers.map(([name]) => `<div data-register="${name}"><b>${name}</b><span class="value"></span></div>`).join("");
      $("general-title").textContent = known?.generalTitle ?? "";
      cpuShown.elements = new Map([...$("special").children, ...$("registers").children].map((element) => [element.dataset.register, element]));
    }
    for (const [name, value, bits] of special) {
      if (cpuShown.values.get(name) === value) continue;
      cpuShown.values.set(name, value);
      cpuShown.elements.get(name).querySelector(".value").textContent = hex(value, bits / 4);
    }
    if (cpuShown.symbol !== (s.symbol ?? "")) {
      cpuShown.symbol = s.symbol ?? "";
      const where = cpuShown.elements.get("PC")?.querySelector(".muted");
      if (where) where.textContent = cpuShown.symbol;
    }
    const summed = known?.summary.length ? known.summary : ["PC"];
    sections.get("cpu")?.summarize(special.filter(([name]) => summed.includes(name)).map(([name, value, bits]) => `${name} ${hex(value, bits / 4)}`).join(" · "));
    const flagBits = flags ? special.find(([name]) => name === flags.register)?.[1] ?? 0 : 0;
    if (flags && cpuShown.flagBits !== flagBits) {
      cpuShown.flagBits = flagBits;
      [...$("flags").children].forEach((flag, i) => flag.classList.toggle("on", Boolean(flagBits & (1 << (flags.names.length - 1 - i)))));
    }
    debug?.update(s);
    // A general register that changed since the frame before is marked, for that frame.
    for (const [name, value] of registers) {
      if (cpuShown.values.get(name) !== value) {
        cpuShown.values.set(name, value);
        cpuShown.elements.get(name).querySelector(".value").textContent = hex(value, 2).slice(2);
      }
      const marked = previousRegisters.get(name) !== value;
      if (cpuShown.changed.has(name) !== marked) {
        cpuShown.elements.get(name).classList.toggle("changed", marked);
        if (marked) cpuShown.changed.add(name); else cpuShown.changed.delete(name);
      }
    }
    previousRegisters = new Map(registers.map(([name, value]) => [name, value]));
  }
  let cpuShown = {layout: null};  // What the CPU section shows: the elements of its registers and the values written in them

  function flash(id, active) {
    $(id).querySelector(".lamp").style.setProperty("--level", active ? 1 : 0);
  }

  function renderSerial(chunk) {
    flash("led-tx", chunk.length > 0);
    if (!chunk) return;
    const output = $("serial-output");
    const atBottom = output.scrollTop + output.clientHeight >= output.scrollHeight - 4;
    output.textContent += chunk;
    if (output.textContent.length > 200000) output.textContent = output.textContent.slice(-150000);
    if (atBottom) output.scrollTop = output.scrollHeight;
  }

  // What a frame is given to, in this order. Each has a name: the cost of a frame is measured by consumer (#308).
  const consumers = [
    ["status", (s) => renderStatus(s)],
    ["pins", (s) => { renderPins(s.pins); renderLamp(s.pins); }],
    ["views", (s) => renderViews(s)],
    ["cpu", (s) => renderCpu(s)],
    ["serial", (s) => renderSerial(s.serial)],
    ["diagnostics", (s) => diagnostics?.update(s)],
    ["agent", (s) => agent?.revision(s.circuitRevision)],
    // A short circuit is announced as before, by role="alert", from the diagnostics when they carry it: they name the wire.
    ["shorts", (s) => showShorts(s.diagnostics ? s.diagnostics.filter((item) => item.rule === "short-circuit").map((item) => item.message) : s.shorts)],
    ["instruments", () => instruments?.update()],
    ["devices", () => devices?.update()],
    ["files", (s) => circuitFiles.update(s)],
  ];

  function render(s) {
    if (!probe) { for (const [, consume] of consumers) consume(s); return; }
    ++probe.frames;
    for (const [name, consume] of consumers) {
      const started = performance.now();
      consume(s);
      probe.cost[name] += performance.now() - started;
    }
  }

  // Controls ------------------------------------------------------------------------------------------------------
  // The sections of the Bench tab (Agent, Bench, Serial monitor, CPU): each folds to its header. What the person chose is
  // kept; until then a section that has nothing to show folds by itself, and its header says why.
  const sections = new Map();
  function bindSections() {
    let chosen = {};
    const readChosen = () => { try { chosen = JSON.parse(prefs.get(layoutKey("sections")) ?? "{}") ?? {}; } catch { chosen = {}; } };
    readChosen();
    const appliers = new Map();
    // A section the kept choices do not name is as at the start: folded by itself when it has nothing to show, the CPU folded.
    const unchosen = (name) => {
      const hint = document.querySelector(`.side-pane [data-fold=${name}] > [data-readout=empty]`);
      return hint ? !hint.hidden : name === "cpu";
    };
    const restoreSections = () => { readChosen(); for (const [name, apply] of appliers) apply(name in chosen ? chosen[name] : unchosen(name)); };
    onLayoutRestore("sections", restoreSections);
    layoutRestorers.push(restoreSections);
    for (const panel of document.querySelectorAll(".side-pane [data-fold]")) {
      const name = panel.dataset.fold, header = panel.querySelector(".panel-header");
      const toggle = document.createElement("button");
      toggle.type = "button";
      toggle.className = "ce-icon section-toggle";
      toggle.innerHTML = '<svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><path d="M4 6l4 4 4-4"/></svg>';
      toggle.setAttribute("aria-label", `${panel.getAttribute("aria-label")}: show or fold`);
      const summary = document.createElement("span");
      summary.className = "section-summary muted";
      header.prepend(toggle);
      const subtitle = header.querySelector(":scope > .muted");
      if (subtitle) subtitle.after(summary); else header.append(summary);
      const apply = (collapsed) => {
        panel.classList.toggle("collapsed", collapsed);
        toggle.setAttribute("aria-expanded", String(!collapsed));
      };
      toggle.addEventListener("click", () => {
        chosen[name] = !panel.classList.contains("collapsed");
        prefs.set(layoutKey("sections"), JSON.stringify(chosen));
        apply(chosen[name]);
      });
      sections.set(name, {
        get collapsed() { return panel.classList.contains("collapsed"); },
        toggle,
        /** What the header says while the section is folded. */
        summarize(text) { if (summary.textContent !== text) summary.textContent = text; },
        /** Folds or shows the section, unless the person chose. */
        suggest(collapsed) { if (!(name in chosen)) apply(collapsed); },
      });
      appliers.set(name, apply);
      apply(chosen[name] ?? name === "cpu");
    }
    // Nothing to show yet: the hint of an empty journal or of an empty bench is what tells it.
    const follow = (name, text) => {
      const hint = document.querySelector(`.side-pane [data-fold=${name}] > [data-readout=empty]`);
      const sync = () => { sections.get(name).summarize(hint.hidden ? "" : text); sections.get(name).suggest(!hint.hidden); };
      new MutationObserver(sync).observe(hint, {attributes: true, attributeFilter: ["hidden"]});
      sync();
    };
    follow("agent", "no call yet");
    follow("bench", "no scenario, no run");
  }

  function bindControls() {
    bindSections();
    layout = createLayout(document.querySelector(".workspace"));
    // On a large screen the devices of the bench are side by side under the board.
    // Not in the window of a detached view, which has no arrangement: its devices are those the main window hands it.
    if (!document.documentElement.dataset.only) {
      layout.arrangement.onChange((mode) => devices?.suggestTile(mode === "wide"));
      devices?.suggestTile(layout.arrangement.mode === "wide");
    }
    for (const tab of document.querySelectorAll(".tabs [data-view]")) tab.addEventListener("click", () => selectView(tab.dataset.view));
    const shownView = (view) => (view && document.querySelector(`.tabs [data-view="${CSS.escape(view)}"]`) ? view : "breadboard");
    selectView(shownView(prefs.get(layoutKey("view"))));
    onLayoutRestore("view", (view) => { if (shownView(view) === view) selectView(view); });
    layoutRestorers.push(() => selectView(shownView(prefs.get(layoutKey("view")))));
    $("run").addEventListener("click", () => (state?.running ? api.pause() : api.run()));
    $("step").addEventListener("click", () => api.step());
    $("reset").addEventListener("click", () => api.reset());
    $("speed").addEventListener("change", (event) => api.setSpeed(Number(event.target.value)));
    const loadFirmwareFile = async (file) => {
      try {
        await api.load(file.name, new Uint8Array(await file.arrayBuffer()));
        showFirmwareError(null);
        await api.run();
      } catch (error) {
        showFirmwareError(new Error(`Cannot load ${file.name}: ${error.message}`));
      }
    };
    const loadMcuFile = async (file) => {
      if (!file) return;
      try { await api.loadMcu(await file.text()); showMcuError(null); }
      catch (error) { showMcuError(error); }
    };
    $("mcu-file").addEventListener("change", async (event) => {
      await loadMcuFile(event.target.files[0]); event.target.value = "";
    });
    $("chip-list").addEventListener("click", (event) => {
      const row = event.target.closest("button[data-chip]"), select = $("mcu-select");
      if (!row || row.dataset.chip === select.value || row.dataset.chip === "__loaded__") return;
      select.value = row.dataset.chip;
      select.dispatchEvent(new Event("change", {bubbles: true}));
    });
    $("mcu-select").addEventListener("change", async (event) => {
      try { await api.selectMcu(event.target.value); showMcuError(null); }
      catch (error) { showMcuError(error); }
    });
    const loadCircuitFile = async (file, text) => {
      try { await api.loadCircuit(file.name, text ?? await file.text()); showCircuitError(null); }
      catch (error) { showCircuitError(new Error(`Cannot load ${file.name}: ${error.message}`)); }
    };
    $("circuit-file").addEventListener("change", async (event) => {
      if (event.target.files[0]) await loadCircuitFile(event.target.files[0]);
      event.target.value = "";
    });
    // The menu of the project closes on the choice: the focus goes back to its summary.
    $("example-open").addEventListener("click", () => exampleGallery.open($("project-menu").querySelector("summary")));
    $("example-select").addEventListener("change", async (event) => {
      const id = event.target.value;
      event.target.value = "";
      if (!id) return;
      try { await api.loadExample(id); showFirmwareError(null); showCircuitError(null); }
      catch (error) { showFirmwareError(error); }
    });
    $("theme").addEventListener("click", () => {
      const next = document.documentElement.dataset.theme === "light" ? "dark" : "light";
      applyTheme(next);
      prefs.set("siliconforge.theme", next);
    });
    document.addEventListener("dragover", (event) => { event.preventDefault(); });
    // The note of the circuit and the menu of the project close on a click elsewhere and on Escape, as a menu does.
    const popovers = [...document.querySelectorAll("details[data-popover]")];
    document.addEventListener("pointerdown", (event) => { for (const popover of popovers) if (popover.open && !popover.contains(event.target)) popover.open = false; });
    for (const popover of popovers) {
      popover.addEventListener("keydown", (event) => {
        if (event.key !== "Escape" || !popover.open) return;
        popover.open = false;
        popover.querySelector("summary").focus();
        event.stopPropagation();
      });
    }
    // A choice in the menu of the project closes it. A button closes it before it acts, so that its card opens under the
    // menu and not under a button that is about to go; a file chooser needs its label in the page until it has opened.
    const project = $("project-menu");
    // The focus does not stay on a control that is gone: it goes back to the menu, unless the choice took it elsewhere (a card).
    const closeProject = () => {
      project.open = false;
      setTimeout(() => { if (document.activeElement === document.body || project.contains(document.activeElement)) project.querySelector("summary").focus(); });
    };
    project.addEventListener("click", (event) => { if (event.target.closest(".project-popover button")) closeProject(); }, true);
    project.addEventListener("click", (event) => { if (event.target.closest(".project-popover label.button")) setTimeout(closeProject); });
    project.addEventListener("change", (event) => { if (event.target.matches("select")) closeProject(); });
    // A file dragged over the window is announced: a veil says what a drop loads, while the file is over the window.
    const veil = $("drop-veil");
    let dragged = 0;  // dragenter and dragleave come for every element the pointer crosses
    const carriesFiles = (event) => [...event.dataTransfer?.types ?? []].includes("Files");
    document.addEventListener("dragenter", (event) => { if (carriesFiles(event)) { ++dragged; veil.hidden = false; } });
    document.addEventListener("dragleave", (event) => { if (carriesFiles(event) && --dragged <= 0) { dragged = 0; veil.hidden = true; } });
    /** What the chip is given, as its environment takes it: one file (a firmware), or its files together (a design). */
    const loadProgram = async (files) => {
      const program = environments.current.program;
      if (program.together) await fileLoaders[program.kind]?.(files);
      else if (files[0]) await fileLoaders[program.kind]?.(files[0]);
    };
    // A dropped JSON file is a circuit when it has a board, what the environment says it is otherwise (the netlist of a
    // design), else the description of a chip; anything else is what the chip is given: a firmware, the files of a design.
    document.addEventListener("drop", async (event) => {
      event.preventDefault();
      dragged = 0;
      veil.hidden = true;
      const files = [...event.dataTransfer.files];
      if (files.length) await takeDropped(files);
    });
    const takeDropped = async (files) => {
      const file = files[0], program = environments.current.program;
      const ofProgram = (dropped) => program.accept.some((extension) => dropped.name.toLowerCase().endsWith(extension));
      // The files of a program that is several files (a design), dropped together: its loader says what is wrong with
      // them, as when they are chosen in the Project menu, whatever the first one holds.
      if (program.together && files.length > 1 && files.every(ofProgram)) return loadProgram(files);
      if (!file.name.toLowerCase().endsWith(".json")) return loadProgram(files);
      const text = await file.text();
      let parsed = null;
      try { parsed = JSON.parse(text); } catch { /* Reported by the loader */ }
      if (parsed && typeof parsed === "object" && "board" in parsed) return loadCircuitFile(file, text);
      if (environments.current.json(parsed) === environments.current.program.kind) return loadProgram(files);
      return loadMcuFile(file);
    };
    fileLoaders.dropped = takeDropped;
    Object.assign(fileLoaders, {firmware: loadFirmwareFile, circuit: (file) => loadCircuitFile(file), mcu: loadMcuFile});
    fileLoaders.design = (files) => loadDesignFiles(files);
    /** A design is two files chosen together: the netlist (.json) and the constraints that place it (.cst). */
    const loadDesignFiles = async (files) => {
      const netlist = files.find((file) => /\.json$/i.test(file.name)), constraints = files.find((file) => /\.cst$/i.test(file.name));
      if (!netlist || !constraints) {
        showFirmwareError(new Error("A design is two files chosen together: the netlist Yosys wrote (.json) and its constraints (.cst)"));
        return;
      }
      try {
        await api.loadDesign(netlist.name, await netlist.text(), await constraints.text());
        showFirmwareError(null);
        await api.run();
      } catch (error) {
        showFirmwareError(new Error(`Cannot load ${netlist.name}: ${error.message}`));
      }
    };
    $("firmware-file").addEventListener("change", async (event) => {
      const files = [...event.target.files];
      event.target.value = "";
      await loadProgram(files);
    });
    $("serial-form").addEventListener("submit", (event) => {
      event.preventDefault();
      const text = $("serial-text").value + eol[$("serial-eol").value];
      if (!text) return;
      api.send(text);
      flash("led-rx", true);
      setTimeout(() => flash("led-rx", false), 120);
      $("serial-text").value = "";
    });
    $("serial-clear").addEventListener("click", () => ($("serial-output").textContent = ""));
    // "Load firmware…" and its siblings are labels over a hidden file input: reached by Tab, opened by Enter or Space.
    for (const label of document.querySelectorAll("label.button")) {
      label.tabIndex = 0;
      label.setAttribute("role", "button");
      label.addEventListener("keydown", (event) => {
        if (event.key !== "Enter" && event.key !== " ") return;
        event.preventDefault();
        event.stopPropagation();
        label.querySelector("input[type=file]")?.click();
      });
    }
    document.addEventListener("keydown", (event) => {
      if (event.target.closest("input, select, textarea, [role=tab]")) return;
      // Space on a button reached by the keyboard presses that button.
      if (event.key === " " && event.target.matches?.("button:focus-visible, summary:focus-visible")) return;
      if (event.ctrlKey || event.metaKey || event.altKey) return;  // Ctrl+R reloads, Ctrl+S... are not these keys
      if (event.key === " ") { event.preventDefault(); $("run").click(); }
      else if (event.key === "s") api.step();
      else if (event.key === "r") api.reset();
      // Never from a place where text is typed, whatever element takes the keys there (as the keys of the editor).
      else if (event.key === "m" && !event.target.closest?.("[contenteditable], .terminal, .editor, .cm-editor, .xterm")) $("focus-toggle").click();
    });
    // Focus on the board: the instruments and the side column leave the window until the next press. Not kept: a window
    // opens with all its panels.
    // In focus, the instruments and the side column come back over the board as drawers, each from a button of its own.
    const drawers = {instruments: $("drawer-instruments"), side: $("drawer-side")};
    const drawer = (name, shown) => {
      document.querySelector(".workspace").classList.toggle(`drawer-${name}`, shown);
      drawers[name].setAttribute("aria-pressed", String(shown));
      drawers[name].classList.toggle("active", shown);
      // A panel shown again has its size to measure: the trace, the terminal.
      if (shown) window.dispatchEvent(new Event("resize"));
    };
    for (const [name, button] of Object.entries(drawers)) {
      button.addEventListener("click", () => drawer(name, button.getAttribute("aria-pressed") !== "true"));
    }
    document.addEventListener("keydown", (event) => {
      if (event.key !== "Escape" || event.defaultPrevented) return;
      const open = Object.keys(drawers).filter((name) => drawers[name].getAttribute("aria-pressed") === "true");
      if (!open.length || event.target.closest?.(".xterm, .editor, [contenteditable], input, textarea, select")) return;
      for (const name of open) drawer(name, false);
    });
    $("focus-toggle").addEventListener("click", () => {
      const on = !document.querySelector(".workspace").classList.contains("focus");
      // The drawers exist in focus only, and for the panels this window has (not those in a window of their own).
      for (const name of Object.keys(drawers)) { drawer(name, false); drawers[name].hidden = !on || Boolean(windowViews?.gone(name)); }
      document.querySelector(".workspace").classList.toggle("focus", on);
      $("focus-toggle").setAttribute("aria-pressed", String(on));
      $("focus-toggle").classList.toggle("active", on);
    });
  }

  /**
   * The side column holds three tabs: the bench (bench, serial monitor and CPU), the agent terminal and the sources.
   * The terminal and the sources widen the column, and the board and the instruments narrow. The tab chosen last is
   * remembered by this browser.
   */
  function sideTabs() {
    const tabs = [...document.querySelectorAll("#side [role=tab]")];
    const panes = {bench: $("side-bench"), terminal: $("terminal"), editor: $("editor")};
    let selected = "bench";
    const controller = {
      get selected() { return selected; },
      select(name) {
        if (!(name in panes)) throw new Error(`No side tab ${name}`);
        // The window of one tab shows that tab.
        const alone = document.documentElement.dataset.tab;  // Said before the first layout (ui/platform.js)
        if (alone && alone in panes) name = alone;
        // Not in this session (sf.mode()), or in a window of its own: the first tab this window has.
        const here = (tab) => !tab.hidden && !tab.hasAttribute("data-away");
        const asked = name;
        if (!here(tabs.find((tab) => tab.dataset.side === name))) {
          const first = tabs.find(here);
          if (!first) return;  // Every tab is away: the column is not shown
          name = first.dataset.side;
        }
        selected = name;
        for (const tab of tabs) {
          const on = tab.dataset.side === name;
          tab.setAttribute("aria-selected", String(on));
          tab.tabIndex = on ? 0 : -1;
        }
        panes.bench.hidden = name !== "bench";
        if (name === "bench") agent?.seen();
        if (name === "bench") projectBuild?.refresh();  // The manifest may have been written in another tab meanwhile
        // The panels of the terminal and the editor do their own work when they are shown or hidden.
        terminal?.display(name === "terminal");
        editor?.display(name === "editor");
        document.querySelector(".workspace").classList.toggle("wide", name !== "bench");
        if (alone) return;  // The window of one tab chooses nothing
        // The tab shown for want of the one asked is not the choice of the person: the tab kept stays.
        if (name === asked && prefs.get(layoutKey("side")) !== name) prefs.set(layoutKey("side"), name);
        // The window of the detached column says the tab it shows: the column comes back on it.
        if (windowViews?.only === "side") tell("side.selected", name);
      },
      restore() {
        const name = prefs.get(layoutKey("side")) || "bench";
        controller.select(name in panes ? name : "bench");
      },
    };
    for (const tab of tabs) {
      tab.addEventListener("click", () => controller.select(tab.dataset.side));
      // The arrows, Home and End move between the tabs (ARIA tabs pattern, automatic activation); a hidden tab (the
      // terminal of a session without one) is skipped.
      tab.addEventListener("keydown", (event) => {
        const shown = tabs.filter((candidate) => !candidate.hidden && !candidate.hasAttribute("data-away"));
        const index = shown.indexOf(tab);
        const next = {ArrowRight: index + 1, ArrowLeft: index - 1, Home: 0, End: shown.length - 1}[event.key];
        if (next === undefined) return;
        event.preventDefault();
        const target = shown[(next + shown.length) % shown.length];
        controller.select(target.dataset.side);
        target.focus();
      });
    }
    return controller;
  }

  /**
   * Hides what the session cannot do instead of leaving controls that fail (ADR 0012): the Terminal tab without a
   * terminal, and the speeds beyond the limit of the session.
   */
  function applyMode(next) {
    mode = next;
    document.body.dataset.session = next.mode;
    // A page of the service outside any session asks for one, which the server makes and redirects to.
    if (next.mode === "lobby") {
      location.replace(next.session);
      return;
    }
    if (next.mode === "refused") {
      $("session-refused-message").textContent = next.retry
        ? `${next.message} This page tries again every ${next.retry} seconds.` : next.message;
      if (next.retry) setTimeout(() => location.reload(), next.retry * 1000);  // In place: not one more page of history.
      $("session-refused-new").href = next.session;
      $("session-refused").hidden = false;
      return;
    }
    if (next.mode === "saas") {
      shareSession();
      keepSettings().catch((error) => console.warn(error.message ?? error));
    }
    if (!next.terminal) {
      $("terminal-toggle").hidden = true;
      if (side.selected === "terminal") side.select("bench");
    }
    if (next.maxSpeed) {
      const select = $("speed");
      for (const option of [...select.options]) {
        const factor = Number(option.value);
        if (factor === 0 || factor > next.maxSpeed) option.remove();
      }
      // The limit itself is offered, and the speed in use is the one shown, even when it is none of the usual ones.
      const offer = (factor) => {
        const found = [...select.options].find((option) => Number(option.value) === factor);
        if (found) return found;
        const option = new Option(`×${factor}`, String(factor));
        select.add(option, [...select.options].find((other) => Number(other.value) > factor) ?? null);
        return option;
      };
      offer(next.maxSpeed);
      const speed = state?.speed;
      offer(speed > 0 && speed <= next.maxSpeed ? speed : next.maxSpeed).selected = true;
    }
  }

  /**
   * Shows the link of the session of the service, which is all it takes to come back or to drive the same emulation
   * from another browser, and copies it. The clipboard API needs a secure context (HTTPS or localhost): elsewhere the
   * link is selected for the person to copy.
   */
  function shareSession() {
    const url = location.origin + location.pathname;
    $("session-url").value = url;
    $("session-share").hidden = false;
    $("session-copy").onclick = async () => {
      const said = $("session-copied");
      try {
        await navigator.clipboard.writeText(url);
        said.textContent = "Copied";
        said.dataset.copied = "clipboard";
      } catch {
        $("session-url").focus();
        $("session-url").select();
        said.textContent = "Press Ctrl+C to copy";
        said.dataset.copied = "selected";
      }
    };
  }

  // The settings of the page kept with the session of the service (ADR 0012, decision 6) ----------------------------

  /** What the page hands to the session: pins are named, since their indexes belong to the chip. */
  function pageSettings() {
    const pins = state?.pins ?? [];
    const name = (index) => pins[index]?.name ?? null;
    const view = instruments.view;
    return {
      instruments: {
        mode: view.mode, span: view.span, auto: view.auto, channels: view.channels.map(name).filter(Boolean),
        trigger: {source: name(view.trigger.source), rising: view.trigger.rising, single: view.trigger.single},
        uart: {source: name(view.uart.source), baud: view.uart.baud},
      },
      // The analyser shown is the mode of the instrument, which the bar follows only on the next frame.
      devices: devices.visible.map((device) => (device === "logic" || device === "scope" ? view.mode : device)),
      probes: Object.fromEntries(forced),
    };
  }

  /** Gives back settings saved by a page of the session; what no longer fits the chip or the circuit is left out. */
  function applySettings(saved) {
    const pins = state?.pins ?? [];
    const index = (name) => pins.findIndex((pin) => pin.name === name);
    // The devices first: showing the analyser or the oscilloscope sets the mode of the instrument.
    if (Array.isArray(saved.devices)) {
      try { devices.show(saved.devices); } catch (error) { console.warn(error.message); }
    }
    const kept = saved.instruments;
    if (kept && typeof kept === "object") {
      const channels = (Array.isArray(kept.channels) ? kept.channels : []).map(index).filter((i) => i >= 0).sort((a, b) => a - b);
      instruments.set({
        mode: kept.mode === "scope" ? "scope" : "logic",
        span: Number.isFinite(kept.span) && kept.span > 0 ? kept.span : instruments.view.span,
        auto: kept.auto !== false, channels, live: true, triggered: null,
        trigger: {source: kept.trigger?.source ? index(kept.trigger.source) : -1, rising: kept.trigger?.rising !== false, single: Boolean(kept.trigger?.single)},
        uart: {source: kept.uart?.source ? index(kept.uart.source) : -1, baud: Number(kept.uart?.baud) || 0},
      });
    }
    // The cursors a window hands with its panel: instants of the capture, or none.
    if (Array.isArray(saved.cursors) && saved.cursors.length === 2 && saved.cursors.every((time) => time === null || Number.isFinite(time))) {
      instruments.set({cursors: [...saved.cursors]});
    }
    for (const [name, level] of Object.entries(saved.probes ?? {})) {
      if ((level !== 0 && level !== 1) || index(name) < 0) continue;
      forced.set(name, level);
      api.setPin(name, level).catch(() => forced.delete(name));
    }
  }

  /**
   * The session of the service keeps the settings of its pages: they come back to the page that opens it, from the
   * emulation still running or from its directory, and every change is handed to the session within a second.
   */
  async function keepSettings() {
    const restored = JSON.parse(await call("sf.session.restore"));
    // The board must be built for the settings to find their pins (a new board also forgets the probes).
    for (let wait = 0; wait < 200 && !(state && boardRevision === `${state.chipRevision}:${state.circuitRevision}`); ++wait)
      await new Promise((resolve) => setTimeout(resolve, 50));
    if (restored.page && typeof restored.page === "object") applySettings(restored.page);
    // The speed of the session, which may be one it saved, and none of the usual ones.
    if (state?.speed !== undefined) {
      const select = $("speed");
      let option = [...select.options].find((entry) => Number(entry.value) === state.speed);
      if (!option) {
        option = new Option(state.speed === 0 ? "max" : `×${state.speed}`, String(state.speed));
        select.add(option, [...select.options].find((entry) => Number(entry.value) > state.speed || Number(entry.value) === 0) ?? null);
      }
      option.selected = true;
    }
    showRestored(restored);
    sentSettings = JSON.stringify(restored.page ?? null);
    session = {origin: restored.origin, warnings: restored.warnings ?? []};
    setInterval(() => saveSettings().catch((error) => console.warn(error.message ?? error)), 1000);
  }

  let sentSettings = null;  // The settings the session has, as JSON text; null until they came back.
  async function saveSettings() {
    if (sentSettings === null) return;
    // The main window alone hands the settings to the session: the window of a view would hand its own, which are not
    // those of the board. What the detached instruments have is what the main window hands for them.
    if (windowViews?.only) return;
    const mine = pageSettings();
    const theirs = windowViews?.isDetached("instruments") ? told.settings : null;
    const text = JSON.stringify(theirs ? {...mine, instruments: theirs.instruments, devices: theirs.devices} : mine);
    if (text === sentSettings) return;
    const previous = sentSettings;
    sentSettings = text;
    try {
      await call("sf.session.save", text);
    } catch (error) {
      if (sentSettings === text) sentSettings = previous;  // Tried again with the next change, or the next second.
      throw error;
    }
  }

  /** Says that the session was started again from what it saved, and what could not be read back. */
  function showRestored(restored) {
    const warnings = restored.warnings ?? [];
    if (restored.origin !== "disk" && !warnings.length) return;
    $("session-restored-message").textContent = restored.origin === "disk"
      ? "This session was opened again from what it saved: the microcontroller started again from a reset." : "";
    $("session-restored-warnings").replaceChildren(...warnings.map((warning) => {
      const item = document.createElement("li");
      item.textContent = warning;
      return item;
    }));
    $("session-restored").dataset.warnings = String(warnings.length);
    $("session-restored").hidden = false;
    $("session-restored-close").onclick = () => { $("session-restored").hidden = true; };
  }

  let theme = window.matchMedia?.("(prefers-color-scheme: light)").matches ? "light" : "dark";
  theme = prefs.get("siliconforge.theme") || theme;
  applyTheme(theme);
  prefs.onRestore("siliconforge.theme", (kept) => { if (kept === "light" || kept === "dark") applyTheme(kept); });
  instruments = createInstruments($("instruments"), {call, get state() { return state; }, get circuit() { return circuit; }});
  designSignals = createDesignSignals($("instruments").querySelector("[data-device-group=signals]"), {
    call, get state() { return state; },
    leave: () => devices?.show(devices.visible.filter((device) => device !== "signals")),
  });
  // The channel pointed at lights its ring on the leg and the whole net of that leg.
  const lightChannel = (pin) => { breadboardView?.board.lightChannel(pin); circuitEditor?.lightPinNet(pin); };
  instruments.onHover = (pin) => { if (windowViews?.only === "instruments") tell("channel.lit", pin); else lightChannel(pin); };
  devices = createDevices($("instruments"), {
    get state() { return state; }, get circuit() { return circuit; }, instruments,
    setComponent: (id, name, value) => viewContext.setComponent(id, name, value),
    // An empty device offers its part: armed as from the catalog, on the breadboard, where the next click places it.
    // Only on the board shown now: the dock outlives a chip that has no board description.
    get canAdd() { return Boolean(dock && breadboardView); },
    addPart: async (type) => {
      if (!dock || !breadboardView) return false;
      $("tab-breadboard").click();
      await dock.arm(type);
      breadboardView?.board.svg.focus({preventScroll: true});
      return Boolean(circuitEditor?.armed);
    },
  });
  const modeReady = webFront.ready.then(async () => {
    applyMode(JSON.parse(await call("sf.mode")));
    return mode;
  });
  // A page of the service outside any session (mode "lobby": /index.html, `/` being a redirect) only asks for a session
  // and leaves for it: what the modules start once the link is up (the lists of the bench, of the agent, of the
  // terminal...) is not started there (#152). `sessionReady` never settles in the lobby.
  const sessionReady = modeReady.then((session) => (session.mode === "lobby" ? new Promise(() => {}) : undefined));
  bench = createBench($("bench"), {call, ready: sessionReady});
  projectBuild = createBuild($("build"), {
    call,
    canBuild: () => mode?.build === true,
    // A design is started for an FPGA: the offer is made when the chip of the window is one (#384).
    fpga: () => state?.environment === "fpga",
    chip: () => state?.mcuId ?? null,
    started: () => editor.refresh().catch(() => {}),  // The files just created are listed in the Sources tab
    summarize: (text) => sections.get("build")?.summarize(text),
    // A message of a tool names a file of the project: shown in the Sources tab, at its line.
    reveal: (file, line) => { side.select("editor"); return editor.reveal(file, line); },
    // The lines the tools named in the files of the project are marked in the gutter of the editor (#380).
    diagnosed: (diagnostics) => editor.mark(diagnostics.filter((entry) => entry.path).map(({path, line, severity, message}) => ({path, line, severity, message}))),
  });
  // The manifest is read when the session starts, when it is saved in the Sources tab, when the Bench tab is shown and
  // when the window is come back to (another editor, the terminal or the agent may have written it): a project that
  // gains commands gains its Build section without being opened again.
  sessionReady.then(() => {
    projectBuild.refresh();
    window.addEventListener("focus", () => projectBuild.refresh());
    document.addEventListener("visibilitychange", () => { if (!document.hidden) projectBuild.refresh(); });
  });
  side = sideTabs();
  agent = createAgent($("agent"), {
    call, ready: sessionReady,
    visible: () => side.selected === "bench",
    badge: (count) => {
      if (count > 0) $("bench-tab").dataset.unseen = String(count);
      else delete $("bench-tab").dataset.unseen;
    },
    // A run of the agent opens in the Bench panel, as a run of the person would.
    onActivity: (entry) => {
      if (entry.run) bench.open(entry.run).catch(() => {});
      // The report may come before the frame that carries the edit: settled() waits for the revision it announces.
      if (entry.edit !== undefined) known({revision: entry.edit});
      if (entry.touched?.length || entry.created?.length) circuitEditor?.showAgentEdit(entry.created ?? [], entry.touched ?? entry.created);
    },
    undo: () => api.circuitEditor.undo(),
    revision: () => state?.circuitRevision,
    highlight: (ids, on) => circuitEditor?.highlight(ids, on),
  });
  terminal = createTerminal($("terminal"), {
    call, ready: sessionReady, available: modeReady.then((session) => session.terminal),
    select: (visible) => side.select(visible ? "terminal" : "bench"),
  });
  exampleGallery = createExamples({api, showError: (error) => { showFirmwareError(error); if (!error) showCircuitError(null); }});
  circuitFiles = createCircuitFiles({call, api, mode: modeReady, showError: showCircuitError});
  editor = createEditor($("editor"), {
    call, ready: sessionReady, select: (visible) => side.select(visible ? "editor" : "bench"),
    saved: (path) => { if (path === projectBuild.project?.file) projectBuild.refresh(); },
  });
  side.restore();
  onLayoutRestore("side", () => side.restore());
  layoutRestorers.push(() => side.restore(), () => devices?.restore());
  // The window as its environment has it, from the first image; the layout was just read, for this same environment.
  composeEnvironment(environments.current, false);
  environments.onChange((environment) => composeEnvironment(environment));
  debug = createDebug($("debug"), {call, panel: document.querySelector('.side-pane [data-fold="cpu"]')});
  // The views in a window of their own (ui/views.js). The window service comes with the menu, once the lists it shows are read.
  let offerWindows = null;
  windowViews = createWindows({
    prefs, service: new Promise((resolve) => { offerWindows = resolve; }),
    shownTab: () => side.selected,
    // The sources opened in this page stay in this page: another window would read the files as they are on the disk.
    before: async (name, switched) => {
      if (name !== "editor" && name !== "side") return;
      // From one window of the sources to another: what the first had not saved has just come back here, and stays
      // here, in sight, instead of a window that would read the files as they are on the disk.
      const brought = switched ? await adopting : false;
      adopting = Promise.resolve(false);
      if (brought) throw new Error("The sources brought back unsaved text");
      if (editor?.unsaved || editor?.keeping) {
        side.select("editor");
        editor.say(editor.unsaved ? "Save the sources before giving them a window of their own: unsaved edits would stay in this window."
          : "Restore or discard the text kept beside a file before giving the sources a window of their own.");
        throw new Error("The sources hold unsaved text");
      }
    },
    // Before this window closes the window of the sources, that window hands what it has not saved.
    leaving: async (name) => {
      if (name !== "editor" && name !== "side") return;
      // Closed once it answered; a window that says nothing in two seconds (gone, or never loaded) is closed all the same.
      const id = `${Date.now()}-${Math.random().toString(36).slice(2, 8)}`;
      const answered = new Promise((resolve) => { asking = {id, resolve}; });
      tell("sources.ask", id);
      await Promise.race([answered, new Promise((resolve) => setTimeout(resolve, windowViews.patience))]);
      asking = null;
    },
    onChange: (name, away) => {
      if (name === "editor" || name === "side") {
        // What that window had is taken at once: the next window of the sources may open right after.
        if (away) told.parts.clear();
        else { told.until = performance.now() + 3000; takeEdits(); }
      }
      // The board has another size, and the instruments back in this window draw their own channels again.
      window.dispatchEvent(new Event("resize"));
      // In focus, the drawer of a panel is offered while this window has the panel: it goes with it, and comes back with it.
      const tab = windowViews.tabs.includes(name);
      const panel = tab ? "side" : name;
      const drawerButton = $(`drawer-${panel}`);
      if (drawerButton) {
        const gone = windowViews.gone(panel);
        if (gone && drawerButton.getAttribute("aria-pressed") === "true") drawerButton.click();
        drawerButton.hidden = gone || !document.querySelector(".workspace").classList.contains("focus");
      }
      if (tab) {
        // The column shows another of its tabs, or the tab that is back.
        try { side.select(away ? side.selected : name); } catch (error) { console.warn(error.message ?? error); }
        return;
      }
      if (name === "side") {
        // The column is back on the tab its window showed.
        if (!away && told.side) { try { side.select(told.side); } catch (error) { console.warn(error.message ?? error); } }
        told.side = null;
        return;
      }
      if (name !== "instruments") return;
      if (away) { tell("channels.ask", null); instruments?.mark([]); }
      else {
        instruments?.mark(selectedPins);
        // The panel is back: it goes on from what its window had.
        if (told.settings) { try { applySettings(told.settings); } catch (error) { console.warn(error.message ?? error); } }
        told.channels = []; told.channelName = ""; told.settings = null;
      }
    },
  });
  if (windowViews.only === "side" && (!windowViews.tab || windowViews.tab === "editor")) {
    // The window that has the sources (the whole column, or the Sources tab alone: not the Bench or the Terminal) hands the main window its unsaved edits, shortly after each change and when it
    // goes away: they come back with the panel.
    let sent = "[]", batch = 0, timer = null;
    const tellEdits = (answer = null) => {
      const text = JSON.stringify(editor?.edits ?? []);
      if (text === sent && answer === null) return;
      sent = text;
      const size = 3000, count = Math.max(1, Math.ceil(text.length / size)), id = Date.now() * 1000 + (++batch % 1000);
      for (let index = 0; index < count; ++index) tell("sources.edits", {id, index, count, answer, part: text.slice(index * size, (index + 1) * size)});
    };
    // At once, and at most ten times a second while the person types: the window may close right after a key.
    let last = 0;
    const soon = () => {
      clearTimeout(timer);
      const wait = last + 100 - performance.now();
      if (wait <= 0) { last = performance.now(); setTimeout(() => tellEdits(), 0); } else timer = setTimeout(() => { last = performance.now(); tellEdits(); }, wait);
    };
    for (const type of ["input", "keyup", "change", "click"]) document.addEventListener(type, soon, true);
    // The main window asks before it closes this one.
    askedEdits = (question) => tellEdits(question ?? "");
    setInterval(() => tellEdits(), 1000);
    window.addEventListener("pagehide", () => tellEdits());
  }
  if (windowViews.only) {
    // The channels shown are told to the main window, which draws their rings on the legs: when they change, not at each frame.
    if (windowViews.only === "instruments") {
      let asked = 0;
      const tellSettings = () => {
        const value = instrumentSettings(), text = JSON.stringify(value);
        if (text !== toldSettings) { toldSettings = text; tell("settings", value); }
      };
      setInterval(() => {
        tellChannels(false);
        if (!state?.pins?.length) return;
        // The settings of the main window are asked once the pins are known, and again while no answer came; after two
        // seconds without one (no main window: the page was opened by hand) this window keeps its own.
        if (!settingsTaken) { if (++asked <= 8) tell("settings.ask", null); else settingsTaken = true; return; }
        tellSettings();
      }, 250);
      // A setting is told as soon as the gesture that changed it is done, not at the next look: the window may close
      // right after, and what it told last is what the panel shows when it is back.
      for (const type of ["click", "change", "keyup", "pointerup"]) {
        document.addEventListener(type, () => setTimeout(() => { if (settingsTaken) tellSettings(); }, 0), true);
      }
      window.addEventListener("pagehide", () => { if (settingsTaken) tellSettings(); });
    }
  }
  bindControls();
  webFront.ready.then(() => {
    $("status").textContent = "connected";
  }, (error) => {
    $("status").textContent = `disconnected: ${error.message ?? error}`;
    $("status").dataset.state = "stopped";
  });
  sessionReady.then(() => {
    circuitFiles.refreshList();
    api.examples().then((examples) => {
      const placeholder = new Option("Open an example…", "");
      $("example-select").replaceChildren(placeholder, ...examples.map((example) => {
        const option = new Option(example.title, example.id);
        option.title = example.description;
        return option;
      }));
      return examples;
    }).catch((error) => { showFirmwareError(error); return []; })
      .then((examples) => {
        menu = createMenu({examples, only: windowViews.only, detach: (name) => windowViews.toggle(name).catch((error) => console.warn(error.message ?? error)), arrange: (choice) => layout?.arrangement.choose(choice), openShortcuts: () => shortcuts?.open(), openFile: (kind) => api.openFile(kind).catch((error) => console.warn(error.message))});
        if (wantedTitle !== null) menu.setTitle(wantedTitle);
        menu.windows.then((windows) => {
          offerWindows(windows);
          // The views the last window had detached open again, once the preferences the application kept have arrived.
          prefs.ready.then(() => windowViews.restore());
        });
      });
    api.mcus().then((names) => {
      const placeholder = new Option("Choose MCU…", ""); placeholder.disabled = true; placeholder.selected = true;
      $("mcu-select").replaceChildren(placeholder, ...names.map((name) => new Option(name, name)));
      if (state) syncMcuSelection(state);
    }).catch(showMcuError);
    // What each chip is, for the list of the Project menu; without it (an older application), the names alone.
    api.targets().then((targets) => { chipTargets = Array.isArray(targets) ? targets : []; if (state) syncMcuSelection(state); }).catch(() => {});
  }, (error) => {
    // sf.mode itself failed (the connection came up, the service did not answer): the status says it, the lists wait.
    $("status").textContent = `disconnected: ${error.message ?? error}`;
    $("status").dataset.state = "stopped";
  });
})();
