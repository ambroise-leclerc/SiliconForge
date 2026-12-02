// DIP switch (one drawing for the three DIP types, generated from this model): a red body with white numbered levers, each flipped by a click;
// dragging over several levers flips them in one gesture.
"use strict";

SiliconForge.components.define("dip-switch-8", {
  create(ctx, component) {
    const count = 8;
    const first = ctx.at.a1, last = ctx.at["a" + count];
    const top = Math.min(first.y, ctx.at.b1.y), height = Math.abs(first.y - ctx.at.b1.y);
    const middle = top + height / 2;
    ctx.layer.classList.add("bb-dip-switch");
    ctx.layer.setAttribute("role", "group");
    ctx.layer.setAttribute("aria-label", "DIP switch " + component.id);
    for (let i = 1; i <= count; ++i)
      for (const side of ["a", "b"]) ctx.el("line", {x1: ctx.at[side + i].x, y1: ctx.at[side + i].y, x2: ctx.at[side + i].x, y2: middle, class: "bb-lead"}, ctx.layer);
    ctx.el("rect", {x: first.x - 8, y: middle - 14, width: last.x - first.x + 16, height: 28, rx: 3, class: "bb-dip-body"}, ctx.layer);
    const levers = [];
    const flip = (index, value) => {
      levers[index].classList.toggle("on", Boolean(value));
      levers[index].setAttribute("aria-checked", String(Boolean(value)));
      levers[index].querySelector(".bb-dip-knob").setAttribute("y", value ? middle - 11 : middle + 1);
    };
    for (let i = 1; i <= count; ++i) {
      const x = ctx.at["a" + i].x;
      const lever = ctx.el("g", {class: "bb-dip-lever", tabindex: "0", role: "switch", "aria-label": "Lever " + i, "data-lever": i}, ctx.layer);
      ctx.el("rect", {x: x - 4, y: middle - 12, width: 8, height: 24, rx: 2, class: "bb-dip-slot"}, lever);
      ctx.el("rect", {x: x - 3, y: middle + 1, width: 6, height: 10, rx: 1.5, class: "bb-dip-knob"}, lever);
      ctx.el("text", {x, y: middle - 15, class: "bb-dip-number", "text-anchor": "middle"}, lever, String(i));
      const toggle = () => { const next = !lever.classList.contains("on"); flip(i - 1, next); ctx.set("on" + i, next ? 1 : 0); };
      lever.addEventListener("click", toggle);
      lever.addEventListener("keydown", (event) => { if (event.key === " " || event.key === "Enter") { event.preventDefault(); event.stopPropagation(); toggle(); } });
      levers.push(lever);
    }
    let dragged = new Set();
    // No capture of the pointer: it would send the click to the whole part instead of the lever under it.
    ctx.layer.addEventListener("pointerdown", () => { dragged = new Set(); });
    ctx.layer.addEventListener("pointermove", (event) => {
      if (!(event.buttons & 1)) return;
      const lever = document.elementFromPoint(event.clientX, event.clientY)?.closest?.(".bb-dip-lever");
      if (lever && ctx.layer.contains(lever) && !dragged.has(lever)) { dragged.add(lever); if (dragged.size > 1) lever.dispatchEvent(new MouseEvent("click")); }
    });
    ctx.el("title", {}, ctx.layer, component.id + ": DIP switch of " + count + " levers");
    return { update(state) { for (let i = 1; i <= count; ++i) flip(i - 1, state["on" + i]); } };
  },
});
