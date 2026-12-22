// The separators of the work area: one between the board and the instruments, one between them and the side column. A
// drag, or the arrows when a separator has the focus, gives a size to the instruments or to the column; a double click or
// Home gives back the size of the style sheet. The sizes are kept for the next window, apart for the column of the Bench
// tab and for the wide one of the Terminal and the Sources. Under 1000 px the panels stack and there is no separator.
"use strict";

window.SiliconForgeLayout = (workspace) => {
  const storage = "siliconforge.layout";
  const step = 16;
  const limits = {side: [280, 0.62], instruments: [150, 0.7]};  // Pixels at least, share of the work area at most
  let sizes = {};
  try { sizes = JSON.parse(localStorage.getItem(storage) ?? "{}") ?? {}; } catch { /* Storage may be unavailable */ }
  const wide = () => workspace.classList.contains("wide");
  /** What a separator sizes now: the column of the Bench tab or the wide one, and the instruments. */
  const key = (name) => (name === "side" && wide() ? "sideWide" : name);
  const property = (name) => ({side: "--side-width", sideWide: "--side-wide", instruments: "--instruments-height"})[key(name)];
  const extent = (name) => {
    const box = workspace.getBoundingClientRect();
    return name === "instruments" ? box.height : box.width;
  };
  const clamp = (name, value) => {
    const [low, share] = limits[name];
    return Math.round(Math.max(low, Math.min(value, extent(name) * share)));
  };
  const apply = () => {
    for (const [name, variable] of [["side", "--side-width"], ["sideWide", "--side-wide"], ["instruments", "--instruments-height"]]) {
      if (Number.isFinite(sizes[name])) workspace.style.setProperty(variable, `${sizes[name]}px`);
      else workspace.style.removeProperty(variable);
    }
  };
  const save = () => { try { localStorage.setItem(storage, JSON.stringify(sizes)); } catch { /* Storage may be unavailable */ } };
  const current = (name) => {
    const panel = workspace.querySelector(name === "instruments" ? ".instruments" : ".side").getBoundingClientRect();
    return name === "instruments" ? panel.height : panel.width;
  };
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
      const [low, share] = limits[name];
      element.setAttribute("aria-valuemin", String(low));
      element.setAttribute("aria-valuemax", String(Math.round(extent(name) * share)));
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
      const move = (moved) => set(name, size + (from - along(moved)));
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
      const grow = name === "instruments" ? "ArrowUp" : "ArrowLeft", shrink = name === "instruments" ? "ArrowDown" : "ArrowRight";
      if (event.key === grow || event.key === shrink) set(name, current(name) + (event.key === grow ? step : -step) * (event.shiftKey ? 4 : 1));
      else if (event.key === "Home") reset(name);
      else return;
      event.preventDefault();
      event.stopPropagation();
    });
    workspace.append(element);
    separators[name] = element;
  };
  make("instruments", "Height of the instruments", "horizontal");
  make("side", "Width of the side column", "vertical");
  apply();
  describe();
  new ResizeObserver(describe).observe(workspace);

  return {
    /** The sizes the person chose, in pixels: {side?, sideWide?, instruments?}. */
    get sizes() { return {...sizes}; },
    separators,
    /** Gives `name` ("side" or "instruments") a size in pixels, within its limits. */
    set,
    /** Back to the size of the style sheet, for one separator or for all. */
    reset,
  };
};
