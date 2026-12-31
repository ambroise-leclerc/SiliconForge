// The gallery of the examples: each ready-made firmware with its circuit, as a card that shows the circuit as the
// breadboard draws it (its parts alone where the board cannot be drawn), its name and what it demonstrates. A dialog over the window, with a search: it takes nothing from the board, whose
// drops and gestures stay its own, and it scrolls in a small window. Choosing a card loads the example.
import {createBreadboardView} from "./breadboard.js";
import {make} from "./dom.js";
import {Environments} from "./environments.js";

export const createExamples = ({api, showError}) => {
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
  let leading = null;  // The environment whose examples come first, when another one than that of the window was asked for
  const arts = new Map();  // id of an example -> the element that holds its drawing, made once
  const starts = new Map();  // That element -> what draws it, until it has been in sight
  // Where the drawings wait while their card is not shown (a search, the gallery closed): still in the page, since a
  // board leaves out the parts that load once it is out of it.
  const stash = make("div", "ex-stash");
  stash.hidden = true;
  const keepDrawings = () => { if (!stash.isConnected) document.body.append(stash); stash.append(...arts.values()); };
  const inSight = new IntersectionObserver((entries) => {
    for (const entry of entries) {
      if (!entry.isIntersecting) continue;
      inSight.unobserve(entry.target);
      const start = starts.get(entry.target);
      starts.delete(entry.target);
      start?.();
    }
  }, {root: body, rootMargin: "120px"});

  // What a board drawn for a picture is told and asked: nothing runs behind it.
  const still = {pin: () => null, cycle() {}, forced: () => "", setPin() {}, channels: () => [], channelName: () => "", hoverChannel() {}, toggleChannel() {},
                 setComponent: async () => {}, screen: () => null, setView: async () => {}, moveBoard: async () => {}, reset: async () => {}};
  /** The circuit of an example on its breadboard, as the Breadboard view draws it, scaled to the card. False when it cannot be. */
  const drawBoard = async (example, root, row) => {
    try {
      const {chip, circuit} = await api.exampleView(example.id);
      if (!chip || !circuit || !createBreadboardView) return false;
      const frame = make("div", "board");
      root.append(frame);
      createBreadboardView(frame, chip, still, circuit);
      const svg = frame.querySelector("svg");
      if (!svg) { frame.remove(); return false; }
      svg.removeAttribute("width");
      svg.removeAttribute("height");
      svg.removeAttribute("style");
      row.remove();
      return true;
    } catch (error) { console.warn(`examples: ${example.id}: ${error.message ?? error}`); return false; }
  };
  /** The circuit of an example, drawn once: on its breadboard, else the parts it uses as the catalog draws them (five at most). */
  const draw = (example) => {
    if (arts.has(example.id)) return arts.get(example.id);
    const {host, start} = picture(example);
    arts.set(example.id, host);
    // Drawn when the card comes in sight: a board is hundreds of shapes, and the gallery has a card an example.
    starts.set(host, start);
    return host;
  };
  /** A drawing of the circuit of an example: the element that holds it, and what draws it once that is in the page. */
  const picture = (example) => {
    const host = make("span", "ex-art");
    host.setAttribute("aria-hidden", "true");
    host.inert = true;  // A picture: nothing in it takes a click or the focus
    const types = (catalog?.types ?? []).filter((entry) => entry.type !== "wire" && (entry.usedIn ?? []).includes(example.circuit)).slice(0, 5);
    const root = host.attachShadow({mode: "open"});
    const sheet = document.createElement("link");
    sheet.rel = "stylesheet";
    sheet.href = "style.css";
    const fit = document.createElement("style");
    fit.textContent = ".bb-preview { width: 40px; height: 40px; display: block; flex: none; } .row { display: flex; align-items: center; justify-content: center; gap: 6px; height: 100%; }"
      + " .board { height: 100%; display: flex; align-items: center; justify-content: center; } .board > svg { display: block; width: 100%; height: 100%; }"
      + " .board > :not(svg) { display: none; }";
    const row = make("div", "row");
    root.append(sheet, fit, row);
    const start = async () => {
      if (await drawBoard(example, root, row)) { host.dataset.drawn = "board"; return; }
      host.dataset.drawn = "parts";
      for (const entry of types) {
        try {
          const preview = await window.SiliconForge.components.preview(entry.type, {}, {state: {brightness: 1}});
          preview.removeAttribute("width");
          preview.removeAttribute("height");
          row.append(preview);
        } catch { /* The card keeps its words */ }
      }
    };
    return {host, start};
  };
  const cards = () => [...body.querySelectorAll(".ex-card")];
  const render = () => {
    const words = field.value.toLowerCase().split(/\s+/).filter(Boolean);
    keepDrawings();
    const kept = examples.filter((example) => words.every((word) => `${example.title} ${example.description} ${example.firmware} ${example.circuit}`.toLowerCase().includes(word)));
    const cardOf = (example) => {
      const card = make("button", "ex-card");
      card.type = "button";
      card.dataset.example = example.id;
      card.setAttribute("aria-label", `${example.title}: ${example.description}`);
      card.append(draw(example), make("span", "ex-title", example.title), make("span", "ex-text", example.description), make("span", "ex-file", example.firmware));
      return card;
    };
    // The gallery follows the environment of the window (#313): its examples first, then those of each other
    // environment, under its name when there is more than one kind to tell apart.
    const environments = Environments;
    const first = environments.get(leading) ?? environments.current;
    const kinds = [first, ...environments.all.filter((kind) => kind !== first)]
      .map((kind) => ({kind, own: kept.filter((example) => kind.examples(example))})).filter(({own}) => own.length);
    const placed = new Set(kinds.flatMap(({own}) => own));
    const rest = kept.filter((example) => !placed.has(example));  // Of no environment the page knows
    body.replaceChildren();
    for (const {kind, own} of kinds) {
      if (kinds.length > 1 || rest.length) {
        const heading = make("h3", "ex-kind", kind.title);
        heading.dataset.environment = kind.id;
        body.append(heading);
      }
      body.append(...own.map(cardOf));
    }
    body.append(...rest.map(cardOf));
    for (const host of body.querySelectorAll(".ex-art")) if (starts.has(host)) inSight.observe(host);
    if (!kept.length) body.append(make("p", "sc-none", examples.length ? `No example matches “${field.value}”.` : "No example in this application."));
  };
  const close = () => {
    if (!opened) return;
    opened = false;
    veil.hidden = true;
    keepDrawings();
    veil.remove();
    if (opener?.isConnected) opener.focus({preventScroll: true});
  };
  /**
   * Opens the gallery; resolved once the cards are there. `from` is what the focus goes back to when it closes: the
   * control that opened it, which a click does not always focus (WebKit). With `environment`, the examples of that
   * environment come first, in place of those of the environment of the window.
   */
  const open = async (from = null, {environment = null} = {}) => {
    if (opened) return;
    leading = environment;
    opener = from ?? document.activeElement;
    opened = true;
    document.body.append(veil);
    veil.hidden = false;
    field.value = "";
    field.focus();
    await ready();
    if (opened) render();
  };
  /** Asks the application for the examples and the catalog that draws them, once. */
  const ready = async () => {
    try {
      if (!examples.length) examples = await api.examples();
      // The catalog draws the cards: asked again at the next opening when it did not come, and the drawings made without it go.
      if (!catalog) { catalog = await api.catalog().catch(() => null); if (catalog) { stash.replaceChildren(); arts.clear(); starts.clear(); } }
    } catch (error) { examples = []; console.warn(error.message ?? error); }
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
    open, close, ready,
    /** The circuit of an example, drawn for another place than the gallery: {host, start}. After `ready`. */
    picture,
    get isOpen() { return opened; },
    get element() { return panel; },
    /** The ids of the examples shown, in order. */
    get shown() { return cards().map((card) => card.dataset.example); },
  };
};
