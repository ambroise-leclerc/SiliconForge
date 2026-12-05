// Board in the Mega 2560 format (#130): 101.6 x 53.3 mm at the pitch of the breadboard (40 x 21 steps). A printed circuit
// with rounded corners, the chip in the middle with the mark of its pin 1, black headers with their holes, the silkscreen
// of the names of the connectors, a USB and a power socket, the quartz, the LED "L" and the power LED, and a RESET button
// that resets the microcontroller. Drawn with classes: the colours are CSS variables, readable in both themes.
// Rendering module of a board: SiliconForge.boards.define(id, {create(ctx, board)}); ctx.at maps the name of each point
// to its position {x, y}, ctx.box is the rectangle of the board on the world. The connectors themselves (the points that
// light with the state of their pin) are drawn by the view, above this drawing.
"use strict";

window.SiliconForge.boards.define("mega2560", {
  create({el, layer, at, pitch, box, reset}, board) {
    const {x: left, y: top, width, height} = box;
    const spot = (column, row) => ({x: left + column * pitch, y: top + row * pitch});
    const group = (name, parent = layer) => el("g", {class: name}, parent);
    const pcb = group("mega-pcb-group");
    el("rect", {x: left, y: top, width, height, rx: 9, class: "mega-pcb"}, pcb);
    el("rect", {x: left + 3, y: top + 3, width: width - 6, height: height - 6, rx: 7, class: "mega-pcb-edge"}, pcb);
    for (const [column, row] of [[1.2, 1.2], [1.2, 19.8], [38.8, 19.8], [38.8, 7.5], [19.5, 19.8]]) {
      const hole = spot(column, row);
      el("circle", {cx: hole.x, cy: hole.y, r: 3.4, class: "mega-mount"}, pcb);
    }
    // Headers: each connector is a black socket with its hole; neighbours make one housing.
    const sockets = group("mega-headers");
    for (const point of board.points) {
      const where = at[point.name];
      if (!where) continue;
      el("rect", {x: where.x - pitch / 2 + 0.6, y: where.y - pitch / 2 + 0.6, width: pitch - 1.2, height: pitch - 1.2, class: "mega-socket"}, sockets);
      el("rect", {x: where.x - 3.2, y: where.y - 3.2, width: 6.4, height: 6.4, rx: 1, class: "mega-socket-hole"}, sockets);
    }
    // The silkscreen: every name (`bb-silk`, which fades when the view is far), the tens always (`bb-silk-ten`).
    const silk = group("mega-silk");
    for (const point of board.points) {
      const where = at[point.name];
      if (!where || point.internal) continue;
      const name = point.name;
      const ten = /^[DA][1-9]?0$/.test(name);  // D0, D10, D20... A0, A10
      const cls = `bb-silk${ten ? " bb-silk-ten" : ""}`;
      const row = point.at[1], column = point.at[0];
      if (row <= 1) el("text", {x: where.x, y: where.y + pitch * 0.95, class: cls, "text-anchor": "end", transform: `rotate(-90 ${where.x} ${where.y + pitch * 0.95})`, dx: -1, dy: 3}, silk, name);
      else if (row >= 19) el("text", {x: where.x, y: where.y - pitch * 0.8, class: cls, "text-anchor": "start", transform: `rotate(-90 ${where.x} ${where.y - pitch * 0.8})`, dx: 1, dy: 3}, silk, name);
      else if (column >= 36) el("text", {x: where.x + pitch * 0.7, y: where.y + 3, class: cls}, silk, name);
      else el("text", {x: where.x - pitch * 0.7, y: where.y + 3, class: cls, "text-anchor": "end"}, silk, name);
    }
    for (const [text, column, row] of [["DIGITAL", 17, 2.6], ["COMMUNICATION", 27.5, 2.6], ["ANALOG IN", 17.5, 17.4], ["ANALOG IN", 26.2, 17.4], ["POWER", 7.5, 17.4]]) {
      const where = spot(column, row);
      el("text", {x: where.x, y: where.y, class: "mega-silk-title", "text-anchor": "middle"}, silk, text);
    }
    // The chip: a square with the mark of its pin 1, and its name.
    const chip = spot(21, 10.5);
    const body = group("mega-chip");
    el("rect", {x: chip.x - 54, y: chip.y - 54, width: 108, height: 108, rx: 5, class: "mega-chip-body"}, body);
    el("circle", {cx: chip.x - 42, cy: chip.y - 42, r: 3.6, class: "mega-chip-dot"}, body);
    el("text", {x: chip.x, y: chip.y - 4, class: "mega-chip-name", "text-anchor": "middle"}, body, "ATMEGA2560");
    el("text", {x: chip.x, y: chip.y + 10, class: "mega-chip-name small", "text-anchor": "middle"}, body, "16AU");
    // The quartz of the clock, as the parts soldered on the board describe it, and two capacitors beside it (drawn only).
    const crystal = (board.components ?? []).find((part) => part.type === "crystal");
    if (crystal) {
      const quartz = spot(10.5, 11);
      const can = group("mega-crystal", body);
      can.dataset.part = crystal.id;
      el("rect", {x: quartz.x - 22, y: quartz.y - 8, width: 44, height: 16, rx: 8, class: "mega-quartz"}, can);
      el("text", {x: quartz.x, y: quartz.y + 3, class: "mega-quartz-text", "text-anchor": "middle"}, can, (crystal.properties.frequency / 1e6).toFixed(3));
      el("title", {}, can, `Crystal, ${crystal.properties.frequency / 1e6} MHz`);
      for (const dx of [-30, 30]) el("rect", {x: quartz.x + dx - 4, y: quartz.y - 6, width: 8, height: 12, rx: 1, class: "mega-cap"}, body);
    }
    // The USB socket and the power jack on the left edge.
    const usb = spot(0, 5.5);
    el("rect", {x: usb.x - 4, y: usb.y, width: 62, height: 58, rx: 3, class: "mega-usb"}, body);
    el("rect", {x: usb.x + 40, y: usb.y + 10, width: 14, height: 38, rx: 2, class: "mega-usb-slot"}, body);
    const jack = spot(0, 15.2);
    el("rect", {x: jack.x - 4, y: jack.y, width: 52, height: 60, rx: 3, class: "mega-jack"}, body);
    el("circle", {cx: jack.x + 28, cy: jack.y + 30, r: 11, class: "mega-jack-hole"}, body);
    // The LEDs: "L" (D13) and the power one, which glow with the state the page gives them.
    const lamps = group("mega-leds");
    const ledAt = {l: spot(14, 3.2), pwr: spot(16.2, 3.2)};
    const lamp = (key, text, position) => {
      const lit = el("rect", {x: position.x - 6, y: position.y - 4, width: 12, height: 8, rx: 2, class: `mega-led ${key}`}, lamps);
      el("text", {x: position.x, y: position.y + 15, class: "bb-silk-ten mega-led-text", "text-anchor": "middle"}, lamps, text);
      return lit;
    };
    const lit = {"board:led-l": lamp("l", "L", ledAt.l), "board:led-pwr": lamp("pwr", "ON", ledAt.pwr)};
    // The RESET button: a click resets the microcontroller.
    const where = spot(2.4, 3.5);
    const button = el("g", {class: "mega-reset", tabindex: "0", role: "button", "aria-label": "Reset the microcontroller"}, layer);
    el("rect", {x: where.x - 9, y: where.y - 9, width: 18, height: 18, rx: 2, class: "mega-reset-body"}, button);
    el("circle", {cx: where.x, cy: where.y, r: 5.5, class: "mega-reset-cap"}, button);
    el("text", {x: where.x, y: where.y + 22, class: "bb-silk-ten", "text-anchor": "middle"}, button, "RESET");
    el("title", {}, button, "RESET: restarts the microcontroller");
    button.style.cursor = "pointer";
    const press = (event) => { event.stopPropagation(); reset?.(); };
    button.addEventListener("click", press);
    button.addEventListener("pointerdown", (event) => event.stopPropagation());
    button.addEventListener("keydown", (event) => { if (event.key === "Enter" || event.key === " ") { event.preventDefault(); reset?.(); } });
    el("title", {}, pcb, board.name);
    return {
      update(state) {
        for (const [id, element] of Object.entries(lit)) {
          const level = state.components?.[id]?.brightness ?? 0;
          element.style.setProperty("--level", String(Math.max(0, Math.min(1, level))));
          element.classList.toggle("on", level > 0.05);
        }
      },
    };
  },
});
