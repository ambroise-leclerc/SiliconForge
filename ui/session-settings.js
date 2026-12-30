// The settings of the page that the session of the service keeps (ADR 0012, decision 6): the instruments, the devices
// shown and the pins driven from the page. They come back to the page that opens the session, from the emulation
// still running or from its directory, and every change is handed to the session within a second. Taken out of the
// root of the page (#310).

/**
 * The settings of the page and their keeping. The page gives what they are read from and applied to:
 * - `call(name, ...args)` calls the application;
 * - `state()` is the last frame, `board()` the revisions of the board that is drawn ("chip:circuit");
 * - `instruments()` and `devices()` are the instruments and the devices of the bench, `forced` the pins driven from
 *   the page (name -> 0 or 1), `setPin(name, level)` drives one;
 * - `main()` says whether this window hands the settings to the session: the main window alone does, the window of a
 *   view would hand its own, which are not those of the board;
 * - `detached()` gives the settings the window of the detached instruments told, null when they are not detached: what
 *   that window has is what the main window hands for it.
 */
export const createSessionSettings = ({call, state, board, instruments, devices, forced, setPin, main, detached}) => {
  const $ = (id) => document.getElementById(id);
  let sent = null;     // The settings the session has, as JSON text; null until they came back.
  let session = null;  // What the session gave back (sf.session.restore): {origin, warnings}

  /** What the page hands to the session: pins are named, since their indexes belong to the chip. */
  function page() {
    const pins = state()?.pins ?? [];
    const name = (index) => pins[index]?.name ?? null;
    const view = instruments().view;
    return {
      instruments: {
        mode: view.mode, span: view.span, auto: view.auto, channels: view.channels.map(name).filter(Boolean),
        trigger: {source: name(view.trigger.source), rising: view.trigger.rising, single: view.trigger.single},
        uart: {source: name(view.uart.source), baud: view.uart.baud},
      },
      // The analyser shown is the mode of the instrument, which the bar follows only on the next frame.
      devices: devices().visible.map((device) => (device === "logic" || device === "scope" ? view.mode : device)),
      probes: Object.fromEntries(forced),
    };
  }

  /** Gives back settings saved by a page of the session; what no longer fits the chip or the circuit is left out. */
  function apply(saved) {
    const pins = state()?.pins ?? [];
    const index = (name) => pins.findIndex((pin) => pin.name === name);
    // The devices first: showing the analyser or the oscilloscope sets the mode of the instrument.
    if (Array.isArray(saved.devices)) {
      try { devices().show(saved.devices); } catch (error) { console.warn(error.message); }
    }
    const kept = saved.instruments;
    if (kept && typeof kept === "object") {
      const channels = (Array.isArray(kept.channels) ? kept.channels : []).map(index).filter((i) => i >= 0).sort((a, b) => a - b);
      instruments().set({
        mode: kept.mode === "scope" ? "scope" : "logic",
        span: Number.isFinite(kept.span) && kept.span > 0 ? kept.span : instruments().view.span,
        auto: kept.auto !== false, channels, live: true, triggered: null,
        trigger: {source: kept.trigger?.source ? index(kept.trigger.source) : -1, rising: kept.trigger?.rising !== false, single: Boolean(kept.trigger?.single)},
        uart: {source: kept.uart?.source ? index(kept.uart.source) : -1, baud: Number(kept.uart?.baud) || 0},
      });
    }
    // The cursors a window hands with its panel: instants of the capture, or none.
    if (Array.isArray(saved.cursors) && saved.cursors.length === 2 && saved.cursors.every((time) => time === null || Number.isFinite(time))) {
      instruments().set({cursors: [...saved.cursors]});
    }
    for (const [name, level] of Object.entries(saved.probes ?? {})) {
      if ((level !== 0 && level !== 1) || index(name) < 0) continue;
      forced.set(name, level);
      setPin(name, level).catch(() => forced.delete(name));
    }
  }

  /**
   * Takes the settings back from the session, then hands every change to it within a second. The session of the
   * service keeps the settings of its pages: they come back to the page that opens it.
   */
  async function keep() {
    const restored = JSON.parse(await call("sf.session.restore"));
    // The board must be built for the settings to find their pins (a new board also forgets the probes).
    const built = () => { const frame = state(); return frame && board() === `${frame.chipRevision}:${frame.circuitRevision}`; };
    for (let wait = 0; wait < 200 && !built(); ++wait) await new Promise((resolve) => setTimeout(resolve, 50));
    if (restored.page && typeof restored.page === "object") apply(restored.page);
    // The speed of the session, which may be one it saved, and none of the usual ones.
    const speed = state()?.speed;
    if (speed !== undefined) {
      const select = $("speed");
      let option = [...select.options].find((entry) => Number(entry.value) === speed);
      if (!option) {
        option = new Option(speed === 0 ? "max" : `×${speed}`, String(speed));
        select.add(option, [...select.options].find((entry) => Number(entry.value) > speed || Number(entry.value) === 0) ?? null);
      }
      option.selected = true;
    }
    showRestored(restored);
    sent = JSON.stringify(restored.page ?? null);
    session = {origin: restored.origin, warnings: restored.warnings ?? []};
    setInterval(() => save().catch((error) => console.warn(error.message ?? error)), 1000);
  }

  /** Hands the settings of the page to the session, when they are not those it has. */
  async function save() {
    if (sent === null) return;
    if (!main()) return;
    const mine = page();
    const theirs = detached();
    const text = JSON.stringify(theirs ? {...mine, instruments: theirs.instruments, devices: theirs.devices} : mine);
    if (text === sent) return;
    const previous = sent;
    sent = text;
    try {
      await call("sf.session.save", text);
    } catch (error) {
      if (sent === text) sent = previous;  // Tried again with the next change, or the next second.
      throw error;
    }
  }

  /** Says that the session was started again from what it saved, and what could not be read back. */
  function showRestored(restored) {
    const warnings = restored.warnings ?? [];
    if (restored.origin !== "disk" && !warnings.length) return;
    $("session-restored-message").textContent = restored.origin === "disk"
      ? "This session was opened again from what it saved: the microcontroller started again from a reset." : "";
    $("session-restored-warnings").replaceChildren(...warnings.map((warning) => {
      const item = document.createElement("li");
      item.textContent = warning;
      return item;
    }));
    $("session-restored").dataset.warnings = String(warnings.length);
    $("session-restored").hidden = false;
    $("session-restored-close").onclick = () => { $("session-restored").hidden = true; };
  }

  return {
    page, apply, keep, save,
    /** What the session gave back once its settings are here: {origin, warnings}; null before, and on the workstation. */
    get session() { return session; },
  };
};
