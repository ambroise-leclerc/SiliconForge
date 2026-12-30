// The sections of the Bench tab (Agent, Bench, Build, Serial monitor, CPU): each folds to its header. What the person
// chose is kept; until then a section that has nothing to show folds by itself, and its header says why. Taken out of
// the root of the page (#310).
import {Prefs} from "./prefs.js";

/**
 * Gives every panel of the side column that folds (`[data-fold]`) its button and its summary, and fills `sections`
 * with them by name: `collapsed`, `toggle` (its button), `summarize(text)` and `suggest(collapsed)`. `key()` is the
 * preference the choices are kept under, for the environment shown. Returns what gives the sections back as they were
 * kept, for the page to call when that preference comes back or when the environment changes.
 */
export const bindSections = (sections, {key}) => {
  let chosen = {};
  const readChosen = () => { try { chosen = JSON.parse(Prefs.get(key()) ?? "{}") ?? {}; } catch { chosen = {}; } };
  readChosen();
  const appliers = new Map();
  // A section the kept choices do not name is as at the start: folded by itself when it has nothing to show, the CPU folded.
  const unchosen = (name) => {
    const hint = document.querySelector(`.side-pane [data-fold=${name}] > [data-readout=empty]`);
    return hint ? !hint.hidden : name === "cpu";
  };
  const restore = () => { readChosen(); for (const [name, apply] of appliers) apply(name in chosen ? chosen[name] : unchosen(name)); };
  for (const panel of document.querySelectorAll(".side-pane [data-fold]")) {
    const name = panel.dataset.fold, header = panel.querySelector(".panel-header");
    const toggle = document.createElement("button");
    toggle.type = "button";
    toggle.className = "ce-icon section-toggle";
    toggle.innerHTML = '<svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><path d="M4 6l4 4 4-4"/></svg>';
    toggle.setAttribute("aria-label", `${panel.getAttribute("aria-label")}: show or fold`);
    const summary = document.createElement("span");
    summary.className = "section-summary muted";
    header.prepend(toggle);
    const subtitle = header.querySelector(":scope > .muted");
    if (subtitle) subtitle.after(summary); else header.append(summary);
    const apply = (collapsed) => {
      panel.classList.toggle("collapsed", collapsed);
      toggle.setAttribute("aria-expanded", String(!collapsed));
    };
    toggle.addEventListener("click", () => {
      chosen[name] = !panel.classList.contains("collapsed");
      Prefs.set(key(), JSON.stringify(chosen));
      apply(chosen[name]);
    });
    sections.set(name, {
      get collapsed() { return panel.classList.contains("collapsed"); },
      toggle,
      /** What the header says while the section is folded. */
      summarize(text) { if (summary.textContent !== text) summary.textContent = text; },
      /** Folds or shows the section, unless the person chose. */
      suggest(collapsed) { if (!(name in chosen)) apply(collapsed); },
    });
    appliers.set(name, apply);
    apply(chosen[name] ?? name === "cpu");
  }
  // Nothing to show yet: the hint of an empty journal or of an empty bench is what tells it.
  const follow = (name, text) => {
    const hint = document.querySelector(`.side-pane [data-fold=${name}] > [data-readout=empty]`);
    const sync = () => { sections.get(name).summarize(hint.hidden ? "" : text); sections.get(name).suggest(!hint.hidden); };
    new MutationObserver(sync).observe(hint, {attributes: true, attributeFilter: ["hidden"]});
    sync();
  };
  follow("agent", "no call yet");
  follow("bench", "no scenario, no run");
  return restore;
};
