// Sipeed Tang Nano 4K (#343): a black printed circuit of 60 x 22.9 mm at the pitch of the breadboard, its two headers of
// 22 pins with the number of the pin of the package beside each, the QFN48 in the middle, the USB-C socket on the left
// and the HDMI one on the right, the 27 MHz oscillator, the LED of pin 10 and the keys S1 and S2, which are pressed as
// a push button of the breadboard is. The connectors themselves (the points that light with the state of their pin) are
// drawn by the view, above this drawing.
// Rendering module of a board: SiliconForge.boards.define(id, {create(ctx, board)}).
"use strict";

window.SiliconForge.boards.define("tang-nano-4k", {
  create({el, layer, at, pitch, box, set}, board) {
    const {x: left, y: top} = box;
    const spot = (column, row) => ({x: left + column * pitch, y: top + row * pitch});
    const group = (name, parent = layer) => el("g", {class: name}, parent);
    const rows = board.points.filter((point) => point.at).map((point) => point.at[1]);
    const upper = Math.min(...rows), lower = Math.max(...rows);
    const columns = board.size[0];
    const pcb = group("tang-pcb-group");
    const corner = spot(0.2, upper - 0.55);
    el("rect", {x: corner.x, y: corner.y, width: (columns - 0.4) * pitch, height: (lower - upper + 1.1) * pitch, rx: 4, class: "tang-pcb"}, pcb);
    el("title", {}, pcb, board.name);
    // The headers: a plated hole for each pin, and beside it what the pinout of Sipeed calls it.
    const pads = group("tang-pads");
    const silk = group("tang-silk");
    for (const point of board.points) {
      const where = at[point.name];
      if (!where) continue;
      el("circle", {cx: where.x, cy: where.y, r: 5.4, class: "tang-pad"}, pads);
      const inward = point.at[1] === upper ? 1 : -1;
      const y = where.y + inward * pitch * 0.62;
      const text = point.net ?? point.name;
      el("text", {x: where.x, y, class: `bb-silk${point.net ? " bb-silk-ten" : ""}`, "text-anchor": inward > 0 ? "end" : "start", transform: `rotate(-90 ${where.x} ${y})`, dy: 2.3}, silk, text);
    }
    // The chip, the oscillator and the two sockets (drawn only).
    const body = group("tang-parts");
    const middle = (upper + lower) / 2;
    const chip = spot(columns / 2, middle);
    el("rect", {x: chip.x - 22, y: chip.y - 22, width: 44, height: 44, rx: 2, class: "mega-chip-body"}, body);
    el("circle", {cx: chip.x - 16, cy: chip.y - 16, r: 2.2, class: "mega-chip-dot"}, body);
    el("text", {x: chip.x, y: chip.y + 1, class: "mega-chip-name small", "text-anchor": "middle"}, body, "GW1NSR");
    el("text", {x: chip.x, y: chip.y + 11, class: "mega-chip-name small", "text-anchor": "middle"}, body, "4C");
    const clock = spot(columns / 2 + 3.4, middle);
    const can = group("tang-oscillator", body);
    el("rect", {x: clock.x - 14, y: clock.y - 9, width: 28, height: 18, rx: 2, class: "mega-quartz"}, can);
    el("text", {x: clock.x, y: clock.y + 2.5, class: "mega-quartz-text", "text-anchor": "middle"}, can, "27.000");
    el("title", {}, can, "Oscillator, 27 MHz, on pin 45");
    const usb = spot(0, middle);
    el("rect", {x: usb.x, y: usb.y - 26, width: 30, height: 52, rx: 5, class: "mega-usb"}, body);
    el("title", {}, el("rect", {x: usb.x + 4, y: usb.y - 18, width: 8, height: 36, rx: 3, class: "mega-usb-slot"}, body), "USB-C");
    const hdmi = spot(columns, middle);
    el("rect", {x: hdmi.x - 34, y: hdmi.y - 44, width: 36, height: 88, rx: 3, class: "mega-usb"}, body);
    el("text", {x: hdmi.x - 16, y: hdmi.y + 3, class: "mega-quartz-text", "text-anchor": "middle", transform: `rotate(-90 ${hdmi.x - 16} ${hdmi.y + 3})`}, body, "HDMI");
    // The LED of pin 10, which glows with the state the page gives it.
    const lamps = group("mega-leds");
    const ledAt = spot(columns / 2 - 3.6, middle - 1.4);
    const lamp = el("rect", {x: ledAt.x - 6, y: ledAt.y - 4, width: 12, height: 8, rx: 2, class: "mega-led"}, lamps);
    lamp.dataset.part = "board:led";
    el("text", {x: ledAt.x, y: ledAt.y + 15, class: "bb-silk-ten mega-led-text", "text-anchor": "middle"}, lamps, "LED");
    // The keys: held while the pointer, the space bar or Enter holds them.
    const keys = {};
    const key = (id, name, pin, position) => {
      const button = el("g", {class: "bb-button tang-key", tabindex: "0", role: "button", "aria-label": `Key ${name} of the board, on pin ${pin}`, "aria-pressed": "false"}, layer);
      button.dataset.part = `board:${id}`;
      el("rect", {x: position.x - 10, y: position.y - 10, width: 20, height: 20, rx: 2, class: "bb-button-body"}, button);
      el("circle", {cx: position.x, cy: position.y, r: 5.5, class: "bb-button-cap"}, button);
      el("text", {x: position.x + 14, y: position.y + 3, class: "bb-silk-ten"}, button, name);
      el("title", {}, button, `${name}: pulls pin ${pin} to ground while it is held`);
      let pressed = false;
      const show = (down) => { button.classList.toggle("pressed", down); button.setAttribute("aria-pressed", String(down)); };
      const press = (down) => {
        if (pressed === down) return;
        pressed = down;
        show(down);
        set?.(id, "pressed", down ? 1 : 0);
      };
      button.addEventListener("pointerdown", (event) => {
        event.stopPropagation();
        try { button.setPointerCapture(event.pointerId); } catch { /* Not an active pointer */ }
        press(true);
      });
      button.addEventListener("pointerup", () => press(false));
      button.addEventListener("pointercancel", () => press(false));
      button.addEventListener("keydown", (event) => { if (event.key === " " || event.key === "Enter") { event.preventDefault(); event.stopPropagation(); press(true); } });
      button.addEventListener("keyup", (event) => { if (event.key === " " || event.key === "Enter") { event.stopPropagation(); press(false); } });
      button.addEventListener("blur", () => press(false));
      keys[`board:${id}`] = {show, held: () => pressed};
    };
    key("s1", "S1", 14, spot(3, middle - 1.6));
    key("s2", "S2", 15, spot(3, middle + 1.6));
    return {
      update(state) {
        const level = Math.max(0, Math.min(1, state.components?.["board:led"]?.brightness ?? 0));
        lamp.style.setProperty("--level", String(level));
        lamp.classList.toggle("on", level > 0.05);
        // Another window, or a test bench, may hold a key.
        for (const [id, entry] of Object.entries(keys)) if (!entry.held()) entry.show(Boolean(state.components?.[id]?.pressed));
      },
    };
  },
});
