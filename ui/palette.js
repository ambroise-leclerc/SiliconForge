// The palette of the catalog (#125, docs/CIRCUIT-EDITOR.md, "La palette du catalogue"): find any part in three keystrokes,
// or browse a catalog set in order. A dialog over the breadboard with the search field, the categories, the list and the
// preview of the part in light; choosing arms the part under the pointer as the dock does (ui/catalog.js).
// The search is a pure function (ui/palette-search.js).
import {PaletteSearch} from "./palette-search.js";

export const createPalette = ({api, arm, board, typing, onChoose = () => {}}) => {
  const Search = PaletteSearch;
  const reduced = () => window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;
  const $make = (tag, className, text) => {
    const element = document.createElement(tag);
    if (className) element.className = className;
    if (text !== undefined) element.textContent = text;
    return element;
  };

  let catalog = null;
  let parts = null;            // The catalog of the components, which the boards are added to
  let injected = false;        // A spec gave its own catalog
  let results = [];            // The rows of the list, in order: {type, name, label, properties, marks}
  let category = "";           // The category chosen in the column ("" = All)
  let active = -1;             // The row in the light
  let opener = null;           // What had the focus before
  let recents = [];
  let previewTimer = 0;
  let previewFrame = 0;
  let previewToken = 0;
  let opened = false;
  let waiting = [];            // The nodes of a long list not built yet, in order: functions that make them
  const thumbnails = new Map();   // Key -> the <svg> markup drawn, kept

  // The structure ----------------------------------------------------------------------------------------------------------
  const veil = $make("div", "pal-veil");
  veil.hidden = true;
  const panel = $make("div", "pal-panel");
  panel.setAttribute("role", "dialog");
  panel.setAttribute("aria-modal", "true");
  panel.setAttribute("aria-label", "Component catalog");
  const head = $make("div", "pal-head");
  const field = $make("input", "pal-search");
  field.type = "text";
  field.placeholder = "Search components… (> for commands)";
  field.setAttribute("role", "combobox");
  field.setAttribute("aria-label", "Search components");
  field.setAttribute("aria-controls", "pal-list");
  field.setAttribute("aria-expanded", "true");
  field.setAttribute("aria-autocomplete", "list");
  field.autocomplete = "off";
  field.spellcheck = false;
  const escape = $make("kbd", "pal-esc", "Esc");
  head.append($make("span", "pal-glass", "⌕"), field, escape);
  const body = $make("div", "pal-body");
  const categories = $make("div", "pal-categories");
  categories.setAttribute("role", "listbox");
  categories.setAttribute("aria-label", "Categories");
  const list = $make("div", "pal-list");
  list.id = "pal-list";
  list.setAttribute("role", "listbox");
  list.setAttribute("aria-label", "Components");
  const preview = $make("div", "pal-preview");
  const live = $make("div", "visually-hidden");
  live.setAttribute("aria-live", "polite");
  live.setAttribute("role", "status");
  const foot = $make("div", "pal-foot");
  foot.innerHTML = "<span><kbd>↑</kbd><kbd>↓</kbd> navigate</span><span><kbd>↵</kbd> place</span><span><kbd>⇥</kbd> category</span><span><kbd>→</kbd> variants</span><span><kbd>Shift</kbd>+<kbd>↵</kbd> place several</span>";
  body.append(categories, list, preview);
  panel.append(head, body, foot, live);
  veil.append(panel);

  // Drawing a type in a shadow root with the style sheet of the page: the parts it draws are not parts of the board.
  const thumbnail = async (host, type, properties, {state = {}} = {}) => {
    if (type.startsWith("board:")) {  // A board is no component: its drawing is that of a support (ui/supports.js)
      host.replaceChildren(window.SiliconForge.supports.thumbnail(type, entryOf(type)?.board));
      return;
    }
    const key = `${type}:${JSON.stringify(properties)}:${JSON.stringify(state)}`;
    let markup = thumbnails.get(key);
    if (!markup) {
      try {
        const svg = await window.SiliconForge.components.preview(type, properties, {state});
        svg.removeAttribute("width");
        svg.removeAttribute("height");
        markup = svg.outerHTML;
      } catch {
        // A type that cannot be drawn: its initials on a rounded square, as the preview of the page falls back.
        markup = '<svg viewBox="0 0 48 48" data-fallback="true"><rect x="1" y="1" width="46" height="46" rx="10" fill="none" stroke="currentColor"/><text x="24" y="29" text-anchor="middle" fill="currentColor">'
          + type.split("-").map((word) => word[0]?.toUpperCase() ?? "").join("").slice(0, 2) + "</text></svg>";
      }
      thumbnails.set(key, markup);
    }
    let root = host.shadowRoot;
    if (!root) {
      root = host.attachShadow({mode: "open"});
      const sheet = document.createElement("link");
      sheet.rel = "stylesheet";
      sheet.href = "style.css";
      const fit = document.createElement("style");
      fit.textContent = `svg { width: 100%; height: 100%; display: block; }`;
      root.append(sheet, fit);
    }
    for (const old of root.querySelectorAll("svg")) old.remove();
    if (markup) {
      // A shadow root has no insertAdjacentHTML: the markup is parsed in a template.
      const parsed = document.createElement("template");
      parsed.innerHTML = markup;
      root.append(parsed.content);
    }
  };
  const lazy = typeof IntersectionObserver === "function" ? new IntersectionObserver((entries) => {
    for (const entry of entries) {
      if (!entry.isIntersecting) continue;
      lazy.unobserve(entry.target);
      const {type, properties} = entry.target.__thumb;
      thumbnail(entry.target, type, properties).catch(() => {});
    }
  }, {root: list}) : null;

  // The list ---------------------------------------------------------------------------------------------------------------
  // By type, made once for each catalog: the filter and the rows ask for the entry of every result.
  let entries = {of: null, byType: null};
  const entryOf = (type) => {
    if (entries.of !== catalog) entries = {of: catalog, byType: new Map(catalog.types.map((entry) => [entry.type, entry]))};
    return entries.byType.get(type);
  };
  const pathOf = (type) => entryOf(type)?.catalog?.category ?? "";
  const inCategory = (type, id) => !id || pathOf(type) === id || pathOf(type).startsWith(`${id}/`);
  const categoryLabel = (path) => {
    const [top, sub] = path.split("/");
    const found = catalog.categories.find((item) => item.id === top);
    return sub ? found?.subcategories?.find((item) => item.id === sub)?.label ?? found?.label ?? path : found?.label ?? path;
  };
  const marked = (name, marks) => {
    const element = $make("span", "pal-name");
    const set = new Set(marks);
    for (let i = 0; i < name.length;) {
      if (set.has(i)) {
        let end = i;
        while (set.has(end)) ++end;
        element.append(Object.assign(document.createElement("mark"), {textContent: name.slice(i, end)}));
        i = end;
      } else {
        let end = i;
        while (end < name.length && !set.has(end)) ++end;
        element.append(name.slice(i, end));
        i = end;
      }
    }
    return element;
  };
  const rowFor = (result, index) => {
    const entry = entryOf(result.type);
    const row = $make("div", "pal-row");
    row.id = `pal-row-${index}`;
    row.setAttribute("role", "option");
    row.dataset.type = result.type;
    row.setAttribute("aria-selected", String(index === active));
    row.draggable = false;
    const thumb = $make("span", "pal-thumb");
    thumb.__thumb = {type: result.type, properties: result.properties};
    const text = $make("span", "pal-text");
    const family = entry.catalog?.family?.name;
    const name = family ? $make("span", "pal-name", family) : result.label === result.name ? marked(result.name, result.marks) : $make("span", "pal-name", result.label);
    const description = $make("span", "pal-description", (entry.description || "").split(/(?<=\.)\s/)[0]);
    text.append(name, description);
    row.append(thumb, text);
    row.setAttribute("aria-label", `${result.label}. ${description.textContent}`);
    row.addEventListener("pointermove", () => { if (active !== index) light(index, {scroll: false}); });
    row.addEventListener("click", () => choose(result.type, result.properties));
    // A drag from a row carries the part: the palette closes at once and the ghost takes over.
    row.addEventListener("pointerdown", (event) => {
      if (event.button !== 0) return;
      const start = {x: event.clientX, y: event.clientY};
      const move = (e) => {
        if (Math.hypot(e.clientX - start.x, e.clientY - start.y) < 6) return;
        stop();
        close({restore: false});
        if (entryOf(result.type)?.board) { carry(result.type, e); return; }  // A board is dropped where it is to lie
        arm(result.type, result.properties, {dragged: true});
        onChoose(result.type);
      };
      const stop = () => { document.removeEventListener("pointermove", move); document.removeEventListener("pointerup", stop, true); };
      document.addEventListener("pointermove", move);
      document.addEventListener("pointerup", stop, true);
    });
    if (lazy) lazy.observe(thumb); else thumbnail(thumb, result.type, result.properties).catch(() => {});
    return row;
  };
  const renderCategories = (all) => {
    const rows = Search.countByCategory(catalog, all);
    const classOf = (row) => `pal-category${row.depth ? " sub" : ""}${row.id === category ? " current" : ""}${row.count ? "" : " empty"}`;
    const same = categories.children.length === rows.length && rows.every((row, at) => categories.children[at].dataset.category === row.id
      && categories.children[at].firstElementChild.textContent === row.label);
    if (same) {
      // The same categories with other counts (what a keystroke does): the buttons stay and only what changed is written.
      rows.forEach((row, at) => {
        const item = categories.children[at];
        const className = classOf(row);
        if (item.className !== className) item.className = className;
        const selected = String(row.id === category);
        if (item.getAttribute("aria-selected") !== selected) item.setAttribute("aria-selected", selected);
        const count = String(row.count);
        const counter = item.lastElementChild;
        if (counter.textContent !== count) {
          counter.textContent = count;
          item.setAttribute("aria-label", `${row.label}, ${row.count}`);
        }
      });
      return;
    }
    categories.replaceChildren(...rows.map((row) => {
      const item = $make("button", classOf(row));
      item.type = "button";
      item.tabIndex = -1;
      item.dataset.category = row.id;
      item.setAttribute("role", "option");
      item.setAttribute("aria-selected", String(row.id === category));
      item.append($make("span", "pal-category-label", row.label), $make("span", "pal-count", String(row.count)));
      item.setAttribute("aria-label", `${row.label}, ${row.count}`);
      item.addEventListener("click", () => { category = row.id; refresh(); field.focus(); });
      return item;
    }));
  };
  // A long list is built as it is looked at: the first rows now, the next ones when the list is scrolled near its end (or
  // when the keyboard goes there). A keystroke then neither makes nor removes hundreds of rows out of sight.
  const firstRows = 10;     // The list shows about nine of them
  /** Appends the next `count` nodes that wait. */
  const build = (count = Infinity) => {
    const fragment = document.createDocumentFragment();
    for (const make of waiting.splice(0, count)) fragment.append(make());
    list.append(fragment);
  };
  const buildToScroll = () => {
    while (waiting.length && list.scrollHeight - list.scrollTop - list.clientHeight < 600) build(firstRows);
  };
  list.addEventListener("scroll", buildToScroll, {passive: true});
  /** A list taller than what is built has nothing to scroll: rows are built until it overflows. */
  const fill = () => {
    while (waiting.length && list.clientHeight > 0 && list.scrollHeight <= list.clientHeight) build(firstRows);
  };
  new ResizeObserver(fill).observe(list);
  // The commands of the menus (ui/menu.js), found as the parts are: a search that starts with ">" lists them, and
  // choosing one does what its entry of the menu does. The page shown in a browser, which has no menu bar, has them here.
  const commandMode = () => field.value.trimStart().startsWith(">");
  const commandList = () => {
    const found = [];
    const walk = (items, path) => {
      for (const item of items ?? []) {
        if (item.separator) continue;
        if (item.items) walk(item.items, [...path, item.label]);
        else if (item.id) found.push({command: item.id, name: [...path, item.label].join(" › ")});
      }
    };
    walk(api.menu?.items, []);
    // The circuits of the project and the drafts, as the list under the name of the circuit has them (ui/circuit-files.js).
    for (const group of document.querySelectorAll("#circuit-select optgroup")) {
      for (const option of group.children) found.push({command: `circuit:${option.value}`, name: `File › Open Circuit › ${group.label} › ${option.textContent}`});
    }
    return found;
  };
  const fold = (text) => text.normalize("NFD").replace(/\p{M}/gu, "").toLowerCase();
  const searchCommands = (query) => {
    const terms = fold(query.trimStart().replace(/^>/, "")).split(/\s+/).filter(Boolean);
    return commandList().filter((entry) => terms.every((term) => fold(entry.name).includes(term)))
      .map((entry) => ({...entry, type: null, label: entry.name, properties: {}, marks: []}));
  };
  const runCommand = (id) => {
    close({restore: false});
    if (id.startsWith("circuit:")) {
      // Chosen as in the list of the circuits: the same refusals, the same draft kept.
      const select = document.getElementById("circuit-select");
      select.value = id.slice("circuit:".length);
      select.dispatchEvent(new Event("change"));
      return;
    }
    api.menu?.choose(id);
  };
  const refreshCommands = () => {
    waiting = [];
    lazy?.disconnect();
    results = searchCommands(field.value);
    panel.dataset.mode = "commands";
    list.classList.remove("pal-windowed");
    list.replaceChildren(...results.map((result, index) => {
      const row = $make("div", "pal-row pal-command");
      row.id = `pal-row-${index}`;
      row.setAttribute("role", "option");
      row.dataset.command = result.command;
      row.setAttribute("aria-selected", String(index === active));
      row.append($make("span", "pal-text", result.name));
      row.addEventListener("pointermove", () => { if (active !== index) light(index, {scroll: false}); });
      row.addEventListener("click", () => runCommand(result.command));
      return row;
    }));
    if (!results.length) {
      const nothing = $make("div", "pal-none");
      nothing.append($make("p", "", api.menu ? "No command matches." : "The commands are not ready yet."));
      list.append(nothing);
      active = -1;
      field.removeAttribute("aria-activedescendant");
    } else {
      active = Math.min(Math.max(active, 0), results.length - 1);
      light(active, {scroll: false});
    }
    showPreview(null);
    live.textContent = results.length ? `${results.length} command${results.length === 1 ? "" : "s"}` : "No command matches";
  };
  const refresh = () => {
    if (commandMode()) { refreshCommands(); return; }
    delete panel.dataset.mode;
    if (!catalog) return;
    waiting = [];
    const query = field.value;
    const all = Search.search(catalog, query, {recents});
    renderCategories(all);
    // The types of a family (the DIP switches of 2, 4 and 8 levers) are one entry, whose variants the preview offers.
    const families = new Set();
    results = all.filter((result) => inCategory(result.type, category)).filter((result) => {
      const family = entryOf(result.type)?.catalog?.family?.name;
      if (!family) return true;
      if (families.has(family)) return false;
      families.add(family);
      return true;
    });
    lazy?.disconnect();  // The rows about to go are not observed any more
    // Past 200 rows, those out of sight are neither built (see build) nor painted (content-visibility).
    list.classList.toggle("pal-windowed", results.length > 200);
    list.replaceChildren();
    if (!results.length) {
      const nothing = $make("div", "pal-none");
      nothing.append($make("p", "", `No component matches “${query}”.`));
      const near = Search.nearest(catalog, query).map(entryOf);
      if (near.length) {
        nothing.append($make("p", "pal-near-title", "Nearest:"));
        for (const entry of near) {
          const button = $make("button", "pal-near", entry.name);
          button.type = "button";
          button.addEventListener("click", () => { field.value = entry.name; refresh(); field.focus(); });
          nothing.append(button);
        }
      }
      const link = $make("a", "pal-doc", "How to add a component type");
      // The documentation is not served by the application: the link goes to the repository.
      link.href = "https://github.com/ambroise-leclerc/SiliconForge/blob/develop/docs/CIRCUITS.md#ajouter-un-type-de-composant";
      link.target = "_blank";
      link.rel = "noopener";
      nothing.append(link);
      list.append(nothing);
      active = -1;
      field.removeAttribute("aria-activedescendant");
      showPreview(null);
    } else {
      let group = null;
      const grouped = !query.trim() && !category;
      // Sticky headings, the common parts first under "Common".
      let index = 0;
      const commons = grouped ? results.filter((result) => Number.isInteger(entryOf(result.type)?.catalog?.common))
        .sort((a, b) => entryOf(a.type).catalog.common - entryOf(b.type).catalog.common) : [];
      const heading = (text) => waiting.push(() => { const h = $make("div", "pal-heading", text); h.setAttribute("role", "presentation"); return h; });
      const add = (result) => { const at = index++; ordered.push(result); waiting.push(() => rowFor(result, at)); };
      const ordered = [];
      if (commons.length) { heading("Common"); commons.forEach(add); }
      for (const result of results) {
        if (commons.includes(result)) continue;  // Listed already, under "Common"
        if (grouped) {
          const label = categoryLabel(pathOf(result.type));
          if (label !== group) { group = label; heading(label); }
        }
        add(result);
      }
      results = ordered;
      active = Math.min(Math.max(active, 0), results.length - 1);
      build(results.length > 200 ? firstRows : Infinity);
      list.scrollTop = 0;
      if (waiting.length) requestAnimationFrame(() => setTimeout(fill, 0));  // Once shown: not part of the keystroke
      light(active, {scroll: false, later: results.length > 200});
    }
    live.textContent = results.length ? `${results.length} component${results.length === 1 ? "" : "s"}` : "No component matches";
  };
  /** `later`: the preview is drawn with the next image, so that the list answers the keystroke at once. */
  const light = (index, {scroll = true, later = false} = {}) => {
    active = index;
    for (const row of list.querySelectorAll(".pal-row")) row.setAttribute("aria-selected", String(Number(row.id.slice(8)) === index));
    // The keyboard goes beyond what is built: up to there (to the end on ArrowUp from the first).
    while (waiting.length && !list.querySelector(`#pal-row-${index}`)) build(index === results.length - 1 ? Infinity : firstRows);
    const row = list.querySelector(`#pal-row-${index}`);
    if (row) {
      field.setAttribute("aria-activedescendant", row.id);
      if (scroll) row.scrollIntoView({block: "nearest"});
    }
    cancelAnimationFrame(previewFrame);
    const shown = (result) => (result && !result.command ? result : null);  // A command has no part to draw
    if (later) previewFrame = requestAnimationFrame(() => showPreview(shown(results[active])));
    else showPreview(shown(results[index]));
  };

  // The preview, drawn live ----------------------------------------------------------------------------------------------
  /** What a part does in a loop of 2 s, from the names of its state: it lights, is pressed, turns, switches. Returns a
      function of the phase (0 to 1) giving the state to draw, or null for a part with nothing to show. */
  const cycleOf = (entry) => {
    const names = Object.keys(entry.state ?? {});
    const wave = (phase, shift = 0) => 0.5 - 0.5 * Math.cos((phase + shift) * 2 * Math.PI);
    const one = (phase, list) => list[Math.min(list.length - 1, Math.floor(phase * list.length))];
    const channels = names.filter((name) => name.endsWith(".brightness"));
    if (channels.length) return (phase) => Object.fromEntries(channels.map((name, at) => [name, wave(phase, -at / channels.length)]));
    const levers = names.filter((name) => /^on\d+$/.test(name));
    if (levers.length) return (phase) => Object.fromEntries(levers.map((name, at) => [name, phase * levers.length > at]));
    if (names.includes("key")) return (phase) => ({key: 1 + Math.min(15, Math.floor(phase * 16))});
    if (names.includes("steps")) return (phase) => ({steps: Math.floor(phase * 8)});
    const pixels = names.filter((name) => /^pixel\d+$/.test(name));
    if (pixels.length) {
      const colours = [0xff0000, 0xff8800, 0xffff00, 0x00ff00, 0x00ffff, 0x0000ff, 0x8800ff, 0xff00ff];
      const step = (phase) => Math.floor(phase * colours.length);
      return (phase) => Object.fromEntries(pixels.map((name, at) => [name, colours[(at + step(phase)) % colours.length]]));
    }
    if (names.includes("angle")) return (phase) => ({angle: 180 * wave(phase), powered: true});
    if (names.includes("energized")) return (phase) => ({energized: phase >= 0.5, powered: true});
    if (names.includes("outputs")) {
      return (phase) => {
        const bit = Math.min(7, Math.floor(phase * 8));
        return {powered: true, outputs: 1 << bit, ...Object.fromEntries(Array.from({length: 8}, (_, at) => [`q${at}.enabled`, true]))};
      };
    }
    if (names.includes("sounding")) return (phase) => ({sounding: phase >= 0.5, frequency: phase >= 0.5 ? 440 : 0});
    for (const name of ["brightness", "pressed", "position", "lit", "level", "light", "temperature", "voltage", "current"]) {
      const schema = entry.state?.[name];
      if (!schema) continue;
      if (schema.type === "boolean") return (phase) => ({[name]: phase >= 0.5});
      const low = schema.minimum ?? 0, high = schema.maximum ?? {voltage: 5, current: 0.05}[name] ?? 1;
      return (phase) => ({[name]: low + (high - low) * wave(phase)});
    }
    return null;
  };
  const showPreview = (result) => {
    clearInterval(previewTimer);
    const token = ++previewToken;
    preview.replaceChildren();
    if (!result) return;
    const entry = entryOf(result.type);
    const big = $make("div", "pal-big");
    preview.append(big, $make("h3", "pal-title", result.label), $make("p", "pal-about", entry.description));
    const pins = $make("p", "pal-pins");
    pins.append($make("span", "pal-pins-label", "Pins "), ...entry.terminals.flatMap((terminal, at) => [at ? " ─ " : "", $make("code", "", terminal.name)]));
    preview.append(pins);
    const shown = Object.entries(entry.properties ?? {}).filter(([, schema]) => schema.unit || schema.enum).slice(0, 4);
    if (shown.length) {
      const table = $make("dl", "pal-properties");
      for (const [name, schema] of shown) {
        table.append($make("dt", "", name), $make("dd", "", [result.properties?.[name] ?? schema.default, schema.unit].filter((part) => part !== undefined).join(" ")));
      }
      preview.append(table);
    }
    const presets = entry.catalog?.presets ?? [];
    const family = entry.catalog?.family?.name;
    const siblings = family ? catalog.types.filter((other) => other.catalog?.family?.name === family) : [];
    if (presets.length || siblings.length) {
      const bar = $make("div", "pal-presets");
      for (const sibling of siblings) {
        const pill = $make("button", "pal-preset", sibling.catalog.family.variant);
        pill.type = "button";
        pill.dataset.type = sibling.type;
        pill.addEventListener("click", () => choose(sibling.type, {}));
        bar.append(pill);
      }
      for (const preset of presets) {
        const pill = $make("button", "pal-preset", preset.label);
        pill.type = "button";
        pill.addEventListener("click", () => choose(result.type, preset.properties ?? {}));
        bar.append(pill);
      }
      preview.append(bar);
    }
    const used = entry.usedIn ?? [];
    if (used.length) {
      const where = $make("p", "pal-used");
      where.append("Used in: ");
      used.forEach((name, at) => {
        const link = $make("button", "pal-used-link", name);
        link.type = "button";
        link.addEventListener("click", () => { close({restore: false}); api.selectCircuit(name).catch(() => {}); });
        where.append(at ? ", " : "", link);
      });
      preview.append(where);
    }
    // 2 s loop, in steps: the part lights and goes out, the button is pressed, the knob turns.
    const cycle = cycleOf(entry);
    const draw = (phase) => {
      const state = cycle?.(phase) ?? {};
      if (token === previewToken) thumbnail(big, result.type, result.properties, {state}).catch(() => {});
    };
    draw(0);
    if (cycle && !reduced()) {
      const started = performance.now();
      // Sixteen frames to the cycle, one per key of a keypad, always the same ones: the drawings are made once and kept.
      previewTimer = setInterval(() => draw((Math.floor((performance.now() - started) / 125) % 16) / 16), 125);
    }
  };

  // The boards (#129): those that carry the current microcontroller are listed with the parts, as the category "Boards".
  // Choosing one changes the support of the chip from its inspector, which says why when it cannot.
  const loadCatalog = async () => {
    parts ??= await api.catalog();
    const circuit = board()?.circuit;
    const boards = circuit ? await Promise.resolve(api.boards?.(circuit.chip.mcu ?? "") ?? []).catch(() => []) : [];
    catalog = {...parts, types: [...parts.types, ...boards.map((carrier) => ({
      type: `board:${carrier.id}`, name: carrier.name, description: carrier.description, terminals: [], properties: {}, board: carrier,
      catalog: {category: "boards", keywords: carrier.catalog?.keywords ?? []},
    }))]};
  };
  const mount = async (type, place = null) => {
    const editor = window.siliconForge.circuitEditor;
    // Choosing the board already there does nothing; dropping it elsewhere moves it.
    if (!place && window.SiliconForge.supports.of(board().circuit) === type) return;
    editor.inspector.attemptSupport(type, [entryOf(type).board], (ids) => editor.select(ids), place);
  };
  /** Carries a board from its row to the canvas: its drawing follows the pointer; released over the breadboard view it
      becomes the support, there; released elsewhere, or on Escape, nothing changes. */
  const carry = (type, first) => {
    const carrier = entryOf(type).board;
    const ghost = $make("div", "pal-carried");
    ghost.dataset.type = type;
    ghost.append(window.SiliconForge.supports.thumbnail(type, carrier));
    document.body.append(ghost);
    const follow = (e) => { ghost.style.left = `${e.clientX}px`; ghost.style.top = `${e.clientY}px`; };
    const done = () => {
      ghost.remove();
      document.removeEventListener("pointermove", follow);
      document.removeEventListener("pointerup", drop, true);
      document.removeEventListener("pointercancel", done, true);
      document.removeEventListener("keydown", cancel, true);
    };
    const drop = (e) => {
      done();
      const view = board();
      if (!view?.svg.contains(document.elementFromPoint(e.clientX, e.clientY))) return;
      const point = view.pointIn(e);
      if (point) mount(type, window.SiliconForge.supports.placeOf(carrier, point, view)).catch(() => {});
    };
    const cancel = (e) => {
      if (e.key !== "Escape") return;
      e.preventDefault();
      e.stopPropagation();
      done();
    };
    follow(first);
    document.addEventListener("pointermove", follow);
    document.addEventListener("pointerup", drop, true);
    document.addEventListener("pointercancel", done, true);
    document.addEventListener("keydown", cancel, true);
  };

  // Choosing ---------------------------------------------------------------------------------------------------------------
  const choose = (type, properties = {}, {several = false} = {}) => {
    if (!entryOf(type)) return;
    const {board: carrier} = entryOf(type);
    close({restore: false});
    if (carrier) { mount(type).catch(() => {}); return; }
    arm(type, properties, {several});  // Enter places once, Shift+Enter keeps the part armed for several places
    onChoose(type, properties);
  };

  // Opening and closing --------------------------------------------------------------------------------------------------
  const focusables = () => [...panel.querySelectorAll("button, input, a[href]")].filter((element) => !element.disabled && element.offsetParent !== null && element.tabIndex >= 0);
  const open = async () => {
    if (opened) { field.focus(); return; }
    opener = document.activeElement;
    if (!injected) await loadCatalog();
    opened = true;
    board().container.append(veil);
    veil.hidden = false;
    panel.classList.remove("pal-in");
    void panel.offsetWidth;
    if (!reduced()) panel.classList.add("pal-in");
    field.value = "";
    category = "";
    active = 0;
    refresh();
    field.focus();
    const shown = catalog;
    requestAnimationFrame(() => setTimeout(() => Search.prepare(shown), 0));  // Once the palette is on the screen
  };
  const close = ({restore = true} = {}) => {
    if (!opened) return;
    opened = false;
    waiting = [];
    cancelAnimationFrame(previewFrame);
    clearInterval(previewTimer);
    veil.hidden = true;
    veil.remove();
    if (restore && opener?.isConnected) opener.focus({preventScroll: true});
  };
  veil.addEventListener("pointerdown", (event) => { if (event.target === veil) close(); });
  field.addEventListener("input", () => { active = 0; refresh(); });
  panel.addEventListener("keydown", (event) => {
    if (event.key === "Escape") {
      event.preventDefault();
      event.stopPropagation();
      if (field.value) { field.value = ""; active = 0; refresh(); } else close();
      return;
    }
    if (event.key === "Tab" && commandMode()) {
      // The commands have no category to pass to: the focus stays in the search, which reads the list.
      event.preventDefault();
      field.focus();
      return;
    }
    if (event.key === "Tab") {
      // Tab and Shift+Tab pass from one category to the next; the focus stays in the dialog.
      if (document.activeElement === field || document.activeElement?.closest?.(".pal-categories")) {
        event.preventDefault();
        const rows = Search.countByCategory(catalog, Search.search(catalog, field.value, {recents}));
        const at = rows.findIndex((row) => row.id === category);
        category = rows[(at + (event.shiftKey ? -1 : 1) + rows.length) % rows.length].id;
        refresh();
        categories.querySelector(".current")?.scrollIntoView({block: "nearest", inline: "nearest"});
        return;
      }
      const items = focusables();
      if (!items.length) return;
      const at = items.indexOf(document.activeElement);
      const next = items[(at + (event.shiftKey ? -1 : 1) + items.length) % items.length];
      event.preventDefault();
      next.focus();
      return;
    }
    // Tab is for the categories: ArrowRight, with the caret at the end of the search, goes to what the preview (or the
    // answer without a result) offers, ArrowLeft comes back to the search.
    if (event.key === "ArrowRight" && event.target === field && field.selectionStart === field.value.length && field.selectionEnd === field.value.length) {
      const first = (results.length ? preview : list).querySelector("button, a[href]");
      if (first) { event.preventDefault(); first.focus(); }
      return;
    }
    if (event.key === "ArrowLeft" && event.target.closest?.(".pal-preview, .pal-near, .pal-doc")) {
      event.preventDefault();
      field.focus();
      return;
    }
    if (event.target.closest?.(".pal-preview, .pal-near, .pal-doc") && event.key !== "ArrowUp" && event.key !== "ArrowDown") return;
    if (event.key === "ArrowDown" || event.key === "ArrowUp") {
      event.preventDefault();
      // The preview is about to be drawn again: a focus inside it goes back to the search first.
      if (event.target !== field) field.focus();
      if (results.length) light((active + (event.key === "ArrowDown" ? 1 : -1) + results.length) % results.length);
    } else if (event.key === "Enter" && results[active]) {
      event.preventDefault();
      if (results[active].command) runCommand(results[active].command);
      else choose(results[active].type, results[active].properties, {several: event.shiftKey});
    }
  });
  // The shortcuts: A and Ctrl+K open it from the board, wherever the focus is not a text field.
  document.addEventListener("keydown", (event) => {
    if (opened || !board()?.svg.isConnected || typing(event)) return;
    const plain = !event.ctrlKey && !event.metaKey && !event.altKey && !event.shiftKey && event.key.toLowerCase() === "a";
    const command = (event.ctrlKey || event.metaKey) && !event.altKey && !event.shiftKey && event.key.toLowerCase() === "k";
    // Ctrl+Shift+P opens it on the commands.
    const commands = (event.ctrlKey || event.metaKey) && !event.altKey && event.shiftKey && event.key.toLowerCase() === "p";
    if (commands) { event.preventDefault(); openCommands(); return; }
    if (!plain && !command) return;
    const focus = document.activeElement;
    if (plain && focus && focus !== document.body && !board().container.contains(focus) && focus.matches?.("button, a[href], input, select, textarea, [role=tab], [tabindex]:not([tabindex='-1'])")) return;
    event.preventDefault();
    open();
  });

  /** Opens the palette on the commands of the menus. */
  const openCommands = async (query = "> ") => {
    await open();
    field.value = query;
    active = 0;
    refresh();
    // The circuits of the project are read again: one the agent saved meanwhile is found. The list shown follows.
    // Only when it changed what there is to find: what the person is choosing in is not drawn again under them.
    const before = commandList().map((entry) => entry.command).join();
    Promise.resolve(api.circuitEditor?.files?.refreshList?.()).then(() => {
      if (opened && commandMode() && commandList().map((entry) => entry.command).join() !== before) refresh();
    }, () => {});
  };

  return {
    open,
    openCommands,
    /** The commands a query finds, as the list shows them: `[{command, name}]`. */
    commands: (text = ">") => searchCommands(text).map(({command, name}) => ({command, name})),
    close: () => close(),
    get isOpen() { return opened; },
    get element() { return panel; },
    get field() { return field; },
    /** The results of a query, as the list shows them: `[{type, name, label, properties, marks}]`. */
    search: async (text) => { if (!catalog) await loadCatalog(); return Search.search(catalog, text, {recents}); },
    /** Arms a type as a click on its row does. */
    choose: async (type, properties = {}) => { if (!catalog) await loadCatalog(); choose(type, properties); },
    /** The rows of the list now, in order (types). */
    get rows() { return results.map((result) => result.command ?? result.type); },
    get active() { return results[active]?.command ?? results[active]?.type ?? null; },
    /** Lets the dock tell the types placed lately, the latest first, for the ties of the ranking. */
    setRecents(types) { recents = [...types]; },
    /** Replaces the catalog (a spec injects one of 500 types). */
    useCatalog(next) { catalog = next; injected = true; },
  };
};
