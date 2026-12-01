// Circuit editor: selection, moves and deletion on the breadboard view (ADR 0013, docs/CIRCUIT-EDITOR.md).
//
// The page never writes the circuit: every gesture ends in an edit operation sent to the C++ (siliconForge.circuitEditor
// .edit), which validates it, rebuilds the electrical model without stopping the chip and serves the new circuit. The
// breadboard view (ui/breadboard.js) then draws again only what changed. The editor predicts the validity of a gesture
// to guide the hand (holes lit in green or red); the verdict of the C++ prevails, and a refusal puts the part back.
"use strict";

window.SiliconForgeCircuitEditor = (api) => {
  const chipId = ":chip";  // The chip in a selection, which no part id can be: it is selected, moved, never deleted.
  let board = null;       // The board drawn now (ui/breadboard.js), replaced when the view is built again
  let selection = [];     // Ids of the selected parts
  let gesture = null;     // The drag in progress
  let flashNext = false;  // After an undo or a redo, what changed blinks once
  let lastHint = "";
  let undoToast = null;   // The message of the last deletion, whose Undo button takes it back
  let clipboard = null;   // The fragment copied in this page (Ctrl+C), kept from one circuit to the next
  let systemHolds = true; // Whether the last copy reached the system clipboard
  let arming = 0;         // Counts the calls of arm and disarm: a ghost still loading its modules is dropped by a later one
  let ghost = null;       // A fragment armed under the pointer (Ctrl+V, the dock): {fragment, layer, holes, valid, sticky}
  let hover = null;       // Where the pointer is on the board ({x, y} in board units), null when it is elsewhere
  let drawnRevision = -1; // The circuit revision the board shows
  const drawnWaiters = new Set();
  /** Resolves once the board shows circuit revision `revision` (or after two seconds): the next gesture starts from it. */
  const drawnAt = (revision) => drawnRevision >= revision ? Promise.resolve() : new Promise((resolve) => {
    const waiter = {revision, resolve};
    drawnWaiters.add(waiter);
    setTimeout(() => { drawnWaiters.delete(waiter); resolve(); }, 2000);
  });
  const drawn = (revision) => {
    if (revision === undefined) return;
    drawnRevision = revision;
    for (const waiter of [...drawnWaiters]) if (waiter.revision <= revision) { drawnWaiters.delete(waiter); waiter.resolve(); }
  };

  const reducedMotion = () => window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;
  const icons = {
    undo: '<path d="M5.5 3.5 2.5 6.5l3 3"/><path d="M2.5 6.5h7a4 4 0 0 1 0 8h-3"/>',
    redo: '<path d="m10.5 3.5 3 3-3 3"/><path d="M13.5 6.5h-7a4 4 0 0 0 0 8h3"/>',
    duplicate: '<rect x="5.5" y="5.5" width="8" height="8" rx="1.5"/><path d="M10.5 3.5v-1h-8v8h1"/>',
    delete: '<path d="M2.5 4.5h11"/><path d="M6 4.5V3h4v1.5"/><path d="M4 4.5l.8 9h6.4l.8-9"/>',
  };
  const icon = (name) => `<svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true">${icons[name]}</svg>`;
  const button = (name, label, onClick) => {
    const element = document.createElement("button");
    element.type = "button";
    element.className = "ce-icon";
    element.innerHTML = icon(name);
    element.title = label;
    element.setAttribute("aria-label", label);
    element.addEventListener("click", (event) => { event.stopPropagation(); onClick(); });
    return element;
  };

  // Floating elements over the board: undo and redo, the pill of the selection, the messages, the live region ----------
  const tools = document.createElement("div");
  tools.className = "ce-history ce-floating";
  const undoButton = button("undo", "Undo (Ctrl+Z)", () => undo());
  const redoButton = button("redo", "Redo (Ctrl+Shift+Z)", () => redo());
  tools.append(undoButton, redoButton);
  const pill = document.createElement("div");
  pill.className = "ce-pill ce-floating";
  pill.hidden = true;
  const pillLimits = document.createElement("span");
  pillLimits.className = "bb-limits";
  const pillId = document.createElement("span");
  pillId.className = "ce-pill-id";
  const duplicateButton = button("duplicate", "Duplicate (Ctrl+D)", () => duplicate());
  const deleteButton = button("delete", "Delete (Del)", () => removeSelection());
  pill.append(pillLimits, pillId, duplicateButton, deleteButton);
  const live = document.createElement("div");
  live.className = "visually-hidden";
  live.setAttribute("aria-live", "polite");
  live.setAttribute("role", "status");
  const help = document.createElement("div");
  help.className = "ce-help";
  const announce = (text) => { live.textContent = ""; requestAnimationFrame(() => { live.textContent = text; }); };

  /** A message that fades away: at the point of a gesture (a refusal), or at the bottom centre (a deletion, with Undo). */
  const toast = (text, {at = null, undoable = false, duration = 4000} = {}) => {
    if (!board) return null;
    const message = document.createElement("div");
    message.className = `ce-toast ce-floating${at ? " ce-toast-at" : ""}`;
    // Not a live region itself: what it says is announced once, by the region of the editor (announce).
    const words = document.createElement("span");
    words.textContent = text;
    message.append(words);
    if (undoable) {
      const link = document.createElement("button");
      link.type = "button";
      link.className = "link";
      link.textContent = "Undo";
      link.addEventListener("click", () => { message.remove(); undo(); });
      message.append(" · ", link);
    }
    const host = board.container;
    if (at) {
      const box = host.getBoundingClientRect();
      message.style.left = `${at.x - box.left}px`;
      message.style.top = `${at.y - box.top}px`;
    }
    host.append(message);
    setTimeout(() => message.remove(), duration);
    return message;
  };

  // Selection ------------------------------------------------------------------------------------------------------
  const layerOf = (id) => (id === chipId ? board?.chip.layer : board?.entry(id)?.layer);
  const exists = (id) => id === chipId ? Boolean(board?.circuit) : Boolean(board?.entry(id));
  const showSelection = () => {
    if (!board) return;
    for (const layer of board.svg.querySelectorAll(".bb-selected")) layer.classList.remove("bb-selected");
    board.overlay.replaceChildren();
    pill.hidden = true;
    for (const id of selection) layerOf(id)?.classList.add("bb-selected");
    if (selection.length > 1) {
      // A group: each member outlined, a dashed frame around them all, the pill counts them.
      const box = unionBox(selection);
      if (!box) return;
      board.el("rect", {x: box.x - 6, y: box.y - 6, width: box.width + 12, height: box.height + 12, rx: 6, class: "ce-group-frame"}, board.overlay);
      pillLimits.textContent = `${selection.length} components`;
      pillId.textContent = "";
      deleteButton.disabled = selection.every((id) => id === chipId);
      duplicateButton.disabled = false;
      placePill();
      return;
    }
    if (selection.length !== 1) return;
    const id = selection[0];
    const entry = id === chipId ? null : board.entry(id);
    const holes = gesture?.preview ?? entry?.component.at;
    if (entry && Object.keys(holes).length === 2 && entry.footprint) {
      for (const [terminal, spec] of Object.entries(holes)) {
        const {x, y} = board.hole(spec);
        const handle = board.el("rect", {x: x - 4, y: y - 4, width: 8, height: 8, rx: 1.5, class: "bb-handle", "data-terminal": terminal}, board.overlay);
        board.el("title", {}, handle, `${id} ${terminal}: ${spec}. Drag to move this end only.`);
      }
    }
    pillLimits.textContent = entry ? board.limits(entry, holes) : `${board.circuit?.chip?.mcu ?? "Chip"}`.replace(/^./, (c) => c.toUpperCase());
    pillId.textContent = entry ? id : `column ${board.circuit?.chip.column}`;
    deleteButton.disabled = id === chipId;
    duplicateButton.disabled = id === chipId;
    placePill();
  };
  /** The box around parts, in board units; null when none is drawn. */
  const unionBox = (ids) => {
    let box = null;
    for (const id of ids) {
      let part;
      try { part = layerOf(id)?.getBBox(); } catch { part = null; }
      if (!part || (!part.width && !part.height)) continue;
      if (!box) { box = {x: part.x, y: part.y, right: part.x + part.width, bottom: part.y + part.height}; continue; }
      box.x = Math.min(box.x, part.x); box.y = Math.min(box.y, part.y);
      box.right = Math.max(box.right, part.x + part.width); box.bottom = Math.max(box.bottom, part.y + part.height);
    }
    return box && {x: box.x, y: box.y, width: box.right - box.x, height: box.bottom - box.y};
  };
  const placePill = () => {
    const layer = selection.length > 1 ? board?.overlay.querySelector(".ce-group-frame") : layerOf(selection[0]);
    if (!layer || !board) return;
    let box;
    try { box = layer.getBoundingClientRect(); } catch { return; }
    if (!box.width && !box.height) return;
    const host = board.container.getBoundingClientRect();
    pill.hidden = false;
    pill.style.left = `${box.left + box.width / 2 - host.left}px`;
    pill.style.top = `${box.top - host.top - 8}px`;
  };
  /**
   * One stop for the board in the order of Tab (a roving tabindex): the selected part, else the first one. Tab and
   * Shift+Tab then go from part to part, and out of the board after the last one.
   */
  const rove = () => {
    if (!board) return;
    const current = layerOf(selection[0]) ?? board.svg.querySelector("[data-id], .bb-chip");
    for (const element of board.svg.querySelectorAll("[data-id], .bb-chip")) element.setAttribute("tabindex", element === current ? "0" : "-1");
  };
  const select = (ids, {focus = false} = {}) => {
    const wanted = [...new Set(Array.isArray(ids) ? ids : ids ? [ids] : [])].filter((id) => exists(id));
    const changed = wanted.join() !== selection.join();
    selection = wanted;
    showSelection();
    rove();
    if (focus && selection.length === 1) layerOf(selection[0])?.focus?.({preventScroll: true});
    if (changed) setHelp();
    return selection;
  };
  const setHelp = (text) => {
    const next = text ?? (selection.includes(chipId) ? "Drag the chip, or use the arrows, to slide it · The chip cannot be deleted"
      : selection.length > 1 ? "Drag a member to move the group · Ctrl+D to duplicate · Shift+R to rotate · Del to delete"
      : selection.length ? "Drag to move · Arrows move by one hole · Shift+R to rotate · Del to delete · Esc to deselect"
      : "Click a part to select it · Drag it to move it · Drag on the board to select several");
    if (next === lastHint) return;
    lastHint = next;
    help.textContent = next;
  };

  /** Parts in reading order: from left to right, then from top to bottom. */
  const readingOrder = () => {
    if (!board) return [];
    const boxes = [];
    for (const entry of board.entries()) {
      try { const box = entry.layer.getBBox(); boxes.push({id: entry.component.id, x: box.x, y: box.y}); } catch { /* Not rendered */ }
    }
    try { const box = board.chip.layer.getBBox(); boxes.push({id: chipId, x: box.x, y: box.y}); } catch { /* Not rendered */ }
    return boxes.sort((a, b) => a.x - b.x || a.y - b.y).map((box) => box.id);
  };

  // Edits ----------------------------------------------------------------------------------------------------------
  /** Says why the C++ refused an edit, in the words of a person: "Hole e6 is taken by r-d13." */
  const reason = (error) => {
    const message = String(error?.message ?? error).replace(/^[^:]*: /, "");
    const used = /Hole already used: (\S+)/.exec(message);
    if (used) {
      const owner = board?.taken.get(used[1]);
      return `Hole ${used[1]} is taken${owner && owner !== chipId ? ` by ${owner}` : owner === chipId ? " by the chip" : ""}. Drop on a free hole.`;
    }
    return message.endsWith(".") ? message : `${message}.`;
  };
  /** Sends an edit, and resolves once the board shows its result: a quick next gesture works on what is drawn. */
  const edit = async (operation) => {
    const result = await api.circuitEditor.edit(operation);
    await drawnAt(result.revision);
    return result;
  };
  const undo = async () => {
    if (!api.circuitEditor.canUndo) return;
    flashNext = true;
    await drawnAt((await api.circuitEditor.undo()).revision);
    announce("Undone");
  };
  const redo = async () => {
    if (!api.circuitEditor.canRedo) return;
    flashNext = true;
    await drawnAt((await api.circuitEditor.redo()).revision);
    announce("Redone");
  };
  const remove = async (ids) => {
    const parts = (Array.isArray(ids) ? ids : [ids]).filter((id) => id !== chipId);
    if (!parts.length) return;
    for (const id of parts) layerOf(id)?.classList.add("ce-removing");
    await new Promise((resolve) => setTimeout(resolve, reducedMotion() ? 0 : 140));
    try {
      await edit({op: "remove", ids: parts});
    } catch (error) {
      for (const id of parts) layerOf(id)?.classList.remove("ce-removing");
      announce(reason(error));
      throw error;
    }
    selection = selection.filter((id) => !parts.includes(id));
    const text = `Deleted ${parts.join(", ")}`;
    undoToast?.remove();
    // Its Undo takes back this deletion only: the message goes as soon as the circuit changes again.
    undoToast = toast(text, {undoable: true, duration: 5000});
    if (undoToast) undoToast.revision = drawnRevision;
    announce(text);
  };
  const removeSelection = () => {
    if (selection.every((id) => id === chipId)) { setHelp("The chip cannot be deleted"); announce("The chip cannot be deleted"); return; }
    remove(selection).catch(() => {});
  };

  /** Sends a move; a refusal puts the part back and says why, at the point of the gesture. */
  const commitMove = async (id, operation, {at = null, layer = null, settle = null} = {}) => {
    if (layer && !reducedMotion()) {
      layer.classList.add("ce-dropped");
      setTimeout(() => layer.classList.remove("ce-dropped"), 140);
    }
    try {
      await edit(operation);
      announce(operation.op === "setChip" ? `Chip moved to column ${operation.column}` : operation.op === "batch" ? `${id} moved` : `${id} moved to ${Object.values(operation.holes).join(", ")}`);
    } catch (error) {
      settle?.();
      const text = reason(error);
      if (at) toast(text, {at});
      announce(`${id} not moved: ${text}`);
    }
  };

  // Gestures -------------------------------------------------------------------------------------------------------
  const interactive = (entry) => Object.values(entry.component.state ?? {}).some((state) => state.interactive);
  /** Holes of `origin` moved by `dr` rows and `dc` columns, or null when one leaves the board. */
  const translate = (origin, dr, dc) => {
    const holes = {};
    for (const [terminal, spec] of Object.entries(origin)) {
      const where = board.parse(spec);
      const row = where && board.rows[board.rows.indexOf(where.row) + dr];
      if (!row || where.column + dc < 1 || where.column + dc > board.columns) return null;
      holes[terminal] = board.format({row, column: where.column + dc});
    }
    return holes;
  };
  /** Lights the holes parts would take: green where they may go, red with a cross where they may not. */
  const lightHoles = (good, bad = []) => {
    const layer = board.overlay.querySelector(".ce-targets") ?? board.el("g", {class: "ce-targets"}, board.overlay);
    layer.replaceChildren();
    const refused = new Set(bad);
    for (const spec of new Set([...good, ...bad])) {
      const where = board.parse(spec);
      if (!where || !board.exists(where)) continue;
      const {x, y} = board.hole(spec);
      const invalid = refused.has(spec);
      board.el("rect", {x: x - 4.5, y: y - 4.5, width: 9, height: 9, rx: 2, class: invalid ? "ce-target invalid" : "ce-target"}, layer);
      if (invalid) board.el("path", {d: `M ${x - 3} ${y - 3} L ${x + 3} ${y + 3} M ${x + 3} ${y - 3} L ${x - 3} ${y + 3}`, class: "ce-cross"}, layer);
    }
  };
  const clearTargets = () => board?.overlay.querySelector(".ce-targets")?.remove();
  /** Row and column offsets that bring hole `from` nearest to the point `target`. */
  const offsetTo = (from, target) => {
    const near = board.nearestHole(target);
    const origin = board.parse(from);
    return [board.rows.indexOf(near.row) - board.rows.indexOf(origin.row), near.column - origin.column];
  };
  /**
   * The nearest valid placement within `reach` holes of where the pointer would put the part (two for a whole part, as
   * far as the footprint allows for one end), or the invalid one under the pointer.
   */
  const snap = (entry, origin, terminal, target, candidatesAt, reach = 2) => {
    const [dr0, dc0] = offsetTo(origin[terminal], target);
    const rowsReach = Math.min(reach, board.rows.length), columnsReach = Math.min(reach, board.columns);
    let best = null, bestDistance = Infinity;
    for (let dr = dr0 - rowsReach; dr <= dr0 + rowsReach; ++dr)
      for (let dc = dc0 - columnsReach; dc <= dc0 + columnsReach; ++dc) {
        const holes = candidatesAt(dr, dc);
        if (!holes || !board.accepts(entry, holes)) continue;
        const {x, y} = board.hole(holes[terminal]);
        const distance = Math.hypot(x - target.x, y - target.y);
        if (distance < bestDistance) { best = holes; bestDistance = distance; }
      }
    return best ? {holes: best, valid: true} : {holes: candidatesAt(dr0, dc0), valid: false};
  };

  // Groups: the parts a drag of the selection moves, and whether they fit together ---------------------------------
  const stripOf = (spec) => {
    const where = board.parse(spec);
    return where && where.row.length === 1 ? `${"jihgf".includes(where.row) ? "top" : "bottom"}${where.column}` : null;
  };
  /** The members of the selection (not the chip), and the wires whose two ends are in strips their leads use. */
  const movingParts = () => {
    const members = selection.filter((id) => id !== chipId && board.entry(id));
    if (members.length < 2) return members;
    const strips = new Set();
    for (const id of members) {
      const entry = board.entry(id);
      if (entry.component.type !== "wire") for (const spec of Object.values(entry.component.at)) strips.add(stripOf(spec));
    }
    strips.delete(null);
    const followers = board.entries().filter((entry) => entry.component.type === "wire" && !members.includes(entry.component.id)
      && [entry.component.at.from, entry.component.at.to].every((spec) => strips.has(stripOf(spec)))).map((entry) => entry.component.id);
    return [...members, ...followers];
  };
  /**
   * Parts moved by (dr, dc): their holes, whether they all fit, the holes refused. The holes parts leave count as free when
   * they move (`vacate`), not when they are copies.
   */
  const groupAt = (parts, dr, dc, vacate = true) => {
    const own = new Set(vacate ? parts.flatMap((part) => Object.values(part.origin)) : []);
    const placed = new Map(), bad = [];
    for (const part of parts) {
      const holes = translate(part.origin, dr, dc);
      if (!holes) return null;
      placed.set(part.id, holes);
      if (!board.accepts(part.entry, holes, own)) bad.push(...Object.values(holes));
    }
    const all = [...placed.values()].flatMap(Object.values);
    if (new Set(all).size !== all.length) bad.push(...all);
    return {placed, valid: !bad.length, bad};
  };
  const snapGroup = (parts, anchor, terminal, target, vacate = true) => {
    const [dr0, dc0] = offsetTo(anchor.origin[terminal], target);
    let best = null, bestDistance = Infinity;
    for (let dr = dr0 - 2; dr <= dr0 + 2; ++dr)
      for (let dc = dc0 - 2; dc <= dc0 + 2; ++dc) {
        const found = groupAt(parts, dr, dc, vacate);
        if (!found?.valid) continue;
        const {x, y} = board.hole(found.placed.get(anchor.id)[terminal]);
        const distance = Math.hypot(x - target.x, y - target.y);
        if (distance < bestDistance) { best = found; bestDistance = distance; }
      }
    return best ?? groupAt(parts, dr0, dc0, vacate);
  };
  const moves = (parts, placed) => parts.flatMap((part) => {
    const holes = placed.get(part.id);
    const changed = Object.fromEntries(Object.entries(holes).filter(([terminal, spec]) => part.origin[terminal] !== spec));
    return Object.keys(changed).length ? [{op: "move", id: part.id, holes: changed}] : [];
  });

  let replaying = false;  // A press handed back to a selected button or potentiometer (see hold)
  /** Hands the press held back from a selected interactive part to it: it was a click or a hold, not a move. */
  const release = () => {
    const held = gesture?.held;
    if (!held) return;
    clearTimeout(held.timer);
    gesture.held = null;
    gesture.handed = true;  // The part has the press: what follows (a hold, a drag on a potentiometer) is its own
    replaying = true;
    try { held.target.dispatchEvent(new PointerEvent("pointerdown", held.init)); } finally { replaying = false; }
  };
  const onPointerDown = (event) => {
    if (replaying || event.button !== 0 || !board?.circuit) return;
    if (ghost) {
      event.stopPropagation();
      event.preventDefault();
      hover = board.pointIn(event);
      followGhost();
      placeGhost(event.shiftKey).catch(() => {});
      return;
    }
    if (gesture) return;
    const handle = event.target.closest?.(".bb-handle");
    if (handle && selection.length === 1) {
      const entry = board.entry(selection[0]);
      if (!entry) return;
      event.stopPropagation();
      event.preventDefault();
      try { board.svg.setPointerCapture(event.pointerId); } catch { /* Synthetic pointer */ }
      gesture = {kind: "end", entry, terminal: handle.dataset.terminal, origin: {...entry.component.at}, dragging: true, pointerId: event.pointerId,
                 screen: {x: event.clientX, y: event.clientY}};
      board.svg.classList.add("bb-dragging");
      return;
    }
    if (event.target.closest?.(".bb-io")) return;  // A leg of the chip drives its pin
    const point = board.pointIn(event);
    if (event.target.closest?.(".bb-chip")) {
      gesture = {kind: "chip", id: chipId, screen: {x: event.clientX, y: event.clientY}, point, dragging: false, pointerId: event.pointerId};
      return;
    }
    const plate = event.target.closest?.("[data-plate]");
    const layer = plate ? null : event.target.closest?.("[data-id]");
    const id = plate?.dataset.plate ?? layer?.dataset.id;
    const entry = id && board.entry(id);
    if (!entry) {
      if (!event.target.closest?.(".bb-selection")) gesture = {kind: "empty", pointerId: event.pointerId, screen: {x: event.clientX, y: event.clientY}, point};
      return;
    }
    // A plate is dragged by itself (ui/breadboard.js, view.offset): a click on it selects its part.
    gesture = {kind: plate ? "plate" : "body", id, entry, screen: {x: event.clientX, y: event.clientY}, point, dragging: false, pointerId: event.pointerId};
    // A selected button or potentiometer moves when dragged: the press is held back from it until it is clear that the
    // gesture is not a move (released in place, or held still for 200 ms), so that a move never presses or turns it.
    if (!plate && interactive(entry) && selection.includes(id)) {
      event.stopPropagation();
      const init = {bubbles: true, cancelable: true, composed: true, button: event.button, buttons: event.buttons, pointerId: event.pointerId,
                    pointerType: event.pointerType, isPrimary: event.isPrimary, clientX: event.clientX, clientY: event.clientY};
      gesture.held = {target: event.target, init, timer: setTimeout(release, 200)};
    }
  };

  const startDrag = (event) => {
    const {entry} = gesture;
    // A button or a potentiometer is used by a click or a drag on it; it moves once it is selected.
    if (interactive(entry) && !selection.includes(gesture.id)) return false;
    gesture.dragging = true;
    gesture.origin = {...entry.component.at};
    const grabbed = Object.entries(gesture.origin).map(([terminal, spec]) => [terminal, board.hole(spec)])
      .sort(([, a], [, b]) => Math.hypot(a.x - gesture.point.x, a.y - gesture.point.y) - Math.hypot(b.x - gesture.point.x, b.y - gesture.point.y))[0];
    gesture.terminal = grabbed[0];
    gesture.offset = {x: grabbed[1].x - gesture.point.x, y: grabbed[1].y - gesture.point.y};
    entry.layer.dispatchEvent(new PointerEvent("pointercancel", {pointerId: event.pointerId}));  // A push button lets go
    try { board.svg.setPointerCapture(event.pointerId); } catch { /* Synthetic pointer */ }
    board.svg.classList.add("bb-dragging");
    if (selection.length > 1 && selection.includes(gesture.id)) {
      gesture.kind = "group";
      gesture.parts = movingParts().map((id) => ({id, entry: board.entry(id), origin: {...board.entry(id).component.at}}));
    } else {
      select(gesture.id);
    }
    return true;
  };

  let frame = 0;
  const onPointerMove = (event) => {
    if (!board) return;
    hover = board.pointIn(event);
    if (ghost && !gesture) {
      if (!frame) frame = requestAnimationFrame(() => { frame = 0; followGhost(); });
      return;
    }
    if (!gesture || event.pointerId !== gesture.pointerId || gesture.handed) return;
    const point = hover;
    if (!point) return;
    if (!gesture.dragging) {
      if (Math.hypot(event.clientX - gesture.screen.x, event.clientY - gesture.screen.y) < 4) return;
      if (gesture.held) { clearTimeout(gesture.held.timer); gesture.held = null; }  // A move: the part never saw the press
      if (gesture.kind === "body") { if (!startDrag(event)) { gesture = null; return; } }
      else if (gesture.kind === "chip") {
        gesture.dragging = true;
        gesture.origin = board.circuit.chip.column;
        try { board.svg.setPointerCapture(event.pointerId); } catch { /* Synthetic pointer */ }
        board.svg.classList.add("bb-dragging");
        select(chipId);
      } else if (gesture.kind === "empty") {
        // A lasso: everything it touches is selected while it is drawn; Shift adds to the selection.
        gesture.dragging = true;
        gesture.kind = "lasso";
        gesture.base = event.shiftKey ? [...selection] : [];
        gesture.rect = board.el("rect", {class: "ce-lasso"}, board.svg);
        try { board.svg.setPointerCapture(event.pointerId); } catch { /* Synthetic pointer */ }
      } else { gesture = null; return; }
    }
    event.preventDefault();
    gesture.last = {x: event.clientX, y: event.clientY, point};
    if (frame) return;
    frame = requestAnimationFrame(() => { frame = 0; follow(); });
  };

  /** One image of a drag: what is dragged follows the pointer, held to the nearest valid place (ADR 0013, decision 2). */
  const follow = () => {
    if (!gesture?.dragging || !gesture.last) return;
    const {point} = gesture.last;
    if (gesture.kind === "lasso") {
      const x = Math.min(point.x, gesture.point.x), y = Math.min(point.y, gesture.point.y);
      const width = Math.abs(point.x - gesture.point.x), height = Math.abs(point.y - gesture.point.y);
      for (const [name, value] of Object.entries({x, y, width, height})) gesture.rect.setAttribute(name, value);
      const touched = [];
      for (const entry of board.entries()) {
        let box;
        try { box = entry.layer.getBBox(); } catch { continue; }
        if (box.x <= x + width && box.x + box.width >= x && box.y <= y + height && box.y + box.height >= y) touched.push(entry.component.id);
      }
      select([...new Set([...gesture.base, ...touched])]);
      return;
    }
    if (gesture.kind === "chip") {
      const dc = Math.round((point.x - gesture.point.x) / board.pitch);
      gesture.column = Math.max(1, Math.min(board.columns - board.chip.half + 1, gesture.origin + dc));
      const legs = [];
      for (let column = gesture.column; column < gesture.column + board.chip.half; ++column) legs.push(`e${column}`, `f${column}`);
      const valid = legs.every((spec) => !board.taken.has(spec) || board.taken.get(spec) === chipId);
      gesture.valid = valid;
      board.chip.layer.setAttribute("transform", `translate(${(gesture.column - gesture.origin) * board.pitch} 0)`);
      board.chip.layer.classList.toggle("ce-invalid", !valid);
      lightHoles(valid ? legs : [], valid ? [] : legs);
      return;
    }
    if (gesture.kind === "group") {
      const anchor = gesture.parts.find((part) => part.id === gesture.id);
      const target = {x: point.x + gesture.offset.x, y: point.y + gesture.offset.y};
      const found = snapGroup(gesture.parts, anchor, gesture.terminal, target);
      if (!found) {  // Off the board: nothing to drop on
        gesture.placed = null;
        gesture.valid = false;
        for (const part of gesture.parts) part.entry.layer.classList.add("ce-invalid");
        clearTargets();
        return;
      }
      gesture.placed = found.placed;
      gesture.valid = found.valid;
      for (const part of gesture.parts) {
        const holes = found.placed.get(part.id);
        const [first] = Object.keys(part.origin);
        const from = board.hole(part.origin[first]), to = board.hole(holes[first]);
        part.entry.layer.setAttribute("transform", `translate(${to.x - from.x} ${to.y - from.y})`);
        part.entry.layer.classList.toggle("ce-invalid", !found.valid);
      }
      lightHoles([...found.placed.values()].flatMap(Object.values), found.bad);
      return;
    }
    const {entry, origin, terminal} = gesture;
    if (gesture.kind === "end") {
      const found = snap(entry, origin, terminal, point, (dr, dc) => {
        const moved = translate({[terminal]: origin[terminal]}, dr, dc);
        return moved && {...origin, ...moved};
      }, Infinity);
      if (!found.holes) { gesture.valid = false; gesture.preview = null; return; }
      gesture.preview = found.holes;
      gesture.valid = found.valid;
      board.draw(entry, found.holes);
      entry.layer.classList.toggle("ce-invalid", !found.valid);
      showSelection();  // Before the targets: it clears the overlay they are drawn in
      lightHoles(found.valid ? [found.holes[terminal]] : [], found.valid ? [] : [found.holes[terminal]]);
      return;
    }
    const target = {x: point.x + gesture.offset.x, y: point.y + gesture.offset.y};
    const found = snap(entry, origin, terminal, target, (dr, dc) => translate(origin, dr, dc));
    if (!found.holes) {  // Off the board: no place, and the part shows it
      gesture.valid = false;
      gesture.preview = null;
      entry.layer.classList.add("ce-invalid");
      clearTargets();
      return;
    }
    gesture.preview = found.holes;
    gesture.valid = found.valid;
    const from = board.hole(origin[terminal]);
    const to = board.hole(found.holes[terminal]);
    entry.layer.setAttribute("transform", `translate(${to.x - from.x} ${to.y - from.y})`);
    entry.layer.classList.toggle("ce-invalid", !found.valid);
    lightHoles(found.valid ? Object.values(found.holes) : [], found.valid ? [] : Object.values(found.holes));
    placePill();
  };

  /** Puts dragged parts back where they were: with the slight overshoot of a refusal, or at once. */
  const putBack = (done, animated) => {
    const layers = done.kind === "chip" ? [board.chip.layer] : done.kind === "group" ? done.parts.map((part) => part.entry.layer) : [done.entry?.layer];
    if (done.kind === "end") board.draw(done.entry, done.origin);
    for (const layer of layers) {
      if (!layer) continue;
      layer.classList.remove("ce-invalid");
      if (animated && !reducedMotion()) {
        layer.classList.add("ce-returning");
        setTimeout(() => layer.classList.remove("ce-returning"), 260);
      }
      layer.removeAttribute("transform");
    }
    showSelection();
  };

  const finish = (event, cancelled) => {
    if (!gesture || (event && event.pointerId !== gesture.pointerId)) return;
    if (frame) { cancelAnimationFrame(frame); frame = 0; if (!cancelled) follow(); }
    const done = gesture;
    gesture = null;
    board?.svg.classList.remove("bb-dragging");
    clearTargets();
    if (done.handed) return;  // A press the part had: it was not a gesture of the editor
    if (done.kind === "lasso") { done.rect.remove(); if (cancelled) select(done.base); return; }
    if (!done.dragging) {
      if (cancelled) return;
      const id = done.kind === "chip" ? chipId : done.id;
      if (done.kind === "empty") { if (!event?.shiftKey) select([]); }
      else if (id && event?.shiftKey) select(selection.includes(id) ? selection.filter((other) => other !== id) : [...selection, id]);
      else if (id) select(id);
      return;
    }
    const at = done.last ? {x: done.last.x, y: done.last.y} : null;
    if (cancelled || !done.valid) {
      putBack(done, !cancelled);
      if (!cancelled && at) {
        const text = done.kind === "chip" ? "A leg of the chip would land on a taken hole. Slide it elsewhere."
          : done.kind === "group" ? "One of these parts finds no free place here. Drop the group on free holes."
          : "No free place here for this part. Drop on free holes.";
        toast(text, {at});
        announce(text);
      }
      return;
    }
    if (done.kind === "chip") {
      if (done.column === done.origin) { putBack(done, false); return; }
      commitMove(chipId, {op: "setChip", column: done.column}, {at, layer: board.chip.layer, settle: () => putBack(done, true)});
      return;
    }
    if (done.kind === "group") {
      const operations = moves(done.parts, done.placed);
      if (!operations.length) { putBack(done, false); return; }
      commitMove(`${done.parts.length} parts`, {op: "batch", operations}, {at, settle: () => putBack(done, true)});
      return;
    }
    const changed = Object.fromEntries(Object.entries(done.preview ?? {}).filter(([terminal, spec]) => done.origin[terminal] !== spec));
    if (!Object.keys(changed).length) { putBack(done, false); return; }
    commitMove(done.entry.component.id, {op: "move", id: done.entry.component.id, holes: changed}, {at, layer: done.entry.layer, settle: () => putBack(done, true)});
  };

  /**
   * The arrows: the selection moves by one hole, five with Shift; a group as one edit. The presses are queued, each one
   * starting from the circuit the previous one drew, so that quick presses add up instead of repeating the same move.
   */
  let nudges = Promise.resolve();
  const nudge = (dr, dc) => { nudges = nudges.then(() => nudgeNow(dr, dc)).catch(() => {}); return nudges; };
  const nudgeNow = async (dr, dc) => {
    await drawnAt(api.circuitEditor.revision);
    if (!selection.length || !board?.circuit) return;
    if (selection.length === 1 && selection[0] === chipId) {
      if (!dc) return;
      const last = board.columns - board.chip.half + 1;
      const column = Math.max(1, Math.min(last, board.circuit.chip.column + dc));
      if (column === board.circuit.chip.column) { announce("The chip is at the end of the board"); return; }
      await commitMove(chipId, {op: "setChip", column});
      return;
    }
    const parts = movingParts().map((id) => ({id, entry: board.entry(id), origin: {...board.entry(id).component.at}}));
    const found = groupAt(parts, dr, dc);
    if (!found?.valid) {
      announce(`${selection.length > 1 ? "The group" : selection[0]} cannot move there`);
      return;
    }
    const operations = moves(parts, found.placed);
    await commitMove(parts.length > 1 ? `${parts.length} parts` : parts[0].id, operations.length === 1 ? operations[0] : {op: "batch", operations});
  };

  // Fragments: copy, paste, duplicate, and the ghost armed under the pointer (also used by the dock) ----------------
  /**
   * A fragment is what the clipboard holds: {"siliconforge": "circuit-fragment", components: [{type, at, properties,
   * view, rotation}], wires: [{from, to, color, view}]}, with the holes where the parts were.
   */
  const fragmentOf = (ids) => {
    const circuit = board.circuit;
    const wanted = new Set(ids);
    // The footprints of its types go with it, for a circuit that does not use them yet.
    const footprints = {};
    for (const part of circuit.components) if (wanted.has(part.id) && circuit.types?.[part.type]) footprints[part.type] = circuit.types[part.type].footprint;
    if (circuit.wires.some((wire) => wanted.has(wire.id)) && circuit.types?.wire) footprints.wire = circuit.types.wire.footprint;
    return {
      siliconforge: "circuit-fragment",
      footprints,
      components: circuit.components.filter((part) => wanted.has(part.id)).map((part) => ({
        type: part.type, at: {...part.at}, properties: {...part.properties}, ...(part.view && Object.keys(part.view).length ? {view: part.view} : {}),
        ...(part.rotation ? {rotation: part.rotation} : {}),
      })),
      wires: circuit.wires.filter((wire) => wanted.has(wire.id)).map((wire) => ({
        from: wire.from, to: wire.to, ...(wire.color ? {color: wire.color} : {}), ...(wire.view ? {view: wire.view} : {}),
      })),
    };
  };
  /** A fragment read from the system clipboard, or null when the text is something else (ignored without error). */
  const parseFragment = (text) => {
    let value;
    try { value = JSON.parse(text); } catch { return null; }
    const holes = (at) => at && typeof at === "object" && Object.values(at).length && Object.values(at).every((spec) => typeof spec === "string" && board.parse(spec));
    if (value?.siliconforge !== "circuit-fragment" || !Array.isArray(value.components ?? []) || !Array.isArray(value.wires ?? [])) return null;
    const components = value.components ?? [], wires = value.wires ?? [];
    if (!components.length && !wires.length) return null;
    if (!components.every((part) => typeof part?.type === "string" && holes(part.at))) return null;
    if (!wires.every((wire) => holes({from: wire?.from, to: wire?.to}))) return null;
    const footprints = value.footprints && typeof value.footprints === "object" && !Array.isArray(value.footprints) ? value.footprints : {};
    return {siliconforge: "circuit-fragment", components, wires, footprints};
  };
  /** The parts of a fragment as the editor moves them: a pseudo entry each, for the footprint checks. */
  const partsOf = (fragment, given = {}) => {
    const footprints = {...fragment.footprints, ...given};
    return [
    ...fragment.components.map((component, index) => ({id: `c${index}`, component, origin: {...component.at},
      entry: {component: {at: {}, rotation: component.rotation}, footprint: footprints[component.type] ?? board.circuit?.types?.[component.type]?.footprint}})),
    ...fragment.wires.map((wire, index) => ({id: `w${index}`, wire, origin: {from: wire.from, to: wire.to},
      entry: {component: {at: {}}, footprint: footprints.wire ?? board.circuit?.types?.wire?.footprint}})),
    ];
  };
  /** The operations that put the parts of a fragment on `placed` holes, as one batch. */
  const additions = (parts, placed) => ({op: "batch", operations: parts.map((part) => part.component
    ? {op: "add", type: part.component.type, at: placed.get(part.id), ...(part.component.properties ? {properties: part.component.properties} : {}),
       ...(part.component.view ? {view: part.component.view} : {}), ...(part.component.rotation ? {rotation: part.component.rotation} : {})}
    : {op: "addWire", ...placed.get(part.id), ...(part.wire.color ? {color: part.wire.color} : {}), ...(part.wire.view ? {view: part.wire.view} : {})})});
  /**
   * The first place where the parts fit: to the right on their rows, then further down the board, then above, then to
   * their left: the whole board is searched before it is called full.
   */
  const firstFree = (parts, {skipOrigin = true} = {}) => {
    const offsets = [];
    for (let dc = skipOrigin ? 1 : 0; dc <= board.columns; ++dc) offsets.push([0, dc]);
    for (let dr = 1; dr < board.rows.length; ++dr) for (let dc = -board.columns; dc <= board.columns; ++dc) offsets.push([dr, dc]);
    for (let dr = -1; dr > -board.rows.length; --dr) for (let dc = -board.columns; dc <= board.columns; ++dc) offsets.push([dr, dc]);
    for (let dc = -1; dc >= -board.columns; --dc) offsets.push([0, dc]);
    for (const [dr, dc] of offsets) {
      const found = groupAt(parts, dr, dc, false);
      if (found?.valid) return found.placed;
    }
    return null;
  };
  const place = async (parts, placed, {select: selectIt = true, what = "Placed"} = {}) => {
    if (!parts.length) return [];
    const {created} = await edit(additions(parts, placed));
    if (selectIt) select(created);
    announce(`${what} ${created.join(", ")}`);
    return created;
  };

  const duplicate = async () => {
    await drawnAt(api.circuitEditor.revision);
    const ids = selection.filter((id) => id !== chipId);
    if (!ids.length || !board?.circuit) return;
    const parts = partsOf(fragmentOf(ids));
    const placed = firstFree(parts);
    if (!placed) {
      toast("No free place left on the board for a copy.");
      announce("No free place left on the board for a copy");
      return;
    }
    try { await place(parts, placed, {what: "Duplicated as"}); } catch (error) { toast(reason(error)); announce(reason(error)); }
  };
  const copy = (cut = false) => {
    const ids = selection.filter((id) => id !== chipId);
    if (!ids.length || !board?.circuit) return;
    clipboard = fragmentOf(ids);
    // Whether the system clipboard holds it too: when it does not, Ctrl+V pastes the fragment of the page anyway.
    systemHolds = false;
    const written = navigator.clipboard?.writeText?.(JSON.stringify(clipboard));
    written?.then(() => { systemHolds = true; }, () => { systemHolds = false; });
    announce(`${cut ? "Cut" : "Copied"} ${ids.length} part${ids.length === 1 ? "" : "s"}`);
    if (cut) remove(ids).catch(() => {});
  };
  /** Pastes the text of the system clipboard when it is a fragment, the fragment of this page when there is no text. */
  const paste = (text) => {
    if (!board?.circuit) return;
    // Any other text: nothing happens, and no error; unless the last copy could not reach the system clipboard, which
    // then holds something older than the fragment of this page.
    const fragment = text ? parseFragment(text) ?? (systemHolds ? null : clipboard) : clipboard;
    if (!fragment) return;
    if (hover) arm(fragment).catch(() => {});
    else {
      const parts = partsOf(fragment);
      const placed = firstFree(parts, {skipOrigin: false});
      if (!placed) { toast("No free place left on the board for this paste."); return; }
      place(parts, placed, {what: "Pasted"}).catch((error) => toast(reason(error)));
    }
  };

  /**
   * Turns parts of a fragment by a quarter turn clockwise, around the first hole of a single part or the centre of
   * several, then slides it whole onto the board when the turn took it over an edge. Null when it cannot fit at all.
   */
  const turnFragment = (fragment, footprints = {}) => {
    const all = [...fragment.components.map((part) => part.at), ...fragment.wires.map((wire) => ({from: wire.from, to: wire.to}))];
    const points = all.flatMap((at) => Object.values(at).map((spec) => board.parse(spec))).map((where) => [where.column, board.rows.indexOf(where.row)]);
    const pivot = all.length === 1 ? points[0] : [Math.round(points.reduce((sum, p) => sum + p[0], 0) / points.length), Math.round(points.reduce((sum, p) => sum + p[1], 0) / points.length)];
    const turned = (spec) => {
      const where = board.parse(spec);
      const [dx, dy] = [where.column - pivot[0], board.rows.indexOf(where.row) - pivot[1]];
      return [pivot[0] - dy, pivot[1] + dx];  // Column, row index
    };
    const after = points.map(([column, row]) => turned(board.format({row: board.rows[row], column})));
    const shift = (low, high, min, max) => (low < min ? min - low : high > max ? max - high : 0);
    const columns = after.map((p) => p[0]), rowIndexes = after.map((p) => p[1]);
    const dc = shift(Math.min(...columns), Math.max(...columns), 1, board.columns);
    const dr = shift(Math.min(...rowIndexes), Math.max(...rowIndexes), 0, board.rows.length - 1);
    if (Math.max(...columns) - Math.min(...columns) >= board.columns || Math.max(...rowIndexes) - Math.min(...rowIndexes) >= board.rows.length) return null;
    const turn = (at) => Object.fromEntries(Object.entries(at).map(([terminal, spec]) => {
      const [column, row] = turned(spec);
      return [terminal, board.format({row: board.rows[row + dr], column: column + dc})];
    }));
    const footprintOf = (type) => footprints[type] ?? fragment.footprints?.[type] ?? board.circuit?.types?.[type]?.footprint;
    return {
      ...fragment,
      components: fragment.components.map((part) => {
        const fixed = footprintOf(part.type)?.kind === "fixed";
        const rotation = fixed ? ((part.rotation ?? 0) + 90) % 360 : part.rotation;
        return {...part, at: turn(part.at), ...(rotation ? {rotation} : {rotation: undefined})};
      }),
      wires: fragment.wires.map((wire) => ({...wire, ...turn({from: wire.from, to: wire.to})})),
    };
  };

  /**
   * Arms a fragment under the pointer: a ghost at 55 %, held to the nearest place where it fits, the holes it would take
   * lit. A click places it (one batch), Shift+click places it and keeps it armed when `sticky` allows, Shift+R turns
   * it, Escape disarms. `footprints` gives the footprints of types the circuit does not use yet (the dock).
   */
  const arm = async (fragment, {sticky = false, footprints = {}, onPlaced = null} = {}) => {
    disarm();
    const call = ++arming;
    const types = new Set([...fragment.components.map((part) => part.type), ...(fragment.wires.length ? ["wire"] : [])]);
    const renderers = new Map(await Promise.all([...types].map(async (type) => [type, await window.SiliconForge.components.load(type)])));
    if (call !== arming || !board) return;  // Disarmed, or armed with something else, meanwhile
    ghost = {fragment, sticky, footprints, onPlaced, renderers, layer: null, parts: null, placed: null, valid: false};
    drawGhost();
    setHelp(`Click to place${sticky ? " · Shift+click to place several" : ""} · Shift+R to rotate · Esc to cancel`);
    followGhost();
  };
  const drawGhost = () => {
    ghost.layer?.remove();
    ghost.layer = board.el("g", {class: "ce-ghost", "aria-hidden": "true"}, board.svg);
    ghost.parts = partsOf(ghost.fragment, ghost.footprints);
    for (const part of ghost.parts)
      part.sketch = board.sketch(part.component ?? {type: "wire", properties: {color: part.wire.color ?? "red"}, view: part.wire.view ?? {}}, part.origin, ghost.layer,
                                 ghost.renderers.get(part.component?.type ?? "wire"));
  };
  const followGhost = () => {
    if (!ghost || !board) return;
    if (!hover) { ghost.layer.setAttribute("visibility", "hidden"); clearTargets(); return; }
    ghost.layer.removeAttribute("visibility");
    const anchor = ghost.parts[0];
    const [terminal] = Object.keys(anchor.origin);
    const found = snapGroup(ghost.parts, anchor, terminal, hover, false);
    if (!found) {  // Off the board: nothing to place
      ghost.placed = null;
      ghost.valid = false;
      ghost.layer.classList.add("ce-invalid");
      clearTargets();
      return;
    }
    ghost.placed = found.placed;
    ghost.valid = found.valid;
    for (const part of ghost.parts) {
      const [first] = Object.keys(part.origin);
      const from = board.hole(part.origin[first]), to = board.hole(found.placed.get(part.id)[first]);
      part.sketch.setAttribute("transform", `translate(${to.x - from.x} ${to.y - from.y})`);
    }
    ghost.layer.classList.toggle("ce-invalid", !found.valid);
    lightHoles(found.valid ? [...found.placed.values()].flatMap(Object.values) : [], found.bad);
  };
  const placeGhost = async (keep) => {
    if (!ghost) return;
    if (!ghost.valid || !ghost.placed) {
      const at = hover && board.svg.getScreenCTM() ? new DOMPoint(hover.x, hover.y).matrixTransform(board.svg.getScreenCTM()) : null;
      const text = "This place is taken. Move to free holes.";
      toast(text, at ? {at: {x: at.x, y: at.y}} : {});
      announce(text);
      return;
    }
    const armed = ghost;
    if (!(keep && armed.sticky)) disarm();
    try {
      const created = await place(armed.parts, armed.placed);
      armed.onPlaced?.(created);
    } catch (error) {
      toast(reason(error));
      announce(reason(error));
    }
  };
  const disarm = () => {
    ++arming;
    if (!ghost) return;
    ghost.layer?.remove();
    ghost = null;
    clearTargets();
    setHelp();
  };

  /** Shift+R: the ghost turns, or the selection, by a quarter turn clockwise, as one edit. */
  const rotate = async () => {
    if (ghost) {
      // The same limits as the rotate operation: a dipole held in its row turns by half turns only, a display not at all.
      const stuck = ghost.fragment.components.map((part) => [part, ghost.footprints[part.type] ?? ghost.fragment.footprints?.[part.type] ?? board.circuit?.types?.[part.type]?.footprint])
        .find(([, footprint]) => footprint?.kind === "span" || (footprint?.kind === "fixed" && footprint.rotatable === false));
      if (stuck) {
        const [part, footprint] = stuck;
        const name = board.circuit?.types?.[part.type]?.name ?? part.type;
        const text = footprint.kind === "span" ? `A ${name} stays in its row: it does not turn by a quarter turn.` : `A ${name} does not turn: it stays in its row.`;
        toast(text);
        announce(text);
        return;
      }
      const turned = turnFragment(ghost.fragment, ghost.footprints);
      if (!turned) { const text = "Turned, this does not fit on the board."; toast(text); announce(text); return; }
      ghost.fragment = turned;
      drawGhost();
      followGhost();
      return;
    }
    await drawnAt(api.circuitEditor.revision);
    const ids = selection.filter((id) => id !== chipId && board.entry(id));
    if (!ids.length) return;
    const layers = ids.map((id) => layerOf(id)).filter(Boolean);
    const box = unionBox(ids);
    if (box && !reducedMotion()) {
      for (const layer of layers) {
        layer.style.transformBox = "view-box";
        layer.style.transformOrigin = `${box.x + box.width / 2}px ${box.y + box.height / 2}px`;
        layer.style.transition = "transform 140ms cubic-bezier(.2, .8, .2, 1)";
        layer.style.transform = "rotate(90deg)";
      }
      await new Promise((resolve) => setTimeout(resolve, 140));
    }
    try {
      await edit({op: "rotate", ids, quarterTurns: 1});
      announce(`${ids.join(", ")} turned`);
    } catch (error) {
      for (const layer of layers) { layer.style.transform = ""; layer.style.transition = ""; }
      const text = reason(error);
      toast(text);
      announce(text);
    }
  };

  const typing = (event) => event.target.closest?.("input, textarea, select, [contenteditable], .terminal, .editor, .cm-editor, .xterm");
  /** Whether the keys of the editor are for the board: the focus on it or nowhere in particular, and no text selected. */
  const onBoard = () => {
    const focus = document.activeElement;
    const control = "button, a[href], input, select, textarea, summary, [role=tab], [tabindex]:not([tabindex='-1'])";
    if (focus && focus !== document.body && !board.container.contains(focus) && focus.matches?.(control)) return false;
    const text = window.getSelection?.();
    return !(text && !text.isCollapsed && text.toString().trim() && !board.container.contains(text.anchorNode));
  };
  let pastePending = 0;  // Ctrl+V waits for the paste event of the browser, which brings the text of the system clipboard
  const onKey = (event) => {
    if (!board?.svg.isConnected || typing(event)) return;
    const command = event.ctrlKey || event.metaKey;
    const letter = event.key.length === 1 ? event.key.toLowerCase() : "";
    if (command && !event.altKey) {
      if (!onBoard()) return;  // Copying the text of a panel, or undoing in another tool, is theirs
      if (letter === "z") { event.preventDefault(); (event.shiftKey ? redo() : undo()).catch(() => {}); return; }
      if (letter === "y") { event.preventDefault(); redo().catch(() => {}); return; }
      if (letter === "a") { event.preventDefault(); select(board.entries().map((entry) => entry.component.id)); return; }
      if (letter === "d") { event.preventDefault(); duplicate().catch(() => {}); return; }
      if (letter === "c" || letter === "x") { if (selection.length) { event.preventDefault(); copy(letter === "x"); } return; }
      if (letter === "v") {
        // Left to the browser, which sends a paste event with the clipboard; when none comes (no editable target), the
        // asynchronous clipboard, else the fragment of this page.
        clearTimeout(pastePending);
        pastePending = setTimeout(() => {
          pastePending = 0;
          const read = navigator.clipboard?.readText?.();
          if (!read) { paste(null); return; }
          read.then((text) => paste(text || null), () => paste(null));
        }, 150);
        return;
      }
      return;
    }
    if (event.altKey) return;
    if (event.key === "Escape") {
      if (ghost) { disarm(); event.preventDefault(); return; }
      if (gesture?.dragging) { finish(null, true); event.preventDefault(); return; }
      if (selection.length) { select([]); event.preventDefault(); }
      return;
    }
    if (event.shiftKey && letter === "r") { if (onBoard() || ghost) { event.preventDefault(); rotate().catch(() => {}); } return; }
    // Tab on a part goes to the next part in reading order; after the last one (before the first with Shift), the focus
    // leaves the board as usual. The controls over the board keep their own Tab.
    const onPart = document.activeElement?.closest?.("[data-id], .bb-chip");
    if (event.key === "Tab" && onPart && board.svg.contains(onPart)) {
      const order = readingOrder();
      const current = onPart.classList.contains("bb-chip") ? chipId : onPart.dataset.id;
      const next = order[order.indexOf(current) + (event.shiftKey ? -1 : 1)];
      if (!next) return;
      event.preventDefault();
      select(next, {focus: true});
      return;
    }
    // The keys that change the selection act only while the focus is on the board or nowhere in particular: not while
    // another panel of the page has it.
    if (!onBoard()) return;
    if (!selection.length || gesture) return;
    if (event.key === "Delete" || event.key === "Backspace") { event.preventDefault(); removeSelection(); return; }
    const step = {ArrowLeft: [0, -1], ArrowRight: [0, 1], ArrowUp: [-1, 0], ArrowDown: [1, 0]}[event.key];
    if (!step) return;
    event.preventDefault();
    const times = event.shiftKey ? 5 : 1;
    nudge(step[0] * times, step[1] * times).catch(() => {});
  };
  document.addEventListener("keydown", onKey);
  // A paste from a menu, or a test: the text of the event when it has some, else the fragment of this page.
  document.addEventListener("paste", (event) => {
    if (!board?.svg.isConnected || typing(event)) return;
    if (!onBoard() && !pastePending) return;
    clearTimeout(pastePending);
    pastePending = 0;
    const text = event.clipboardData?.getData("text/plain");
    event.preventDefault();
    paste(text || null);
  });

  const onFocus = (event) => {
    if (gesture) return;
    if (event.target.closest?.(".bb-chip") && !event.target.closest(".bb-io")) { if (!selection.includes(chipId)) select(chipId); return; }
    const layer = event.target.closest?.("[data-id]");
    if (layer && board?.entry(layer.dataset.id) && !selection.includes(layer.dataset.id)) select(layer.dataset.id);
  };
  const onHover = (event) => {
    if (!board) return;
    const layer = event.target.closest?.("[data-id], .bb-chip");
    for (const hovered of board.svg.querySelectorAll(".bb-hover")) if (hovered !== layer) hovered.classList.remove("bb-hover");
    if (layer && !selection.length) layer.classList.add("bb-hover");
  };

  return {
    /** Takes over a new drawing of the board (a new circuit, another chip). The selection survives while its parts do. */
    attach(next, revision) {
      board = next;
      drawn(revision);
      gesture = null;
      for (const element of [tools, pill, live, help]) board.container.append(element);
      board.svg.addEventListener("pointerdown", onPointerDown, true);
      board.svg.addEventListener("pointermove", onPointerMove);
      board.svg.addEventListener("pointerup", (event) => { if (gesture?.held && event.pointerId === gesture.pointerId) release(); }, true);
      board.svg.addEventListener("pointerup", (event) => finish(event, false));
      board.svg.addEventListener("pointercancel", (event) => finish(event, true));
      board.svg.addEventListener("focusin", onFocus);
      board.svg.addEventListener("pointerover", onHover);
      board.svg.addEventListener("pointerleave", () => {
        for (const hovered of board.svg.querySelectorAll(".bb-hover")) hovered.classList.remove("bb-hover");
        hover = null;
        if (ghost && !gesture) followGhost();
      });
      if (ghost) drawGhost();
      board.onPlaced = (id) => { if (selection.includes(id)) showSelection(); rove(); };
      selection = selection.filter((id) => id === chipId ? Boolean(board.circuit) : board.circuit?.components.some((c) => c.id === id) || board.circuit?.wires.some((w) => w.id === id));
      setHelp();
      showSelection();
      rove();
    },
    /** The board was drawn again for an edit: `changed` lists the parts drawn again. */
    refresh(changed = [], revision = undefined) {
      if (!board) return;
      drawn(revision);
      selection = selection.filter((id) => exists(id) || board.circuit?.components.some((c) => c.id === id) || board.circuit?.wires.some((w) => w.id === id));
      showSelection();
      rove();
      if (flashNext && !reducedMotion()) {
        for (const id of changed) {
          const layer = layerOf(id);
          if (!layer) continue;
          layer.classList.add("ce-flash");
          setTimeout(() => layer.classList.remove("ce-flash"), 400);
        }
      }
      flashNext = false;
    },
    update(state) {
      if (undoToast && (!undoToast.isConnected || (state && state.circuitRevision !== undoToast.revision))) { undoToast.remove(); undoToast = null; }
      undoButton.disabled = !state?.canUndo;
      redoButton.disabled = !state?.canRedo;
      if (selection.length === 1 && !pill.hidden && !gesture) placePill();
    },
    get selection() { return [...selection]; },
    select: (ids) => select(ids),
    remove: (ids) => remove(ids ?? selection),
    /** Duplicates the selection to the first free place to its right, then below; the copy becomes the selection. */
    duplicate: () => duplicate(),
    /** Turns the selection, or the ghost being placed, by a quarter turn clockwise. */
    rotate: () => rotate(),
    /** The fragment copied in this page (Ctrl+C), null before. */
    get clipboard() { return clipboard; },
    /** Arms a fragment as a ghost under the pointer (see arm above); `armed` tells whether one is. */
    arm: (fragment, options) => arm(fragment, options),
    disarm: () => disarm(),
    get armed() { return Boolean(ghost); },
    undo,
    redo,
  };
};
