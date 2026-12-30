// Agent terminal (ADR 0009, #55): the client the user installed (Claude Code, Codex, OpenCode, Mistral Vibe) or the
// shell runs in a native pseudoterminal in the project directory, drawn by xterm.js. The application names the programs
// (sf.terminal.clients) and keeps each session across page reloads and while another one is shown; the page only
// attaches to one, resizes it, types in it and hangs it up. Closing a client leaves the bench as it was.
import {xterm} from "./vendor.js";

export const createTerminal = (root, host) => {
  const $ = (selector) => root.querySelector(selector);
  const css = (name) => getComputedStyle(document.documentElement).getPropertyValue(name).trim();

  let list = {enabled: false, clients: []};
  let shown = null;       // {id, terminal, page}: what is attached now.
  let status = {client: null, running: false, exitCode: null};
  let latest = 0;         // Ticket of the latest open().
  let queue = Promise.resolve();  // The openings, one after the other.
  let watch = null;       // The wait for the client shown to join the MCP server of the window.

  const api = {
    ready: null,
    get clients() { return list.clients; },
    get enabled() { return list.enabled; },
    get state() { return {...status}; },
    /** How long a client may take to join the window before the person is told, and how often it is looked at (ms). */
    joinDelay: 20000,
    joinPeriod: 1000,
    /** The xterm.js Terminal now attached, or null. */
    get terminal() { return shown?.terminal ?? null; },
    open,
    hangUp,
    show,
    display,
    refresh,
  };

  const parse = (json) => JSON.parse(json);

  function theme() {
    return {background: css("--bg") || "#0d1117", foreground: css("--text") || "#e6edf3", cursor: css("--text") || "#e6edf3"};
  }

  function render() {
    const select = $("[data-select=client]");
    const open = $("[data-action=open]");
    const close = $("[data-action=hangup]");
    const readout = $("[data-readout=status]");
    const attached = status.client !== null;
    select.disabled = !list.enabled;
    open.disabled = !list.enabled || select.selectedOptions[0]?.dataset.available !== "true";
    open.textContent = attached && !status.running && select.value === status.client ? "Restart" : "Open";
    close.disabled = !attached || !status.running;
    $("[data-readout=disabled]").hidden = list.enabled;
    // The line is about what can be typed into: the session that runs, else the client that Open would start.
    const about = attached && status.running ? status.client : select.value;
    renderGuard(list.clients.find((client) => client.id === about));
    readout.dataset.state = !attached ? "idle" : status.running ? "running" : "exited";
    readout.textContent = !attached ? "" : status.running ? "running" : `exited (${status.exitCode})`;
  }

  /** What stands between the client chosen and a write outside the project (#173), and where the project is. */
  function renderGuard(client) {
    const line = $("[data-readout=guard]");
    const guard = client?.available ? client.guard : null;
    line.hidden = !guard;
    line.textContent = guard ? `${client.title}: ${guard.message}` : "";
    line.dataset.mode = guard?.mode ?? "";
    line.classList.toggle("warning", guard?.mode === "none");
    const repository = $("[data-readout=repository]");
    repository.hidden = !list.repository;
    repository.firstElementChild.textContent = list.repository
      ? `The project directory is inside the Git repository ${list.repository}: agents may read its sources and take them for the project.`
      : "";
  }

  function fail(error) {
    const message = $("[data-readout=error]");
    message.textContent = error ? `${error.code ?? ""} ${error.message ?? error}`.trim() : "";
    message.hidden = !error;
  }

  function stopWatching() {
    if (watch) clearTimeout(watch.timer);
    watch = null;
    $("[data-readout=unjoined]").hidden = true;
  }

  const joined = async (id) => JSON.parse(await host.call("sf.terminal.joined"))[id] ?? 0;

  /**
   * Tells the person when the client has not sent anything to the MCP server of the window after a while (#169): its
   * agent would then not see this window. The message goes as soon as the client joins.
   */
  function watchJoining(client) {
    stopWatching();
    if (!client.reportsJoining) return;
    const current = {id: client.id, since: Date.now(), timer: 0};
    watch = current;
    const look = async () => {
      const count = await joined(client.id).catch(() => null);
      if (watch !== current || status.client !== client.id || !status.running) return;
      if (count === null) {  // The application did not answer: look again later.
        current.timer = setTimeout(look, api.joinPeriod);
        return;
      }
      if (count > 0) return stopWatching();
      if (Date.now() - current.since >= api.joinDelay) {
        const message = $("[data-readout=unjoined]");
        message.firstElementChild.textContent = `${client.title} has not connected to the tools of this window, so its agent may not see it. `
          + "It may be waiting for your answer (trust, sign-in, update); otherwise close it and open it again.";
        message.hidden = false;
      }
      current.timer = setTimeout(look, api.joinPeriod);
    };
    look();
  }

  async function refresh() {
    await host.ready;
    // A session without a terminal (sf.mode(), ADR 0012) does not register sf.terminal.*: nothing to ask.
    if (host.available && !(await host.available)) {
      list = {enabled: false, clients: []};
      render();
      return;
    }
    list = parse(await host.call("sf.terminal.clients"));
    const select = $("[data-select=client]");
    const previous = select.value;
    select.replaceChildren(...list.clients.map((client) => {
      const option = new Option(client.available ? client.title : `${client.title} (not installed)`, client.id);
      option.dataset.available = String(client.available);
      return option;
    }));
    const first = list.clients.find((client) => client.available);
    select.value = list.clients.some((client) => client.id === previous) ? previous : (first?.id ?? "");
    render();
  }

  /**
   * Takes a terminal off the screen now and disposes it a little later: xterm.js sets its renderer up asynchronously,
   * and a terminal disposed right after open() fails in a timer of its own.
   */
  function release(terminal) {
    terminal.element?.remove();
    setTimeout(() => terminal.dispose(), 250);
  }

  function detach() {
    if (!shown) return;
    shown.page?.dispose();
    release(shown.terminal);
    shown = null;
  }

  /**
   * Attaches the session of a client, started on first use. `restart` starts a new one once the old one has exited.
   * Openings run one after the other, and only the latest one counts: mount() cannot be cancelled and drives the
   * terminal and the element it was given, so an opening that a later call replaced is let finish, then discarded
   * without touching the status, the errors or the screen of the client now shown.
   */
  function open(id, restart = false) {
    const client = list.clients.find((candidate) => candidate.id === id);
    if (!client || !client.available) return Promise.reject(new Error(`No terminal client ${id}`));
    const ticket = ++latest;
    const current = () => ticket === latest;
    fail(null);
    show(true);
    status = {client: id, running: true, exitCode: null};
    render();
    const run = async () => {
      if (!current()) return null;  // Replaced before it started: nothing was created.
      detach();
      stopWatching();
      // A new session of the client has to join again: what the old one sent does not count.
      // The application keeps the count, for every page; without an answer the session still opens.
      if (restart && client.reportsJoining) await host.call("sf.terminal.restarting", id).catch(() => {});
      // xterm is loaded for the first session (ui/vendor.js). Without it there is no terminal to show.
      let library;
      try {
        library = await xterm();
      } catch (error) {
        if (!current()) return null;
        status = {client: id, running: false, exitCode: null};
        fail(error);
        render();
        throw error;
      }
      if (!current()) return null;  // Replaced while it loaded: nothing was created.
      const terminal = new library.Terminal({cursorBlink: true, fontFamily: css("--mono"), fontSize: 13, theme: theme(), scrollback: 5000});
      shown = {id, terminal, page: null};
      let page = null;
      try {
        const {mount} = await import("./vendor/webfront-pty/pty.mjs");
        page = await mount($("[data-view=screen]"), {
          terminal, fit: new library.FitAddon(), name: `sf.terminal.${id}`, restart,
          onExit: (code) => { if (!current()) return; status = {client: id, running: false, exitCode: code}; stopWatching(); render(); },
          // Most errors (a paste too long, a refused size) leave the session running: it is still looked at.
          onError: (error) => { if (current()) fail(error); },
          onTruncated: () => { if (current()) fail({message: "Only the latest output is shown."}); },
        });
      } catch (error) {
        shown = shown?.terminal === terminal ? null : shown;
        release(terminal);
        if (!current()) return null;
        status = {client: id, running: false, exitCode: null};
        fail(error);
        render();
        throw error;
      }
      if (!current()) {  // Replaced while it mounted: the session stays in the application, only the view goes.
        page.dispose();
        release(terminal);
        if (shown?.terminal === terminal) shown = null;
        return null;
      }
      shown.page = page;
      terminal.focus();
      if (status.running) watchJoining(client);
      return api;
    };
    const result = queue.then(run);
    queue = result.catch(() => {});
    return result;
  }

  async function hangUp() {
    await queue;  // An opening in progress has no session to end yet.
    if (!shown?.page) return;
    stopWatching();
    await shown.page.hangUp();
  }

  /** Shows or hides the panel itself; the window calls it when its tab is chosen or left. */
  function display(visible) {
    root.hidden = !visible;
    if (visible) shown?.terminal.focus();
  }

  /** Brings the terminal forward, or goes back to the bench: through the tabs of the window when it has them. */
  function show(visible = root.hidden) {
    if (host.select) host.select(visible);
    else display(visible);
  }

  $("[data-action=open]").addEventListener("click", () => {
    const id = $("[data-select=client]").value;
    open(id, status.client === id && !status.running).catch(() => {});
  });
  $("[data-action=hangup]").addEventListener("click", () => hangUp().catch(fail));
  $("[data-select=client]").addEventListener("change", render);
  $("[data-action=close]").addEventListener("click", () => show(false));
  new MutationObserver(() => { if (shown) shown.terminal.options.theme = theme(); })
    .observe(document.documentElement, {attributes: true, attributeFilter: ["data-theme"]});

  api.ready = refresh().catch(fail);
  render();
  return api;
};
