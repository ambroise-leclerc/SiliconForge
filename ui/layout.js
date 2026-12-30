// The separators of the work area: one between the board and the instruments, one between them and the side column. A
// drag, or the arrows when a separator has the focus, gives a size to the instruments or to the column; a double click or
// Home gives back the size of the style sheet. The sizes are kept for the next window, apart for the column of the Bench
// tab and for the wide one of the Terminal and the Sources. Under 1000 px the panels stack and there is no separator.
import {Prefs} from "./prefs.js";

export const createLayout = (workspace) => {
  const storage = "siliconforge.layout";
  const step = 16;
  const limits = {side: [280, 0.62], instruments: [150, 0.7]};  // Pixels at least, share of the work area at most
  const prefs = Prefs;
  let sizes = {};
  const read = () => { try { sizes = JSON.parse(prefs.get(storage) ?? "{}") ?? {}; } catch { sizes = {}; } };
  read();
  const wide = () => workspace.classList.contains("wide");
  /** What a separator sizes now: the column of the Bench tab or the wide one, and the instruments. */
  const key = (name) => (name === "side" && wide() ? "sideWide" : name);
  const property = (name) => ({side: "--side-width", sideWide: "--side-wide", instruments: "--instruments-height"})[key(name)];
  const extent = (name) => {
    // What the panels share: the work area without its padding.
    const box = workspace.getBoundingClientRect(), style = getComputedStyle(workspace);
    const padding = (a, b) => (Number.parseFloat(style[a]) || 0) + (Number.parseFloat(style[b]) || 0);
    return name === "instruments" ? box.height - padding("paddingTop", "paddingBottom") : box.width - padding("paddingLeft", "paddingRight");
  };
  const boardMinimum = 330;  // The 320 px the style sheet keeps for the board, and the gap under it
  /** The most a panel may take in the work area as it is now: a share of it, and for the instruments what the board leaves. */
  const wideMinimum = 420;  // The minimum of the track of the wide column of the Terminal and the Sources (style.css)
  /** The room a panel may take in the work area as it is now: a share of it, and for the instruments what the board leaves. */
  const room = (name) => {
    const share = limits[name][1], space = extent(name);
    return name === "instruments" ? Math.min(space * share, space - boardMinimum) : space * share;
  };
  const bounded = (value, low, name) => Math.round(Math.max(low, Math.min(value, room(name))));
  const least = (name) => (name === "side" && wide() ? wideMinimum : limits[name][0]);
  const most = (name) => Math.max(least(name), Math.round(room(name)));
  const clamp = (name, value) => bounded(value, least(name), name);
  /** The sizes chosen are kept as chosen, and applied within what the work area allows now: a window made smaller, or
      opened smaller than the one they were chosen in, never gives a panel the place of the board. Each column is bounded as
      itself, whichever tab is shown now. */
  const given = new Set();  // The variables this module set on the work area
  const apply = () => {
    for (const [saved, name, variable, low] of [["side", "side", "--side-width", limits.side[0]], ["sideWide", "side", "--side-wide", wideMinimum],
                                                ["instruments", "instruments", "--instruments-height", limits.instruments[0]]]) {
      // Only a size given here is taken back: the variable may hold a size of someone else's (a spec, a style of the page).
      if (Number.isFinite(sizes[saved])) { workspace.style.setProperty(variable, `${bounded(sizes[saved], low, name)}px`); given.add(variable); }
      else if (given.delete(variable)) workspace.style.removeProperty(variable);
    }
  };
  const save = () => prefs.set(storage, JSON.stringify(sizes));
  const current = (name) => {
    const panel = workspace.querySelector(name === "instruments" ? ".instruments" : ".side").getBoundingClientRect();
    return name === "instruments" ? panel.height : panel.width;
  };
  /** The size a panel is going to: the one chosen, which a column still moving to it has not reached yet. */
  const target = (name) => (Number.isFinite(sizes[key(name)]) ? clamp(name, sizes[key(name)]) : current(name));
  const set = (name, value) => {
    sizes[key(name)] = clamp(name, value);
    apply();
    save();
    describe();
  };
  const reset = (name) => {
    if (name) delete sizes[key(name)]; else sizes = {};
    apply();
    save();
    describe();
  };

  const separators = {};
  const describe = () => {
    for (const [name, element] of Object.entries(separators)) {
      element.setAttribute("aria-valuemin", String(least(name)));
      element.setAttribute("aria-valuemax", String(most(name)));
      element.setAttribute("aria-valuenow", String(Math.round(current(name))));
    }
  };
  const make = (name, label, orientation) => {
    const element = document.createElement("div");
    element.className = `splitter splitter-${name}`;
    element.setAttribute("role", "separator");
    element.setAttribute("aria-orientation", orientation);
    element.setAttribute("aria-label", label);
    element.title = `${label}: drag, or the arrows; double click for the default size`;
    element.tabIndex = 0;
    // The panel grows when the separator goes towards the board: up for the instruments, left for the column.
    const along = (event) => (name === "instruments" ? event.clientY : event.clientX);
    element.addEventListener("pointerdown", (event) => {
      if (event.button !== 0) return;
      event.preventDefault();
      const from = along(event), size = current(name);
      element.setPointerCapture(event.pointerId);
      element.classList.add("dragging");
      // On a large screen the column is at the left of the board: it grows when its separator goes right.
      const sign = () => (name === "side" && arrangement.mode === "wide" ? -1 : 1);
      const move = (moved) => set(name, size + sign() * (from - along(moved)));
      const end = () => {
        element.classList.remove("dragging");
        element.removeEventListener("pointermove", move);
        element.removeEventListener("pointerup", end);
        element.removeEventListener("pointercancel", end);
      };
      element.addEventListener("pointermove", move);
      element.addEventListener("pointerup", end);
      element.addEventListener("pointercancel", end);
    });
    element.addEventListener("dblclick", () => reset(name));
    element.addEventListener("keydown", (event) => {
      const left = name === "side" && arrangement.mode === "wide";
      const grow = name === "instruments" ? "ArrowUp" : left ? "ArrowRight" : "ArrowLeft", shrink = name === "instruments" ? "ArrowDown" : left ? "ArrowLeft" : "ArrowRight";
      if (event.key === grow || event.key === shrink) set(name, target(name) + (event.key === grow ? step : -step) * (event.shiftKey ? 4 : 1));
      else if (event.key === "Home") reset(name);
      else return;
      event.preventDefault();
      event.stopPropagation();
    });
    workspace.append(element);
    separators[name] = element;
  };
  // The arrangement of the panels: the one of a laptop ("compact": lower instruments, a narrower column), the usual one
  // ("standard"), and the one of a large screen ("wide": the column at the left of the board, the devices of the bench
  // side by side under it, the inspector in a column of its own at the right of the board). "auto" takes the one of a
  // large screen in a wide window, the one of a laptop in a narrow one and the usual one between; the person may
  // choose any of the three, and the choice is kept.
  const arrangementKey = "siliconforge.arrangement";
  const arrangements = ["compact", "standard", "wide"];
  const listeners = new Set();
  const arrangement = {
    choice: "auto",
    mode: "standard",
    /** The arrangement the width of the window calls for. */
    // Told from the width of the window: a large screen from 1800 px, a laptop under 1200 px (a window shrunk, or
    // beside another one: the default window, 1480 px, and one of 1280 px keep the usual arrangement).
    fitting: (width = window.innerWidth) => (width >= 1800 ? "wide" : width < 1200 ? "compact" : "standard"),
    /** The arrangement to show: the window of a detached view (ui/views.js) has one panel and nothing to arrange. */
    wanted: () => (document.documentElement.dataset.only ? "standard" : arrangement.choice === "auto" ? arrangement.fitting() : arrangement.choice),
    refresh() {
      const mode = arrangement.wanted();
      if (mode === arrangement.mode && workspace.dataset.arrangement === mode) return;
      arrangement.mode = mode;
      workspace.dataset.arrangement = mode;
      apply();
      describe();
      for (const listener of listeners) listener(mode);
    },
    /** "auto", or one of "compact", "standard", "wide". */
    choose(choice) {
      arrangement.choice = arrangements.includes(choice) ? choice : "auto";
      prefs.set(arrangementKey, arrangement.choice);
      arrangement.refresh();
    },
    read() { const kept = prefs.get(arrangementKey); arrangement.choice = arrangements.includes(kept) ? kept : "auto"; },
  };
  arrangement.read();
  arrangement.mode = arrangement.wanted();
  workspace.dataset.arrangement = arrangement.mode;
  prefs.onRestore(arrangementKey, () => { arrangement.read(); arrangement.refresh(); });
  window.addEventListener("resize", () => arrangement.refresh());
  make("instruments", "Height of the instruments", "horizontal");
  make("side", "Width of the side column", "vertical");
  apply();
  describe();
  new ResizeObserver(() => { apply(); describe(); }).observe(workspace);
  // An observer is called when the window draws, which a window that is hidden or behind others does not: the event of
  // the window does not wait for it.
  window.addEventListener("resize", () => { apply(); describe(); });
  // What a separator says of its panel follows the panel: a column takes 180 ms to reach its width, and the Terminal tab
  // changes both the column and its limits without the work area changing size.
  const panels = new ResizeObserver(describe);
  for (const selector of [".side", ".instruments"]) panels.observe(workspace.querySelector(selector));
  new MutationObserver(describe).observe(workspace, {attributes: true, attributeFilter: ["class"]});

  // The sizes the application kept from the last window arrive after the first layout.
  prefs.onRestore(storage, () => { read(); apply(); describe(); });

  return {
    /** The sizes the person chose, in pixels: {side?, sideWide?, instruments?}. */
    get sizes() { return {...sizes}; },
    separators,
    /** Gives `name` ("side" or "instruments") a size in pixels, within its limits. */
    set,
    /** Back to the size of the style sheet, for one separator or for all. */
    reset,
    /** The arrangement of the panels: `mode` ("compact", "standard" or "wide"), `choice` ("auto" or a mode), `choose(choice)`. */
    arrangement: {
      get mode() { return arrangement.mode; },
      get choice() { return arrangement.choice; },
      choose: arrangement.choose,
      /** The arrangement a window of `width` pixels calls for when the choice is "auto". */
      fitting: (width) => arrangement.fitting(width),
      /** `listener(mode)` is called when the arrangement changes. */
      onChange(listener) { listeners.add(listener); },
    },
  };
};
