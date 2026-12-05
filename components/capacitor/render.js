// Capacitor: a ceramic disc (ochre) or, when polarized, an electrolytic can with the band of its negative lead. Its voltage
// comes from the electrical model, which integrates it in time; a fine gauge along the body shows it rising and falling
// when the part is selected or hovered, and a ring in the colour of errors flags a reversed or too high voltage.
"use strict";

SiliconForge.components.define("capacitor", {
  create(ctx, component) {
    const a = ctx.at.a;
    const b = ctx.at.b;
    const polarized = component.properties.polarized === true;
    const rated = component.properties.ratedVoltage ?? 50;
    const centre = {x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 - 16};
    ctx.layer.classList.add("bb-capacitor");
    ctx.layer.dataset.polarized = String(polarized);
    ctx.el("polyline", {points: `${a.x},${a.y} ${a.x},${a.y - 6} ${centre.x - 3},${centre.y + 6}`, class: "bb-lead"}, ctx.layer);
    ctx.el("polyline", {points: `${b.x},${b.y} ${b.x},${b.y - 6} ${centre.x + 3},${centre.y + 6}`, class: "bb-lead"}, ctx.layer);
    let ring;
    let fill;
    if (polarized) {
      ctx.el("rect", {x: centre.x - 8, y: centre.y - 11, width: 16, height: 22, rx: 3, class: "bb-capacitor-can"}, ctx.layer);
      // The band of the negative lead (b), with its minus signs.
      const side = b.x >= a.x ? 1 : -1;
      ctx.el("rect", {x: side > 0 ? centre.x + 2 : centre.x - 8, y: centre.y - 11, width: 6, height: 22, rx: 2, class: "bb-capacitor-band"}, ctx.layer);
      ctx.el("text", {x: centre.x + side * 5, y: centre.y + 3, class: "bb-capacitor-sign", "text-anchor": "middle"}, ctx.layer, "−");
      ring = ctx.el("rect", {x: centre.x - 10, y: centre.y - 13, width: 20, height: 26, rx: 4, class: "bb-capacitor-ring", opacity: 0}, ctx.layer);
      fill = ctx.el("rect", {x: centre.x - 11, y: centre.y + 11, width: 2, height: 0, class: "bb-capacitor-gauge", opacity: 0}, ctx.layer);
    } else {
      ctx.el("ellipse", {cx: centre.x, cy: centre.y, rx: 9, ry: 8, class: "bb-capacitor-body"}, ctx.layer);
      ring = ctx.el("ellipse", {cx: centre.x, cy: centre.y, rx: 11, ry: 10, class: "bb-capacitor-ring", opacity: 0}, ctx.layer);
      fill = ctx.el("rect", {x: centre.x - 11, y: centre.y + 8, width: 2, height: 0, class: "bb-capacitor-gauge", opacity: 0}, ctx.layer);
    }
    const farads = component.properties.capacitance;
    const label = farads >= 1e-6 ? `${+(farads * 1e6).toPrecision(3)} µF` : farads >= 1e-9 ? `${+(farads * 1e9).toPrecision(3)} nF` : `${+(farads * 1e12).toPrecision(3)} pF`;
    const title = ctx.el("title", {}, ctx.layer, `${component.id}: ${label}`);
    return {
      update(state) {
        const volts = state.voltage ?? 0;
        const reversed = Boolean(state.reversed);
        const over = Boolean(state.overvoltage);
        ctx.layer.dataset.voltage = volts.toFixed(3);
        ctx.layer.dataset.reversed = String(reversed);
        ctx.layer.dataset.overvoltage = String(over);
        ring.setAttribute("opacity", reversed || over ? 1 : 0);
        // The gauge: the share of the rated voltage the capacitor holds, along its body.
        const share = Math.min(1, Math.abs(volts) / rated);
        const height = (polarized ? 22 : 16) * share;
        fill.setAttribute("height", height.toFixed(2));
        fill.setAttribute("y", ((polarized ? centre.y + 11 : centre.y + 8) - height).toFixed(2));
        fill.setAttribute("opacity", share > 0.001 ? 0.9 : 0);
        title.textContent = `${component.id}: ${label}, ${volts.toFixed(3)} V${reversed ? ", REVERSED" : ""}${over ? `, above ${rated} V` : ""}`;
      },
    };
  },
});
