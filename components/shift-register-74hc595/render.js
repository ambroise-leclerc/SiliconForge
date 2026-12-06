// 74HC595 in a DIP-16 across the channel: a black body with its notch, the pin names along the edges, and a small lamp for
// each of the eight outputs (the byte of the storage register), lit when the output is high.
"use strict";

SiliconForge.components.define("shift-register-74hc595", {
  create(ctx, component) {
    const names = Object.keys(ctx.at);
    const xs = names.map((n) => ctx.at[n].x), ys = names.map((n) => ctx.at[n].y);
    const left = Math.min(...xs), right = Math.max(...xs), top = Math.min(...ys), bottom = Math.max(...ys);
    const middle = (top + bottom) / 2;
    ctx.layer.classList.add("bb-shift-register");
    ctx.layer.setAttribute("role", "img");
    ctx.layer.setAttribute("aria-label", "74HC595 " + component.id);
    for (const name of names) {
      const point = ctx.at[name];
      ctx.el("line", {x1: point.x, y1: point.y, x2: point.x, y2: point.y < middle ? middle - 8 : middle + 8, stroke: "#b8bcc2", "stroke-width": 1.6}, ctx.layer);
    }
    ctx.el("rect", {x: left - 6, y: middle - 9, width: right - left + 12, height: 18, rx: 2, fill: "#1b1d22", stroke: "#000", "stroke-width": 0.6}, ctx.layer);
    ctx.el("path", {d: `M${left - 6} ${middle - 3} a3 3 0 0 1 0 6`, fill: "#3a3d45"}, ctx.layer);
    ctx.el("text", {x: (left + right) / 2 + 2, y: middle + 2.2, "text-anchor": "middle", "font-size": 6, fill: "#c9ccd2", "pointer-events": "none"}, ctx.layer, "74HC595");
    const lamps = [];
    for (let i = 0; i < 8; ++i) {
      const point = ctx.at["q" + "abcdefgh"[i]];
      const cy = point.y < middle ? top - 5 : bottom + 5;
      lamps.push(ctx.el("circle", {cx: point.x, cy, r: 2.2, fill: "#2b2f36", stroke: "#000", "stroke-width": 0.4, class: "bb-595-lamp"}, ctx.layer));
    }
    // The name of each pin, inside the body: shown at zoom, as the functions of the pins of the chip.
    const printed = {ser: "SER", srclk: "SRCLK", rclk: "RCLK", oe: "OE", srclr: "SRCLR", vcc: "VCC", gnd: "GND", qhs: "QH'"};
    for (const name of names) {
      const point = ctx.at[name], upper = point.y < middle;
      const y = upper ? middle - 8.4 : middle + 8.4;
      ctx.el("text", {x: point.x, y, class: "bb-pin-function bb-595-pin", "text-anchor": upper ? "end" : "start", "dominant-baseline": "central",
                      transform: `rotate(-90 ${point.x} ${y})`}, ctx.layer, printed[name] ?? name.toUpperCase());
    }
    for (const name of names)
      ctx.el("circle", {cx: ctx.at[name].x, cy: ctx.at[name].y, r: 4, class: "bb-probe-ring"}, ctx.layer);
    const title = ctx.el("title", {}, ctx.layer, component.id + ": 74HC595");
    return {
      update(state) {
        const byte = Math.round(state.outputs ?? 0);
        for (let i = 0; i < 8; ++i) {
          const lit = state["q" + i + ".enabled"] && (byte >> i) & 1;
          lamps[i].setAttribute("fill", lit ? "#ffd84a" : "#2b2f36");
        }
        title.textContent = component.id + ": 74HC595, outputs 0b" + byte.toString(2).padStart(8, "0") + (state.powered ? "" : " (not powered)");
      },
    };
  },
});
