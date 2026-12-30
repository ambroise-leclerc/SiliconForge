// Sources of the project (ADR 0009, #56): the files of the directory the agent works in, edited and saved from the
// window, with the Git changes against the last commit. The application reads and writes the files (sf.files.*); this
// page keeps one buffer per opened file and watches the disk.
//
// A file changed on disk behind the editor (by the agent, typically) reloads when its buffer is clean. When the buffer
// holds unsaved edits, nothing is replaced: the save is refused by the application, and both versions are shown side by
// side. Choosing the disk version keeps the local text, which Restore brings back, and which is also kept in the
// browser storage of the page until it is restored or discarded.
import {prism} from "./vendor.js";

export const createEditor = (root, host) => {
  const $ = (selector) => root.querySelector(selector);
  const pollInterval = 1500;
  // Per project directory, by its full path: two projects served from one origin (one port) may both have a main.cpp,
  // and even a folder of the same name.
  const storageKey = (path) => `siliconforge.recovered.${listing.root}/${path}`;

  let listing = {name: "", root: "", git: false, truncated: false, files: []};
  let listingJson = "";
  const buffers = new Map();  // path -> {path, base, version, text, lineEndings, error, deleted, stale, recovered}
  let current = null;         // The buffer shown.
  let mode = "edit";          // "edit" or "diff".
  let conflict = null;        // {buffer, mine, disk, diskVersion}: the two versions of a refused save.
  let filter = {text: "", changedOnly: true};
  let timer = null;
  let ticks = 0;
  let polling = false;
  let chain = Promise.resolve();  // Reads and saves, one after the other.
  let notice = "";
  let said = "";  // What the page says about the editor as a whole (say), until the next gesture in it

  const parse = (json) => JSON.parse(json);

  // Syntax highlighting: Prism (ui/vendor/prism) colors a copy of the text drawn under the transparent textarea.
  const languages = {
    c: "c", h: "c", cpp: "cpp", cc: "cpp", cxx: "cpp", hpp: "cpp", hh: "cpp", hxx: "cpp", ino: "cpp", py: "python", json: "json", sh: "bash", bash: "bash",
    cmake: "cmake", js: "javascript", mjs: "javascript", css: "css", html: "markup", htm: "markup", xml: "markup", svg: "markup", md: "markdown",
    yml: "yaml", yaml: "yaml", mk: "makefile", toml: "toml", ini: "ini", cfg: "ini", rs: "rust",
    v: "verilog", vh: "verilog", sv: "verilog", svh: "verilog", vhd: "vhdl", vhdl: "vhdl",
  };
  const maxHighlighted = 200000;  // Characters: beyond that the text stays plain, so that typing stays smooth.
  let drawn = null;               // [text, language] of the highlighted copy.
  let frame = 0;

  /** The Prism grammar of a file, from its name. */
  function languageOf(path) {
    const name = path.split("/").pop();
    if (name === "CMakeLists.txt") return "cmake";
    if (name === "Makefile" || name === "makefile" || name === "GNUmakefile") return "makefile";
    const dot = name.lastIndexOf(".");
    return dot > 0 ? languages[name.slice(dot + 1).toLowerCase()] ?? null : null;
  }

  // The lines a tool of the last build named (mark()), by file: [{line, severity, message}]. They follow the text as
  // it is edited (moveMarks) and go with the next build.
  const marks = new Map();
  let marksRevision = 0;
  let gutterDrawn = "";

  /** The marks of the file shown, one per line: its worst severity and its messages. */
  function marksShown() {
    const list = current && !current.error && !current.deleted ? marks.get(current.path) ?? [] : [];
    const byLine = new Map();
    for (const mark of list) {
      const at = byLine.get(mark.line) ?? {line: mark.line, severity: mark.severity, messages: []};
      if (mark.severity === "error") at.severity = "error";
      at.messages.push(`${mark.severity}: ${mark.message}`);
      byLine.set(mark.line, at);
    }
    return [...byLine.values()].sort((a, b) => a.line - b.line);
  }

  /** Redraws the numbers of the lines and the marks when the number of lines, the file or the marks changed. */
  function drawGutter() {
    const text = $("[data-view=text]").value;
    let count = 1;
    for (let at = text.indexOf("\n"); at !== -1; at = text.indexOf("\n", at + 1)) ++count;
    const key = `${count}:${marksRevision}:${current?.path ?? ""}:${conflict !== null}`;
    if (key === gutterDrawn) return;
    gutterDrawn = key;
    const lines = $("[data-view=lines]");
    if (lines.dataset.count !== String(count)) {
      lines.textContent = Array.from({length: count}, (_, index) => index + 1).join("\n");
      lines.dataset.count = String(count);
    }
    $("[data-view=code]").style.setProperty("--gutter-digits", String(Math.max(2, String(count).length)));
    const shown = marksShown();
    const drawn = (className) => shown.map((mark) => {
      const element = document.createElement("span");
      element.className = `${className} ${mark.severity}`;
      element.style.setProperty("--line", String(Math.min(Math.max(mark.line, 1), count)));
      element.dataset.line = String(mark.line);
      if (className === "editor-mark") element.title = mark.messages.join("\n");
      return element;
    });
    $("[data-view=marks]").replaceChildren(...drawn("editor-mark"));
    $("[data-view=bands]").replaceChildren(...drawn("editor-band"));
    // Said in the bar too, with a way to go from one to the next: the gutter is not read by a screen reader.
    const errors = shown.filter((mark) => mark.severity === "error").length, warnings = shown.length - errors;
    const problems = $("[data-readout=problems]");
    problems.textContent = [errors ? `${errors} error${errors > 1 ? "s" : ""}` : null, warnings ? `${warnings} warning${warnings > 1 ? "s" : ""}` : null].filter(Boolean).join(" · ");
    problems.dataset.worst = errors ? "error" : "warning";
    $("[data-view=problems]").hidden = shown.length === 0 || conflict !== null;  // Two versions to settle: no line to go to
  }

  /**
   * Where the lines of the text `before` are in the text `after`: a function from a line (from 1) to a line. The lines
   * above and below what changed are the same lines. Inside what changed, which may hold several edits apart from one
   * another, the lines that are there once before and once after, in the same order, are the same lines too (the
   * anchors); a line between two anchors keeps its distance to the one above, within what lies between them.
   */
  function lineMap(before, after) {
    const a = before.split("\n"), b = after.split("\n");
    let top = 0;
    while (top < a.length && top < b.length && a[top] === b[top]) ++top;
    let bottom = 0;
    while (bottom < a.length - top && bottom < b.length - top && a[a.length - 1 - bottom] === b[b.length - 1 - bottom]) ++bottom;
    const endA = a.length - bottom, endB = b.length - bottom;  // What changed: [top, endA) before, [top, endB) after
    const once = (lines, from, to) => {
      const seen = new Map();
      for (let index = from; index < to; ++index) seen.set(lines[index], seen.has(lines[index]) ? -1 : index);
      return seen;
    };
    const inA = once(a, top, endA), inB = once(b, top, endB);
    const pairs = [];
    for (let index = top; index < endA; ++index) {
      const other = inB.get(a[index]);
      if (inA.get(a[index]) === index && other !== undefined && other >= 0) pairs.push([index, other]);
    }
    // The longest run of those pairs that keeps their order in both texts.
    const tails = [], previous = new Array(pairs.length).fill(-1);
    pairs.forEach(([, other], index) => {
      let low = 0, high = tails.length;
      while (low < high) {
        const middle = (low + high) >> 1;
        if (pairs[tails[middle]][1] < other) low = middle + 1; else high = middle;
      }
      if (low > 0) previous[index] = tails[low - 1];
      tails[low] = index;
    });
    const anchors = [];
    for (let index = tails.length ? tails[tails.length - 1] : -1; index !== -1; index = previous[index]) anchors.push(pairs[index]);
    anchors.reverse();
    return (line) => {
      const index = line - 1;
      if (index < top) return line;
      if (index >= endA) return line + b.length - a.length;
      let low = 0, high = anchors.length;
      while (low < high) {
        const middle = (low + high) >> 1;
        if (anchors[middle][0] <= index) low = middle + 1; else high = middle;
      }
      const above = low > 0 ? anchors[low - 1] : [top - 1, top - 1];        // The last line that is the same, at or above
      const below = low < anchors.length ? anchors[low] : [endA, endB];     // The first one below
      const first = Math.max(above[1], top), last = Math.max(below[1] - 1, first);
      return Math.min(Math.max(above[1] + index - above[0], first), last, b.length - 1) + 1;
    };
  }

  /** Keeps the marks of a file on their lines when its text goes from `before` to `after`. */
  function moveMarks(path, before, after) {
    const list = marks.get(path);
    if (!list?.length || before === after) return;
    const moved = lineMap(before, after);
    for (const mark of list) mark.line = moved(mark.line);
    ++marksRevision;
  }

  /** Puts the caret on a line of the text (from 1) and brings it in view. */
  function selectLine(line) {
    const area = $("[data-view=text]");
    const lines = area.value.split("\n");
    const index = Math.min(Math.max(line, 1), lines.length) - 1;
    const start = lines.slice(0, index).reduce((sum, text) => sum + text.length + 1, 0);
    area.focus({preventScroll: true});
    area.setSelectionRange(start, start + lines[index].length);
    const height = parseFloat(getComputedStyle(area).lineHeight) || 16;
    area.scrollTop = Math.max(0, (index - 3) * height);
    syncScroll();
  }

  // Prism, once it is there with all its grammars (ui/vendor.js): asked for by the first file that has one.
  let Prism = null;
  const colours = () => prism().then((library) => { Prism = library; });
  let colouring = null;  // It was asked for by highlight(), and is not there yet
  /** Redraws the colored copy when the text or the language changed. */
  function highlight() {
    drawGutter();
    const code = $("[data-view=highlight]");
    const area = $("[data-view=text]");
    const text = area.value;
    const wanted = current ? languageOf(current.path) : null;
    // Before Prism is there (a file shown by another way than openFile), the text is plain, and coloured once it is.
    if (wanted && !Prism && !colouring) colouring = colours().then(() => highlight(), () => { colouring = null; });
    const language = wanted && Prism?.languages?.[wanted] && text.length <= maxHighlighted ? wanted : null;
    if (drawn && drawn[0] === text && drawn[1] === language) return;
    drawn = [text, language];
    code.dataset.language = language ?? "plain";
    // The last line break is drawn so that a final empty line has its height. Prism escapes the text it returns.
    if (language) code.innerHTML = Prism.highlight(text, Prism.languages[language], language) + "\n";
    else code.textContent = text + "\n";
    syncScroll();
  }

  function syncScroll() {
    const area = $("[data-view=text]");
    const pre = $("[data-view=highlight]").parentElement;
    pre.scrollTop = area.scrollTop;
    pre.scrollLeft = area.scrollLeft;
    $("[data-view=gutter]").scrollTop = area.scrollTop;
  }
  const dirty = (buffer) => buffer && buffer.error === null && !buffer.deleted && buffer.text !== buffer.base;

  const api = {
    ready: null,
    get files() { return listing.files.map((file) => ({...file})); },
    get git() { return listing.git; },
    /** What the page shows: the file, whether it holds unsaved edits, the view, the pending conflict and the kept text. */
    get state() {
      return {
        path: current?.path ?? null, dirty: dirty(current) ?? false, stale: current?.stale ?? false, deleted: current?.deleted ?? false,
        error: current?.error ?? null, view: mode, conflict: conflict !== null, recovered: current?.recovered ?? null, notice,
      };
    },
    /** Whether a file opened in this page holds edits that are not saved. */
    get unsaved() { return [...buffers.values()].some((buffer) => dirty(buffer)); },
    /** Whether a file opened in this page keeps a local text beside it, which Restore or Discard settles. */
    get keeping() { return [...buffers.values()].some((buffer) => typeof buffer.recovered === "string"); },
    /**
     * What this page holds that the disk does not: [{path, version, text?, kept?}], the text typed and not saved over
     * that version of the file, and the local text kept beside it after a conflict. Handed to another window of the sources.
     */
    get edits() {
      syncBuffer();  // What is in the text area now
      return [...buffers.values()].filter((buffer) => dirty(buffer) || typeof buffer.recovered === "string").map((buffer) => ({
        path: buffer.path, version: buffer.version,
        ...(dirty(buffer) ? {text: buffer.text} : {}), ...(typeof buffer.recovered === "string" ? {kept: buffer.recovered} : {}),
      }));
    },
    /**
     * Takes what another window of the sources held (see `edits`): each file is as it was there, with its unsaved text
     * and the text kept beside it. A file that changed on the disk since is marked: saving shows both versions first.
     * Shows the last one. The files of this page are clean then: the sources leave a window only once they are.
     */
    adopt: (edits) => enqueue(async () => {
      syncBuffer();  // What is in the text area now
      let last = null;
      for (const edit of Array.isArray(edits) ? edits : []) {
        if (!edit || typeof edit.path !== "string") continue;
        await host.ready;
        if (!listing.root) await refreshList();
        let buffer = buffers.get(edit.path);
        if (!buffer) { buffer = await load(edit.path); buffers.set(edit.path, buffer); }
        if (buffer.error || buffer.deleted) {
          // The file is gone or is no longer text: what was typed is kept beside it, where Restore finds it.
          const text = both(edit);
          if (typeof text === "string") { buffer.recovered = text; storeRecovery(edit.path, text); last = buffer; }
          continue;
        }
        // What was typed here since the sources came back stays: a late message of their window is kept beside the file.
        const typedHere = dirty(buffer) && buffer.text !== buffer.adopted;
        if (typeof edit.text === "string" && edit.text !== buffer.text && typedHere) {
          buffer.recovered = both(edit);
          storeRecovery(edit.path, buffer.recovered);
          last = buffer;
          continue;
        }
        if (typeof edit.text === "string" && edit.text !== buffer.text) {
          if (edit.version && edit.version !== buffer.version) { buffer.version = edit.version; buffer.stale = true; }
          buffer.text = buffer.adopted = edit.text;
          last = buffer;
        }
        if (typeof edit.kept === "string" && edit.kept !== buffer.recovered) {
          buffer.recovered = edit.kept;
          storeRecovery(edit.path, edit.kept);
          last = buffer;
        }
      }
      if (last) { current = last; conflict = null; mode = "edit"; render(); }
      return Boolean(last);
    }),
    /** Says something in the notice of the editor, until the next click or key in it. */
    say(text) { said = String(text ?? ""); renderBar(); },
    get text() { return current ? current.text : ""; },
    /** The language the text is colored as ("cpp", "python"...), "plain" when it is not. */
    get language() { return $("[data-view=highlight]").dataset.language ?? "plain"; },
    set text(value) { edit(value); },
    /** The two versions of a refused save: {mine, disk}, or null. */
    get conflict() { return conflict ? {mine: conflict.mine, disk: conflict.disk} : null; },
    open: (path) => enqueue(() => openFile(path)),
    /** Opens a file and puts the caret on a line of it (from 1), in view: where a message of a build points. */
    reveal: (path, line) => enqueue(async () => {
      await openFile(path);
      const area = $("[data-view=text]");
      if (!current || current.error || current.deleted || conflict !== null) return api;  // No text to show a line of
      if (mode !== "edit") await view("edit");  // The changes were shown: the line is one of the text
      if (line >= 1) selectLine(line);
      return api;
    }),
    /**
     * Marks the lines the tools of a build named: [{path, line, severity, message}], which replace those of the build
     * before. The marks of a file are drawn in its gutter, and follow its text as it is edited. The lines are those of
     * the files as they are saved.
     */
    mark(list) {
      marks.clear();
      for (const {path, line, severity, message} of list) {
        if (!marks.has(path)) marks.set(path, []);
        marks.get(path).push({line: line >= 1 ? line : 1, severity: severity === "error" ? "error" : "warning", message: String(message ?? "")});
      }
      // A build reads the files as they are saved: in a file that holds edits not saved yet, the lines it named are
      // those of the saved text, and are brought to where the edits moved them.
      for (const [path, buffer] of buffers)
        if (marks.has(path) && dirty(buffer)) moveMarks(path, buffer.base, path === current?.path && mode === "edit" && conflict === null ? $("[data-view=text]").value : buffer.text);
      ++marksRevision;
      drawGutter();
    },
    /** Where the lines of a text are in another (see lineMap): a function from a line to a line. */
    lineMap,
    /** The marks of the file shown, one per line: [{line, severity, messages}]. */
    get marks() { return marksShown(); },
    /** Goes to the next marked line after the caret (the first one after the last), and says its messages. */
    nextProblem() {
      const shown = marksShown();
      if (shown.length === 0 || conflict !== null) return null;
      // The changes were shown: the line is one of the text. Showing the text is done at once (only the changes are
      // read from the application).
      if (mode !== "edit") view("edit").catch(fail);
      const area = $("[data-view=text]");
      const at = area.value.slice(0, area.selectionStart).split("\n").length;
      const next = shown.find((mark) => mark.line > at) ?? shown[0];
      selectLine(next.line);
      api.say(`Line ${next.line}: ${next.messages.join("; ")}`);
      return next;
    },
    save: () => enqueue(save),
    keepMine: () => enqueue(() => resolve("mine")),
    useDisk: () => enqueue(() => resolve("disk")),
    cancel: () => enqueue(() => resolve("cancel")),
    restore,
    discardRecovered,
    view,
    poll: () => enqueue(poll),
    refresh: () => enqueue(refreshList),
    setFilter(next) { filter = {...filter, ...next}; $("[data-input=changed]").checked = filter.changedOnly; $("[data-input=filter]").value = filter.text; renderList(); },
    show,
    display,
    close,
  };

  function enqueue(task) {
    const result = chain.then(task);
    chain = result.catch(() => {});
    return result;
  }

  function fail(error) {
    const message = $("[data-readout=error]");
    message.textContent = error ? `${error.code ?? ""} ${error.message ?? error}`.trim() : "";
    message.hidden = !error;
  }

  // Drawing ----------------------------------------------------------------------------------------------------------

  function renderList() {
    const text = filter.text.trim().toLowerCase();
    const shown = listing.files.filter((file) => (!filter.changedOnly || file.status !== "") && (!text || file.path.toLowerCase().includes(text)));
    const list = $("[data-view=files]");
    list.replaceChildren(...shown.map((file) => {
      const item = document.createElement("li");
      const button = document.createElement("button");
      button.type = "button";
      button.className = "file";
      button.dataset.path = file.path;
      if (current?.path === file.path) button.setAttribute("aria-current", "true");
      const badge = document.createElement("span");
      badge.className = "badge";
      badge.dataset.status = file.status;
      badge.textContent = file.status || " ";
      badge.title = {M: "modified", A: "added", D: "deleted", R: "renamed", U: "conflict", "?": "not tracked"}[file.status] ?? "unchanged";
      const name = document.createElement("span");
      name.className = "name";
      name.textContent = file.path;
      button.append(badge, name);
      if (dirty(buffers.get(file.path))) {
        const mark = document.createElement("span");
        mark.className = "unsaved";
        mark.textContent = "●";
        mark.title = "unsaved edits";
        button.append(mark);
      }
      button.addEventListener("click", () => api.open(file.path).catch(fail));
      item.append(button);
      return item;
    }));
    const empty = $("[data-readout=empty]");
    empty.hidden = shown.length > 0;
    empty.textContent = listing.files.length === 0 ? "No file in the project directory."
      : filter.changedOnly && !text ? (listing.git ? "No change against the last commit. Untick “Changed only” to list every file." : "Not a Git repository: no changes to show. Untick “Changed only” to list every file.")
      : "No file matches.";
    $("[data-readout=project]").textContent = `${listing.name}${listing.git ? "" : " (no Git)"}${listing.truncated ? " (list cut)" : ""}`;
  }

  function renderBar() {
    const buffer = current;
    $("[data-readout=file]").textContent = buffer ? buffer.path : "No file open";
    const state = $("[data-readout=state]");
    state.textContent = !buffer ? "" : buffer.error ? "not shown" : buffer.deleted ? "deleted" : dirty(buffer) ? "unsaved" : "saved";
    state.dataset.state = !buffer ? "none" : buffer.error ? "error" : buffer.deleted ? "deleted" : dirty(buffer) ? "dirty" : "clean";
    $("[data-action=save]").disabled = !buffer || !dirty(buffer) || conflict !== null || buffer.lineEndings === "mixed";
    for (const tab of root.querySelectorAll("[data-mode]")) {
      tab.setAttribute("aria-selected", String(tab.dataset.mode === mode));
      tab.disabled = !buffer;
    }
    const messages = [];
    if (buffer?.gone) messages.push("This file is gone from the disk, or is no longer text. Your text stays in the editor.");
    if (buffer?.stale) messages.push("This file changed on disk. Saving will show both versions before anything is written.");
    if (buffer?.lineEndings === "mixed") messages.push("This file mixes line endings: it is shown, not editable, so that saving cannot alter them.");
    if (buffer?.error) messages.push(buffer.error);
    if (said) messages.push(said);
    notice = messages.join(" ");
    const area = $("[data-readout=notice]");
    area.textContent = notice;
    area.hidden = notice === "";
    const kept = $("[data-view=recovered]");
    kept.hidden = typeof buffer?.recovered !== "string";  // An empty text is a text kept too
  }

  function renderBody() {
    const text = $("[data-view=text]");
    const diff = $("[data-view=diff]");
    const buffer = current;
    const showText = mode === "edit" && buffer && !buffer.error && !buffer.deleted && conflict === null;
    text.hidden = !(mode === "edit" && conflict === null);
    $("[data-view=code]").hidden = text.hidden;
    text.disabled = !showText || buffer.lineEndings === "mixed";
    if (buffer && !buffer.error && !buffer.deleted && text.value !== buffer.text) text.value = buffer.text;
    if (!buffer || buffer.error || buffer.deleted) text.value = "";
    highlight();
    diff.hidden = !(mode === "diff" && conflict === null);
    $("[data-view=conflict]").hidden = conflict === null;
    if (conflict) {
      $("[data-view=mine]").value = conflict.mine;
      $("[data-view=disk]").value = conflict.disk ?? "";
      $("[data-readout=gone]").hidden = conflict.disk !== null;
      $("[data-action=keep-mine]").disabled = conflict.disk === null;
      $("[data-action=use-disk]").disabled = conflict.disk === null;
    }
  }

  function render() {
    renderList();
    renderBar();
    renderBody();
  }

  function drawDiff(result) {
    const pre = $("[data-view=diff]");
    pre.replaceChildren();
    const lines = result.diff === "" ? [] : result.diff.replace(/\n$/, "").split("\n");
    if (lines.length === 0) {
      pre.textContent = !result.git ? "Not a Git repository: there is nothing to compare this file with." : "No change against the last commit.";
      pre.dataset.empty = "true";
      return;
    }
    delete pre.dataset.empty;
    for (const line of lines) {
      const row = document.createElement("span");
      row.className = line.startsWith("@@") ? "hunk" : line.startsWith("+++") || line.startsWith("---") || line.startsWith("diff ") || line.startsWith("index ")
        || line.startsWith("new file") || line.startsWith("deleted file") || line.startsWith("\\") ? "meta" : line.startsWith("+") ? "add" : line.startsWith("-") ? "del" : "ctx";
      row.textContent = line + "\n";
      pre.append(row);
    }
    if (result.truncated) {
      const row = document.createElement("span");
      row.className = "meta";
      row.textContent = "… the diff is cut here.\n";
      pre.append(row);
    }
  }

  // Files ------------------------------------------------------------------------------------------------------------

  async function refreshList() {
    await host.ready;
    const json = await host.call("sf.files.list");
    if (json === listingJson) return;
    listingJson = json;
    listing = parse(json);
    renderList();
  }

  /** The texts another window held for a file, as one text to keep: there is one place to keep a text beside a file. */
  const both = (edit) => {
    const texts = [edit.text, edit.kept].filter((text) => typeof text === "string");
    return texts.length === 2 ? `${texts[0]}\n======= kept beside the file =======\n${texts[1]}` : texts[0];
  };
  const storedRecovery = (path) => {
    try { return localStorage.getItem(storageKey(path)); } catch { return null; }
  };
  const storeRecovery = (path, text) => {
    try {
      if (text === null) localStorage.removeItem(storageKey(path)); else localStorage.setItem(storageKey(path), text);
    } catch { /* Storage may be unavailable: the text stays in the page. */ }
  };

  /** Reads `path` from disk into a buffer. */
  async function load(path) {
    const buffer = {path, base: "", version: null, text: "", lineEndings: "lf", error: null, deleted: false, stale: false, gone: false, recovered: storedRecovery(path)};
    try {
      const file = parse(await host.call("sf.files.read", path));
      buffer.version = file.version;
      buffer.lineEndings = file.lineEndings;
      const probe = document.createElement("textarea");  // The text as a textarea holds it: its line ends are "\n".
      probe.value = file.content;
      buffer.base = buffer.text = probe.value;
    } catch (error) {
      if (listing.files.find((file) => file.path === path)?.status === "D") buffer.deleted = true;
      else buffer.error = error.code === "siliconforge.notText" ? "This file is not UTF-8 text: its changes can still be shown."
        : error.code === "siliconforge.tooLarge" ? "This file is larger than 1 MiB: its changes can still be shown." : `${error.code ?? ""} ${error.message ?? error}`.trim();
    }
    return buffer;
  }

  // The files asked for: the last one asked for is the one shown, and who asked for another before it waits for it.
  let opened = 0;
  let latest = null;
  function openFile(path) {
    const asked = ++opened;
    return (latest = showFile(path, asked));
  }
  async function showFile(path, asked) {
    fail(null);
    await host.ready;
    if (!listing.root) await refreshList();  // The key of the kept text names the project.
    let buffer = buffers.get(path);
    if (!buffer) {
      buffer = await load(path);
      // Read twice when it was asked for twice: the text the first reading brought is the one kept.
      if (buffers.has(path)) buffer = buffers.get(path);
      else buffers.set(path, buffer);
    }
    // Prism is loaded for the first file it has a grammar for (ui/vendor.js): the file is shown coloured at once.
    // Without it the text is shown plain.
    if (!Prism && languageOf(path)) await colours().catch(() => {});
    if (asked !== opened) return latest;  // Another file was asked for meanwhile: it is the one shown
    // The file shown until now could be edited while this one was read: its text is taken as it is now.
    syncBuffer();
    current = buffer;
    conflict = null;
    if (buffer.deleted || buffer.error) mode = "diff";
    render();
    if (mode === "diff") await loadDiff();
    await poll();
    return api;
  }

  /** The textarea is the buffer's text while the file is shown. */
  function syncBuffer() {
    if (current && !current.error && !current.deleted && conflict === null && mode === "edit") current.text = $("[data-view=text]").value;
  }

  function edit(value) {
    if (!current || current.error || current.deleted || conflict !== null) throw new Error("No file to edit");
    said = "";
    moveMarks(current.path, current.text, value);
    current.text = value;
    $("[data-view=text]").value = value;
    highlight();
    renderBar();
    renderList();
  }

  async function view(next) {
    syncBuffer();
    mode = next;
    render();
    if (next === "diff") await loadDiff();
  }

  async function loadDiff() {
    const buffer = current;
    if (!buffer) return;
    try {
      const result = parse(await host.call("sf.files.diff", buffer.path));
      if (current === buffer && mode === "diff") drawDiff(result);
    } catch (error) {
      if (current === buffer) fail(error);
    }
  }

  // Saving and the two versions ---------------------------------------------------------------------------------------

  async function save() {
    syncBuffer();
    const buffer = current;
    if (!buffer || !dirty(buffer) || conflict !== null) return false;
    fail(null);
    return write(buffer, buffer.version);
  }

  /** Writes the text of `buffer` over the file if it is still `version`; otherwise shows both versions. */
  async function write(buffer, version) {
    const mine = buffer.text;
    try {
      const result = parse(await host.call("sf.files.write", buffer.path, mine, version));
      buffer.base = mine;
      buffer.version = result.version;
      buffer.stale = false;
      conflict = null;
      render();
      host.saved?.(buffer.path);  // What reads this file (the manifest of the project) reads it again
      await refreshList();
      if (mode === "diff") await loadDiff();
      return true;
    } catch (error) {
      if (error.code !== "siliconforge.fileChanged" && error.code !== "siliconforge.unknownFile" && error.code !== "siliconforge.notText") {
        fail(error);
        throw error;
      }
      let disk = null, diskVersion = null;
      try {
        const file = parse(await host.call("sf.files.read", buffer.path));
        const probe = document.createElement("textarea");
        probe.value = file.content;
        disk = probe.value;
        diskVersion = file.version;
      } catch { /* The file is gone or no longer text. */ }
      conflict = {buffer, mine, disk, diskVersion};
      buffer.stale = true;
      render();
      return false;
    }
  }

  async function resolve(choice) {
    if (!conflict) return false;
    const {buffer, mine, disk, diskVersion} = conflict;
    if (choice === "cancel") {
      conflict = null;
      render();
      return false;
    }
    if (choice === "mine") {
      conflict = null;
      return write(buffer, diskVersion);  // On top of the version just read; refused again if it moved once more.
    }
    // The disk version replaces the buffer; the local text is kept apart so that nothing typed is lost.
    buffer.recovered = mine;
    storeRecovery(buffer.path, mine);
    buffer.base = buffer.text = disk;
    buffer.version = diskVersion;
    buffer.stale = false;
    conflict = null;
    render();
    await refreshList();
    return true;
  }

  /** Puts the local text kept by "use the disk version" back in the buffer, to be saved over the current disk version. */
  function restore() {
    if (typeof current?.recovered !== "string") return false;
    current.text = current.recovered;
    current.recovered = null;
    storeRecovery(current.path, null);
    render();
    return true;
  }

  function discardRecovered() {
    if (typeof current?.recovered !== "string") return;
    current.recovered = null;
    storeRecovery(current.path, null);
    render();
  }

  // Watching the disk --------------------------------------------------------------------------------------------------

  /** Compares the shown file with the disk: a clean buffer reloads, an edited one is flagged. */
  async function poll() {
    ticks += 1;
    const buffer = current;
    if (ticks % 2 === 0) await refreshList().catch(() => {});
    if (buffer && !buffer.error && conflict === null) {
      let answer;
      try { answer = parse(await host.call("sf.files.version", buffer.path)); } catch { answer = null; }
      if (current === buffer && conflict === null && answer) {
        if (answer.version === null) {
          if (!dirty(buffer) && !buffer.error && listing.files.find((file) => file.path === buffer.path)?.status === "D") {
            // Deleted and nothing unsaved: it becomes a change to read, like a file opened after its deletion.
            Object.assign(buffer, {deleted: true, base: "", text: "", version: null, gone: false, stale: false});
            mode = "diff";
          } else {
            buffer.gone = !buffer.deleted && !buffer.error;  // Removed, or no longer text: the buffer keeps what it holds.
          }
          render();
          if (mode === "diff") await loadDiff();
        } else if (answer.version !== buffer.version || buffer.gone) {
          buffer.gone = false;
          syncBuffer();
          if (!dirty(buffer)) {
            const fresh = await load(buffer.path);
            if (current === buffer && !dirty(buffer) && buffer.version !== fresh.version) {
              Object.assign(buffer, {base: fresh.base, text: fresh.text, version: fresh.version, lineEndings: fresh.lineEndings, error: fresh.error, deleted: fresh.deleted, stale: false});
            }
          } else {
            buffer.stale = true;
          }
          render();
        }
      }
    }
    if (mode === "diff" && current) await loadDiff();
    renderBar();
  }

  /** Brings the editor forward, or goes back to the bench: through the tabs of the window when it has them. */
  function show(visible = root.hidden) {
    if (host.select) host.select(visible);
    else display(visible);
  }

  /** Shows or hides the panel itself, and looks at the disk while it is shown; the window calls it from its tabs. */
  function display(visible) {
    root.hidden = !visible;
    clearInterval(timer);
    timer = null;
    if (visible) {
      enqueue(refreshList).catch(fail);
      // One look at the disk at a time: a slow answer does not queue the next ones behind it.
      timer = setInterval(() => {
        if (polling) return;
        polling = true;
        api.poll().catch(() => {}).finally(() => { polling = false; });
      }, pollInterval);
    }
  }

  function close() { show(false); }

  $("[data-view=text]").addEventListener("input", (event) => {
    if (current && !current.error && !current.deleted && conflict === null && mode === "edit") moveMarks(current.path, current.text, event.target.value);
    syncBuffer(); renderBar(); renderList();
    cancelAnimationFrame(frame);
    frame = requestAnimationFrame(highlight);
  });
  $("[data-view=text]").addEventListener("scroll", syncScroll);
  $("[data-view=text]").addEventListener("keydown", (event) => {
    if ((event.ctrlKey || event.metaKey) && event.key === "s") {
      event.preventDefault();
      api.save().catch(fail);
    }
  });
  // What the page said goes with the next gesture in the editor.
  for (const type of ["pointerdown", "keydown"]) root.addEventListener(type, () => { if (said) { said = ""; renderBar(); } }, true);
  $("[data-action=save]").addEventListener("click", () => api.save().catch(fail));
  $("[data-action=next-problem]").addEventListener("click", () => api.nextProblem());
  $("[data-action=refresh]").addEventListener("click", () => api.poll().catch(fail));
  $("[data-action=close]").addEventListener("click", close);
  $("[data-action=keep-mine]").addEventListener("click", () => api.keepMine().catch(fail));
  $("[data-action=use-disk]").addEventListener("click", () => api.useDisk().catch(fail));
  $("[data-action=cancel]").addEventListener("click", () => api.cancel().catch(fail));
  $("[data-action=restore]").addEventListener("click", restore);
  $("[data-action=discard]").addEventListener("click", discardRecovered);
  $("[data-input=changed]").addEventListener("change", (event) => { filter.changedOnly = event.target.checked; renderList(); });
  $("[data-input=filter]").addEventListener("input", (event) => { filter.text = event.target.value; renderList(); });
  for (const tab of root.querySelectorAll("[data-mode]")) tab.addEventListener("click", () => view(tab.dataset.mode).catch(fail));

  api.ready = Promise.resolve();
  render();
  return api;
};
