// The tabs of the side column: the bench (bench, serial monitor and CPU), the agent terminal and the sources. The
// terminal and the sources widen the column, and the board and the instruments narrow. The tab chosen last is
// remembered. Taken out of the root of the page (#310).
import {Prefs} from "./prefs.js";

/**
 * The controller of the side tabs: `selected`, `select(name)` and `restore()`. `key()` is the preference the tab is
 * kept under, for the environment shown. `shown(name)` is called with the tab that is shown now, for its panel to do
 * its own work; `chosen(name)` with the tab the person chose, once it is kept.
 */
export const createSideTabs = ({key, shown, chosen}) => {
  const $ = (id) => document.getElementById(id);
  const tabs = [...document.querySelectorAll("#side [role=tab]")];
  const panes = {bench: $("side-bench"), terminal: $("terminal"), editor: $("editor")};
  let selected = "bench";
  const controller = {
    get selected() { return selected; },
    select(name) {
      if (!(name in panes)) throw new Error(`No side tab ${name}`);
      // The window of one tab shows that tab.
      const alone = document.documentElement.dataset.tab;  // Said before the first layout (ui/platform.js)
      if (alone && alone in panes) name = alone;
      // Not in this session (sf.mode()), or in a window of its own: the first tab this window has.
      const here = (tab) => !tab.hidden && !tab.hasAttribute("data-away");
      const asked = name;
      if (!here(tabs.find((tab) => tab.dataset.side === name))) {
        const first = tabs.find(here);
        if (!first) return;  // Every tab is away: the column is not shown
        name = first.dataset.side;
      }
      selected = name;
      for (const tab of tabs) {
        const on = tab.dataset.side === name;
        tab.setAttribute("aria-selected", String(on));
        tab.tabIndex = on ? 0 : -1;
      }
      panes.bench.hidden = name !== "bench";
      shown(name);
      document.querySelector(".workspace").classList.toggle("wide", name !== "bench");
      if (alone) return;  // The window of one tab chooses nothing
      // The tab shown for want of the one asked is not the choice of the person: the tab kept stays.
      if (name === asked && Prefs.get(key()) !== name) Prefs.set(key(), name);
      chosen(name);
    },
    restore() {
      const name = Prefs.get(key()) || "bench";
      controller.select(name in panes ? name : "bench");
    },
  };
  for (const tab of tabs) {
    tab.addEventListener("click", () => controller.select(tab.dataset.side));
    // The arrows, Home and End move between the tabs (ARIA tabs pattern, automatic activation); a hidden tab (the
    // terminal of a session without one) is skipped.
    tab.addEventListener("keydown", (event) => {
      const shownTabs = tabs.filter((candidate) => !candidate.hidden && !candidate.hasAttribute("data-away"));
      const index = shownTabs.indexOf(tab);
      const next = {ArrowRight: index + 1, ArrowLeft: index - 1, Home: 0, End: shownTabs.length - 1}[event.key];
      if (next === undefined) return;
      event.preventDefault();
      const target = shownTabs[(next + shownTabs.length) % shownTabs.length];
      controller.select(target.dataset.side);
      target.focus();
    });
  }
  return controller;
};
