// NTC thermistor: the black bead, its outline from blue (cold) to red (hot), with the value in degrees.
// Selected, it shows a slider above it (from blue to red, with the degrees); the keys and the wheel set it too, and the inspector (Environment).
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
      mark(next);
      ctx.layer.setAttribute("aria-valuenow", String(+next.toFixed(2)));
      ctx.layer.setAttribute("aria-valuetext", next.toFixed(0) + " °C");
      body.setAttribute("stroke", "hsl(" + Math.round(220 - (next + 40) / 165 * 220) + " 80% 55%)");
      title.textContent = component.id + ": " + next.toFixed(0) + " °C" + (ohms ? ", " + Math.round(ohms) + " Ω" : "");
    };
    const set = (next) => { next = Math.min(125, Math.max(-40, next)); show(next); ctx.set("temperature", next); };
    // The slider above the selected part (style.css): its gestures are its own, the part does not move with them.
    const slider = ctx.el("g", {class: "bb-env-slider bb-control"}, ctx.layer);
    const from = centre.x - 24, rail = centre.y - 24;
    ctx.el("rect", {x: from - 8, y: rail - 20, width: 64, height: 29, rx: 5, class: "bb-env-card"}, slider);
    // The track itself goes from blue to red; a gradient in user space, a horizontal line having no height of its own.
    const gradient = ctx.el("linearGradient", {id: "bb-cold-hot-" + component.id, gradientUnits: "userSpaceOnUse", x1: from, y1: rail, x2: from + 48, y2: rail},
                            ctx.el("defs", {}, slider));
    ctx.el("stop", {offset: 0, "stop-color": "hsl(220 80% 55%)"}, gradient);
    ctx.el("stop", {offset: 1, "stop-color": "hsl(0 80% 55%)"}, gradient);
    const track = ctx.el("line", {x1: from, y1: rail, x2: from + 48, y2: rail, class: "bb-env-track"}, slider);
    track.style.stroke = "url(#" + gradient.id + ")";
    const handle = ctx.el("g", {class: "bb-env-handle"}, slider);
    const knob = ctx.el("circle", {cx: 0, cy: 0, r: 4.5}, handle);
    const reading = ctx.el("text", {x: centre.x, y: rail - 11, class: "bb-env-value", "text-anchor": "middle"}, slider);
    const mark = (v) => {
      handle.setAttribute("transform", `translate(${from + (v - (-40)) / (125 - (-40)) * 48} ${rail})`);
      knob.setAttribute("fill", "hsl(" + Math.round(220 - (v - (-40)) / 165 * 220) + " 80% 55%)");
      reading.textContent = v.toFixed(0) + " °C";
    };
    let sliding = false;
    const slide = (event) => {
      const matrix = ctx.layer.getScreenCTM?.();
      if (!matrix) return;
      const x = new DOMPoint(event.clientX, event.clientY).matrixTransform(matrix.inverse()).x;
      set(-40 + Math.min(1, Math.max(0, (x - from) / 48)) * (125 - (-40)));
    };
    slider.addEventListener("pointerdown", (event) => { if (event.button === 0) { ctx.capture(slider, event); sliding = true; slide(event); } });
    slider.addEventListener("pointermove", (event) => { if (sliding) slide(event); });
    slider.addEventListener("pointerup", () => (sliding = false));
    slider.addEventListener("pointercancel", () => (sliding = false));
    ctx.layer.addEventListener("keydown", (event) => {
      const step = 1 * (event.shiftKey ? 5 : 1);
      if (event.key === "ArrowRight" || event.key === "ArrowUp") { event.preventDefault(); event.stopPropagation(); set(value + step); }
      else if (event.key === "ArrowLeft" || event.key === "ArrowDown") { event.preventDefault(); event.stopPropagation(); set(value - step); }
    });
    ctx.layer.addEventListener("wheel", (event) => { event.preventDefault(); set(value + (event.deltaY < 0 ? 1 : -1) * 0.5); }, {passive: false});
    show(value);
    return { update(state) { if (!sliding) show(state.temperature ?? value, state.resistance); } };
  },
});
