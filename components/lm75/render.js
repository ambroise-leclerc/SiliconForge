// LM75 module: a small blue board with its chip, the seven pins (VCC, GND, SDA, SCL, A0, A1, A2) and the temperature in
// degrees with the address it answers at. Like the thermistor, selected it shows a slider above it; the keys and the wheel set the temperature too, and the
// inspector (Environment).
"use strict";

SiliconForge.components.define("lm75", {
  create(ctx, component) {
    const names = ["vcc", "gnd", "sda", "scl", "a0", "a1", "a2"];
    const xs = names.map((n) => ctx.at[n].x), top = Math.min(...names.map((n) => ctx.at[n].y));
    const left = Math.min(...xs), right = Math.max(...xs);
    ctx.layer.classList.add("bb-lm75");
    ctx.layer.setAttribute("tabindex", "0");
    ctx.layer.setAttribute("role", "slider");
    ctx.layer.setAttribute("aria-label", "Temperature of " + component.id);
    ctx.layer.setAttribute("aria-valuemin", "-55");
    ctx.layer.setAttribute("aria-valuemax", "125");
    const y = top - 36;
    ctx.el("rect", {x: left - 6, y, width: right - left + 12, height: 30, rx: 3, fill: "#1f4f8f", stroke: "#0d2a52"}, ctx.layer);
    ctx.el("rect", {x: left + 4, y: y + 6, width: 24, height: 12, rx: 1.5, fill: "#17191d"}, ctx.layer);
    ctx.el("text", {x: left + 16, y: y + 14.4, "text-anchor": "middle", "font-size": 5, fill: "#c9ccd2", "pointer-events": "none"}, ctx.layer, "LM75");
    const reading = ctx.el("text", {x: right - 2, y: y + 14, "text-anchor": "end", "font-size": 7, fill: "#fff", class: "bb-temperature"}, ctx.layer, "25.0 °C");
    const address = ctx.el("text", {x: left + 4, y: y + 26, "font-size": 4.8, fill: "#cfe0f7", "pointer-events": "none"}, ctx.layer, "0x48");
    for (const name of names) {
      const p = ctx.at[name];
      ctx.el("line", {x1: p.x, y1: p.y, x2: p.x, y2: y + 30, stroke: "#c9a54a", "stroke-width": 1.8}, ctx.layer);
      ctx.el("circle", {cx: p.x, cy: p.y, r: 4, class: "bb-probe-ring"}, ctx.layer);
    }
    const title = ctx.el("title", {}, ctx.layer, component.id);
    let value = 25;
    const slider = window.SiliconForge.temperatureSlider(ctx, component.id, {centre: {x: (left + right) / 2, y: y - 12}, min: -55, max: 125, set: (next) => set(next)});
    const show = (next, state = {}) => {
      value = next;
      slider.mark(next);
      ctx.layer.setAttribute("aria-valuenow", String(+next.toFixed(2)));
      ctx.layer.setAttribute("aria-valuetext", next.toFixed(1) + " °C");
      reading.textContent = next.toFixed(1) + " °C";
      address.textContent = "0x" + Math.round(state.address ?? 0x48).toString(16).toUpperCase();
      title.textContent = component.id + ": LM75 at " + address.textContent + ", " + next.toFixed(1) + " °C";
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
