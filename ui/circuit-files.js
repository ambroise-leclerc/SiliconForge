// Starting from nothing, saving, never losing (#126, docs/CIRCUIT-EDITOR.md): the New card and the list of the circuits
// of the top bar, the name of the circuit and its unsaved changes, Save, Save as, Export and Ctrl+S, the choice when the
// file changed on the disk, the drafts, and the starters of an empty board.
//
// The C++ does the work (apps/siliconforge/WebBridge.hpp): it creates the circuit (circuit::empty), writes it as
// circuit::format writes it, keeps the drafts and builds the starters. This page shows, asks and forwards.
import {liveRegion} from "./dom.js";
import {Environments} from "./environments.js";
import {Prefs} from "./prefs.js";

export const createCircuitFiles = ({call, api, mode, showError}) => {
  const $ = (id) => document.getElementById(id);
  const reducedMotion = () => window.matchMedia?.("(prefers-reduced-motion: reduce)").matches;
  const select = $("circuit-select");
  const title = $("circuit-title");
  const titleInput = $("circuit-title-input");
  const dirty = $("circuit-dirty");
  const savedLabel = $("circuit-saved");
  const {element: live, say: announce} = liveRegion();
  document.body.append(live);

  let state = null;       // The last frame
  let plugged = null;     // The circuit drawn (sf.circuit()), null for a bare board
  let session = "workstation";  // sf.mode().mode: "saas" saves with the session and has no disk
  let list = {builtin: [], project: [], drafts: []};
  let seenDraft = undefined;  // The id of the draft notice of the last frame; undefined before the first frame
  let lastDownload = null;
  let conflict = null;    // {path, exists}: the file is not the version read
  let starters = [];      // What sf.circuit.starters() offered for the empty board
  let board = null;
  mode.then((value) => { session = value?.mode ?? "workstation"; render(); });

  // The list of the circuits ---------------------------------------------------------------------------------------
  /** The entry of the list that stands for the circuit in use: its file, its built-in name, or none. */
  const currentValue = () => (state?.circuitFile ? `file:${state.circuitFile}` : plugged?.id ?? "");
  const dateOf = (iso) => {
    const date = new Date(iso);
    return Number.isNaN(date.getTime()) ? iso : date.toLocaleString(undefined, {dateStyle: "short", timeStyle: "short"});
  };
  const fill = () => {
    const options = [new Option("New circuit…", "__new__"), ...list.builtin.map((name) => new Option(name, name))];
    const group = (label, entries) => {
      if (!entries.length) return;
      const element = document.createElement("optgroup");
      element.label = label;
      element.append(...entries);
      options.push(element);
    };
    group("Project", list.project.map((entry) => {
      const option = new Option(entry.name, `file:${entry.path}`);
      option.title = entry.path;
      return option;
    }));
    group("Drafts", list.drafts.map((entry) => new Option(`${entry.name} · ${dateOf(entry.date)}`, `draft:${entry.id}`)));
    select.replaceChildren(...options);
    sync();
  };
  const refreshList = async () => {
    try { list = JSON.parse(await call("sf.circuit.list")); } catch (error) { console.warn(error.message ?? error); return; }
    fill();
  };
  /** Shows the circuit in use in the list: an entry of its own when the list has none for it. */
  const sync = () => {
    select.querySelector("option[data-loaded]")?.remove();
    const value = currentValue();
    if (![...select.options].some((option) => option.value === value && !option.dataset.loaded)) {
      const label = !plugged ? "bare board" : state?.circuitOrigin === "loaded" ? `${plugged.name} (loaded)` : plugged.name;
      const option = new Option(label, value);
      option.dataset.loaded = "true";
      select.add(option, select.options[1] ?? null);
    }
    select.value = value;
    if (switcher.open) fillSwitch();
  };
  // The name of the circuit, in the bar, opens the list: the circuits are named once, where the one in use is.
  const switcher = $("circuit-switch");
  const switchList = $("circuit-list");
  const fillSwitch = () => {
    const entry = (option) => {
      const button = document.createElement("button");
      button.type = "button";
      button.setAttribute("role", "menuitemradio");
      button.setAttribute("aria-checked", String(option.value === select.value && option.value !== "__new__"));
      button.dataset.value = option.value;
      button.textContent = option.textContent;
      if (option.title) button.title = option.title;
      return button;
    };
    const rename = document.createElement("button");
    rename.type = "button";
    rename.setAttribute("role", "menuitem");
    rename.dataset.rename = "true";
    rename.textContent = "Rename…";
    rename.disabled = !plugged;
    const rows = [rename];
    for (const child of select.children) {
      if (child.tagName === "OPTGROUP") {
        const heading = document.createElement("h3");
        heading.textContent = child.label;
        rows.push(heading, ...[...child.children].map(entry));
      } else rows.push(entry(child));
    }
    // The focus stays on the entry it was on, Rename included, when the list is read again under it.
    const held = switchList.contains(document.activeElement) ? document.activeElement : null;
    const same = (button) => (held.dataset.rename ? Boolean(button.dataset.rename) : button.dataset.value === held.dataset.value);
    switchList.replaceChildren(...rows);
    if (held) ([...switchList.querySelectorAll("button:not(:disabled)")].find(same) ?? title).focus();
  };
  switcher.addEventListener("toggle", () => { if (switcher.open) { fillSwitch(); refreshList(); } });
  switchList.addEventListener("click", (event) => {
    const button = event.target.closest("button");
    if (!button) return;
    switcher.open = false;
    if (button.dataset.rename) { startRename(); return; }
    title.focus();
    if (button.dataset.value === select.value) return;
    select.value = button.dataset.value;
    select.dispatchEvent(new Event("change"));
  });
  switcher.addEventListener("keydown", (event) => {
    if (!switcher.open || (event.key !== "ArrowDown" && event.key !== "ArrowUp")) return;
    const buttons = [...switchList.querySelectorAll("button:not(:disabled)")];
    if (!buttons.length) return;
    event.preventDefault();
    const at = buttons.indexOf(document.activeElement), step = event.key === "ArrowDown" ? 1 : -1;
    buttons[(at + step + buttons.length) % buttons.length].focus();
  });
  // Opened, the list is read again: a circuit the agent saved meanwhile is in it.
  select.addEventListener("pointerdown", () => { refreshList(); });
  select.addEventListener("focus", () => { refreshList(); });
  select.addEventListener("change", async () => {
    const value = select.value;
    const failed = (error) => { showError(error); sync(); };
    if (value === "__new__") { sync(); openNew(); return; }
    try {
      if (value.startsWith("file:")) { await call("sf.circuit.open", value.slice(5)); noteOpened("file", value.slice(5)); }
      else if (value.startsWith("draft:")) await call("sf.circuit.restore", value.slice(6));
      else await api.selectCircuit(value);  // Noted as opened where it is chosen, whoever asks (api.selectCircuit)
      showError(null);
    } catch (error) { failed(error); }
    refreshList();
  });

  // The name and the unsaved changes -------------------------------------------------------------------------------
  let windowTitle = null;  // The title given last, to give it once
  const render = () => {
    const name = plugged?.name ?? "Bare board";
    if (title.textContent !== name) title.textContent = name;
    const saas = session === "saas";
    const unsaved = Boolean(state?.circuitModified) && !saas;
    dirty.hidden = !unsaved;
    savedLabel.textContent = saas ? "Saved" : "";
    title.setAttribute("aria-label", `${name}${unsaved ? ", unsaved changes" : ""}. Choose a circuit`);
    $("circuit-save").title = saas ? "Download the circuit (Ctrl+S)" : "Save (Ctrl+S)";
    $("circuit-save-as").hidden = saas;
    // The window, or the tab of a browser, bears the document: its name, and a mark while it has unsaved changes.
    // The window of a detached view (ui/views.js) says which view it is, of which circuit.
    const only = {serial: "Serial monitor"}[document.documentElement.dataset.part]
      ?? {bench: "Bench", terminal: "Terminal", editor: "Sources"}[document.documentElement.dataset.tab]
      ?? {instruments: "Instruments", side: "Monitor"}[document.documentElement.dataset.only] ?? null;
    const heading = only ? `${only} · ${name} — SiliconForge` : `${unsaved ? "• " : ""}${name} — SiliconForge`;
    if (heading !== windowTitle) {
      windowTitle = heading;
      document.title = heading;
      api.setWindowTitle?.(heading);
    }
    $("circuit-save").disabled = !plugged;
    $("circuit-save-as").disabled = !plugged;
    $("circuit-export").disabled = !plugged;
  };
  const startRename = () => {
    if (!plugged) return;
    switcher.open = false;
    titleInput.value = plugged.name;
    switcher.hidden = true;
    titleInput.hidden = false;
    titleInput.focus();
    titleInput.select();
  };
  title.addEventListener("dblclick", (event) => { event.preventDefault(); startRename(); });
  title.addEventListener("keydown", (event) => { if (event.key === "F2") { event.preventDefault(); startRename(); } });
  const endRename = async (keep) => {
    if (titleInput.hidden) return;
    const name = titleInput.value.trim();
    titleInput.hidden = true;
    switcher.hidden = false;
    if (!keep || !name || name === plugged?.name) return;
    try {
      await api.circuitEditor.edit({op: "setName", name});
      announce(`Circuit renamed ${name}`);
    } catch (error) { showError(error); }
  };
  titleInput.addEventListener("keydown", (event) => {
    if (event.key === "Enter") { event.preventDefault(); endRename(true); title.focus(); }
    else if (event.key === "Escape") { event.preventDefault(); endRename(false); title.focus(); }
  });
  titleInput.addEventListener("blur", () => endRename(true));

  // Cards anchored to a button of the bar: New, the name of a file, the choice on a conflict ---------------------------
  let card = null;
  const closeCard = () => {
    if (!card) return;
    const anchor = card.anchor;
    card.remove();
    card = null;
    document.removeEventListener("pointerdown", outside, true);
    // Back to where the card was asked from, or to the menu of the project when that button is no longer in the page.
    if (anchor?.isConnected && document.activeElement === document.body) (anchor.getClientRects().length ? anchor : document.querySelector("#project-menu > summary") ?? anchor).focus();
  };
  const outside = (event) => { if (card && !card.contains(event.target) && event.target !== card.anchor) closeCard(); };
  /** A floating card under `anchor`, not modal: Escape or a click elsewhere closes it. */
  const openCard = (anchor, label, build) => {
    closeCard();
    card = document.createElement("form");
    card.className = "sf-card ce-floating";
    card.setAttribute("role", "dialog");
    card.setAttribute("aria-label", label);
    card.anchor = anchor;
    build(card);
    document.body.append(card);
    // A button of the menu of the project is not in the page while its menu is closed: the card opens under the menu.
    const box = (anchor.getClientRects().length ? anchor : document.querySelector("#project-menu > summary") ?? anchor).getBoundingClientRect();
    // Never over the tabs of the side column (Bench, Terminal, Sources): the card stops before its left edge when it would reach it.
    const tabs = document.querySelector(".side-tabs")?.getBoundingClientRect();
    const top = box.bottom + 6, covers = tabs && top < tabs.bottom && top + card.offsetHeight > tabs.top;
    const right = covers ? Math.min(window.innerWidth, tabs.left - 8) : window.innerWidth;
    card.style.left = `${Math.max(8, Math.min(box.left + window.scrollX, right - card.offsetWidth - 8))}px`;
    card.style.top = `${box.bottom + window.scrollY + 6}px`;
    card.addEventListener("keydown", (event) => { if (event.key === "Escape") { event.preventDefault(); event.stopPropagation(); closeCard(); } });
    document.addEventListener("pointerdown", outside, true);
    card.querySelector("input, select, button")?.focus();
    return card;
  };
  const field = (labelText, control) => {
    const label = document.createElement("label");
    label.className = "sf-card-field";
    const text = document.createElement("span");
    text.textContent = labelText;
    label.append(text, control);
    return label;
  };
  const errorLine = () => {
    const line = document.createElement("p");
    line.className = "sf-card-error";
    line.setAttribute("role", "alert");
    return line;
  };
  const actions = (...buttons) => {
    const row = document.createElement("div");
    row.className = "sf-card-actions";
    row.append(...buttons);
    return row;
  };
  const button = (text, {primary = false, type = "button", onClick = null} = {}) => {
    const element = document.createElement("button");
    element.type = type;
    element.textContent = text;
    if (primary) element.className = "primary";
    if (onClick) element.addEventListener("click", onClick);
    return element;
  };

  /** Creates an empty circuit: {name, mcu, columns}, each optional. The MCU starts again from a reset. */
  const create = async (options = {}) => {
    await call("sf.circuit.create", JSON.stringify(options));
    announce(`New circuit ${options.name ?? "Untitled circuit"}`);
    refreshList();
  };

  // The environments a project is made for (#312, ADR 0015) are those of the page (ui/environments.js): one that has
  // no chip in the catalogue is shown as what is coming, and cannot be chosen.
  const environments = Environments.all;
  /** The drawing of a package, from its name: pins on two sides, or on four for a flat pack. */
  const packageGlyph = (name) => (/QF[PN]|LCC/i.test(name ?? "")
    ? `<rect x="8" y="8" width="16" height="16" rx="1.5"/><path d="M11 8V4M16 8V4M21 8V4M11 28v-4M16 28v-4M21 28v-4M8 11H4M8 16H4M8 21H4M28 11h-4M28 16h-4M28 21h-4"/>`
    : `<rect x="10" y="4" width="12" height="24" rx="1.5"/><path d="M10 8H6M10 13H6M10 18H6M10 23H6M22 8h4M22 13h4M22 18h4M22 23h4"/>`);
  const megahertz = (hertz) => `${Number((hertz / 1e6).toFixed(hertz % 1e6 ? 2 : 0))} MHz`;
  /**
   * A choice shown as a tile: a radio button, a drawing, a title and, under it, `caption` when there is one. A choice that
   * is `soon` to come says so in place of the caption, and cannot be made; `detail` is then what it will be.
   */
  const choiceTile = (group, value, {title, caption = "", detail = "", glyph, checked = false, soon = null}) => {
    const radio = document.createElement("input");
    radio.type = "radio";
    radio.name = group;
    radio.value = value;
    radio.checked = checked;
    radio.disabled = soon !== null;
    const drawing = document.createElementNS("http://www.w3.org/2000/svg", "svg");
    drawing.setAttribute("viewBox", "0 0 32 32");
    drawing.setAttribute("aria-hidden", "true");
    drawing.classList.add("sf-choice-glyph");
    drawing.innerHTML = glyph;
    const text = document.createElement("span");
    text.className = "sf-choice-text";
    const name = document.createElement("span");
    name.className = "sf-choice-title";
    name.textContent = title;
    const under = document.createElement("span");
    under.className = "sf-choice-detail";
    under.textContent = soon ?? caption;
    text.append(name, ...(under.textContent ? [under] : []));
    const label = document.createElement("label");
    label.className = "sf-choice sf-support-tile";
    if (soon !== null) { label.classList.add("sf-choice-soon"); label.title = `${detail} ${soon}.`; }
    label.append(radio, drawing, text);
    return label;
  };
  const choiceGroup = (className, legendText, tiles) => {
    const group = document.createElement("fieldset");
    group.className = `sf-card-lengths sf-choices ${className}`;
    const legend = document.createElement("legend");
    legend.textContent = legendText;
    group.append(legend, ...tiles);
    return group;
  };

  // What was opened lately (#312): the circuits of the project, the circuits of the application and the examples, the
  // latest first, kept with the preferences of the window. The New card offers them again. A circuit of a project is a
  // path in that project: it is kept with the folder of its project, and offered in that project only.
  const recentKey = "siliconforge.recent", recentMost = 6;
  let projectRoot = null;  // A promise of what tells this project from another: its folder, or the path of the session of the service
  const rootOfProject = () => (projectRoot ??= call("sf.project").then((text) => JSON.parse(text).root || location.pathname, () => location.pathname));
  const recents = () => {
    try {
      const kept = JSON.parse(Prefs.get(recentKey) ?? "[]");
      return Array.isArray(kept) ? kept.filter((entry) => ["example", "file", "circuit"].includes(entry?.kind) && typeof entry.id === "string" && entry.id) : [];
    } catch { return []; }
  };
  const same = (entry, kind, id, root) => entry.kind === kind && entry.id === id && (entry.root ?? "") === root;
  /** Notes that something was opened: `kind` is "example", "file" (a circuit of the project, by its path) or "circuit" (one of the application). */
  const noteOpened = async (kind, id) => {
    const root = kind === "file" ? await rootOfProject() : "";
    const kept = recents().filter((entry) => !same(entry, kind, id, root));
    kept.unshift(kind === "file" ? {kind, id, root} : {kind, id});
    Prefs.set(recentKey, JSON.stringify(kept.slice(0, recentMost)));
  };
  const openRecent = async ({kind, id}) => {
    if (kind === "example") await api.loadExample(id);
    else if (kind === "file") { await call("sf.circuit.open", id); await noteOpened(kind, id); }
    else await api.selectCircuit(id);
    showError(null);
    refreshList();
  };

  /**
   * What was opened lately and is still there, by the name it has now: an example of another version or a file removed is
   * left out. So is a circuit of another project, which may have a file of the same path.
   */
  const knownRecents = (examples, circuits, root) => {
    const titleOf = ({kind, id, root: from = ""}) => (kind === "example" ? examples.find((example) => example.id === id)?.title
      : kind === "file" ? (from === root ? circuits.project.find((entry) => entry.path === id)?.name : null)
      : circuits.builtin.includes(id) ? id : null) ?? null;
    return recents().map((entry) => ({entry, title: titleOf(entry),
                                      hint: entry.kind === "example" ? "An example" : entry.kind === "file" ? `A circuit of the project: ${entry.id}` : "A circuit of the application"}))
      .filter(({title}) => title);
  };
  const recentChoices = async () => {
    const [examples, root] = await Promise.all([api.examples().catch(() => []), rootOfProject(), refreshList()]);
    return knownRecents(examples, list, root);
  };
  /** The New card; with `environment`, on the chips of that environment. */
  const openNew = async ({environment: asked = null} = {}) => {
    // The circuits are listed again first: one that was removed since is not offered among the recent ones, and one
    // that was added is.
    const [mcus, targets, examples, root] = await Promise.all([api.mcus().catch(() => []), api.targets().catch(() => []), api.examples?.().catch(() => []) ?? [], rootOfProject(), refreshList()]);
    const circuits = list;
    openCard($("circuit-new"), "New circuit", (form) => {
      const name = document.createElement("input");
      name.name = "name";
      name.value = "Untitled circuit";
      name.required = true;
      const mcu = document.createElement("select");
      mcu.name = "mcu";
      mcu.append(...mcus.map((id) => new Option(id, id)));
      if (state?.mcuId) mcu.value = state.mcuId;
      else if (state?.mcu) mcu.prepend(new Option(`${state.mcu} (loaded)`, "", true, true));  // A description loaded by the person
      const lengths = document.createElement("fieldset");
      lengths.className = "sf-card-lengths";
      const legend = document.createElement("legend");
      legend.textContent = "Board length";
      lengths.append(legend);
      const custom = document.createElement("input");
      custom.type = "number";
      custom.min = "10";
      custom.max = "512";
      custom.step = "1";
      custom.value = "45";
      custom.setAttribute("aria-label", "Columns");
      for (const [value, text] of [["30", "30 columns"], ["60", "60 columns"], ["custom", "Other"]]) {
        const radio = document.createElement("input");
        radio.type = "radio";
        radio.name = "board-length";
        radio.value = value;
        radio.checked = value === "30";
        const label = document.createElement("label");
        label.append(radio, ` ${text}`);
        if (value === "custom") label.append(custom);
        lengths.append(label);
      }
      custom.addEventListener("focus", () => { form.elements.namedItem("board-length").value = "custom"; });
      // The support (#129): a format of breadboard, or a board that carries the chip: an adapter plugged in the breadboard, or a
      // board of its own beside a half breadboard (#130). The full breadboard is the default; the first board that carries the
      // microcontroller is preselected when there is one.
      const support = document.createElement("fieldset");
      support.className = "sf-card-lengths sf-card-support";
      const supportLegend = document.createElement("legend");
      supportLegend.textContent = "Support";
      support.append(supportLegend);
      let fills = 0, filling = null;  // The answers may come back in another order than the microcontrollers were chosen
      const fillSupport = async () => {
        const fill = ++fills;
        const boards = await api.boards(mcu.value || state?.mcuId || "").catch(() => []);
        if (fill !== fills) return;
        const supports = window.SiliconForge.supports;
        // A microcontroller that comes soldered on a board of its own is not offered bare on a breadboard (#130): no real
        // setup does that. A file that already does is still read and drawn.
        const soldered = boards.some((board) => board.mount === "standalone");
        const choices = [...(soldered ? [] : supports.formats), ...boards.map((board) => [`board:${board.id}`, supports.label(board)])];
        const standalone = (value) => boards.some((board) => `board:${board.id}` === value && board.mount === "standalone");
        // A board of its own before an adapter: the Tang Nano of an FPGA, not the adapter of its package (#343).
        const first = boards.find((board) => board.mount === "standalone") ?? boards[0];
        const preselected = first ? `board:${first.id}` : "full";
        support.replaceChildren(supportLegend, ...choices.map(([value, text]) => {
          const radio = document.createElement("input");
          radio.type = "radio";
          radio.name = "support";
          radio.value = value;
          radio.checked = value === preselected;
          radio.addEventListener("change", () => { lengths.dataset.unasked = String((value !== "full" && !value.startsWith("board:")) || standalone(value)); lengths.hidden = lengths.dataset.unasked === "true" || form.elements.namedItem("start")?.value === "example"; });
          const label = document.createElement("label");
          label.className = "sf-support-tile";
          label.append(radio, supports.thumbnail(value, boards.find((board) => `board:${board.id}` === value)), ` ${text}`);
          return label;
        }));
        lengths.dataset.unasked = String(standalone(preselected));
        lengths.hidden = lengths.dataset.unasked === "true" || form.elements.namedItem("start")?.value === "example";
        // An adapter longer than a half board asks for the long one: the 44 columns of a QFN-88, on 60.
        const widest = Math.max(0, ...boards.filter((board) => board.mount !== "standalone").map((board) => board.size?.[0] ?? 0));
        const length = form.elements.namedItem("board-length");
        if (widest > 28 && length.value === "30") length.value = "60";
      };
      mcu.addEventListener("change", () => { filling = fillSupport(); });
      filling = fillSupport();
      // The environment, then its chips (#312). The list of the microcontrollers stays the model: a tile chooses in it, and
      // a choice made in the list checks its tile. Without what the chips are (an older application), the list is shown.
      // An environment that has chips in the catalogue can be chosen; the others are shown as what is coming.
      const described = [...mcu.options].map((option) => ({option, target: targets.find((target) => target.id === option.value) ?? null}));
      const environmentOf = (id) => described.find(({option}) => option.value === id)?.target?.environment ?? "mcu";
      const offered = new Set(described.map(({option}) => environmentOf(option.value)));
      if (asked && environmentOf(mcu.value) !== asked) {
        const first = described.find(({option}) => environmentOf(option.value) === asked);
        if (first) { mcu.value = first.option.value; filling = fillSupport(); }
      }
      const current = environmentOf(mcu.value);
      const environment = choiceGroup("sf-choices-environment", "Environment", environments.map((entry) => choiceTile("environment", entry.id,
        {...entry, soon: offered.has(entry.id) ? null : entry.soon ?? "No chip in this application", checked: entry.id === current})));
      const about = document.createElement("p");
      about.className = "sf-choice-about";
      const tiled = targets.length > 0;
      const chips = choiceGroup("sf-choices-chip", "Microcontroller", described.map(({option, target}) => {
        const tile = choiceTile("chip", option.value, {
          title: target?.name ?? option.textContent,
          // A chip that has no clock of its own says the time base it is simulated with nowhere: its board gives the clock.
          caption: target ? [target.package, `${target.pins} pins`, target.environment === "fpga" ? "" : megahertz(target.clockHz)].filter(Boolean).join(" · ") : "A description loaded from a file",
          glyph: packageGlyph(target?.package), checked: option.value === mcu.value});
        tile.dataset.environment = target?.environment ?? "mcu";
        return tile;
      }));
      /** Shows the chips of an environment, and chooses its first one when the chip chosen is of another. */
      const showEnvironment = (id) => {
        const entry = environments.find((candidate) => candidate.id === id) ?? environments[0];
        about.textContent = entry.detail;
        chips.querySelector("legend").textContent = entry.title;
        for (const tile of chips.querySelectorAll("label.sf-choice")) tile.hidden = tile.dataset.environment !== entry.id;
        if (environmentOf(mcu.value) === entry.id) return;
        const first = described.find(({option}) => environmentOf(option.value) === entry.id);
        if (!first) return;
        mcu.value = first.option.value;
        mcu.dispatchEvent(new Event("change", {bubbles: true}));
      };
      environment.addEventListener("change", (event) => { if (event.target.name === "environment") showEnvironment(event.target.value); });
      showEnvironment(current);
      chips.addEventListener("change", (event) => {
        if (event.target.name !== "chip" || mcu.value === event.target.value) return;
        mcu.value = event.target.value;
        mcu.dispatchEvent(new Event("change", {bubbles: true}));
      });
      mcu.addEventListener("change", () => {
        for (const radio of chips.querySelectorAll("input[name=chip]")) radio.checked = radio.value === mcu.value;
        // A chip chosen in the list brings its environment with it.
        const chosen = environmentOf(mcu.value);
        const radio = environment.querySelector(`input[name=environment][value=${chosen}]`);
        if (radio && !radio.checked) { radio.checked = true; showEnvironment(chosen); }
      });
      const list = field("Microcontroller", mcu);
      list.hidden = tiled;
      chips.hidden = !tiled;
      const error = errorLine();
      // Where the project starts from (#312): an empty board, made here, or an example, chosen in the gallery, which
      // shows those of the environment chosen first, each with its circuit drawn.
      const start = choiceGroup("sf-choices-start", "Start from", [
        choiceTile("start", "empty", {title: "An empty board", caption: "The chip on its support, to wire", checked: true,
          glyph: `<rect x="4" y="8" width="24" height="16" rx="2"/><path d="M8 13h2M13 13h2M18 13h2M23 13h2M8 19h2M13 19h2M18 19h2M23 19h2"/>`}),
        choiceTile("start", "example", {title: "An example", caption: "Its circuit and what runs on it",
          glyph: `<rect x="4" y="6" width="10" height="8" rx="1.5"/><rect x="18" y="6" width="10" height="8" rx="1.5"/><rect x="4" y="18" width="10" height="8" rx="1.5"/><rect x="18" y="18" width="10" height="8" rx="1.5"/>`}),
      ]);
      const go = button("Create", {primary: true, type: "submit"});
      const fromExample = () => form.elements.namedItem("start").value === "example";
      // An example brings its own name, its support and its board: what an empty board asks is not asked for it.
      const nameField = field("Name", name);
      const showStart = () => {
        const example = fromExample();
        nameField.hidden = example;
        support.hidden = example;
        lengths.hidden = example || lengths.dataset.unasked === "true";
        // What is not asked is not checked either: a name left empty does not keep the gallery from opening.
        form.noValidate = example;
        go.textContent = example ? "Choose an example…" : "Create";
      };
      start.addEventListener("change", showStart);
      // What was opened lately, to open again in one click.
      const known = knownRecents(examples, circuits, root);
      const recent = document.createElement("fieldset");
      recent.className = "sf-card-lengths sf-recent";
      recent.hidden = !known.length;
      const recentLegend = document.createElement("legend");
      recentLegend.textContent = "Recent";
      recent.append(recentLegend, ...known.map(({entry, title, hint}) => {
        const again = button(title, {onClick: () => { closeCard(); openRecent(entry).catch((failure) => showError(failure)); }});
        again.className = "small sf-recent-entry";
        again.dataset.recent = `${entry.kind}:${entry.id}`;  // Of this project, for a file
        again.title = hint;
        return again;
      }));
      form.append(recent, nameField, environment, about, chips, list, start, support, lengths, error, actions(go));
      form.addEventListener("submit", async (event) => {
        event.preventDefault();
        if (fromExample()) {
          // The gallery, with the examples of the environment chosen here first.
          const chosen = environmentOf(mcu.value);
          closeCard();
          api.exampleGallery?.open($("project-menu").querySelector("summary"), {environment: chosen});
          return;
        }
        // The supports of the microcontroller chosen, not those of the one before, even when it changes during the wait.
        for (let waited = null; waited !== filling;) await (waited = filling);
        if (!form.isConnected) return;  // The card was closed meanwhile
        const choice = form.elements.namedItem("board-length").value;
        const columns = choice === "custom" ? Number(custom.value) : Number(choice);
        // The length is the business of the full breadboard (and of an adapter on it): a half or a mini one has its own.
        if (!lengths.hidden && (!Number.isInteger(columns) || columns < 10 || columns > 512)) { error.textContent = "Between 10 and 512 columns."; custom.focus(); return; }
        const chosen = form.elements.namedItem("support")?.value ?? "full";
        const supportOptions = chosen.startsWith("board:") ? {board: chosen.slice(6), ...(lengths.hidden ? {layout: "half"} : {})} : chosen === "full" ? {} : {layout: chosen};
        try {
          await create({name: name.value.trim() || "Untitled circuit", ...(mcu.value ? {mcu: mcu.value} : {}), columns, ...supportOptions});
          closeCard();
          // To the new board: A and the digits of the dock act from there, not from the button of the bar.
          document.activeElement?.blur();
        } catch (failure) {
          error.textContent = failure.message ?? String(failure);
        }
      });
    });
  };
  $("circuit-new").addEventListener("click", () => (card?.anchor === $("circuit-new") ? closeCard() : openNew()));

  // Saving ------------------------------------------------------------------------------------------------------------
  /** The file name a circuit is first given: its name in lower case, words joined by dashes. */
  const fileName = (name) => {
    const base = (name ?? "").normalize("NFD").replace(/[̀-ͯ]/g, "").toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "").slice(0, 64);
    return base || "untitled-circuit";
  };
  /** Hands the JSON of the circuit to the browser as a file, in both modes. */
  const download = async () => {
    const text = await call("sf.circuit.text");
    const name = `${fileName(JSON.parse(text).name)}.json`;
    // In the native window, a dialog of the system says where the file goes; elsewhere the browser downloads it.
    const written = await api.saveFile?.(name, text);
    if (written !== undefined) {
      if (written) { lastDownload = {name: written, text}; announce(`Exported ${written}`); }
      return written ? lastDownload : null;
    }
    lastDownload = {name, text};
    const link = document.createElement("a");
    link.href = URL.createObjectURL(new Blob([text], {type: "application/json"}));
    link.download = name;
    link.hidden = true;
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(link.href), 1000);
    announce(`Downloaded ${name}`);
    return lastDownload;
  };
  const write = async (path, version) => {
    try {
      const saved = JSON.parse(await call("sf.circuit.save", path, version));
      conflict = null;
      closeCard();
      announce(`Saved ${saved.path}`);
      refreshList();
      return saved;
    } catch (error) {
      // Gone from the disk since it was read: written again by Keep mine, nothing to use from the disk.
      const deleted = Boolean(version) && error.code === "siliconforge.unknownFile";
      if (error.code !== "siliconforge.fileChanged" && !deleted) throw error;
      conflict = {path, exists: !version, deleted};
      showConflict();
      return null;
    }
  };
  /** The card that names the file of a first save, or of Save as. */
  const askName = (anchor, label, circuitName) => new Promise((resolve, reject) => {
    openCard(anchor, label, (form) => {
      const name = document.createElement("input");
      name.name = "file";
      name.value = fileName(circuitName);
      name.pattern = "[a-z0-9][a-z0-9-]*";
      name.required = true;
      name.spellcheck = false;
      const path = document.createElement("span");
      path.className = "sf-card-path";
      path.append("circuits/", name, ".json");
      const error = errorLine();
      form.append(field("File", path), error, actions(button("Save", {primary: true, type: "submit"})));
      form.addEventListener("submit", async (event) => {
        event.preventDefault();
        if (!/^[a-z0-9][a-z0-9-]*$/.test(name.value)) { error.textContent = "Lower case letters, digits and dashes."; return; }
        try { resolve(await write(`circuits/${name.value}.json`, "")); }
        catch (failure) { error.textContent = failure.message ?? String(failure); reject(failure); }
      });
    });
  });
  /** Ctrl+S: the file of the circuit, a name the first time; a download in a session of the service. */
  const save = async ({as = false} = {}) => {
    if (!plugged) return null;
    if (session === "saas") return download();
    if (!as && state?.circuitFile) return write(state.circuitFile, state.circuitVersion ?? "");
    // The circuit of now, which a rename an instant ago may have changed before the board drew it again.
    const current = await api.circuit();
    return askName($(as ? "circuit-save-as" : "circuit-save"), as ? "Save as" : "Save", current?.name);
  };
  /** The file changed on the disk since it was read (the agent wrote it), or is there already: mine, or the disk's. */
  const showConflict = () => {
    if (!conflict) return;
    openCard($("circuit-save"), "File changed on the disk", (form) => {
      const text = document.createElement("p");
      const path = document.createElement("code");
      path.textContent = conflict.path;
      text.append(path, conflict.deleted ? " is no longer on the disk." : conflict.exists ? " is already on the disk." : " changed on the disk since it was read.");
      const error = errorLine();
      const choices = [button("Keep mine", {primary: true, onClick: () => keepMine().catch((e) => { error.textContent = e.message; })})];
      if (!conflict.deleted) choices.push(button("Use disk", {onClick: () => useDisk().catch((e) => { error.textContent = e.message; })}));
      form.append(text, error, actions(...choices));
    });
    announce(`${conflict.path} changed on the disk. Keep mine or use the disk version.`);
  };
  /** Writes this circuit over the version now on the disk. */
  const keepMine = async () => {
    if (!conflict) return null;
    const {path, deleted} = conflict;
    const now = deleted ? null : JSON.parse(await call("sf.files.version", path)).version;
    return write(path, now ?? "");
  };
  /** Opens the version on the disk; this circuit is kept as a draft, which the page offers to restore. */
  const useDisk = async () => {
    if (!conflict) return;
    const {path} = conflict;
    conflict = null;
    closeCard();
    await call("sf.circuit.open", path);
    noteOpened("file", path);
    refreshList();
  };
  $("circuit-save").addEventListener("click", () => save().catch((error) => showError(error)));
  $("circuit-save-as").addEventListener("click", () => save({as: true}).catch((error) => showError(error)));
  $("circuit-export").addEventListener("click", () => download().catch((error) => showError(error)));
  document.addEventListener("keydown", (event) => {
    if (!(event.ctrlKey || event.metaKey) || event.altKey || event.key.toLowerCase() !== "s") return;
    // The editor of the sources saves its own file; the terminal keeps its keys.
    if (event.target.closest?.("#editor, #terminal, .xterm")) return;
    event.preventDefault();
    save({as: event.shiftKey}).catch((error) => showError(error));
  });

  // Drafts --------------------------------------------------------------------------------------------------------
  let draftToast = null;
  const offerDraft = (notice) => {
    draftToast?.remove();
    const message = document.createElement("div");
    message.className = "sf-toast ce-floating";
    const restore = document.createElement("button");
    restore.type = "button";
    restore.className = "link";
    restore.textContent = `Restore “${notice.name}”`;
    restore.addEventListener("click", async () => {
      message.remove();
      try { await call("sf.circuit.restore", notice.id); refreshList(); } catch (error) { showError(error); }
    });
    const words = document.createElement("span");
    words.textContent = notice.closed ? "Unsaved changes were kept when the window closed." : "Kept as a draft.";
    message.append(words, " ", restore);
    document.body.append(message);
    draftToast = message;
    announce(`${notice.name} kept as a draft. Restore it from the list of the circuits.`);
    setTimeout(() => { message.remove(); if (draftToast === message) draftToast = null; }, 8000);
  };

  // The empty state: starters over a board without parts -----------------------------------------------------------
  const strip = document.createElement("div");
  strip.className = "ce-starters";
  strip.setAttribute("role", "group");
  strip.setAttribute("aria-label", "Start from a ready-made circuit");
  strip.hidden = true;
  const cards = document.createElement("div");
  cards.className = "ce-starter-cards";
  const help = document.createElement("p");
  help.className = "ce-starter-help";
  help.innerHTML = "<span data-lead>or press</span> <kbd>A</kbd> to browse the catalog, <kbd>1</kbd>–<kbd>5</kbd> for common parts";
  // The examples (a firmware with its circuit) are a click away: the link opens their gallery (ui/examples.js).
  // They are not cards here: over a bare board, more cards would take the drops meant for the board and overflow it.
  const more = document.createElement("button");
  more.type = "button";
  more.className = "link ce-starter-more";
  more.textContent = "open an example…";
  more.addEventListener("click", () => api.exampleGallery?.open(more));
  help.append(", or ", more);
  strip.append(cards, help);
  let startersFor = null;  // The chip and circuit revision the starters were asked for
  const isEmpty = () => !plugged || (!plugged.components.length && !plugged.wires.length);
  const thumbnail = async (starter, host) => {
    const types = [];
    for (const operation of starter.operation.operations) if (operation.op === "add") types.push([operation.type, operation.properties ?? {}]);
    const root = host.attachShadow({mode: "open"});
    const sheet = document.createElement("link");
    sheet.rel = "stylesheet";
    sheet.href = "style.css";
    const fit = document.createElement("style");
    fit.textContent = ".bb-preview { width: 32px; height: 32px; display: block; } .row { display: flex; gap: 2px; }";
    const row = document.createElement("div");
    row.className = "row";
    root.append(sheet, fit, row);
    for (const [type, properties] of types) {
      try {
        const preview = await window.SiliconForge.components.preview(type, properties, {state: {brightness: 1}});
        preview.removeAttribute("width");
        preview.removeAttribute("height");
        row.append(preview);
      } catch { /* The card keeps its words */ }
    }
  };
  const showStarters = async () => {
    const wanted = Boolean(board) && isEmpty();
    if (!wanted) { strip.hidden = true; return; }
    if (strip.parentNode !== board.container) board.container.prepend(strip);
    strip.hidden = false;
    // A board of its own lies above the breadboard, where the strip is: the strip goes to the bottom, over the breadboard.
    strip.classList.toggle("ce-starters-low", board.circuit?.chipBoard?.mount === "standalone");
    const key = `${state?.chipRevision}:${state?.circuitRevision}:${state?.mcu}`;
    if (startersFor === key) return;
    startersFor = key;
    let offered = [];
    try { offered = JSON.parse(await call("sf.circuit.starters")); } catch (error) { console.warn(error.message ?? error); }
    if (startersFor !== key) return;
    starters = offered;
    // Without a starter for this chip, the line stands alone: it starts its own sentence.
    help.querySelector("[data-lead]").textContent = offered.length ? "or press" : "Press";
    cards.replaceChildren(...offered.map((starter) => {
      const element = document.createElement("button");
      element.type = "button";
      element.className = "ce-starter";
      element.dataset.starter = starter.id;
      const art = document.createElement("span");
      art.className = "ce-starter-art";
      const name = document.createElement("span");
      name.className = "ce-starter-title";
      name.textContent = starter.title;
      const text = document.createElement("span");
      text.className = "ce-starter-text";
      text.textContent = starter.description;
      element.append(art, name, text);
      element.setAttribute("aria-label", `${starter.title}: ${starter.description}`);
      element.addEventListener("click", () => start(starter.id).catch((error) => showError(error)));
      thumbnail(starter, art);
      return element;
    }));
  };
  /**
   * Builds a starter in one edit (one undo takes it back), then shows its parts and then its wires one by one, 120 ms
   * apart: the C++ has made them all at once, the page only reveals them.
   */
  const start = async (id) => {
    const container = board?.container;
    container?.classList.add("ce-building");
    try {
      const {created} = JSON.parse(await call("sf.circuit.start", id));
      announce(`${starters.find((starter) => starter.id === id)?.title ?? id} built: ${created.join(", ")}`);
      await api.circuitEditor.settled();
      const step = reducedMotion() ? 0 : 120;
      for (const [index, part] of created.entries()) {
        await new Promise((resolve) => setTimeout(resolve, index ? step : 0));
        board?.container.querySelector(`svg [data-id="${CSS.escape(part)}"]`)?.classList.add("ce-revealed");
      }
      return created;
    } finally {
      setTimeout(() => {
        container?.classList.remove("ce-building");
        for (const part of container?.querySelectorAll(".ce-revealed") ?? []) part.classList.remove("ce-revealed");
      }, 200);
    }
  };

  return {
    /** A new drawing of the board (another chip, another circuit). */
    attach(next, circuit) {
      board = next;
      plugged = circuit;
      render();
      showStarters();
    },
    /** The circuit drawn now, after an edit or a new drawing. */
    sync(circuit) {
      plugged = circuit;
      sync();
      render();
      showStarters();
    },
    update(next) {
      const previous = state;
      state = next;
      if (!previous || previous.circuitFile !== next.circuitFile || previous.circuitOrigin !== next.circuitOrigin) sync();
      if (!previous || previous.circuitModified !== next.circuitModified) render();
      const notice = next.draft;
      const id = notice?.id ?? null;
      if (seenDraft === undefined) { if (notice?.closed) offerDraft(notice); }
      else if (id && id !== seenDraft) offerDraft(notice);
      if (id !== (seenDraft ?? null)) refreshList();
      seenDraft = id;
    },
    refreshList,
    // Automation (tests/ui/README.md)
    create,
    openNew,
    get card() { return card; },
    closeCard,
    save,
    saveAs: () => save({as: true}),
    download,
    get lastDownload() { return lastDownload; },
    get conflict() { return conflict ? {...conflict} : null; },
    keepMine,
    useDisk,
    get list() { return structuredClone(list); },
    get starters() { return strip.hidden ? [] : starters.map((starter) => starter.id); },
    /** What was opened lately, the latest first: [{kind: "example" | "file" | "circuit", id}], a file with the `root` of its project. */
    get recents() { return recents(); },
    /** The same, those that are still there, with their names: [{entry, title, hint}]. */
    recentChoices,
    openRecent,
    noteOpened,
    get startersElement() { return strip; },
    start,
    get toast() { return draftToast?.isConnected ? draftToast : null; },
    fileName,
  };
};
