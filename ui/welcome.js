// The welcome screen (#312, ADR 0015): what the window opens on when it was started with nothing named. A dialog over the
// demonstration circuit, which is already there: the environments, some examples drawn on their boards, what was opened
// lately, and a way on. Everything in it is also in the Project menu, which opens it again.
import {make} from "./dom.js";
import {Environments} from "./environments.js";
import {Prefs} from "./prefs.js";

const shownKey = "siliconforge.welcome";  // "off" once the person asked not to see it at startup

/**
 * `gallery()` and `files()` give the gallery of the examples and the files of the circuits; `openCircuit()` opens the
 * chooser of a circuit file, and `showError(error)` says what failed.
 */
export const createWelcome = ({api, gallery, files, openCircuit, showError}) => {
  const veil = make("div", "pal-veil ex-veil");
  const panel = make("div", "pal-panel wl-panel");
  panel.setAttribute("role", "dialog");
  panel.setAttribute("aria-modal", "true");
  panel.setAttribute("aria-labelledby", "welcome-title");
  panel.setAttribute("aria-describedby", "welcome-about");
  veil.append(panel);
  let opened = false, opener = null, under = null, openings = 0;

  /** What is loaded, in a frame; the serial output starts again with each program, one of the same name included. */
  const stamp = (frame) => (frame ? `${frame.chipRevision}:${frame.circuitRevision}:${frame.serialRevision}:${frame.firmware ?? ""}` : null);

  const button = (className, text, action) => {
    const element = make("button", className, text);
    element.type = "button";
    element.addEventListener("click", action);
    return element;
  };
  const section = (title, className, ...children) => {
    const element = make("section", `wl-section ${className}`);
    const heading = make("h3", "ex-kind", title);
    element.append(heading, ...children);
    element.setAttribute("aria-label", title);
    return element;
  };
  /** Leaves the welcome screen for what the person chose: what fails is said by the window. */
  const go = async (action) => {
    close();
    try { await action(); showError?.(null); } catch (error) { showError?.(error); }
  };

  const environmentTile = (environment) => {
    const tile = button("wl-environment", undefined, () => go(() => files().openNew({environment: environment.id})));
    tile.dataset.environment = environment.id;
    tile.disabled = Boolean(environment.soon);
    const drawing = document.createElementNS("http://www.w3.org/2000/svg", "svg");
    drawing.setAttribute("viewBox", "0 0 32 32");
    drawing.setAttribute("aria-hidden", "true");
    drawing.classList.add("sf-choice-glyph");
    drawing.innerHTML = environment.glyph;  // Of the page (ui/environments.js), not of a file
    const text = make("span", "sf-choice-text");
    text.append(make("span", "sf-choice-title", environment.title), make("span", "sf-choice-detail", environment.soon ? `${environment.soon}. ${environment.detail}` : environment.detail));
    tile.append(drawing, text);
    return tile;
  };
  /** Some examples to begin with: two of each environment, each with a circuit of its own. */
  const chosen = (examples) => Environments.all.flatMap((environment) => {
    const circuits = new Set();
    return examples.filter((example) => environment.examples(example) && !circuits.has(example.circuit) && circuits.add(example.circuit)).slice(0, 2);
  });
  const exampleCard = (example, starts) => {
    const card = button("ex-card", undefined, () => go(() => api.loadExample(example.id)));
    card.dataset.example = example.id;
    card.setAttribute("aria-label", `${example.title}: ${example.description}`);
    const {host, start} = gallery().picture(example);
    starts.push(start);
    card.append(host, make("span", "ex-title", example.title), make("span", "ex-text", example.description));
    return card;
  };

  const stops = () => [...panel.querySelectorAll("button, input")].filter((element) => !element.disabled);
  function close() {
    if (!opened) return;
    opened = false;
    veil.remove();
    panel.replaceChildren();
    if (opener?.isConnected) opener.focus({preventScroll: true}); else document.activeElement?.blur();
  }
  /** Shows the screen; resolved once all of it is there. `from` is what the focus goes back to when it closes. */
  const open = async (from = null) => {
    if (opened) return;
    opened = true;
    opener = from;
    under = stamp(api.state);
    const opening = ++openings;
    const title = make("h2", "wl-title", "Welcome to SiliconForge");
    title.id = "welcome-title";
    const about = make("p", "wl-about", "Start a project, or open something that already runs. All of this is in the Project menu too.");
    about.id = "welcome-about";
    const environments = make("div", "wl-environments");
    environments.append(...Environments.all.map(environmentTile));
    const cards = make("div", "wl-cards");
    const examples = section("Examples", "wl-examples", cards);
    const recent = section("Recent", "wl-recent");
    recent.hidden = true;
    const body = make("div", "wl-body");
    body.append(section("New project", "wl-new", environments), recent, examples);
    const again = make("label", "wl-again");
    const box = make("input");
    box.type = "checkbox";
    box.name = "welcome";
    box.checked = Prefs.get(shownKey) !== "off";
    box.addEventListener("change", () => Prefs.set(shownKey, box.checked ? "on" : "off"));
    again.append(box, "Show at startup");
    const foot = make("div", "wl-foot");
    foot.append(again, button("small", "Open a circuit…", () => go(openCircuit)), button("primary wl-continue", "Continue to the board", close));
    const head = make("header", "wl-head");
    head.append(title, about);
    panel.append(head, body, foot);
    document.body.append(veil);
    environments.querySelector("button:not(:disabled)")?.focus();
    // The screen is there at once; what is asked to the application joins it.
    const [list, recents] = await Promise.all([api.examples().catch(() => []), files().recentChoices().catch(() => []), gallery().ready()]);
    if (!opened || opening !== openings) return;
    const starts = [];
    cards.append(...chosen(list).map((example) => exampleCard(example, starts)));
    const every = button("small wl-every", `All ${list.length} examples…`, () => go(() => gallery().open(null)));
    examples.append(every);
    examples.hidden = !list.length;
    recent.append(...recents.map(({entry, title: name, hint}) => {
      const element = button("small sf-recent-entry", name, () => go(() => files().openRecent(entry)));
      element.dataset.recent = `${entry.kind}:${entry.id}`;
      element.title = hint;
      return element;
    }));
    recent.hidden = !recents.length;
    await Promise.all(starts.map((start) => start()));
  };
  panel.addEventListener("keydown", (event) => {
    // The keys of the dialog are its own: none of them reaches the shortcuts of the application (R resets, S steps...).
    event.stopPropagation();
    if (event.key === "Escape") { event.preventDefault(); close(); return; }
    if (event.key !== "Tab") return;
    const list = stops(), at = list.indexOf(document.activeElement);
    if (at < 0 || at === (event.shiftKey ? 0 : list.length - 1)) { event.preventDefault(); list.at(event.shiftKey ? -1 : 0)?.focus(); }
  });
  // A press on the text of the dialog must not take the focus out of it, to where the keys act on the board.
  panel.tabIndex = -1;
  veil.addEventListener("pointerdown", (event) => { if (event.target === veil) { event.preventDefault(); close(); } });
  return {
    open, close,
    /** Shows it at startup, unless the person asked not to. */
    greet: async () => {
      await Prefs.ready;
      if (Prefs.get(shownKey) !== "off") await open();
    },
    /** A frame of the emulation: once something else than what was under it is loaded (by the agent, say), it leaves. */
    update: (frame) => {
      if (!opened) return;
      const now = stamp(frame);
      under ??= now;
      if (now !== under) close();
    },
    get isOpen() { return opened; },
    get element() { return panel; },
  };
};
