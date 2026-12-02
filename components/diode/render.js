// Axial diode: a glass or black body with the band of its cathode (a Zener diode has a bluish glass). The title tells the
// current and the voltage the electrical model finds.
"use strict";

SiliconForge.components.define("diode", {
  create(ctx, component) {
    const a = ctx.at.anode;
    const k = ctx.at.cathode;
    const kind = component.properties.kind ?? "silicon";
    ctx.layer.classList.add("bb-diode");
    ctx.layer.dataset.kind = kind;
    ctx.el("line", {x1: a.x, y1: a.y, x2: k.x, y2: k.y, class: "bb-lead"}, ctx.layer);
    const angle = (Math.atan2(k.y - a.y, k.x - a.x) * 180) / Math.PI;
    const body = ctx.el("g", {transform: `translate(${(a.x + k.x) / 2} ${(a.y + k.y) / 2}) rotate(${angle})`}, ctx.layer);
    ctx.el("rect", {x: -13, y: -5, width: 26, height: 10, rx: 3, fill: kind === "zener" ? "#4a6fa5" : kind === "schottky" ? "#6b4f2a" : "#2a2a2a", class: "bb-diode-body"}, body);
    ctx.el("rect", {x: 6, y: -5, width: 4, height: 10, fill: "#d9d9d9", class: "bb-diode-band"}, body);
    const title = ctx.el("title", {}, ctx.layer, component.id);
    return {
      update(state) {
        const amperes = state.current ?? 0;
        const volts = state.voltage ?? 0;
        ctx.layer.dataset.conducting = String(amperes > 1e-4);
        title.textContent = `${component.id}: ${kind}${kind === "zener" ? ` ${component.properties.breakdownVoltage} V` : ""}, ${(amperes * 1000).toFixed(2)} mA, ${volts.toFixed(2)} V`;
      },
    };
  },
});
