// NTC thermistor: the black bead, its outline from blue (cold) to red (hot), with the value in degrees.
// The slider of a physical quantity is also in the inspector (section Environment): here the keys and the wheel set it.
"use strict";

SiliconForge.components.define("thermistor-ntc", {
  create(ctx, component) {
    const a = ctx.at.a, b = ctx.at.b;
    const centre = {x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 - 16};
    ctx.layer.classList.add("bb-thermistor-ntc");
    ctx.layer.setAttribute("tabindex", "0");
    ctx.layer.setAttribute("role", "slider");
    ctx.layer.setAttribute("aria-label", "Temperature of " + component.id);
    ctx.layer.setAttribute("aria-valuemin", "-40");
    ctx.layer.setAttribute("aria-valuemax", "125");
    ctx.el("polyline", {points: a.x + "," + a.y + " " + a.x + "," + (a.y - 6) + " " + (centre.x - 3) + "," + (centre.y + 6), class: "bb-lead"}, ctx.layer);
    ctx.el("polyline", {points: b.x + "," + b.y + " " + b.x + "," + (b.y - 6) + " " + (centre.x + 3) + "," + (centre.y + 6), class: "bb-lead"}, ctx.layer);
    const body = ctx.el("ellipse", {cx: centre.x, cy: centre.y, rx: 6, ry: 7, class: "bb-thermistor-ntc-body"}, ctx.layer);
    
    const title = ctx.el("title", {}, ctx.layer, component.id);
    let value = 25;
    const show = (next, ohms) => {
      value = next;
      ctx.layer.setAttribute("aria-valuenow", String(+next.toFixed(2)));
      ctx.layer.setAttribute("aria-valuetext", next.toFixed(0) + " °C");
      body.setAttribute("stroke", "hsl(" + Math.round(220 - (next + 40) / 165 * 220) + " 80% 55%)");
      title.textContent = component.id + ": " + next.toFixed(0) + " °C" + (ohms ? ", " + Math.round(ohms) + " Ω" : "");
    };
    const set = (next) => { next = Math.min(125, Math.max(-40, next)); show(next); ctx.set("temperature", next); };
    ctx.layer.addEventListener("keydown", (event) => {
      const step = 1 * (event.shiftKey ? 5 : 1);
      if (event.key === "ArrowRight" || event.key === "ArrowUp") { event.preventDefault(); event.stopPropagation(); set(value + step); }
      else if (event.key === "ArrowLeft" || event.key === "ArrowDown") { event.preventDefault(); event.stopPropagation(); set(value - step); }
    });
    ctx.layer.addEventListener("wheel", (event) => { event.preventDefault(); set(value + (event.deltaY < 0 ? 1 : -1) * 0.5); }, {passive: false});
    show(value);
    return { update(state) { show(state.temperature ?? value, state.resistance); } };
  },
});
