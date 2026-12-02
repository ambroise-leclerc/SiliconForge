// SOIC-14 breakout (#129): a small green board under the chip, with a pad where each pin of the board goes into the
// breadboard. Rendering module of a board: SiliconForge.boards.define(id, {create(ctx, board)}), ctx.at maps the name of
// each point to its position {x, y}.
"use strict";

window.SiliconForge.boards.define("breakout-soic14", {
  create({el, layer, at, pitch}, board) {
    const points = board.points.map((point) => at[point.name]);
    const left = Math.min(...points.map((p) => p.x)) - pitch / 2 - 2;
    const right = Math.max(...points.map((p) => p.x)) + pitch / 2 + 2;
    const top = Math.min(...points.map((p) => p.y)) - 14;
    const bottom = Math.max(...points.map((p) => p.y)) + 14;
    el("rect", {x: left, y: top, width: right - left, height: bottom - top, rx: 3, class: "bb-board-pcb", fill: "#2a7a4b", stroke: "#1b5434", "stroke-width": 1.2}, layer);
    for (const point of points) el("circle", {cx: point.x, cy: point.y, r: 4.2, class: "bb-board-pad", fill: "#d9b44a"}, layer);
    el("text", {x: (left + right) / 2, y: bottom - 3, "text-anchor": "middle", class: "bb-board-label", fill: "#cfe8d6", "font-size": 6}, layer, board.name);
    el("title", {}, layer, board.name);
  },
});
