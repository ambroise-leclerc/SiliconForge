// Buzzer: a black cylinder seen from above with its vent. When it sounds, concentric waves leave it, at a pace tied to the
// frequency (bounded to stay readable), and the nearest note is written ("440 Hz · A4"). Still under prefers-reduced-motion.
"use strict";

SiliconForge.components.define("buzzer", {
  create(ctx, component) {
    const plus = ctx.at.plus;
    const minus = ctx.at.minus;
    const centre = {x: (plus.x + minus.x) / 2, y: (plus.y + minus.y) / 2 - 24};
    const reduced = window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;
    ctx.layer.classList.add("bb-buzzer");
    ctx.layer.dataset.kind = component.properties.kind;
    ctx.el("polyline", {points: `${plus.x},${plus.y} ${plus.x},${plus.y - 6} ${centre.x - 6},${centre.y + 9}`, class: "bb-lead"}, ctx.layer);
    ctx.el("polyline", {points: `${minus.x},${minus.y} ${minus.x},${minus.y - 6} ${centre.x + 6},${centre.y + 9}`, class: "bb-lead"}, ctx.layer);
    const waves = [0, 1, 2].map(() => ctx.el("circle", {cx: centre.x, cy: centre.y, r: 12, class: "bb-buzzer-wave", opacity: 0}, ctx.layer));
    ctx.el("circle", {cx: centre.x, cy: centre.y, r: 12, class: "bb-buzzer-body"}, ctx.layer);
    ctx.el("circle", {cx: centre.x, cy: centre.y, r: 3.2, class: "bb-buzzer-vent"}, ctx.layer);
    ctx.el("text", {x: centre.x - 8, y: centre.y - 6, class: "bb-buzzer-sign", "text-anchor": "middle"}, ctx.layer, "+");
    const note = ctx.el("text", {x: centre.x, y: centre.y - 17, class: "bb-buzzer-note", "text-anchor": "middle"}, ctx.layer, "");
    const title = ctx.el("title", {}, ctx.layer, component.id);
    const names = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"];
    /** "440 Hz · A4": the nearest note of the equal temperament, with its octave. */
    const noteOf = (hertz) => {
      const number = Math.round(69 + 12 * Math.log2(hertz / 440));
      return `${Math.round(hertz)} Hz · ${names[((number % 12) + 12) % 12]}${Math.floor(number / 12) - 1}`;
    };
    let phase = 0;
    let animation = 0;
    let rate = 0;
    const draw = () => {
      for (const [index, wave] of waves.entries()) {
        const t = (phase + index / waves.length) % 1;
        wave.setAttribute("r", (12 + t * 14).toFixed(2));
        wave.setAttribute("opacity", ((1 - t) * 0.7).toFixed(2));
      }
    };
    const tick = (now) => {
      phase = (now / 1000 * rate) % 1;
      draw();
      animation = requestAnimationFrame(tick);
    };
    return {
      update(state) {
        const sounding = (state.sounding ?? false) === true || state.sounding === 1;
        const hertz = state.frequency ?? 0;
        ctx.layer.dataset.sounding = String(sounding);
        note.textContent = sounding && hertz > 0 ? noteOf(hertz) : "";
        title.textContent = sounding ? `${component.id}: ${noteOf(hertz)}` : `${component.id}: silent`;
        // The pace of the waves follows the frequency, between one and four a second so that it stays readable.
        rate = sounding ? Math.min(4, Math.max(1, Math.log2(Math.max(hertz, 50) / 50) / 2.5 * 3)) : 0;
        if (!sounding || reduced) {
          cancelAnimationFrame(animation);
          animation = 0;
          for (const wave of waves) wave.setAttribute("opacity", sounding && reduced ? 0.45 : 0);
          if (sounding && reduced) draw();
        } else if (!animation) {
          animation = requestAnimationFrame(tick);
        }
      },
    };
  },
});
