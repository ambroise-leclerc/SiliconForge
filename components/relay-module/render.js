// Relay module: a blue board above the pins with the relay, its LED (lit while energized), the contact drawn from COM to NC
// or NO, a brief flash at each changeover (the "click"; none with prefers-reduced-motion) and the named screw terminals.
// Clicking the relay does nothing: it is driven by IN.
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
    ctx.el("rect", {x: left - 8, y, width: right - left + 16, height: 38, rx: 3, fill: "#1f4f8f", stroke: "#0d2a52"}, ctx.layer);
    ctx.el("rect", {x: left + 4, y: y + 5, width: 22, height: 20, rx: 2, fill: "#2f7fd6", stroke: "#173a63"}, ctx.layer);
    ctx.el("text", {x: left + 15, y: y + 17, "text-anchor": "middle", "font-size": 6, fill: "#dbe8fb", "pointer-events": "none"}, ctx.layer, "RELAY");
    const lamp = ctx.el("circle", {cx: left + 33, cy: y + 8, r: 3, fill: "#2b2f36", stroke: "#000", "stroke-width": 0.4}, ctx.layer);
    for (const name of names) {
      const p = ctx.at[name], screw = ["com", "no", "nc"].includes(name);
      ctx.el("line", {x1: p.x, y1: p.y, x2: p.x, y2: y + 36, stroke: screw ? "#2e7bd6" : "#b8bcc2", "stroke-width": screw ? 3 : 1.6}, ctx.layer);
      ctx.el("text", {x: p.x, y: y + 33, "text-anchor": "middle", "font-size": 4.6, fill: "#e8f0fa", "pointer-events": "none"}, ctx.layer, name.toUpperCase());
      ctx.el("circle", {cx: p.x, cy: p.y, r: 4, class: "bb-probe-ring"}, ctx.layer);
    }
    // The contact: a lever from COM that rests on NC and moves to NO.
    const com = ctx.at.com, no = ctx.at.no, nc = ctx.at.nc, pivot = y + 24;
    for (const p of [com, no, nc]) ctx.el("circle", {cx: p.x, cy: p === com ? pivot : y + 9, r: 1.8, fill: "#d9b44a"}, ctx.layer);
    const lever = ctx.el("line", {x1: com.x, y1: pivot, x2: nc.x, y2: y + 9, class: "bb-relay-lever"}, ctx.layer);
    const flash = ctx.el("circle", {cx: no.x, cy: y + 12, r: 9, class: "bb-relay-flash"}, ctx.layer);
    let was = null;
    const title = ctx.el("title", {}, ctx.layer, component.id + ": relay module");
    return {
      update(state) {
        const energized = Boolean(state.energized);
        lever.setAttribute("x2", (energized ? no : nc).x);
        ctx.layer.dataset.contact = energized ? "no" : "nc";
        if (was !== null && was !== energized) {  // Restarts the animation of the stylesheet
          flash.classList.remove("bb-relay-click");
          void flash.getBoundingClientRect();
          flash.classList.add("bb-relay-click");
        }
        was = energized;
        lamp.setAttribute("fill", state.energized ? "#4cff7a" : "#2b2f36");
        title.textContent = component.id + ": relay " + (state.energized ? "energized (COM-NO)" : "at rest (COM-NC)") + ", " + Math.round(state.clicks ?? 0) + " changeovers";
      },
    };
  },
});
