// The application menu of the native window: File, View, Simulation and Help, in the menu bar of the system (macOS) or of
// the window (Windows, Linux). WebFront keeps its own Application and Edit menus before them, so copy and paste stay those
// of the system. A page shown in a browser has no such menu: the service refuses it (window.notEmbedded) and the page
// keeps its buttons. Each entry does what a control of the page does, so the menu adds no behaviour of its own.
//
// The entries that open a file (firmware, circuit, MCU description) ask the application for a dialog of the system
// (sf.chooseFile): a file chooser of the page opens only on a gesture of the person in the page, which a choice in a
// native menu is not.
"use strict";

window.SiliconForgeMenu = ({examples = [], openShortcuts, openFile, arrange, detach, only = null} = {}) => {
  const $ = (id) => document.getElementById(id);
  const click = (id) => () => $(id)?.click();
  /** Chooses in a list of the page, as the person does. */
  const pick = (id, value) => () => { const select = $(id); select.value = value; select.dispatchEvent(new Event("change", {bubbles: true})); };
  const speeds = [...$("speed").options].map((option) => ({value: option.value, label: option.textContent.trim()}));
  /** id -> what choosing it does. The ids are stable: the specs and the agents choose by id. */
  const actions = new Map([
    ["file.new", click("circuit-new")],
    ["file.openFirmware", () => openFile?.("firmware")],
    ["file.openCircuit", () => openFile?.("circuit")],
    ["file.openMcu", () => openFile?.("mcu")],
    ["file.save", click("circuit-save")],
    ["file.saveAs", click("circuit-save-as")],
    ["file.export", click("circuit-export")],
    ["view.breadboard", click("tab-breadboard")],
    ["view.pinout", click("tab-pinout")],
    ["view.pins", click("tab-pins")],
    ["view.bench", click("bench-tab")],
    ["view.terminal", click("terminal-toggle")],
    ["view.sources", click("editor-toggle")],
    ["view.focus", click("focus-toggle")],
    ["view.detachInstruments", click("detach-instruments")],
    ...["auto", "compact", "standard", "wide"].map((choice) => [`view.arrangement.${choice}`, () => arrange?.(choice)]),
    ["view.detachSide", () => detach?.("side")],
    ["view.detachBench", () => detach?.("bench")],
    ["view.detachTerminal", () => detach?.("terminal")],
    ["view.detachSources", () => detach?.("editor")],
    ["view.detachSerial", () => detach?.("serial")],
    ["view.theme", click("theme")],
    ["simulation.run", click("run")],
    ["simulation.step", click("step")],
    ["simulation.reset", click("reset")],
    ["help.shortcuts", () => openShortcuts?.()],
    ...examples.map((example) => [`file.example.${example.id}`, pick("example-select", example.id)]),
    ...speeds.map((speed) => [`simulation.speed.${speed.value}`, pick("speed", speed.value)]),
  ]);
  const shown = (id) => { const element = $(id); return Boolean(element) && !element.hidden; };
  const separator = {separator: true};
  const items = [
    {label: "File", items: [
      {id: "file.new", label: "New Circuit…", shortcut: "CmdOrCtrl+N"},
      ...(examples.length ? [{label: "Open Example", items: examples.map((example) => ({id: `file.example.${example.id}`, label: example.title}))}] : []),
      separator,
      {id: "file.openFirmware", label: "Open Firmware…", shortcut: "CmdOrCtrl+O"},
      {id: "file.openCircuit", label: "Open Circuit…"},
      {id: "file.openMcu", label: "Open MCU Description…"},
      separator,
      {id: "file.save", label: "Save"},
      {id: "file.saveAs", label: "Save As…"},
      {id: "file.export", label: "Export…"},
    ]},
    {label: "View", items: [
      {id: "view.breadboard", label: "Breadboard", shortcut: "CmdOrCtrl+1"},
      {id: "view.pinout", label: "Pinout", shortcut: "CmdOrCtrl+2"},
      {id: "view.pins", label: "Pins", shortcut: "CmdOrCtrl+3"},
      separator,
      {id: "view.bench", label: "Bench"},
      ...(shown("terminal-toggle") ? [{id: "view.terminal", label: "Terminal"}] : []),
      ...(shown("editor-toggle") ? [{id: "view.sources", label: "Sources"}] : []),
      separator,
      {id: "view.focus", label: "Focus on the Board", shortcut: "CmdOrCtrl+Shift+M"},
      {label: "Arrangement", items: [
        {id: "view.arrangement.auto", label: "From the Width of the Window"},
        {id: "view.arrangement.compact", label: "Laptop"},
        {id: "view.arrangement.standard", label: "Standard"},
        {id: "view.arrangement.wide", label: "Large Screen"},
      ]},
      {id: "view.detachInstruments", label: "Instruments in Their Own Window"},
      {id: "view.detachSide", label: "Side Column in Its Own Window"},
      {id: "view.detachBench", label: "Bench in Its Own Window"},
      {id: "view.detachTerminal", label: "Terminal in Its Own Window"},
      {id: "view.detachSources", label: "Sources in Their Own Window"},
      {id: "view.detachSerial", label: "Serial Monitor in Its Own Window"},
      {id: "view.theme", label: "Light / Dark Theme"},
    ]},
    {label: "Simulation", items: [
      {id: "simulation.run", label: "Run / Pause"},
      {id: "simulation.step", label: "Step"},
      {id: "simulation.reset", label: "Reset"},
      separator,
      {label: "Speed", items: speeds.map((speed) => ({id: `simulation.speed.${speed.value}`, label: speed.label}))},
    ]},
    {label: "Help", items: [
      {id: "help.shortcuts", label: "Keyboard Shortcuts"},
    ]},
  ];
  const choose = (id) => { actions.get(id)?.(); };

  let service = null;
  /** Resolves with true once the window shows the menu, with false where there is none (a browser, an older WebFront). */
  const installed = (async () => {
    try {
      const {windowService} = await import("./vendor/webfront-services/services.mjs");
      service = windowService();
      // The page of a detached view has the window service (its title) and leaves the menu to the main window.
      if (only) await service.features(); else await service.setMenu(items, choose);
      return true;
    } catch {
      service?.dispose();
      service = null;
      return false;
    }
  })();

  return {
    installed,
    items,
    /** The ids an entry can be chosen by. */
    get ids() { return [...actions.keys()]; },
    /** Does what the entry does, without the window: what a page in a browser can do. */
    choose,
    /** Gives the window its title, once its service is there; nothing in a browser, whose tab has the title of the page. */
    setTitle: async (text) => {
      if (!(await installed) || !service) return false;
      try { await service.setTitle(text); return true; } catch { return false; }
    },
    /** The title the window bears, or null without a native window. */
    title: async () => { if (!(await installed) || !service) return null; try { return await service.title(); } catch { return null; } },
    /** The window service of the application once it answers, null in a browser: what opens the window of a view. */
    windows: installed.then((ok) => (ok ? service : null)),
    /** Whether the window shows native menus: false until `installed` says so, and in a browser. */
    get native() { return Boolean(service); },
    /**
     * Shows a native context menu at a point of the page and resolves with the id chosen, or null when it is dismissed.
     * Undefined where there is no native menu (a browser keeps its own).
     */
    contextMenu: async (entries, x, y) => (service ? service.contextMenu(entries, x, y) : undefined),
    /** Chooses in the context menu being shown, as the person does (the specs). */
    activateContext: async (id) => { if (!service) throw new Error("This page has no native menu"); await service.activate("context", id); },
    /** Chooses the entry in the native menu itself, as the person does: the selection comes back from the window. */
    activate: async (id) => { if (!service) throw new Error("This page has no native menu"); await service.activate("application", id); },
  };
};
