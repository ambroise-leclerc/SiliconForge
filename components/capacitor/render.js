// Ceramic disc capacitor. Its voltage comes from the electrical model, which integrates it in time.
"use strict";

SiliconForge.components.define("capacitor", {
  create(ctx, component) {
    const a = ctx.at.a;
    const b = ctx.at.b;
    const centre = {x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 - 16};
    ctx.layer.classList.add("bb-capacitor");
    ctx.el("polyline", {points: `${a.x},${a.y} ${a.x},${a.y - 6} ${centre.x - 3},${centre.y + 6}`, class: "bb-lead"}, ctx.layer);
    ctx.el("polyline", {points: `${b.x},${b.y} ${b.x},${b.y - 6} ${centre.x + 3},${centre.y + 6}`, class: "bb-lead"}, ctx.layer);
    ctx.el("ellipse", {cx: centre.x, cy: centre.y, rx: 9, ry: 8, class: "bb-capacitor-body"}, ctx.layer);
    const farads = component.properties.capacitance;
    const label = farads >= 1e-6 ? `${+(farads * 1e6).toPrecision(3)} µF` : farads >= 1e-9 ? `${+(farads * 1e9).toPrecision(3)} nF` : `${+(farads * 1e12).toPrecision(3)} pF`;
    const title = ctx.el("title", {}, ctx.layer, `${component.id}: ${label}`);
    return {
      update(state) {
        const volts = state.voltage ?? 0;
        ctx.layer.dataset.voltage = volts.toFixed(3);
        title.textContent = `${component.id}: ${label}, ${volts.toFixed(3)} V`;
      },
    };
  },
});
