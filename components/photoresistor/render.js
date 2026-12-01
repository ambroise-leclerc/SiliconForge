// Photoresistor: the pad with its serpentine, its background brightening with the light.
// The slider of a physical quantity is also in the inspector (section Environment): here the keys and the wheel set it.
"use strict";

SiliconForge.components.define("photoresistor", {
  create(ctx, component) {
    const a = ctx.at.a, b = ctx.at.b;
    const centre = {x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 - 16};
    ctx.layer.classList.add("bb-photoresistor");
    ctx.layer.setAttribute("tabindex", "0");
    ctx.layer.setAttribute("role", "slider");
    ctx.layer.setAttribute("aria-label", "Light of " + component.id);
    ctx.layer.setAttribute("aria-valuemin", "0");
    ctx.layer.setAttribute("aria-valuemax", "1");
    ctx.el("polyline", {points: a.x + "," + a.y + " " + a.x + "," + (a.y - 6) + " " + (centre.x - 3) + "," + (centre.y + 6), class: "bb-lead"}, ctx.layer);
    ctx.el("polyline", {points: b.x + "," + b.y + " " + b.x + "," + (b.y - 6) + " " + (centre.x + 3) + "," + (centre.y + 6), class: "bb-lead"}, ctx.layer);
    const body = ctx.el("circle", {cx: centre.x, cy: centre.y, r: 9, class: "bb-photoresistor-body"}, ctx.layer);
    ctx.el("path", {d: "M " + (centre.x - 6) + " " + (centre.y - 3) + " h 12 M " + (centre.x - 6) + " " + centre.y + " h 12 M " + (centre.x - 6) + " " + (centre.y + 3) + " h 12", class: "bb-ldr-track"}, ctx.layer);
    const title = ctx.el("title", {}, ctx.layer, component.id);
    let value = 0.5;
    const show = (next, ohms) => {
      value = next;
      ctx.layer.setAttribute("aria-valuenow", String(+next.toFixed(2)));
      ctx.layer.setAttribute("aria-valuetext", (next * 100).toFixed(0) + " % light");
      body.setAttribute("fill", "rgb(" + Math.round(120 + next * 120) + ", " + Math.round(95 + next * 100) + ", " + Math.round(40 + next * 40) + ")");
      title.textContent = component.id + ": " + (next * 100).toFixed(0) + " % light" + (ohms ? ", " + Math.round(ohms) + " Ω" : "");
    };
    const set = (next) => { next = Math.min(1, Math.max(0, next)); show(next); ctx.set("light", next); };
    ctx.layer.addEventListener("keydown", (event) => {
      const step = 0.05 * (event.shiftKey ? 5 : 1);
      if (event.key === "ArrowRight" || event.key === "ArrowUp") { event.preventDefault(); event.stopPropagation(); set(value + step); }
      else if (event.key === "ArrowLeft" || event.key === "ArrowDown") { event.preventDefault(); event.stopPropagation(); set(value - step); }
    });
    ctx.layer.addEventListener("wheel", (event) => { event.preventDefault(); set(value + (event.deltaY < 0 ? 1 : -1) * 0.02); }, {passive: false});
    show(value);
    return { update(state) { show(state.light ?? value, state.resistance); } };
  },
});
