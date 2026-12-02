// Relay module: a small green board above the pins with the blue relay, its LED (lit while energized), and the three
// screw terminals COM, NO and NC. Clicking the relay does nothing: it is driven by IN.
"use strict";

SiliconForge.components.define("relay-module", {
  create(ctx, component) {
    const names = ["gnd", "vcc", "in", "com", "no", "nc"];
    const xs = names.map((n) => ctx.at[n].x), ys = names.map((n) => ctx.at[n].y);
    const left = Math.min(...xs), right = Math.max(...xs), top = Math.min(...ys);
    ctx.layer.classList.add("bb-relay-module");
    ctx.layer.setAttribute("role", "img");
    ctx.layer.setAttribute("aria-label", "Relay module " + component.id);
    const y = top - 44;
    ctx.el("rect", {x: left - 8, y, width: right - left + 16, height: 38, rx: 3, fill: "#1f6b3a", stroke: "#0f3d20"}, ctx.layer);
    ctx.el("rect", {x: left + 4, y: y + 5, width: 28, height: 26, rx: 2, fill: "#2b5fa8", stroke: "#173a63"}, ctx.layer);
    ctx.el("text", {x: left + 18, y: y + 22, "text-anchor": "middle", "font-size": 6, fill: "#dbe8fb", "pointer-events": "none"}, ctx.layer, "RELAY");
    const lamp = ctx.el("circle", {cx: left + 42, cy: y + 10, r: 3, fill: "#2b2f36", stroke: "#000", "stroke-width": 0.4}, ctx.layer);
    for (const name of names) {
      const p = ctx.at[name], screw = ["com", "no", "nc"].includes(name);
      ctx.el("line", {x1: p.x, y1: p.y, x2: p.x, y2: y + 36, stroke: screw ? "#2e7bd6" : "#b8bcc2", "stroke-width": screw ? 3 : 1.6}, ctx.layer);
      ctx.el("text", {x: p.x, y: y + 33, "text-anchor": "middle", "font-size": 4.6, fill: "#e8f3ea", "pointer-events": "none"}, ctx.layer, name.toUpperCase());
      ctx.el("circle", {cx: p.x, cy: p.y, r: 4, class: "bb-probe-ring"}, ctx.layer);
    }
    const title = ctx.el("title", {}, ctx.layer, component.id + ": relay module");
    return {
      update(state) {
        lamp.setAttribute("fill", state.energized ? "#4cff7a" : "#2b2f36");
        title.textContent = component.id + ": relay " + (state.energized ? "energized (COM-NO)" : "at rest (COM-NC)") + ", " + Math.round(state.clicks ?? 0) + " changeovers";
      },
    };
  },
});
