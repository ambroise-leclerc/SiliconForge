// The application menu of the native window: File, View, Simulation and Help, in the menu bar of the system (macOS) or of
// the window (Windows, Linux). WebFront keeps its own Application and Edit menus before them, so copy and paste stay those
// of the system. A page shown in a browser has no such menu: the service refuses it (window.notEmbedded) and the page
// keeps its buttons. Each entry does what a control of the page does, so the menu adds no behaviour of its own.
//
// The entries that open a file (firmware, circuit, MCU description) ask the application for a dialog of the system
// (sf.chooseFile): a file chooser of the page opens only on a gesture of the person in the page, which a choice in a
// native menu is not.
import {Registry} from "./registry.js";

export const createMenu = ({examples = [], openShortcuts, openFile, arrange, detach, only = null} = {}) => {
  const $ = (id) => document.getElementById(id);
  const click = (id) => () => $(id)?.click();
  /** Chooses in a list of the page, as the person does. */
  const pick = (id, value) => () => { const select = $(id); select.value = value; select.dispatchEvent(new Event("change", {bubbles: true})); };
  const speeds = [...$("speed").options].map((option) => ({value: option.value, label: option.textContent.trim()}));
  const shown = (id) => { const element = $(id); return Boolean(element) && !element.hidden; };
  const registry = Registry;
  /**
   * Declares a command (ui/registry.js): what choosing it does and where the menu shows it. The ids are stable: the
   * specs and the agents choose by id. The order of the declarations is the order of the entries.
   */
  const command = (id, label, run, menu, more = {}) => registry.commands.register({id, label, run, menu, ...more});
  command("file.new", "New Circuit…", click("circuit-new"), ["File"], {shortcut: "CmdOrCtrl+N"});
  for (const example of examples) command(`file.example.${example.id}`, example.title, pick("example-select", example.id), ["File", "Open Example"]);
  command("file.openFirmware", "Open Firmware…", () => openFile?.("firmware"), ["File"], {shortcut: "CmdOrCtrl+O", separator: true});
  command("file.openCircuit", "Open Circuit…", () => openFile?.("circuit"), ["File"]);
  command("file.openMcu", "Open MCU Description…", () => openFile?.("mcu"), ["File"]);
  command("file.save", "Save", click("circuit-save"), ["File"], {separator: true});
  command("file.saveAs", "Save As…", click("circuit-save-as"), ["File"]);
  command("file.export", "Export…", click("circuit-export"), ["File"]);
  command("view.breadboard", "Breadboard", click("tab-breadboard"), ["View"], {shortcut: "CmdOrCtrl+1"});
  command("view.pinout", "Pinout", click("tab-pinout"), ["View"], {shortcut: "CmdOrCtrl+2"});
  command("view.pins", "Pins", click("tab-pins"), ["View"], {shortcut: "CmdOrCtrl+3"});
  // The panels of the registry: an entry that shows each tab this session has, and one that gives each a window.
  const tabbed = registry.panels.all.filter((panel) => panel.show);
  tabbed.forEach((panel, index) => command(panel.show.command, panel.show.label, click(panel.tab), ["View"],
                                           {separator: index === 0, when: index === 0 ? undefined : () => shown(panel.tab)}));
  command("view.focus", "Focus on the Board", click("focus-toggle"), ["View"], {shortcut: "CmdOrCtrl+Shift+M", separator: true});
  for (const [choice, label] of [["auto", "From the Width of the Window"], ["compact", "Laptop"], ["standard", "Standard"], ["wide", "Large Screen"]]) {
    command(`view.arrangement.${choice}`, label, () => arrange?.(choice), ["View", "Arrangement"]);
  }
  for (const panel of registry.panels.all.filter((candidate) => candidate.detach)) {
    command(panel.detach.command, panel.detach.label, panel.id === "instruments" ? click(panel.button) : () => detach?.(panel.id), ["View"]);
  }
  command("view.theme", "Light / Dark Theme", click("theme"), ["View"]);
  command("simulation.run", "Run / Pause", click("run"), ["Simulation"]);
  command("simulation.step", "Step", click("step"), ["Simulation"]);
  command("simulation.reset", "Reset", click("reset"), ["Simulation"]);
  speeds.forEach((speed, index) => command(`simulation.speed.${speed.value}`, speed.label, pick("speed", speed.value), ["Simulation", "Speed"], {lead: index === 0}));
  command("help.welcome", "Welcome…", click("welcome-open"), ["Help"]);
  command("help.shortcuts", "Keyboard Shortcuts", () => openShortcuts?.(), ["Help"]);

  const separator = {separator: true};
  /** The tree of the application menu, from the commands that say where they are shown. */
  const tree = () => {
    const top = [];
    for (const entry of registry.commands.all) {
      if (!entry.menu || entry.when?.() === false) continue;
      let level = top;
      entry.menu.forEach((label, depth) => {
        let submenu = level.find((item) => item.items && item.label === label);
        if (!submenu) {
          if (entry.lead && depth === entry.menu.length - 1) level.push(separator);
          submenu = {label, items: []};
          level.push(submenu);
        }
        level = submenu.items;
      });
      if (entry.separator) level.push(separator);
      level.push({id: entry.id, label: entry.label, ...(entry.shortcut ? {shortcut: entry.shortcut} : {})});
    }
    return top;
  };
  const items = tree();
  const choose = (id) => { registry.commands.get(id)?.run?.(); };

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
    get ids() { return registry.commands.all.filter((entry) => entry.menu).map((entry) => entry.id); },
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
