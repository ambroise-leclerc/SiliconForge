// The editor for a design (#380): Verilog and VHDL are colored, the gutter numbers the lines, and the lines the tools
// of the last build named are marked there, follow the text as it is edited and go with the next build. The test runs
// in a project directory made by tests/BuildProject.cmake, whose build prints a warning about rtl/top.v.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 60000;

describe("The editor for a design", () => {
  const sf = () => window.siliconForge;
  const editor = () => sf().editor;
  const root = () => document.getElementById("editor");
  const $ = (selector) => root().querySelector(selector);
  const area = () => $("[data-view=text]");
  const tokens = (kind) => [...$("[data-view=highlight]").querySelectorAll(`.token.${kind}`)].map((token) => token.textContent);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const frame = () => new Promise((resolve) => requestAnimationFrame(() => resolve()));
  /** Builds the project, agreeing to its commands when they are shown. */
  const build = async () => {
    const built = sf().build.build();
    await until(() => sf().build.approval.open || !sf().build.building, "the build asked or done");
    if (sf().build.approval.open) sf().build.approval.querySelector("button[value=run]").click();
    return built;
  };
  /** Rewrites the commands of the manifest as a tool would. */
  const commands = async (list) => {
    const call = (name, ...args) => webFront.cppFunction(name)(...args);
    const file = JSON.parse(await call("sf.files.read", "siliconforge.json"));
    await call("sf.files.write", "siliconforge.json", JSON.stringify({...JSON.parse(file.content), build: list}), file.version);
  };
  const lineTop = (line) => $("[data-view=lines]").getBoundingClientRect().top + (line - 1) * parseFloat(getComputedStyle(area()).lineHeight);

  beforeAll(async () => {
    await until(() => sf().mode !== null && sf().build !== null, "the session");
    sf().build.forget();
  });

  it("colors Verilog", async () => {
    await editor().open("rtl/top.v");
    document.getElementById("editor-toggle").click();
    await until(() => editor().language === "verilog", "the Verilog grammar");
    expect(tokens("keyword")).toContain("module");
    expect(tokens("keyword")).toContain("posedge");
    expect(tokens("important")).toEqual(["always @"]);
    expect(tokens("number")).toContain("24'd0");
    expect(tokens("comment")[0]).toContain("// A LED that blinks");
  });

  it("colors VHDL", async () => {
    await editor().open("rtl/blink.vhd");
    await until(() => editor().language === "vhdl", "the VHDL grammar");
    expect(tokens("keyword")).toContain("entity");
    expect(tokens("keyword")).toContain("architecture");
    expect(tokens("comment")).toEqual(["-- A LED that blinks: the top bit of a counter of the clock."]);
    expect(tokens("number")).toContain('x"000000"');
    await editor().open("rtl/top.v");
  });

  it("numbers the lines in a gutter that scrolls with the text", async () => {
    const lines = () => $("[data-view=lines]").textContent.split("\n");
    const count = area().value.split("\n").length;
    expect(lines()).toEqual(Array.from({length: count}, (_, index) => String(index + 1)));
    // The first number is on the first line of the text, and the gutter stops where the text starts.
    const gutter = $("[data-view=gutter]").getBoundingClientRect(), text = area().getBoundingClientRect();
    expect(Math.abs($("[data-view=lines]").getBoundingClientRect().top - $("[data-view=highlight]").getBoundingClientRect().top)).toBeLessThan(1.5);
    expect(Math.abs(gutter.right - text.left)).toBeLessThan(1.5);
    expect(gutter.width).toBeGreaterThan(20);
    // A line more is a number more; a text of a hundred lines has a wider gutter, and it follows the scroll.
    const before = editor().text;
    editor().text = before + "// one more\n";
    await frame();
    expect(lines().length).toBe(count + 1);
    editor().text = Array.from({length: 120}, (_, index) => `// line ${index + 1}`).join("\n");
    await frame();
    expect(lines().length).toBe(120);
    expect($("[data-view=gutter]").getBoundingClientRect().width).toBeGreaterThan(gutter.width);
    area().scrollTop = 400;
    area().dispatchEvent(new Event("scroll"));
    expect($("[data-view=gutter]").scrollTop).toBe(area().scrollTop);
    expect(area().scrollTop).toBeGreaterThan(0);
    editor().text = before;
    await frame();
    expect(lines().length).toBe(count);
    expect(editor().state.dirty).toBe(false);
  });

  it("marks the lines the tools of a build named, and says them in the bar", async () => {
    expect(editor().marks).toEqual([]);
    expect($("[data-view=problems]").hidden).toBe(true);
    const result = await build();
    expect(result.diagnostics.map((entry) => [entry.path, entry.line])).toEqual([["rtl/top.v", 9]]);
    expect(editor().marks).toEqual([{line: 9, severity: "warning", messages: ["warning: the counter is wider than it needs"]}]);
    const mark = $("[data-view=marks] .editor-mark");
    expect(mark.classList.contains("warning")).toBe(true);
    expect(mark.title).toBe("warning: the counter is wider than it needs");
    expect(Math.abs(mark.getBoundingClientRect().top - lineTop(9))).toBeLessThan(1.5);
    // The band behind the text is on the same line as the mark of the gutter.
    const band = $("[data-view=bands] .editor-band");
    expect(band.classList.contains("warning")).toBe(true);
    expect(Math.abs(band.getBoundingClientRect().top - mark.getBoundingClientRect().top)).toBeLessThan(1.5);
    expect(Math.abs(band.getBoundingClientRect().top - ($("[data-view=highlight]").getBoundingClientRect().top + 8 * parseFloat(getComputedStyle(area()).lineHeight)))).toBeLessThan(1.5);
    expect($("[data-view=problems]").hidden).toBe(false);
    expect($("[data-readout=problems]").textContent).toBe("1 warning");
    // Another file has none.
    await editor().open("rtl/blink.vhd");
    expect(editor().marks).toEqual([]);
    expect($("[data-view=marks]").children.length).toBe(0);
    expect($("[data-view=problems]").hidden).toBe(true);
    await editor().open("rtl/top.v");
    expect(editor().marks.length).toBe(1);
    if (window.webFrontCapture) await webFrontCapture.screenshot("hdl-editor");
  });

  it("goes to the next marked line, and says its message", async () => {
    area().setSelectionRange(0, 0);
    $("[data-action=next-problem]").click();
    expect(area().value.slice(area().selectionStart, area().selectionEnd)).toBe("    always @(posedge clk)");
    expect(editor().state.notice).toBe("Line 9: warning: the counter is wider than it needs");
    // From the last one, the next is the first.
    expect(editor().nextProblem().line).toBe(9);
    // The changes of the file were shown: Next shows its text, where the line is.
    area().setSelectionRange(0, 0);
    await editor().view("diff");
    expect($("[data-view=problems]").hidden).toBe(false);
    $("[data-action=next-problem]").click();
    expect(editor().state.view).toBe("edit");
    expect(area().value.slice(area().selectionStart, area().selectionEnd)).toBe("    always @(posedge clk)");
    expect($("[data-view=code]").hidden).toBe(false);
  });

  it("keeps a mark on its line as the text is edited above, below and on it", async () => {
    const before = editor().text;
    const marked = () => editor().marks.map((mark) => mark.line);
    // Two lines added above move it down, and removed move it back.
    editor().text = "// one\n// two\n" + before;
    expect(marked()).toEqual([11]);
    expect($("[data-view=marks] .editor-mark").style.getPropertyValue("--line")).toBe("11");
    editor().text = before;
    expect(marked()).toEqual([9]);
    // A line added below, an edit on the line itself: it stays.
    editor().text = before + "// below\n";
    expect(marked()).toEqual([9]);
    editor().text = before.replace("always @(posedge clk)", "always @(posedge clk) // edited") + "// below\n";
    expect(marked()).toEqual([9]);
    editor().text = before;
    expect(marked()).toEqual([9]);
    // The lines 5 to 12 replaced by one: the mark stays in what replaced them.
    const lines = before.split("\n");
    editor().text = [...lines.slice(0, 4), "// replaced", ...lines.slice(12)].join("\n");
    expect(marked()).toEqual([5]);
    editor().text = before;
    await frame();
    expect(editor().state.dirty).toBe(false);
  });

  it("finds the lines of a text in another that was edited in several places", () => {
    const before = ["a", "b", "", "c", "d", "", "e", "f", "g"].join("\n");
    // A line added above c, d edited, a line removed below (f), a line added at the end.
    const after = ["a", "b", "", "new", "c", "D", "", "e", "g", "h"].join("\n");
    const moved = editor().lineMap(before, after);
    expect([1, 2, 3, 4, 5, 6, 7, 8, 9].map(moved)).toEqual([1, 2, 3, 5, 6, 7, 8, 8, 9]);
    // Nothing in common: a line keeps its number, within the text.
    expect([1, 2, 3].map(editor().lineMap("x\ny\nz", "p\nq"))).toEqual([1, 2, 2]);
    // Lines that are all alike: those above and below what changed are still told apart.
    expect([1, 2, 3, 4].map(editor().lineMap("\n\n\n", "\nnew\n\n\n"))).toEqual([1, 3, 4, 5]);
    expect([1, 2, 3].map(editor().lineMap("same\nsame\nsame", "same\nsame\nsame"))).toEqual([1, 2, 3]);
  });

  it("puts the marks of a build where the edits not saved yet moved the lines", async () => {
    // The build reads the file as it is saved; the editor holds two lines more above the line it names.
    const before = editor().text;
    editor().text = "// one\n// two\n" + before;
    expect(editor().state.dirty).toBe(true);
    const result = await build();
    expect(result.diagnostics.map((entry) => entry.line)).toEqual([9]);
    expect(editor().marks.map((mark) => mark.line)).toEqual([11]);
    editor().text = before;
    expect(editor().marks.map((mark) => mark.line)).toEqual([9]);
    // Edits in several places, above and below the line: a line more above, another one changed below.
    editor().text = ("// one\n" + before).replace("assign led = counter[23];", "assign led = ~counter[23];");
    await build();
    expect(editor().marks.map((mark) => mark.line)).toEqual([10]);
    editor().text = before;
    expect(editor().marks.map((mark) => mark.line)).toEqual([9]);
    await frame();
    expect(editor().state.dirty).toBe(false);
  });

  it("replaces the marks by those of the next build: an error, then none", async () => {
    await commands(["echo rtl/top.v:3: ERROR: syntax error", "echo rtl/top.v:3: Warning: and a warning on the same line", "echo rtl/blink.vhd:7:5: no declaration for clk", "exit 1"]);
    const failed = await build();
    expect(failed.status).toBe("failed");
    expect(editor().marks).toEqual([{line: 3, severity: "error", messages: ["error: syntax error", "warning: and a warning on the same line"]}]);
    expect($("[data-view=marks] .editor-mark").classList.contains("error")).toBe(true);
    expect($("[data-readout=problems]").textContent).toBe("1 error");
    expect($("[data-readout=problems]").dataset.worst).toBe("error");
    await editor().open("rtl/blink.vhd");
    expect(editor().marks).toEqual([{line: 7, severity: "error", messages: ["error: no declaration for clk"]}]);
    await editor().open("rtl/top.v");
    await commands(["echo fine"]);
    expect((await build()).status).toBe("notLoaded");  // Built; the window shows a microcontroller
    expect(editor().marks).toEqual([]);
    expect($("[data-view=marks]").children.length).toBe(0);
    expect($("[data-view=bands]").children.length).toBe(0);
    expect($("[data-view=problems]").hidden).toBe(true);
  });
});
