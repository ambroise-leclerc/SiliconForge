// WS2812B strip: a floating plate (drag it off the board) with one square per LED, filled with the colour the strip has
// latched (state pixelN as 0xRRGGBB, on a perceptual curve) and a halo, and the four wires of its connector to the pins.
"use strict";

SiliconForge.components.define("ws2812-strip", {
  create(ctx, component) {
    const names = ["gnd", "vcc", "din", "dout"];
    const colours = {gnd: "#222", vcc: "#c0392b", din: "#2ecc71", dout: "#3498db"};
    const count = Math.max(1, Math.min(64, Number(component.properties?.count ?? 8)));
    const points = names.map((n) => ctx.at[n]);
    const cx = (Math.min(...points.map((p) => p.x)) + Math.max(...points.map((p) => p.x))) / 2;
    const top = Math.min(...points.map((p) => p.y));
    const host = ctx.plate?.(component.id) ?? ctx.layer;
    ctx.layer.classList.add("bb-ws2812");
    const leads = ctx.el("g", {class: "bb-ws2812-leads", "pointer-events": "none"}, host);
    const plate = ctx.el("g", {class: "bb-ws2812-module", "data-component": component.id, role: "img", "aria-label": "WS2812 strip " + component.id}, host);
    const columns = Math.min(count, 16), rows = Math.ceil(count / columns), cell = 11;
    const width = columns * cell + 8, height = rows * cell + 8;
    const x = cx - width / 2, y = top - height - 24;
    let moveX = 0, moveY = 0;
    ctx.el("rect", {x, y, width, height, rx: 2, fill: "#d9d4c5", stroke: "#8c8672"}, plate);
    const cells = [], halos = [];
    for (let i = 0; i < count; ++i)  // The halos first, under every LED
      halos.push(ctx.el("circle", {cx: x + 4 + (i % columns) * cell + cell / 2, cy: y + 4 + Math.floor(i / columns) * cell + cell / 2, r: cell * 0.85,
                                   class: "bb-ws2812-halo", opacity: 0}, plate));
    for (let i = 0; i < count; ++i)
      cells.push(ctx.el("rect", {x: x + 4 + (i % columns) * cell + 1, y: y + 4 + Math.floor(i / columns) * cell + 1, width: cell - 2, height: cell - 2, rx: 1.5, fill: "#f4f4f4", stroke: "#999", "stroke-width": 0.5, "data-led": i}, plate));
    const lines = names.map((name) => ({
      outline: ctx.el("path", {fill: "none", stroke: "rgb(0 0 0 / .45)", "stroke-width": 3.2, "stroke-linecap": "round"}, leads),
      core: ctx.el("path", {fill: "none", stroke: colours[name], "stroke-width": 1.8, "stroke-linecap": "round"}, leads),
      name,
    }));
    const place = () => {
      lines.forEach(({outline, core, name}, i) => {
        const from = {x: x + width / 2 - 6 + i * 4 + moveX, y: y + height + moveY}, to = ctx.at[name];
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
    const title = ctx.el("title", {}, plate, component.id + ": WS2812B strip of " + count);
    return {
      update(state) {
        for (let i = 0; i < count; ++i) {
          const value = Math.round(state["pixel" + i] ?? 0);
          const r = (value >> 16) & 255, g = (value >> 8) & 255, b = value & 255;
          // A LED is linear and the eye is not: a perceptual curve (gamma 2.2) keeps the low levels visible. The colour is that of
          // the brightest channel at full scale, with its brightness on the same curve.
          const top = Math.max(r, g, b), seen = (v) => Math.round(255 * Math.pow(v / 255, 1 / 2.2));
          const colour = `rgb(${seen(r)} ${seen(g)} ${seen(b)})`;
          cells[i].setAttribute("fill", top ? colour : "#2b2f36");
          halos[i].setAttribute("fill", top ? colour : "none");
          halos[i].setAttribute("opacity", (0.55 * Math.pow(top / 255, 1 / 2.2)).toFixed(3));
        }
        title.textContent = component.id + ": " + count + " LEDs, " + Math.round(state.frames ?? 0) + " frames" + (state.errors ? ", " + state.errors + " errors" : "");
      },
    };
  },
});
