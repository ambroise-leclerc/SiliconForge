// Axial inductor: a coil with visible turns on a core. A thread of light runs along it, the brighter the stronger the current.
// Its current comes from the electrical model, which integrates it in time.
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
    for (let x = -10; x <= 9; x += 4) ctx.el("path", {d: `M ${x} 5 q 2 -10 4 0`, class: "bb-inductor-turn"}, body);
    const flow = ctx.el("path", {d: "M -12 0 H 12", class: "bb-inductor-flow", opacity: 0}, body);
    const henries = component.properties.inductance;
    const label = henries >= 1e-3 ? `${+(henries * 1e3).toPrecision(3)} mH` : `${+(henries * 1e6).toPrecision(3)} µH`;
    const title = ctx.el("title", {}, ctx.layer, `${component.id}: ${label}`);
    return {
      update(state) {
        const amps = state.current ?? 0;
        flow.setAttribute("opacity", Math.min(1, Math.abs(amps) / 0.02).toFixed(2));
        flow.classList.toggle("reverse", amps < 0);
        title.textContent = `${component.id}: ${label}, ${(amps * 1000).toFixed(2)} mA`;
      },
    };
  },
});
