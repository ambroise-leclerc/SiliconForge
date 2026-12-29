// Pinout view: a colour-coded diagram of the package, each pin with its port, functions and Arduino name, and its
// live level. Clicking a port label drives that input, as on the breadboard and in the pin list.
//
// The diagram follows the package (#314): pins on two sides for a DIP or a SOIC, on four sides for a flat pack (QFN,
// QFP), numbered counter-clockwise from the corner that has the dot, as the data sheets draw them.
"use strict";

window.SiliconForgeViews = window.SiliconForgeViews || {};

window.SiliconForgeViews.pinout = (container, chip, ctx) => {
  const NS = "http://www.w3.org/2000/svg";
  const kinds = {
    ground: "GND", power: "Power", control: "Control", physical: "Physical pin", port: "Port pin", function: "Pin function",
    digital: "Digital pin", analog: "Analog related", pwm: "PWM pin", serial: "Serial pin", ide: "Arduino",
  };
  // As many label slots as the package has kinds of labels: six for the microcontrollers, fewer for a chip that has fewer.
  // A slot is as wide as its longest label asks: "PB5" fits the usual width, "IOT10A" and its level mark do not.
  const slotWidths = [44, 66, 50, 40, 40, 50].slice(0, Math.max(1, Math.min(6, chip.slotKinds?.length ?? 6))).map((usual, slot) => {
    const longest = Math.max(0, ...chip.pins.map((pin) => (pin.labels[slot] ?? "").split(":")[0].length));
    return Math.max(usual, Math.ceil(longest * 6.6) + (slot === 0 ? 24 : 10));
  });
  const gap = 4;
  const rowHeight = 28;
  const margin = 14;
  const sideWidth = slotWidths.reduce((sum, w) => sum + w + gap, 0) + 34;
  // A flat pack has as many pins on each of its four sides.
  const flat = /QF[NP]|LCC/i.test(chip.package ?? "") && chip.pins.length % 4 === 0 && chip.pins.length >= 8;

  const el = (tag, attributes = {}, parent = null, text = null) => {
    const element = document.createElementNS(NS, tag);
    for (const [key, value] of Object.entries(attributes)) element.setAttribute(key, value);
    if (text !== null) element.textContent = text;
    if (parent) parent.append(element);
    return element;
  };
  const box = (parent, x, y, w, text, kind) => {
    const group = el("g", {class: `po-box po-${kind}`}, parent);
    el("rect", {x, y: y - 10, width: w, height: 20, rx: 3}, group);
    el("text", {x: x + w / 2, y: y + 4, "text-anchor": "middle"}, group, text);
    return group;
  };

  const ports = new Map();  // Port name -> its box group
  /**
   * One pin in `parent`, whose origin is on the edge of the package: its leg, its number inside the package and its
   * labels going away from it, to the left (`direction` -1) or to the right (+1), at the height `y`.
   */
  const drawPin = (parent, pin, y, direction) => {
    const leftSide = direction < 0;
    el("rect", {x: leftSide ? -8 : 0, y: y - 4, width: 8, height: 8, class: "po-leg"}, parent);
    el("text", {x: -direction * 14, y: y + 4, class: "po-number", "text-anchor": "middle"}, parent, pin.n);
    let x = direction * 12;
    const lineEnd = {x, last: x};
    pin.labels.slice(0, slotWidths.length).forEach((label, slot) => {
      const w = slotWidths[slot];
      const start = leftSide ? x - w : x;
      x += direction * (w + gap);
      if (!label) return;
      const [text, kind = chip.slotKinds[slot]] = label.split(":");
      const group = box(parent, start, y, w, text, kind);
      lineEnd.last = leftSide ? start : start + w;
      if (slot === 0 && kind === "port") {
        ports.set(text, group);
        group.classList.add("po-io");
        group.dataset.pin = text;
        el("circle", {cx: leftSide ? start + w - 7 : start + 7, cy: y, r: 3.5, class: "po-level"}, group);
        group.querySelector("text").setAttribute("x", start + w / 2 + (leftSide ? -4 : 4));
        el("title", {}, group, `Pin ${pin.n}`);
        group.addEventListener("click", () => ctx.cycle(text));
      }
    });
    // Thin line behind the labels, as on the reference diagrams
    parent.prepend(el("line", {x1: lineEnd.x, x2: lineEnd.last, y1: y, y2: y, class: "po-line"}));
  };

  let width, height, svg;
  if (flat) {
    // Four sides of `side` pins round a square: 1 at the top of the left side, then down, along the bottom, up the right
    // side and back along the top. The labels of the bottom and of the top are read with the head turned.
    const side = chip.pins.length / 4;
    const pad = 18;
    const body = side * rowHeight + 2 * pad;
    const left = margin + sideWidth, top = margin + sideWidth;
    const right = left + body, bottom = top + body;
    width = right + sideWidth + margin;
    height = bottom + sideWidth + 70;
    svg = el("svg", {viewBox: `0 0 ${width} ${height}`, class: "pinout po-flat", role: "img", "aria-label": `${chip.name} pinout`});
    // As wide as it is drawn, whatever the panel: a square of labels fitted to the panel could not be read. The panel
    // scrolls to what does not fit, in both directions.
    svg.style.width = `${width}px`;
    svg.style.maxWidth = "none";
    el("rect", {x: left, y: top, width: body, height: body, rx: 6, class: "po-chip"}, svg);
    el("circle", {cx: left + pad + 12, cy: top + pad + 12, r: 5, class: "po-dot"}, svg);
    el("text", {x: (left + right) / 2, y: (top + bottom) / 2 + 6, class: "po-chip-name", "text-anchor": "middle"}, svg, chip.name);
    if (chip.package) el("text", {x: (left + right) / 2, y: (top + bottom) / 2 + 26, class: "po-chip-package", "text-anchor": "middle"}, svg, chip.package);
    const first = pad + rowHeight / 2;
    const groups = [
      el("g", {transform: `translate(${left} ${top + first})`}, svg),                  // Left, downwards
      el("g", {transform: `translate(${left + first} ${bottom}) rotate(-90)`}, svg),   // Bottom, to the right
      el("g", {transform: `translate(${right} ${bottom - first})`}, svg),              // Right, upwards
      el("g", {transform: `translate(${right - first} ${top}) rotate(90)`}, svg),      // Top, to the left
    ];
    for (const pin of chip.pins) {
      const index = pin.n - 1, which = Math.floor(index / side), along = (index % side) * rowHeight;
      if (which === 2) drawPin(groups[2], pin, -along, 1);
      else drawPin(groups[which], pin, along, -1);
    }
  } else {
    const half = chip.pins.length / 2;
    const chipWidth = 110;
    width = 2 * sideWidth + chipWidth + 2 * margin;
    const top = 26;
    height = top + half * rowHeight + 70;
    const chipLeft = margin + sideWidth;
    const chipRight = chipLeft + chipWidth;
    svg = el("svg", {viewBox: `0 0 ${width} ${height}`, class: "pinout", role: "img", "aria-label": `${chip.name} pinout`});
    const chipBottom = top + half * rowHeight - 6;
    el("rect", {x: chipLeft, y: top - 8, width: chipWidth, height: chipBottom - top + 8, rx: 6, class: "po-chip"}, svg);
    el("path", {d: `M ${(chipLeft + chipRight) / 2 - 12} ${top - 8} a 12 12 0 0 0 24 0`, class: "po-notch"}, svg);
    el("text", {x: (chipLeft + chipRight) / 2, y: (top + chipBottom) / 2, class: "po-chip-name", "text-anchor": "middle",
                transform: `rotate(90 ${(chipLeft + chipRight) / 2} ${(top + chipBottom) / 2})`}, svg, chip.name);
    const leftGroup = el("g", {transform: `translate(${chipLeft} 0)`}, svg), rightGroup = el("g", {transform: `translate(${chipRight} 0)`}, svg);
    for (const pin of chip.pins) {
      const leftSide = pin.n <= half;
      const row = leftSide ? pin.n - 1 : chip.pins.length - pin.n;
      drawPin(leftSide ? leftGroup : rightGroup, pin, top + row * rowHeight + 6, leftSide ? -1 : 1);
    }
  }

  const legend = el("g", {class: "po-legend"}, svg);
  let lx = margin;
  let ly = height - 46;
  for (const [kind, name] of Object.entries(kinds)) {
    const itemWidth = 30 + name.length * 6.4;
    if (lx + itemWidth > width - margin) {
      lx = margin;
      ly += 22;
    }
    el("rect", {x: lx, y: ly - 7, width: 14, height: 14, rx: 2}, el("g", {class: `po-box po-${kind}`}, legend));
    el("text", {x: lx + 19, y: ly + 4, class: "po-legend-text"}, legend, name);
    lx += itemWidth;
  }
  container.append(svg);

  return {
    update(state) {
      for (const pin of state.pins) {
        const group = ports.get(pin.name);
        if (!group) continue;
        group.dataset.state = pin.state;
        group.dataset.output = pin.output;
        group.dataset.forced = ctx.forced(pin.name);
        group.style.setProperty("--duty", pin.output ? pin.duty : pin.state === 1 ? 1 : 0);
        group.querySelector("title").textContent =
          `${pin.name}${pin.label ? ` (${pin.label})` : ""}: ${pin.output ? "output" : pin.pullUp ? "input, pull-up" : "input"}, ` +
          `${["low", "high", "floating"][pin.state]}${pin.output && pin.edges >= 2 ? `, PWM ${Math.round(pin.duty * 100)} %` : ""}` +
          (pin.output ? "" : " — click to drive");
      }
    },
  };
};
