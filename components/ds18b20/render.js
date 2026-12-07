// DS18B20 in a TO-92 package: the half-round black body with its flat face, three legs, and the temperature in degrees.
// Like the thermistor, selected it shows a slider above it; the keys and the wheel set the temperature too, and the
// inspector (Environment).
"use strict";

SiliconForge.components.define("ds18b20", {
  create(ctx, component) {
    const names = ["gnd", "dq", "vdd"];
    const points = names.map((n) => ctx.at[n]);
    const cx = (points[0].x + points[2].x) / 2, top = Math.min(...points.map((p) => p.y));
    ctx.layer.classList.add("bb-ds18b20");
    ctx.layer.setAttribute("tabindex", "0");
    ctx.layer.setAttribute("role", "slider");
    ctx.layer.setAttribute("aria-label", "Temperature of " + component.id);
    ctx.layer.setAttribute("aria-valuemin", "-55");
    ctx.layer.setAttribute("aria-valuemax", "125");
    for (const p of points)
      ctx.el("polyline", {points: `${p.x},${p.y} ${p.x},${top - 6} ${cx + (p.x - cx) * 0.6},${top - 12}`, class: "bb-lead"}, ctx.layer);
    ctx.el("path", {d: `M${cx - 11} ${top - 12} h22 v-4 a11 13 0 0 0 -22 0 z`, fill: "#17191d", stroke: "#000", "stroke-width": 0.8}, ctx.layer);
    ctx.el("text", {x: cx, y: top - 17, "text-anchor": "middle", "font-size": 4.8, fill: "#c9ccd2", "pointer-events": "none"}, ctx.layer, "DS18B20");
    const reading = ctx.el("text", {x: cx, y: top - 35, "text-anchor": "middle", "font-size": 7, fill: "#11437a", class: "bb-temperature bb-halo"}, ctx.layer, "25 °C");
    for (const p of points) ctx.el("circle", {cx: p.x, cy: p.y, r: 4, class: "bb-probe-ring"}, ctx.layer);
    const title = ctx.el("title", {}, ctx.layer, component.id);
    let value = 25;
    const slider = window.SiliconForge.temperatureSlider(ctx, component.id, {centre: {x: cx, y: top - 50}, min: -55, max: 125, set: (next) => set(next)});
    const show = (next, state = {}) => {
      value = next;
      slider.mark(next);
      ctx.layer.setAttribute("aria-valuenow", String(+next.toFixed(2)));
      ctx.layer.setAttribute("aria-valuetext", next.toFixed(1) + " °C");
      reading.textContent = next.toFixed(1) + " °C";
      title.textContent = component.id + ": DS18B20, " + next.toFixed(1) + " °C" + (state.errors ? ", " + state.errors + " bus errors" : "");
    };
    const set = (next) => { next = Math.min(125, Math.max(-55, next)); show(next); ctx.set("temperature", next); };
    ctx.layer.addEventListener("keydown", (event) => {
      const step = 0.5 * (event.shiftKey ? 10 : 1);
      if (event.key === "ArrowRight" || event.key === "ArrowUp") { event.preventDefault(); event.stopPropagation(); set(value + step); }
      else if (event.key === "ArrowLeft" || event.key === "ArrowDown") { event.preventDefault(); event.stopPropagation(); set(value - step); }
    });
    ctx.layer.addEventListener("wheel", (event) => { event.preventDefault(); set(value + (event.deltaY < 0 ? 0.5 : -0.5)); }, {passive: false});
    show(value);
    return { update(state) { if (!slider.sliding) show(state.temperature ?? value, state); } };
  },
});
