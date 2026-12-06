// What the circuit says about itself (#128, docs/CIRCUIT-EDITOR.md, "Les diagnostics en direct"): a badge of 14 px at the
// corner of the part in trouble, a bubble with the message and the correction as a button (hovered, it is shown as a ghost on
// the board; clicked, it is one edit), a counter in the bar of the canvas, F8 and Shift+F8 from one to the next.
//
// The C++ works everything out (src/circuit/Diagnostics.cpp, pushed with the state when the list changes, once a
// diagnostic held 150 ms of simulated time): this page shows, and sends the correction it was given as an ordinary edit.
"use strict";

window.SiliconForgeDiagnostics = ({api, editor, camera}) => {
  const icons = {
    error: '<circle cx="7" cy="7" r="6"/><path d="M4.6 4.6l4.8 4.8M9.4 4.6l-4.8 4.8"/>',
    warning: '<path d="M7 1.6l5.8 10.2H1.2z"/><path d="M7 5.6v3M7 10.2v.4"/>',
    info: '<circle cx="7" cy="7" r="6"/><path d="M7 6.2v3.6M7 4.2v.4"/>',
  };
  const icon = (severity, size = 14) => `<svg viewBox="0 0 14 14" width="${size}" height="${size}" style="width:${size}px;height:${size}px" aria-hidden="true">${icons[severity]}</svg>`;
  const $make = (tag, className, text) => {
    const element = document.createElement(tag);
    if (className) element.className = className;
    if (text !== undefined) element.textContent = text;
    return element;
  };
  const live = $make("div", "visually-hidden");
  live.setAttribute("aria-live", "polite");
  live.setAttribute("role", "status");
  const announce = (text) => { live.textContent = ""; requestAnimationFrame(() => { live.textContent = text; }); };

  let board = null;
  let list = [];               // The diagnostics shown now
  let revision = -1;
  let current = -1;            // The diagnostic whose bubble is open
  let lastDrag = -Infinity;
  let previewLayer = null;
  const layer = $make("div", "ce-diags");
  layer.setAttribute("role", "group");
  layer.setAttribute("aria-label", "Issues of the circuit");
  const bubble = $make("div", "ce-diag-bubble ce-floating");
  bubble.hidden = true;
  bubble.setAttribute("role", "group");
  const counter = $make("button", "ce-diag-count ce-floating");
  counter.type = "button";
  counter.hidden = true;
  counter.setAttribute("aria-haspopup", "true");
  const menu = $make("div", "ce-diag-list ce-floating");
  menu.hidden = true;
  menu.setAttribute("role", "menu");
  menu.setAttribute("aria-label", "Issues");

  const reduced = () => window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;
  const partLayer = (id) => board?.entry(id)?.layer ?? board?.svg.querySelector(`[data-id="${CSS.escape(id)}"]`);
  const worst = (items) => items.some((item) => item.severity === "error") ? "error" : items.some((item) => item.severity === "warning") ? "warning" : "info";

  // The badges ------------------------------------------------------------------------------------------------------------
  const anchorOf = (diagnostic) => {
    for (const id of diagnostic.components) {
      const element = partLayer(id);
      if (!element?.isConnected) continue;
      const box = element.getBoundingClientRect();
      if (box.width || box.height) return {x: box.right, y: box.top};
    }
    // A diagnostic without a part (a short between a pin and a rail): on its first hole.
    for (const hole of diagnostic.holes) {
      try {
        const point = board.hole(hole);
        const screen = new DOMPoint(point.x, point.y).matrixTransform(board.world.getScreenCTM());
        return {x: screen.x + 6, y: screen.y - 6};
      } catch { /* Not a hole of this board */ }
    }
    return null;
  };
  const place = () => {
    if (!board) return;
    const host = board.container.getBoundingClientRect();
    // No badge while a part is dragged, nor in the 300 ms after: no warning on a circuit being built.
    const hidden = Boolean(api.circuitEditor.dragging) || performance.now() - lastDrag < 300;
    if (api.circuitEditor.dragging) lastDrag = performance.now();
    layer.classList.toggle("ce-diags-hidden", hidden);
    for (const badge of layer.querySelectorAll(".ce-diag")) {
      const diagnostic = list[Number(badge.dataset.index)];
      const at = diagnostic && anchorOf(diagnostic);
      badge.hidden = !at;
      if (at) { badge.style.left = `${at.x - host.left - 7}px`; badge.style.top = `${at.y - host.top - 7}px`; }
    }
    if (!bubble.hidden && current >= 0) placeBubble();
  };
  const placeBubble = () => {
    const badge = layer.querySelector(`.ce-diag[data-index="${current}"]`);
    const host = board.container.getBoundingClientRect();
    const at = badge && !badge.hidden ? badge.getBoundingClientRect() : null;
    if (!at) { bubble.style.left = "50%"; bubble.style.top = "48px"; return; }
    bubble.style.left = `${Math.min(Math.max(at.left - host.left, 8), host.width - 300)}px`;
    bubble.style.top = `${at.bottom - host.top + 6}px`;
  };
  const halo = () => {
    for (const element of board?.svg.querySelectorAll("[class*='ce-diag-halo']") ?? []) element.classList.remove("ce-diag-halo-error", "ce-diag-halo-warning", "ce-diag-halo-info");
    board?.svg.querySelector(".ce-diag-holes")?.remove();
    if (!board) return;
    // Below the handles, and below the plates that stay the last of the drawing: before the layer of the selection.
    const holes = board.el("g", {class: "ce-diag-holes", "aria-hidden": "true"});
    board.overlay.parentNode ? board.overlay.before(holes) : board.world.append(holes);
    for (const diagnostic of list) {
      for (const id of diagnostic.components) partLayer(id)?.classList.add(`ce-diag-halo-${diagnostic.severity}`);
      for (const spec of diagnostic.holes) {
        try {
          const at = board.hole(spec);
          board.el("circle", {cx: at.x, cy: at.y, r: 7, class: `ce-diag-hole ${diagnostic.severity}`}, holes);
        } catch { /* Not a hole of this board */ }
      }
    }
  };
  const render = () => {
    layer.replaceChildren(...list.map((diagnostic, index) => {
      const badge = $make("button", `ce-diag ${diagnostic.severity}`);
      badge.type = "button";
      badge.dataset.index = String(index);
      badge.dataset.rule = diagnostic.rule;
      badge.innerHTML = icon(diagnostic.severity);
      badge.setAttribute("aria-label", `${diagnostic.severity === "error" ? "Error" : diagnostic.severity === "warning" ? "Warning" : "Note"}: ${diagnostic.message}`);
      badge.addEventListener("pointerenter", () => open(index, {focus: false}));
      badge.addEventListener("focus", () => open(index, {focus: false}));
      badge.addEventListener("click", () => open(index, {focus: true}));
      return badge;
    }));
    counter.hidden = list.length === 0;
    counter.className = `ce-diag-count ce-floating ${worst(list)}`;
    counter.innerHTML = `${icon(worst(list), 12)}<span>${list.length} issue${list.length === 1 ? "" : "s"}</span>`;
    counter.setAttribute("aria-label", `${list.length} issue${list.length === 1 ? "" : "s"}. Show the list`);
    if (current >= list.length) closeBubble();
    halo();
    place();
    if (!menu.hidden) fillMenu();
  };

  // The bubble ------------------------------------------------------------------------------------------------------------
  const operations = (operation) => (operation?.op === "batch" ? operation.operations.flatMap(operations) : [operation]);
  const clearPreview = () => { previewLayer?.remove(); previewLayer = null; };
  /** The parts a correction adds, drawn as a ghost on the board: what the click would do. */
  const preview = async (operation) => {
    clearPreview();
    if (!board) return;
    const adds = operations(operation).filter((step) => step.op === "add");
    await Promise.all(adds.map((step) => window.SiliconForge.components.load(step.type)));
    clearPreview();
    previewLayer = board.el("g", {class: "ce-ghost ce-diag-preview", "aria-hidden": "true"}, board.world);
    for (const step of adds)
      board.sketch({type: step.type, properties: step.properties ?? {}}, step.at, previewLayer);
  };
  const closeBubble = () => { bubble.hidden = true; current = -1; clearPreview(); };
  const apply = async (diagnostic) => {
    clearPreview();
    closeBubble();
    try {
      await api.circuitEditor.edit(diagnostic.fix.operation);
      announce(`${diagnostic.fix.label}: done`);
    } catch (error) { announce(error.message ?? String(error)); }
  };
  const ignore = async (diagnostic) => {
    closeBubble();
    // One edit for every component the diagnostic names: one undo takes them all back.
    const operations = diagnostic.components.filter((id) => board?.entry(id)).map((id) => {
      const ignored = [...new Set([...(board.part(id)?.view?.ignored ?? []), diagnostic.rule])];
      return {op: "setView", id, view: {ignored}};
    });
    if (!operations.length) return;
    try {
      await api.circuitEditor.edit(operations.length === 1 ? operations[0] : {op: "batch", operations});
      announce("Ignored for this component");
    } catch (error) { announce(error.message ?? String(error)); }
  };
  const open = (index, {focus = false} = {}) => {
    const diagnostic = list[index];
    if (!diagnostic || !board) return;
    clearTimeout(open.timer);
    current = index;
    bubble.replaceChildren();
    const head = $make("div", `ce-diag-head ${diagnostic.severity}`);
    head.innerHTML = icon(diagnostic.severity);
    head.append($make("span", "ce-diag-message", diagnostic.message));
    bubble.append(head);
    const actions = $make("div", "ce-diag-actions");
    if (diagnostic.fix) {
      const fix = $make("button", "ce-diag-fix", diagnostic.fix.label);
      fix.type = "button";
      fix.addEventListener("pointerenter", () => preview(diagnostic.fix.operation));
      fix.addEventListener("focus", () => preview(diagnostic.fix.operation));
      fix.addEventListener("pointerleave", clearPreview);
      fix.addEventListener("blur", clearPreview);
      fix.addEventListener("click", () => apply(diagnostic));
      actions.append(fix);
    }
    if (diagnostic.components.some((id) => board.entry(id))) {
      const skip = $make("button", "ce-diag-ignore", "Ignore");
      skip.type = "button";
      skip.title = "Do not warn about this rule for this component again";
      skip.addEventListener("click", () => ignore(diagnostic));
      actions.append(skip);
    }
    if (actions.children.length) bubble.append(actions);
    bubble.hidden = false;
    placeBubble();
    if (focus) (actions.querySelector("button") ?? layer.querySelector(`.ce-diag[data-index="${index}"]`))?.focus();
  };
  const leave = () => { open.timer = setTimeout(() => { if (!bubble.matches(":hover, :focus-within") && !layer.matches(":focus-within")) closeBubble(); }, 250); };
  layer.addEventListener("pointerleave", leave);
  bubble.addEventListener("pointerleave", leave);
  bubble.addEventListener("keydown", (event) => { if (event.key === "Escape") { event.stopPropagation(); const badge = layer.querySelector(`.ce-diag[data-index="${current}"]`); closeBubble(); badge?.focus(); } });
  layer.addEventListener("keydown", (event) => { if (event.key === "Escape" && !bubble.hidden) { event.stopPropagation(); closeBubble(); } });

  // The counter and the list -----------------------------------------------------------------------------------------------
  const goTo = async (index) => {
    const diagnostic = list[index];
    if (!diagnostic) return;
    const ids = diagnostic.components.filter((id) => board.entry(id));
    if (ids.length) {
      api.circuitEditor.select(ids);
      camera?.fitSelection({animate: !reduced()});
    }
    open(index, {focus: true});
    announce(diagnostic.message);
  };
  const fillMenu = () => {
    menu.replaceChildren(...list.map((diagnostic, index) => {
      const row = $make("button", `ce-diag-row ${diagnostic.severity}`);
      row.type = "button";
      row.setAttribute("role", "menuitem");
      row.innerHTML = icon(diagnostic.severity);
      row.append($make("span", "", diagnostic.message));
      row.addEventListener("click", () => { menu.hidden = true; counter.setAttribute("aria-expanded", "false"); goTo(index); });
      return row;
    }));
  };
  counter.addEventListener("click", (event) => {
    event.stopPropagation();
    menu.hidden = !menu.hidden;
    counter.setAttribute("aria-expanded", String(!menu.hidden));
    if (!menu.hidden) { fillMenu(); menu.querySelector("button")?.focus(); }
  });
  menu.addEventListener("keydown", (event) => {
    if (event.key === "Escape") { event.stopPropagation(); menu.hidden = true; counter.setAttribute("aria-expanded", "false"); counter.focus(); return; }
    const rows = [...menu.querySelectorAll("button")];
    const at = rows.indexOf(document.activeElement);
    if (event.key === "ArrowDown") { event.preventDefault(); rows[(at + 1) % rows.length]?.focus(); }
    if (event.key === "ArrowUp") { event.preventDefault(); rows[(at - 1 + rows.length) % rows.length]?.focus(); }
  });
  document.addEventListener("pointerdown", (event) => { if (!menu.hidden && !menu.contains(event.target) && event.target !== counter && !counter.contains(event.target)) menu.hidden = true; }, true);
  // F8 and Shift+F8: the next and the previous diagnostic.
  document.addEventListener("keydown", (event) => {
    if (event.key !== "F8" || !board?.svg.isConnected || !list.length) return;
    if (event.target.closest?.("input, textarea, select, [contenteditable], .terminal, .editor, .cm-editor, .xterm")) return;
    event.preventDefault();
    const next = (current + (event.shiftKey ? -1 : 1) + list.length) % list.length;
    goTo(current < 0 && event.shiftKey ? list.length - 1 : next);
  });
  setInterval(() => { if (board?.svg.isConnected && list.length) place(); }, 100);

  return {
    /** Shows the diagnostics over a new drawing of the board. */
    attach(next) {
      board = next;
      for (const element of [layer, bubble, counter, menu, live]) board.container.append(element);
      closeBubble();
      render();
    },
    /** A frame of the state: the list is drawn again when its revision changed. */
    update(state) {
      if (!board || state.diagnosticsRevision === revision) return;
      revision = state.diagnosticsRevision;
      list = state.diagnostics ?? [];
      const shown = current >= 0 ? list[current]?.rule : null;
      render();
      if (shown && list[current]?.rule !== shown) closeBubble();
    },
    /** The board was drawn again for an edit: the halos and the badges follow it. */
    refresh() { if (board) { halo(); place(); } },
    get diagnostics() { return structuredClone(list); },
    get badges() { return [...layer.querySelectorAll(".ce-diag")]; },
    get bubble() { return bubble.hidden ? null : bubble; },
    get counter() { return counter.hidden ? null : counter; },
    get previewing() { return previewLayer !== null; },
    open: (index) => open(index, {focus: false}),
    next: () => document.dispatchEvent(new KeyboardEvent("keydown", {key: "F8", bubbles: true, cancelable: true})),
    goTo,
  };
};
