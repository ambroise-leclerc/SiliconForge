// The signals of the design of an FPGA (#347): those the person chooses among the signals of the design, by their path
// in its hierarchy, are recorded by the application at each edge (sf.design.watch) and drawn here as they change: a
// line for a signal of one bit, a band with its value for a bus, in the base chosen. The capture is read by a cursor
// (sf.design.changes); a live view asks for its latest changes, since a design changes faster than a page reads.
//
// Two cursors measure: a click on the plot puts A, a click with Shift puts B, each on the nearest change when one is
// close; the bar says the interval between them and its frequency, and the rows the values at A. A trigger holds the
// display on a change of a signal. It is the capture of the application that waits for the change (sf.design.trigger),
// since the page reads only the end of what a design does: it goes on for half of what it holds, then stops, and the
// page shows what happened around the change. "Live" arms it again. A trigger also waits for a value: the instant a
// bus takes the one that is typed, in hexadecimal, in binary or in decimal.
//
// The ports of the design are among its signals: the chooser says which they are, their direction and the pin the
// constraints placed them on, and ticks them all at once. Watched with the signals inside the design, a port is what its
// pin does as the design sees it.
import {h} from "./dom.js";
import {Prefs} from "./prefs.js";

export const createDesignSignals = (root, host) => {
  const $ = (selector) => root.querySelector(selector);
  const canvas = $("canvas");
  const rows = $(".signals-rows");
  const empty = $(".signals-empty");
  const chooser = $("dialog");
  const rowHeight = 28;
  const maxSamples = 60000;  // A signal: the older half is dropped beyond
  // Capture --------------------------------------------------------------------------------------------------------
  const capture = {
    epoch: -1, cursor: 0, now: 0, clockHz: 54e6,
    design: null,  // {top, revision}: the design the signals drawn are those of, as the application names it
    // {name, width, t: seconds[], v: bits[], before: bits or "", since: seconds}: `before` is its value from `since`
    // until t[0]; what it did before `since` is not held (changes missed, or dropped here beyond maxSamples).
    signals: [],
  };
  const view = {
    span: 2e-6,   // Seconds across the plot
    right: 0,     // Instant at the right edge when not following the capture
    live: true,
    base: "hex",  // "hex", "dec" or "bin": how the value of a bus is written
    cursors: [null, null],  // The instants of A and B, in seconds
    // What holds the display: the name of a watched signal ("" for none) and "rising", "falling" or "change". For a
    // bus, rising is from zero to another value and falling the way back.
    trigger: {signal: "", edge: "rising", value: ""},  // `value` is what "equals" waits for, as it was typed
    triggered: null,  // The instant the display was held on
  };
  const around = 20000;  // Changes read before and after the one a trigger held the capture on
  let rebuild = false;   // The next reading starts the signals again: it does not join what is held
  let readUntil = null;  // The number of the change a reading around a trigger stops at
  let listed = {signals: [], watched: []};  // What the design has, and what is watched (sf.design.signals)
  let failure = "";
  // The ports of a design, by the name of their signal, and the number of the design they are those of: learnt from
  // each answer of the application that lists its signals.
  let ports = {revision: null, of: new Map()};
  let portsAsked = null;  // The design they were last asked for, once
  function learn(answer) {
    if (!Array.isArray(answer?.signals)) return;
    ports = {revision: answer.revision ?? null, of: new Map(answer.signals.filter((signal) => signal.port).map((signal) => [signal.name, signal.port]))};
  }

  const sameSignals = (signals) => signals.length === capture.signals.length
    && signals.every((signal, index) => signal.name === capture.signals[index].name && signal.width === capture.signals[index].width);

  /** Takes what one call of sf.design.changes gives. Returns whether more is waiting. */
  function take(read) {
    const another = read.epoch !== capture.epoch;
    const again = rebuild || another || !sameSignals(read.signals) || read.from !== capture.cursor;
    rebuild = false;
    if (again) {
      // Another capture, other signals, or changes missed: what was drawn does not join what comes.
      const clockHz = read.clockHz || capture.clockHz;
      const since = (read.changes.length ? read.changes[0][0] : read.now) / clockHz;  // `values` are those of just before
      capture.signals = read.signals.map((signal, index) => ({name: signal.name, width: signal.width, t: [], v: [], before: read.values?.[index] ?? "", since}));
      capture.epoch = read.epoch;
    }
    capture.design = {top: read.top ?? null, revision: read.revision};  // The design these signals are those of
    capture.clockHz = read.clockHz || capture.clockHz;
    capture.now = read.now / capture.clockHz;
    // Another capture has its own time, which starts again: a view that looks back looks at its present, not at an
    // instant of the capture before, where the new one has nothing.
    if (another && !view.live) view.right = capture.now;
    // What the cursors and the trigger pointed at is of the capture before. A display that was held on its trigger
    // follows the design again: the trigger, still armed, waits in the capture that starts.
    if (another) {
      if (view.triggered !== null) view.live = true;
      view.cursors = [null, null];
      view.triggered = null;
      readUntil = null;
    }
    for (const [cycle, index, value] of read.changes) {
      const signal = capture.signals[index];
      if (!signal) continue;
      signal.t.push(cycle / capture.clockHz);
      signal.v.push(value);
    }
    // The capture was held on the change its trigger waited for: the display is held with that instant in its middle,
    // and what the design did around it is read, in place of the end of the capture a live view was following.
    if (read.triggered && view.trigger.signal && view.triggered === null) {
      view.triggered = read.triggered.cycle / capture.clockHz;
      view.live = false;
      view.right = view.triggered + view.span / 2;
      capture.cursor = Math.max(read.first, read.triggered.change - around);
      readUntil = read.triggered.change + around;
      rebuild = true;
      Promise.resolve().then(() => poll(true));  // The whole window, after the reading under way
      return false;
    }
    // Another capture (other signals, another design) has no trigger: the one the view asks for is armed on it.
    // A trigger that waits for a value not typed yet asks for nothing.
    const unsaid = view.trigger.edge === "equals" && !view.trigger.value.trim();
    if (!read.trigger && view.trigger.signal && !unsaid && view.triggered === null && capture.signals.some((signal) => signal.name === view.trigger.signal) && !arming)
      sendTrigger();
    for (const signal of capture.signals) {
      if (signal.t.length <= maxSamples) continue;
      const drop = signal.t.length - maxSamples / 2;
      signal.before = signal.v[drop - 1];
      signal.since = signal.t[drop - 1];
      signal.t.splice(0, drop);
      signal.v.splice(0, drop);
    }
    capture.cursor = read.next;
    // What is read around a trigger stops there: the page holds that window, not the whole capture. A capture that
    // stopped short of it (it holds less than the window after the change) has nothing more to give.
    if (readUntil !== null && (capture.cursor >= readUntil || (read.stopped && !read.changes.length))) { readUntil = capture.cursor; return false; }
    return read.changes.length > 0;
  }

  let arming = false;
  let triggerRefused = "";  // Why the value a trigger was to wait for was refused; said until another is armed
  /** Tells the application what the trigger of the view waits for; the capture records again. */
  async function sendTrigger() {
    arming = true;
    try {
      // A value is asked for only by the edge that waits for one; until one is typed, nothing is armed.
      const {signal, edge, value} = view.trigger;
      const unsaid = edge === "equals" && !value.trim();  // The value is still to be typed
      await host.call("sf.design.trigger", JSON.stringify(unsaid ? {signal: ""} : edge === "equals" ? {signal, edge, value: value.trim()} : {signal, edge}));
      failure = "";
      if (!unsaid) triggerRefused = "";  // What was refused stays said until another value is armed
    } catch (error) {
      // A signal that is no longer watched, or a chip that has no design: no trigger, and the bar says so. A value the
      // signal cannot take leaves the signal chosen, for the value to be typed again.
      if (view.trigger.edge === "equals" && capture.signals.some((signal) => signal.name === view.trigger.signal)) {
        view.trigger.value = "";
        triggerRefused = error.message ?? String(error);  // Kept apart: the next reading of the capture clears `failure`
        // The trigger there was is no longer what the bar shows: it is taken away, so that nothing holds the capture
        // on a condition that is not said.
        await host.call("sf.design.trigger", JSON.stringify({signal: ""})).catch(() => {});
      } else {
        view.trigger.signal = "";
        failure = error.message ?? String(error);
      }
    } finally {
      arming = false;
    }
  }

  /** Whether the capture the application holds is another one than the one drawn (another design, a reset, another
   *  choice made elsewhere): asked without reading any change, by a cursor beyond the last one. */
  async function stale() {
    const probe = JSON.parse(await host.call("sf.design.changes", JSON.stringify({epoch: capture.epoch, cursor: Number.MAX_SAFE_INTEGER})));
    return probe.epoch !== capture.epoch || !sameSignals(probe.signals);
  }

  let polling = null;
  /** Reads the capture: its latest changes for a live view, all of them (`all`) for a view that looks back or a test. */
  function poll(all = false) {
    // A reading in flight may have been answered before what the caller waits for: one that asks for all reads again
    // after it, and does not take its answer for its own.
    if (polling) return all ? polling.then(() => poll(true)) : polling;
    polling = (async () => {
      try {
        // What is held around a trigger was read whole: the capture has stopped, and reading on would let its start
        // go. Only another capture is read (another choice of signals, a reset, another design), asked for first.
        if (readUntil !== null && capture.cursor >= readUntil) {
          if (!(await stale())) return;
          readUntil = null;
        }
        for (let calls = 0; calls < (all ? 64 : 2); ++calls) {
          // A window read around a trigger is read from its start to its end, not from the end of the capture.
          const text = await host.call("sf.design.changes", JSON.stringify({epoch: capture.epoch, cursor: capture.cursor, tail: view.live && !all && readUntil === null}));
          if (!take(JSON.parse(text))) break;
        }
        failure = "";
      } catch (error) {
        failure = error.message ?? String(error);
      } finally {
        polling = null;
        draw();
      }
    })();
    return polling;
  }

  /** The index of the last change of `signal` at or before `time`, -1 when it had not changed yet. */
  const indexAt = (signal, time) => {
    let low = 0, high = signal.t.length;
    while (low < high) {
      const middle = (low + high) >> 1;
      if (signal.t[middle] <= time) low = middle + 1; else high = middle;
    }
    return low - 1;
  };
  /** The instant of the change of a watched signal nearest to `time`, when one is within `reach` seconds; `time` itself otherwise. */
  const snapped = (time, reach) => {
    let nearest = time, gap = reach;
    for (const signal of capture.signals) {
      const index = indexAt(signal, time);
      for (const at of [signal.t[index], signal.t[index + 1]]) {
        if (at === undefined || Math.abs(at - time) > gap) continue;
        gap = Math.abs(at - time);
        nearest = at;
      }
    }
    return nearest;
  };
  /** The bits of `signal` at `time`: "" before it had a value, and for an instant whose history is not held. */
  const bitsAt = (signal, time) => {
    if (time < signal.since) return "";
    const index = indexAt(signal, time);
    return index < 0 ? signal.before : signal.v[index];
  };

  // Values ----------------------------------------------------------------------------------------------------------
  /** The bits of a value written in the base of the view: "0b0101" is 5 in hexadecimal and in decimal. */
  const written = (bits, base = view.base) => {
    if (!bits) return "";
    if (base === "bin" || bits.length === 1) return bits;
    const value = BigInt(`0b${bits}`);
    return base === "dec" ? value.toString(10) : value.toString(16).toUpperCase().padStart(Math.ceil(bits.length / 4), "0");
  };
  const prefix = () => (view.base === "hex" ? "0x" : view.base === "bin" ? "0b" : "");

  // View -----------------------------------------------------------------------------------------------------------
  const timeWindow = () => {
    const right = view.live ? capture.now : view.right;
    return [right - view.span, right];
  };
  const si = (seconds) => {
    const magnitude = Math.abs(seconds);
    if (magnitude >= 1) return `${seconds.toPrecision(3)} s`;
    if (magnitude >= 1e-3) return `${(seconds * 1e3).toPrecision(3)} ms`;
    if (magnitude >= 1e-6) return `${(seconds * 1e6).toPrecision(3)} µs`;
    return `${(seconds * 1e9).toPrecision(3)} ns`;
  };

  const hertz = (frequency) => (frequency >= 1e6 ? `${(frequency / 1e6).toPrecision(4)} MHz` : frequency >= 1e3 ? `${(frequency / 1e3).toPrecision(4)} kHz` : `${frequency.toPrecision(4)} Hz`);
  /** What the cursors read: the interval between A and B and its frequency, the instant of A alone, "" without a cursor. */
  const reading = () => {
    const [a, b] = view.cursors;
    if (a !== null && b !== null) return a === b ? "Δt 0 s" : `Δt ${si(Math.abs(b - a))} · 1/Δt ${hertz(1 / Math.abs(b - a))}`;
    return a !== null ? `A ${stamp(a, view.span / 10)}` : b !== null ? `B ${stamp(b, view.span / 10)}` : "";
  };

  /** An instant under the plot, with the digits that tell two divisions apart: "1000.04 µs" when a division is 40 ns. */
  const stamp = (seconds, division) => {
    const [unit, name] = Math.abs(seconds) >= 1 ? [1, "s"] : Math.abs(seconds) >= 1e-3 ? [1e-3, "ms"] : Math.abs(seconds) >= 1e-6 ? [1e-6, "µs"] : [1e-9, "ns"];
    const digits = Math.min(9, Math.max(0, Math.ceil(-Math.log10(division / unit))));
    return `${(seconds / unit).toFixed(digits)} ${name}`;
  };

  let pending = false;
  function draw() {
    if (pending) return;
    pending = true;
    requestAnimationFrame(() => { pending = false; paint(); });
  }

  /** The rows beside the plot: the name of each signal, its width, its value now, and a button that stops watching it. */
  let rowsFor = "";
  function listRows() {
    // A row says which port it is: asked once for a design whose signals this page did not list (it was watched
    // before the page opened).
    const revision = capture.design?.revision ?? null;
    if (capture.signals.length && revision !== null && ports.revision !== revision && portsAsked !== revision) {
      portsAsked = revision;
      // What comes back for another design than the one asked for is not what was asked: it is asked again when the
      // rows are next listed, unless the ports of the design drawn were learnt meanwhile.
      host.call("sf.design.signals").then((text) => {
        const answer = JSON.parse(text);
        if ((answer.revision ?? null) === (capture.design?.revision ?? null)) learn(answer);
        else if (portsAsked === revision) portsAsked = null;
        listRows();
      }, () => { if (portsAsked === revision) portsAsked = null; });
    }
    const known = ports.revision === revision ? ports.of : new Map();
    // Of this design: the next one may place the same ports elsewhere.
    const key = `${revision}/${known.size}/` + capture.signals.map((signal) => `${signal.name}:${signal.width}`).join("|");
    if (key === rowsFor) return;
    rowsFor = key;
    rows.replaceChildren(...capture.signals.map((signal) => {
      const dot = signal.name.startsWith("$") ? -1 : signal.name.lastIndexOf(".");
      const remove = h("button", {type: "button", class: "small icon signals-remove", "aria-label": `Stop watching ${signal.name}`, title: "Stop watching this signal"}, "×");
      // For the design whose signals are drawn: a design installed since has its own, which this row is not one of.
      remove.addEventListener("click", () => watch(capture.signals.map((other) => other.name).filter((name) => name !== signal.name), capture.design).catch(() => {}));
      const port = known.get(signal.name) ?? null;
      return h("li", {"data-signal": signal.name, "data-port": port?.direction ?? null, title: port ? `${signal.name} (${portSaid(port, true)})` : signal.name},
        h("span", {class: "signals-name"}, dot < 0 ? "" : h("span", {class: "muted"}, signal.name.slice(0, dot + 1)), signal.name.slice(dot + 1),
          signal.width > 1 ? h("span", {class: "muted"}, ` [${signal.width - 1}:0]`) : ""),
        h("output", {class: "signals-value"}), remove);
    }));
    // The trigger offers the signals watched; one that is no longer watched triggers nothing.
    const source = $("[data-select=signals-trigger]");
    if (!capture.signals.some((signal) => signal.name === view.trigger.signal)) { view.trigger.signal = ""; view.triggered = null; }
    source.replaceChildren(h("option", {value: ""}, "Trigger: off"), ...capture.signals.map((signal) => h("option", {value: signal.name}, signal.name)));
    source.value = view.trigger.signal;
  }

  function paint() {
    const design = host.state?.design ?? null;
    const watching = capture.signals.length > 0;
    empty.hidden = watching;
    if (!watching) {
      empty.querySelector("[data-signals-why]").textContent = failure ? failure
        : !design ? "Load a design to watch its signals."
        : "No signal of the design is watched.";
      empty.querySelector("button").hidden = !design;
    }
    $(".signals-plot").hidden = !watching;
    listRows();
    const [from, to] = timeWindow();
    $("[data-readout=signals-timebase]").textContent = `${si(view.span / 10)}/div`;
    $("[data-action=signals-live]").setAttribute("aria-pressed", String(view.live));
    $("[data-select=signals-base]").value = view.base;
    $("[data-select=signals-trigger]").value = view.trigger.signal;
    $("[data-select=signals-edge]").value = view.trigger.edge;
    $("[data-select=signals-edge]").hidden = !view.trigger.signal;
    const wanted = $("[data-input=signals-value]");
    wanted.hidden = !view.trigger.signal || view.trigger.edge !== "equals";
    if (document.activeElement !== wanted && wanted.value !== view.trigger.value) wanted.value = view.trigger.value;
    // Why a trigger was not armed (a value the signal cannot take), beside what was typed.
    const refused = watching && view.trigger.signal && view.trigger.edge === "equals" ? triggerRefused : "";
    if ($("[data-readout=signals-refused]").textContent !== refused) $("[data-readout=signals-refused]").textContent = refused;
    const read = reading();
    if ($("[data-readout=signals-cursors]").textContent !== read) $("[data-readout=signals-cursors]").textContent = read;
    $("[data-action=signals-clear-cursors]").hidden = view.cursors[0] === null && view.cursors[1] === null;
    // The rows say the values at the cursor A, when it is put; at the right edge of the plot otherwise.
    const valuesAt = view.cursors[0] ?? to;
    rows.dataset.at = view.cursors[0] === null ? "edge" : "cursor";
    capture.signals.forEach((signal, row) => {
      const bits = bitsAt(signal, valuesAt);
      rows.children[row].querySelector("output").textContent = bits ? `${signal.width > 1 ? prefix() : ""}${written(bits)}` : "—";
    });
    if (!watching) return;
    const ratio = window.devicePixelRatio || 1;
    const width = canvas.clientWidth, height = capture.signals.length * rowHeight + 20;
    if (canvas.width !== Math.round(width * ratio) || canvas.height !== Math.round(height * ratio)) {
      canvas.width = Math.round(width * ratio);
      canvas.height = Math.round(height * ratio);
      canvas.style.height = `${height}px`;
    }
    const context = canvas.getContext("2d");
    context.setTransform(ratio, 0, 0, ratio, 0, 0);
    context.clearRect(0, 0, width, height);
    const style = getComputedStyle(root);
    const colour = (name, fallback) => style.getPropertyValue(name).trim() || fallback;
    const ink = colour("--text", "#d6dbe1"), faint = colour("--panel-edge", "#3a4048"), muted = colour("--muted", "#8b939c");
    const trace = colour("--accent", "#35c5f0");
    const x = (time) => ((time - from) / (to - from)) * width;
    // The divisions of the time base, and the instants under them.
    context.font = "10px ui-monospace, monospace";
    context.textBaseline = "middle";
    for (let division = 0; division <= 10; ++division) {
      const at = (division / 10) * width;
      context.strokeStyle = faint;
      context.lineWidth = 1;
      context.beginPath();
      context.moveTo(Math.round(at) + 0.5, 0);
      context.lineTo(Math.round(at) + 0.5, height - 20);
      context.stroke();
      if (division % 2 === 0 && division < 10) {
        context.fillStyle = muted;
        context.textAlign = "left";
        context.fillText(stamp(from + (division / 10) * (to - from), (to - from) / 10), at + 3, height - 9);
      }
    }
    capture.signals.forEach((signal, row) => {
      const top = row * rowHeight + 5, bottom = (row + 1) * rowHeight - 5, middle = (top + bottom) / 2;
      // Nothing is drawn before the instant the history is held from: what the signal did then is not known.
      let start = Math.max(from, signal.since);
      if (start >= to) return;
      let index = indexAt(signal, start);
      let bits = index < 0 ? signal.before : signal.v[index];
      const last = indexAt(signal, to);
      const dense = last - index > width;  // More changes than pixels: a band, the values cannot be told apart
      context.strokeStyle = trace;
      context.fillStyle = ink;
      context.lineWidth = 1.5;
      if (dense) {
        context.globalAlpha = 0.45;
        context.fillStyle = trace;
        context.fillRect(Math.max(0, x(start)), top, width - Math.max(0, x(start)), bottom - top);
        context.globalAlpha = 1;
        return;
      }
      const segment = (until) => {
        const left = Math.max(0, x(start)), right = Math.min(width, x(until));
        if (right <= left) return;
        if (!bits) return;  // No value yet: nothing is drawn
        context.beginPath();
        if (signal.width === 1) {
          const y = bits === "1" ? top : bottom;
          context.moveTo(left, y);
          context.lineTo(right, y);
        } else {
          const slant = Math.min(3, (right - left) / 2);
          context.moveTo(left, middle);
          context.lineTo(left + slant, top);
          context.lineTo(right - slant, top);
          context.lineTo(right, middle);
          context.lineTo(right - slant, bottom);
          context.lineTo(left + slant, bottom);
          context.closePath();
        }
        context.stroke();
        if (signal.width > 1) {
          const text = written(bits);
          if (context.measureText(text).width + 8 < right - left) {
            context.fillStyle = ink;
            context.textAlign = "center";
            context.fillText(text, (left + right) / 2, middle + 0.5);
          }
        }
      };
      for (index += 1; index <= last; ++index) {
        const at = signal.t[index];
        segment(at);
        if (signal.width === 1 && bits && bits !== signal.v[index]) {  // The edge of a signal of one bit
          context.beginPath();
          context.moveTo(x(at), top);
          context.lineTo(x(at), bottom);
          context.stroke();
        }
        bits = signal.v[index];
        start = at;
      }
      segment(to);
    });
    // The instant the trigger held the display on, and the cursors, over the traces.
    const marker = (time, stroke, label) => {
      if (time === null || time < from || time > to) return;
      const at = Math.round(x(time)) + 0.5;
      context.strokeStyle = stroke;
      context.lineWidth = 1;
      context.setLineDash([5, 3]);
      context.beginPath();
      context.moveTo(at, 0);
      context.lineTo(at, height - 20);
      context.stroke();
      context.setLineDash([]);
      context.fillStyle = stroke;
      context.textAlign = at > width - 12 ? "right" : "left";
      context.fillText(label, at + (at > width - 12 ? -3 : 3), 6);
    };
    marker(view.triggered, trace, "T");
    marker(view.cursors[0], ink, "A");
    marker(view.cursors[1], ink, "B");
  }

  // Choosing the signals ---------------------------------------------------------------------------------------------
  // The choice is kept for each design, by the name of its top module (#347): the application forgets what was watched
  // when it is started again, or when the chip is no longer an FPGA; the design that comes back gets its signals back.
  const keptKey = "siliconforge.design.watched";  // {top: [names]}, the most recent designs last
  const maxKept = 24;
  const prefs = Prefs;
  // An object without a prototype: the name of a module is any identifier, "__proto__" included.
  const allKept = () => {
    const kept = Object.create(null);
    try {
      const all = JSON.parse(prefs.get(keptKey) ?? "{}");
      if (all && typeof all === "object" && !Array.isArray(all)) for (const [top, names] of Object.entries(all)) kept[top] = names;
    } catch { /* Nothing kept that can be read */ }
    return kept;
  };
  const keptFor = (top) => { const names = allKept()[top]; return Array.isArray(names) ? names.filter((name) => typeof name === "string") : []; };
  function keep(top, names) {
    if (!top) return;
    const all = allKept();
    delete all[top];
    all[top] = names;  // An empty choice is one too: the person watches nothing of this design
    const tops = Object.keys(all);
    for (const old of tops.slice(0, Math.max(0, tops.length - maxKept))) delete all[old];
    prefs.set(keptKey, JSON.stringify(all));
  }

  let choices = 0;  // The choices the person made: a restoration that is under way gives way to one

  /**
   * Watches these signals in place of those watched: the application refuses a name the design does not have. The
   * choice is made for one design, `design` ({top, revision}, as sf.design.signals names it: the one whose signals the
   * chooser listed), or the one of now when none is given: it is refused if another was installed meanwhile, and is
   * kept for that design and no other.
   */
  async function watch(names, design = null) {
    ++choices;
    const made = design ?? JSON.parse(await host.call("sf.design.signals"));
    const answer = JSON.parse(await host.call("sf.design.watch", JSON.stringify({names, revision: made.revision})));
    listed = {...listed, watched: answer.watched};
    learn(answer);
    keep(made.top ?? null, answer.watched);
    await poll(true);
    return answer.watched;
  }

  /**
   * Gives the design shown the choice kept for it: the signals of that choice it still has are watched, in place of
   * what the application carried over from the design before (the signals both have). A design no choice was ever
   * made for keeps what was carried over. Resolves to the signals watched, null when nothing had to change.
   */
  async function restore() {
    const chosen = choices;
    // The design, what it has and what is watched are asked of the application, where they are true together: the
    // state the page is sent may be a frame late, and name the design before.
    const now = JSON.parse(await host.call("sf.design.signals"));
    learn(now);
    const top = now.top ?? null;
    // The person chose signals meanwhile: the choice kept is not applied over theirs.
    if (!top || choices !== chosen || !Array.isArray(allKept()[top])) return null;
    const names = keptFor(top);
    const has = new Set(now.signals.map((signal) => signal.name));
    const still = names.filter((name) => has.has(name));
    // Already the choice that was kept: no new capture is started for nothing.
    if (still.length === now.watched.length && still.every((name, index) => name === now.watched[index])) return null;
    // Watched only if the design is still the one that was listed: another one installed meanwhile is refused, and the
    // look is made again for it.
    const answer = JSON.parse(await host.call("sf.design.watch", JSON.stringify({names: still, revision: now.revision})));
    listed = {...listed, watched: answer.watched};
    await poll(true);
    return answer.watched;
  }

  /**
   * What a port is, in a few words: "in · pin 45", "out · pins 10 11 13 14", "inout · not placed". The pins are those
   * of its bits, most significant first, as the width is written; a bit the constraints did not place keeps its place
   * as "–" ("out · pins 10 – 12"). A long bus says its ends, unless `whole`.
   */
  function portSaid(port, whole = false) {
    const way = {input: "in", output: "out", inout: "inout"}[port.direction] ?? port.direction;
    const placed = port.pins.filter((pin) => pin !== null).length;
    if (!placed) return `${way} · not placed`;
    const high = [...port.pins].reverse().map((pin) => pin ?? "–");
    return `${way} · pin${placed > 1 ? "s" : ""} ${!whole && high.length > 6 ? `${high.slice(0, 3).join(" ")} … ${high.at(-1)}` : high.join(" ")}`;
  }

  /** The signals of the design as a tree: a scope of the hierarchy is a group that folds, a signal a box to tick. */
  function fillChooser() {
    const filter = chooser.querySelector("[data-signals-filter]").value.trim().toLowerCase();
    const hidden = chooser.querySelector("[data-signals-hidden]").checked;
    const chosen = ticking;
    const tree = {signals: [], scopes: new Map()};
    for (const signal of listed.signals) {
      if (signal.hidden && !hidden && !chosen.has(signal.name)) continue;
      if (filter && !signal.name.toLowerCase().includes(filter)) continue;
      let scope = tree;
      let rest = signal.name;
      while (!rest.startsWith("$") && rest.includes(".")) {  // A name Yosys gave can hold dots of its own
        const name = rest.slice(0, rest.indexOf("."));
        if (!scope.scopes.has(name)) scope.scopes.set(name, {signals: [], scopes: new Map()});
        scope = scope.scopes.get(name);
        rest = rest.slice(name.length + 1);
      }
      scope.signals.push({...signal, short: rest});
    }
    const build = (scope) => [
      ...scope.signals.map((signal) => h("label", {class: "signals-choice"},
        h("input", {type: "checkbox", name: "signal", value: signal.name, checked: chosen.has(signal.name)}),
        h("span", {}, signal.short), h("span", {class: "muted"}, signal.width > 1 ? ` [${signal.width - 1}:0]` : " 1 bit"),
        signal.port ? h("span", {class: "signals-port", "data-direction": signal.port.direction, title: portSaid(signal.port, true)}, portSaid(signal.port)) : "")),
      ...[...scope.scopes].map(([name, inner]) => h("details", {open: true}, h("summary", {}, name), ...build(inner))),
    ];
    const list = chooser.querySelector(".signals-tree");
    list.replaceChildren(...build(tree));
    if (!list.children.length) list.append(h("p", {class: "hint"}, listed.signals.length ? "No signal of that name." : "This design has no signal."));
    offerPorts();
  }
  /**
   * Ticks the ports of the design, in the order it lists them, as far as the application watches signals at once.
   * Returns how many ports are left unticked.
   */
  function tickPorts() {
    const limit = listed.limit ?? Infinity;
    let left = 0;
    for (const signal of listed.signals) {
      if (!signal.port || ticking.has(signal.name)) continue;
      if (ticking.size < limit) ticking.add(signal.name); else ++left;
    }
    return left;
  }

  /** "Tick the ports" is offered while a port of the design is not ticked, and one more signal can be watched. */
  function offerPorts() {
    chooser.querySelector("[data-action=signals-ports]").disabled = ticking.size >= (listed.limit ?? Infinity)
      || !listed.signals.some((signal) => signal.port && !ticking.has(signal.name));
  }

  /** What is ticked in the chooser, in the order it was ticked: a filter hides boxes, it does not untick them. */
  let ticking = new Set();
  async function openChooser() {
    listed = JSON.parse(await host.call("sf.design.signals"));
    learn(listed);
    ticking = new Set(listed.watched);
    chooser.querySelector("[data-signals-filter]").value = "";
    chooser.querySelector("[data-signals-error]").textContent = "";
    fillChooser();
    if (!chooser.open) chooser.showModal();
  }

  chooser.addEventListener("input", (event) => { if (event.target.matches("[data-signals-filter], [data-signals-hidden]")) fillChooser(); });
  chooser.addEventListener("change", (event) => {
    if (!event.target.matches("input[name=signal]")) return;
    if (event.target.checked) ticking.add(event.target.value); else ticking.delete(event.target.value);
    offerPorts();
  });
  // The ports of the design, all at once: what its pins do, with what is already ticked.
  chooser.querySelector("[data-action=signals-ports]").addEventListener("click", () => {
    chooser.querySelector("[data-signals-error]").textContent = tickPorts()
      ? `Not every port is ticked: at most ${listed.limit} signals are watched at once.` : "";
    fillChooser();
  });
  chooser.querySelector("form").addEventListener("submit", async (event) => {
    event.preventDefault();
    if (event.submitter?.value === "cancel") { chooser.close(); return; }
    // The signals ticked, shown by the filter or not; those watched first in their order: a signal added goes below.
    const names = [...listed.watched.filter((name) => ticking.has(name)), ...[...ticking].filter((name) => !listed.watched.includes(name))];
    try {
      await watch(names, {top: listed.top, revision: listed.revision});  // For the design whose signals were listed
      chooser.close();
    } catch (error) {
      chooser.querySelector("[data-signals-error]").textContent = error.message ?? String(error);
    }
  });

  // Controls -------------------------------------------------------------------------------------------------------
  const zoom = (factor) => { view.span = Math.min(60, Math.max(4e-8, view.span * factor)); draw(); };
  const hold = () => { if (view.live) { view.live = false; view.right = capture.now; } };
  function download(text) {
    const link = h("a", {href: URL.createObjectURL(new Blob([text], {type: "text/plain"})), download: "siliconforge-design.vcd"});
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(link.href), 10000);
  }
  root.addEventListener("click", (event) => {
    const action = event.target.closest("[data-action]")?.dataset.action;
    if (action === "signals-zoom-in") zoom(0.5);
    else if (action === "signals-zoom-out") zoom(2);
    // Live again: the display follows the design, and a trigger waits for its next change.
    else if (action === "signals-live") { if (view.live) { hold(); draw(); } else arm().then(() => poll()).then(draw); }
    else if (action === "signals-clear-cursors") { view.cursors = [null, null]; draw(); }
    else if (action === "signals-choose") openChooser().catch((error) => { failure = error.message ?? String(error); draw(); });
    else if (action === "signals-export") host.call("sf.design.vcd").then(download, (error) => { failure = error.message ?? String(error); draw(); });
  });
  $("[data-select=signals-base]").addEventListener("change", (event) => { view.base = event.target.value; draw(); });
  /** Makes the view live again: the capture, held or not, records again, and its trigger waits for its next change. */
  const arm = () => {
    view.live = true;
    view.triggered = null;
    readUntil = null;
    return view.trigger.signal || capture.signals.length ? sendTrigger() : Promise.resolve();
  };
  const setTrigger = async (values) => { Object.assign(view.trigger, values); await arm(); await poll(); draw(); };
  $("[data-select=signals-trigger]").addEventListener("change", (event) => setTrigger({signal: event.target.value}));
  $("[data-select=signals-edge]").addEventListener("change", (event) => setTrigger({edge: event.target.value}));
  // The value a trigger waits for: armed when it is typed (Enter, or the field left), not at each key.
  $("[data-input=signals-value]").addEventListener("change", (event) => setTrigger({value: event.target.value}));
  /** The instant under a point of the plot. */
  const timeAt = (clientX) => {
    const box = canvas.getBoundingClientRect(), [from, to] = timeWindow();
    return from + ((clientX - box.left) / box.width) * (to - from);
  };
  canvas.addEventListener("wheel", (event) => { event.preventDefault(); zoom(event.deltaY > 0 ? 1.25 : 0.8); }, {passive: false});
  let drag = null;
  canvas.addEventListener("pointerdown", (event) => {
    hold();
    drag = {x: event.clientX, right: view.right, moved: false};
    try { canvas.setPointerCapture(event.pointerId); } catch { /* Not an active pointer */ }
    poll(true);
  });
  canvas.addEventListener("pointermove", (event) => {
    if (!drag) return;
    if (!drag.moved && Math.abs(event.clientX - drag.x) < 4) return;  // A click that trembles is a click
    drag.moved = true;
    view.right = drag.right - ((event.clientX - drag.x) / canvas.clientWidth) * view.span;
    draw();
  });
  canvas.addEventListener("pointerup", (event) => {
    // A click, not a drag: the cursor A, or B with Shift, on the change nearest to the pointer when one is within six pixels.
    if (drag && !drag.moved) {
      view.cursors[event.shiftKey ? 1 : 0] = snapped(timeAt(event.clientX), (6 / canvas.clientWidth) * view.span);
      draw();
    }
    drag = null;
  });
  canvas.addEventListener("pointercancel", () => { drag = null; });
  new ResizeObserver(draw).observe(root);

  // The capture is read while the device is shown and something is watched: a view that looks back reads once more
  // when the design stops, to hold what was recorded since.
  let wasRunning = false;
  let ticks = 0;
  let seenDesign = null;  // The design last seen, whether the device is shown or not: its revision and its top
  let attempted = false;  // The kept choice was looked at for this appearance of the design: once each time it appears
  let restoring = false;
  let retryAt = 0;        // Not before this instant, after an attempt the application did not answer
  // What the application kept may arrive after the device was first shown: the choice is looked at again.
  prefs.onRestore(keptKey, () => { attempted = false; });
  setInterval(() => {
    const state = host.state;
    const top = state?.design?.top ?? null;
    // Another design, or none: the next look is at a design that appears. Followed while the device is hidden too, and
    // by the number the application gives each design it installs: a design that went and came back between two looks
    // is not taken for one that never left.
    const design = top === null ? null : `${state.design.revision ?? 0}:${top}`;
    if (design !== seenDesign) { seenDesign = design; attempted = false; }
    if (root.hidden || !root.isConnected) return;
    // A chip that is no FPGA has no design: the device gives its place back.
    if (state && state.environment !== "fpga") { host.leave?.(); return; }
    const watched = state?.design?.watched ?? 0;
    // A design that appears gets the choice the person made for it, whatever was carried over from the one before.
    if (top && !attempted && !restoring && performance.now() >= retryAt) {
      attempted = true;
      restoring = true;
      // An attempt that fails (the application did not answer) is made again, a little later, for the same design.
      restore().catch(() => { attempted = false; retryAt = performance.now() + 2000; }).finally(() => { restoring = false; draw(); });
    }
    if (!watched && !capture.signals.length) { draw(); return; }
    // What a trigger held is read until its window is whole: the capture goes on recording after the change, and the
    // page may have seen the change before what follows it was there.
    const reading = readUntil !== null && capture.cursor < readUntil;
    if (view.live || reading || (wasRunning && !state?.running) || watched !== capture.signals.length) poll(!view.live);
    // A view that looks back does not read what the design does meanwhile; it still sees, twice a second, that what
    // it shows is of another capture, and reads that one: the window of a trigger of the capture before is let go.
    else if (++ticks % 5 === 0) stale().then((other) => { if (other) { readUntil = null; poll(true); } }, () => {});
    wasRunning = Boolean(state?.running);
  }, 100);

  return {
    view,
    /** What a port is, as the chooser and the rows say it. */
    portSaid,
    /** What the chooser lists, and ticks: for the tests, which give it a design of their own. */
    choosing: {get listed() { return listed; }, set listed(value) { listed = value; }, get ticking() { return ticking; }, tickPorts, fill: fillChooser},
    /** Sets the view: `span` (seconds across the plot), `live`, `right` (seconds), `base` ("hex", "dec", "bin"). */
    set(values) {
      Object.assign(view, values);
      draw();
    },
    /** Watches these signals of the design, by their names with their path; resolves to those watched. The choice is kept for the design. */
    watch,
    /** Gives the design shown the choice kept for it; resolves to the signals then watched, or to null when nothing changed. */
    restore,
    /** The signals kept for a design, by the name of its top module. */
    kept: keptFor,
    /** The signals of the design and those watched: {signals: [{name, width, hidden}], watched: [names]}. */
    signals: async () => (listed = JSON.parse(await host.call("sf.design.signals"))),
    /** Reads all that was recorded since the last reading, and paints. */
    sync: async () => { await poll(true); paint(); },
    /** What is drawn: the name of each signal, its width, and its value at the right edge, as it is written. */
    lanes: () => capture.signals.map((signal) => ({name: signal.name, width: signal.width, value: written(bitsAt(signal, timeWindow()[1]))})),
    /** The changes held of a signal: {t: seconds[], v: bits[], before: bits, since: seconds}; nothing is known of it before `since`. */
    samples: (name) => capture.signals.find((signal) => signal.name === name) ?? {t: [], v: [], before: "", since: 0},
    /** The bits of a signal at an instant of the board, "" before it had a value. */
    bitsAt: (name, seconds) => { const signal = capture.signals.find((other) => other.name === name); return signal ? bitsAt(signal, seconds) : ""; },
    /** The instants of the cursors A and B, in seconds; null for one that is not put. */
    get cursors() { return [...view.cursors]; },
    /** Puts a cursor (0 for A, 1 for B) at an instant, or takes it away with null. */
    setCursor(index, seconds) { view.cursors[index ? 1 : 0] = seconds; draw(); },
    /** What the cursors read, as the bar says it. */
    get reading() { return reading(); },
    /**
     * Arms a trigger on a watched signal ("" for none): "rising", "falling", "change", or "equals" with the `value` the
     * signal is to take ("0x2A", "0b101010", "42"). The view is made live; resolves once the application has it.
     */
    trigger: (signal, edge = "rising", value = "") => setTrigger({signal, edge, value: String(value)}),
    /** The instant the trigger held the display on, or null. */
    get triggered() { return view.triggered; },
    get now() { return capture.now; },
    /** The number of the capture drawn: another one after a reset, another design or another choice of signals. */
    get epoch() { return capture.epoch; },
    openChooser,
    chooser,
    /** The instant written under a division of the plot, for a division of that many seconds. */
    stamp,
    vcd: () => host.call("sf.design.vcd"),
  };
};
