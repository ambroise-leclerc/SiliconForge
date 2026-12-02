// RGB LED: a diffusing dome whose colour is the additive mix of its three channels, with the glow of the LEDs tinted by it.
// Off, the dome is milky white. Each channel's brightness comes from the electrical model.
"use strict";

SiliconForge.components.define("rgb-led", {
  create(ctx, component) {
    const offset = component.view.offset ?? [0, -32];
    const points = ["red", "common", "green", "blue"].map((name) => ctx.at[name]);
    const centre = {x: points.reduce((sum, p) => sum + p.x, 0) / 4 + offset[0], y: points[0].y + offset[1]};
    ctx.layer.classList.add("bb-led", "bb-rgb-led");
    for (const [index, point] of points.entries())
      ctx.el("polyline", {points: `${point.x},${point.y} ${point.x},${point.y - 5} ${centre.x + (index - 1.5) * 3},${centre.y + 8}`, class: "bb-lead"}, ctx.layer);
    const halo = ctx.el("circle", {cx: centre.x, cy: centre.y, r: 17, fill: "#fff", filter: `url(#${ctx.glow})`, opacity: 0}, ctx.layer);
    ctx.el("path", {d: `M ${centre.x - 10} ${centre.y + 7} h 20`, class: "bb-led-rim", stroke: "#cfd4da"}, ctx.layer);
    const dome = ctx.el("circle", {cx: centre.x, cy: centre.y, r: 9.5, fill: "#f4f1ea", class: "bb-led-lens"}, ctx.layer);
    ctx.el("ellipse", {cx: centre.x - 3.5, cy: centre.y - 3.5, rx: 2.6, ry: 3.6, class: "bb-led-shine"}, ctx.layer);
    const title = ctx.el("title", {}, ctx.layer, component.id);
    const channel = (state, name) => Math.max(0, Math.min(1, state[`${name}.brightness`] ?? 0));
    return {
      update(state) {
        const red = channel(state, "red"), green = channel(state, "green"), blue = channel(state, "blue");
        const level = Math.max(red, green, blue);
        const mix = [red, green, blue].map((value) => Math.round(255 * value));
        const colour = `rgb(${mix[0]}, ${mix[1]}, ${mix[2]})`;
        // Off, a milky white dome; lit, the additive mix, which the halo takes as its colour.
        dome.setAttribute("fill", level < 0.01 ? "#f4f1ea" : colour);
        halo.setAttribute("fill", colour);
        halo.setAttribute("opacity", (level * 0.95).toFixed(3));
        ctx.layer.dataset.mix = level < 0.01 ? "off" : colour;
        title.textContent = `${component.id}: R ${(red * 100).toFixed(0)} % · G ${(green * 100).toFixed(0)} % · B ${(blue * 100).toFixed(0)} %`;
      },
    };
  },
});
