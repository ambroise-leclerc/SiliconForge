// Matrix keypad 4x4: a plate with 16 keys that sink under the pointer or the keys of the computer keyboard when the keypad
// has the focus (0-9, A-D, * and #; the shortcuts of the editor do not hear them then).
"use strict";

SiliconForge.components.define("keypad-4x4", {
  create(ctx, component) {
    const layout = [["1", "2", "3", "A"], ["4", "5", "6", "B"], ["7", "8", "9", "C"], ["*", "0", "#", "D"]];
    const stateOf = (key) => (key === "*" ? "keyStar" : key === "#" ? "keyHash" : "key" + key);
    const origin = ctx.at.r1;
    const offset = component.view.offset ?? [0, -112];
    const left = origin.x + offset[0], top = origin.y + offset[1];
    ctx.layer.classList.add("bb-keypad");
    ctx.layer.setAttribute("tabindex", "0");
    ctx.layer.setAttribute("role", "group");
    ctx.layer.setAttribute("aria-label", "Keypad " + component.id);
    for (const name of ["r1", "r2", "r3", "r4", "c1", "c2", "c3", "c4"])
      ctx.el("line", {x1: ctx.at[name].x, y1: ctx.at[name].y, x2: left + 6 + (ctx.at[name].x - origin.x) * 0.55, y2: top + 96, class: "bb-lead"}, ctx.layer);
    ctx.el("rect", {x: left - 4, y: top - 4, width: 100, height: 100, rx: 6, class: "bb-keypad-body"}, ctx.layer);
    const keys = new Map();
    layout.forEach((row, r) => row.forEach((label, c) => {
      const key = ctx.el("g", {class: "bb-keypad-key", role: "button", "aria-label": "Key " + label, "data-key": label}, ctx.layer);
      ctx.el("rect", {x: left + c * 24, y: top + r * 24, width: 20, height: 20, rx: 3, class: "bb-keypad-cap"}, key);
      ctx.el("text", {x: left + c * 24 + 10, y: top + r * 24 + 14, class: "bb-keypad-label", "text-anchor": "middle"}, key, label);
      keys.set(label, key);
    }));
    const hold = (label, down) => {
      const key = keys.get(label);
      if (!key || key.classList.contains("down") === down) return;
      key.classList.toggle("down", down);
      ctx.set(stateOf(label), down ? 1 : 0);
    };
    for (const [label, key] of keys) {
      key.addEventListener("pointerdown", (event) => { ctx.capture(key, event); hold(label, true); });
      key.addEventListener("pointerup", () => hold(label, false));
      key.addEventListener("pointercancel", () => hold(label, false));
    }
    const labelOf = (event) => (event.key.length === 1 ? event.key.toUpperCase() : "");
    ctx.layer.addEventListener("keydown", (event) => {
      const label = labelOf(event);
      if (!keys.has(label) || event.ctrlKey || event.metaKey || event.altKey) return;
      event.preventDefault();
      event.stopPropagation();
      hold(label, true);
    });
    ctx.layer.addEventListener("keyup", (event) => { const label = labelOf(event); if (keys.has(label)) { event.stopPropagation(); hold(label, false); } });
    ctx.layer.addEventListener("blur", () => { for (const label of keys.keys()) hold(label, false); });
    ctx.el("title", {}, ctx.layer, component.id + ": keypad 4x4");
    return { update(state) { for (const [label, key] of keys) key.classList.toggle("down", Boolean(state[stateOf(label)])); } };
  },
});
