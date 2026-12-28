// The registry of the page (#307): what a panel is and what a command is are said once, here, and the windows of the
// views (ui/views.js), the application menu (ui/menu.js) and the commands of the palette are drawn from it. An
// environment (a microcontroller, an FPGA) will declare its panels and its commands the same way.
//
// A panel: {id, title, region, window: {width, height}, tab, button, holds, show: {command, label}, detach: {command,
// label}}. `tab` and `button` are the ids of the controls of the page that show it or give it a window of its own;
// `holds` names the panels it contains, which are not in a window of their own while it is.
//
// A command: {id, label, run, menu: [path], shortcut, separator, lead, when}. `menu` is where the application menu
// shows it; `separator` puts a separator before it, `lead` before the submenu it opens; `when()` false keeps it out of
// the menu while it can still be run by its id.
"use strict";

window.SiliconForgeRegistry = (() => {
  const store = (what) => {
    const entries = new Map();
    return {
      /** Adds an entry and returns its id; an id is registered once. */
      register(entry) {
        if (typeof entry?.id !== "string" || !entry.id) throw new Error(`${what} needs an id`);
        if (entries.has(entry.id)) throw new Error(`${what} ${entry.id} is already registered`);
        entries.set(entry.id, Object.freeze({...entry}));
        return entry.id;
      },
      get: (id) => entries.get(id) ?? null,
      has: (id) => entries.has(id),
      /** The entries, in the order they were registered: the order of the tabs and of the menus. */
      get all() { return [...entries.values()]; },
      get ids() { return [...entries.keys()]; },
    };
  };
  const panels = store("A panel");
  const commands = store("A command");

  // The panels of the page as it is today. Their order is that of the entries of the View menu.
  for (const panel of [
    {id: "instruments", title: "Instruments", region: "instruments", window: {width: 1100, height: 560}, button: "detach-instruments",
     detach: {command: "view.detachInstruments", label: "Instruments in Their Own Window"}},
    {id: "side", title: "Monitor", region: "side", window: {width: 640, height: 860}, holds: ["bench", "terminal", "editor", "serial"],
     detach: {command: "view.detachSide", label: "Side Column in Its Own Window"}},
    {id: "bench", title: "Bench", region: "side", window: {width: 520, height: 860}, tab: "bench-tab", holds: ["serial"],
     show: {command: "view.bench", label: "Bench"}, detach: {command: "view.detachBench", label: "Bench in Its Own Window"}},
    {id: "terminal", title: "Terminal", region: "side", window: {width: 900, height: 640}, tab: "terminal-toggle",
     show: {command: "view.terminal", label: "Terminal"}, detach: {command: "view.detachTerminal", label: "Terminal in Its Own Window"}},
    {id: "editor", title: "Sources", region: "side", window: {width: 1000, height: 800}, tab: "editor-toggle",
     show: {command: "view.sources", label: "Sources"}, detach: {command: "view.detachSources", label: "Sources in Their Own Window"}},
    {id: "serial", title: "Serial monitor", region: "bench", window: {width: 560, height: 640}, button: "detach-serial",
     detach: {command: "view.detachSerial", label: "Serial Monitor in Its Own Window"}},
  ]) panels.register({holds: [], ...panel});

  return {panels, commands};
})();
