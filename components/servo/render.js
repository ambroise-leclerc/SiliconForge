// Servo (SG90): a blue body on a floating plate (drag it off the board), a white horn that turns with the angle of the
// model, and the three wires of the connector (brown, red, orange) to the pins. The horn moves with the model, at the
// speed of the servo; with prefers-reduced-motion it jumps to the angle
// the pulse asks for instead of gliding there.
"use strict";

SiliconForge.components.define("servo", {
  create(ctx, component) {
    const names = ["gnd", "vcc", "signal"];
    const colours = {gnd: "#6b4423", vcc: "#c0392b", signal: "#e67e22"};
    const points = names.map((n) => ctx.at[n]);
    const cx = (Math.min(...points.map((p) => p.x)) + Math.max(...points.map((p) => p.x))) / 2;
    const top = Math.min(...points.map((p) => p.y));
    const host = ctx.plate?.(component.id) ?? ctx.layer;
    ctx.layer.classList.add("bb-servo");
    const leads = ctx.el("g", {class: "bb-servo-leads", "pointer-events": "none"}, host);
    const plate = ctx.el("g", {class: "bb-servo-module", "data-component": component.id, role: "img", "aria-label": "Servo " + component.id}, host);
    const width = 64, height = 34, x = cx - width / 2 - 8;
    let moveX = 0, moveY = 0;
    const y = top - height - 24;
    ctx.el("rect", {x, y, width, height, rx: 3, fill: "#2f6fb5", stroke: "#173a63"}, plate);
    ctx.el("rect", {x: x - 6, y: y + 9, width: width + 12, height: 4, fill: "#2f6fb5", stroke: "#173a63"}, plate);
    const hub = {x: x + width - 14, y: y + height / 2};
    ctx.el("circle", {cx: hub.x, cy: hub.y, r: 8, fill: "#1d1f24"}, plate);
    const horn = ctx.el("g", {transform: `translate(${hub.x} ${hub.y}) rotate(0)`}, plate);
    ctx.el("rect", {x: -3, y: -3, width: 28, height: 6, rx: 3, fill: "#f2f2f2", stroke: "#9a9a9a", "stroke-width": 0.6}, horn);
    ctx.el("circle", {cx: 0, cy: 0, r: 3.5, fill: "#f2f2f2", stroke: "#9a9a9a", "stroke-width": 0.6}, horn);
    const label = ctx.el("text", {x: x + 6, y: y + 20, "font-size": 7, fill: "#e8f0fa", "pointer-events": "none"}, plate, "SG90");
    const lines = names.map((name) => ({
      outline: ctx.el("path", {fill: "none", stroke: "rgb(0 0 0 / .45)", "stroke-width": 3.2, "stroke-linecap": "round"}, leads),
      core: ctx.el("path", {fill: "none", stroke: colours[name], "stroke-width": 1.8, "stroke-linecap": "round"}, leads),
      name,
    }));
    const place = () => {
      lines.forEach(({outline, core, name}, i) => {
        const from = {x: x + 4 + i * 4 + moveX, y: y + height + moveY}, to = ctx.at[name];
        const bend = Math.max(12, Math.abs(to.y - from.y) / 2);
        const d = `M ${from.x} ${from.y} C ${from.x} ${from.y + bend} ${to.x} ${to.y - bend} ${to.x} ${to.y}`;
        outline.setAttribute("d", d); core.setAttribute("d", d);
      });
    };
    place();
    ctx.floating?.(plate, component.id, (dx, dy) => { moveX = dx; moveY = dy; place(); });
    for (const name of names) {
      ctx.el("circle", {cx: ctx.at[name].x, cy: ctx.at[name].y, r: 4, class: "bb-probe-ring"}, ctx.layer);
      ctx.el("title", {}, ctx.layer, component.id + " " + name.toUpperCase());
    }
    const title = ctx.el("title", {}, plate, component.id + ": servo");
    const reduced = typeof matchMedia === "function" && matchMedia("(prefers-reduced-motion: reduce)").matches;
    return {
      update(state) {
        // 0 degrees points left, 180 right (the horn turns about its hub, through the top)
        const angle = state.angle ?? 90;
        const shown = reduced && state.powered ? state.target ?? angle : angle;  // Reduced motion: the horn jumps where it goes
        horn.setAttribute("transform", `translate(${hub.x} ${hub.y}) rotate(${180 + shown})`);
        plate.dataset.angle = angle.toFixed(1);
        plate.dataset.shown = shown.toFixed(1);
        label.textContent = state.powered ? "SG90 " + Math.round(angle) + "°" : "SG90";
        title.textContent = component.id + ": servo at " + angle.toFixed(0) + "°" + (state.errors ? ", " + state.errors + " pulses refused" : "");
      },
    };
  },
});
