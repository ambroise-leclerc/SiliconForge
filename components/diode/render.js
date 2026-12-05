// Axial diode: a black body, or orange glass for the small signal diode, with the band of its cathode. It glows faintly when
// it conducts, and the band of a Zener diode is ringed with the accent colour while it breaks down.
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
    // The small signal diode (1N4148-like): silicon, given at a few tens of milliamperes at most.
    const glass = kind === "silicon" && (component.properties.nominalCurrent ?? 0.01) <= 0.05;
    const glow = ctx.el("rect", {x: -15, y: -7, width: 30, height: 14, rx: 6, class: "bb-diode-glow", filter: `url(#${ctx.glow})`, opacity: 0}, body);
    ctx.el("rect", {x: -13, y: -5, width: 26, height: 10, rx: 3, class: glass ? "bb-diode-body glass" : "bb-diode-body"}, body);
    ctx.el("rect", {x: 6, y: -5, width: 4, height: 10, class: glass ? "bb-diode-band glass" : "bb-diode-band"}, body);
    const ring = ctx.el("rect", {x: 4.5, y: -7, width: 7, height: 14, rx: 2, class: "bb-diode-breakdown", opacity: 0}, body);
    const title = ctx.el("title", {}, ctx.layer, component.id);
    return {
      update(state) {
        const amperes = state.current ?? 0;
        const volts = state.voltage ?? 0;
        const conducting = Boolean(state.conducting);
        const breakdown = Boolean(state.breakdown);
        ctx.layer.dataset.conducting = String(conducting);
        ctx.layer.dataset.breakdown = String(breakdown);
        glow.setAttribute("opacity", conducting ? 0.55 : 0);
        ring.setAttribute("opacity", breakdown ? 1 : 0);
        title.textContent = `${component.id}: ${kind}${kind === "zener" ? ` ${component.properties.breakdownVoltage} V` : ""}, ${(amperes * 1000).toFixed(2)} mA, ${volts.toFixed(2)} V`;
      },
    };
  },
});
