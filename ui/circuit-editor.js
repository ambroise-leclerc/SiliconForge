// Circuit editor: selection, moves and deletion on the breadboard view (ADR 0013, docs/CIRCUIT-EDITOR.md).
//
// The page never writes the circuit: every gesture ends in an edit operation sent to the C++ (siliconForge.circuitEditor
// .edit), which validates it, rebuilds the electrical model without stopping the chip and serves the new circuit. The
// breadboard view (ui/breadboard.js) then draws again only what changed. The editor predicts the validity of a gesture
// to guide the hand (holes lit in green or red); the verdict of the C++ prevails, and a refusal puts the part back.
import {Camera} from "./camera.js";

export const createCircuitEditor = (api) => {
  const chipId = ":chip";  // The chip in a selection, which no part id can be: it is selected, moved, never deleted.
  let board = null;       // The board drawn now (ui/breadboard.js), replaced when the view is built again
  let selection = [];     // Ids of the selected parts
  let gesture = null;     // The drag in progress
  let flashNext = false;  // After an undo or a redo, what changed blinks once
  let lastHint = "";
  let undoToast = null;   // The message of the last deletion, whose Undo button takes it back
  let clipboard = null;   // The fragment copied in this page (Ctrl+C), kept from one circuit to the next
  // Whether the last copy reached the system clipboard (#153), and what that clipboard held when it did not (undefined
  // while unknown: it could not be read either). A paste of this page's fragment over other text depends on them.
  let clipboardSynced = false;
  let clipboardPending = false;  // The write is not settled yet: a refusal is not known, a paste of other text waits
  let clipboardSettling;         // Resolved when the last copy is no longer pending
  let clipboardBefore;
  let waitingPaste = null;       // A paste waiting for the pending copy; cancelPaste drops it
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
  let tool = "select";    // The active tool: "select" or "wire" (#121)
  let drawing = null;     // The wire being drawn (#121): {from, pointerId, screen, drag}
  let inspector = null;   // Told of the selection and of each new circuit (ui/inspector.js)

  const reducedMotion = () => window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;
  const icons = {
    undo: '<path d="M5.5 3.5 2.5 6.5l3 3"/><path d="M2.5 6.5h7a4 4 0 0 1 0 8h-3"/>',
    redo: '<path d="m10.5 3.5 3 3-3 3"/><path d="M13.5 6.5h-7a4 4 0 0 0 0 8h3"/>',
    duplicate: '<rect x="5.5" y="5.5" width="8" height="8" rx="1.5"/><path d="M10.5 3.5v-1h-8v8h1"/>',
    delete: '<path d="M2.5 4.5h11"/><path d="M6 4.5V3h4v1.5"/><path d="M4 4.5l.8 9h6.4l.8-9"/>',
    select: '<path d="M3.5 2.5 12.5 8l-4.2 1-2 4.5z"/>',
    hand: '<path d="M6 8V3.5a1 1 0 0 1 2 0V7m0-1.5a1 1 0 0 1 2 0V7m0-.5a1 1 0 0 1 2 0V10c0 2.5-1.5 4-4 4-2 0-3-1-4-3L2.8 8.6a1 1 0 0 1 1.7-1L6 9.5"/>',
    wire: '<circle cx="3.5" cy="12.5" r="1.5"/><circle cx="12.5" cy="3.5" r="1.5"/><path d="M4.6 11.4C6 6.5 10 9.5 11.4 4.6"/>',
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
  // The tools, top left: one active at a time (docs/CIRCUIT-EDITOR.md, "Disposition").
  const toolbar = document.createElement("div");
  toolbar.className = "ce-tools ce-floating";
  toolbar.setAttribute("role", "toolbar");
  toolbar.setAttribute("aria-label", "Tools");
  const toolButtons = [["select", "Select (V)"], ["wire", "Wire (W)"], ["hand", "Hand: drag the view (H)"]].map(([name, label]) => {
    const element = button(name, label, () => setTool(name));
    element.dataset.tool = name;
    element.setAttribute("aria-pressed", String(name === tool));
    return element;
  });
  toolbar.append(...toolButtons);
  const pill = document.createElement("div");
  pill.className = "ce-pill ce-floating";
  pill.hidden = true;
  const pillLimits = document.createElement("span");
  pillLimits.className = "bb-limits";
  const pillId = document.createElement("span");
  pillId.className = "ce-pill-id";
  const duplicateButton = button("duplicate", "Duplicate (Ctrl+D)", () => duplicate());
  const deleteButton = button("delete", "Delete (Del)", () => removeSelection());
  const swatches = document.createElement("div");  // The colours of a selected wire (#121)
  swatches.className = "ce-swatches";
  swatches.setAttribute("role", "group");
  swatches.setAttribute("aria-label", "Wire colour");
  swatches.hidden = true;
  pill.append(pillLimits, pillId, swatches, duplicateButton, deleteButton);
  const live = document.createElement("div");
  live.className = "visually-hidden";
  live.setAttribute("aria-live", "polite");
  live.setAttribute("role", "status");
  const help = document.createElement("div");
  help.className = "ce-help";
  const announce = (text) => { live.textContent = ""; requestAnimationFrame(() => { live.textContent = text; }); };

  // The camera (#127, ui/camera.js): zoom, pan and fit of the board, and its controls at the bottom right.
  /** The box of the selection in board units, null when nothing is selected. */
  const selectionBox = () => (selection.length ? boxOf(selection) : null);
  /** The box around parts in board units, whatever is drawn over their nodes (a wire beyond its holes); null for none. */
  const boxOf = (ids) => {
    if (!board) return null;
    let box = null;
    for (const id of ids) {
      const layer = layerOf(id);
      if (!layer) continue;
      const rect = layer.getBoundingClientRect();
      const a = board.pointIn({clientX: rect.left, clientY: rect.top});
      const b = board.pointIn({clientX: rect.right, clientY: rect.bottom});
      if (!a || !b) continue;
      box = box ? {x0: Math.min(box.x0, a.x), y0: Math.min(box.y0, a.y), x1: Math.max(box.x1, b.x), y1: Math.max(box.y1, b.y)} : {x0: a.x, y0: a.y, x1: b.x, y1: b.y};
    }
    return box ? {x: box.x0, y: box.y0, width: box.x1 - box.x0, height: box.y1 - box.y0} : null;
  };
  const zoomControls = document.createElement("div");
  zoomControls.className = "ce-zoom ce-floating";
  zoomControls.setAttribute("role", "group");
  zoomControls.setAttribute("aria-label", "Zoom");
  const zoomButton = (label, title, onClick, className = "ce-zoom-button") => {
    const element = document.createElement("button");
    element.type = "button";
    element.className = className;
    element.textContent = label;
    element.title = title;
    element.setAttribute("aria-label", title);
    element.addEventListener("click", (event) => { event.stopPropagation(); onClick(); });
    return element;
  };
  const zoomPercent = zoomButton("100%", "Back to 100%", () => camera.reset({animate: true}), "ce-zoom-button ce-zoom-percent");
  zoomControls.append(zoomButton("−", "Zoom out (−)", () => camera.stepOut()), zoomPercent,
                      zoomButton("+", "Zoom in (+)", () => camera.stepIn()), zoomButton("Fit", "Fit to the circuit (F)", () => camera.fit({animate: true}), "ce-zoom-button ce-zoom-fit"));
  let viewMoved = () => {};  // What follows the selection on the screen, once defined
  const camera = Camera.create({
    tool: () => tool,
    dragging: () => Boolean(gesture?.dragging) || Boolean(drawing?.drag),
    selectionBox,
    announce: (text) => announce(text),
    onChange: (state) => { zoomPercent.textContent = `${Math.round(state.scale * 100)}%`; viewMoved(); },
    onResize: () => viewMoved(),
  });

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
  // A part of the circuit counts before it is drawn: its module may still be loading (the first part of a bare board).
  const exists = (id) => id === chipId ? Boolean(board?.circuit)
    : Boolean(board?.entry(id)) || Boolean(board?.circuit?.components.some((part) => part.id === id) || board?.circuit?.wires.some((wire) => wire.id === id));
  const showSelection = () => {
    if (!board) return;
    for (const layer of board.svg.querySelectorAll(".bb-selected")) layer.classList.remove("bb-selected");
    board.overlay.replaceChildren();
    pill.hidden = true;
    clearDock();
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
        // A hit area of 44 units around the handle (a finger), the size of which does not follow the scale either (#127).
        const hit = board.el("rect", {x: x - 22, y: y - 22, width: 44, height: 44, class: "bb-handle-hit", "data-terminal": terminal}, board.overlay);
        board.el("title", {}, hit, `${id} ${terminal}: ${spec}. Drag to move this end only.`);
      }
      // The handles come after every hit area: two ends closer than a finger never hide each other's handle.
      for (const [terminal, spec] of Object.entries(holes)) {
        const {x, y} = board.hole(spec);
        const handle = board.el("rect", {x: x - 4, y: y - 4, width: 8, height: 8, rx: 1.5, class: "bb-handle", "data-terminal": terminal}, board.overlay);
        board.el("title", {}, handle, `${id} ${terminal}: ${spec}. Drag to move this end only.`);
      }
    }
    pillLimits.textContent = entry ? board.limits(entry, holes) : `${board.circuit?.chip?.mcu ?? "Chip"}`.replace(/^./, (c) => c.toUpperCase());
    pillId.textContent = entry ? id : board.circuit?.chipBoard?.mount === "standalone" ? board.circuit.chipBoard.name : `column ${board.circuit?.chip.column}`;
    deleteButton.disabled = id === chipId;
    duplicateButton.disabled = id === chipId;
    showSwatches(entry);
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
  const meets = (a, b) => a.right > b.left && a.left < b.right && a.bottom > b.top && a.top < b.bottom;
  /**
   * Whether a selected part is under `over` on the screen: its box, and for a wire points along it (the box of a curve
   * holds much more). A wire is followed only when its box is there: a whole board may be selected.
   */
  const isUnder = (id, over) => {
    const layer = layerOf(id);
    if (!layer || !meets(layer.getBoundingClientRect(), over)) return false;
    const path = layer.classList.contains("bb-wire") ? layer.querySelector("path") : null;
    const matrix = path?.getScreenCTM();
    if (!matrix) return true;
    const length = path.getTotalLength();
    // A point every 4 px of the screen, each 4 px wide: nothing of the wire passes between two of them.
    const steps = Math.max(1, Math.ceil(length * Math.hypot(matrix.a, matrix.b) / 4));
    for (let i = 0; i <= steps; ++i) {
      const at = path.getPointAtLength(length * i / steps).matrixTransform(matrix);
      if (meets({left: at.x - 2, right: at.x + 2, top: at.y - 2, bottom: at.y + 2}, over)) return true;
    }
    return false;
  };
  /** The dock lets through what it would cover: the selection and its pill (the charter: nothing floats over them). */
  const clearDock = () => {
    const dock = board?.container.querySelector(".ce-dock");
    if (!dock) return;
    const over = dock.getBoundingClientRect();
    dock.classList.toggle("ce-dock-aside", (!pill.hidden && meets(pill.getBoundingClientRect(), over)) || selection.some((id) => isUnder(id, over)));
  };
  const placePill = () => {
    const layer = selection.length > 1 ? board?.overlay.querySelector(".ce-group-frame") : layerOf(selection[0]);
    if (!layer || !board) return;
    let box;
    try { box = layer.getBoundingClientRect(); } catch { return; }
    if (!box.width && !box.height) return;
    const host = board.container.getBoundingClientRect();
    pill.hidden = false;
    const others = [".ce-inspector", ".ce-tools", ".ce-history", ".ce-zoom", ".ce-diag-count"]
      .map((name) => board.container.querySelector(`${name}:not([hidden])`))
      .filter((element) => element && getComputedStyle(element).position === "absolute")
      .map((element) => element.getBoundingClientRect());
    const width = pill.offsetWidth, height = pill.offsetHeight;
    // The pill hangs from its middle bottom (its transform); computed, not measured, while it appears with a movement.
    const at = (x, bottom) => ({left: x - width / 2, right: x + width / 2, top: bottom - height, bottom});
    // Above the selection, else below it, else above or below what is in the way (a drawer as wide as the board has no
    // side to pass by); beside the other floating elements, never under them, and never out of the board.
    const within = (x) => Math.max(host.left + width / 2 + 4, Math.min(x, host.right - width / 2 - 4));
    const spot = (bottom, from) => {
      let x = within(from);
      for (const other of others) {
        if (!meets(at(x, bottom), other)) continue;
        x = within(other.left + other.width / 2 > host.left + host.width / 2 ? other.left - 8 - width / 2 : other.right + 8 + width / 2);
      }
      return {x, bottom, free: !others.some((other) => meets(at(x, bottom), other))};
    };
    const inside = (bottom) => bottom - height >= host.top && bottom <= host.bottom;
    const middle = box.left + box.width / 2;
    // Free of the other floating elements: centred first, then against either side of the board.
    const free = [box.top - 8, box.bottom + 8 + height, ...others.flatMap((other) => [other.top - 8, other.bottom + 8 + height])]
      .filter(inside).flatMap((bottom) => [middle, host.left, host.right].map((from) => spot(bottom, from))).filter((candidate) => candidate.free);
    // Of those, one that leaves the selection in sight: a lone wire is followed, whose box holds much more than it.
    const clear = ({x, bottom}) => selection.length === 1 ? !isUnder(selection[0], at(x, bottom)) : !meets(at(x, bottom), box);
    // Else in the board all the same, as near above the selection as it can (a selection as large as the board).
    const chosen = free.find(clear) ?? free[0] ?? spot(Math.max(host.top + height, Math.min(box.top - 8, host.bottom)), middle);
    pill.style.left = `${chosen.x - host.left}px`;
    pill.style.top = `${chosen.bottom - host.top}px`;
    clearDock();
  };
  viewMoved = () => { if (selection.length && !pill.hidden) placePill(); };
  /**
   * One stop for the board in the order of Tab (a roving tabindex): the selected part, else the first one. Tab and
   * Shift+Tab then go from part to part, and out of the board after the last one.
   */
  const rove = () => {
    if (!board) return;
    const current = layerOf(selection[0]) ?? board.svg.querySelector("[data-id], .bb-chip");
    for (const element of board.svg.querySelectorAll("[data-id], .bb-chip")) {
      const index = element === current ? "0" : "-1";
      if (element.getAttribute("tabindex") !== index) element.setAttribute("tabindex", index);
    }
  };
  const select = (ids, {focus = false} = {}) => {
    const wanted = [...new Set(Array.isArray(ids) ? ids : ids ? [ids] : [])].filter((id) => exists(id));
    const changed = wanted.join() !== selection.join();
    selection = wanted;
    showSelection();
    rove();
    if (focus && selection.length === 1) layerOf(selection[0])?.focus?.({preventScroll: true});
    if (changed) { setHelp(); inspect(); }
    return selection;
  };
  /** The pins of the chip wired to a terminal of a selected part: what the instruments mark among their channels. */
  const selectionPins = () => {
    if (!board) return [];
    // The strips of holes of the nets the selection has a terminal on.
    const strips = new Set();
    for (const id of selection) {
      const at = id === chipId ? null : board.entry(id)?.component.at;
      for (const spec of at && typeof at === "object" ? Object.values(at) : []) {
        const hole = typeof spec === "string" && !board.isPoint(spec) ? board.parse(spec) : null;
        if (typeof spec !== "string" || !(board.isPoint(spec) || (hole && board.exists(hole)))) continue;
        for (const strip of board.net(spec).strips) strips.add(strip);
      }
    }
    const pins = new Set();
    if (strips.size) {
      for (const pin of board.chip.legs.keys()) {
        const hole = board.channelHole(pin);
        if (hole && board.net(hole).strips.some((strip) => strips.has(strip))) pins.add(pin);
      }
    }
    return [...pins].sort();
  };
  let onSelection = null;  // Told of the pins on the nets of the selection, when they change
  let toldPins = "";
  const tellSelection = () => {
    let pins = [];
    try { pins = selectionPins(); } catch { pins = []; }
    if (pins.join() === toldPins) return;
    toldPins = pins.join();
    onSelection?.(pins);
  };
  const inspect = () => {
    tellSelection();
    inspector?.show({board, selection: [...selection], layerOf});
    if (selection.length && !pill.hidden) placePill();  // The card is now where it stays
  };

  // What the agent adds (#134) ---------------------------------------------------------------------------------------
  const awaited = new Set();  // The ids it added that have not had their turn to appear
  const hideAwaited = () => { for (const id of awaited) layerOf(id)?.classList.add("ce-agent-pending"); };
  /** A part is posed as one placed by hand; a wire is stretched from its first end to the other. */
  const poseByAgent = (layer, type) => {
    if (reducedMotion()) return;
    if (type !== "wire") { layer.classList.add("ce-agent-posed"); return; }
    const timing = {duration: 200, easing: "ease-out"};
    for (const path of layer.querySelectorAll("path.bb-wire-outline, path.bb-wire-core")) {
      const length = path.getTotalLength();
      path.animate([{strokeDasharray: `${length} ${length}`, strokeDashoffset: length},
                    {strokeDasharray: `${length} ${length}`, strokeDashoffset: 0}], timing);
    }
    const ends = layer.querySelectorAll("circle.bb-wire-end");
    ends[ends.length - 1]?.animate([{opacity: 0}, {opacity: 0, offset: 0.9}, {opacity: 1}], timing);  // Where it arrives
  };
  const setHelp = (text) => {
    const next = text ?? (drawing ? (drawing.drag ? "Release on a free hole to place the wire · Esc to cancel" : "Click a free hole to end the wire · Esc to cancel")
      : tool === "wire" ? "Click a hole to start a wire · Esc to cancel"
      : selection.includes(chipId) ? "Drag the chip, or use the arrows, to slide it · The chip cannot be deleted"
      : selection.length > 1 ? "Drag a member to move the group · Ctrl+D to duplicate · Shift+R to rotate · Del to delete"
      : selection.length ? "Drag to move · Arrows move by one hole · Shift+R to rotate · Del to delete · Esc to deselect"
      : "Click to select · Drag to move · Drag from a free hole to wire, elsewhere to lasso");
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
    const lit = `${good.join()}!${bad.join()}`;
    if (layer.dataset.lit === lit) return;
    layer.dataset.lit = lit;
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
  const clearTargets = () => { board?.overlay.querySelector(".ce-targets")?.remove(); clearWiring(); };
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
    // The nearest places first: the first valid one is the answer, and the group is checked there only (#135).
    const places = [];
    for (let dr = dr0 - 2; dr <= dr0 + 2; ++dr)
      for (let dc = dc0 - 2; dc <= dc0 + 2; ++dc) {
        const moved = translate({[terminal]: anchor.origin[terminal]}, dr, dc);
        if (!moved) continue;
        const {x, y} = board.hole(moved[terminal]);
        places.push({dr, dc, distance: Math.hypot(x - target.x, y - target.y)});
      }
    for (const {dr, dc} of places.sort((a, b) => a.distance - b.distance)) {
      const found = groupAt(parts, dr, dc, vacate);
      if (found?.valid) return found;
    }
    return groupAt(parts, dr0, dc0, vacate);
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
    if (replaying || event.button !== 0 || !board) return;
    if (ghost) {
      // Placed on release: a press then a drag on the board stretches a dipole from the hole pressed (#124).
      event.stopPropagation();
      event.preventDefault();
      hover = board.pointIn(event);
      followGhost();
      try { board.svg.setPointerCapture(event.pointerId); } catch { /* Synthetic pointer */ }
      gesture = {kind: "ghost", pointerId: event.pointerId, screen: {x: event.clientX, y: event.clientY}, dragging: false, shift: event.shiftKey};
      return;
    }
    if (!board.circuit) return;
    if (gesture) return;
    if (tool !== "wire" && event.target.closest?.(".bb-chip-board[data-draggable]")) return;  // A board of its own is dragged by the view
    const handle = event.target.closest?.(".bb-handle, .bb-handle-hit");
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
    if (event.target.closest?.(".bb-chip") && board.circuit.chipBoard?.mount !== "standalone") {  // A board of its own is moved by the view
      gesture = {kind: "chip", id: chipId, screen: {x: event.clientX, y: event.clientY}, point, dragging: false, pointerId: event.pointerId};
      return;
    }
    // A control of a part (a lever, a key, a knob, the slider of a sensor) keeps its gestures, selected or not: the part is
    // moved by the rest of its drawing, and selected by the focus its control takes.
    const control = event.target.closest?.(".bb-control");
    if (control && tool === "select") {
      const owner = control.closest("[data-plate]")?.dataset.plate ?? control.closest("[data-id]")?.dataset.id;
      if (owner && board.entry(owner) && !selection.includes(owner)) select(owner);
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
    if (ghost && (!gesture || (gesture.kind === "ghost" && !gesture.stretching))) {
      if (gesture?.kind === "ghost" && event.pointerId === gesture.pointerId && stretchable()
          && Math.hypot(event.clientX - gesture.screen.x, event.clientY - gesture.screen.y) >= 4 && ghost.valid) {
        gesture.stretching = true;  // The first terminal stays where it was pressed, the second one follows
        gesture.dragging = true;
      } else {
        if (!frame) frame = requestAnimationFrame(() => { frame = 0; followGhost(); });
        return;
      }
    }
    if (gesture?.kind === "ghost" && gesture.stretching) {
      if (event.pointerId === gesture.pointerId) stretchGhost(hover);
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
        gesture.rect = board.el("rect", {class: "ce-lasso"}, board.world);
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
      placePill();  // The pill follows the chip, and the dock makes way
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
      clearDock();  // The group has moved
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
      if (entry.component.type === "wire") showWireEnd(entry, terminal, found.holes, found.valid);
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
    if (done.kind === "ghost") { if (!cancelled) placeGhost(done.shift).catch(() => {}); return; }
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
    if (!reducedMotion()) for (const id of created) {  // The pose: 1.08 to 1 in 140 ms, once drawn
      const layer = layerOf(id);
      if (!layer) continue;
      layer.classList.add("ce-dropped");
      setTimeout(() => layer.classList.remove("ce-dropped"), 140);
    }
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
  const cancelPaste = () => { clearTimeout(waitingPaste?.timer); waitingPaste = null; };
  const copy = (cut = false) => {
    const ids = selection.filter((id) => id !== chipId);
    if (!ids.length || !board?.circuit) return;
    const fragment = fragmentOf(ids);
    cancelPaste();  // It was asked for the previous copy
    clipboard = fragment;
    clipboardSynced = false;
    clipboardPending = true;
    clipboardBefore = undefined;
    // A copy refused by the system clipboard leaves this page's fragment as the one to paste, unless another copy
    // changes the text there: what it held at the time is kept to tell the two apart.
    // The copy is pending until the write is settled and, when it was refused, until what the clipboard held is known (or
    // known to be unreadable): a paste in between does not guess, it waits.
    let done;
    clipboardSettling = new Promise((resolve) => { done = resolve; });
    const settled = () => { if (clipboard === fragment) clipboardPending = false; done(); };
    const remember = () => {
      const read = navigator.clipboard?.readText?.();
      if (!read) { settled(); return; }
      read.then((text) => { if (clipboard === fragment) clipboardBefore = text; settled(); }, settled);
    };
    const written = navigator.clipboard?.writeText?.(JSON.stringify(fragment));
    if (written) written.then(() => { if (clipboard === fragment) clipboardSynced = true; settled(); }, remember);
    else remember();
    announce(`${cut ? "Cut" : "Copied"} ${ids.length} part${ids.length === 1 ? "" : "s"}`);
    if (cut) remove(ids).catch(() => {});
  };
  /**
   * The fragment a paste of `text` stands for, or null. The text of the system clipboard when it is a fragment, the
   * fragment of this page when there is no text. After a copy the system clipboard refused (#153), the fragment of this
   * page too while the text is the one that was there then (even an older fragment), or is no fragment and could not be
   * compared. A page cannot see a copy made elsewhere: the same text copied again is taken for the old one.
   */
  const fragmentToPaste = (text) => {
    if (!text) return clipboard;
    const refused = clipboard && !clipboardSynced && !clipboardPending;
    if (refused && text === clipboardBefore) return clipboard;
    return parseFragment(text) ?? (refused && clipboardBefore === undefined ? clipboard : null);
  };
  /** Pastes what the text stands for. After a copy in this page, a paste never does nothing without saying why. */
  const paste = (text) => {
    cancelPaste();  // The last paste asked for is the one that counts
    if (!board?.circuit) return;
    // Until the last copy is settled, only its own text is known for what it is. The wait is dropped by whatever changes
    // what the paste was asked for: Escape, another copy, tool, ghost or circuit.
    if (clipboardPending && text && text !== JSON.stringify(clipboard)) {
      const waiting = {epoch: api.state?.circuitEpoch, timer: setTimeout(() => toast("Waiting for the system clipboard before pasting."), 500)};
      waitingPaste = waiting;
      clipboardSettling.then(() => {
        if (waitingPaste !== waiting) return;
        // A redraw keeps the wait; a circuit loaded or chosen since (state.circuitEpoch) drops it.
        if (api.state?.circuitEpoch !== waiting.epoch) { cancelPaste(); return; }
        // A write that succeeded replaced the text this paste came with.
        paste(clipboardSynced ? JSON.stringify(clipboard) : text);
      });
      return;
    }
    const fragment = fragmentToPaste(text);
    if (!fragment && clipboard) {
      toast("Nothing pasted: the system clipboard holds other text.");
      announce("Nothing pasted: the system clipboard holds other text");
    }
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
  const arm = async (fragment, {sticky = false, footprints = {}, onPlaced = null, onDisarm = null} = {}) => {
    disarm();
    const call = ++arming;
    const types = new Set([...fragment.components.map((part) => part.type), ...(fragment.wires.length ? ["wire"] : [])]);
    const renderers = new Map(await Promise.all([...types].map(async (type) => [type, await window.SiliconForge.components.load(type)])));
    if (call !== arming || !board) return;  // Disarmed, or armed with something else, meanwhile
    ghost = {fragment, sticky, footprints, onPlaced, onDisarm, renderers, layer: null, parts: null, placed: null, valid: false, cursor: null};
    drawGhost();
    setHelp(`Click to place${sticky ? " · Shift+click to place several" : ""} · Shift+R to rotate · Esc to cancel`);
    followGhost();
  };
  const drawGhost = () => {
    ghost.layer?.remove();
    ghost.layer = board.el("g", {class: "ce-ghost", "aria-hidden": "true"}, board.world);
    ghost.parts = partsOf(ghost.fragment, ghost.footprints);
    for (const part of ghost.parts)
      part.sketch = board.sketch(part.component ?? {type: "wire", properties: {color: part.wire.color ?? "red"}, view: part.wire.view ?? {}}, part.origin, ghost.layer,
                                 ghost.renderers.get(part.component?.type ?? "wire"));
  };
  const followGhost = () => {
    if (!ghost || !board || gesture?.stretching) return;  // A stretched dipole keeps its first hole
    const point = hover ?? ghost.cursor;  // The pointer, or the cursor of the keyboard
    if (!point) { ghost.layer.setAttribute("visibility", "hidden"); clearTargets(); return; }
    ghost.layer.removeAttribute("visibility");
    const anchor = ghost.parts[0];
    const [terminal] = Object.keys(anchor.origin);
    const found = snapGroup(ghost.parts, anchor, terminal, point, false);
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
      const at = hover && board.world.getScreenCTM() ? new DOMPoint(hover.x, hover.y).matrixTransform(board.world.getScreenCTM()) : null;
      const text = "This place is taken. Move to free holes.";
      toast(text, at ? {at: {x: at.x, y: at.y}} : {});
      announce(text);
      return;
    }
    const armed = ghost;
    const placed = armed.placed;
    if (!(keep && armed.sticky)) disarm();
    else { drawGhost(); followGhost(); }  // Armed again, in its first shape after a stretch
    try {
      const created = await place(armed.parts, placed);
      armed.onPlaced?.(created);
    } catch (error) {
      toast(reason(error));
      announce(reason(error));
    }
  };
  const disarm = () => {
    cancelPaste();
    ++arming;
    if (!ghost) return;
    const gone = ghost;
    gone.layer?.remove();
    ghost = null;
    if (gesture?.kind === "ghost") gesture = null;
    clearTargets();
    setHelp();
    gone.onDisarm?.();
  };
  /** A ghost of one dipole (span or free footprint) can be stretched: pressed on its first hole, released on its last. */
  const stretchable = () => ghost?.parts.length === 1 && Object.keys(ghost.parts[0].origin).length === 2
    && ["span", "free", undefined].includes(ghost.parts[0].entry.footprint?.kind);
  /** The second terminal of a stretched dipole follows the pointer, within its footprint; the first stays. */
  const stretchGhost = (point) => {
    if (!point || !ghost?.placed) return;
    const part = ghost.parts[0];
    const holes = ghost.placed.get(part.id);
    const [first, second] = Object.keys(holes);
    const found = snap(part.entry, holes, second, point, (dr, dc) => {
      const moved = translate({[second]: holes[second]}, dr, dc);
      return moved && {...holes, ...moved};
    }, Infinity);
    if (!found.holes) return;
    ghost.placed = new Map([[part.id, found.holes]]);
    ghost.valid = found.valid && found.holes[first] === holes[first];
    part.sketch.remove();
    part.sketch = board.sketch(part.component ?? {type: "wire", properties: {color: part.wire.color ?? "red"}}, found.holes, ghost.layer,
                               ghost.renderers.get(part.component?.type ?? "wire"));
    ghost.layer.classList.toggle("ce-invalid", !ghost.valid);
    lightHoles(ghost.valid ? Object.values(found.holes) : [], ghost.valid ? [] : Object.values(found.holes));
  };
  /** The arrows move the ghost from hole to hole, from the centre of the board when the pointer is not on it. */
  const moveGhostCursor = (dr, dc) => {
    const start = hover ?? ghost.cursor ?? {x: 36 + (board.columns - 1) * board.pitch / 2, y: 132};
    ghost.cursor = {x: start.x + dc * board.pitch, y: start.y + dr * board.pitch};
    hover = null;
    followGhost();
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
    if (wiringKey(event)) return;
    // Not while a part or a wire is dragged: the part followed would jump when the pointer moves again.
    if (onBoard() && !gesture?.dragging && !drawing?.drag && camera.key(event)) return;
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
      cancelPaste();
      if (ghost) { disarm(); event.preventDefault(); return; }
      if (gesture?.dragging) { finish(null, true); event.preventDefault(); return; }
      if (selection.length) { select([]); event.preventDefault(); }
      return;
    }
    if (ghost && !command) {
      const step = {ArrowLeft: [0, -1], ArrowRight: [0, 1], ArrowUp: [-1, 0], ArrowDown: [1, 0]}[event.key];
      if (step) { event.preventDefault(); const times = event.shiftKey ? 5 : 1; moveGhostCursor(step[0] * times, step[1] * times); return; }
      if (event.key === "Enter") { event.preventDefault(); placeGhost(event.shiftKey).catch(() => {}); return; }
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
    if (event.key === "Enter" && inspector?.focus()) { event.preventDefault(); return; }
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
    if (layer && !selection.length && tool === "select") layer.classList.add("bb-hover");
  };

  // Wire tool (#121) ------------------------------------------------------------------------------------------------
  // A jumper wire is drawn from hole to hole: with the Wire tool (W), by a click on each end or with the arrows and
  // Enter; with the Select tool, by a drag from a free hole or a leg of the chip. The strip under the pointer lights up
  // with what it carries ("D13", "5 V", "GND"); with the Select tool, the whole net does after 300 ms of hovering.
  let pending = null;      // A press on a free hole or a leg with the Select tool: a wire once the pointer moves
  let cursor = "a1";       // The hole of the keyboard cursor of the Wire tool
  let cursorShown = false; // The cursor ring shows once the keyboard is used
  let lastColor = null;    // The colour of the last wire drawn or painted by hand, the first one offered next
  let hovered = null;      // The hole under the pointer with the Select tool, its net lit after 300 ms
  let hoverTimer = 0;
  let suppressClick = false;
  let wiringLayer = null;
  let wireFrame = 0;
  let wirePoint = null;
  const sag = 0.12;  // The sag of a wire being drawn, as a fraction of its length
  const sameHole = "Same hole as the other end";

  /** A group of the drawings of the wire tool, under the handles of the selection; created again with the board. */
  const wiringGroup = (name) => {
    if (!wiringLayer || wiringLayer.ownerSVGElement !== board.svg) {
      wiringLayer = board.el("g", {class: "ce-wiring", "aria-hidden": "true"});
      for (const group of ["ce-halo", "ce-flashes", "ce-preview", "ce-cursor", "ce-tag"]) board.el("g", {class: group}, wiringLayer);
      if (board.overlay.parentNode) board.overlay.before(wiringLayer); else board.world.append(wiringLayer);
    }
    return wiringLayer.querySelector(`:scope > .${name}`);
  };
  const clearWiring = () => {
    if (!wiringLayer || !board) return;
    for (const name of ["ce-halo", "ce-preview", "ce-tag"]) wiringGroup(name).replaceChildren();
  };

  /** The hole within half a pitch of a point of the board, or null. */
  const holeAt = (point) => {
    if (!point) return null;
    const near = board.nearestHole(point);
    if (!board.exists(near)) return null;
    const spec = board.format(near);
    const {x, y} = board.hole(spec);
    return Math.hypot(x - point.x, y - point.y) <= board.pitch / 2 ? spec : null;
  };
  /** For a leg of the chip (its hole e or f): the free hole of its strip nearest to the chip, or null when it is full. */
  const besideLeg = (spec) => {
    const {row, column} = board.parse(spec);
    return [...(row === "f" ? "ghij" : "dcba")].map((name) => `${name}${column}`).find((hole) => !board.taken.has(hole)) ?? null;
  };
  /** The hole under the pointer, or the one of the leg of the chip it is on (its hole e or f), or null. */
  const pointed = (point, target = null) => {
    // The leg under the pointer: its target, or by its box when the board captured the pointer (a drag).
    const leg = target?.closest?.(".bb-leg") ?? (point && [...board.chip.layer.querySelectorAll(".bb-leg")].find((element) => {
      const [x, y, width, height] = ["x", "y", "width", "height"].map((name) => Number(element.getAttribute(name)));
      return point.x >= x - 1 && point.x <= x + width + 1 && point.y >= y - 1 && point.y <= y + height + 1;
    }));
    if (leg?.dataset.point) return `@${leg.dataset.point}`;  // A connector of a board of its own
    return leg ? board.format({row: Number(leg.getAttribute("y")) < board.hole("f1").y ? "f" : "e",
                               column: board.nearestHole({x: Number(leg.getAttribute("x")) + 4, y: 0}).column})
      : holeAt(point);
  };
  /** The hole a gesture aims at: under the pointer, or beside the leg of the chip that it points at. */
  const aimed = (point, target = null) => {
    const spec = pointed(point, target);
    return spec && board.taken.get(spec) === chipId ? besideLeg(spec) : spec;
  };
  const takenBy = (spec) => {
    const owner = board.taken.get(spec);
    if (board.isPoint(spec)) return `A connector takes one wire: ${owner} is on it`;
    return owner === chipId ? "Taken by the chip" : `Taken by ${owner}`;
  };
  /** "26", "24.2": a length in holes as the footprint gives it. */
  const holesLong = (length) => (Math.abs(length - Math.round(length)) < 0.05 ? String(Math.round(length)) : length.toFixed(1));
  /** Whether a wire may go from `from` to `to`, and why not ("Too long: 26 of 24 holes"); `own` is the wire moved. */
  const checkEnd = (from, to, own = null) => {
    if (to === from) return {valid: false, reason: sameHole};
    if (board.taken.has(to) && board.taken.get(to) !== own) return {valid: false, reason: takenBy(to)};
    // A wire to a board of its own is a jumper of 20 cm: up to 60 holes.
    const maximum = board.isPoint(from) || board.isPoint(to) ? 60 : board.circuit?.types?.wire?.footprint?.maximum;
    const length = board.distance(from, to);
    if (maximum !== undefined && length > maximum + 1e-9) return {valid: false, reason: `Too long: ${holesLong(length)} of ${maximum} holes`};
    return {valid: true, reason: ""};
  };
  const isRail = (spec) => /^[TB][+-]/.test(spec);
  /**
   * The colour offered for a new wire: red when an end is on a positive rail, black on a negative one; else the first
   * colour of the palette, from the one of the last wire drawn by hand, that no wire arriving in a strip next to its
   * ends carries.
   */
  const autoColor = (from, to = null) => {
    const ends = [from, to].filter(Boolean);
    if (ends.some((spec) => /^[TB]\+/.test(spec) || /^@5V(-\d+)?$/.test(spec))) return "red";
    if (ends.some((spec) => /^[TB]-/.test(spec) || /^@GND(-\w+)?$/.test(spec))) return "black";
    const near = new Set();
    for (const spec of ends) {
      const strip = board.stripOf(spec);
      near.add(strip);
      const match = /^(top|bottom)(\d+)$/.exec(strip);
      if (match) for (const step of [-1, 1]) near.add(`${match[1]}${Number(match[2]) + step}`);
    }
    const used = new Set((board.circuit?.wires ?? []).filter((wire) => near.has(board.stripOf(wire.from)) || near.has(board.stripOf(wire.to)))
      .map((wire) => wire.color ?? "red"));
    const colours = Object.keys(board.wireColours);
    const first = Math.max(0, colours.indexOf(lastColor));
    for (let index = 0; index < colours.length; ++index) {
      const colour = colours[(first + index) % colours.length];
      if (!used.has(colour)) return colour;
    }
    return colours[first];
  };

  /** Lights strips of holes: a halo over each one, at 35 % of the selection colour. */
  const lightStrips = (strips, group = wiringGroup("ce-halo"), className = "ce-strip") => {
    if (group.classList.contains("ce-halo")) group.replaceChildren();
    for (const strip of new Set(strips)) {
      const holes = board.stripHoles(strip).map((spec) => board.hole(spec));
      const xs = holes.map((point) => point.x), ys = holes.map((point) => point.y);
      const x = Math.min(...xs) - 7, y = Math.min(...ys) - 7;
      board.el("rect", {x, y, width: Math.max(...xs) - x + 7, height: Math.max(...ys) - y + 7, rx: 4, class: className}, group);
    }
  };
  /** The tag above a hole: what its net carries, or why the hole is refused (with a cross on the hole). */
  const showTag = (spec, text, invalid = false) => {
    const group = wiringGroup("ce-tag");
    group.replaceChildren();
    if (!spec) return;
    const {x, y} = board.hole(spec);
    if (invalid) board.el("path", {d: `M ${x - 3} ${y - 3} L ${x + 3} ${y + 3} M ${x + 3} ${y - 3} L ${x - 3} ${y + 3}`, class: "ce-cross"}, group);
    if (!text) return;
    const width = text.length * (invalid ? 5.4 : 6.2) + 12;
    const top = y - 28 < 2 ? y + 10 : y - 28;
    const right = board.svg.viewBox.baseVal?.width || Infinity;
    const left = Math.max(2, Math.min(x - width / 2, right - width - 2));
    const tag = board.el("g", {class: `ce-net-label${invalid ? " invalid" : ""}`}, group);
    board.el("rect", {x: left, y: top, width, height: 17, rx: 4}, tag);
    board.el("text", {x: left + width / 2, y: top + 12, "text-anchor": "middle"}, tag, text);
  };
  /** The wire being drawn: from its first end to the hole it snaps to, or to the pointer, with a slight downward sag. */
  const showPreview = (to, colour) => {
    const group = wiringGroup("ce-preview");
    group.replaceChildren();
    const a = board.hole(drawing.from);
    const length = Math.hypot(to.x - a.x, to.y - a.y);
    // The control point of a quadratic Bézier lies twice as far from the chord as the curve does at its middle.
    const d = `M ${a.x} ${a.y} Q ${(a.x + to.x) / 2} ${(a.y + to.y) / 2 + 2 * sag * length} ${to.x} ${to.y}`;
    board.el("path", {d, class: "ce-preview-outline"}, group);
    board.el("path", {d, class: "ce-preview-core", stroke: board.wireColours[colour] ?? colour}, group);
    for (const end of [a, to]) board.el("circle", {cx: end.x, cy: end.y, r: 2.6, class: "bb-wire-end"}, group);
  };
  /** One image of the Wire tool at a point: the strip under it, and the wire being drawn when there is one. */
  const showWiring = (point, target = null) => {
    const spec = aimed(point, target);
    if (!drawing) {
      if (!spec) { clearWiring(); return; }
      lightStrips([board.stripOf(spec)]);
      if (board.taken.has(spec)) showTag(spec, takenBy(spec), true);
      else showTag(spec, board.net(spec).label);
      return;
    }
    const check = spec ? checkEnd(drawing.from, spec) : null;
    showPreview(check?.valid ? board.hole(spec) : point, autoColor(drawing.from, check?.valid ? spec : null));
    lightStrips([board.stripOf(drawing.from), ...(spec ? [board.stripOf(spec)] : [])]);
    if (!spec) showTag(null);
    else if (check.valid) showTag(spec, board.net(spec).label);
    else if (check.reason === sameHole) showTag(spec, board.net(spec).label);
    else showTag(spec, check.reason, true);
  };
  /** The end of a wire dragged by its handle lights its strip as a new wire does. */
  const showWireEnd = (entry, terminal, holes, valid) => {
    const spec = holes[terminal];
    lightStrips([board.stripOf(spec)]);
    if (valid) showTag(spec, board.net(spec).label);
    else showTag(spec, checkEnd(holes[terminal === "from" ? "to" : "from"], spec, entry.component.id).reason, true);
  };
  const drawCursor = () => {
    if (!board || (!wiringLayer && !cursorShown)) return;
    const group = wiringGroup("ce-cursor");
    group.replaceChildren();
    if (!cursorShown || tool !== "wire") return;
    const {x, y} = board.hole(cursor);
    board.el("rect", {x: x - 6.5, y: y - 6.5, width: 13, height: 13, rx: 3, class: "ce-hole-cursor"}, group);
  };
  const flashStrips = (holes) => {
    const group = wiringGroup("ce-flashes");
    const before = group.childElementCount;
    lightStrips(holes.map((spec) => board.stripOf(spec)), group, "ce-strip ce-strip-flash");
    const added = [...group.children].slice(before);
    setTimeout(() => { for (const rect of added) rect.remove(); }, 400);
  };

  const cancelDrawing = () => {
    if (wireFrame) { cancelAnimationFrame(wireFrame); wireFrame = 0; }
    drawing = null;
    pending = null;
    board?.svg.classList.remove("ce-drawing");
    clearWiring();
    setHelp();
  };
  const startWire = (from, {pointerId = null, screen = null, drag = false} = {}) => {
    drawing = {from, pointerId, screen, drag};
    cursor = from;
    board.svg.classList.add("ce-drawing");
    setHelp();
  };
  /** Sends the new wire; the two strips it joins light up a moment. */
  const placeWire = async (from, to, at = null) => {
    const color = autoColor(from, to);
    cancelDrawing();
    try {
      const {created} = await edit({op: "addWire", from, to, color});
      if (!isRail(from) && !isRail(to)) lastColor = color;
      if (board) flashStrips([from, to]);
      announce(`Wire ${created?.[0] ?? ""} placed from ${from} to ${to}`.replace("  ", " "));
    } catch (error) {
      const text = reason(error);
      if (at) toast(text, {at});
      announce(`Wire not placed: ${text}`);
    }
  };
  const setTool = (name) => {
    if (name !== "select" && name !== "wire" && name !== "hand") throw new Error(`Unknown tool: ${name}`);
    cancelPaste();
    cancelDrawing();
    const changed = tool !== name;
    tool = name;
    for (const element of toolButtons) element.setAttribute("aria-pressed", String(element.dataset.tool === name));
    board?.svg.classList.toggle("ce-tool-wire", name === "wire");
    board?.svg.classList.toggle("ce-tool-hand", name === "hand");
    camera.cancelPan();  // A change of tool in the middle of a drag of the view ends it
    if (name === "wire") select([]);
    else cursorShown = false;
    clearWiring();
    drawCursor();
    setHelp();
    if (changed) announce(name === "wire" ? "Wire tool" : name === "hand" ? "Hand tool" : "Select tool");
    return tool;
  };

  const wiringDown = (event) => {
    suppressClick = false;  // A click that did not come after a drag is not swallowed later
    // An armed ghost takes the press (#124). On a bare board only the Wire tool draws: its first wire makes the circuit.
    if (event.button !== 0 || !board || gesture || ghost || (!board.circuit && tool !== "wire")) return;
    const point = board.pointIn(event);
    if (tool === "wire") {
      // The Wire tool takes every press on the board: no part moves, no button is pressed.
      event.stopImmediatePropagation();
      event.preventDefault();
      if (cursorShown) { cursorShown = false; drawCursor(); }
      const spec = aimed(point, event.target);
      if (!spec) return;
      cursor = spec;
      const screen = {x: event.clientX, y: event.clientY};
      if (!drawing) {
        if (board.taken.has(spec)) { announce(`Hole ${spec}: ${takenBy(spec).toLowerCase()}`); return; }
        startWire(spec, {pointerId: event.pointerId, screen});
        showWiring(point, event.target);
        return;
      }
      const check = checkEnd(drawing.from, spec);
      if (check.valid) placeWire(drawing.from, spec, screen);
      else if (check.reason !== sameHole) announce(check.reason);
      return;
    }
    // The Select tool: a drag from a free hole or a leg of the chip draws a wire; a click stays a click.
    const leg = event.target.closest?.(".bb-leg");
    if (!leg && event.target.closest?.(".bb-handle, .bb-handle-hit, [data-id], [data-plate], .bb-chip")) return;
    const spec = aimed(point, event.target);
    if (!spec || board.taken.has(spec)) return;
    pending = {from: spec, pointerId: event.pointerId, screen: {x: event.clientX, y: event.clientY}};
  };
  const wiringMove = (event) => {
    if (!board?.circuit) return;
    if (pending && event.pointerId === pending.pointerId && !drawing) {
      if (Math.hypot(event.clientX - pending.screen.x, event.clientY - pending.screen.y) < 4) return;
      gesture = null;  // The press draws a wire: it neither selects nor moves anything
      startWire(pending.from, {pointerId: pending.pointerId, screen: pending.screen, drag: true});
      pending = null;
      try { board.svg.setPointerCapture(event.pointerId); } catch { /* Synthetic pointer */ }
    }
    if (drawing || tool === "wire") {
      if (cursorShown) { cursorShown = false; drawCursor(); }
      wirePoint = {point: board.pointIn(event), target: event.target};
      wireFrame ||= requestAnimationFrame(() => {
        wireFrame = 0;
        if (wirePoint?.point && board && (drawing || tool === "wire")) showWiring(wirePoint.point, wirePoint.target);
      });
      return;
    }
    if (!gesture) hoverNet(event);
  };
  const wiringUp = (event) => {
    if (pending?.pointerId === event.pointerId) pending = null;
    if (!drawing || drawing.pointerId !== event.pointerId) return;
    const moved = drawing.screen && Math.hypot(event.clientX - drawing.screen.x, event.clientY - drawing.screen.y) >= 4;
    if (!drawing.drag && !moved) { drawing.pointerId = null; return; }  // A click: the wire waits for its other end
    const spec = aimed(board.pointIn(event));
    const check = spec ? checkEnd(drawing.from, spec) : {valid: false, reason: ""};
    const at = {x: event.clientX, y: event.clientY};
    if (drawing.drag) suppressClick = true;  // Not a click on the leg the wire started from
    if (check.valid) { placeWire(drawing.from, spec, at); return; }
    if (!drawing.drag) { drawing.pointerId = null; return; }  // The Wire tool waits for a click on a free hole
    cancelDrawing();
    if (check.reason && check.reason !== sameHole) {
      const text = `${check.reason}. Drop on a free hole.`;
      toast(text, {at});
      announce(`Wire not placed: ${text}`);
    }
  };
  /** A click after a wire was dragged, or with the Wire tool, does not reach the board (a leg would change its pin). */
  const wiringClick = (event) => {
    if (tool !== "wire" && !suppressClick) return;
    suppressClick = false;
    event.stopPropagation();
  };

  /** With the Select tool, a hole, a leg or a terminal hovered for 300 ms lights its whole net. */
  const hoverNet = (event) => {
    const spec = tool === "select" ? pointed(board.pointIn(event), event.target) : null;
    if (spec === hovered) return;
    hovered = spec;
    clearTimeout(hoverTimer);
    clearWiring();
    if (!spec) return;
    hoverTimer = setTimeout(() => {
      if (hovered !== spec || gesture || drawing || tool !== "select" || !board) return;
      const net = board.net(spec);
      lightStrips(net.strips);
      showTag(spec, net.label);
    }, 300);
  };
  const leaveBoard = () => {
    pending = null;  // Not captured yet: its release outside the board would never come back
    hovered = null;
    clearTimeout(hoverTimer);
    if (!drawing) clearWiring();
  };

  /** A double click on a wire selects every wire of its net. */
  const onDoubleClick = (event) => {
    if (tool !== "select" || !board) return;
    const layer = event.target.closest?.('[data-type="wire"]');
    const entry = layer && board.entry(layer.dataset.id);
    if (!entry) return;
    const net = board.net(entry.component.at.from);
    const strips = new Set(net.strips);
    const ids = board.entries().filter((other) => other.component.type === "wire" && strips.has(board.stripOf(other.component.at.from)))
      .map((other) => other.component.id);
    select(ids);
    announce(`${ids.length} wire${ids.length === 1 ? "" : "s"} of the net${net.label ? ` ${net.label}` : ""} selected`);
  };

  /** The colours of a selected wire, in its pill: a click paints it (setProperty). */
  const showSwatches = (entry) => {
    const wire = entry?.component.type === "wire";
    swatches.hidden = !wire;
    if (!wire) return;
    if (!swatches.childElementCount) {
      for (const [name, value] of Object.entries(board.wireColours)) {
        const swatch = document.createElement("button");
        swatch.type = "button";
        swatch.className = "ce-swatch";
        swatch.dataset.color = name;
        swatch.style.setProperty("--swatch", value);
        const label = name.replace(/^./, (c) => c.toUpperCase());
        swatch.title = label;
        swatch.setAttribute("aria-label", label);
        swatch.addEventListener("click", (event) => { event.stopPropagation(); paint(selection[0], name); });
        swatches.append(swatch);
      }
    }
    const colour = entry.component.properties?.color ?? "red";
    for (const swatch of swatches.children) swatch.setAttribute("aria-pressed", String(swatch.dataset.color === colour));
  };
  /**
   * The context menu of a part, in the native window: the part under the pointer joins the selection it is not in, and
   * the menu offers what the keys do to the selection. A browser keeps its own menu, and so does the bare board.
   */
  let contextShown = null;  // The entries of the menu being shown, for the specs
  const contextMenu = async (event) => {
    if (!api.nativeMenus) return;
    const id = event.target.closest?.("[data-id]")?.dataset.id ?? event.target.closest?.("[data-plate]")?.dataset.plate;
    if (!id || !exists(id)) return;
    event.preventDefault();
    if (!selection.includes(id)) select([id]);
    const wire = selection.length === 1 && board.entry(id)?.component.type === "wire";
    const colour = wire ? board.entry(id).component.properties?.color ?? "red" : null;
    // No shortcut beside the entries: the window would take them for its own, and refuses those without Ctrl, Alt or Cmd.
    const entries = [
      {id: "duplicate", label: "Duplicate"},
      ...(wire ? [] : [{id: "rotate", label: "Rotate a Quarter Turn"}]),
      ...(wire ? [{label: "Colour", items: Object.keys(board.wireColours).map((name) =>
        ({id: `colour.${name}`, label: name.replace(/^./, (c) => c.toUpperCase()), checkable: true, checked: name === colour}))}] : []),
      {separator: true},
      {id: "copy", label: "Copy"},
      {id: "cut", label: "Cut"},
      {separator: true},
      {id: "delete", label: "Delete"},
    ];
    contextShown = entries;
    let chosen = null;
    try {
      chosen = await api.contextMenu(entries, event.clientX, event.clientY);
    } catch (error) {
      console.warn(`No context menu: ${error.message}`);
    } finally {
      contextShown = null;
    }
    if (!chosen || !board) return;
    if (chosen === "duplicate") duplicate();
    else if (chosen === "rotate") rotate();
    else if (chosen === "copy") copy(false);
    else if (chosen === "cut") copy(true);
    else if (chosen === "delete") removeSelection();
    else if (chosen.startsWith("colour.") && selection.length === 1) paint(selection[0], chosen.slice(7));
  };
  const paint = async (id, color) => {
    if (board?.entry(id)?.component.type !== "wire") return;
    try {
      await edit({op: "setProperty", id, name: "color", value: color});
      lastColor = color;
      announce(`${id} is now ${color}`);
    } catch (error) {
      announce(`${id} not painted: ${reason(error)}`);
    }
  };

  /** Moves the keyboard cursor by rows and columns, over the gaps of the rails, and says what the hole carries. */
  const moveCursor = (dr, dc) => {
    if (!board?.circuit) return;
    if (!board.parse(cursor) || !board.exists(board.parse(cursor))) cursor = "a1";
    const where = board.parse(cursor);
    let row = board.rows.indexOf(where.row) + dr, column = where.column + dc;
    const inside = () => row >= 0 && row < board.rows.length && column >= 1 && column <= board.columns;
    while ((dr || dc) && inside() && !board.exists({row: board.rows[row], column})) { row += Math.sign(dr); column += Math.sign(dc); }
    if (inside() && board.exists({row: board.rows[row], column})) cursor = board.format({row: board.rows[row], column});
    cursorShown = true;
    drawCursor();
    showWiring(board.hole(cursor));
    const check = drawing ? checkEnd(drawing.from, cursor) : null;
    const label = check && !check.valid && check.reason !== sameHole ? check.reason
      : board.taken.has(cursor) ? takenBy(cursor).toLowerCase() : board.net(cursor).label;
    announce(`Hole ${cursor}${label ? `, ${label}` : ""}`);
  };
  /** The keys of the tools: V and W, and with the Wire tool the arrows, Enter and Esc. True when the key was used. */
  const wiringKey = (event) => {
    if (event.ctrlKey || event.metaKey || event.altKey || gesture?.dragging) return false;
    const letter = event.key?.length === 1 ? event.key.toLowerCase() : "";
    if (letter === "h") { event.preventDefault(); setTool("hand"); return true; }
    if (event.key === "Escape" && tool === "hand") { setTool("select"); event.preventDefault(); return true; }
    if (letter === "w" || letter === "v") {
      event.preventDefault();
      if (letter === "v" || tool !== "wire") setTool(letter === "w" ? "wire" : "select");
      if (letter === "w") moveCursor(0, 0);
      return true;
    }
    if (event.key === "Escape" && drawing) { cancelDrawing(); event.preventDefault(); announce("Wire cancelled"); return true; }
    if (tool !== "wire") return false;
    if (event.key === "Escape") { setTool("select"); event.preventDefault(); return true; }
    // The arrows and Enter draw only from the board (or from nothing focused): elsewhere they belong to the control.
    const here = event.target === document.body || event.target === document.documentElement
      || (board.container.contains(event.target) && !event.target.closest?.("button, a, [role=tab], [role=toolbar]"));
    if (!here) return false;
    const step = {ArrowLeft: [0, -1], ArrowRight: [0, 1], ArrowUp: [-1, 0], ArrowDown: [1, 0]}[event.key];
    if (step) {
      event.preventDefault();
      const times = event.shiftKey ? 5 : 1;
      moveCursor(step[0] * times, step[1] * times);
      return true;
    }
    if (event.key === "Enter") {
      event.preventDefault();
      cursorShown = true;
      drawCursor();
      if (!drawing) {
        if (board.taken.has(cursor)) { announce(`Hole ${cursor}: ${takenBy(cursor).toLowerCase()}`); return true; }
        startWire(cursor);
        showWiring(board.hole(cursor));
        announce(`Wire from ${cursor}. Move to the other end and press Enter`);
        return true;
      }
      const check = checkEnd(drawing.from, cursor);
      if (check.valid) placeWire(drawing.from, cursor);
      else announce(check.reason);
      return true;
    }
    return false;
  };

  const attachWiring = () => {
    drawing = null;
    pending = null;
    wiringLayer = null;
    hovered = null;
    if (!board.parse(cursor) || !board.exists(board.parse(cursor))) cursor = "a1";  // A smaller board may not have it
    board.svg.classList.toggle("ce-tool-wire", tool === "wire");
    board.svg.classList.toggle("ce-tool-hand", tool === "hand");
    board.svg.addEventListener("pointerdown", wiringDown, true);
    board.svg.addEventListener("pointermove", wiringMove);
    board.svg.addEventListener("pointerup", wiringUp);
    board.svg.addEventListener("pointercancel", (event) => {
      if (pending?.pointerId === event.pointerId) pending = null;
      if (drawing?.drag && drawing.pointerId === event.pointerId) cancelDrawing();
    });
    board.svg.addEventListener("click", wiringClick, true);
    board.svg.addEventListener("dblclick", onDoubleClick);
    board.svg.addEventListener("pointerleave", leaveBoard);
    drawCursor();
  };

  return {
    /** Takes over a new drawing of the board (a new circuit, another chip). The selection survives while its parts do. */
    attach(next, revision) {
      board = next;
      drawn(revision);
      gesture = null;
      for (const element of [toolbar, tools, pill, live, zoomControls]) board.container.append(element);
      // What the next click does is said in the status bar of the window; under the plate where a page has none.
      (document.querySelector(".statusbar [data-slot=help]") ?? board.container).append(help);
      camera.bind(board, board.circuit?.id ?? "bare");
      attachWiring();  // Before the gestures: a press on a free hole may become a wire
      board.svg.addEventListener("pointerdown", onPointerDown, true);
      board.svg.addEventListener("pointermove", onPointerMove);
      board.svg.addEventListener("pointerup", (event) => { if (gesture?.held && event.pointerId === gesture.pointerId) release(); }, true);
      board.svg.addEventListener("pointerup", (event) => finish(event, false));
      board.svg.addEventListener("pointercancel", (event) => finish(event, true));
      board.svg.addEventListener("focusin", onFocus);
      board.svg.addEventListener("pointerover", onHover);
      // A right click disarms what is armed (#124); on a part, it opens the menu of the window.
      board.svg.addEventListener("contextmenu", (event) => { if (ghost) { event.preventDefault(); disarm(); } else contextMenu(event); });
      board.svg.addEventListener("pointerleave", () => {
        for (const hovered of board.svg.querySelectorAll(".bb-hover")) hovered.classList.remove("bb-hover");
        hover = null;
        if (ghost && !gesture) followGhost();
      });
      if (ghost) drawGhost();
      hideAwaited();
      let roving = false;  // Once for all the parts placed in a turn: it walks the whole board (#135)
      board.onPlaced = (id) => {
        if (selection.includes(id)) showSelection();
        if (!roving) { roving = true; queueMicrotask(() => { roving = false; rove(); }); }
        hideAwaited();
      };
      board.onRefused = (text) => { toast(text); announce(text); };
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
      hideAwaited();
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
    /** The pins of the chip on the nets of the selected parts, by name. */
    get selectionPins() { return selectionPins(); },
    /** Called with those pins each time they change: the instruments mark their channels. */
    set onSelection(callback) { onSelection = callback; toldPins = ""; tellSelection(); },
    /** A part about to be renamed stays selected under its new id. */
    follow(from, to) { selection = selection.map((id) => (id === from ? to : id)); },
    get selection() { return [...selection]; },
    /** The active tool: "select" or "wire". */
    get tool() { return tool; },
    setTool: (name) => setTool(name),
    /** The net of a hole: the holes joined to it by the strips and the wires, and what it carries ("D13", "5 V", "GND"). */
    net: (hole) => {
      const where = board && typeof hole === "string" ? board.parse(hole) : null;
      if (!where || !board.exists(where)) return null;  // Not a hole, or one beyond the board or in a gap of a rail
      const {holes, label} = board.net(hole);
      return {holes, label};
    },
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
    /**
     * Lights the whole net of the leg of a pin, as pointing at the leg does: what a channel of the instrument pointed at
     * shows on the board. `null` puts it out. Nothing during a gesture, which has the board for itself.
     */
    lightPinNet(pin) {
      if (!board || gesture || drawing) return false;
      clearWiring();
      const spec = pin === null ? null : board.channelHole?.(pin);
      if (!spec) return false;
      lightStrips(board.net(spec).strips);
      return true;
    },
    /** The entries of the context menu being shown, or null. */
    get contextMenu() { return contextShown; },
    /** Places the armed ghost where it is held now (the dock, on a release over the board); `keep` as Shift+click. */
    placeArmed: (keep = false) => placeGhost(keep),
    /** Moves the armed ghost to a point of the screen, as the pointer does (a drag from the dock). */
    hoverAt: (clientX, clientY) => {
      if (!board) return false;
      const box = board.svg.getBoundingClientRect();
      const inside = clientX >= box.left && clientX <= box.right && clientY >= box.top && clientY <= box.bottom;
      hover = inside ? board.pointIn({clientX, clientY}) : null;
      followGhost();
      return inside;
    },
    /** Whether a part is being dragged on the board, or a ghost carried over it (the dock fades under the pointer). */
    get dragging() { return Boolean(gesture?.dragging) || Boolean(ghost && hover); },
    /** Whether a drag of the person is under way (a part, a wire, a lasso): the board is not drawn again under it. */
    get busy() { return Boolean(gesture?.dragging) || Boolean(drawing?.drag); },
    /**
     * What the agent just did (#134) appears as what the person does: what it added comes in one after the other, 80 ms
     * apart (1.5 s at most for the whole), as the C++ made them all at once, a part with the pose of a part placed by
     * hand and a wire stretched from one end to the other in 200 ms; what it added or changed has a halo of the accent
     * that fades in 1.2 s. The view moves to show it unless the person is handling it. A drag of the person ends first:
     * the board is drawn again after it.
     */
    async showAgentEdit(created, touched = created) {
      for (const id of created) awaited.add(id);  // Hidden as soon as it is drawn, until its turn comes
      const ids = [...new Set([...created, ...touched])];
      try {
        await new Promise((resolve) => setTimeout(resolve, 0));
        for (let attempt = 0; attempt < 3; ++attempt) {
          while (this.busy) await new Promise((resolve) => setTimeout(resolve, 50));
          try { await api.circuitEditor.settled(); break; } catch { /* A drag began meanwhile, or the page is slow */ }
        }
        if (!board) return;
        const shown = ids.filter((id) => layerOf(id));
        if (!shown.length) return;
        hideAwaited();
        if (!gesture && !drawing && !(ghost && hover) && !camera.touched) {
          const view = board.svg.getBoundingClientRect();
          const outside = shown.some((id) => {
            const rect = layerOf(id).getBoundingClientRect();
            return rect.left < view.left || rect.right > view.right || rect.top < view.top || rect.bottom > view.bottom;
          });
          // Nothing to do when what was done is in sight already.
          if (outside) camera.show(boxOf(shown), {animate: !reducedMotion()});
        }
        const step = reducedMotion() ? 0 : Math.min(80, 1500 / shown.length);
        for (const [index, id] of shown.entries()) {
          await new Promise((resolve) => setTimeout(resolve, index ? step : 0));
          awaited.delete(id);
          const layer = layerOf(id);
          if (!layer) continue;
          layer.classList.remove("ce-agent-pending");
          layer.classList.add("ce-agent-new");
          if (created.includes(id)) poseByAgent(layer, board.entry(id)?.component.type);
          setTimeout(() => layer.classList.remove("ce-agent-new", "ce-agent-posed"), 1300);
        }
      } finally {
        for (const id of created) {
          awaited.delete(id);
          layerOf(id)?.classList.remove("ce-agent-pending");
        }
      }
    },
    /** Lights parts of the board while the pointer is on a line of the journal of the agent. */
    highlight(ids, on) {
      for (const id of ids) layerOf(id)?.classList.toggle("ce-agent-lit", Boolean(on));
    },
    /** The camera (#127): `state` ({x, y, scale}), `percent`, `set`, `zoomAtScreen`, `fit`, `fitSelection`, `stepIn`, `stepOut`, `reset`. */
    get camera() { return camera; },
    undo,
    redo,
  };
};
