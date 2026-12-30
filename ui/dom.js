// What the files of the page share to make elements, to speak to screen readers and to ask in a dialog (#310): each
// was written again where it was needed.

/**
 * Makes an element with its attributes and its children. `class` is its class; an attribute that is true is there
 * without a value, and one that is false, null or undefined is not there. A child is a node or a text.
 */
export const h = (tag, attributes = {}, ...children) => {
  const element = document.createElement(tag);
  for (const [key, value] of Object.entries(attributes)) {
    if (key === "class") element.className = value;
    else if (value !== false && value !== null && value !== undefined) element.setAttribute(key, value === true ? "" : value);
  }
  element.append(...children);
  return element;
};

/** Makes an element with a class and a text: h() for the most common case. */
export const make = (tag, className, text) => {
  const element = document.createElement(tag);
  if (className) element.className = className;
  if (text !== undefined) element.textContent = text;
  return element;
};

/**
 * What a screen reader is told without the focus moving: `element` is a region that is not seen, to put in the page,
 * and `say(text)` has it read, politely. A text said twice is read twice: the region is emptied first. `named` false
 * leaves aria-live out: the status role is polite by itself, and the region is then not one a selector on aria-live
 * finds.
 */
export const liveRegion = ({named = true} = {}) => {
  const element = h("div", {class: "visually-hidden", "aria-live": named && "polite", role: "status"});
  const say = (text) => { element.textContent = ""; requestAnimationFrame(() => { element.textContent = text; }); };
  return {element, say};
};

/**
 * Shows a dialog over the page and resolves, once it is closed, to the value of the button that closed it; "" when it
 * was dismissed (Escape).
 */
export const answerOf = (dialog) => new Promise((resolve) => {
  dialog.addEventListener("close", () => resolve(dialog.returnValue), {once: true});
  dialog.returnValue = "";
  dialog.showModal();
});
