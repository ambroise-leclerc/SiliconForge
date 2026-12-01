// Slide switch: the slider slides or flips with a click, over a travel of 90 ms; the space bar and the arrows do it too.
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
    ctx.el("rect", {x: a.x - 2, y: centre.y - 3, width: b.x - a.x + 4, height: 6, rx: 3, class: "bb-slide-track"}, ctx.layer);
    const slider = ctx.el("rect", {x: a.x - 5, y: centre.y - 6, width: 9, height: 12, rx: 2, class: "bb-slide-handle"}, ctx.layer);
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
    ctx.layer.addEventListener("pointerdown", (event) => { ctx.capture(ctx.layer, event); });
    ctx.layer.addEventListener("click", () => flip());
    ctx.layer.addEventListener("keydown", (event) => {
      if (event.key === " " || event.key === "Enter") { event.preventDefault(); event.stopPropagation(); flip(); }
      else if (event.key === "ArrowLeft") { event.preventDefault(); event.stopPropagation(); flip(0); }
      else if (event.key === "ArrowRight") { event.preventDefault(); event.stopPropagation(); flip(1); }
    });
    show(0);
    return {update(state) { const next = state.position ? 1 : 0; if (next !== position) show(next); }};
  },
});
