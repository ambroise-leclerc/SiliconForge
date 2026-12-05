// DIP switch, one drawing for the three types (2, 4 and 8 levers): the build serves this file for dip-switch-4 and
// dip-switch-8 too (their render-from). A red body with white numbered levers, each flipped by a click; a drag over several
// levers flips them in one gesture.
"use strict";

for (const count of [2, 4, 8]) SiliconForge.components.define(`dip-switch-${count}`, {
  create(ctx, component) {
    const first = ctx.at.a1, last = ctx.at["a" + count];
    const top = Math.min(first.y, ctx.at.b1.y), height = Math.abs(first.y - ctx.at.b1.y);
    const middle = top + height / 2;
    ctx.layer.classList.add("bb-dip-switch");
    ctx.layer.setAttribute("role", "group");
    ctx.layer.setAttribute("aria-label", "DIP switch " + component.id);
    for (let i = 1; i <= count; ++i)
      for (const side of ["a", "b"]) ctx.el("line", {x1: ctx.at[side + i].x, y1: ctx.at[side + i].y, x2: ctx.at[side + i].x, y2: middle, class: "bb-lead"}, ctx.layer);
    ctx.el("rect", {x: first.x - 8, y: middle - 20, width: last.x - first.x + 16, height: 34, rx: 3, class: "bb-dip-body"}, ctx.layer);
    const levers = [];
    const show = (index, value) => {
      levers[index].classList.toggle("on", Boolean(value));
      levers[index].setAttribute("aria-checked", String(Boolean(value)));
      levers[index].querySelector(".bb-dip-knob").setAttribute("y", value ? middle - 11 : middle + 1);
    };
    const toggle = (lever) => {
      const i = Number(lever.dataset.lever), next = !lever.classList.contains("on");
      show(i - 1, next);
      ctx.set("on" + i, next ? 1 : 0);
    };
    let swept = null;  // The levers the present drag has flipped
    for (let i = 1; i <= count; ++i) {
      const x = ctx.at["a" + i].x;
      const lever = ctx.el("g", {class: "bb-dip-lever bb-control", tabindex: "0", role: "switch", "aria-label": "Lever " + i, "aria-checked": "false", "data-lever": i}, ctx.layer);
      ctx.el("rect", {x: x - 4, y: middle - 12, width: 8, height: 24, rx: 2, class: "bb-dip-slot"}, lever);
      ctx.el("rect", {x: x - 3, y: middle + 1, width: 6, height: 10, rx: 1.5, class: "bb-dip-knob"}, lever);
      ctx.el("text", {x, y: middle - 14, class: "bb-dip-number", "text-anchor": "middle"}, lever, String(i));
      lever.addEventListener("pointerdown", (event) => {
        if (event.button !== 0) return;
        try { lever.releasePointerCapture(event.pointerId); } catch { /* No implicit capture */ }
        swept = new Set([lever]);
        toggle(lever);
      });
      // The click of a pointer is the press already taken; one without a pointer (a screen reader, a script) flips.
      lever.addEventListener("click", (event) => { if (!event.detail) toggle(lever); });
      lever.addEventListener("keydown", (event) => { if (event.key === " " || event.key === "Enter") { event.preventDefault(); event.stopPropagation(); toggle(lever); } });
      levers.push(lever);
    }
    ctx.layer.addEventListener("pointermove", (event) => {
      if (!swept) return;
      if (!(event.buttons & 1)) { swept = null; return; }
      const lever = document.elementFromPoint(event.clientX, event.clientY)?.closest?.(".bb-dip-lever") ?? event.target.closest?.(".bb-dip-lever");
      if (lever && ctx.layer.contains(lever) && !swept.has(lever)) { swept.add(lever); toggle(lever); }
    });
    ctx.layer.addEventListener("pointerup", () => (swept = null));
    ctx.layer.addEventListener("pointercancel", () => (swept = null));
    ctx.el("title", {}, ctx.layer, component.id + ": DIP switch of " + count + " levers");
    return { update(state) { for (let i = 1; i <= count; ++i) show(i - 1, state["on" + i]); } };
  },
});
