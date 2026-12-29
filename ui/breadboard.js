// Breadboard view: the chip on a breadboard, in the circuit served by sf.circuit() (ADR 0005).
//
// This file draws the board, the chip and its live pins. It knows no component type: each component of the circuit is
// drawn by the rendering module of its type, components/<type>/render.js, loaded on demand. A module registers itself
// with SiliconForge.components.define(type, {create(ctx, component)}); create() draws into ctx.layer and returns
// {update(state)}, called on every frame with the state of the component computed by the electrical model in C++
// (brightness, pressed, position...). User interactions go back through ctx.set(name, value), i.e. sf.component.set.
"use strict";

window.SiliconForge = window.SiliconForge || {};

/**
 * What the breadboard view and the previews of the catalog share: the geometry of the board, and the drawing helpers
 * that the rendering modules receive in their context.
 */
window.SiliconForge.breadboardDrawing = window.SiliconForge.breadboardDrawing || (() => {
  const NS = "http://www.w3.org/2000/svg";
  const pitch = 18;
  const left = 36;
  const rowY = {j: 78, i: 96, h: 114, g: 132, f: 150, e: 186, d: 204, c: 222, b: 240, a: 258};
  const railY = {"T-": 22, "T+": 40, "B+": 296, "B-": 314};
  const el = (tag, attributes = {}, parent = null, text = null) => {
    const element = document.createElementNS(NS, tag);
    for (const [key, value] of Object.entries(attributes)) element.setAttribute(key, value);
    if (text !== null) element.textContent = text;
    if (parent) parent.append(element);
    return element;
  };
  const columnX = (column) => left + (column - 1) * pitch;
  /** "e6" -> hole coordinates, "T+12" -> rail hole coordinates. */
  const hole = (spec) => {
    const rail = /^([TB][+-])(\d+)$/.exec(spec);
    if (rail) return {x: columnX(Number(rail[2])), y: railY[rail[1]]};
    const match = /^([a-j])(\d+)$/.exec(spec);
    if (!match) throw new Error(`breadboard: bad hole "${spec}"`);
    return {x: columnX(Number(match[2])), y: rowY[match[1]]};
  };
  /**
   * Where an instrument is connected: a coloured, labelled marker on the hole and a lead of the same colour to the
   * tag of the instrument. The symbol and the colour are those of the jack on the instrument panel (ui/devices.js):
   * plus (red), minus (black), com (ground symbol), volt (yellow V), load (blue Ω).
   */
  const probe = (parent, point, tag, {kind, symbol, title}) => {
    const group = el("g", {class: `bb-probe ${kind}`}, parent);
    el("path", {d: `M ${point.x} ${point.y} Q ${point.x} ${tag.y + 16} ${tag.x} ${tag.y + 16}`, class: "bb-probe-lead"}, group);
    el("circle", {cx: point.x, cy: point.y, r: 7, class: "bb-probe-dot"}, group);
    if (symbol === "ground") {
      el("path", {d: `M ${point.x} ${point.y - 4} v 2.5 M ${point.x - 4} ${point.y - 1.5} h 8 M ${point.x - 2.6} ${point.y + 0.8} h 5.2 M ${point.x - 1.2} ${point.y + 3} h 2.4`,
                  class: "bb-probe-symbol"}, group);
    } else {
      el("text", {x: point.x, y: point.y + 3.4, class: "bb-probe-text", "text-anchor": "middle"}, group, symbol);
    }
    if (title) el("title", {}, group, title);
    return group;
  };
  /** The tag of an instrument on the board: its name and, below it, a reading (`.reading`), centred on `centre`. */
  const instrumentTag = (parent, centre, text) => {
    const width = Math.max(66, text.length * 6.6 + 12);
    const group = el("g", {class: "bb-instrument-tag"}, parent);
    el("rect", {x: centre.x - width / 2, y: centre.y - 1, width, height: 34, rx: 4, class: "bb-tag-box"}, group);
    el("text", {x: centre.x, y: centre.y + 13, class: "bb-tag-text", "text-anchor": "middle"}, group, text);
    group.reading = el("text", {x: centre.x, y: centre.y + 27, class: "bb-tag-reading", "text-anchor": "middle"}, group, "");
    return group;
  };
  /**
   * A TO-92 package seen from the front, on its three legs (#131): the flat face with the marking, the legs named when
   * zoomed in. It lightens with the current it carries, and a halo in the colour of errors tells it overheats.
   * `legs` are three terminal names, the middle one placing the package.
   */
  const to92 = (ctx, component, {legs, marking, kind, current, regions}) => {
    const points = legs.map((name) => ctx.at[name]);
    const offset = component.view.offset ?? [0, -24];
    const centre = {x: points[1].x + offset[0], y: points[1].y + offset[1]};
    ctx.layer.classList.add(`bb-${kind}`, "bb-to92");
    points.forEach((leg, index) => {
      el("line", {x1: leg.x, y1: leg.y, x2: centre.x + (index - 1) * 8, y2: centre.y + 9, class: "bb-lead"}, ctx.layer);
      el("text", {x: leg.x + 6, y: leg.y - 7, class: "bb-pin-function bb-to92-leg", "text-anchor": "middle"}, ctx.layer, legs[index][0].toUpperCase());
    });
    const halo = el("circle", {cx: centre.x, cy: centre.y - 3, r: 18, class: "bb-to92-halo", filter: `url(#${ctx.glow})`, opacity: 0}, ctx.layer);
    const outline = `M ${centre.x - 14} ${centre.y + 9} v -18 q 0 -4 4 -6 q 10 -4 20 0 q 4 2 4 6 v 18 z`;
    el("path", {d: outline, class: "bb-to92-body"}, ctx.layer);
    const lit = el("path", {d: outline, class: "bb-to92-lit", opacity: 0}, ctx.layer);
    el("rect", {x: centre.x - 11, y: centre.y - 9, width: 22, height: 16, rx: 1, class: "bb-to92-face"}, ctx.layer);
    el("text", {x: centre.x, y: centre.y + 2, class: "bb-to92-marking", "text-anchor": "middle"}, ctx.layer, marking);
    const title = el("title", {}, ctx.layer, component.id);
    return {
      update(state) {
        const region = regions[Math.round(state.region ?? 0)] ?? regions[0];
        const amperes = state[current] ?? 0;
        const hot = Boolean(state.overheating);
        ctx.layer.dataset.region = region;
        ctx.layer.dataset.overheating = String(hot);
        lit.setAttribute("opacity", (Math.min(1, Math.abs(amperes) / 0.2) * 0.45).toFixed(3));
        halo.setAttribute("opacity", hot ? 0.9 : 0);
        title.textContent = `${component.id}: ${marking}, ${region}, ${(amperes * 1000).toFixed(2)} mA, ${((state.power ?? 0) * 1000).toFixed(0)} mW${hot ? ", OVERHEATING" : ""}`;
      },
    };
  };
  // Where the rows and the rails are stays here: the others ask for the position of a hole (`hole`, #129).
  return {pitch, left, el, columnX, hole, probe, instrumentTag, to92};
})();

/**
 * The rendering modules of the boards that carry a chip (boards/<id>/render.js, #129), loaded on demand like those of the
 * components: a module registers itself with SiliconForge.boards.define(id, {create(ctx, board)}), where `board` is what
 * Circuit::view() gives as `chipBoard` and ctx.at holds the position of each point by name.
 */
window.SiliconForge.boards = window.SiliconForge.boards || (() => {
  const known = new Map();
  const loading = new Map();
  return {
    define(id, renderer) { known.set(id, renderer); },
    get: (id) => known.get(id),
    load: (id) => {
      if (known.has(id)) return Promise.resolve(known.get(id));
      if (!loading.has(id)) {
        loading.set(id, new Promise((resolve) => {
          const script = document.createElement("script");
          script.src = `boards/${encodeURIComponent(id)}/render.js`;
          script.onload = () => resolve(known.get(id));
          script.onerror = () => resolve(undefined);
          document.head.append(script);
        }));
      }
      return loading.get(id);
    },
  };
})();

/**
 * The temperature slider above a selected sensor (#132, #133), from blue to red with the degrees: its gestures are its
 * own, the part does not move with them (class bb-control). `centre` is the point above which it stands. Returns
 * {mark(value), get sliding()}; `set(value)` is called while the user slides.
 */
window.SiliconForge.temperatureSlider = (ctx, id, {centre, min, max, set}) => {
  const slider = ctx.el("g", {class: "bb-env-slider bb-control"}, ctx.layer);
  const from = centre.x - 24, rail = centre.y;
  ctx.el("rect", {x: from - 8, y: rail - 20, width: 64, height: 29, rx: 5, class: "bb-env-card"}, slider);
  const gradient = ctx.el("linearGradient", {id: "bb-cold-hot-" + id, gradientUnits: "userSpaceOnUse", x1: from, y1: rail, x2: from + 48, y2: rail},
                          ctx.el("defs", {}, slider));
  ctx.el("stop", {offset: 0, "stop-color": "hsl(220 80% 55%)"}, gradient);
  ctx.el("stop", {offset: 1, "stop-color": "hsl(0 80% 55%)"}, gradient);
  const track = ctx.el("line", {x1: from, y1: rail, x2: from + 48, y2: rail, class: "bb-env-track"}, slider);
  track.style.stroke = "url(#" + gradient.id + ")";
  const handle = ctx.el("g", {class: "bb-env-handle"}, slider);
  const knob = ctx.el("circle", {cx: 0, cy: 0, r: 4.5}, handle);
  const reading = ctx.el("text", {x: centre.x, y: rail - 11, class: "bb-env-value", "text-anchor": "middle"}, slider);
  let sliding = false;
  const slide = (event) => {
    const matrix = ctx.layer.getScreenCTM?.();
    if (!matrix) return;
    const x = new DOMPoint(event.clientX, event.clientY).matrixTransform(matrix.inverse()).x;
    set(Math.round((min + Math.min(1, Math.max(0, (x - from) / 48)) * (max - min)) * 2) / 2);
  };
  slider.addEventListener("pointerdown", (event) => { if (event.button === 0) { ctx.capture(slider, event); sliding = true; slide(event); } });
  slider.addEventListener("pointermove", (event) => { if (sliding) slide(event); });
  slider.addEventListener("pointerup", () => (sliding = false));
  slider.addEventListener("pointercancel", () => (sliding = false));
  return {
    mark(value) {
      const part = (value - min) / (max - min);
      handle.setAttribute("transform", `translate(${from + part * 48} ${rail})`);
      knob.setAttribute("fill", "hsl(" + Math.round(220 - part * 220) + " 80% 55%)");
      reading.textContent = value.toFixed(1) + " °C";
    },
    get sliding() { return sliding; },
  };
};

window.SiliconForge.components = window.SiliconForge.components || (() => {
  const types = new Map();    // Type -> rendering module
  const loading = new Map();  // Type -> Promise of its script
  let previews = 0;           // Numbers the glow filter of each preview, whose identifier must be unique in the page
  /** Loads components/<type>/render.js once. Resolves to the module, or to undefined when the type has none. */
  const load = (type) => {
    if (types.has(type)) return Promise.resolve(types.get(type));
    if (!loading.has(type)) {
      loading.set(type, new Promise((resolve) => {
        const script = document.createElement("script");
        script.src = `components/${encodeURIComponent(type)}/render.js`;
        script.onload = () => resolve(types.get(type));
        script.onerror = () => resolve(undefined);
        document.head.append(script);
      }));
    }
    return loading.get(type);
  };
  /** The preview of a type that cannot be drawn: a rounded square with its initials ("push-button" -> "PB"). */
  const fallback = (svg, type, name) => {
    const {el} = window.SiliconForge.breadboardDrawing;
    const initials = type.split("-").map((word) => word[0] ?? "").join("").slice(0, 2).toUpperCase();
    svg.replaceChildren();
    svg.classList.add("bb-preview-fallback");
    svg.dataset.fallback = "true";
    for (const [key, value] of Object.entries({viewBox: "0 0 48 48", width: 48, height: 48})) svg.setAttribute(key, value);
    el("rect", {x: 1, y: 1, width: 46, height: 46, rx: 10}, svg);
    el("text", {x: 24, y: 29, "text-anchor": "middle"}, svg, initials);
    svg.prepend(el("title", {}, null, name));
  };
  /**
   * A standalone <svg> of a component type, drawn by its rendering module on the reference placement of its catalog
   * entry (catalog.placement of its component.json, served by siliconForge.catalog()) and framed on what it drew with a
   * margin of 4 px. `properties` override the defaults of the type; `options.state` goes to update() ({brightness: 1}
   * shows a lit LED); `options.holes` draws the holes of the board under it, for scale. The module gets the context of
   * the breadboard with inert interactions: nothing it does reaches the circuit. A type without module or placement, or
   * a module that throws, gives a fallback with the initials of the type, and a warning in the console.
   */
  const preview = async (type, properties = {}, options = {}) => {
    const {el, hole, pitch, columnX, probe, instrumentTag} = window.SiliconForge.breadboardDrawing;
    const svg = el("svg", {class: "bb-preview", role: "img", "data-type": type});
    let name = type;
    try {
      const catalog = await window.siliconForge?.catalog?.();
      const entry = catalog?.types.find((candidate) => candidate.type === type);
      if (!entry) throw new Error("not in the catalog");
      name = entry.name;
      const placement = entry.catalog.placement;
      if (!placement) throw new Error("no reference placement in its catalog entry");
      const renderer = await load(type);
      if (!renderer?.create) throw new Error("no rendering module");
      const glow = `bb-preview-glow-${++previews}`;
      el("feGaussianBlur", {stdDeviation: 5}, el("filter", {id: glow, x: "-100%", y: "-100%", width: "300%", height: "300%"}, el("defs", {}, svg)));
      const layer = el("g", {"data-type": type}, svg);
      const defaults = Object.fromEntries(Object.entries(entry.properties).map(([key, property]) => [key, property.default]));
      const component = {id: type, type, at: {...placement}, properties: {...defaults, ...properties}, view: {}, pin: ""};
      const at = Object.fromEntries(Object.entries(placement).map(([terminal, spec]) => [terminal, hole(spec)]));
      const inert = () => {};
      const instance = renderer.create({
        el, layer, at, hole, pitch, glow,
        probe: (point, tag, probeOptions) => probe(layer, point, tag, probeOptions),
        instrumentTag: (centre, text) => instrumentTag(layer, centre, text),
        capture: inert, set: inert, floating: inert, refit: inert,
        screen: async () => null, netLabel: () => null, wireColor: () => null, plate: () => null,
      }, component) || {};
      if (options.state) instance.update?.(options.state);
      for (const focusable of svg.querySelectorAll("[tabindex]")) focusable.removeAttribute("tabindex");
      // Measured in the document, out of sight: a detached element has no geometry.
      svg.style.cssText = "position: fixed; left: -10000px; top: 0; visibility: hidden";
      document.body.append(svg);
      const box = layer.getBBox();
      if (!(box.width > 0 && box.height > 0)) throw new Error("its module drew nothing");
      if (options.holes) {
        const holes = el("g", {class: "bb-preview-holes"});
        svg.insertBefore(holes, layer);
        const first = Math.ceil((box.x - columnX(1)) / pitch) + 1;
        const last = Math.floor((box.x + box.width - columnX(1)) / pitch) + 1;
        for (const row of ["j", "i", "h", "g", "f", "e", "d", "c", "b", "a", "T-", "T+", "B+", "B-"]) {
          const y = hole(`${row}1`).y;
          if (y < box.y || y > box.y + box.height) continue;
          for (let column = first; column <= last; ++column)  // The rails have a gap every six columns
            if (row.length === 1 || ((column - 1) % 6 + 6) % 6 !== 5) el("rect", {x: columnX(column) - 3, y: y - 3, width: 6, height: 6, rx: 1.2}, holes);
        }
      }
      const round = (value) => Math.round(value * 10) / 10;
      const [x, y, width, height] = [round(box.x - 4), round(box.y - 4), round(box.width + 8), round(box.height + 8)];
      svg.setAttribute("viewBox", `${x} ${y} ${width} ${height}`);
      svg.setAttribute("width", width);
      svg.setAttribute("height", height);
      svg.prepend(el("title", {}, null, name));
    } catch (error) {
      console.warn(`SiliconForge.components.preview("${type}"): ${error.message}; drawn as a fallback`);
      fallback(svg, type, name);
    } finally {
      svg.remove();
      svg.removeAttribute("style");
    }
    svg.setAttribute("aria-label", name);
    return svg;
  };
  return {
    define(type, renderer) { types.set(type, renderer); },
    get: (type) => types.get(type),
    load,
    preview,
  };
})();

window.SiliconForgeViews = window.SiliconForgeViews || {};

window.SiliconForgeViews.breadboard = (container, chip, ctx, circuit) => {
  const {pitch, left, el, columnX, hole: holeOf, probe, instrumentTag} = window.SiliconForge.breadboardDrawing;
  const rows = ["T-", "T+", "j", "i", "h", "g", "f", "e", "d", "c", "b", "a", "B+", "B-"];
  const rails = rows.filter((name) => name.length === 2);
  const strips = rows.filter((name) => name.length === 1);
  const yOf = (row) => holeOf(`${row}1`).y;
  const topRail = yOf("T-");  // Where the vertical positions of a board beside the breadboard are counted from
  const half = chip.pins.length / 2;
  /** What a positive rail carries: the voltage that feeds the chip, "5 V" or "3.3 V" (#304). */
  const supplyLabel = `${chip.supplyVoltage ?? 5} V`;
  // Without a circuit the chip sits alone in the middle of a board long enough for it.
  // A circuit may have no breadboard at all, only the board of its chip (#130): then no column, no hole, no rail.
  const columns = circuit ? (circuit.board?.columns ?? 0) : Math.max(30, half + 10);
  const first = circuit ? (circuit.chip.column ?? 1) : Math.floor((columns - half) / 2) + 1;
  // The format of the breadboard (#129): which rails it has, and whether they are cut in the middle. Without these fields,
  // the board of every circuit written before them: two pairs of rails, whole.
  const layout = circuit?.board?.layout ?? "full";
  const railsOf = circuit?.board?.rails ?? (layout === "mini" ? "none" : "both");
  const railSplit = Boolean(circuit?.board?.railSplit);
  const splitAfter = Math.floor(columns / 2);
  const hasRail = (side) => railsOf === "both" || railsOf === (side === "T" ? "top" : "bottom");
  const chipBoard = circuit?.chipBoard?.mount === "plug-in" ? circuit.chipBoard : null;
  /** The board of the chip when it lies beside the breadboard (#130): its points are where the wires start, not holes. */
  const standalone = circuit?.chipBoard?.mount === "standalone" ? circuit.chipBoard : null;
  const pointOf = (spec) => standalone?.points.find((candidate) => candidate.name === spec.slice(1));
  /** Hole pitches from the first column of the breadboard and its top rail to the point of the board: where it is on the world. */
  const pointAt = (point) => ({x: left + (standalone.at[0] + point.at[0] - 1) * pitch, y: topRail + (standalone.at[1] + point.at[1]) * pitch});
  /** "@D13" -> the hole of the plug-in board that carries the chip, which the point stands for; any other spec as it is. */
  const plain = (spec) => {
    if (typeof spec !== "string" || !spec.startsWith("@")) return spec;
    const point = chipBoard?.points.find((candidate) => candidate.name === spec.slice(1));
    return point ? `${point.at[1] === 0 ? "e" : "f"}${first + point.at[0]}` : spec;
  };
  /** The coordinates of a hole or of a point of the board that carries the chip. */
  const hole = (spec) => {
    if (standalone && typeof spec === "string" && spec.startsWith("@")) {
      const point = pointOf(spec);
      if (!point?.at) throw new Error(`breadboard: bad point "${spec}"`);
      return pointAt(point);
    }
    return holeOf(plain(spec));
  };
  const width = left * 2 + (Math.max(columns, standalone ? standalone.at[0] + standalone.size[0] : 0, 1) - 1) * pitch;
  const height = 340;
  const glow = `bb-glow-${Math.random().toString(36).slice(2, 8)}`;

  const svg = el("svg", {viewBox: `0 0 ${width} ${height}`, class: "breadboard", role: "img",
                         "aria-label": `${chip.name} on a breadboard${circuit ? `: ${circuit.name}` : ""}`});
  const defs = el("defs", {}, svg);
  // Everything drawn is in this group: the camera (ui/camera.js, #127) moves and scales it, never the viewBox.
  const world = el("g", {class: "bb-world"}, svg);
  el("feGaussianBlur", {stdDeviation: 5}, el("filter", {id: glow, x: "-100%", y: "-100%", width: "300%", height: "300%"}, defs));
  // The outline of a part selected in the circuit editor: a 1.5 px line 3 px around its silhouette, faint on hover.
  for (const [id, opacity] of [["ce-outline", 1], ["ce-outline-hover", 0.4]]) {
    const filter = el("filter", {id, x: "-20%", y: "-20%", width: "140%", height: "140%"}, defs);
    el("feMorphology", {in: "SourceAlpha", operator: "dilate", radius: 4.5, result: "outer"}, filter);
    el("feMorphology", {in: "SourceAlpha", operator: "dilate", radius: 3, result: "inner"}, filter);
    el("feComposite", {in: "outer", in2: "inner", operator: "out", result: "ring"}, filter);
    el("feFlood", {class: "ce-outline-colour", "flood-opacity": opacity, result: "colour"}, filter);
    el("feComposite", {in: "colour", in2: "ring", operator: "in", result: "line"}, filter);
    const merge = el("feMerge", {}, filter);
    el("feMergeNode", {in: "line"}, merge);
    el("feMergeNode", {in: "SourceGraphic"}, merge);
  }

  // The holes of a row are one path: a board has thousands of them, and WebKitGTK paints one element per hole at a cost
  // that a drag pays at every image (#221).
  const holeRow = (y, drawn) => {
    let d = "";
    for (let column = 1; column <= columns; ++column)
      if (drawn(column)) d += `M${columnX(column) - 1.8} ${y - 3}h3.6a1.2 1.2 0 0 1 1.2 1.2v3.6a1.2 1.2 0 0 1-1.2 1.2h-3.6a1.2 1.2 0 0 1-1.2-1.2v-3.6a1.2 1.2 0 0 1 1.2-1.2z`;
    return d;
  };

  // Board, rails and holes ----------------------------------------------------------------------------------------
  const plateWidth = left * 2 + (columns - 1) * pitch;
  if (columns > 0) {
    el("rect", {x: 2, y: 2, width: plateWidth - 4, height: height - 4, rx: 10, class: "bb-board"}, world);
    el("rect", {x: 8, y: 160, width: plateWidth - 16, height: 16, rx: 3, class: "bb-channel"}, world);
    for (const name of rails) {
      const y = yOf(name);
      if (!hasRail(name[0])) continue;
      const positive = name.endsWith("+");
      const lineY = name.startsWith("T") ? (positive ? y + 9 : y - 9) : (positive ? y - 9 : y + 9);
      // A split rail is two lines with a gap between them, as on the long boards.
      for (const [x1, x2] of railSplit ? [[16, columnX(splitAfter) + pitch / 2 - 3], [columnX(splitAfter + 1) - pitch / 2 + 3, plateWidth - 16]] : [[16, plateWidth - 16]])
        el("line", {x1, x2, y1: lineY, y2: lineY, class: positive ? "bb-rail-plus" : "bb-rail-minus"}, world);
      el("text", {x: 12, y: y + 4, class: positive ? "bb-rail-label plus" : "bb-rail-label", "text-anchor": "middle"}, world, positive ? "+" : "−");
      el("title", {}, world.lastChild, positive ? supplyLabel : "GND");
      el("path", {d: holeRow(y, (column) => (column - 1) % 6 !== 5), class: "bb-hole"}, world);
    }
    for (const row of strips) {
      const y = yOf(row);
      el("text", {x: 18, y: y + 3.5, class: "bb-label", "text-anchor": "middle"}, world, row);
      el("text", {x: plateWidth - 18, y: y + 3.5, class: "bb-label", "text-anchor": "middle"}, world, row);
      el("path", {d: holeRow(y, () => true), class: "bb-hole"}, world);
    }
    for (let column = 1; column <= columns; column += column === 1 ? 4 : 5) {
      el("text", {x: columnX(column), y: yOf("j") - 12, class: "bb-label", "text-anchor": "middle"}, world, column);
      el("text", {x: columnX(column), y: yOf("a") + 18, class: "bb-label", "text-anchor": "middle"}, world, column);
    }
  }

  // Chip -----------------------------------------------------------------------------------------------------------
  const pinCount = chip.pins.length;
  const chipLayer = el("g", {class: "bb-chip", tabindex: "0", role: "img", "aria-label": `Chip ${chip.name}`}, world);
  const chipLeft = columnX(first) - 10;
  const chipRight = columnX(first + half - 1) + 10;
  const chipTop = yOf("f") - 6;
  const chipBottom = yOf("e") + 6;
  const legs = new Map();  // Port name -> leg element
  if (!standalone) {
    const pinFunctions = [];
    for (const pin of chip.pins) {
      const bottom = pin.n <= half;
      const column = bottom ? first + pin.n - 1 : first + pinCount - pin.n;
      const port = pin.labels[0].split(":")[0];
      const leg = el("rect", {x: columnX(column) - 4, y: bottom ? chipBottom - 2 : chipTop - 6, width: 8, height: 8, rx: 1.5, class: "bb-leg"}, chipLayer);
      const description = pin.labels.filter(Boolean).map((label) => label.split(":")[0]).join(" · ");
      el("title", {}, leg, `Pin ${pin.n}: ${description}`);  // update() adds the state in brackets
      // Beyond 300 % the leg says all its functions, written up the body of the chip (#127).
      // Each side has its half of the body: the functions wrap into short lines, side by side, so that two facing pins
      // never run into each other.
      const lines = [];
      for (const name of description.split(" · ")) {
        const last = lines.at(-1);
        if (last !== undefined && last.length + name.length + 3 <= 12) lines[lines.length - 1] = `${last} · ${name}`;
        else lines.push(name);
      }
      pinFunctions.push({x: columnX(column), y: bottom ? chipBottom - 3 : chipTop + 3, anchor: bottom ? "start" : "end", lines, text: description});
      if (pin.port) {
        legs.set(port, leg);
        leg.classList.add("bb-io");
        leg.dataset.pin = port;
        // Alt-click shows the pin among the channels of the instrument, or takes it out; a plain click forces its level.
        leg.addEventListener("click", (event) => (event.altKey && ctx.toggleChannel ? ctx.toggleChannel(port) : ctx.cycle(port)));
      }
    }
    el("rect", {x: chipLeft, y: chipTop, width: chipRight - chipLeft, height: chipBottom - chipTop, rx: 2, class: "bb-chip-body"}, chipLayer);
    for (const {x, y, anchor, lines, text} of pinFunctions) {
      const label = el("g", {class: "bb-pin-function", "data-functions": text, "aria-hidden": "true"}, chipLayer);
      lines.forEach((line, at) => {
        const across = x + (at - (lines.length - 1) / 2) * 2.9 + 1;
        el("text", {x: across, y, "text-anchor": anchor, transform: `rotate(-90 ${across} ${y})`}, label, line);
      });
    }
    el("path", {d: `M ${chipLeft} ${168 - 7} a 7 7 0 0 1 0 14`, class: "bb-chip-notch"}, chipLayer);
    el("circle", {cx: columnX(first), cy: chipBottom - 7, r: 2.2, class: "bb-chip-dot"}, chipLayer);
    el("text", {x: (chipLeft + chipRight) / 2, y: 172, class: "bb-chip-name", "text-anchor": "middle"}, chipLayer, chip.name.toLowerCase());
  } else {
    // The connectors of a board of its own: a point lights as the leg of a chip does, and is clicked to force the pin.
    for (const point of standalone.points) {
      if (!point.at) continue;  // An internal node of the parts soldered on the board
      const {x, y} = pointAt(point);
      const pin = point.pin ? chip.pins.find((candidate) => candidate.n === point.pin) : null;
      const leg = el("rect", {x: x - 4, y: y - 4, width: 8, height: 8, rx: 1.5, class: "bb-leg bb-point", "data-point": point.name}, chipLayer);
      const functions = pin ? pin.labels.filter(Boolean).map((label) => label.split(":")[0]).join(" · ") : point.net ?? "";
      el("title", {}, leg, pin ? `${point.name} · pin ${pin.n}: ${functions}` : `${point.name}: ${functions}`);
      if (pin?.port) {
        legs.set(pin.labels[0].split(":")[0], leg);
        leg.classList.add("bb-io");
        leg.dataset.pin = pin.labels[0].split(":")[0];
        leg.addEventListener("click", () => ctx.cycle(leg.dataset.pin));
      }
    }
  }
  // The board that carries the chip, drawn under it by its own module (boards/<id>/render.js).
  let boardUpdate = null;  // update(state) of the module of the board, which draws the LEDs soldered on it
  if (circuit?.chipBoard) {
    const boardLayer = el("g", {class: "bb-chip-board", "data-board": circuit.chipBoard.id});
    world.insertBefore(boardLayer, chipLayer);
    window.SiliconForge.boards.load(circuit.chipBoard.id).then((renderer) => {
      if (!svg.isConnected || typeof renderer?.create !== "function") return;
      const at = Object.fromEntries(circuit.chipBoard.points.filter((point) => point.at).map((point) => [point.name, standalone ? pointAt(point)
        : hole(`${point.at[1] === 0 ? "e" : "f"}${first + point.at[0]}`)]));
      // A board of its own is drawn in a box: its top left corner and its size on the world.
      const box = standalone ? {x: left + (standalone.at[0] - 1) * pitch, y: topRail + standalone.at[1] * pitch, width: standalone.size[0] * pitch, height: standalone.size[1] * pitch} : null;
      try {
        // `set(id, name, value)` acts on a part soldered on the board (a key held down), as ctx.set does for a component.
        const set = (id, name, value) => ctx.setComponent?.(`board:${id}`, name, value);
        const instance = renderer.create({el, layer: boardLayer, at, hole, pitch, columnX, first, box, reset: () => ctx.reset?.(), set}, circuit.chipBoard);
        boardUpdate = typeof instance?.update === "function" ? instance.update : null;
        if (boardUpdate && lastState) boardUpdate(lastState);
        // A board of its own lies beyond the breadboard: the view grows to it, even when no part is drawn after it (#343).
        growToFit();
      } catch (error) {
        console.warn(`boards/${circuit.chipBoard.id}: ${error.message ?? error}`);
      }
    });
  }
  // A board of its own is moved by dragging it, as the plate of a display: held to the grid of the holes, refused on the breadboard.
  let onRefused = null;
  if (standalone) {
    const boardLayer = world.querySelector(".bb-chip-board");
    boardLayer.dataset.draggable = "";
    boardLayer.style.cursor = "grab";
    boardLayer.addEventListener("pointerdown", (event) => {
      if (event.button !== 0) return;
      const toBoard = world.getScreenCTM()?.inverse();
      if (!toBoard) return;
      const point = (e) => new DOMPoint(e.clientX, e.clientY).matrixTransform(toBoard);
      const start = point(event);
      let steps = [0, 0];
      const show = () => { for (const layer of [boardLayer, chipLayer]) layer.setAttribute("transform", `translate(${steps[0] * pitch} ${steps[1] * pitch})`); };
      try { boardLayer.setPointerCapture(event.pointerId); } catch { /* A synthetic pointer cannot be captured */ }
      boardLayer.style.cursor = "grabbing";
      const move = (e) => {
        const now = point(e);
        steps = [Math.round((now.x - start.x) / pitch), Math.round((now.y - start.y) / pitch)];
        show();
      };
      const stop = () => {
        boardLayer.removeEventListener("pointermove", move);
        boardLayer.removeEventListener("pointerup", stop);
        boardLayer.removeEventListener("pointercancel", stop);
        boardLayer.style.cursor = "grab";
        const back = () => { steps = [0, 0]; show(); };
        if (!steps[0] && !steps[1]) return back();
        Promise.resolve(ctx.moveBoard?.([standalone.at[0] + steps[0], standalone.at[1] + steps[1]])).catch((error) => {
          back();
          onRefused?.(String(error?.message ?? error).replace(/^[^:]*: /, ""));
        });
      };
      boardLayer.addEventListener("pointermove", move);
      boardLayer.addEventListener("pointerup", stop);
      boardLayer.addEventListener("pointercancel", stop);
      event.preventDefault();
    });
  }
  container.append(svg);

  // Components: each one drawn by the module of its type ---------------------------------------------------------
  /** Keeps receiving the pointer outside the element; synthetic events (UI tests) have no capturable pointer. */
  const capture = (element, event) => {
    try { element.setPointerCapture(event.pointerId); } catch { /* Not an active pointer */ }
  };
  const drawn = new Map();  // Id -> update(state) of its rendering module
  const placed = new Map();  // Id -> {component, renderer, layer, footprint}: what can be drawn again elsewhere
  let lastState = null;
  /** The layer above everything, for the plates (displays): a plate dragged over the chip or the probes stays in front. */
  const plateLayer = el("g", {class: "bb-plates"});
  /** The group of the plate of component `key` in that layer, replacing the one a redrawing left. */
  const plate = (key) => {
    plateLayer.querySelector(`[data-plate="${CSS.escape(key)}"]`)?.remove();
    return el("g", {"data-plate": key}, plateLayer);
  };
  /** A component drawn beyond the board (the panel of a display) makes the view taller instead of being cut off. */
  const growToFit = () => {
    try {
      // The box is in the units of the world, whatever the view box: it is written only when it changes, since each
      // writing lays the whole drawing out again.
      const top = Math.min(0, Math.floor(world.getBBox().y) - 4);
      const view = `0 ${top} ${width} ${height - top}`;
      if (svg.getAttribute("viewBox") !== view) svg.setAttribute("viewBox", view);
    } catch { /* Not rendered yet: the board keeps its size */ }
  };
  /** growToFit reads the layout: once for all the parts drawn in a turn, not once a part (#135). */
  let growing = false;
  const growSoon = () => {
    if (growing) return;
    growing = true;
    queueMicrotask(() => { growing = false; growToFit(); });
  };
  /**
   * Makes `plate` (a group) draggable anywhere, over the board or off it. Where the user leaves it is part of the circuit
   * (`view.offset` of component `key`, set by an edit operation, ADR 0013), so that it is saved and undone with the rest.
   * A position kept by an earlier version in the storage of this browser is read once and moved into the circuit.
   */
  const floating = (plate, key, moved) => {
    const storage = `siliconforge.plate.${key}`;
    let dx = 0, dy = 0;
    const offset = placed.get(key)?.component.view?.offset;
    if (Array.isArray(offset) && offset.length === 2 && offset.every(Number.isFinite)) {
      [dx, dy] = offset;
    } else {
      try {
        const saved = JSON.parse(localStorage.getItem(storage) ?? "null");
        if (saved && Number.isFinite(saved.dx) && Number.isFinite(saved.dy)) {
          ({dx, dy} = saved);
          Promise.resolve(ctx.setView?.(key, {offset: [dx, dy]})).then(() => {
            try { localStorage.removeItem(storage); } catch { /* Storage may be unavailable */ }
          }, () => {});
        }
      } catch { /* Storage may be unavailable */ }
    }
    const apply = () => { plate.setAttribute("transform", `translate(${dx} ${dy})`); moved?.(dx, dy); };
    apply();
    plate.style.cursor = "grab";
    plate.addEventListener("pointerdown", (event) => {
      if (event.button !== 0) return;
      const toBoard = world.getScreenCTM()?.inverse();
      if (!toBoard) return;
      const point = (e) => new DOMPoint(e.clientX, e.clientY).matrixTransform(toBoard);
      const start = point(event), origin = {dx, dy};
      try { plate.setPointerCapture(event.pointerId); } catch { /* A synthetic pointer cannot be captured */ }
      plate.style.cursor = "grabbing";
      const move = (e) => {
        const now = point(e);
        dx = origin.dx + now.x - start.x;
        dy = origin.dy + now.y - start.y;
        apply();
      };
      const stop = () => {
        plate.removeEventListener("pointermove", move);
        plate.removeEventListener("pointerup", stop);
        plate.removeEventListener("pointercancel", stop);
        plate.style.cursor = "grab";
        growToFit();
        if (dx !== origin.dx || dy !== origin.dy)
          Promise.resolve(ctx.setView?.(key, {offset: [Math.round(dx), Math.round(dy)]})).catch(() => { dx = origin.dx; dy = origin.dy; apply(); });
      };
      plate.addEventListener("pointermove", move);
      plate.addEventListener("pointerup", stop);
      plate.addEventListener("pointercancel", stop);
      event.preventDefault();
    });
  };
  /** The pins of the chip by strip of holes ("bottom7": the holes a to e of column 7), for netLabel. */
  const legStrips = new Map();
  if (standalone) for (const point of standalone.points) if (point.at) legStrips.set(`point:${point.name}`, point.net ?? point.name);
  for (const pin of standalone ? [] : chip.pins) {
    if (!pin.port) continue;
    const names = pin.labels.filter(Boolean).map((label) => label.split(":")[0]);
    const named = names.find((name) => /^[DA]\d+$/.test(name)) ?? names[0];
    if (chipBoard) {  // The strip that the point of the board for this pin is on, wherever the board puts it
      const point = chipBoard.points.find((candidate) => candidate.pin === pin.n);
      if (point) legStrips.set(`${point.at[1] === 0 ? "bottom" : "top"}${first + point.at[0]}`, named);
      continue;
    }
    const bottom = pin.n <= half;
    legStrips.set(`${bottom ? "bottom" : "top"}${bottom ? first + pin.n - 1 : first + pinCount - pin.n}`, named);
  }
  // Nets: the strips of holes joined by the jumper wires (#121). A strip is the holes a to e of a column ("bottom7"), f
  // to j ("top7"), or a whole rail ("T+"); the wires join strips into nets. Computed from the circuit, on the page.
  const stripOf = (spec) => {
    spec = plain(spec);
    if (standalone && spec.startsWith("@")) return `point:${spec.slice(1)}`;  // A connector of the board is a strip of its own
    const match = /^([a-j])(\d+)$/.exec(spec);
    if (match) return `${"jihgf".includes(match[1]) ? "top" : "bottom"}${match[2]}`;
    const rail = spec.replace(/\d+$/, "");
    // The two halves of a cut rail are two strips: "T+L" and "T+R".
    return railSplit ? `${rail}${Number(spec.slice(rail.length)) > splitAfter ? "R" : "L"}` : rail;
  };
  /** The column of holes of `spec`, or the hole itself on a rail or a board: what shares the colour of a jumper wire. */
  function columnStrip(hole) {
    const match = /^([a-j])(\d+)$/.exec(hole);
    return match ? `${"jihgf".includes(match[1]) ? "top" : "bottom"}${match[2]}` : hole;
  }
  /** The holes of a strip drawn on the board: a column of five holes, or a rail with its gaps. */
  const stripHoles = (key) => {
    if (key.startsWith("point:")) return [`@${key.slice(6)}`];
    const match = /^(top|bottom)(\d+)$/.exec(key);
    if (match) return [...(match[1] === "top" ? "fghij" : "abcde")].map((row) => `${row}${match[2]}`);
    const holes = [];
    const rail = key.slice(0, 2);
    for (let column = railSplit && key.endsWith("R") ? splitAfter + 1 : 1; column <= (railSplit && key.endsWith("L") ? splitAfter : columns); ++column)
      if ((column - 1) % 6 !== 5) holes.push(`${rail}${column}`);
    return holes;
  };
  /** The strips joined to the strip of `spec` through the wires, its own first, the nearest ones before the others. */
  // What the wires of the circuit join and colour, by strip: read once a circuit, not once a terminal (#135).
  let indexed = null, links = new Map(), colours = new Map();
  const index = () => {
    if (indexed === circuit) return;
    indexed = circuit;
    links = new Map();
    colours = new Map();
    for (const wire of circuit?.wires ?? []) {
      for (const [a, b] of [[wire.from, wire.to], [wire.to, wire.from]]) {
        const from = stripOf(a);
        if (!links.has(from)) links.set(from, []);
        links.get(from).push(stripOf(b));
        if (!colours.has(columnStrip(a))) colours.set(columnStrip(a), wire.color ?? "red");
      }
    }
  };
  const joined = (spec) => {
    index();
    const strips = [stripOf(spec)];
    const seen = new Set(strips);
    for (let next = 0; next < strips.length; ++next)
      for (const other of links.get(strips[next]) ?? [])
        if (!seen.has(other)) { seen.add(other); strips.push(other); }
    return strips;
  };
  /** The supply pins of the chip by strip of holes ("bottom13": "GND"), to name the nets they reach. */
  const supplyStrips = new Map();
  for (const pin of standalone ? [] : chip.pins) {
    if (pin.port || !pin.labels?.[0]) continue;
    const bottom = pin.n <= half;
    supplyStrips.set(`${bottom ? "bottom" : "top"}${bottom ? first + pin.n - 1 : first + pinCount - pin.n}`, pin.labels[0].split(":")[0]);
  }
  /** The name of the chip pin wired to the hole `spec` through the jumper wires ("D10"), null when none is. */
  const netLabel = (spec) => joined(spec).map((key) => legStrips.get(key)).find(Boolean) ?? null;
  /**
   * The net of the hole `spec`: the holes of every strip joined to its own by the wires ({holes, strips}), and what it
   * carries (`label`): the chip pin ("D13"), else the supply ("5 V") for a positive rail, "GND" for a negative one, else null.
   */
  const net = (spec) => {
    const strips = joined(spec);
    const rail = strips.find((key) => /^[TB][+-][LR]?$/.test(key));
    const label = strips.map((key) => legStrips.get(key)).find(Boolean) ?? strips.map((key) => supplyStrips.get(key)).find(Boolean)
      ?? (rail ? (rail[1] === "+" ? supplyLabel : "GND") : null);
    return {holes: strips.flatMap(stripHoles), strips, label};
  };
  /** The colour of a jumper wire, as the wire component draws it. */
  const wireColours = {red: "#d8312b", black: "#2b2b2b", yellow: "#e8c51c", green: "#2fa84f", blue: "#2f6fd8", orange: "#ec7a1c", white: "#e8e8e8"};
  /** The colour of the wire plugged in the same strip of holes as `spec` ("j21" and "h21" share one), null when there is none. */
  const wireColor = (spec) => {
    index();
    const colour = colours.get(columnStrip(spec));
    return colour ? (wireColours[colour] ?? colour) : null;
  };
  /** Draws a component with its terminals in `holes`, in place of its previous drawing when there is one. */
  const draw = (entry, holes) => {
    const {component, renderer} = entry;
    const layer = el("g", {"data-id": component.id, "data-type": component.type});
    if (component.pin) layer.dataset.pin = component.pin;
    const focused = Boolean(entry.layer?.contains(document.activeElement));  // Kept on the new drawing (keyboard users)
    if (entry.layer) entry.layer.replaceWith(layer); else entry.parent.append(layer);
    entry.layer = layer;
    if (!renderer) {
      el("title", {}, layer, `${component.id}: no rendering module for "${component.type}"`);
      return;
    }
    const at = Object.fromEntries(Object.entries(holes).map(([terminal, spec]) => [terminal, hole(spec)]));
    const instance = renderer.create({
      el, layer, at, hole, pitch, glow, capture,
      rotation: component.rotation ?? 0,  // Quarter turns of a fixed footprint, in degrees: `at` is already turned
      probe: (point, tag, options) => probe(layer, point, tag, options),
      instrumentTag: (centre, text) => instrumentTag(layer, centre, text),
      set: (name, value) => ctx.setComponent(component.id, name, value),
      screen: () => ctx.screen(component.id),
      floating,
      refit: growToFit,
      wireColor,
      netLabel,
      plate,
    }, {...component, at: holes}) || {};
    layer.classList.add("bb-part");
    if (!layer.hasAttribute("tabindex")) layer.setAttribute("tabindex", "0");
    if (!layer.hasAttribute("role")) layer.setAttribute("role", "img");
    layer.setAttribute("aria-label", describePart(entry, holes));
    if (focused) layer.focus({preventScroll: true});
    growSoon();
    if (instance.update) {
      drawn.set(component.id, instance.update);
      if (lastState?.components?.[component.id]) instance.update(lastState.components[component.id]);
    }
  };
  const pending = new Map();  // Id -> the component being loaded, so that a later edit wins over an earlier one
  let onPlaced = null;  // Told of each component drawn (re)placed, for the circuit editor
  const place = async (component, parent) => {
    placed.delete(component.id);
    pending.set(component.id, component);
    const renderer = await window.SiliconForge.components.load(component.type);
    if (!svg.isConnected) return;  // The view was replaced meanwhile.
    const entry = {component, renderer, parent, layer: null, footprint: circuit?.types?.[component.type]?.footprint};
    if (pending.get(component.id) !== component) return;  // Removed or replaced meanwhile
    pending.delete(component.id);
    placed.set(component.id, entry);
    draw(entry, component.at);
    onPlaced?.(component.id);
  };

  // Geometry for the circuit editor (ui/circuit-editor.js): the holes, the footprints, what is free. The editor predicts
  // with these whether a gesture is valid; the C++ model decides (ADR 0013, decision 2).
  const rowPitch = {"T-": 0, "T+": 1, j: 3, i: 4, h: 5, g: 6, f: 7, e: 9, d: 10, c: 11, b: 12, a: 13, "B+": 15, "B-": 16};
  const parse = (spec) => {
    const match = /^([TB][+-]|[a-j])(\d+)$/.exec(plain(spec));
    return match ? {row: match[1], column: Number(match[2])} : null;
  };
  const format = ({row, column}) => `${row}${column}`;
  const isRail = (row) => row.length === 2;
  /** Holes drawn on the board: the rails have a gap every six columns. */
  const exists = ({row, column}) => rows.includes(row) && column >= 1 && column <= columns && (!isRail(row) || ((column - 1) % 6 !== 5 && hasRail(row[0])));
  /** Where a hole or a point of the board is, in hole pitches: x to the right, y downwards from the top rail. */
  const position = (spec) => {
    if (standalone && spec.startsWith("@")) {
      const point = pointOf(spec);
      return point?.at ? {x: standalone.at[0] + point.at[0], y: standalone.at[1] + point.at[1]} : null;
    }
    const where = parse(spec);
    return where ? {x: where.column, y: rowPitch[where.row]} : null;
  };
  /** The distance of two holes or points in hole pitches, as the wire is long. */
  const distanceOf = (from, to) => {
    const a = position(from), b = position(to);
    return a && b ? Math.hypot(a.x - b.x, a.y - b.y) : NaN;
  };
  const length = (a, b) => Math.hypot(a.column - b.column, rowPitch[a.row] - rowPitch[b.row]);
  /** Holes of the leads, the wires and the chip legs, with what takes each one (":chip" for a leg). */
  let taken = new Map();
  /** The holes under the chip: both rows of its legs, or the points of the board that carries it. */
  const legHoles = () => {
    if (standalone) return [];
    if (chipBoard) return chipBoard.points.map((point) => `${point.at[1] === 0 ? "e" : "f"}${first + point.at[0]}`);
    const holes = [];
    for (let column = first; column < first + half; ++column) holes.push(`e${column}`, `f${column}`);
    return holes;
  };
  const occupy = () => {
    taken = new Map();
    // The legs of the chip, on a bare board too: a part placed there must not land on them.
    for (const spec of legHoles()) taken.set(spec, ":chip");
    if (!circuit) return;
    for (const component of circuit.components) for (const spec of Object.values(component.at)) taken.set(plain(spec), component.id);
    for (const [index, wire] of circuit.wires.entries()) {
      const id = wire.id ?? `wire-${index + 1}`;
      taken.set(plain(wire.from), id);
      taken.set(plain(wire.to), id);
    }
    for (const spec of legHoles()) taken.set(spec, ":chip");
  };
  occupy();
  /**
   * Whether the footprint of `entry` accepts its terminals in `holes` (terminal -> spec): holes on the board, free or its
   * own, rails for a free footprint only, the span or the length of a dipole, the offsets of a fixed footprint. `own`
   * lists more holes the gesture frees (the other members of a group).
   */
  const accepts = (entry, holes, own = new Set(Object.values(entry.component.at))) => {
    const specs = Object.values(holes);
    if (new Set(specs).size !== specs.length) return false;
    const where = specs.map(parse);
    for (const [index, spec] of specs.entries()) {
      if (!where[index] || (!exists(where[index]) && !own.has(spec))) return false;
      if (taken.has(spec) && !own.has(spec)) return false;
    }
    const footprint = entry.footprint ?? {kind: "free"};
    if (footprint.kind === "free") return where.length !== 2 || footprint.maximum === undefined || length(where[0], where[1]) <= footprint.maximum + 1e-9;
    if (where.some((hole) => isRail(hole.row))) return false;
    if (footprint.kind === "span") {
      const span = Math.abs(where[0].column - where[1].column);
      return where[0].row === where[1].row && span >= footprint.minimum && span <= footprint.maximum;
    }
    // Fixed: every terminal at its offset from the first one, as described or mirrored along the row, then turned by the
    // rotation of the part (quarter turns clockwise, rows counted downwards), as validateCircuit checks it.
    const terminals = Object.keys(holes);
    const origin = footprint.offsets[terminals[0]];
    const turns = Math.round((entry.component.rotation ?? 0) / 90);
    return [1, -1].some((direction) => terminals.every((terminal, index) => {
      const offset = footprint.offsets[terminal];
      if (!offset) return false;
      let [dx, dy] = [(offset[0] - origin[0]) * direction, offset[1] - origin[1]];
      for (let turn = 0; turn < ((turns % 4) + 4) % 4; ++turn) [dx, dy] = [-dy, dx];
      return where[index].column - where[0].column === dx && rows.indexOf(where[index].row) - rows.indexOf(where[0].row) === dy;
    }));
  };
  const typeName = (type) => circuit?.types?.[type]?.name ?? type;
  /** "Resistor r-d13, 220 Ω, from h19 to h24": the accessible name of a part, and what the editor announces. */
  const describePart = (entry, holes = entry.component.at) => {
    const {component} = entry;
    const type = circuit?.types?.[component.type];
    const value = component.type === "wire" ? component.properties?.color
      : Object.entries(type?.properties ?? {}).filter(([, property]) => property.unit && property.type === "number")
        .filter(([name, property]) => name !== "bounce" || Number(component.properties?.[name] ?? property.default) !== 0)
        .map(([name, property]) => `${component.properties?.[name] ?? property.default} ${property.unit}`)[0];
    const specs = Object.values(holes);
    const where = specs.length === 2 ? `from ${specs[0]} to ${specs[1]}` : `on ${specs.join(", ")}`;
    return `${typeName(component.type)} ${component.id}${value ? `, ${value}` : ""}, ${where}`;
  };
  /** The limits of a dipole as its footprint gives them: "Resistor · 7 holes (2–12)", "Wire · 4.0 of 24 holes". */
  const limits = (entry, holes = entry.component.at) => {
    const name = typeName(entry.component.type);
    const footprint = entry.footprint;
    const where = Object.values(holes).map(parse);
    if (!footprint || where.length !== 2) return name;
    if (footprint.kind === "span" && where.every(Boolean)) {
      const span = Math.abs(where[0].column - where[1].column);
      const range = footprint.minimum === footprint.maximum ? `${footprint.maximum}` : `${footprint.minimum}–${footprint.maximum}`;
      return `${name} · ${span} hole${span === 1 ? "" : "s"} (${range})`;
    }
    if (footprint.kind === "free" && footprint.maximum !== undefined) {
      const length = distanceOf(...Object.values(holes)).toFixed(1);
      // A wire to a point of the board beside the plate has no length to keep within.
      return where.every(Boolean) ? `${name} · ${length} of ${footprint.maximum} holes` : `${name} · ${length} holes`;
    }
    return name;
  };
  const pointIn = (event) => {
    const matrix = world.getScreenCTM();
    if (!matrix) return null;
    return new DOMPoint(event.clientX, event.clientY).matrixTransform(matrix.inverse());
  };
  /** The hole nearest to a point of the board, on the board or not ({row, column}). */
  const nearestHole = (point) => {
    const column = Math.round((point.x - left) / pitch) + 1;
    let row = rows[0];
    for (const name of rows) if (Math.abs(yOf(name) - point.y) < Math.abs(yOf(row) - point.y)) row = name;
    return {row, column};
  };
  const overlay = el("g", {class: "bb-selection"});

  /** The parts of a circuit by id: its components, and its wires drawn as components of the type "wire". */
  const parts_ = (described) => {
    const result = new Map();
    described.wires.forEach((wire, index) => {
      const id = wire.id ?? `wire-${index + 1}`;
      result.set(id, {id, type: "wire", at: {from: wire.from, to: wire.to}, properties: {color: wire.color ?? "red"}, view: wire.view ?? {}, pin: ""});
    });
    for (const component of described.components) result.set(component.id, component);
    return result;
  };
  /** What a part draws from: itself, and what its neighbours give it (the pin and the wire colour of each of its holes). */
  const signature = (part) => JSON.stringify([part, Object.values(part.at).map((spec) => [netLabel(spec), wireColor(spec)])]);
  const signatures = new Map();  // Id -> signature of the part as drawn
  const layers = {};
  if (circuit) {
    // The wires above the low parts (a resistor), below the chip that they end next to and the plates of the displays.
    const parts = el("g", {class: "bb-parts"}, world);
    const wires = el("g", {class: "bb-wires"}, world);
    layers.wires = wires;
    layers.parts = parts;
    for (const [id, part] of parts_(circuit)) { signatures.set(id, signature(part)); place(part, part.type === "wire" ? wires : parts); }
    world.append(chipLayer);  // Above the wires that end next to it
    world.append(overlay);    // The handles above everything
  }

  // The channels of the logic analyser and the oscilloscope: a ring in the colour of the trace around the leg of the pin.
  const channelLayer = el("g", {class: "bb-channels"}, world);
  let channelKey = "";
  let litChannel = null;  // The pin of the channel pointed at, in the instrument or here
  /** Lights the ring of a channel (a pin name), or none. The rings stay in place: one of them may be under the pointer. */
  const lightChannel = (pin) => {
    litChannel = pin;
    for (const mark of channelLayer.children) mark.classList.toggle("lit", mark.dataset.pin === litChannel);
  };
  const markChannels = () => {
    const channels = ctx.channels?.() ?? [];
    const key = channels.map((channel) => `${channel.pin}:${channel.colour}:${channel.number}`).join();
    if (key === channelKey) return;
    channelKey = key;
    channelLayer.replaceChildren();
    channels.forEach((channel, row) => {
      const leg = legs.get(channel.pin);
      if (!leg) return;
      const x = Number(leg.getAttribute("x")) + 4;
      const y = Number(leg.getAttribute("y")) + 4;
      const top = y < 168;
      const number = channel.number ?? row + 1;
      const group = el("g", {class: `bb-channel-mark${channel.pin === litChannel ? " lit" : ""}`, "data-pin": channel.pin, color: channel.colour}, channelLayer);
      // Pointing at the ring lights the lane and the chip of the channel in the instrument.
      group.addEventListener("pointerenter", () => { lightChannel(channel.pin); ctx.hoverChannel?.(channel.pin); });
      group.addEventListener("pointerleave", () => { lightChannel(null); ctx.hoverChannel?.(null); });
      el("circle", {cx: x, cy: y, r: 7.5, fill: "none", stroke: channel.colour, "stroke-width": 2.2}, group);
      el("line", {x1: x, y1: top ? y - 7.5 : y + 7.5, x2: x, y2: top ? y - 13 : y + 13, stroke: channel.colour, "stroke-width": 2}, group);
      el("text", {x, y: top ? y - 16 : y + 22, "text-anchor": "middle", class: "bb-channel-text", fill: channel.colour}, group, String(number));
      el("title", {}, group, `${ctx.channelName?.() ?? "Instrument"} channel ${number}: ${channel.pin}`);
    });
  };
  world.append(channelLayer);
  world.append(plateLayer);

  /** Removes the drawing of a part, its plate included. */
  const erase = (id) => {
    placed.get(id)?.layer?.remove();
    plateLayer.querySelector(`[data-plate="${CSS.escape(id)}"]`)?.remove();
    placed.delete(id);
    pending.delete(id);
    drawn.delete(id);
    signatures.delete(id);
  };
  /**
   * Draws the board for a new revision of the same circuit (an edit): only the parts added, removed or changed, and those
   * whose neighbours changed what they draw (a pin, a wire colour). Returns the ids drawn again, or null when the board
   * itself changed (columns, chip, MCU), which needs a new view.
   */
  const setCircuit = (next) => {
    if (!circuit || !next || JSON.stringify(next.board) !== JSON.stringify(circuit.board) || JSON.stringify(next.chip) !== JSON.stringify(circuit.chip)) return null;
    circuit = next;
    occupy();
    const parts = parts_(next);
    const changed = [];
    for (const id of [...signatures.keys()]) if (!parts.has(id)) { erase(id); changed.push(id); }
    for (const [id, part] of parts) {
      const now = signature(part);
      if (signatures.get(id) === now) continue;
      signatures.set(id, now);
      changed.push(id);
      const entry = placed.get(id);
      if (entry && entry.component.type === part.type) {
        entry.component = part;
        entry.footprint = next.types?.[part.type]?.footprint;
        drawn.delete(id);
        plateLayer.querySelector(`[data-plate="${CSS.escape(id)}"]`)?.remove();
        draw(entry, part.at);
      } else {
        const layer = entry?.layer;
        erase(id);
        signatures.set(id, now);
        const parent = part.type === "wire" ? layers.wires : layers.parts;
        place(part, parent).then(() => { if (layer?.isConnected) layer.remove(); });
      }
    }
    growSoon();  // With those of the parts drawn above: the layout is read once
    return changed;
  };

  /**
   * Draws a part that is not in the circuit, the ghost of a paste or of the dock: drawn by the module of its type, with
   * no state and no interaction. The module must be loaded (SiliconForge.components.load).
   */
  const sketch = (component, holes, parent, renderer = window.SiliconForge.components.get(component.type)) => {
    const layer = el("g", {"data-ghost": component.id ?? component.type, "data-type": component.type, class: "ce-ghost-part"}, parent);
    if (typeof renderer?.create !== "function") return layer;  // Not loaded (a module may register a promise of another)
    const at = Object.fromEntries(Object.entries(holes).map(([terminal, spec]) => [terminal, hole(spec)]));
    const nothing = () => {};
    try {
      renderer.create({
        el, layer, at, hole, pitch, glow, capture: nothing, rotation: component.rotation ?? 0,
        probe: (point, tag, options) => probe(layer, point, tag, options),
        instrumentTag: (centre, text) => instrumentTag(layer, centre, text),
        set: nothing, screen: () => Promise.resolve(null), floating: nothing, refit: nothing,
        wireColor: () => null, netLabel: () => null, plate: () => el("g", {}, layer),
      }, {id: component.type, properties: {}, view: {}, pin: "", ...component, at: holes});
    } catch (error) {
      console.warn(`${component.type}: ${error.message ?? error}`);
    }
    return layer;
  };

  const board = {
    svg, world, container, el, overlay, pitch, columns, rows, hole, parse, format, exists, accepts, limits, describePart, pointIn, nearestHole,
    shape: {layout, rails: railsOf, railSplit, columns}, hasRail,
    /** The point of a hole, an alias of `hole` (#129): where the rest of the interface asks for a position, it asks for this. */
    point: hole, nearest: (point) => nearestHole(point), sameConductor: (spec) => net(spec).holes,
    stripOf, stripHoles, net, wireColours, distance: distanceOf,
    /** The length of a wire between two holes, in holes ("a13", "B-13" -> 3). */
    length: distanceOf,
    /** Whether the spec is a connector of a board of its own, which a wire reaches up to 60 holes. */
    isPoint: (spec) => Boolean(standalone && typeof spec === "string" && spec.startsWith("@")),
    glow,
    /** What the rendering modules draw with beyond `el`, for a part drawn elsewhere (the thumbnail of the inspector). */
    drawing: {probe, instrumentTag, wireColor, netLabel},
    lightChannel,
    /** The hole a leg of the chip is in, for the pin named `pin`; null for a pin with no leg on the plate. */
    channelHole(pin) {
      const leg = legs.get(pin);
      if (!leg) return null;
      // A connector of a board of its own is a point of that board.
      if (standalone) return leg.dataset.point ? `@${leg.dataset.point}` : null;
      // A board plugged in the plate says where each of its points is; a bare chip has its legs over their holes.
      if (chipBoard) {
        const described = chip.pins.find((candidate) => candidate.labels?.[0]?.split(":")[0] === pin);
        const point = described && chipBoard.points.find((candidate) => candidate.pin === described.n && candidate.at);
        return point ? `${point.at[1] === 0 ? "e" : "f"}${first + point.at[0]}` : null;
      }
      const where = nearestHole({x: Number(leg.getAttribute("x")) + 4, y: Number(leg.getAttribute("y")) + 4});
      return exists(where) ? format(where) : null;
    },
    get circuit() { return circuit; },
    get taken() { return taken; },
    chip: {first, half, layer: chipLayer, legs, name: chip.name, package: chip.package ?? ""},
    entry: (id) => placed.get(id),
    /** A part of the circuit as it is drawn: a component, or a wire as a component of the type "wire". */
    part: (id) => (circuit ? parts_(circuit).get(id) : undefined),
    entries: () => [...placed.values()],
    draw,
    sketch,
    set onPlaced(callback) { onPlaced = callback; },
    set onRefused(callback) { onRefused = callback; },
  };

  return {
    board,
    setCircuit,
    update(state) {
      lastState = state;
      markChannels();
      boardUpdate?.(state);
      for (const pin of state.pins) {
        const leg = legs.get(pin.name);
        if (!leg) continue;
        leg.dataset.state = pin.state;
        leg.dataset.output = pin.output;
        leg.dataset.forced = ctx.forced(pin.name);
        leg.querySelector("title").textContent = leg.querySelector("title").textContent.replace(/ \(.*\)$/, "") +
          ` (${pin.output ? "output" : pin.pullUp ? "input, pull-up" : "input"}, ${["low", "high", "floating"][pin.state]})`;
      }
      for (const [id, update] of drawn) {
        const componentState = state.components?.[id];
        if (componentState) update(componentState);
      }
    },
  };
};
