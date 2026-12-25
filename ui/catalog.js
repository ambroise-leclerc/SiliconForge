// The dock of the common parts (#124, docs/CIRCUIT-EDITOR.md): a floating bar at the bottom of the breadboard with a tile
// per type marked `common` in the catalog (siliconForge.catalog(), ADR 0013 decision 9), the types placed lately, and
// the button of the catalog (its palette comes with #125). A tile arms its part as a ghost under the pointer, through the
// ghost of the circuit editor (ui/circuit-editor.js): one mechanism for whatever is armed, pasted or placed.
"use strict";

window.SiliconForgeCatalog = (api, editor) => {
  const storage = {
    get(key, fallback) {
      try { return JSON.parse(window.SiliconForgePrefs.get(`siliconforge.dock.${key}`) ?? "null") ?? fallback; } catch { return fallback; }
    },
    set(key, value) {
      window.SiliconForgePrefs.set(`siliconforge.dock.${key}`, JSON.stringify(value));
    },
  };
  let catalog = null;                        // siliconForge.catalog(), once loaded
  let recents = storage.get("recents", []);  // The types placed lately, the latest first
  let armedTile = null;                      // The tile whose part is armed
  let arming = 0;                            // Counts the arms: only the last one marks its tile
  let board = null;
  const reducedMotion = () => window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;

  const dock = document.createElement("div");
  dock.className = "ce-dock ce-floating";
  dock.setAttribute("role", "toolbar");
  dock.setAttribute("aria-label", "Common parts");
  const commons = document.createElement("div");
  commons.className = "ce-dock-group";
  const separator = document.createElement("div");
  separator.className = "ce-dock-separator";
  separator.setAttribute("role", "separator");
  const recentGroup = document.createElement("div");
  recentGroup.className = "ce-dock-group";
  const catalogButton = document.createElement("button");
  catalogButton.type = "button";
  catalogButton.className = "ce-dock-catalog";
  catalogButton.innerHTML = '<svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><rect x="2.5" y="2.5" width="4.5" height="4.5" rx="1"/><rect x="9" y="2.5" width="4.5" height="4.5" rx="1"/><rect x="2.5" y="9" width="4.5" height="4.5" rx="1"/><rect x="9" y="9" width="4.5" height="4.5" rx="1"/></svg><span>Catalog</span><kbd>A</kbd>';
  catalogButton.setAttribute("aria-label", "Catalog, key A");
  catalogButton.title = "Browse the catalog of every part (A, Ctrl+K)";
  dock.append(commons, separator, recentGroup, catalogButton);
  const tooltip = document.createElement("div");
  tooltip.className = "ce-dock-tip ce-floating";
  tooltip.setAttribute("role", "tooltip");
  tooltip.id = `ce-dock-tip-${Math.random().toString(36).slice(2, 8)}`;
  tooltip.hidden = true;
  const bubble = document.createElement("div");
  bubble.className = "ce-dock-presets ce-floating";
  bubble.setAttribute("role", "menu");
  bubble.hidden = true;

  const entryOf = (type) => catalog?.types.find((entry) => entry.type === type);
  const commonTypes = () => (catalog?.types ?? []).filter((entry) => Number.isInteger(entry.catalog.common))
    .sort((a, b) => a.catalog.common - b.catalog.common);
  /** The variant last chosen for a type, the properties a tile places by default. */
  const variantOf = (type) => storage.get(`variant.${type}`, null);
  const footprints = () => Object.fromEntries((catalog?.types ?? []).map((entry) => [entry.type, entry.footprint]));

  // Arming -------------------------------------------------------------------------------------------------------
  const disarmTile = () => {
    armedTile?.classList.remove("armed");
    armedTile?.setAttribute("aria-pressed", "false");
    armedTile = null;
  };
  /** Arms the part of a tile (with a variant's properties): its ghost follows the pointer, a click places it. */
  const arm = async (type, tile, properties = variantOf(type)?.properties ?? {}, {dragged = false, sticky = true} = {}) => {
    const entry = entryOf(type);
    if (!entry) return;
    hideTip();
    const call = ++arming;
    if (type === "wire" && !dragged) {  // A click on the wire of the dock is the Wire tool; a drag carries a wire
      editor.disarm();
      disarmTile();
      editor.setTool?.("wire");
      return;
    }
    if (!entry.catalog.placement) return;
    disarmTile();
    editor.setTool?.("select");  // The ghost takes the keys and the clicks, not the Wire tool
    const placement = entry.catalog.placement;
    const fragment = type === "wire"
      ? {siliconforge: "circuit-fragment", components: [], wires: [{from: placement.from, to: placement.to, ...(properties.color ? {color: properties.color} : {})}]}
      : {siliconforge: "circuit-fragment", components: [{type, at: {...placement}, properties: {...properties}}], wires: []};
    await editor.arm(fragment,
                     {sticky, footprints: footprints(), onPlaced: () => note(type), onDisarm: disarmTile});
    if (call !== arming || !editor.armed) return;  // Another tile, or the Wire tool, came meanwhile
    armedTile = tile ?? null;
    armedTile?.classList.add("armed");
    armedTile?.setAttribute("aria-pressed", "true");
  };

  /** A type placed (from the dock or by any edit): it goes first among the recents, unless it is a common one. */
  const note = (type) => {
    if (!entryOf(type) || Number.isInteger(entryOf(type)?.catalog.common)) return;
    recents = [type, ...recents.filter((other) => other !== type)].slice(0, 3);
    storage.set("recents", recents);
    palette?.setRecents(recents);
    renderRecents();
  };

  // Tiles --------------------------------------------------------------------------------------------------------
  let tipTimer = 0;
  const hideTip = () => { clearTimeout(tipTimer); tooltip.hidden = true; };
  const showTip = (tile, entry, key) => {
    clearTimeout(tipTimer);
    tipTimer = setTimeout(() => {
      tooltip.replaceChildren();
      const name = document.createElement("strong");
      name.textContent = entry.name;
      const description = document.createElement("span");
      description.textContent = entry.description.split(/(?<=\.)\s/)[0] || "";
      tooltip.append(name, description);
      if (key) {
        const shortcut = document.createElement("kbd");
        shortcut.textContent = key;
        tooltip.append(shortcut);
      }
      tooltip.hidden = false;
      const host = board.container.getBoundingClientRect(), box = tile.getBoundingClientRect();
      tooltip.style.left = `${box.left + box.width / 2 - host.left}px`;
      tooltip.style.top = `${box.top - host.top - 8}px`;
    }, 400);
  };
  /**
   * Draws the live thumbnail of a type in a tile; lit (a LED glows) while the tile is hovered. It lives in a shadow root
   * with the style sheet of the page: the parts it draws are not parts of the board for whoever looks for them there.
   */
  const thumbnail = async (tile, entry, lit) => {
    const preview = await window.SiliconForge.components.preview(entry.type, variantOf(entry.type)?.properties ?? {}, lit ? {state: {brightness: 1}} : {});
    preview.classList.add("ce-dock-thumb");
    preview.removeAttribute("width");
    preview.removeAttribute("height");
    let host = tile.querySelector(".ce-dock-thumb-host");
    if (!host) {
      host = document.createElement("span");
      host.className = "ce-dock-thumb-host";
      const root = host.attachShadow({mode: "open"});
      const sheet = document.createElement("link");
      sheet.rel = "stylesheet";
      sheet.href = "style.css";
      const fit = document.createElement("style");
      fit.textContent = ".ce-dock-thumb { width: 36px; height: 36px; display: block; }";
      root.append(sheet, fit);
      tile.prepend(host);
    }
    host.shadowRoot.querySelector(".ce-dock-thumb")?.remove();
    host.shadowRoot.append(preview);
  };
  const tileFor = (entry, key) => {
    const tile = document.createElement("button");
    tile.type = "button";
    tile.className = "ce-dock-tile";
    tile.dataset.type = entry.type;
    tile.tabIndex = -1;
    tile.setAttribute("aria-label", key ? `${entry.name}, key ${key}` : entry.name);
    tile.setAttribute("aria-pressed", "false");
    tile.setAttribute("aria-describedby", tooltip.id);
    if (key) {
      const label = document.createElement("span");
      label.className = "ce-dock-key";
      label.textContent = key;
      tile.append(label);
    }
    thumbnail(tile, entry, false).catch(() => {});
    tile.addEventListener("pointerenter", () => { showTip(tile, entry, key); thumbnail(tile, entry, true).catch(() => {}); });
    tile.addEventListener("pointerleave", () => { hideTip(); thumbnail(tile, entry, false).catch(() => {}); });
    tile.addEventListener("contextmenu", (event) => { event.preventDefault(); openPresets(tile, entry); });
    // A click arms; a long press (350 ms) opens the variants; a drag from the tile carries the ghost to the board.
    tile.addEventListener("pointerdown", (event) => {
      if (event.button !== 0) return;
      const start = {x: event.clientX, y: event.clientY};
      let dragging = false;
      const long = setTimeout(() => { stop(); openPresets(tile, entry); }, 350);
      let armed = null;  // The arming of the drag: the ghost loads its module before it can follow or be placed
      const move = (e) => {
        if (!dragging && Math.hypot(e.clientX - start.x, e.clientY - start.y) >= 4) {
          dragging = true;
          clearTimeout(long);
          armed = arm(entry.type, tile, undefined, {dragged: true}).catch(() => {});
        }
        if (dragging) armed.then(() => fade(editor.hoverAt(e.clientX, e.clientY) && e.clientY > dock.getBoundingClientRect().top - 24));
      };
      const up = (e) => {
        stop();
        if (dragging) {
          armed.then(() => {
            fade(false);
            if (editor.hoverAt(e.clientX, e.clientY)) editor.placeArmed(false).catch(() => {});
            else editor.disarm();
          });
        } else if (!bubble.contains(e.target)) arm(entry.type, tile).catch(() => {});
      };
      const stop = () => {
        clearTimeout(long);
        document.removeEventListener("pointermove", move);
        document.removeEventListener("pointerup", up, true);
      };
      document.addEventListener("pointermove", move);
      document.addEventListener("pointerup", up, true);
    });
    tile.addEventListener("keydown", (event) => {
      if (event.key !== "Enter" && event.key !== " ") return;
      event.preventDefault();
      event.stopPropagation();
      // Armed from the keyboard: the board takes the keys, its arrows move the ghost and Enter places it.
      arm(entry.type, tile).then(() => board?.svg.focus({preventScroll: true})).catch(() => {});
    });
    return tile;
  };
  const renderCommons = () => {
    commons.replaceChildren(...commonTypes().map((entry, index) => tileFor(entry, index < 9 ? String(index + 1) : "")));
    rove();
  };
  const renderRecents = () => {
    const shown = recents.map(entryOf).filter((entry) => entry && !Number.isInteger(entry.catalog.common));
    recentGroup.replaceChildren(...shown.map((entry) => tileFor(entry, "")));
    separator.hidden = !shown.length;
    rove();
  };
  /** One stop of Tab for the whole toolbar; the arrows go from tile to tile. */
  const items = () => [...dock.querySelectorAll(".ce-dock-tile, .ce-dock-catalog:not(:disabled)")];
  const rove = (current = items()[0]) => { for (const item of items()) item.tabIndex = item === current ? 0 : -1; };
  dock.addEventListener("keydown", (event) => {
    const step = {ArrowLeft: -1, ArrowRight: 1, Home: -Infinity, End: Infinity}[event.key];
    if (step === undefined) return;
    event.preventDefault();
    event.stopPropagation();
    const list = items();
    const at = list.indexOf(document.activeElement);
    const next = list[Math.max(0, Math.min(list.length - 1, Number.isFinite(step) ? at + step : step < 0 ? 0 : list.length - 1))];
    rove(next);
    next?.focus();
  });

  // Variants -----------------------------------------------------------------------------------------------------
  const openPresets = (tile, entry) => {
    const presets = entry.catalog.presets ?? [];
    if (!presets.length) return;
    hideTip();
    bubble.replaceChildren();
    for (const preset of presets) {
      const choice = document.createElement("button");
      choice.type = "button";
      choice.setAttribute("role", "menuitem");
      choice.textContent = preset.label;
      choice.addEventListener("click", (event) => {
        event.stopPropagation();
        storage.set(`variant.${entry.type}`, preset);  // The tile places it by default from now on, for this person
        bubble.hidden = true;
        thumbnail(tile, entry, false).catch(() => {});
        arm(entry.type, tile, preset.properties).catch(() => {});
      });
      bubble.append(choice);
    }
    bubble.hidden = false;
    const host = board.container.getBoundingClientRect(), box = tile.getBoundingClientRect();
    bubble.style.left = `${box.left + box.width / 2 - host.left}px`;
    bubble.style.top = `${box.top - host.top - 8}px`;
    bubble.querySelector("button")?.focus();
  };
  document.addEventListener("pointerdown", (event) => { if (!bubble.hidden && !bubble.contains(event.target)) bubble.hidden = true; }, true);
  bubble.addEventListener("keydown", (event) => { if (event.key === "Escape") { event.stopPropagation(); bubble.hidden = true; } });

  // The dock steps aside while a part is dragged under it, not to hide the holes of the bottom rows.
  const fade = (hidden) => dock.classList.toggle("ce-dock-hidden", hidden);
  document.addEventListener("pointermove", (event) => {
    if (!board || !editor.dragging) { if (dock.classList.contains("ce-dock-hidden") && !editor.dragging) fade(false); return; }
    const box = dock.getBoundingClientRect();
    fade(event.clientX >= box.left - 24 && event.clientX <= box.right + 24 && event.clientY >= box.top - 24);
  });

  // 1 to 9 arm the common parts, read on event.code: an AZERTY keyboard does not need Shift for the digits.
  const typing = (event) => event.target.closest?.("input, textarea, select, [contenteditable], .terminal, .editor, .cm-editor, .xterm");
  document.addEventListener("keydown", (event) => {
    if (!board?.svg.isConnected || typing(event) || event.ctrlKey || event.metaKey || event.altKey) return;
    const digit = /^(?:Digit|Numpad)([1-9])$/.exec(event.code);
    if (!digit) return;
    const focus = document.activeElement;
    if (focus && focus !== document.body && !board.container.contains(focus) && focus.matches?.("button, a[href], [role=tab], [tabindex]:not([tabindex='-1'])")) return;
    const entry = commonTypes()[Number(digit[1]) - 1];
    if (!entry) return;
    event.preventDefault();
    arm(entry.type, commons.querySelector(`[data-type="${CSS.escape(entry.type)}"]`)).catch(() => {});
  });

  // The palette of the catalog (#125, ui/palette.js): the button of the dock, A and Ctrl+K open it. What it chooses is armed
  // as a tile arms it, and goes to the recents.
  const palette = window.SiliconForgePalette({
    api, typing, board: () => board,
    arm: (type, properties, {several = false, dragged = false} = {}) =>
      // No properties chosen: the variant last used for this type applies, as when its tile is clicked.
      arm(type, dock.querySelector(`.ce-dock-tile[data-type="${CSS.escape(type)}"]`), properties && Object.keys(properties).length ? properties : undefined,
          {dragged, sticky: several || dragged}).then(() => {  // It goes to the recents when it is placed (onPlaced), not when it is chosen
        if (!dragged) board?.svg.focus({preventScroll: true});
      }),
  });
  palette.setRecents(recents);
  // The recents the application kept from the last window arrive after the dock is drawn.
  window.SiliconForgePrefs.onRestore("siliconforge.dock.recents", () => {
    recents = storage.get("recents", []);
    if (catalog) renderRecents();
    palette.setRecents(recents);
  });
  catalogButton.addEventListener("click", () => { palette.open(); });

  const load = async () => {
    catalog = await api.catalog();
    renderCommons();
    renderRecents();
  };
  const ready = load().catch((error) => console.warn(`The dock has no catalog: ${error.message ?? error}`));

  return {
    /** Shows the dock over a new drawing of the board. */
    attach(next) {
      board = next;
      if (!board.svg.hasAttribute("tabindex")) board.svg.setAttribute("tabindex", "-1");
      for (const element of [dock, tooltip, bubble]) board.container.append(element);
    },
    /** Tells the dock of an edit: the types it adds go to the recents. */
    noteOperation(operation) {
      const visit = (op) => {
        if (op?.op === "add") note(op.type);
        if (op?.op === "batch") for (const inner of op.operations ?? []) visit(inner);
      };
      ready.then(() => visit(operation));
    },
    /** Arms a type as its tile does (`properties`: a variant). */
    arm: async (type, properties) => { await ready; return arm(type, dock.querySelector(`.ce-dock-tile[data-type="${CSS.escape(type)}"]`), properties); },
    get element() { return dock; },
    /** The palette of the whole catalog (ui/palette.js): `open()`, `close()`, `search(text)`, `choose(type, properties)`. */
    get palette() { return palette; },
    get ready() { return ready; },
    /** The types of the tiles: the common ones in order, then the recent ones. */
    get tiles() { return [...dock.querySelectorAll(".ce-dock-tile")].map((tile) => tile.dataset.type); },
    get recents() { return [...recents]; },
    get armed() { return armedTile?.dataset.type ?? null; },
  };
};
