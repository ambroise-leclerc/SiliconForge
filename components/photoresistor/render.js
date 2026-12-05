// Photoresistor: the pad with its serpentine, its background brightening with the light.
// Selected, it shows a slider above it (a sun); the keys and the wheel set it too, and the inspector (Environment).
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
      mark(next);
      ctx.layer.setAttribute("aria-valuenow", String(+next.toFixed(2)));
      ctx.layer.setAttribute("aria-valuetext", (next * 100).toFixed(0) + " % light");
      body.setAttribute("fill", "rgb(" + Math.round(120 + next * 120) + ", " + Math.round(95 + next * 100) + ", " + Math.round(40 + next * 40) + ")");
      title.textContent = component.id + ": " + (next * 100).toFixed(0) + " % light" + (ohms ? ", " + Math.round(ohms) + " Ω" : "");
    };
    const set = (next) => { next = Math.min(1, Math.max(0, next)); show(next); ctx.set("light", next); };
    // The slider above the selected part (style.css): its gestures are its own, the part does not move with them.
    const slider = ctx.el("g", {class: "bb-env-slider bb-control"}, ctx.layer);
    const from = centre.x - 24, rail = centre.y - 24;
    ctx.el("rect", {x: from - 8, y: rail - 20, width: 64, height: 29, rx: 5, class: "bb-env-card"}, slider);
    ctx.el("line", {x1: from, y1: rail, x2: from + 48, y2: rail, class: "bb-env-track"}, slider);
    const handle = ctx.el("g", {class: "bb-env-handle"}, slider);
    const knob = ctx.el("circle", {cx: 0, cy: 0, r: 4.5}, handle);
    const sun = ctx.el("path", {class: "bb-env-sun", d: ""}, handle);
    sun.setAttribute("d", [0, 45, 90, 135, 180, 225, 270, 315].map((angle) => {
      const cos = Math.cos(angle * Math.PI / 180), sin = Math.sin(angle * Math.PI / 180);
      return `M ${6 * cos} ${6 * sin} L ${8.5 * cos} ${8.5 * sin}`;
    }).join(" "));
    const reading = ctx.el("text", {x: centre.x, y: rail - 11, class: "bb-env-value", "text-anchor": "middle"}, slider);
    const mark = (v) => {
      handle.setAttribute("transform", `translate(${from + (v - (0)) / (1 - (0)) * 48} ${rail})`);
      knob.setAttribute("fill", "#f2b705");
      reading.textContent = (v * 100).toFixed(0) + " % light";
    };
    let sliding = false;
    const slide = (event) => {
      const matrix = ctx.layer.getScreenCTM?.();
      if (!matrix) return;
      const x = new DOMPoint(event.clientX, event.clientY).matrixTransform(matrix.inverse()).x;
      set(0 + Math.min(1, Math.max(0, (x - from) / 48)) * (1 - (0)));
    };
    slider.addEventListener("pointerdown", (event) => { if (event.button === 0) { ctx.capture(slider, event); sliding = true; slide(event); } });
    slider.addEventListener("pointermove", (event) => { if (sliding) slide(event); });
    slider.addEventListener("pointerup", () => (sliding = false));
    slider.addEventListener("pointercancel", () => (sliding = false));
    ctx.layer.addEventListener("keydown", (event) => {
      const step = 0.05 * (event.shiftKey ? 5 : 1);
      if (event.key === "ArrowRight" || event.key === "ArrowUp") { event.preventDefault(); event.stopPropagation(); set(value + step); }
      else if (event.key === "ArrowLeft" || event.key === "ArrowDown") { event.preventDefault(); event.stopPropagation(); set(value - step); }
    });
    ctx.layer.addEventListener("wheel", (event) => { event.preventDefault(); set(value + (event.deltaY < 0 ? 1 : -1) * 0.02); }, {passive: false});
    show(value);
    return { update(state) { if (!sliding) show(state.light ?? value, state.resistance); } };
  },
});
