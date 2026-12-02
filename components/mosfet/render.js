// MOSFET in a TO-92 package (as a small-signal part): three legs (drain, gate, source). The title tells the region the
// electrical model finds: cut-off, ohmic or saturation.
"use strict";

SiliconForge.components.define("mosfet", {
  create(ctx, component) {
    const d = ctx.at.drain;
    const g = ctx.at.gate;
    const s = ctx.at.source;
    const offset = component.view.offset ?? [0, -22];
    const centre = {x: g.x + offset[0], y: g.y + offset[1]};
    const channel = component.properties.polarity === "p" ? "P-MOS" : "N-MOS";
    ctx.layer.classList.add("bb-mosfet");
    for (const leg of [d, g, s])
      ctx.el("line", {x1: leg.x, y1: leg.y, x2: centre.x + (leg.x - g.x) * 0.5, y2: centre.y + 8, class: "bb-lead"}, ctx.layer);
    ctx.el("path", {d: `M ${centre.x - 14} ${centre.y + 8} v -6 a 14 14 0 0 1 28 0 v 6 z`, fill: "#1f2a38", class: "bb-mosfet-body"}, ctx.layer);
    ctx.el("text", {x: centre.x, y: centre.y + 5, "text-anchor": "middle", fill: "#ddd", "font-size": 7, class: "bb-mosfet-label"}, ctx.layer, channel);
    const title = ctx.el("title", {}, ctx.layer, component.id);
    const regions = ["cut-off", "ohmic", "saturation"];
    return {
      update(state) {
        const region = regions[Math.round(state.region ?? 0)] ?? "cut-off";
        ctx.layer.dataset.region = region;
        title.textContent = `${component.id}: ${channel}, ${region}, Id ${((state.drainCurrent ?? 0) * 1000).toFixed(2)} mA, Vgs ${(state.vgs ?? 0).toFixed(2)} V, Vds ${(state.vds ?? 0).toFixed(2)} V`;
      },
    };
  },
});
