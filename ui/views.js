// The views that leave the main window for a window of their own: the instruments (analyser, oscilloscope and the
// devices of the bench), the side column (bench and serial monitor, terminal, sources) and each tab of that column by
// itself, and the serial monitor of the Bench tab alone. The column, its tabs and the serial monitor exclude each other
// where one holds the other: detaching one brings the other back. A detached view is the same
// page, asked for one view only (index.html?view=instruments): it is fed as every page is, and the main window gives
// the place to the board. Closing the window of a view brings its panel back. In the native window the view opens as a
// satellite window (WebFront's window service); in a browser, as another tab or window of the browser.
//
// The views detached are kept with the preferences: the next window opens them again.
"use strict";

window.SiliconForgeWindows = ({prefs, service, onChange, before, leaving, shownTab}) => {
  const storage = "siliconforge.detached";
  const known = {
    instruments: {title: "Instruments", width: 1100, height: 560, button: "detach-instruments"},
    side: {title: "Monitor", width: 640, height: 860},
    bench: {title: "Bench", width: 520, height: 860, tab: "bench-tab"},
    terminal: {title: "Terminal", width: 900, height: 640, tab: "terminal-toggle"},
    editor: {title: "Sources", width: 1000, height: 800, tab: "editor-toggle"},
    serial: {title: "Serial monitor", width: 560, height: 640, button: "detach-serial"},
  };
  // What a view holds of another: the two are not in a window of their own at once.
  const holds = {side: ["bench", "terminal", "editor", "serial"], bench: ["serial"]};
  const heldBy = (name) => Object.keys(holds).filter((other) => holds[other].includes(name));
  const tabNames = Object.keys(known).filter((name) => known[name].tab);
  const tabOf = (name) => document.getElementById(known[name].tab);
  const workspace = document.querySelector(".workspace");
  /** The view this page is, when it is a detached one; null for the main window. */
  const only = document.documentElement.dataset.only ?? null;
  /** The tab of the side column this page is, when it is the window of one tab. */
  const tab = document.documentElement.dataset.tab ?? null;
  const detached = new Set();
  // What a main window and its views tell each other (sf.tell) bears the name of the main window: another main page of
  // the same simulation, with views of its own, is not concerned.
  const owner = only ? new URLSearchParams(location.search).get("owner") ?? "" : Math.random().toString(36).slice(2, 10);
  const pageOf = (name) => `${location.pathname.replace(/^\/+/, "") || "index.html"}?view=${name}&owner=${owner}`;
  const nameOf = (page) => Object.keys(known).find((name) => pageOf(name) === page) ?? null;

  // What opens and closes the window of a view: the window service of the application, or the browser. The specs put
  // their own in its place, since the page under test is the only one a spec can have.
  const tabs = new Map();  // name -> the Window a browser opened
  let closedHandler = null;
  const browser = {
    async open(name) {
      const {width, height} = known[name];
      const opened = window.open(`${location.pathname}?view=${name}&owner=${owner}`, `siliconforge-${name}-${owner}`, `popup,width=${width},height=${height}`);
      if (!opened) throw new Error("The browser did not open the window (pop-ups blocked?)");
      tabs.set(name, opened);
    },
    async close(name) { tabs.get(name)?.close(); tabs.delete(name); },
    onClosed(handler) { closedHandler = handler; },
  };
  // A browser tells nothing of a window it closes: looked at twice a second while one is open.
  setInterval(() => {
    for (const [name, opened] of tabs) if (opened.closed) { tabs.delete(name); closedHandler?.(name); }
  }, 500);
  const native = (windows) => ({
    open: (name) => windows.openWindow(pageOf(name), {title: `${known[name].title} — SiliconForge`, width: known[name].width, height: known[name].height,
                                                     rememberAs: `siliconforge-${name}`, satellite: true}),
    close: (name) => windows.closeWindow(pageOf(name)),
    onClosed(handler) { windows.onWindowClosed((page) => { const name = nameOf(page); if (name) handler(name); }).catch(() => {}); },
  });
  let opener = null;
  const attachedBack = (name) => { if (detached.delete(name)) { show(); keep(); onChange?.(name, false); } };
  const use = (next) => { opener = next; opener.onClosed(attachedBack); };
  /** Resolved once the page knows what opens its windows. */
  const ready = Promise.resolve(service).then((windows) => { if (!opener) use(windows ? native(windows) : browser); });

  /** Whether this window has nothing of `name` to show: detached, or, for the column, each of its tabs gone. */
  const gone = (name) => detached.has(name) || (name === "side" && tabNames.every((other) => detached.has(other) || !tabOf(other) || tabOf(other).hidden));
  const show = () => {
    workspace.classList.toggle("detached-instruments", detached.has("instruments"));
    workspace.classList.toggle("detached-side", gone("side"));
    workspace.classList.toggle("detached-serial", detached.has("serial"));
    for (const name of ["serial"]) {
      const button = document.getElementById(known[name].button);
      if (button) button.setAttribute("aria-pressed", String(detached.has(name)));
    }
    // A tab in a window of its own leaves the tabs of the column.
    for (const name of tabNames) { if (tabOf(name)) tabOf(name).toggleAttribute("data-away", detached.has(name)); }
    const element = document.getElementById(known.instruments.button);
    if (element) {
      element.setAttribute("aria-pressed", String(detached.has("instruments")));
      element.classList.toggle("active", detached.has("instruments"));
    }
  };
  const keep = () => prefs.set(storage, JSON.stringify([...detached]));

  const api = {
    only,
    /** The tab of the side column this page shows alone, in the window of one tab; null elsewhere. */
    tab,
    /** The tabs of the side column, each of which has a window of its own when asked. */
    tabs: tabNames,
    gone,
    /** The name of the main window, which its views bear too: what they tell each other is theirs alone. */
    owner,
    names: Object.keys(known),
    /** How long the window of the sources is waited for when it is asked what it has not saved, before it is closed (ms). */
    patience: 2000,
    /** The views in a window of their own now. */
    get detached() { return [...detached]; },
    isDetached: (name) => detached.has(name),
    ready,
    /** Opens `name` in a window of its own and gives its place to the board. */
    async detach(name) {
      if (only || !(name in known) || detached.has(name)) return false;
      if (known[name].tab && (!tabOf(name) || tabOf(name).hidden)) return false;  // A tab this session has not
      await ready;
      // The column and its tabs exclude each other.
      let switched = false;  // Whether a window was closed for this one
      for (const other of [...(holds[name] ?? []), ...heldBy(name)]) switched = (await api.attach(other)) || switched;
      // What the page has to say first: a refusal (unsaved sources) is thrown, and nothing is opened.
      await before?.(name, switched);
      if (detached.has(name)) return false;
      await opener.open(name);
      detached.add(name);
      show();
      keep();
      onChange?.(name, true);
      return true;
    },
    /** Closes the window of `name`: its panel is back in the main window. */
    async attach(name) {
      if (!detached.has(name)) return false;
      await ready;
      // What the page does first: the window of the sources is asked for what it has not saved.
      try { await leaving?.(name); } catch (error) { console.warn(error.message ?? error); }
      if (!detached.has(name)) return false;  // Closed by hand meanwhile
      try { await opener.close(name); } catch (error) { console.warn(error.message ?? error); }
      attachedBack(name);
      return true;
    },
    toggle: (name) => (detached.has(name) ? api.attach(name) : api.detach(name)),
    /** Puts `next` ({open(name), close(name), onClosed(handler)}) in place of what opens the windows (the specs). */
    set opener(next) { use(next); },
    /** Opens again the views the last window had detached. */
    async restore() {
      if (only) return;
      await ready;
      let names = [];
      try { names = JSON.parse(prefs.get(storage) ?? "[]") ?? []; } catch { names = []; }
      for (const name of Array.isArray(names) ? names : []) {
        try { await api.detach(name); } catch (error) { console.warn(error.message ?? error); }
      }
    },
  };

  if (!only) {
    document.getElementById(known.instruments.button)?.addEventListener("click", () => api.toggle("instruments").catch((error) => console.warn(error.message ?? error)));
    document.getElementById(known.serial.button)?.addEventListener("click", () => api.toggle("serial").catch((error) => console.warn(error.message ?? error)));
    // The button of the column gives the tab shown a window of its own.
    document.getElementById("detach-tab")?.addEventListener("click", () => {
      const name = shownTab?.();
      if (name) api.detach(name).catch((error) => console.warn(error.message ?? error));
    });
    // The main window going away takes its views with it: a browser would leave them open on a page that is gone.
    window.addEventListener("pagehide", () => { for (const opened of tabs.values()) opened.close(); });
  }
  return api;
};
