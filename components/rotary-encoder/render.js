// Rotary encoder: a knurled knob seen from above, with a mark. The wheel over it, or a circular drag, turns it detent by
// detent, with a little jolt at each; a click without rotation presses it. Keyboard: left and right turn, Enter presses.
"use strict";

SiliconForge.components.define("rotary-encoder", {
  create(ctx, component) {
    const names = ["a", "common", "b", "sw1", "sw2"];
    const points = names.map((name) => ctx.at[name]);
    const centre = {x: points.reduce((sum, p) => sum + p.x, 0) / points.length, y: points.reduce((sum, p) => sum + p.y, 0) / points.length - 30};
    const detents = Number(component.properties?.detents ?? 20);
    ctx.layer.classList.add("bb-encoder");
    ctx.layer.setAttribute("tabindex", "0");
    ctx.layer.setAttribute("role", "slider");
    ctx.layer.setAttribute("aria-label", "Rotary encoder " + component.id);
    for (const point of points) ctx.el("line", {x1: point.x, y1: point.y, x2: centre.x + (point.x - centre.x) * 0.5, y2: centre.y + 14, class: "bb-lead"}, ctx.layer);
    ctx.el("rect", {x: centre.x - 19, y: centre.y - 19, width: 38, height: 38, rx: 4, class: "bb-encoder-body"}, ctx.layer);
    const control = ctx.el("g", {class: "bb-control bb-encoder-control"}, ctx.layer);
    const knob = ctx.el("g", {class: "bb-encoder-knob"}, control);
    ctx.el("circle", {cx: centre.x, cy: centre.y, r: 15, class: "bb-encoder-grip"}, knob);
    ctx.el("circle", {cx: centre.x, cy: centre.y, r: 11, class: "bb-encoder-cap"}, knob);
    ctx.el("line", {x1: centre.x, y1: centre.y - 4, x2: centre.x, y2: centre.y - 14, class: "bb-encoder-mark"}, knob);
    knob.style.transformOrigin = `${centre.x}px ${centre.y}px`;
    const title = ctx.el("title", {}, ctx.layer, component.id);
    const reduced = window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;
    knob.style.transition = reduced ? "none" : "transform 90ms cubic-bezier(.3, 2.2, .6, 1)";  // The overshoot of a detent
    let steps = 0, pressed = false, settleUntil = 0, drag = null, pulse = 0;
    const show = () => {
      knob.style.transform = `rotate(${steps * 360 / detents}deg)`;
      ctx.layer.setAttribute("aria-valuenow", String(steps));
      const text = `${steps} detent${Math.abs(steps) === 1 ? "" : "s"}${pressed ? ", pressed" : ""}`;
      ctx.layer.setAttribute("aria-valuetext", text);
      ctx.layer.classList.toggle("pressed", pressed);
      title.textContent = `${component.id}: ${text}`;
    };
    const turn = (by) => { steps += by; settleUntil = performance.now() + 400; show(); ctx.set("steps", steps); };
    const press = (down) => { if (pressed === down) return; pressed = down; settleUntil = performance.now() + 400; show(); ctx.set("pressed", down ? 1 : 0); };
    const angleOf = (event) => {
      const matrix = ctx.layer.getScreenCTM?.();
      if (!matrix) return 0;
      const at = new DOMPoint(event.clientX, event.clientY).matrixTransform(matrix.inverse());
      return Math.atan2(at.y - centre.y, at.x - centre.x) * 180 / Math.PI;
    };
    control.addEventListener("pointerdown", (event) => {
      if (event.button !== 0) return;
      ctx.capture(control, event);
      drag = {angle: angleOf(event), rest: 0, turned: false, x: event.clientX, y: event.clientY};
    });
    control.addEventListener("pointermove", (event) => {
      if (!drag || Math.hypot(event.clientX - drag.x, event.clientY - drag.y) < 4 && !drag.turned) return;
      const angle = angleOf(event);
      drag.rest += ((angle - drag.angle + 540) % 360) - 180;
      drag.angle = angle;
      const by = Math.trunc(drag.rest / (360 / detents));
      if (by) { drag.rest -= by * 360 / detents; drag.turned = true; turn(by); }
    });
    control.addEventListener("pointerup", () => {
      if (drag && !drag.turned) { press(true); clearTimeout(pulse); pulse = setTimeout(() => press(false), 150); }
      drag = null;
    });
    control.addEventListener("pointercancel", () => (drag = null));
    control.addEventListener("wheel", (event) => { event.preventDefault(); event.stopPropagation(); if (event.deltaY) turn(event.deltaY < 0 ? 1 : -1); }, {passive: false});
    ctx.layer.addEventListener("keydown", (event) => {
      if (event.ctrlKey || event.metaKey || event.altKey) return;
      if (event.key === "ArrowRight" || event.key === "ArrowLeft") { event.preventDefault(); event.stopPropagation(); turn(event.key === "ArrowRight" ? 1 : -1); }
      else if (event.key === "Enter") { event.preventDefault(); event.stopPropagation(); press(true); }
    });
    ctx.layer.addEventListener("keyup", (event) => { if (event.key === "Enter") { event.stopPropagation(); press(false); } });
    ctx.layer.addEventListener("blur", () => { clearTimeout(pulse); press(false); });
    show();
    return {
      update(state) {
        if (drag || performance.now() < settleUntil) return;
        steps = Number(state.steps ?? 0);
        pressed = Boolean(state.pressed);
        show();
      },
    };
  },
});
