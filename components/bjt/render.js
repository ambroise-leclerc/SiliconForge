// Bipolar transistor in a TO-92 package: the flat face towards the legs, three legs (collector, base, emitter). The title
// tells the region the electrical model finds: cut-off, linear or saturation.
"use strict";

SiliconForge.components.define("bjt", {
  create(ctx, component) {
    const c = ctx.at.collector;
    const b = ctx.at.base;
    const e = ctx.at.emitter;
    const offset = component.view.offset ?? [0, -22];
    const centre = {x: b.x + offset[0], y: b.y + offset[1]};
    const polarity = component.properties.polarity === "pnp" ? "PNP" : "NPN";
    ctx.layer.classList.add("bb-bjt");
    for (const leg of [c, b, e])
      ctx.el("line", {x1: leg.x, y1: leg.y, x2: centre.x + (leg.x - b.x) * 0.5, y2: centre.y + 8, class: "bb-lead"}, ctx.layer);
    ctx.el("path", {d: `M ${centre.x - 14} ${centre.y + 8} v -6 a 14 14 0 0 1 28 0 v 6 z`, fill: "#222", class: "bb-bjt-body"}, ctx.layer);
    ctx.el("text", {x: centre.x, y: centre.y + 5, "text-anchor": "middle", fill: "#ddd", "font-size": 8, class: "bb-bjt-label"}, ctx.layer, polarity);
    const title = ctx.el("title", {}, ctx.layer, component.id);
    const regions = ["cut-off", "linear", "saturated"];
    return {
      update(state) {
        const region = regions[Math.round(state.region ?? 0)] ?? "cut-off";
        ctx.layer.dataset.region = region;
        title.textContent = `${component.id}: ${polarity}, ${region}, Ic ${((state.collectorCurrent ?? 0) * 1000).toFixed(2)} mA, Ib ${((state.baseCurrent ?? 0) * 1e6).toFixed(1)} µA, Vce ${(state.vce ?? 0).toFixed(2)} V`;
      },
    };
  },
});
