// Names the platform on <html> before the first style is computed, so that style.css picks its font stacks for it.
// On Linux, each family absent from a stack, or each CSS keyword such as system-ui, makes fontconfig walk every
// installed font: the interface keeps to the generic families there, and names its native fonts only on Windows and macOS.
(() => {
  const name = (navigator.userAgentData?.platform || navigator.platform || "").toLowerCase();
  const platform = name.startsWith("win") ? "windows" : name.startsWith("mac") ? "macos" : "other";
  document.documentElement.dataset.platform = platform;
  // A view detached in a window of its own (ui/views.js) is this page asked for that view only: said before the first
  // layout, so that the rest of the window is never drawn.
  const view = new URLSearchParams(location.search).get("view");
  if (view === "instruments" || view === "side") document.documentElement.dataset.only = view;
  // One tab of the side column in a window of its own: the column, with that tab and no other.
  if (view === "bench" || view === "terminal" || view === "editor") {
    document.documentElement.dataset.only = "side";
    document.documentElement.dataset.tab = view;
  }
  // The serial monitor alone: the Bench tab, with that section and no other.
  if (view === "serial") {
    document.documentElement.dataset.only = "side";
    document.documentElement.dataset.tab = "bench";
    document.documentElement.dataset.part = "serial";
  }
})();
