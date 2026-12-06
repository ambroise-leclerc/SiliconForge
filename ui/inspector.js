// Inspector: the properties of the selection on the breadboard (#122, ADR 0013, docs/CIRCUIT-EDITOR.md).
//
// A floating card at the right edge of the board, shown while something is selected. Its form is generated from the
// description of the type served with the circuit (circuit.types[type].properties): this file knows no component type.
// Every valid change is sent at once as an edit operation (setProperty, rename, setChip), so that the electrical model
// and the drawing follow the typing; the C++ validates it and its verdict prevails. A burst of changes of one field is
// one entry of the undo history: each change after the first joins it (circuitEditor.amend) until 500 ms have passed
// without a change, or the field loses the focus.
"use strict";

window.SiliconForgeInspector = (api, editor) => {
  // Values --------------------------------------------------------------------------------------------------------
  const prefixes = {p: -12, n: -9, u: -6, "µ": -6, "μ": -6, m: -3, k: 3, M: 6, G: 9};
  /**
   * A value as a person types it: "4700", "4.7k", "4k7", "100n", "16M", "2,2k" (prefixes p, n, u or µ, m, k, M, G), the
   * unit allowed after it ("4.7 kΩ"). NaN for anything else ("abc", "4k7k", "").
   */
  const parse = (text, unit = "") => {
    let source = String(text ?? "").trim().replace(",", ".");
    if (unit && source.endsWith(unit)) source = source.slice(0, -unit.length).trimEnd();
    const match = /^([+-]?)(\d+(?:\.\d*)?|\.\d+)(?:[eE]([+-]?\d+))?\s*(?:([pnuµμmkMG])(\d*))?$/.exec(source);
    if (!match) return NaN;
    const [, sign, mantissa, exponent, prefix, fraction] = match;
    if (fraction && (mantissa.includes(".") || exponent !== undefined)) return NaN;  // "4.7k7", "1e3k7"
    const power = Number(exponent ?? 0) + (prefix ? prefixes[prefix] : 0);
    return Number(`${sign}${fraction ? `${mantissa}.${fraction}` : mantissa}e${power}`);
  };
  const symbols = {"-12": "p", "-9": "n", "-6": "µ", "-3": "m", 3: "k", 6: "M", 9: "G"};
  /** A value written back normalised: 4700 -> "4.7 k", 1e-7 -> "100 n", 1.8 -> "1.8" (no prefix from 0.1 to 999). */
  const format = (value) => {
    if (!Number.isFinite(value)) return "";
    const magnitude = Math.abs(value);
    if (value === 0 || (magnitude >= 0.1 && magnitude < 1000)) return String(Number(value.toPrecision(6)));
    let power = Math.floor(Math.log10(magnitude) / 3) * 3;
    if (magnitude / 10 ** power >= 1000) power += 3;
    if (magnitude / 10 ** power < 1) power -= 3;
    power = Math.max(-12, Math.min(9, power));
    return `${Number((value / 10 ** power).toPrecision(6))} ${symbols[power]}`;
  };
  /** "4.7 kΩ", "0.5 V". */
  const withUnit = (value, unit) => {
    const text = format(value);
    return unit ? (/[a-zµ]$/i.test(text) ? `${text}${unit}` : `${text} ${unit}`) : text;
  };
  /** The normalised series of the passive components: one step of the arrows is a neighbour in E12, E24 with Shift. */
  const series = {
    12: [1, 1.2, 1.5, 1.8, 2.2, 2.7, 3.3, 3.9, 4.7, 5.6, 6.8, 8.2],
    24: [1, 1.1, 1.2, 1.3, 1.5, 1.6, 1.8, 2, 2.2, 2.4, 2.7, 3, 3.3, 3.6, 3.9, 4.3, 4.7, 5.1, 5.6, 6.2, 6.8, 7.5, 8.2, 9.1],
  };
  const seriesUnits = new Set(["Ω", "F", "H"]);
  /** The values of the series in the decades around `value`, ascending. */
  const around = (value, of = 12) => {
    const decade = Math.floor(Math.log10(value));
    const values = [];
    for (let d = decade - 1; d <= decade + 1; ++d) for (const mantissa of series[of]) values.push(Number((mantissa * 10 ** d).toPrecision(3)));
    return values;
  };
  /** The value of the series next to `value`, upwards (direction 1) or downwards (-1); null at zero or below. */
  const neighbour = (value, direction, of = 12) => {
    if (!(value > 0)) return null;
    const values = around(value, of);
    return (direction > 0 ? values.find((v) => v > value * (1 + 1e-9)) : values.findLast((v) => v < value * (1 - 1e-9))) ?? null;
  };
  /** The value of the E12 series nearest to `value`. */
  const nearestInSeries = (value) => {
    if (!(value > 0)) return value;
    return around(value).reduce((best, v) => (Math.abs(Math.log(v / value)) < Math.abs(Math.log(best / value)) ? v : best));
  };
  /** "forwardVoltage" -> "Forward voltage". */
  const labelOf = (name) => name.replace(/([a-z0-9])([A-Z])/g, "$1 $2").toLowerCase().replace(/^./, (c) => c.toUpperCase());
  const sentence = (text) => (text.endsWith(".") ? text : `${text}.`);
  /** Says why the C++ refused an edit, without the JSON Pointer. */
  const reason = (error) => sentence(String(error?.message ?? error).replace(/^[^:]*: /, ""));
  const identifier = /^[a-z][a-zA-Z0-9-]*$/;

  // The card --------------------------------------------------------------------------------------------------------
  const icons = {
    reset: '<path d="M3 8a5 5 0 1 0 1.5-3.5"/><path d="M3 2.5V5h2.5"/>',
    chip: '<rect x="4.5" y="4.5" width="7" height="7" rx="1"/><path d="M6.5 2v2.5M9.5 2v2.5M6.5 11.5V14M9.5 11.5V14M2 6.5h2.5M2 9.5h2.5M11.5 6.5H14M11.5 9.5H14"/>',
    parts: '<rect x="2.5" y="2.5" width="5" height="5" rx="1"/><rect x="8.5" y="8.5" width="5" height="5" rx="1"/><path d="M8.5 5h2.5a2 2 0 0 1 2 2v1.5M7.5 11H5a2 2 0 0 1-2-2V7.5"/>',
  };
  const icon = (name) => `<svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true" class="ins-icon">${icons[name]}</svg>`;
  const make = (tag, attributes = {}, parent = null, text = null) => {
    const element = document.createElement(tag);
    for (const [key, value] of Object.entries(attributes)) if (value !== undefined && value !== null && value !== false) element.setAttribute(key, value === true ? "" : value);
    if (text !== null) element.textContent = text;
    if (parent) parent.append(element);
    return element;
  };

  const card = make("form", {class: "ce-inspector ce-floating", "aria-label": "Inspector", novalidate: true});
  card.hidden = true;
  card.addEventListener("submit", (event) => event.preventDefault());
  const live = make("div", {class: "visually-hidden", role: "status"});  // Polite, as the status role is
  const announce = (text) => { live.textContent = ""; requestAnimationFrame(() => { live.textContent = text; }); };

  let context = null;  // {board, selection, layerOf}, from the circuit editor
  let shown = null;    // What the card shows: {key, kind, ids, parts, type, description, fields}
  let fields = new Map();  // Property name -> {set(values), focus(), element}
  let thumb = null;    // {svg, update(state), redraw(properties)}
  let refocus = null;  // After a rename: put the focus back in the id field
  let reselect = null;  // A part renamed, {from, to}: selected again once the board has its new id

  // History: a burst of changes of one field is one edit -----------------------------------------------------------
  let burst = null;    // {key, revision, timer}: the edit later changes of this key join
  const queued = new Map();  // Key -> the last change of that field not sent yet: a fast burst sends only its last one
  let sending = false;
  let inFlight = null;  // The key of the change being sent
  let closing = null;  // A key whose burst closes once its change in flight is applied
  const closeBurst = () => { clearTimeout(burst?.timer); burst = null; };
  /** The field of `key` lost the focus, or a gesture ended: its next change is a new entry of the history. */
  const endBurst = (key) => {
    if (queued.has(key) || inFlight === key) closing = key;
    if (burst?.key === key) closeBurst();
  };
  const send = (key, operation, {before = () => {}, accepted = () => {}, refused = () => {}} = {}) => {
    queued.delete(key);  // In the order of the last changes
    queued.set(key, {key, operation, before, accepted, refused});
    if (!sending) pump();
  };
  const pump = async () => {
    sending = true;
    while (queued.size) {
      const change = queued.values().next().value;
      queued.delete(change.key);
      inFlight = change.key;
      try {
        change.before();
        const joins = burst?.key === change.key;
        const result = joins ? await api.circuitEditor.amend(change.operation, burst.revision) : await api.circuitEditor.edit(change.operation);
        clearTimeout(burst?.timer);
        burst = {key: change.key, revision: result.revision, timer: setTimeout(closeBurst, 500)};
        if (closing === change.key && !queued.has(change.key)) { closeBurst(); closing = null; }
        change.accepted(result);
      } catch (error) {
        change.refused(reason(error));
      }
    }
    inFlight = null;
    sending = false;
  };

  // What the selection is ----------------------------------------------------------------------------------------------
  const isChip = (id) => !context.board.part(id) && context.layerOf(id) === context.board.chip.layer;
  const describe = () => {
    const board = context?.board;
    if (!board?.circuit || !context.selection.length) return null;
    const ids = context.selection.filter((id) => board.part(id) || isChip(id));
    if (!ids.length) return null;
    if (ids.length === 1 && isChip(ids[0])) return {key: `chip:${ids[0]}`, kind: "chip", ids, parts: []};
    const parts = ids.map((id) => board.part(id));
    const types = [...new Set(parts.map((part) => part?.type ?? null))];
    if (types.length === 1 && types[0] !== null) {
      const type = types[0];
      return {key: `parts:${type}:${ids.join()}`, kind: "parts", ids, parts, type, description: board.circuit.types?.[type] ?? {}};
    }
    return {key: `mixed:${ids.join()}`, kind: "mixed", ids, parts};
  };
  const typeName = (type) => context.board.circuit.types?.[type]?.name ?? type;
  const isWire = (id) => context.board.circuit.wires.some((wire) => wire.id === id);

  // The header: thumbnail, type, id ----------------------------------------------------------------------------------
  /**
   * The part drawn by the rendering module of its type, with `properties` over its own. The catalogue of #123 adds
   * SiliconForge.components.preview for the same purpose; until both are merged this draws with the module directly.
   */
  const thumbnail = (host, shownPart) => {
    let part = shownPart;
    const board = context.board;
    const NS = "http://www.w3.org/2000/svg";
    const svg = document.createElementNS(NS, "svg");
    svg.setAttribute("aria-hidden", "true");
    svg.setAttribute("focusable", "false");
    host.replaceChildren(svg);
    let instance = null;
    let lastState = null;
    let drawn = null;
    const redraw = (properties = {}) => {
      const renderer = window.SiliconForge.components.get(part.type);
      if (!renderer) {
        window.SiliconForge.components.load(part.type).then((loaded) => { if (loaded && svg.isConnected) redraw(properties); });
        return;
      }
      svg.replaceChildren();
      const layer = board.el("g", {class: "ins-thumb-part"}, svg);
      const plates = board.el("g", {}, svg);
      const component = {...part, properties: {...part.properties, ...properties}, view: part.view ?? {}};
      const at = Object.fromEntries(Object.entries(part.at).map(([terminal, spec]) => [terminal, board.hole(spec)]));
      const drawing = board.drawing;
      try {
        instance = renderer.create({
          el: board.el, layer, at, hole: board.hole, pitch: board.pitch, glow: board.glow, capture: () => {},
          probe: (point, tag, options) => drawing.probe(layer, point, tag, options),
          instrumentTag: (centre, text) => drawing.instrumentTag(layer, centre, text),
          set: () => Promise.resolve(),
          screen: () => api.screen(part.id),
          floating: (plate, key, moved) => {
            const offset = component.view?.offset;
            const [dx, dy] = Array.isArray(offset) && offset.length === 2 && offset.every(Number.isFinite) ? offset : [0, 0];
            plate.setAttribute("transform", `translate(${dx} ${dy})`);
            moved?.(dx, dy);
          },
          refit: () => {},
          wireColor: drawing.wireColor,
          netLabel: drawing.netLabel,
          plate: () => board.el("g", {}, plates),
        }, {...component, at: part.at}) || {};
      } catch (error) {
        console.warn(`inspector: the thumbnail of ${part.id}: ${error.message ?? error}`);
        instance = null;
      }
      if (lastState) instance?.update?.(lastState);
      drawn = JSON.stringify(component.properties);
      fit();
    };
    const fit = () => {
      try {
        const box = svg.getBBox();
        if (!box.width && !box.height) return;
        const margin = Math.max(box.width, box.height) * 0.08 + 2;
        svg.setAttribute("viewBox", `${box.x - margin} ${box.y - margin} ${box.width + 2 * margin} ${box.height + 2 * margin}`);
      } catch { /* Not rendered */ }
    };
    redraw();
    // The card is built before it is shown, where a drawing has no box: framed again once it is (#135).
    queueMicrotask(fit);
    return {
      svg,
      redraw: (properties) => { if (JSON.stringify({...part.properties, ...properties}) !== drawn) redraw(properties); },
      /** The part as the circuit has it now. */
      setPart(next) {
        const moved = JSON.stringify([next.at, next.view]) !== JSON.stringify([part.at, part.view]);
        part = next;
        if (moved || JSON.stringify(part.properties) !== drawn) redraw();
      },
      update(state) {
        lastState = state;
        instance?.update?.(state);
      },
    };
  };

  // The sound of a buzzer (#131): nothing is played until its button is pressed, and it is off again at every load of the
  // page. A square wave at the frequency the model hears, quietly.
  let sound = null;  // {id, context, oscillator, gain}
  const silence = () => {
    if (!sound) return;
    sound.oscillator.stop();
    sound.context.close().catch(() => {});
    sound = null;
    soundRevision = null;
  };
  let soundRevision = null;  // The circuit the sound was asked for: another one starts silent
  const playing = (state) => {
    if (!sound) return;
    soundRevision ??= state?.circuitEpoch ?? null;
    if ((state?.circuitEpoch ?? null) !== soundRevision) { silence(); return; }
    const heard = state?.components?.[sound.id];
    if (!heard) { silence(); return; }
    const frequency = heard.sounding && state.running ? heard.frequency : 0;
    if (frequency > 0) sound.oscillator.frequency.value = frequency;
    sound.gain.gain.value = frequency > 0 ? 0.05 : 0;
  };
  const soundButton = (section, id) => {
    const button = make("button", {type: "button", class: "ins-button ins-sound", "aria-pressed": String(sound?.id === id)}, section, "Sound");
    button.addEventListener("click", () => {
      const was = sound?.id === id;
      silence();
      if (!was && !window.AudioContext) { button.disabled = true; button.title = "This window has no sound"; return; }
      if (!was) {
        const context = new AudioContext(), oscillator = context.createOscillator(), gain = context.createGain();
        oscillator.type = "square";
        gain.gain.value = 0;
        oscillator.connect(gain).connect(context.destination);
        oscillator.start();
        sound = {id, context, oscillator, gain};
      }
      button.setAttribute("aria-pressed", String(!was));
    });
  };

  // The environment of a part (#132): every interactive state its type describes, with no code of a type here. What the
  // part is given by hand on the breadboard (light, temperature, a lever) can be set from here and from the keyboard.
  let environment = [];  // {name, input, output, unit}
  const environmentSection = (model) => {
    environment = [];
    const states = Object.entries(model.description.state ?? {}).filter(([, descriptor]) => descriptor.interactive);
    if (model.ids.length !== 1 || !states.length) return;
    const id = model.ids[0];
    const section = make("section", {class: "ins-section ins-environment", role: "group", "aria-label": "Environment"}, card);
    make("h4", {class: "ins-environment-title"}, section, "Environment");
    for (const [name, descriptor] of states) {
      const row = make("label", {class: "ins-field ins-environment-field"}, section);
      make("span", {class: "ins-label"}, row, name);
      const boolean = descriptor.type === "boolean";
      // A choice (a key of a keypad): the characters of the property the state names, 0 for none.
      const words = descriptor.choices ? [...String(model.parts[0]?.properties?.[descriptor.choices] ?? model.description.properties?.[descriptor.choices]?.default ?? "")].filter((c) => c !== "/") : null;
      // A slider only where it reaches every value one wants: a fraction of 0 to 1, a state named temperature. Anything else (a waveform,
      // a voltage, a period, a resistance) is typed.
      const {minimum, maximum} = descriptor;
      const span = minimum !== undefined && maximum !== undefined ? maximum - minimum : Infinity;
      const ranged = span <= 1 || name === "temperature";
      const step = span <= 1 ? 0.005 : 0.0625;
      const input = words ? make("select", {"data-state": name}, row) : make("input", boolean ? {type: "checkbox", "data-state": name}
        : {type: ranged ? "range" : "number", "data-state": name, min: minimum, max: maximum, step: ranged ? step : descriptor.integer ? 1 : "any"}, row);
      if (words) ["none", ...words].forEach((word, at) => make("option", {value: at}, input, word));
      const output = make("output", {class: "ins-environment-value"}, row);
      const unit = descriptor.unit ?? "";
      const show = (value) => {
        output.textContent = words ? words[value - 1] ?? "none" : boolean ? (value ? "on" : "off") : `${Number(Number(value).toPrecision(3))} ${unit}`.trim();
        input.setAttribute("aria-valuetext", output.textContent);
      };
      let actual = descriptor.default ?? 0;  // What the part last said it is
      const give = (value) => { actual = value; if (boolean) input.checked = Boolean(value); else input.value = value; show(value); };
      give(descriptor.default ?? 0);
      input.addEventListener(words || boolean || !ranged ? "change" : "input", () => {
        const value = boolean ? Number(input.checked) : Number(input.value);
        show(value);
        input.removeAttribute("aria-invalid");
        input.title = "";
        api.setComponent(id, name, value).then(() => { actual = value; }, (error) => {  // Refused: the control goes back to what the part is, and says why
          give(actual);
          input.setAttribute("aria-invalid", "true");
          input.title = output.textContent = String(error.message ?? error);
        });
      });
      environment.push({name, input, give, hear: (value) => { actual = value; }, typed: !boolean && !ranged});
    }
  };
  // What a part says of itself that is read, not set (#131): the states with a unit or with words (the region of a
  // transistor, its current and its power).
  let readings = [];  // {name, output, descriptor}
  const readingsSection = (model) => {
    readings = [];
    const states = Object.entries(model.description.state ?? {}).filter(([, descriptor]) => descriptor.unit && !descriptor.interactive || descriptor.values);
    if (model.ids.length !== 1 || !states.length) return;
    const section = make("section", {class: "ins-section ins-readings", role: "group", "aria-label": "Readings"}, card);
    for (const [name, descriptor] of states) {
      const row = fact(section, name, "—");
      readings.push({name, descriptor, output: row.querySelector(".ins-fact-value")});
    }
  };
  const followReadings = (componentState) => {
    for (const {name, descriptor, output} of readings) {
      if (!(name in componentState)) continue;
      const value = Number(componentState[name]);
      output.dataset.reading = name;
      output.textContent = descriptor.values ? descriptor.values[Math.round(value)] ?? String(value)
        : `${Number((value * 1000).toPrecision(3))} m${descriptor.unit}`;
    }
  };

  // The protocol errors a part has counted (#133): a bus that rises too slowly, a pulse out of range.
  let errors = null;  // The <output> of the count, when the type has one
  const errorsLine = (model) => {
    errors = null;
    if (model.ids.length !== 1 || !model.description.state?.errors) return;
    const row = make("div", {class: "ins-field ins-errors"}, card);
    make("span", {class: "ins-label"}, row, "Protocol errors");
    errors = make("output", {class: "ins-errors-count"}, row, "0");
  };
  const followEnvironment = (componentState) => {
    if (errors && "errors" in componentState) errors.textContent = String(componentState.errors);
    for (const {name, input, give, hear, typed} of environment) {
      if (name in componentState) hear(componentState[name]);
      // A number being typed is left alone; a slider or a box shows what the part is, changed from anywhere. A refusal stays
      // written until the next change.
      if (name in componentState && !(typed && document.activeElement === input) && !input.hasAttribute("aria-invalid")) give(componentState[name]);
    }
  };

  const header = (model) => {
    const section = make("section", {class: "ins-section ins-header", role: "group", "aria-labelledby": "ins-type"}, card);
    const picture = make("div", {class: "ins-thumb"}, section);
    const names = make("div", {class: "ins-names"}, section);
    const title = make("h3", {class: "ins-type", id: "ins-type"}, names);
    thumb = null;
    if (model.kind === "chip") {
      const chip = context.board.chip;
      picture.innerHTML = icon("chip");
      picture.classList.add("ins-glyph");
      title.textContent = chip.name;
      make("span", {class: "ins-id-text"}, section, "chip");
      const carrier = context.board.circuit.chipBoard;
      make("p", {class: "ins-description"}, section, carrier?.mount === "standalone" ? `Microcontroller${chip.package ? ` in a ${chip.package} package` : ""}, on the ${carrier.name}, beside the breadboard.`
        : `Microcontroller${chip.package ? ` in a ${chip.package} package` : ""}, on the board from column ${context.board.circuit.chip.column}.`);
      card.setAttribute("aria-label", `Inspector: chip ${chip.name}`);
      return;
    }
    if (model.kind === "mixed") {
      picture.innerHTML = icon("parts");
      picture.classList.add("ins-glyph");
      title.textContent = `${model.ids.length} parts`;
      const counts = new Map();
      for (const part of model.parts) {
        const name = part ? typeName(part.type) : context.board.chip.name;
        counts.set(name, (counts.get(name) ?? 0) + 1);
      }
      make("p", {class: "ins-description ins-counts"}, section, [...counts].map(([name, count]) => `${count} ${name}`).join(" · "));
      card.setAttribute("aria-label", `Inspector: ${model.ids.length} parts`);
      return;
    }
    title.textContent = model.description.name ?? model.type;
    if (model.ids.length === 1) {
      thumb = thumbnail(picture, model.parts[0]);
      const id = model.ids[0];
      const label = make("label", {for: "ins-id", class: "visually-hidden"}, section, "Id");
      const input = make("input", {id: "ins-id", class: "ins-id", type: "text", value: id, spellcheck: "false", autocomplete: "off",
                                   "aria-describedby": "ins-id-error", title: "Click to rename"}, section);
      const error = make("p", {class: "ins-error ins-id-error", id: "ins-id-error", hidden: true}, section);
      const check = () => {
        const to = input.value.trim();
        const taken = to !== id && (context.board.circuit.components.some((part) => part.id === to) || context.board.circuit.wires.some((wire) => wire.id === to));
        const problem = !to ? "Type an id."
          : !identifier.test(to) || to.length > 64 ? "Start with a lowercase letter, then letters, digits or dashes."
          : taken ? `${to} is taken. Choose another id.` : "";
        error.textContent = problem;
        error.hidden = !problem;
        input.toggleAttribute("aria-invalid", Boolean(problem));
        section.classList.toggle("ins-invalid", Boolean(problem));
        return problem ? null : to;
      };
      input.addEventListener("input", check);
      let renaming = false;  // Enter, then the blur that follows, send one rename
      const commit = () => {
        const to = check();
        if (renaming || !to || to === id) return;
        renaming = true;
        refocus = document.activeElement === input;
        // Through the queue of the fields: a change of a property still to be sent goes first, under the old id. The
        // selection follows the part when the rename is sent, and once more when the board has it, in case a drawing of
        // the circuit before the rename came in between.
        send(`rename/${id}`, {op: "rename", id, to}, {before: () => editor.follow(id, to), accepted: () => {
          announce(`${id} renamed to ${to}.`);
          // The board may already show the new id: select it now rather than at a later drawing.
          if (!context?.board?.part(to)) { reselect = {from: id, to}; return; }
          if (!context.selection.includes(to) && !context.selection.some((other) => other !== id)) editor.select([to]);
        }, refused: (failure) => {
          renaming = false;
          reselect = null;
          editor.follow(to, id);
          refocus = null;
          error.textContent = failure;
          error.hidden = false;
          section.classList.add("ins-invalid");
        }});
      };
      input.addEventListener("change", commit);
      input.addEventListener("keydown", (event) => {
        if (event.key === "Enter") { event.preventDefault(); commit(); }
        if (event.key === "Escape" && input.value !== id) { event.preventDefault(); event.stopPropagation(); input.value = id; check(); }
      });
      card.setAttribute("aria-label", `Inspector: ${title.textContent} ${id}`);
    } else {
      picture.innerHTML = icon("parts");
      picture.classList.add("ins-glyph");
      make("span", {class: "ins-id-text", title: model.ids.join(", ")}, section, `${model.ids.length} selected`);
      card.setAttribute("aria-label", `Inspector: ${model.ids.length} ${title.textContent}`);
    }
    if (model.description.description) make("p", {class: "ins-description"}, section, model.description.description);
  };

  // Fields --------------------------------------------------------------------------------------------------------
  let fieldCount = 0;
  /**
   * One row of the form: a label, a control, an error below it, the description of the property for assistive
   * technologies. `commit(value)` sends a value that is valid for the description; `values` are those of the parts.
   */
  const field = (section, name, descriptor, values, commit, key) => {
    const n = ++fieldCount;
    const id = `ins-field-${n}`;
    const row = make("div", {class: "ins-field", "data-name": name}, section);
    const labelText = labelOf(name);
    const describedBy = [`ins-error-${n}`];
    let label;
    const kind = descriptor.type === "number" ? (descriptor.unit ? "unit" : "number")
      : descriptor.type === "boolean" ? "switch"
      : Array.isArray(descriptor.enum) ? (descriptor.enum.length <= 5 ? "segments" : "list") : "text";
    if (kind === "segments") label = make("span", {class: "ins-label", id: `ins-label-${n}`}, row, labelText);
    else label = make("label", {for: id, class: "ins-label"}, row, labelText);
    if (descriptor.description) {
      label.title = descriptor.description;
      make("span", {id: `ins-description-${n}`, class: "visually-hidden"}, row, descriptor.description);
      describedBy.unshift(`ins-description-${n}`);
    }
    const control = make("div", {class: "ins-control"}, row);
    const error = make("p", {class: "ins-error", id: `ins-error-${n}`, hidden: true}, row);
    const resetButton = make("button", {type: "button", class: "ins-reset", title: `Reset to ${descriptor.type === "number" ? withUnit(descriptor.default, descriptor.unit) : String(descriptor.default)}`,
                                        "aria-label": `Reset ${labelText.toLowerCase()} to its default`}, control);
    resetButton.innerHTML = icon("reset");
    resetButton.hidden = true;
    const setError = (text) => {
      error.textContent = text ?? "";
      error.hidden = !text;
      row.classList.toggle("ins-invalid", Boolean(text));
      for (const input of row.querySelectorAll("input, select")) input.toggleAttribute("aria-invalid", Boolean(text));
    };
    const outcome = {accepted: () => setError(null), refused: (text) => setError(text)};
    const mixedOf = (list) => list.some((value) => value !== list[0]);
    let current = values;
    const showReset = () => { resetButton.hidden = current.every((value) => value === descriptor.default); };
    const result = {element: row, kind, focus: () => row.querySelector("input:not([type=radio]), input[type=radio]:checked, input[type=radio], select")?.focus()};

    if (kind === "unit" || kind === "number") {
      const unit = descriptor.unit ?? "";
      const input = make("input", unit ? {id, type: "text", class: "ins-value", inputmode: "decimal", autocomplete: "off", spellcheck: "false"}
        : {id, type: "number", class: "ins-value", min: descriptor.minimum, max: descriptor.maximum}, control);
      input.setAttribute("aria-describedby", describedBy.join(" "));
      control.prepend(input);
      if (unit) make("span", {class: "ins-unit", "aria-hidden": "true"}, control, unit);
      if (unit) input.setAttribute("aria-label", `${labelText}, in ${unit}`);
      control.append(resetButton);
      const integer = [descriptor.default, descriptor.minimum, descriptor.maximum].every((value) => value === undefined || Number.isInteger(value));
      const range = Number.isFinite(descriptor.minimum) && Number.isFinite(descriptor.maximum) ? descriptor.maximum - descriptor.minimum : null;
      const linearStep = !unit && integer ? 1 : range ? range / 100 : 1;
      const inSeries = seriesUnits.has(unit);
      const neighbours = inSeries ? make("div", {class: "ins-neighbours", role: "group", "aria-label": `Nearby ${labelText.toLowerCase()} values`}, row) : null;
      if (neighbours) row.insertBefore(neighbours, error);
      if (!unit) input.step = String(linearStep);
      let value = current[0];
      const show = (number, mixed = false) => {
        input.value = mixed ? "" : unit ? format(number) : String(Number(number.toPrecision(12)));
        input.placeholder = mixed ? "Mixed" : "";
      };
      const within = (number) => (descriptor.minimum === undefined || number >= descriptor.minimum) && (descriptor.maximum === undefined || number <= descriptor.maximum);
      const clamp = (number) => Math.min(descriptor.maximum ?? Infinity, Math.max(descriptor.minimum ?? -Infinity, number));
      const limits = () => descriptor.minimum !== undefined && descriptor.maximum !== undefined
        ? `Between ${withUnit(descriptor.minimum, unit)} and ${withUnit(descriptor.maximum, unit)}.`
        : descriptor.minimum !== undefined ? `At least ${withUnit(descriptor.minimum, unit)}.` : `At most ${withUnit(descriptor.maximum, unit)}.`;
      const fillNeighbours = (number) => {
        if (!neighbours) return;
        neighbours.replaceChildren();
        if (!Number.isFinite(number)) return;
        const centre = nearestInSeries(number);
        const near = [neighbour(centre, -1), centre, neighbour(centre, 1)].filter((v) => Number.isFinite(v) && within(v));
        make("span", {"aria-hidden": "true"}, neighbours, "‹");
        for (const v of near) {
          const button = make("button", {type: "button", class: "ins-neighbour", "aria-label": `Set ${withUnit(v, unit)}`}, neighbours, format(v));
          if (Math.abs(v - number) <= Math.abs(number) * 1e-9) button.setAttribute("aria-current", "true");
          button.addEventListener("click", () => { change(v); endBurst(key); });
        }
        make("span", {"aria-hidden": "true"}, neighbours, "›");
      };
      /** A new valid value: shown, drawn in the thumbnail, sent. */
      const change = (number, {write = true} = {}) => {
        if (!within(number)) { setError(limits()); return false; }
        setError(null);
        value = number;
        current = current.map(() => number);
        if (write) show(number);
        showReset();
        fillNeighbours(number);
        thumb?.redraw({[name]: number});
        commit(number, outcome);
        return true;
      };
      const step = (direction, large) => {
        const from = Number.isFinite(value) ? value : descriptor.default;
        if (inSeries) return clamp(neighbour(from, direction, large ? 24 : 12) ?? from);
        const size = linearStep * (large ? 10 : 1);
        return clamp(Number((Math.round(from / size) * size + direction * size).toPrecision(12)));
      };
      input.addEventListener("input", () => {
        if (!input.value.trim() && mixedOf(current)) { setError(null); return; }
        const number = parse(input.value, unit);
        if (Number.isNaN(number)) { setError(unit ? `Type a value such as ${format(descriptor.default)}${unit}.` : "Type a number."); return; }
        change(number, {write: false});
      });
      input.addEventListener("keydown", (event) => {
        if (event.key !== "ArrowUp" && event.key !== "ArrowDown") {
          if (event.key === "Enter") { event.preventDefault(); if (!row.classList.contains("ins-invalid") && !mixedOf(current)) show(value); endBurst(key); }
          return;
        }
        event.preventDefault();
        change(step(event.key === "ArrowUp" ? 1 : -1, event.shiftKey));
      });
      input.addEventListener("blur", () => {
        endBurst(key);
        if (!row.classList.contains("ins-invalid") && !mixedOf(current)) show(value);
      });
      // Scrub: dragging the label sideways changes the value, by one step every 6 pixels, ten with Shift.
      label.classList.add("ins-scrub");
      label.addEventListener("pointerdown", (event) => {
        if (event.button !== 0) return;
        const origin = {x: event.clientX, value: Number.isFinite(value) ? value : descriptor.default, steps: 0};
        let moved = false;
        try { label.setPointerCapture(event.pointerId); } catch { /* A synthetic pointer */ }
        const move = (e) => {
          const steps = Math.trunc((e.clientX - origin.x) / 6);
          if (steps === origin.steps) return;
          moved = true;
          origin.steps = steps;
          let next = origin.value;
          if (inSeries) for (let k = 0; k < Math.abs(steps) * (e.shiftKey ? 10 : 1); ++k) next = neighbour(next, Math.sign(steps)) ?? next;
          else next = origin.value + steps * linearStep * (e.shiftKey ? 10 : 1);
          change(clamp(Number(next.toPrecision(12))));
        };
        const stop = () => {
          label.removeEventListener("pointermove", move);
          label.removeEventListener("pointerup", stop);
          label.removeEventListener("pointercancel", stop);
          if (moved) { show(value); setTimeout(() => { if (document.activeElement !== input) endBurst(key); }, 500); }
        };
        label.addEventListener("pointermove", move);
        label.addEventListener("pointerup", stop);
        label.addEventListener("pointercancel", stop);
        label.addEventListener("click", (e) => { if (moved) e.preventDefault(); }, {once: true});
      });
      resetButton.addEventListener("click", () => { change(descriptor.default); endBurst(key); });
      result.set = (list) => {
        // While a value is typed, or not yet applied, the circuit may still hold an older one: the field keeps its own.
        if (document.activeElement === input || queued.has(key) || inFlight === key) return;
        current = list;
        value = list[0];
        show(value, mixedOf(list));
        setError(null);
        showReset();
        fillNeighbours(mixedOf(list) ? NaN : value);
      };
      show(value, mixedOf(current));
      showReset();
      fillNeighbours(mixedOf(current) ? NaN : value);
      return result;
    }

    if (kind === "switch") {
      const input = make("input", {id, type: "checkbox", role: "switch", class: "ins-switch", "aria-describedby": describedBy.join(" ")}, control);
      control.prepend(input);
      input.addEventListener("change", () => {
        current = current.map(() => input.checked);
        input.indeterminate = false;
        showReset();
        thumb?.redraw({[name]: input.checked});
        commit(input.checked, outcome);
      });
      resetButton.addEventListener("click", () => { input.checked = descriptor.default; input.dispatchEvent(new Event("change")); });
      result.set = (list) => {
        current = list;
        input.checked = Boolean(list[0]);
        input.indeterminate = mixedOf(list);
        showReset();
      };
    } else if (kind === "segments") {
      const group = make("div", {class: `ins-segments${name === "color" ? " ins-swatches" : ""}`, role: "radiogroup", "aria-labelledby": `ins-label-${n}`,
                                 "aria-describedby": describedBy.join(" ")}, control);
      control.prepend(group);
      const mixedNote = make("span", {class: "ins-mixed", hidden: true}, control, "Mixed");
      control.insertBefore(mixedNote, resetButton);
      const radios = descriptor.enum.map((option, index) => {
        const choice = make("label", {class: "ins-segment", title: String(option)}, group);
        const radio = make("input", {type: "radio", name: id, value: String(option), id: index ? undefined : id}, choice);
        if (name === "color" && CSS.supports("color", String(option))) {
          make("span", {class: "ins-dot", style: `background: ${option}`, "aria-hidden": "true"}, choice);
          make("span", {class: "visually-hidden"}, choice, labelOf(String(option)));
        } else {
          make("span", {class: "ins-segment-text"}, choice, labelOf(String(option)));
        }
        radio.addEventListener("change", () => {
          if (!radio.checked) return;
          current = current.map(() => option);
          mixedNote.hidden = true;
          showReset();
          thumb?.redraw({[name]: option});
          commit(option, outcome);
        });
        return radio;
      });
      resetButton.addEventListener("click", () => {
        const radio = radios[descriptor.enum.indexOf(descriptor.default)];
        if (radio) { radio.checked = true; radio.dispatchEvent(new Event("change")); }
      });
      result.set = (list) => {
        current = list;
        const mixed = mixedOf(list);
        for (const [index, radio] of radios.entries()) radio.checked = !mixed && descriptor.enum[index] === list[0];
        mixedNote.hidden = !mixed;
        showReset();
      };
    } else if (kind === "list") {
      const select = make("select", {id, "aria-describedby": describedBy.join(" ")}, control);
      control.prepend(select);
      const mixedOption = make("option", {value: "", disabled: true}, select, "Mixed");
      for (const option of descriptor.enum) make("option", {value: String(option)}, select, String(option));
      select.addEventListener("change", () => {
        const option = descriptor.enum.find((value) => String(value) === select.value);
        current = current.map(() => option);
        mixedOption.hidden = true;
        showReset();
        thumb?.redraw({[name]: option});
        commit(option, outcome);
      });
      resetButton.addEventListener("click", () => { select.value = String(descriptor.default); select.dispatchEvent(new Event("change")); });
      result.set = (list) => {
        current = list;
        const mixed = mixedOf(list);
        mixedOption.hidden = !mixed;
        select.value = mixed ? "" : String(list[0]);
        showReset();
      };
    } else {
      const input = make("input", {id, type: "text", autocomplete: "off", spellcheck: "false", "aria-describedby": describedBy.join(" ")}, control);
      control.prepend(input);
      const send = () => {
        if (!input.value.trim()) {
          if (mixedOf(current)) { setError(null); return; }
          setError("Type a value.");
          return;
        }
        setError(null);
        current = current.map(() => input.value);
        showReset();
        thumb?.redraw({[name]: input.value});
        commit(input.value, outcome);
      };
      input.addEventListener("change", send);
      input.addEventListener("keydown", (event) => { if (event.key === "Enter") { event.preventDefault(); send(); } });
      resetButton.addEventListener("click", () => { input.value = String(descriptor.default); send(); });
      result.set = (list) => {
        current = list;
        if (document.activeElement !== input) {
          input.value = mixedOf(list) ? "" : String(list[0] ?? "");
          input.placeholder = mixedOf(list) ? "Mixed" : "";
          setError(null);
        }
        showReset();
      };
    }
    result.set(values);
    return result;
  };

  /** A row that is only read: the microcontroller of the chip, the length of a wire. */
  const fact = (section, label, value) => {
    const row = make("div", {class: "ins-field ins-fact"}, section);
    make("span", {class: "ins-label"}, row, label);
    make("output", {class: "ins-fact-value"}, row, value);
    return row;
  };

  // The currents of the chip (#137): each pin that carries any, then the sums by port, as the electrical model has them now.
  const milliamps = (amperes) => `${(amperes * 1000).toFixed(Math.abs(amperes) < 0.01 ? 2 : 1)} mA`;
  let currentsState = null;  // The last state received.
  const fillCurrents = (section) => {
    const rows = (currentsState?.pins ?? [])
      .filter((pin) => Math.abs(pin.amps ?? 0) >= 1e-5)  // Under 10 µA is nothing to read.
      .map((pin) => [pin.label || pin.name, `${pin.amps > 0 ? "gives" : "takes"} ${milliamps(Math.abs(pin.amps))}`]);
    for (const port of currentsState?.ports ?? []) {
      if (port.sourced < 1e-5 && port.sunk < 1e-5) continue;
      rows.push([`Port ${port.port}`, `gives ${milliamps(port.sourced)}, takes ${milliamps(port.sunk)}`]);
    }
    if (!rows.length) rows.push(["Currents", "no pin carries any"]);
    const drawn = JSON.stringify(rows);
    if (section.dataset.drawn === drawn) return;
    section.dataset.drawn = drawn;
    section.replaceChildren();
    for (const [label, value] of rows) fact(section, label, value);
  };

  // Terminals: the hole of each one and the name of its net; hovering a row lights the net on the board ---------------
  const lightNet = (spec) => {
    const board = context.board;
    board.overlay.querySelector(".ins-net")?.remove();
    if (!spec) return;
    const layer = board.el("g", {class: "ins-net"}, board.overlay);
    for (const hole of board.net(spec).holes) {
      const where = board.parse(hole);
      if (!where || !board.exists(where)) continue;
      const {x, y} = board.hole(hole);
      board.el("rect", {x: x - 4.5, y: y - 4.5, width: 9, height: 9, rx: 2, class: "ins-net-hole"}, layer);
    }
  };
  const terminals = (part) => {
    const section = make("section", {class: "ins-section ins-terminals", role: "group", "aria-label": "Terminals"}, card);
    for (const [terminal, spec] of Object.entries(part.at)) {
      const net = context.board.net(spec).label;
      const row = make("div", {class: "ins-terminal", tabindex: "0", "data-terminal": terminal, "data-hole": spec,
                               "aria-label": `${terminal}: hole ${spec}${net ? `, net ${net}` : ", no named net"}`}, section);
      make("span", {class: "ins-terminal-name"}, row, terminal);
      make("span", {class: "ins-terminal-hole"}, row, spec);
      make("span", {class: "ins-terminal-net"}, row, net ?? "—");
      for (const type of ["pointerenter", "focus"]) row.addEventListener(type, () => lightNet(row.dataset.hole));
      for (const type of ["pointerleave", "blur"]) row.addEventListener(type, () => lightNet(null));
    }
  };

  let attemptSupport = null;  // Tries a support from the card of the chip, which says why when it cannot
  // The support of the chip (#129): a format of breadboard, or a board that carries it (ui/supports.js). A change that
  // leaves parts or wires without their holes or points lists them, and offers to remove them and switch in one operation,
  // which is undone in one step.
  const supportField = (section) => {
    const supports = window.SiliconForge.supports;
    const circuit0 = context.board.circuit;
    const row = make("div", {class: "ins-field ins-support"}, section);
    const id = "ins-support";
    make("label", {class: "ins-label", for: id}, row, "Support");
    const select = make("select", {id, class: "ins-input", "data-field": "support"}, row);
    const problem = make("div", {class: "ins-error ins-support-problem", role: "alert", hidden: ""}, section);
    const current = supports.of(circuit0);
    for (const [value, text] of supports.formats) select.append(new Option(text, value, false, value === current));
    let known = [];
    Promise.resolve(api.boards?.(circuit0.chip.mcu ?? "") ?? []).then((boards) => {
      known = boards;
      for (const board of boards) select.append(new Option(supports.label(board), `board:${board.id}`, false, `board:${board.id}` === current));
      select.value = current;
    }).catch(() => {});
    select.value = current;
    const offer = (choice, ids, text, place) => {  // `ids` is everything a click removes
      problem.replaceChildren();
      problem.hidden = false;
      make("span", {class: "ins-support-list"}, problem, text);
      const button = make("button", {type: "button", class: "ins-button ins-support-remove"}, problem, "Remove them and switch");
      button.addEventListener("click", () => apply(choice, ids, place));  // With those already agreed to
      select.value = current;
    };
    const apply = (choice, remove = [], place = null) => {
      const circuit = context.board.circuit;  // As it is when the choice is made, not when the card was built
      // The wires to the points of a board that stands beside the breadboard have nowhere to go without it.
      const stranded = supports.stranded(circuit, choice).filter((id) => !remove.includes(id));
      if (stranded.length) {
        offer(choice, [...remove, ...stranded], `${stranded.length} ${stranded.length === 1 ? "wire goes" : "wires go"} to the board: ${stranded.join(", ")}`, place);
        return;
      }
      const list = [...(remove.length ? [{op: "remove", ids: remove}] : []), ...supports.operations(circuit, context.board.chip.half, choice, known, place)];
      send("chip/support", list.length === 1 ? list[0] : {op: "batch", operations: list}, {
        accepted: () => { problem.hidden = true; problem.replaceChildren(); },
        refused: (text) => {
          const misfit = /(\d+) parts? (?:do|does) not fit: ([^.]*)/.exec(text);
          if (!misfit) { problem.replaceChildren(); problem.hidden = false; problem.textContent = text; select.value = current; return; }
          const ids = misfit[2].split(/[,\s]+/).filter((name) => identifier.test(name));
          offer(choice, [...new Set([...remove, ...ids])], `${misfit[1]} ${Number(misfit[1]) === 1 ? "part does" : "parts do"} not fit: ${ids.join(", ")}`, place);
        },
      });
    };
    select.addEventListener("change", () => apply(select.value));
    attemptSupport = (choice, boards, place) => { known = boards; apply(choice, [], place); };
  };

  // Building and updating the card ----------------------------------------------------------------------------------
  /** The properties a person sets: a deprecated one is only read from older circuits. */
  const shownProperties = (model) => Object.entries(model.description.properties ?? {}).filter(([, descriptor]) => !descriptor.deprecated);
  const valuesOf = (model, name, descriptor) => model.parts.map((part) => part.properties?.[name] ?? descriptor.default);
  const build = (model) => {
    const focused = card.contains(document.activeElement) ? document.activeElement : null;
    card.replaceChildren();
    fields = new Map();
    lightNet(null);
    header(model);
    environment = [];
    errors = null;
    readings = [];
    if (model.kind === "chip") {
      const section = make("section", {class: "ins-section ins-properties", role: "group", "aria-label": "Chip"}, card);
      const chip = context.board.chip;
      fact(section, "Microcontroller", chip.name);
      if (chip.package) fact(section, "Package", chip.package);
      const last = context.board.columns - chip.half + 1;
      const carrier = context.board.circuit.chipBoard;
      if (carrier?.mount === "standalone") {  // Its place is where it is dragged
        fact(section, "Board", carrier.name);
        fact(section, "Place", `${carrier.at[0]}, ${carrier.at[1]}`);
        supportField(section);
      } else {
        fields.set("column", field(section, "column", {type: "number", default: context.board.circuit.chip.column, minimum: 1, maximum: last,
                                                       description: "The board column of the first leg of the chip."},
                                   [context.board.circuit.chip.column], (column, outcome) => send("chip/column", {op: "setChip", column}, outcome), "chip/column"));
        fields.get("column").element.querySelector(".ins-reset")?.remove();
        supportField(section);
      }
      const currents = make("section", {class: "ins-section ins-currents", role: "group", "aria-label": "Pin currents"}, card);
      fillCurrents(currents);
    } else if (model.kind === "parts") {
      const properties = shownProperties(model);
      environmentSection(model);
      readingsSection(model);
      errorsLine(model);
      if (model.type === "buzzer" && model.ids.length === 1) {
        soundButton(make("section", {class: "ins-section", role: "group", "aria-label": "Sound"}, card), model.ids[0]);
      }
      if (properties.length || model.ids.every(isWire)) {
        const section = make("section", {class: "ins-section ins-properties", role: "group", "aria-label": "Properties"}, card);
        const key = model.ids.join();
        for (const [name, descriptor] of properties) {
          const operation = (value) => (model.ids.length === 1 ? {op: "setProperty", id: model.ids[0], name, value}
            : {op: "batch", operations: model.ids.map((id) => ({op: "setProperty", id, name, value}))});
          fields.set(name, field(section, name, descriptor, valuesOf(model, name, descriptor),
                                 (value, outcome) => send(`${key}/${name}`, operation(value), outcome), `${key}/${name}`));
        }
        if (model.ids.length === 1 && isWire(model.ids[0])) {
          const {from, to} = model.parts[0].at;
          fact(section, "Length", `${context.board.length(from, to).toFixed(1)} holes`).classList.add("ins-length");
        }
      }
      if (model.ids.length === 1) terminals(model.parts[0]);
    }
    card.append(live);
    if (refocus) { card.querySelector("#ins-id")?.focus(); refocus = null; }
    else if (focused && !card.contains(focused)) focused.blur?.();
  };
  const sync = (model) => {
    if (model.kind === "chip") { fields.get("column")?.set([context.board.circuit.chip.column]); return; }
    if (model.kind !== "parts") return;
    for (const [name, descriptor] of shownProperties(model)) fields.get(name)?.set(valuesOf(model, name, descriptor));
    if (model.ids.length === 1) {
      thumb?.setPart(model.parts[0]);
      const length = card.querySelector(".ins-length .ins-fact-value");
      if (length) length.textContent = `${context.board.length(model.parts[0].at.from, model.parts[0].at.to).toFixed(1)} holes`;
      for (const row of card.querySelectorAll(".ins-terminal")) {
        const spec = model.parts[0].at[row.dataset.terminal];
        const net = context.board.net(spec).label;
        row.dataset.hole = spec;
        row.querySelector(".ins-terminal-hole").textContent = spec;
        row.querySelector(".ins-terminal-net").textContent = net ?? "—";
        row.setAttribute("aria-label", `${row.dataset.terminal}: hole ${spec}${net ? `, net ${net}` : ", no named net"}`);
      }
    }
  };

  /** Never over the selection: the card goes to the left edge when the selection is under it. */
  const place = () => {
    if (card.hidden || !context?.board) return;
    card.classList.remove("ins-left");
    if (window.matchMedia?.("(max-width: 720px)").matches) return;
    const box = card.getBoundingClientRect();
    const overlaps = context.selection.some((id) => {
      try {
        const part = context.layerOf(id)?.getBoundingClientRect();
        return part && part.right > box.left && part.left < box.right && part.bottom > box.top && part.top < box.bottom;
      } catch { return false; }
    });
    card.classList.toggle("ins-left", overlaps);
  };
  window.addEventListener("resize", place);

  card.addEventListener("keydown", (event) => {
    if (event.ctrlKey || event.metaKey || event.altKey) return;
    event.stopPropagation();  // The keys of the board (Delete, arrows, Escape...) do not apply to the selection from here
    if (event.key === "Escape") {
      event.preventDefault();
      const target = context?.selection.length ? context.layerOf(context.selection[0]) : null;
      (target ?? context?.board.svg)?.focus?.({preventScroll: true});
    }
  });

  return {
    /** Shows the selection of the circuit editor: {board, selection (ids), layerOf(id)}. Hidden when nothing is. */
    show(next) {
      context = next;
      // A selection of other parts is the user's own: the renamed part is not selected over it.
      if (reselect && next.selection.some((id) => id !== reselect.from && id !== reselect.to)) reselect = null;
      if (reselect && next.board?.part(reselect.to)) {
        const {to} = reselect;
        reselect = null;
        if (!next.selection.includes(to)) { editor.select([to]); return; }
      }
      const model = describe();
      if (!model) {
        if (!card.hidden) { card.hidden = true; card.parentElement.classList.remove("ce-inspecting"); lightNet(null); }
        shown = null;
        return;
      }
      if (card.parentElement !== context.board.container) context.board.container.append(card);
      if (model.key !== shown?.key) build(model);
      else sync(model);
      shown = model;
      shown.fields = fields;
      if (card.hidden) card.hidden = false;
      context.board.container.classList.add("ce-inspecting");  // A narrow window gives the card a room of its own
      place();
    },
    /** Each frame: the thumbnail shows the state of the part (a lit LED). */
    update(state) {
      currentsState = state;
      playing(state);
      const currents = shown?.kind === "chip" ? card.querySelector(".ins-currents") : null;
      if (currents) fillCurrents(currents);
      if (thumb && shown?.ids.length === 1) {
        const componentState = state?.components?.[shown.ids[0]];
        if (componentState) thumb.update(componentState);
        if (componentState) followEnvironment(componentState), followReadings(componentState);
      }
    },
    /** Puts the focus in the first field; false when the card is hidden. */
    focus() {
      if (card.hidden) return false;
      const first = fields.values().next().value;
      if (first) first.focus();
      else card.querySelector("#ins-id, input, select, button, [tabindex]")?.focus();
      return card.contains(document.activeElement);
    },
    /** Selects the chip and tries the support `choice` from its card, which lists what is in the way or says why not. */
    attemptSupport(choice, boards, select, place = null) {
      attemptSupport = null;
      select([]);
      select([":chip"]);
      const run = (left) => { if (attemptSupport) attemptSupport(choice, boards, place); else if (left) requestAnimationFrame(() => run(left - 1)); };
      run(30);
    },
    get visible() { return !card.hidden; },
    get element() { return card; },
    /** The names of the fields shown, in order. */
    get fields() { return [...fields.keys()]; },
    /** The row of a field (`.ins-field`), null when it is not shown. */
    field: (name) => fields.get(name)?.element ?? null,
    /** The thumbnail of the part, an <svg>; null for the chip or several parts. */
    get thumbnail() { return thumb?.svg ?? null; },
    /** Closes the burst of changes now, as the 500 ms of quiet or a blur do. */
    settle() { closeBurst(); },
    parse,
    format,
    neighbour,
  };
};
