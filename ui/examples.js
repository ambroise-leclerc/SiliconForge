// The gallery of the examples: each ready-made firmware with its circuit, as a card that shows the parts of the circuit,
// its name and what it demonstrates. A dialog over the window, with a search: it takes nothing from the board, whose
// drops and gestures stay its own, and it scrolls in a small window. Choosing a card loads the example.
"use strict";

window.SiliconForgeExamples = ({api, showError}) => {
  const make = (tag, className, text) => {
    const element = document.createElement(tag);
    if (className) element.className = className;
    if (text !== undefined) element.textContent = text;
    return element;
  };
  const veil = make("div", "pal-veil ex-veil");
  veil.hidden = true;
  const panel = make("div", "pal-panel ex-panel");
  panel.setAttribute("role", "dialog");
  panel.setAttribute("aria-modal", "true");
  panel.setAttribute("aria-label", "Open an example");
  const head = make("div", "pal-head");
  const field = make("input", "pal-search");
  field.type = "text";
  field.placeholder = "Search the examples…";
  field.setAttribute("aria-label", "Search the examples");
  head.append(field, make("kbd", "pal-esc", "Esc"));
  const body = make("div", "ex-body");
  body.setAttribute("role", "group");
  body.setAttribute("aria-label", "Examples");
  panel.append(head, body);
  veil.append(panel);
  let opened = false, opener = null;
  let examples = [], catalog = null;
  const arts = new Map();  // id of an example -> the element that holds its drawing, made once

  /** The parts the circuit of an example uses, drawn as the catalog draws them: five at most. */
  const draw = (example) => {
    if (arts.has(example.id)) return arts.get(example.id);
    const host = make("span", "ex-art");
    host.setAttribute("aria-hidden", "true");
    arts.set(example.id, host);
    const types = (catalog?.types ?? []).filter((entry) => entry.type !== "wire" && (entry.usedIn ?? []).includes(example.circuit)).slice(0, 5);
    const root = host.attachShadow({mode: "open"});
    const sheet = document.createElement("link");
    sheet.rel = "stylesheet";
    sheet.href = "style.css";
    const fit = document.createElement("style");
    fit.textContent = ".bb-preview { width: 40px; height: 40px; display: block; flex: none; } .row { display: flex; align-items: center; justify-content: center; gap: 6px; height: 100%; }";
    const row = make("div", "row");
    root.append(sheet, fit, row);
    (async () => {
      for (const entry of types) {
        try {
          const preview = await window.SiliconForge.components.preview(entry.type, {}, {state: {brightness: 1}});
          preview.removeAttribute("width");
          preview.removeAttribute("height");
          row.append(preview);
        } catch { /* The card keeps its words */ }
      }
    })();
    return host;
  };
  const cards = () => [...body.querySelectorAll(".ex-card")];
  const render = () => {
    const words = field.value.toLowerCase().split(/\s+/).filter(Boolean);
    const kept = examples.filter((example) => words.every((word) => `${example.title} ${example.description} ${example.firmware} ${example.circuit}`.toLowerCase().includes(word)));
    body.replaceChildren(...kept.map((example) => {
      const card = make("button", "ex-card");
      card.type = "button";
      card.dataset.example = example.id;
      card.setAttribute("aria-label", `${example.title}: ${example.description}`);
      card.append(draw(example), make("span", "ex-title", example.title), make("span", "ex-text", example.description), make("span", "ex-file", example.firmware));
      return card;
    }));
    if (!kept.length) body.append(make("p", "sc-none", examples.length ? `No example matches “${field.value}”.` : "No example in this application."));
  };
  const close = () => {
    if (!opened) return;
    opened = false;
    veil.hidden = true;
    veil.remove();
    if (opener?.isConnected) opener.focus({preventScroll: true});
  };
  /**
   * Opens the gallery; resolved once the cards are there. `from` is what the focus goes back to when it closes: the
   * control that opened it, which a click does not always focus (WebKit).
   */
  const open = async (from = null) => {
    if (opened) return;
    opener = from ?? document.activeElement;
    opened = true;
    document.body.append(veil);
    veil.hidden = false;
    field.value = "";
    field.focus();
    try {
      if (!examples.length) examples = await api.examples();
      // The catalog draws the cards: asked again at the next opening when it did not come, and the drawings made without it go.
      if (!catalog) { catalog = await api.catalog().catch(() => null); if (catalog) arts.clear(); }
    } catch (error) { examples = []; console.warn(error.message ?? error); }
    if (opened) render();
  };
  const choose = async (id) => {
    close();
    try { await api.loadExample(id); showError?.(null); } catch (error) { showError?.(error); }
  };
  field.addEventListener("input", render);
  body.addEventListener("click", (event) => { const card = event.target.closest(".ex-card"); if (card) choose(card.dataset.example); });
  panel.addEventListener("keydown", (event) => {
    // The keys of the dialog are its own: none of them reaches the shortcuts of the application (R resets, S steps...).
    event.stopPropagation();
    const list = cards(), at = list.indexOf(document.activeElement);
    if (event.key === "Escape") { event.preventDefault(); event.stopPropagation(); if (field.value) { field.value = ""; render(); field.focus(); } else close(); return; }
    // The focus stays in the dialog: after the last card comes the field, and before the field the last card.
    if (event.key === "Tab") {
      const stops = [field, ...list], index = stops.indexOf(document.activeElement);
      event.preventDefault();
      stops[(index + (event.shiftKey ? -1 : 1) + stops.length) % stops.length].focus();
      return;
    }
    // The arrows go over the cards, as they are laid out; Enter in the field opens the first one.
    const columns = Math.max(1, list.filter((card) => card.offsetTop === list[0]?.offsetTop).length);
    const step = {ArrowRight: 1, ArrowLeft: -1, ArrowDown: columns, ArrowUp: -columns}[event.key];
    if (step !== undefined && (at >= 0 || event.key === "ArrowDown") && list.length) {
      event.preventDefault();
      const next = at < 0 ? 0 : at + step;
      if (next < 0) field.focus(); else list[Math.min(next, list.length - 1)].focus();
    } else if (event.key === "Enter" && document.activeElement === field && list.length) { event.preventDefault(); choose(list[0].dataset.example); }
  });
  veil.addEventListener("pointerdown", (event) => { if (event.target === veil) close(); });
  return {
    open, close,
    get isOpen() { return opened; },
    get element() { return panel; },
    /** The ids of the examples shown, in order. */
    get shown() { return cards().map((card) => card.dataset.example); },
  };
};
