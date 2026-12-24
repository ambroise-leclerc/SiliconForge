// What the page finds again at the next window: the theme, the sizes of the panels, the views chosen. The application
// keeps them in a file of its own (WebFront's preferences service), since the storage of a page follows the port of its
// address and the profile of each engine. The page reads its own storage first, as it always did, so that nothing waits
// for the connection; what the application kept arrives an instant later and is applied over it. A page the application
// does not keep preferences for (a browser, the service) has its own storage only.
"use strict";

window.SiliconForgePrefs = (() => {
  const service = "webfront.services.preferences.";
  const restorers = new Map();  // key -> what applies a value that arrived from the application
  const changed = new Set();    // Keys the person changed before the application answered: theirs are the newer
  let remote = null;            // (name, ...values) => the service's answer, once the application keeps preferences
  const read = (key) => { try { return localStorage.getItem(key); } catch { return null; } };
  const write = (key, text) => {
    try { if (text === null) localStorage.removeItem(key); else localStorage.setItem(key, text); } catch { /* Storage may be unavailable */ }
  };
  const send = (name, ...values) => { remote?.(name, ...values).catch((error) => console.warn(`preferences: ${error.message ?? error}`)); };

  const api = {
    /** The text kept under `key`, or null. */
    get: read,
    /** Keeps `text` under `key`, here and in the application. */
    set(key, text) {
      write(key, String(text));
      if (remote) send("set", key, String(text)); else changed.add(key);
    },
    remove(key) {
      write(key, null);
      if (remote) send("remove", key); else changed.add(key);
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
    api.ready = bridge.ready.then(async () => {
      const call = (name, ...values) => bridge.cppFunction(service + name)(...values);
      const entries = [...await call("all")];
      remote = call;
      for (const key of changed) { const text = read(key); if (text === null) send("remove", key); else send("set", key, text); }
      for (const [key, text] of entries) {
        if (changed.has(key) || read(key) === text) continue;
        write(key, text);
        try { restorers.get(key)?.(text); } catch (error) { console.warn(`preferences: ${key}: ${error.message ?? error}`); }
      }
      changed.clear();
    }).catch(() => { /* No preferences kept for this page: its own storage is all it has */ });
  }
  return api;
})();
