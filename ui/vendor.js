// The libraries the page embeds (ui/vendor) and loads when a panel first needs them (#310): xterm for a session of the
// Terminal, Prism for a file of the Sources. Neither tab is shown when the window opens, and the two are a quarter of
// the scripts of the page (docs/benchmarks/ui-startup.json). They are classic scripts, as their authors ship them:
// each is loaded once, and they run in the order given, whatever the order they arrive in.

const loading = new Map();  // A script by its path: the promise of its load

/** Loads classic scripts, in order; resolves once the last has run. A script that fails is asked again the next time. */
function scripts(sources) {
  return Promise.all(sources.map(([source, attributes = {}]) => {
    if (!loading.has(source))
      loading.set(source, new Promise((resolve, reject) => {
        const element = document.createElement("script");
        for (const [name, value] of Object.entries(attributes)) element.setAttribute(name, value);
        element.async = false;  // Run in the order they are put in the page
        element.src = source;
        element.addEventListener("load", () => resolve());
        element.addEventListener("error", () => { loading.delete(source); element.remove(); reject(new Error(`Cannot load ${source}`)); });
        document.head.append(element);
      }));
    return loading.get(source);
  }));
}

/** xterm and its addon that fits a terminal to its place: {Terminal, FitAddon}. */
export const xterm = () => scripts([["vendor/xterm/xterm.js"], ["vendor/xterm/addon-fit.js"]])
  .then(() => ({Terminal: window.Terminal, FitAddon: window.FitAddon.FitAddon}));

// The grammars of the Sources, after those they extend: C after clike, C++ after C, Markdown after markup.
const grammars = ["clike", "c", "cpp", "python", "json", "bash", "cmake", "javascript", "css", "markup", "markdown", "yaml", "makefile", "toml", "ini",
                  "rust", "verilog", "vhdl"];

/** Prism with the grammars of the Sources. It colours nothing by itself (data-manual): the editor asks it to. */
export const prism = () => scripts([["vendor/prism/prism.min.js", {"data-manual": ""}], ...grammars.map((name) => [`vendor/prism/prism-${name}.min.js`])])
  .then(() => window.Prism);
