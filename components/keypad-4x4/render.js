// Matrix keypad 4x4: a floating plate with 16 keys, linked by a ribbon to its eight holes. A key sinks under the pointer,
// or under the keys of the computer keyboard while the keypad has the focus (the characters of its layout; the shortcuts of
// the editor do not hear them then).
"use strict";

SiliconForge.components.define("keypad-4x4", {
  create(ctx, component) {
    const characters = [...String(component.properties?.layout ?? "123A/456B/789C/*0#D")].filter((c) => c !== "/");
    const names = ["r1", "r2", "r3", "r4", "c1", "c2", "c3", "c4"];
    const points = names.map((name) => ctx.at[name]);
    const middle = (Math.min(...points.map((p) => p.x)) + Math.max(...points.map((p) => p.x))) / 2;
    const left = middle - 46, top = Math.min(...points.map((p) => p.y)) - 150;
    ctx.layer.classList.add("bb-keypad");
    ctx.layer.setAttribute("tabindex", "0");
    ctx.layer.setAttribute("role", "group");
    ctx.layer.setAttribute("aria-label", "Keypad " + component.id);
    const host = ctx.plate?.(component.id) ?? ctx.layer;
    const ribbon = ctx.el("g", {class: "bb-keypad-ribbon", "pointer-events": "none"}, host);
    const plate = ctx.el("g", {class: "bb-keypad-module", "data-component": component.id}, host);
    ctx.el("rect", {x: left - 6, y: top - 6, width: 104, height: 106, rx: 6, class: "bb-keypad-body"}, plate);
    const leads = names.map((name) => ctx.el("path", {class: "bb-keypad-lead", "data-terminal": name}, ribbon));
    const place = (dx, dy) => leads.forEach((lead, i) => {
      const from = {x: middle - 21 + i * 6 + dx, y: top + 100 + dy}, to = points[i];
      const bend = Math.max(12, Math.abs(to.y - from.y) / 2);
      lead.setAttribute("d", `M ${from.x} ${from.y} C ${from.x} ${from.y + bend} ${to.x} ${to.y - bend} ${to.x} ${to.y}`);
    });
    place(0, 0);
    ctx.floating?.(plate, component.id, place);
    for (const point of points) ctx.el("circle", {cx: point.x, cy: point.y, r: 4, class: "bb-probe-ring"}, ctx.layer);

    let held = 0;  // The place of the key held, from 1; 0 for none
    const keys = [];
    const show = (value) => { held = value; keys.forEach((key, i) => { key.classList.toggle("down", value === i + 1); key.setAttribute("aria-pressed", String(value === i + 1)); }); };
    const hold = (index) => { if (held !== index) { show(index); ctx.set("key", index); } };
    const lift = (index) => { if (held === index) hold(0); };
    characters.forEach((label, i) => {
      const x = left + (i % 4) * 24, y = top + Math.floor(i / 4) * 24;
      const key = ctx.el("g", {class: "bb-keypad-key bb-control", role: "button", "aria-label": "Key " + label, "aria-pressed": "false", "data-key": label}, plate);
      ctx.el("rect", {x, y, width: 20, height: 20, rx: 3, class: "bb-keypad-cap"}, key);
      ctx.el("text", {x: x + 10, y: y + 14, class: "bb-keypad-label", "text-anchor": "middle"}, key, label);
      key.addEventListener("pointerdown", (event) => {
        if (event.button !== 0) return;
        event.preventDefault();
        event.stopPropagation();  // A key does not drag the plate
        ctx.layer.focus({preventScroll: true});
        ctx.capture(key, event);
        hold(i + 1);
      });
      key.addEventListener("pointerup", () => lift(i + 1));
      key.addEventListener("pointercancel", () => lift(i + 1));
      keys.push(key);
    });
    plate.addEventListener("pointerup", () => ctx.layer.focus({preventScroll: true}));
    const indexOf = (event) => {
      if (event.key.length !== 1) return 0;
      const exact = characters.indexOf(event.key);
      return exact >= 0 ? exact + 1 : characters.findIndex((c) => c.toUpperCase() === event.key.toUpperCase()) + 1;
    };
    ctx.layer.addEventListener("keydown", (event) => {
      const index = indexOf(event);
      if (!index || event.ctrlKey || event.metaKey || event.altKey) return;
      event.preventDefault();
      event.stopPropagation();
      if (!event.repeat) hold(index);
    });
    ctx.layer.addEventListener("keyup", (event) => { const index = indexOf(event); if (index) { event.stopPropagation(); lift(index); } });
    ctx.layer.addEventListener("focus", () => plate.classList.add("focused"));
    ctx.layer.addEventListener("blur", () => { plate.classList.remove("focused"); if (held) hold(0); });
    ctx.el("title", {}, plate, component.id + ": keypad 4x4");
    return { update(state) { show(Number(state.key ?? 0)); } };
  },
});
