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
  let inspector = null;   // Told of the selection and of each new circuit (ui/inspector.js)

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
  const duplicateButton = button("duplicate", "Duplicate (Ctrl+D)", () => {});
  duplicateButton.disabled = true;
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
    placePill();
  };
  const placePill = () => {
    const layer = layerOf(selection[0]);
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
    const wanted = (Array.isArray(ids) ? ids : ids ? [ids] : []).filter((id) => exists(id));
    const changed = wanted.join() !== selection.join();
    selection = wanted;
    showSelection();
    rove();
    if (focus && selection.length === 1) layerOf(selection[0])?.focus?.({preventScroll: true});
    if (changed) { setHelp(); inspect(); }
    return selection;
  };
  const inspect = () => inspector?.show({board, selection: [...selection], layerOf});
  const setHelp = (text) => {
    const next = text ?? (selection.includes(chipId) ? "Drag the chip, or use the arrows, to slide it · The chip cannot be deleted"
      : selection.length ? "Drag to move · Arrows move by one hole · Del to delete · Esc to deselect"
      : "Click a part to select it · Drag it to move it");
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
    if (selection.includes(chipId) && selection.length === 1) { setHelp("The chip cannot be deleted"); announce("The chip cannot be deleted"); return; }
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
      announce(operation.op === "setChip" ? `Chip moved to column ${operation.column}` : `${id} moved to ${Object.values(operation.holes).join(", ")}`);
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
      const row = board.rows[board.rows.indexOf(where.row) + dr];
      if (!row || where.column + dc < 1 || where.column + dc > board.columns) return null;
      holes[terminal] = board.format({row, column: where.column + dc});
    }
    return holes;
  };
  /** Lights the holes a part would take: green where it may go, red with a cross where it may not. */
  const lightHoles = (specs, valid) => {
    const layer = board.overlay.querySelector(".ce-targets") ?? board.el("g", {class: "ce-targets"}, board.overlay);
    layer.replaceChildren();
    for (const spec of specs) {
      const where = board.parse(spec);
      if (!where || !board.exists(where)) continue;
      const {x, y} = board.hole(spec);
      board.el("rect", {x: x - 4.5, y: y - 4.5, width: 9, height: 9, rx: 2, class: valid ? "ce-target" : "ce-target invalid"}, layer);
      if (!valid) board.el("path", {d: `M ${x - 3} ${y - 3} L ${x + 3} ${y + 3} M ${x + 3} ${y - 3} L ${x - 3} ${y + 3}`, class: "ce-cross"}, layer);
    }
  };
  const clearTargets = () => board?.overlay.querySelector(".ce-targets")?.remove();
  /**
   * The nearest valid placement within `reach` holes of where the pointer would put the part (two for a whole part, as
   * far as the footprint allows for one end), or the invalid one under the pointer.
   */
  const snap = (entry, origin, terminal, target, candidatesAt, reach = 2) => {
    const near = board.nearestHole(target);
    const from = board.parse(origin[terminal]);
    const dr0 = board.rows.indexOf(near.row) - board.rows.indexOf(from.row);
    const dc0 = near.column - from.column;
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
    if (replaying || event.button !== 0 || !board?.circuit || gesture) return;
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
      if (!event.target.closest?.(".bb-selection")) gesture = {kind: "empty", pointerId: event.pointerId, screen: {x: event.clientX, y: event.clientY}};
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
    select(gesture.id);
    return true;
  };

  let frame = 0;
  const onPointerMove = (event) => {
    if (!gesture || event.pointerId !== gesture.pointerId || !board || gesture.handed) return;
    const point = board.pointIn(event);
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
      } else { gesture = null; return; }
    }
    event.preventDefault();
    gesture.last = {x: event.clientX, y: event.clientY, point};
    if (frame) return;
    frame = requestAnimationFrame(() => { frame = 0; follow(); });
  };

  /** One image of a drag: the part follows the pointer, held to the nearest valid place (ADR 0013, decision 2). */
  const follow = () => {
    if (!gesture?.dragging || !gesture.last) return;
    const {point} = gesture.last;
    if (gesture.kind === "chip") {
      const dc = Math.round((point.x - gesture.point.x) / board.pitch);
      gesture.column = Math.max(1, Math.min(board.columns - board.chip.half + 1, gesture.origin + dc));
      const legs = [];
      for (let column = gesture.column; column < gesture.column + board.chip.half; ++column) legs.push(`e${column}`, `f${column}`);
      const valid = legs.every((spec) => !board.taken.has(spec) || board.taken.get(spec) === chipId);
      gesture.valid = valid;
      board.chip.layer.setAttribute("transform", `translate(${(gesture.column - gesture.origin) * board.pitch} 0)`);
      board.chip.layer.classList.toggle("ce-invalid", !valid);
      lightHoles(legs, valid);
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
      lightHoles([found.holes[terminal]], found.valid);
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
    const shift = `translate(${to.x - from.x} ${to.y - from.y})`;
    entry.layer.setAttribute("transform", shift);
    entry.layer.classList.toggle("ce-invalid", !found.valid);
    lightHoles(Object.values(found.holes), found.valid);
    placePill();
  };

  /** Puts a dragged part back where it was: with the slight overshoot of a refusal, or at once. */
  const putBack = (done, animated) => {
    const layer = done.kind === "chip" ? board.chip.layer : done.entry?.layer;
    if (done.kind === "end") board.draw(done.entry, done.origin);
    if (!layer) return;
    layer.classList.remove("ce-invalid");
    if (animated && !reducedMotion()) {
      layer.classList.add("ce-returning");
      setTimeout(() => layer.classList.remove("ce-returning"), 260);
    }
    layer.removeAttribute("transform");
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
    if (!done.dragging) {
      if (cancelled) return;
      if (done.kind === "empty") select([]);
      else if (done.kind === "chip") select(chipId);
      else if (done.id) select(done.id);
      return;
    }
    const at = done.last ? {x: done.last.x, y: done.last.y} : null;
    if (cancelled || !done.valid) {
      putBack(done, !cancelled);
      if (!cancelled && at) {
        const text = done.kind === "chip" ? "A leg of the chip would land on a taken hole. Slide it elsewhere." : "No free place here for this part. Drop on free holes.";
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
    const changed = Object.fromEntries(Object.entries(done.preview ?? {}).filter(([terminal, spec]) => done.origin[terminal] !== spec));
    if (!Object.keys(changed).length) { putBack(done, false); return; }
    commitMove(done.entry.component.id, {op: "move", id: done.entry.component.id, holes: changed}, {at, layer: done.entry.layer, settle: () => putBack(done, true)});
  };

  /**
   * The arrows: the selection moves by one hole, five with Shift. The presses are queued, each one starting from the
   * circuit the previous one drew, so that quick presses add up instead of repeating the same move.
   */
  let nudges = Promise.resolve();
  const nudge = (dr, dc) => { nudges = nudges.then(() => nudgeNow(dr, dc)).catch(() => {}); return nudges; };
  const nudgeNow = async (dr, dc) => {
    await drawnAt(api.circuitEditor.revision);
    if (selection.length !== 1 || !board?.circuit) return;
    const id = selection[0];
    if (id === chipId) {
      if (!dc) return;
      const last = board.columns - board.chip.half + 1;
      const column = Math.max(1, Math.min(last, board.circuit.chip.column + dc));
      if (column === board.circuit.chip.column) { announce("The chip is at the end of the board"); return; }
      await commitMove(chipId, {op: "setChip", column});
      return;
    }
    const entry = board.entry(id);
    if (!entry) return;
    const holes = translate(entry.component.at, dr, dc);
    if (!holes || !board.accepts(entry, holes)) {
      announce(`${id} cannot move there`);
      return;
    }
    await commitMove(id, {op: "move", id, holes});
  };

  const typing = (event) => event.target.closest?.("input, textarea, select, [contenteditable], .terminal, .editor, .cm-editor, .xterm");
  const onKey = (event) => {
    if (!board?.svg.isConnected || typing(event)) return;
    const command = event.ctrlKey || event.metaKey;
    if (command && !event.altKey && (event.key === "z" || event.key === "Z")) {
      event.preventDefault();
      (event.shiftKey ? redo() : undo()).catch(() => {});
      return;
    }
    if (command && !event.altKey && (event.key === "y" || event.key === "Y")) { event.preventDefault(); redo().catch(() => {}); return; }
    if (command || event.altKey) return;
    if (event.key === "Escape") {
      if (gesture?.dragging) { finish(null, true); event.preventDefault(); return; }
      if (selection.length) { select([]); event.preventDefault(); }
      return;
    }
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
    const focus = document.activeElement;
    const control = "button, a[href], input, select, textarea, summary, [role=tab], [tabindex]:not([tabindex='-1'])";
    if (focus && focus !== document.body && !board.container.contains(focus) && focus.matches?.(control)) return;
    if (!selection.length || gesture) return;
    if (event.key === "Enter" && inspector?.focus()) { event.preventDefault(); return; }
    if (event.key === "Delete" || event.key === "Backspace") { event.preventDefault(); removeSelection(); return; }
    const step = {ArrowLeft: [0, -1], ArrowRight: [0, 1], ArrowUp: [-1, 0], ArrowDown: [1, 0]}[event.key];
    if (!step) return;
    event.preventDefault();
    const times = event.shiftKey ? 5 : 1;
    nudge(step[0] * times, step[1] * times);
  };
  document.addEventListener("keydown", onKey);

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
      board.svg.addEventListener("pointerleave", () => { for (const hovered of board.svg.querySelectorAll(".bb-hover")) hovered.classList.remove("bb-hover"); });
      board.onPlaced = (id) => { if (selection.includes(id)) showSelection(); rove(); };
      selection = selection.filter((id) => id === chipId ? Boolean(board.circuit) : board.circuit?.components.some((c) => c.id === id) || board.circuit?.wires.some((w) => w.id === id));
      setHelp();
      showSelection();
      rove();
      inspect();
    },
    /** The board was drawn again for an edit: `changed` lists the parts drawn again. */
    refresh(changed = [], revision = undefined) {
      if (!board) return;
      drawn(revision);
      selection = selection.filter((id) => exists(id) || board.circuit?.components.some((c) => c.id === id) || board.circuit?.wires.some((w) => w.id === id));
      showSelection();
      rove();
      inspect();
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
      inspector?.update(state);
    },
    /** The inspector of the selection (ui/inspector.js): `show({board, selection, layerOf})`, `update(state)`, `focus()`. */
    set inspector(next) { inspector = next; inspect(); },
    /** A part about to be renamed stays selected under its new id. */
    follow(from, to) { selection = selection.map((id) => (id === from ? to : id)); },
    get selection() { return [...selection]; },
    select: (ids) => select(ids),
    remove: (ids) => remove(ids ?? selection),
    undo,
    redo,
  };
};
