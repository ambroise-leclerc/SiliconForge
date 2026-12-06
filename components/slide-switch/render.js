// Slide switch: the slider is dragged, or flips with a click, over a travel of 90 ms; the space bar and the arrows do it too.
"use strict";

SiliconForge.components.define("slide-switch", {
  create(ctx, component) {
    const a = ctx.at.a, common = ctx.at.common, b = ctx.at.b;
    const centre = {x: common.x, y: common.y - 20};
    ctx.layer.classList.add("bb-slide-switch");
    ctx.layer.setAttribute("tabindex", "0");
    ctx.layer.setAttribute("role", "switch");
    ctx.layer.setAttribute("aria-label", `Slide switch ${component.id}`);
    for (const point of [a, common, b]) ctx.el("line", {x1: point.x, y1: point.y, x2: point.x, y2: centre.y + 8, class: "bb-lead"}, ctx.layer);
    ctx.el("rect", {x: a.x - 6, y: centre.y - 8, width: b.x - a.x + 12, height: 16, rx: 3, class: "bb-slide-body"}, ctx.layer);
    // The track and the slider keep their gestures once the part is selected (bb-control); the body around them moves it.
    const control = ctx.el("g", {class: "bb-control"}, ctx.layer);
    ctx.el("rect", {x: a.x - 5, y: centre.y - 6, width: b.x - a.x + 10, height: 12, rx: 3, class: "bb-slide-track"}, control);
    const slider = ctx.el("rect", {x: a.x - 5, y: centre.y - 6, width: 9, height: 12, rx: 2, class: "bb-slide-handle"}, control);
    const title = ctx.el("title", {}, ctx.layer, component.id);
    let position = 0;
    const reduced = window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;
    const show = (value) => {
      position = value;
      slider.style.transition = reduced ? "none" : "transform 90ms ease-out";
      slider.style.transform = `translateX(${value * (b.x - a.x)}px)`;
      ctx.layer.setAttribute("aria-checked", String(Boolean(value)));
      title.textContent = `${component.id}: ${value ? "b" : "a"}`;
    };
    const flip = (value = position ? 0 : 1) => { show(value); ctx.set("position", value); };
    let drag = null, dragged = false;
    const sideOf = (event) => {
      const matrix = ctx.layer.getScreenCTM?.();
      if (!matrix) return position;
      const x = new DOMPoint(event.clientX, event.clientY).matrixTransform(matrix.inverse()).x;
      return (x - (a.x + b.x) / 2) * Math.sign(b.x - a.x || 1) > 0 ? 1 : 0;
    };
    control.addEventListener("pointerdown", (event) => { ctx.capture(control, event); drag = {x: event.clientX}; dragged = false; });
    control.addEventListener("pointermove", (event) => {
      if (!drag || Math.abs(event.clientX - drag.x) < 4) return;
      dragged = true;
      const side = sideOf(event);
      if (side !== position) flip(side);
    });
    control.addEventListener("pointerup", () => (drag = null));
    control.addEventListener("pointercancel", () => (drag = null));
    // Only on the track: a click on the rim of the body or on the legs selects the part without flipping it.
    control.addEventListener("click", () => { if (dragged) dragged = false; else flip(); });
    ctx.layer.addEventListener("keydown", (event) => {
      if (event.key === " " || event.key === "Enter") { event.preventDefault(); event.stopPropagation(); flip(); }
      else if (event.key === "ArrowLeft") { event.preventDefault(); event.stopPropagation(); flip(0); }
      else if (event.key === "ArrowRight") { event.preventDefault(); event.stopPropagation(); flip(1); }
    });
    show(0);
    return {update(state) { const next = state.position ? 1 : 0; if (next !== position) show(next); }};
  },
});
