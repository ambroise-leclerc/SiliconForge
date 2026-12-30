// The libraries the page embeds (ui/vendor) and loads when a panel first needs them (#310): xterm for a session of the
// Terminal, Prism for a file of the Sources. Neither tab is shown when the window opens, and the two are a quarter of
// the scripts of the page (docs/benchmarks/ui-startup.json). They are classic scripts, as their authors ship them.
//
// The scripts of a library are loaded one after the other, each once: one that extends another (a grammar of Prism,
// the addon of xterm) never runs without it. A library is there once its last script has run. When a script fails, the
// library is asked for again the next time, from that script on.

const ran = new Set();        // The scripts that ran, by their path
const libraries = new Map();  // A library by its name: the promise of what it gives

/** Loads one classic script; resolves once it has run. */
const script = (source, attributes = {}) => new Promise((resolve, reject) => {
  const element = document.createElement("script");
  for (const [name, value] of Object.entries(attributes)) element.setAttribute(name, value);
  element.src = source;
  element.addEventListener("load", () => resolve());
  element.addEventListener("error", () => { element.remove(); reject(new Error(`Cannot load ${source}`)); });
  document.head.append(element);
});

/** The library `name`, made of `sources` ([path, attributes]) in that order; resolves to what `given()` returns. */
function library(name, sources, given) {
  if (!libraries.has(name)) {
    const loading = (async () => {
      for (const [source, attributes] of sources) {
        if (ran.has(source)) continue;
        await script(source, attributes);
        ran.add(source);
      }
      return given();
    })();
    libraries.set(name, loading);
    loading.catch(() => { if (libraries.get(name) === loading) libraries.delete(name); });
  }
  return libraries.get(name);
}

/** xterm and its addon that fits a terminal to its place: {Terminal, FitAddon}. */
export const xterm = () => library("xterm", [["vendor/xterm/xterm.js"], ["vendor/xterm/addon-fit.js"]],
  () => ({Terminal: window.Terminal, FitAddon: window.FitAddon.FitAddon}));

// The grammars of the Sources, after those they extend: C after clike, C++ after C, Markdown after markup.
const grammars = ["clike", "c", "cpp", "python", "json", "bash", "cmake", "javascript", "css", "markup", "markdown", "yaml", "makefile", "toml", "ini",
                  "rust", "verilog", "vhdl"];

/** Prism with the grammars of the Sources. It colours nothing by itself (data-manual): the editor asks it to. */
export const prism = () => library("prism", [["vendor/prism/prism.min.js", {"data-manual": ""}], ...grammars.map((name) => [`vendor/prism/prism-${name}.min.js`])],
  () => window.Prism);
