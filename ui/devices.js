// The devices of the electronics bench in the bottom panel: logic analyser, oscilloscope, programmable supply,
// signal generator, variable load and multimeter. A bar selects what is shown: a click switches to one device, Shift- or Ctrl-click (or
// the "Side by side" switch) shows several at once. The analyser and the oscilloscope are two faces of the same
// capture (ui/instruments.js), so they exclude each other.
//
// The supply, the generator, the load and the multimeter are the components of the circuit (components/<type>/): a faceplate is
// built for each one, shows what the electrical model computes and sends the settings through sf.component.set. The
// jacks of a faceplate carry the symbol and the colour of the marker the breadboard draws on the hole where the lead is
// connected (components/<type>/render.js), with the name of that hole.
"use strict";

window.SiliconForgeDevices = (root, host) => {
  const $ = (selector) => root.querySelector(selector);
  const bar = $(".device-bar");
  const groups = {
    analyser: $("[data-device-group=analyser]"),
    supply: $("[data-device-group=supply]"),
    generator: $("[data-device-group=generator]"),
    load: $("[data-device-group=load]"),
    multimeter: $("[data-device-group=multimeter]"),
    signals: $("[data-device-group=signals]"),  // The signals of the design of an FPGA (ui/design-signals.js, #347)
  };
  const groupOf = (device) => (device === "logic" || device === "scope" ? "analyser" : device);
  const all = ["logic", "scope", "supply", "generator", "load", "multimeter", "signals"];
  const types = {supply: "bench-supply", generator: "signal-generator", load: "variable-load", multimeter: "multimeter"};
  const names = {
    supply: "programmable supply",
    generator: "signal generator",
    load: "variable load",
    multimeter: "multimeter",
  };

  const h = (tag, attributes = {}, ...children) => {
    const element = document.createElement(tag);
    for (const [key, value] of Object.entries(attributes)) {
      if (key === "class") element.className = value;
      else element.setAttribute(key, value);
    }
    element.append(...children);
    return element;
  };

  // Symbols and colours: the ones of the markers on the breadboard ----------------------------------------------------
  const symbols = {plus: "+", minus: "−", volt: "V", load: "Ω", com: "ground"};
  const symbolNode = (kind) => {
    if (symbols[kind] !== "ground") return h("span", {class: "jack-symbol"}, symbols[kind]);
    const NS = "http://www.w3.org/2000/svg";
    const svg = document.createElementNS(NS, "svg");
    svg.setAttribute("viewBox", "-8 -8 16 16");
    svg.setAttribute("class", "jack-symbol");
    svg.setAttribute("aria-hidden", "true");
    const path = document.createElementNS(NS, "path");
    path.setAttribute("d", "M0 -5 V-1 M-5 -1 H5 M-3.2 2 H3.2 M-1.4 5 H1.4");
    svg.append(path);
    return svg;
  };
  const jack = (kind, label, hole) =>
    h("span", {class: `jack ${kind}`, title: `${label}: connected to hole ${hole}`},
      h("span", {class: "jack-dot"}, symbolNode(kind)),
      h("span", {class: "jack-label"}, label, h("small", {}, `→ ${hole}`)));

  // Formatting ----------------------------------------------------------------------------------------------------
  const volts = (value) => `${(value ?? 0).toFixed(3)} V`;
  const amps = (value) => {
    const magnitude = Math.abs(value ?? 0);
    return magnitude >= 1 ? `${(value).toFixed(3)} A` : `${((value ?? 0) * 1000).toFixed(1)} mA`;
  };
  const watts = (value) => `${((value ?? 0) * 1000).toFixed(1)} mW`;
  const ohms = (value) => (value >= 1e6 ? `${value / 1e6} MΩ` : value >= 1e3 ? `${value / 1e3} kΩ` : `${value} Ω`);

  // Faceplates -----------------------------------------------------------------------------------------------------
  const plates = new Map();  // Component id -> {element, update(state)}
  const lcd = (read, label) => h("div", {class: "lcd"}, h("small", {}, label), h("output", {"data-read": read}, "—"));
  const field = (label, unit, name, attributes, commit) => {
    const input = h("input", {type: "number", "aria-label": `${label} (${unit})`, "data-set": name, ...attributes});
    input.addEventListener("change", () => {
      const value = Math.min(Number(attributes.max), Math.max(Number(attributes.min), Number(input.value)));
      if (!Number.isFinite(value)) return;
      input.value = String(value);  // The field keeps the focus: show the value that is applied, not the one that was typed.
      commit(value);
    });
    return {input, row: h("label", {class: "knob"}, h("span", {}, label), input, h("small", {}, unit))};
  };
  const readInto = (element, read, text) => { element.querySelector(`[data-read=${read}]`).textContent = text; };
  const sync = (input, value) => { if (document.activeElement !== input && value !== undefined) input.value = String(Number(value.toFixed(6))); };

  function supplyPlate(component) {
    const set = (name) => (value) => host.setComponent(component.id, name, value);
    const voltage = field("Voltage", "V", "voltage", {min: 0, max: 30, step: 0.01}, set("voltage"));
    const limit = field("Limit", "mA", "currentLimit", {min: 1, max: 3000, step: 1}, (milli) => set("currentLimit")(milli / 1000));
    const output = h("button", {class: "output", type: "button", "aria-pressed": "false"}, "Output");
    output.addEventListener("click", () => set("enabled")(output.getAttribute("aria-pressed") === "true" ? 0 : 1));
    const element = h("article", {class: "faceplate supply", "data-id": component.id, "aria-label": `${component.id}: programmable supply`},
      h("header", {}, h("b", {}, "Programmable supply"), h("span", {class: "muted"}, component.id)),
      h("div", {class: "displays"}, lcd("v", "V"), lcd("i", "A"),
        h("div", {class: "modes"}, h("span", {class: "mode-led cv", "data-led": "cv"}, "CV"), h("span", {class: "mode-led cc", "data-led": "cc"}, "CC"))),
      h("div", {class: "knobs"}, voltage.row, limit.row, output),
      h("footer", {}, jack("plus", "+", component.at.positive), jack("minus", "−", component.at.negative)));
    return {
      element,
      update(state) {
        const on = Boolean(state.enabled);
        readInto(element, "v", on ? volts(state.outputVoltage) : "off");
        readInto(element, "i", on ? amps(state.outputCurrent) : "—");
        element.dataset.supplyMode = ["off", "cv", "cc"][state.mode ?? 0];
        output.setAttribute("aria-pressed", String(on));
        sync(voltage.input, state.voltage);
        sync(limit.input, state.currentLimit === undefined ? undefined : state.currentLimit * 1000);
      },
    };
  }

  const waves = ["Sine", "Square", "Triangle", "Arbitrary"];
  function generatorPlate(component) {
    const set = (name) => (value) => host.setComponent(component.id, name, value);
    const limits = component.limits ?? {};
    const range = (name, fallback) => ({min: limits[name]?.min ?? fallback[0], max: limits[name]?.max ?? fallback[1]});
    const frequency = field("Frequency", "Hz", "frequency", {...range("frequency", [0.1, 1e5]), step: "any"}, set("frequency"));
    const amplitude = field("Amplitude", "V", "amplitude", {...range("amplitude", [0, 10]), step: 0.01}, set("amplitude"));
    const offset = field("Offset", "V", "offset", {...range("offset", [-10, 10]), step: 0.01}, set("offset"));
    const duty = field("Duty", "%", "duty", {...range("duty", [1, 99]), step: 1}, set("duty"));
    const period = field("Period", "ms", "period", {min: (limits.period?.min ?? 0.0001) * 1000, max: (limits.period?.max ?? 10) * 1000, step: "any"}, (milli) => set("period")(milli / 1000));
    const form = h("select", {"aria-label": "Waveform", "data-set": "waveform"},
      ...waves.map((name, value) => h("option", {value: String(value)}, name)));
    form.addEventListener("change", () => set("waveform")(Number(form.value)));
    const output = h("button", {class: "output", type: "button", "aria-pressed": "false"}, "Output");
    output.addEventListener("click", () => set("enabled")(output.getAttribute("aria-pressed") === "true" ? 0 : 1));
    const bounds = limits.maxFrequency
      ? `${limits.voltage.min} to ${limits.voltage.max} V, ${limits.frequency.min} Hz to ${Number(limits.maxFrequency.sine.toFixed(0))} Hz (sine, triangle) or ${Number(limits.maxFrequency.square.toFixed(0))} Hz (square), one step per clock cycle at best (${(limits.timeResolution.seconds * 1e9).toFixed(1)} ns)`
      : "";
    const element = h("article", {class: "faceplate generator", "data-id": component.id, "aria-label": `${component.id}: signal generator`},
      h("header", {}, h("b", {}, "Signal generator"), h("span", {class: "muted"}, component.id)),
      h("div", {class: "displays"}, lcd("v", "V"), lcd("i", "A"),
        h("div", {class: "modes"}, h("span", {class: "mode-led cv", "data-led": "cv"}, "ON"), h("span", {class: "mode-led cc", "data-led": "cc"}, "OVL"))),
      h("div", {class: "knobs"}, h("label", {class: "knob"}, h("span", {}, "Wave"), form), frequency.row, amplitude.row, offset.row, duty.row, period.row, output),
      bounds ? h("p", {class: "hint"}, bounds) : "",
      h("footer", {}, jack("volt", "out", component.at.output), jack("com", "COM", component.at.common)));
    return {
      element,
      update(state) {
        const on = Boolean(state.enabled);
        readInto(element, "v", on ? volts(state.outputVoltage) : "off");
        readInto(element, "i", on ? amps(state.outputCurrent) : "—");
        element.dataset.supplyMode = ["off", "cv", "cc"][state.mode ?? 0];
        output.setAttribute("aria-pressed", String(on));
        if (state.waveform !== undefined && document.activeElement !== form) form.value = String(state.waveform);
        element.dataset.wave = waves[state.waveform ?? 0].toLowerCase();
        sync(frequency.input, state.frequency);
        sync(amplitude.input, state.amplitude);
        sync(offset.input, state.offset);
        sync(duty.input, state.duty);
        sync(period.input, state.period === undefined ? undefined : state.period * 1000);
      },
    };
  }

  function loadPlate(component) {
    const resistance = field("Resistance", "Ω", "resistance", {min: 0.1, max: 1e8, step: "any"}, (value) => host.setComponent(component.id, "resistance", value));
    const presets = h("div", {class: "presets", role: "group", "aria-label": "Resistance presets"});
    for (const value of [10, 25, 50, 100, 220, 1000]) {
      const button = h("button", {class: "small", type: "button"}, ohms(value));
      button.addEventListener("click", () => host.setComponent(component.id, "resistance", value));
      presets.append(button);
    }
    const element = h("article", {class: "faceplate load", "data-id": component.id, "aria-label": `${component.id}: variable load`},
      h("header", {}, h("b", {}, "Variable load"), h("span", {class: "muted"}, component.id)),
      h("div", {class: "displays"}, lcd("v", "V"), lcd("i", "A"), lcd("p", "W")),
      h("div", {class: "knobs"}, resistance.row, presets),
      h("footer", {}, jack("load", "a", component.at.a), jack("load", "b", component.at.b)));
    return {
      element,
      update(state) {
        readInto(element, "v", volts(state.voltage));
        readInto(element, "i", amps(state.current));
        readInto(element, "p", watts((state.voltage ?? 0) * (state.current ?? 0)));
        sync(resistance.input, state.resistance);
      },
    };
  }

  function multimeterPlate(component) {
    const element = h("article", {class: "faceplate multimeter", "data-id": component.id, "aria-label": `${component.id}: multimeter`},
      h("header", {}, h("b", {}, "Multimeter"), h("span", {class: "muted"}, component.id)),
      h("div", {class: "displays"}, h("div", {class: "lcd big"}, h("small", {}, "DC V"), h("output", {"data-read": "v"}, "—"))),
      h("footer", {}, jack("volt", "V", component.at.v), jack("com", "COM", component.at.com)));
    return {element, update(state) { readInto(element, "v", volts(state.voltage)); }};
  }

  const builders = {supply: supplyPlate, generator: generatorPlate, load: loadPlate, multimeter: multimeterPlate};
  let built = null;  // The circuit the faceplates were built for

  function rebuild() {
    built = host.circuit;
    plates.clear();
    for (const device of Object.keys(types)) {
      const body = groups[device].querySelector(".plates");
      body.replaceChildren();
      const found = (built?.components ?? []).filter((component) => component.type === types[device]);
      for (const component of found) {
        const plate = builders[device](component);
        plates.set(component.id, plate);
        body.append(plate.element);
      }
      groups[device].querySelector(".empty").hidden = found.length > 0;
      // The part is offered where the circuit can be edited: a chip without a board description has no editor.
      const add = groups[device].querySelector("[data-add]");
      add.title = "Arms the part: click a free place of the breadboard to put it down, Esc to give up";
      const button = bar.querySelector(`[data-device=${device}]`);
      button.dataset.count = String(found.length);
      button.title = found.length ? `${found.length} ${names[device]}${found.length > 1 ? "s" : ""} in this circuit` : `No ${names[device]} in this circuit`;
    }
    for (const plate of plates.values()) plate.update({});
  }

  // Selection ----------------------------------------------------------------------------------------------------
  /** The key the devices shown are kept under, for the environment shown (or `environment`): ui/environments.js. */
  const keptKey = (environment) => window.SiliconForgeEnvironments.key("siliconforge.devices", environment);
  let visible = new Set(["logic"]);
  let tile = false;
  let suggested = null;    // What the arrangement of the panels last asked for, which preferences arriving later do not undo
  let tileChosen = false;  // The person switched "Side by side" themselves: the arrangement of the panels leaves it alone
  let lastMode;  // The mode of the analyser the bar last saw: a change made elsewhere (instruments.set) is not undone.
  const mode = () => (host.instruments?.view.mode === "scope" ? "scope" : "logic");

  function apply() {
    const analyser = [...visible].find((device) => groupOf(device) === "analyser");
    if (analyser && host.instruments && host.instruments.view.mode !== analyser) host.instruments.set({mode: analyser});
    lastMode = host.instruments?.view.mode;
    for (const [name, element] of Object.entries(groups)) element.hidden = !(name === "analyser" ? analyser : visible.has(name));
    for (const button of bar.querySelectorAll("[data-device]")) button.setAttribute("aria-pressed", String(visible.has(button.dataset.device)));
    root.dataset.devices = String(visible.size);
    bar.querySelector("[data-action=tile]").setAttribute("aria-pressed", String(tile));
    const text = JSON.stringify({visible: [...visible], tile, tileChosen});
    if (window.SiliconForgePrefs.get(keptKey()) !== text) window.SiliconForgePrefs.set(keptKey(), text);
  }

  /** Shows exactly these devices; the analyser and the oscilloscope exclude each other, the last one named wins. */
  function show(devices) {
    const next = [];
    for (const device of devices) {
      if (!all.includes(device)) throw new Error(`Unknown device: ${device}`);
      const index = next.findIndex((other) => groupOf(other) === groupOf(device));
      if (index >= 0) next.splice(index, 1);
      next.push(device);
    }
    visible = new Set(next.length ? next : [mode()]);
    apply();
    for (const plate of plates.values()) plate.update(host.state?.components?.[plate.element.dataset.id] ?? {});
  }

  function choose(device, additive) {
    if (!additive && !tile) { show([device]); return; }
    if (visible.has(device)) { if (visible.size > 1) show([...visible].filter((other) => other !== device)); return; }
    show([...visible, device]);
  }

  root.addEventListener("click", (event) => {
    const add = event.target.closest("[data-add]");
    if (add) host.addPart?.(add.dataset.add).catch?.((error) => console.warn(error.message));
  });
  bar.addEventListener("click", (event) => {
    const button = event.target.closest("button");
    if (!button) return;
    if (button.dataset.action === "tile") {
      tile = !tile;
      tileChosen = true;
      if (!tile && visible.size > 1) show([[...visible].pop()]); else apply();
      return;
    }
    if (button.dataset.device) choose(button.dataset.device, event.shiftKey || event.ctrlKey || event.metaKey);
  });

  const restore = () => {
    // Nothing kept (an environment shown for the first time): the devices of the start, and "side by side" as the
    // arrangement of the panels suggests it, not as the environment just left had it.
    const fresh = () => { visible = new Set([mode()]); tile = false; tileChosen = false; };
    try {
      const saved = JSON.parse(window.SiliconForgePrefs.get(keptKey()) ?? "null");
      if (saved && Array.isArray(saved.visible)) {
        tile = Boolean(saved.tile);
        // Kept before the arrangements existed (no word of who chose), "side by side" was the person's own choice.
        tileChosen = "tileChosen" in saved ? Boolean(saved.tileChosen) : tile;
        const valid = saved.visible.filter((device) => all.includes(device));
        visible = new Set(valid.length ? valid : [mode()]);
      } else fresh();
    } catch { fresh(); }
  };
  restore();
  const restored = () => { restore(); if (suggested !== null && !tileChosen) tile = suggested; if (!tile && visible.size > 1) visible = new Set([[...visible].pop()]); apply(); };
  // The devices shown are kept for each environment (#313): what arrives for another one waits for it to be shown.
  for (const id of window.SiliconForgeEnvironments.ids) {
    const key = keptKey(id);
    window.SiliconForgePrefs.onRestore(key, () => { if (key === keptKey()) restored(); });
  }
  // The mode of the analyser kept apart: it is taken, then the devices shown have the last word, as when the page starts.
  window.SiliconForgePrefs.onRestore("siliconforge.instrument", (kept) => {
    host.instruments?.set({mode: kept === "scope" ? "scope" : "logic"});
    restored();
  });
  // The inner tabs of the analyser are replaced by the bar.
  const innerTabs = $("[data-device-group=analyser] .tabs");
  if (innerTabs) innerTabs.hidden = true;
  apply();

  return {
    /** Called on every state frame: rebuilds the faceplates for a new circuit, then shows the model's values. */
    update() {
      if (host.circuit !== built) rebuild();
      // The offer of a part follows the board shown now, which may come or go without the circuit changing.
      for (const add of root.querySelectorAll("[data-add]")) if (add.hidden === Boolean(host.canAdd)) add.hidden = !host.canAdd;
      for (const [id, plate] of plates) {
        const state = host.state?.components?.[id];
        if (state) plate.update(state);
      }
      const seen = host.instruments?.view.mode;
      if (seen && seen !== lastMode) {  // Changed through instruments.set(): the bar follows it.
        lastMode = seen;
        const current = visible.has("scope") ? "scope" : visible.has("logic") ? "logic" : null;
        if (current && current !== seen && (seen === "scope" || seen === "logic")) show([...visible].map((device) => (groupOf(device) === "analyser" ? seen : device)));
      }
    },
    show,
    /** Shows the devices kept for the environment shown now. */
    restore: restored,
    get visible() { return [...visible]; },
    get analyserVisible() { return visible.has("logic") || visible.has("scope"); },
    get tile() { return tile; },
    /** The arrangement of a large screen shows the devices side by side, unless the person chose. */
    suggestTile(on) {
      suggested = Boolean(on);
      if (tileChosen || tile === Boolean(on)) return;
      tile = Boolean(on);
      if (!tile && visible.size > 1) show([[...visible].pop()]); else apply();
    },
    /** The element of the faceplate of a component, for tests and automation. */
    faceplate: (id) => plates.get(id)?.element ?? null,
  };
};
