// What the page finds again at the next window: the theme, the sizes of the panels, the views chosen. The application
// keeps them in a file of its own (WebFront's preferences service), since the storage of a page follows the port of its
// address and the profile of each engine. The page reads its own storage first, as it always did, so that nothing waits
// for the connection; what the application kept arrives an instant later and is applied over it. What the page writes
// while it starts are its defaults, not choices: they are not sent and do not replace what was kept. A choice the person
// makes in that instant (the page then has a gesture of theirs) is theirs, and is kept. A page the application does not
// keep preferences for (a browser, the service) has its own storage only.
"use strict";

window.SiliconForgePrefs = (() => {
  const service = "webfront.services.preferences.";
  const restorers = new Map();  // key -> what applies a value that arrived from the application
  let remote = null;            // (name, ...values) => the service's answer, once the application keeps preferences
  const held = new Map();       // What was read or written here: the storage of the page may be unavailable
  const chosen = new Set();     // Keys the person changed before the application answered
  const read = (key) => {
    if (held.has(key)) return held.get(key);
    let text = null;
    try { text = localStorage.getItem(key); } catch { /* Storage may be unavailable */ }
    held.set(key, text);
    return text;
  };
  const write = (key, text) => {
    held.set(key, text);
    try { if (text === null) localStorage.removeItem(key); else localStorage.setItem(key, text); } catch { /* Storage may be unavailable */ }
  };
  /** Before the application answers: whether this change comes with a gesture of the person, and is no default of the start. */
  const choice = (key) => { if (!remote && navigator.userActivation?.isActive) chosen.add(key); };
  const send = (name, ...values) => { remote?.(name, ...values).catch((error) => console.warn(`preferences: ${error.message ?? error}`)); };

  const api = {
    /** The text kept under `key`, or null. */
    get: read,
    /** Keeps `text` under `key`, here and in the application. */
    set(key, text) {
      write(key, String(text));
      choice(key);
      send("set", key, String(text));
    },
    remove(key) {
      write(key, null);
      choice(key);
      send("remove", key);
    },
    /** `apply(text)` is called when the application kept another value under `key` than the page had at its start. */
    onRestore(key, apply) { restorers.set(key, apply); },
    /** Whether the application keeps the preferences, once `ready` is resolved. */
    get kept() { return remote !== null; },
    /** Resolved once what the application kept is applied, or once it is known to keep nothing. Never rejected. */
    ready: Promise.resolve(),
  };

  const bridge = globalThis.webFront;
  if (bridge?.ready) {
    // Once every script of the page has run: what applies a kept value is registered by then.
    const loaded = document.readyState === "loading" ? new Promise((resolve) => document.addEventListener("DOMContentLoaded", resolve, {once: true})) : Promise.resolve();
    api.ready = Promise.all([bridge.ready, loaded]).then(async () => {
      const call = (name, ...values) => bridge.cppFunction(service + name)(...values);
      const entries = [...await call("all")];
      // Every value first, then what applies them: applying one may write another (the devices shown set the mode of
      // the analyser), which must find the kept value and not a default. Nothing is sent until all are applied.
      const kept = entries.filter(([key]) => !chosen.has(key));
      const arrived = kept.filter(([key, text]) => read(key) !== text);
      for (const [key, text] of arrived) write(key, text);
      for (const [key, text] of arrived) {
        try { restorers.get(key)?.(text); } catch (error) { console.warn(`preferences: ${key}: ${error.message ?? error}`); }
      }
      for (const [key, text] of kept) if (!chosen.has(key)) write(key, text);
      remote = call;
      for (const key of chosen) { const text = read(key); if (text === null) send("remove", key); else send("set", key, text); }
      chosen.clear();
      // What this page has and the application never kept (the first window after it began to keep them) is given to it.
      const known = new Set(entries.map(([key]) => key));
      for (const [key, text] of held) if (text !== null && !known.has(key)) send("set", key, text);
    }).catch(() => { /* No preferences kept for this page: its own storage is all it has */ });
  }
  return api;
})();
