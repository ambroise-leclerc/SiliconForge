// Axial inductor, a choke with colour bands. Its current comes from the electrical model, which integrates it in time.
"use strict";

SiliconForge.components.define("inductor", {
  create(ctx, component) {
    const a = ctx.at.a;
    const b = ctx.at.b;
    ctx.layer.classList.add("bb-inductor");
    ctx.el("line", {x1: a.x, y1: a.y, x2: b.x, y2: b.y, class: "bb-lead"}, ctx.layer);
    const angle = (Math.atan2(b.y - a.y, b.x - a.x) * 180) / Math.PI;
    const body = ctx.el("g", {transform: `translate(${(a.x + b.x) / 2} ${(a.y + b.y) / 2}) rotate(${angle})`}, ctx.layer);
    ctx.el("rect", {x: -13, y: -6, width: 26, height: 12, rx: 5, class: "bb-inductor-body"}, body);
    [-6, -1, 4].forEach((x) => ctx.el("rect", {x, y: -6, width: 2.4, height: 12, class: "bb-inductor-band"}, body));
    const henries = component.properties.inductance;
    const label = henries >= 1e-3 ? `${+(henries * 1e3).toPrecision(3)} mH` : `${+(henries * 1e6).toPrecision(3)} µH`;
    const title = ctx.el("title", {}, ctx.layer, `${component.id}: ${label}`);
    return {
      update(state) {
        title.textContent = `${component.id}: ${label}, ${((state.current ?? 0) * 1000).toFixed(2)} mA`;
      },
    };
  },
});
