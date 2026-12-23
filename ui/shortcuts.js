// The help of the shortcuts (#135): `?` opens a panel that lists the shortcuts of the charter of the editor, by use, with a
// search. `?` is read as `event.key === "?"`, so that it is Shift+, on an AZERTY keyboard as it is Shift+/ on a QWERTY one.
"use strict";

window.SiliconForgeShortcuts = ({typing, board}) => {
  const groups = [
    ["Parts", [["A", "Open the catalog (also Ctrl+K)"], ["1–9", "Arm one of the common parts of the dock"], ["Enter", "Place the armed part, with the keyboard"],
               ["Esc", "Disarm, deselect, leave a tool"], ["Del Backspace", "Delete the selection"], ["Tab Shift+Tab", "Go to the next or the previous part, in reading order"], ["Ctrl+D", "Duplicate the selection"], ["Shift+R", "Turn the selection a quarter turn"],
               ["Arrows", "Move the selection by one hole (Shift: five)"], ["Ctrl+A", "Select every part"]]],
    ["Wires", [["W", "Wire tool"], ["V", "Select tool"], ["Enter", "Start, then end, a wire at the keyboard cursor"]]],
    ["History", [["Ctrl+Z", "Undo"], ["Ctrl+Shift+Z", "Redo (also Ctrl+Y)"]]],
    ["Clipboard", [["Ctrl+C", "Copy the selection"], ["Ctrl+X", "Cut the selection"], ["Ctrl+V", "Paste, as a ghost under the pointer"]]],
    ["View", [["H", "Hand tool: drag the view"], ["+", "Zoom in by 25 points"], ["−", "Zoom out by 25 points"], ["F", "Fit the whole circuit"], ["Shift+F", "Fit the selection"], ["M", "Focus on the board: hide or show the instruments and the side column"],
              ["Ctrl+wheel", "Zoom around the pointer"], ["Wheel", "Move the view (Shift: sideways)"]]],
    ["Issues", [["F8", "Next issue of the circuit"], ["Shift+F8", "Previous issue"]]],
    ["Simulation", [["Space", "Run or pause"], ["S", "Step one instruction"], ["R", "Reset the microcontroller"]]],
    ["File", [["Ctrl+S", "Save the circuit"], ["Ctrl+Shift+S", "Save the circuit under another name"]]],
    ["Help", [["?", "This list"], ["Ctrl+Shift+P", "The commands of the menus, in the catalog (or > in its search)"]]],
  ];
  const $make = (tag, className, text) => {
    const element = document.createElement(tag);
    if (className) element.className = className;
    if (text !== undefined) element.textContent = text;
    return element;
  };
  // Cmd stands for Ctrl on macOS (the charter).
  const platform = (keys) => (document.documentElement.dataset.platform === "macos" ? keys.replace("Ctrl", "Cmd") : keys);
  const veil = $make("div", "pal-veil sc-veil");
  veil.hidden = true;
  const panel = $make("div", "pal-panel sc-panel");
  panel.setAttribute("role", "dialog");
  panel.setAttribute("aria-modal", "true");
  panel.setAttribute("aria-label", "Keyboard shortcuts");
  const head = $make("div", "pal-head");
  const field = $make("input", "pal-search");
  field.type = "text";
  field.placeholder = "Search the shortcuts…";
  field.setAttribute("aria-label", "Search the shortcuts");
  head.append($make("span", "pal-glass", "⌨"), field, $make("kbd", "pal-esc", "Esc"));
  const body = $make("div", "sc-body");
  panel.append(head, body);
  veil.append(panel);
  let opened = false, opener = null;

  const render = () => {
    const words = field.value.toLowerCase().split(/\s+/).filter(Boolean);
    body.replaceChildren();
    let shown = 0;
    for (const [title, rows] of groups) {
      const kept = rows.filter(([keys, what]) => words.every((word) => `${title} ${keys} ${what}`.toLowerCase().includes(word)));
      if (!kept.length) continue;
      const section = $make("section", "sc-group");
      section.append($make("h3", "", title));
      const list = $make("dl", "sc-list");
      for (const [keys, what] of kept) {
        list.append($make("dt", "", ""), $make("dd", "", what));
        list.lastElementChild.previousElementSibling.append(...keys.split(" ").map((key) => $make("kbd", "", platform(key))));
        ++shown;
      }
      section.append(list);
      body.append(section);
    }
    if (!shown) body.append($make("p", "sc-none", `No shortcut matches “${field.value}”.`));
  };
  const open = () => {
    if (opened) return;
    opener = document.activeElement;
    opened = true;
    (board()?.container ?? document.body).append(veil);
    veil.hidden = false;
    field.value = "";
    render();
    field.focus();
  };
  const close = () => {
    if (!opened) return;
    opened = false;
    veil.hidden = true;
    veil.remove();
    if (opener?.isConnected) opener.focus({preventScroll: true});
  };
  field.addEventListener("input", render);
  panel.addEventListener("keydown", (event) => {
    if (event.key === "Escape") { event.preventDefault(); event.stopPropagation(); if (field.value) { field.value = ""; render(); } else close(); }
    else if (event.key === "Tab") { event.preventDefault(); field.focus(); }
    // The list is read from the field: the arrows scroll it.
    else if (event.key === "ArrowDown" || event.key === "ArrowUp") { event.preventDefault(); body.scrollBy(0, event.key === "ArrowDown" ? 40 : -40); }
  });
  veil.addEventListener("pointerdown", (event) => { if (event.target === veil) close(); });
  document.addEventListener("keydown", (event) => {
    if (event.key !== "?" || opened || typing(event) || event.ctrlKey || event.metaKey || event.altKey) return;
    event.preventDefault();
    open();
  });
  return {open, close, get isOpen() { return opened; }, get groups() { return groups.map(([title, rows]) => ({title, rows: rows.map(([keys, what]) => ({keys, what}))})); }, get element() { return panel; }};
};
