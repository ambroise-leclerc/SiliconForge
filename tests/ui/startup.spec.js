// The start of the page (#310): how long the window takes to be drivable and to show its first frame, and what it
// loads to get there. The modules of a panel that is not shown at the start are loaded when it is first shown; this
// spec says which files the start loads, and docs/benchmarks/ui-startup.json keeps the figures. No limit in time is
// required here: the figures depend on the machine that runs the spec.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 30000;

describe("Start of the page", () => {
  const sf = () => window.siliconForge;
  const mark = (name) => performance.getEntriesByName(name, "mark")[0]?.startTime ?? null;
  /** The scripts the page loaded, by their name from the root of ui/. */
  const loaded = () => performance.getEntriesByType("resource").map((entry) => new URL(entry.name).pathname.replace(/^\//, ""))
    .filter((name) => /\.m?js$/.test(name));

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
  }, 40000);

  it("is measured: drivable, then its first frame", () => {
    const ready = mark("siliconforge:ready"), frame = mark("siliconforge:first-frame");
    expect(ready).toBeGreaterThan(0);
    expect(frame).toBeGreaterThan(ready);
    const navigation = performance.getEntriesByType("navigation")[0];
    const scripts = performance.getEntriesByType("resource").filter((entry) => /\.m?js$/.test(new URL(entry.name).pathname));
    const figures = {
      ready_ms: Math.round(ready), first_frame_ms: Math.round(frame), dom_content_loaded_ms: Math.round(navigation.domContentLoadedEventEnd),
      scripts: scripts.length, script_bytes: scripts.reduce((sum, entry) => sum + (entry.decodedBodySize || 0), 0),
    };
    // To measure, add fail(JSON.stringify(figures)) here and run UI-Startup several times: the report of a spec only
    // says what fails.
    expect(figures.scripts).toBeGreaterThan(0);
    expect(figures.script_bytes).toBeGreaterThan(0);
  });

  it("loads the modules of the page, each once, and no library of a tab that is not shown", () => {
    const files = loaded();
    expect(files).toContain("siliconforge.js");
    expect(files).toContain("dom.js");
    expect(new Set(files).size).toBe(files.length);
    // xterm is for a session of the Terminal, Prism for a file of the Sources: neither is there yet.
    expect(files.filter((name) => /^vendor\/(xterm|prism)\/.*\.js$/.test(name))).toEqual([]);
    expect(window.Terminal).toBeUndefined();
    expect(window.Prism).toBeUndefined();
  });

  it("loads Prism for the first file of the Sources that has a grammar, and colours it at once", async () => {
    await sf().editor.open("notes.json");
    expect(window.Prism.languages.json).toBeDefined();
    expect(document.querySelector("#editor [data-view=highlight]").dataset.language).toBe("json");
    const files = loaded();
    expect(files).toContain("vendor/prism/prism.min.js");
    expect(files).toContain("vendor/prism/prism-vhdl.min.js");
    expect(new Set(files).size).toBe(files.length);  // Each once
    expect(files.some((name) => name.startsWith("vendor/xterm/") && name.endsWith(".js"))).toBe(false);
    // A grammar that extends another found it: C++ after C, Markdown after markup.
    expect(window.Prism.languages.cpp).toBeDefined();
    expect(window.Prism.languages.markdown).toBeDefined();
    document.getElementById("bench-tab").click();
  });
});
