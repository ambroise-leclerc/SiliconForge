// The signals of the design of an FPGA in the window (#347, ADR 0014 and 0015): a device of the bench of the FPGA
// environment shows the signals chosen among those of the design, by their path, as they change; a bus is written in
// the base chosen, and what was recorded is exported as a VCD file.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 30000;

describe("The signals of a design in the window", () => {
  const sf = () => window.siliconForge;
  const $ = (id) => document.getElementById(id);
  const call = (name, ...args) => webFront.cppFunction(name)(...args);
  const until = async (predicate, what, timeoutMs = 10000) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${what}`);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const refusal = async (promise) => {
    try { await promise; } catch (error) { return error; }
    return null;
  };
  const signals = () => sf().designSignals;
  const device = () => document.querySelector('#instruments [data-device-group="signals"]');
  const button = () => document.querySelector('#instruments .device-bar [data-device="signals"]');
  const rows = () => [...device().querySelectorAll(".signals-rows li")];

  const errors = [];
  const onError = (event) => errors.push(event.message ?? String(event.reason));
  beforeAll(async () => {
    window.addEventListener("error", onError);
    window.addEventListener("unhandledrejection", onError);
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
    // No choice of signals kept by an earlier run: the designs of these tests start with nothing chosen.
    await window.siliconForge.modules.Prefs.ready;
    window.siliconForge.modules.Prefs.remove("siliconforge.design.watched");
  }, 40000);
  afterAll(() => {
    window.removeEventListener("error", onError);
    window.removeEventListener("unhandledrejection", onError);
  });

  it("is a device of the FPGA environment only", async () => {
    // A microcontroller has no design: the device is not offered, and there is nothing to watch.
    expect(getComputedStyle(button()).display).toBe("none");
    expect(await signals().signals()).toEqual(jasmine.objectContaining({signals: [], watched: [], top: null}));
    expect((await refusal(signals().watch(["counter"]))).code).toBe("siliconforge.notAnFpga");

    await sf().loadExample("fpga_blink");
    await sf().waitFor((state) => state.mcu === "GW1NSR-4C" && state.design?.top === "blink" && state.running, 20000);
    await call("sf.pause");
    expect(getComputedStyle(button()).display).not.toBe("none");
    expect(button().textContent).toBe("Design signals");
    expect(sf().state.design.watched).toBe(0);
    button().click();
    await until(() => !device().hidden, "the device shown");
    // Nothing is watched yet: the device says so, and offers to choose.
    await until(() => !device().querySelector(".signals-empty").hidden && device().querySelector("[data-signals-why]").textContent === "No signal of the design is watched.", "the empty state");
    expect(device().querySelector(".signals-empty button").hidden).toBe(false);
    expect(device().querySelector(".signals-plot").hidden).toBe(true);
  });

  it("lists the signals of the design by their path, and watches those that are ticked", async () => {
    device().querySelector(".signals-empty button").click();
    const chooser = signals().chooser;
    await until(() => chooser.open, "the chooser");
    const boxes = () => [...chooser.querySelectorAll("input[name=signal]")];
    // The signals the source named: the clock, the key, the LED and the counter of 24 bits.
    expect(boxes().map((box) => box.value).sort()).toEqual(["clk", "counter", "key", "led"]);
    expect(boxes().find((box) => box.value === "counter").closest("label").textContent).toContain("[23:0]");
    expect(boxes().some((box) => box.checked)).toBe(false);
    // The names Yosys gave are shown on demand, and the filter narrows the list.
    const hidden = chooser.querySelector("[data-signals-hidden]");
    hidden.click();
    await until(() => boxes().length > 4, "the names Yosys gave");
    expect(boxes().some((box) => box.value.startsWith("$"))).toBe(true);
    hidden.click();
    const filter = chooser.querySelector("[data-signals-filter]");
    filter.value = "count";
    filter.dispatchEvent(new Event("input", {bubbles: true}));
    await until(() => boxes().length === 1, "the filter");
    expect(boxes()[0].value).toBe("counter");
    boxes()[0].click();
    filter.value = "";
    filter.dispatchEvent(new Event("input", {bubbles: true}));
    await until(() => boxes().length === 4, "the whole list again");
    expect(boxes().find((box) => box.value === "counter").checked).toBe(true);  // What was ticked stays ticked
    // ...even while a filter hides it: the LED is ticked with the counter out of the list, and both are watched.
    filter.value = "led";
    filter.dispatchEvent(new Event("input", {bubbles: true}));
    await until(() => boxes().length === 1 && boxes()[0].value === "led", "the filter on the LED");
    boxes()[0].click();
    chooser.querySelector("button[value=watch]").click();
    await until(() => !chooser.open, "the chooser closed");
    await until(() => rows().length === 2, "the rows of the signals");
    expect(rows().map((row) => row.dataset.signal)).toEqual(["counter", "led"]);
    expect(rows()[0].querySelector(".signals-name").textContent).toBe("counter [23:0]");
    await sf().waitFor((state) => state.design?.watched === 2, 5000);  // The frames say how many are watched
    expect(device().querySelector(".signals-plot").hidden).toBe(false);
    expect(device().querySelector(".signals-empty").hidden).toBe(true);
  });

  it("says which signals are ports of the design, with their pin, and ticks them all at once", async () => {
    // The rows of the signals watched: the LED is an output of the design on the pin 10, the counter is inside it.
    await until(() => rows()[1]?.dataset.port === "output", "the row of the LED said to be a port");
    expect(rows()[1].title).toBe("led (out · pin 10)");
    expect(rows()[0].dataset.port).toBeUndefined();
    expect(rows()[0].title).toBe("counter");
    device().querySelector(".signals-bar [data-action=signals-choose], [data-action=signals-choose]").click();
    const chooser = signals().chooser;
    await until(() => chooser.open, "the chooser");
    const box = (name) => chooser.querySelector(`input[name=signal][value="${name}"]`);
    const said = (name) => box(name).closest("label").querySelector(".signals-port")?.textContent ?? null;
    expect(said("clk")).toBe("in · pin 45");
    expect(said("key")).toBe("in · pin 15");
    expect(said("led")).toBe("out · pin 10");
    expect(said("counter")).toBeNull();
    expect(box("led").closest("label").querySelector(".signals-port").dataset.direction).toBe("output");
    // A bus says the pin of each bit, most significant first; a bit that is not placed keeps its place, and a long bus
    // says its ends (the whole of it in the title).
    expect(signals().portSaid({direction: "output", pins: [10, null, 12, 13]})).toBe("out · pins 13 12 – 10");
    expect(signals().portSaid({direction: "inout", pins: [null, 7]})).toBe("inout · pin 7 –");
    expect(signals().portSaid({direction: "input", pins: [null, null]})).toBe("in · not placed");
    const bus = {direction: "output", pins: [1, 2, 3, 4, 5, 6, 7, 8]};
    expect(signals().portSaid(bus)).toBe("out · pins 8 7 6 … 1");
    expect(signals().portSaid(bus, true)).toBe("out · pins 8 7 6 5 4 3 2 1");
    // The ports all at once, with what was ticked; nothing left to tick, the button is not offered.
    const all = chooser.querySelector("[data-action=signals-ports]");
    expect(all.disabled).toBe(false);
    all.click();
    expect(["clk", "key", "led", "counter"].map((name) => box(name).checked)).toEqual([true, true, true, true]);
    expect(all.disabled).toBe(true);
    box("key").click();
    expect(all.disabled).toBe(false);
    if (window.webFrontCapture) await webFrontCapture.screenshot("design-signals-ports");
    // No more than the application watches at once: a design with more ports has the first ones ticked, and says so.
    const real = signals().choosing.listed;
    const many = Array.from({length: 70}, (unused, index) => ({name: `p${index}`, width: 1, hidden: false, port: {direction: "output", pins: [index + 1]}}));
    signals().choosing.listed = {...real, signals: [...real.signals.filter((signal) => !signal.port), ...many]};
    expect(real.limit).toBe(64);
    signals().choosing.ticking.clear();
    signals().choosing.ticking.add("counter");
    signals().choosing.fill();
    all.click();
    expect(signals().choosing.ticking.size).toBe(64);
    expect(signals().choosing.ticking.has("p62")).toBe(true);
    expect(signals().choosing.ticking.has("p63")).toBe(false);
    expect(chooser.querySelector("[data-signals-error]").textContent).toBe("Not every port is ticked: at most 64 signals are watched at once.");
    expect(all.disabled).toBe(true);
    signals().choosing.listed = real;
    // Not watched without a yes: the choice stays what it was.
    chooser.querySelector("button[value=cancel]").click();
    await until(() => !chooser.open, "the chooser closed");
    expect(rows().map((row) => row.dataset.signal)).toEqual(["counter", "led"]);
    expect(JSON.parse(await call("sf.design.signals")).watched).toEqual(["counter", "led"]);
  });

  it("draws the signals as they change: a bus with its value in the base chosen", async () => {
    // From a reset: the counter starts at zero and counts the edges of the 27 MHz clock, at the cycles 1, 3, 5...
    // Paused first, so that the design does not run on after its reset; and the frames are waited for at each step:
    // one that was sent before the reset still shows the cycles of the run before.
    await call("sf.pause");
    await sf().waitFor((state) => !state.running, 20000);
    await call("sf.reset");
    await sf().waitFor((state) => state.cycles === 0 && !state.running, 20000);
    await signals().sync();
    const start = signals().samples("counter");
    expect(start.v[0]).toBe("0".repeat(24));
    await call("sf.run");
    await sf().waitFor((state) => state.running && state.cycles > 54000, 20000);  // A millisecond of the board
    await call("sf.pause");
    await sf().waitFor((state) => !state.running, 20000);
    await signals().sync();
    const counter = signals().samples("counter");
    const clockHz = sf().state.clockHz;
    // Whatever instant is held, the counter is worth the number of edges gone by.
    const last = counter.t.length - 1;
    expect(last).toBeGreaterThan(100);
    const cycle = Math.round(counter.t[last] * clockHz);
    expect(cycle % 2).toBe(1);
    expect(parseInt(counter.v[last], 2)).toBe((cycle + 1) / 2);
    expect(counter.t[last] - counter.t[last - 1]).toBeCloseTo(2 / clockHz, 12);
    // The value at the right edge, in the three bases; the LED, of one bit, is written as it is.
    const value = parseInt(signals().bitsAt("counter", signals().now), 2);
    signals().set({live: false, right: signals().now, span: 4e-7, base: "hex"});
    await until(() => rows()[0].querySelector("output").textContent === `0x${value.toString(16).toUpperCase().padStart(6, "0")}`, "the value in hexadecimal");
    expect(signals().lanes()).toEqual([{name: "counter", width: 24, value: value.toString(16).toUpperCase().padStart(6, "0")}, {name: "led", width: 1, value: "0"}]);
    const base = device().querySelector("[data-select=signals-base]");
    base.value = "dec";
    base.dispatchEvent(new Event("change", {bubbles: true}));
    await until(() => rows()[0].querySelector("output").textContent === String(value), "the value in decimal");
    base.value = "bin";
    base.dispatchEvent(new Event("change", {bubbles: true}));
    await until(() => rows()[0].querySelector("output").textContent === `0b${value.toString(2).padStart(24, "0")}`, "the value in binary");
    expect(rows()[1].querySelector("output").textContent).toBe("0");
    base.value = "hex";
    base.dispatchEvent(new Event("change", {bubbles: true}));
    // Something is drawn: the plot has ink, on a canvas as tall as its rows.
    const canvas = device().querySelector("canvas");
    await until(() => canvas.height > 0 && canvas.clientHeight >= 2 * 28, "the plot");
    const pixels = canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height).data;
    let inked = 0;
    for (let index = 3; index < pixels.length; index += 4) if (pixels[index] > 0) ++inked;
    expect(inked).toBeGreaterThan(200);
    expect(device().querySelector("[data-readout=signals-timebase]").textContent).toBe("40.0 ns/div");
    // The instants under the plot keep the digits that tell two divisions apart.
    expect(signals().stamp(0.00100004, 4e-8)).toBe("1.00004 ms");
    expect(signals().stamp(0.00099996, 4e-8)).toBe("999.96 µs");
    expect(signals().stamp(2.5, 0.1)).toBe("2.5 s");
    if (window.webFrontCapture) await webFrontCapture.screenshot("design-signals");
  });

  it("zooms, holds and follows", async () => {
    const readout = () => device().querySelector("[data-readout=signals-timebase]").textContent;
    device().querySelector("[data-action=signals-zoom-out]").click();
    await until(() => readout() === "80.0 ns/div", "the zoom out");
    device().querySelector("[data-action=signals-zoom-in]").click();
    await until(() => readout() === "40.0 ns/div", "the zoom in");
    const live = device().querySelector("[data-action=signals-live]");
    expect(live.getAttribute("aria-pressed")).toBe("false");
    live.click();
    await until(() => live.getAttribute("aria-pressed") === "true", "the view following");
    expect(signals().view.live).toBe(true);
    // Following a design that runs: the value at the right edge moves on.
    const before = signals().now;
    await call("sf.run");
    await until(() => signals().now > before + 0.001, "the capture going on", 20000);
    await call("sf.pause");
    // A view that follows reads the latest changes, not all of them: what the counter did before those it holds is
    // not known, and is not given a value.
    await until(() => signals().samples("counter").t.length > 0, "changes held");
    const held = signals().samples("counter");
    expect(held.since).toBeLessThanOrEqual(held.t[0]);
    expect(signals().bitsAt("counter", held.since - 1e-7)).toBe("");
    expect(signals().bitsAt("counter", held.t[0])).toBe(held.v[0]);
  });

  it("measures with two cursors, each put on the change it is close to", async () => {
    await call("sf.pause");
    await sf().waitFor((state) => !state.running, 20000);
    await signals().sync();
    signals().set({live: false, right: signals().now, span: 4e-7});
    await until(() => device().querySelector("[data-readout=signals-timebase]").textContent === "40.0 ns/div", "the time base");
    const canvas = device().querySelector("canvas");
    const box = () => canvas.getBoundingClientRect();
    const from = () => signals().view.right - signals().view.span;
    const xOf = (time) => box().left + ((time - from()) / signals().view.span) * box().width;
    const timeAt = (x) => from() + ((x - box().left) / box().width) * signals().view.span;
    const press = (x, options = {}) => {
      canvas.dispatchEvent(new PointerEvent("pointerdown", {clientX: x, clientY: box().top + 10, bubbles: true, ...options}));
      canvas.dispatchEvent(new PointerEvent("pointerup", {clientX: x, clientY: box().top + 10, bubbles: true, ...options}));
    };
    const reading = () => device().querySelector("[data-readout=signals-cursors]").textContent;
    const clear = device().querySelector("[data-action=signals-clear-cursors]");
    expect(signals().cursors).toEqual([null, null]);
    expect(reading()).toBe("");
    expect(clear.hidden).toBe(true);
    // The counter changes every two cycles of 54 MHz, 37 ns: two of its changes, four cycles apart.
    const counter = signals().samples("counter");
    const first = counter.t.at(-6), second = counter.t.at(-4);
    // A click two pixels off a change puts the cursor A on the change; the rows say the values there.
    press(xOf(first) + 2);
    expect(signals().cursors).toEqual([first, null]);
    await until(() => reading().startsWith("A "), "the instant of the cursor A");
    expect(clear.hidden).toBe(false);
    const there = parseInt(signals().bitsAt("counter", first), 2);
    expect(rows()[0].querySelector("output").textContent).toBe(`0x${there.toString(16).toUpperCase().padStart(6, "0")}`);
    // With Shift, the cursor B; the bar says the interval and its frequency.
    press(xOf(second) - 2, {shiftKey: true});
    expect(signals().cursors).toEqual([first, second]);
    await until(() => reading() === "Δt 74.1 ns · 1/Δt 13.50 MHz", "what the cursors read");
    expect(signals().reading).toBe("Δt 74.1 ns · 1/Δt 13.50 MHz");
    // Far from any change, the cursor is where the pointer is.
    const between = (xOf(first) + xOf(counter.t.at(-5))) / 2;
    press(between);
    expect(signals().cursors[0]).not.toBe(first);
    expect(Math.abs(signals().cursors[0] - timeAt(between))).toBeLessThan(signals().view.span / box().width);
    // A drag pans the plot and moves no cursor.
    const before = signals().cursors, right = signals().view.right;
    canvas.dispatchEvent(new PointerEvent("pointerdown", {clientX: xOf(first), clientY: box().top + 10, bubbles: true}));
    canvas.dispatchEvent(new PointerEvent("pointermove", {clientX: xOf(first) + 40, clientY: box().top + 10, bubbles: true}));
    canvas.dispatchEvent(new PointerEvent("pointerup", {clientX: xOf(first) + 40, clientY: box().top + 10, bubbles: true}));
    expect(signals().cursors).toEqual(before);
    expect(signals().view.right).toBeLessThan(right);
    if (window.webFrontCapture) await webFrontCapture.screenshot("design-signals-cursors");
    // Cleared, the rows say the values at the right edge again.
    clear.click();
    expect(signals().cursors).toEqual([null, null]);
    await until(() => reading() === "" && clear.hidden, "the cursors cleared");
    signals().setCursor(1, second);
    expect(signals().reading.startsWith("B ")).toBe(true);
    signals().setCursor(1, null);
  });

  it("holds the display on the change a trigger waits for, with what the design did around it", async () => {
    const source = device().querySelector("[data-select=signals-trigger]"), edge = device().querySelector("[data-select=signals-edge]");
    expect([...source.options].map((option) => option.value)).toEqual(["", "counter", "led"]);
    expect(edge.hidden).toBe(true);
    // The LED comes on once a second of the board, among millions of changes of the counter: the capture of the
    // application waits for it, not the page, which reads only the end of what the design does.
    source.value = "led";
    source.dispatchEvent(new Event("change", {bubbles: true}));
    await until(() => !edge.hidden && signals().view.live, "the trigger armed");
    expect(edge.value).toBe("rising");
    expect(signals().triggered).toBeNull();
    await call("sf.run");
    await until(() => signals().triggered !== null, "the LED coming on", 60000);
    const at = signals().triggered;
    expect(signals().view.live).toBe(false);
    await until(() => device().querySelector("[data-action=signals-live]").getAttribute("aria-pressed") === "false", "the display held");
    expect(signals().view.right).toBeCloseTo(at + signals().view.span / 2, 12);
    // What is held is what happened around the change: the LED off before and on after, the counter on both sides.
    await until(() => signals().samples("led").t.includes(at), "the change of the LED read", 20000);
    expect(signals().bitsAt("led", at)).toBe("1");
    expect(signals().bitsAt("led", at - 1e-8)).toBe("0");
    // The page reads 20 000 changes on each side of it, 740 µs of the counter.
    await until(() => signals().samples("counter").t.at(-1) > at + 7e-4, "the counter after the change", 20000);
    const counter = signals().samples("counter");
    expect(counter.t[0]).toBeLessThan(at - 7e-4);
    expect(counter.t.includes(at)).toBe(true);
    // The capture stopped though the design runs on: nothing is added to what is held.
    expect(sf().state.running).toBe(true);
    const held = signals().samples("counter").t.length;
    await new Promise((resolve) => setTimeout(resolve, 400));
    await signals().sync();
    expect(signals().samples("counter").t.length).toBe(held);
    if (window.webFrontCapture) await webFrontCapture.screenshot("design-signals-trigger");
    // Live arms it again: the next time the LED comes on, a period of the LED later (2^24 edges of the 27 MHz clock).
    device().querySelector("[data-action=signals-live]").click();
    await until(() => signals().view.live && signals().triggered === null, "the view live again");
    await until(() => signals().triggered !== null, "the LED coming on again", 60000);
    expect(signals().triggered - at).toBeCloseTo(2 ** 24 / 27e6, 6);
    // Another choice of signals while the display is held on its trigger is shown at once: the window that was read
    // does not keep the page from reading the capture that replaces it. The trigger, whose signal is still watched, is
    // armed on it.
    await until(() => signals().samples("counter").t.at(-1) > signals().triggered + 7e-4, "the second window read", 20000);
    expect(await signals().watch(["led"])).toEqual(["led"]);
    await until(() => signals().lanes().map((lane) => lane.name).join() === "led", "the LED alone");
    expect(await signals().watch(["counter", "led"])).toEqual(["counter", "led"]);
    await until(() => signals().lanes().length === 2, "the two signals again");
    await until(() => signals().triggered !== null && signals().samples("counter").t.includes(signals().triggered), "the LED coming on in the capture of the two signals", 60000);
    // A reset is another capture: the display is no longer held on the one before, and the trigger, still armed, waits
    // in the one that starts. The LED comes on 2^23 edges after the reset.
    const epoch = signals().epoch;
    await until(() => signals().samples("counter").t.at(-1) > signals().triggered + 7e-4, "the second window read", 20000);
    await call("sf.reset");
    await call("sf.run");
    await until(() => signals().epoch !== epoch && signals().view.live, "the capture after the reset", 20000);
    await until(() => signals().triggered !== null, "the LED coming on after the reset", 60000);
    expect(signals().triggered).toBeCloseTo((2 ** 24 - 1) / 54e6, 9);
    // No trigger: the display follows the design again.
    source.value = "";
    source.dispatchEvent(new Event("change", {bubbles: true}));
    await until(() => signals().view.live && edge.hidden, "no trigger");
    const now = signals().now;
    await until(() => signals().now > now + 0.01, "the capture going on", 20000);
    expect(signals().triggered).toBeNull();
    await call("sf.pause");
    await sf().waitFor((state) => !state.running, 20000);
    // A signal that is not watched is no trigger: the application refuses it, and the bar comes back to none.
    await signals().trigger("nothing");
    expect(signals().view.trigger.signal).toBe("");
    signals().set({live: false, right: signals().now});
    // Five times the LED is waited for, a third to two thirds of a second of the board each time, by a design that is
    // slower than the board while its signals are recorded: more than the 30 seconds a case has by default.
  }, 180000);

  it("holds the display on the value a trigger waits for: the instant a bus takes it", async () => {
    const edge = device().querySelector("[data-select=signals-edge]");
    const value = device().querySelector("[data-input=signals-value]");
    const refused = () => device().querySelector("[data-readout=signals-refused]").textContent;
    await call("sf.pause");
    await sf().waitFor((state) => !state.running, 20000);
    await call("sf.reset");
    await sf().waitFor((state) => state.cycles === 0 && !state.running, 20000);
    // Chosen as the other edges are; the value is typed beside it. Until one is, nothing is armed.
    device().querySelector("[data-select=signals-trigger]").value = "counter";
    device().querySelector("[data-select=signals-trigger]").dispatchEvent(new Event("change", {bubbles: true}));
    await until(() => !edge.hidden, "the edges offered");
    expect(value.hidden).toBe(true);
    edge.value = "equals";
    edge.dispatchEvent(new Event("change", {bubbles: true}));
    await until(() => !value.hidden, "the value asked for");
    expect(JSON.parse(await call("sf.design.changes", JSON.stringify({epoch: -1, cursor: 0}))).trigger).toBeNull();
    // A value the counter of 24 bits cannot take is refused, and said beside the field.
    value.value = "0x1000000";
    value.dispatchEvent(new Event("change", {bubbles: true}));
    await until(() => refused() !== "", "the refusal");
    expect(refused()).toContain("24 bits");
    expect(signals().view.trigger.signal).toBe("counter");  // The signal stays chosen: the value is typed again
    // ...and no trigger is left armed behind what the bar shows.
    expect(JSON.parse(await call("sf.design.changes", JSON.stringify({epoch: -1, cursor: 0}))).trigger).toBeNull();
    // The counter takes 5 at the fifth rising edge of the 27 MHz clock: the cycle 9 of the 54 MHz time base.
    value.value = "5";
    value.dispatchEvent(new Event("change", {bubbles: true}));
    await until(async () => JSON.parse(await call("sf.design.changes", JSON.stringify({epoch: -1, cursor: 0}))).trigger?.value === "0x000005", "the trigger armed");
    await until(() => refused() === "", "the refusal said no more");  // The bar is drawn with the next frame
    await call("sf.run");
    await until(() => signals().triggered !== null, "the display held");
    await call("sf.pause");
    expect(Math.round(signals().triggered * 54e6)).toBe(9);
    if (window.webFrontCapture) await webFrontCapture.screenshot("design-signals-trigger-value");
    // The same from the automation, in binary; and off again.
    await signals().trigger("counter", "equals", "0b111");
    expect(JSON.parse(await call("sf.design.changes", JSON.stringify({epoch: -1, cursor: 0}))).trigger.value).toBe("0x000007");
    await until(() => value.value === "0b111", "the value shown as it was given");
    await signals().trigger("");
    await until(() => edge.hidden && value.hidden, "the trigger off");
  });

  it("exports what was recorded as a VCD file, and stops watching a signal from its row", async () => {
    const vcd = await signals().vcd();
    expect(vcd.startsWith("$version SiliconForge $end\n$timescale 1 ps $end\n$scope module top $end\n")).toBe(true);
    expect(vcd).toContain("$var wire 24 ! counter [23:0] $end\n");
    expect(vcd).toContain('$var wire 1 " led $end\n');
    expect(vcd).toMatch(/\n#\d+\nb[01]{24} !\n/);
    // The button of the row of the LED: the counter alone is watched.
    rows()[1].querySelector(".signals-remove").click();
    await until(() => rows().length === 1, "one row");
    expect(rows()[0].dataset.signal).toBe("counter");
    expect((await signals().signals()).watched).toEqual(["counter"]);
    // A name the design does not have is refused, and what is watched stays.
    const refused = await refusal(signals().watch(["counter", "nothing"]));
    expect(refused.code).toBe("siliconforge.unknownSignal");
    expect(refused.message).toMatch(/^nothing: /);
    expect((await signals().signals()).watched).toEqual(["counter"]);
  });

  it("goes on in the next design with the signals it still has, and ends with the FPGA", async () => {
    // A view that looks back sees it too, with the same number of signals: the LED alone, in both designs.
    await signals().watch(["led"]);
    signals().set({live: false, right: signals().now});
    const shown = signals().epoch;
    await sf().loadExample("fpga_hello");
    await sf().waitFor((state) => state.design?.top === "hello" && state.running, 20000);
    await until(() => signals().epoch !== shown, "the capture of the new design");
    expect(rows().map((row) => row.dataset.signal)).toEqual(["led"]);
    await call("sf.pause");
    // The time of the new design starts again: the view, still held, looks at its present, where the LED has a value.
    await signals().sync();
    expect(signals().view.live).toBe(false);
    expect(signals().view.right).toBeLessThanOrEqual(signals().now);
    expect(signals().lanes()).toEqual([{name: "led", width: 1, value: jasmine.stringMatching(/^[01]$/)}]);
    // The design of the serial example has a LED, and no counter: of the two, the LED is watched on.
    await signals().watch(["led"]);
    await sf().loadExample("fpga_blink");
    await sf().waitFor((state) => state.design?.top === "blink" && state.running, 20000);
    await call("sf.pause");
    await signals().watch(["counter", "led"]);
    await sf().loadExample("fpga_hello");
    await sf().waitFor((state) => state.design?.top === "hello" && state.running, 20000);
    await call("sf.pause");
    expect((await signals().signals()).watched).toEqual(["led"]);
    await until(() => rows().length === 1 && rows()[0].dataset.signal === "led", "the row of the LED");
    // Back to a microcontroller: nothing is watched, and the device is no longer offered.
    await sf().loadExample("blink");
    await sf().waitFor((state) => state.mcu === "ATmega328P" && state.processor === true, 20000);
    expect(getComputedStyle(button()).display).toBe("none");
    expect(await signals().signals()).toEqual(jasmine.objectContaining({signals: [], watched: [], top: null}));
    // The device it showed gives its place back to the logic analyser.
    await until(() => device().hidden && !document.querySelector('#instruments [data-device-group="analyser"]').hidden, "the analyser back");
    expect(sf().devices.visible).toEqual(["logic"]);
    await call("sf.pause");
    expect(errors).toEqual([]);
  });

  it("keeps the choice of signals of each design, and gives it back to the design that comes back", async () => {
    // What the person last chose for each design is kept by the name of its top module.
    expect(signals().kept("blink")).toEqual(["counter", "led"]);
    expect(signals().kept("hello")).toEqual(["led"]);
    expect(signals().kept("nothing")).toEqual([]);
    expect(signals().kept("__proto__")).toEqual([]);  // A name of module like another, with no choice kept
    // The application forgot what was watched when the chip became a microcontroller. The design comes back: once the
    // device is shown, its signals are watched again without being chosen again.
    await sf().loadExample("fpga_blink");
    await sf().waitFor((state) => state.design?.top === "blink" && state.running, 20000);
    await call("sf.pause");
    expect(sf().state.design.watched).toBe(0);
    button().click();
    await until(() => !device().hidden, "the device shown");
    await until(() => sf().state.design.watched === 2 && rows().length === 2, "the kept signals watched again");
    expect(rows().map((row) => row.dataset.signal)).toEqual(["counter", "led"]);
    expect((await signals().signals()).watched).toEqual(["counter", "led"]);
    // A signal the design no longer has is left out; the others are watched.
    await call("sf.design.watch", "[]");
    window.siliconForge.modules.Prefs.set("siliconforge.design.watched", JSON.stringify({blink: ["gone", "led"]}));
    expect(await signals().restore()).toEqual(["led"]);
    // It is now what was kept: there is nothing to change.
    expect(await signals().restore()).toBeNull();
    // A choice listed for a design is not applied to another one installed since: the application refuses it.
    const listed = await signals().signals();
    expect([listed.top, listed.revision]).toEqual(["blink", sf().state.design.revision]);
    const stale = await refusal(call("sf.design.watch", JSON.stringify({names: ["counter"], revision: listed.revision - 1})));
    expect(stale.code).toBe("siliconforge.unknownSignal");
    expect((await signals().signals()).watched).toEqual(["led"]);
    expect(JSON.parse(await call("sf.design.watch", JSON.stringify({names: ["led"], revision: listed.revision}))).watched).toEqual(["led"]);
    // The design goes and comes back while the device is hidden. The application carries over the signals both designs
    // have (the LED): shown again, the device gives the design the whole choice that was made for it.
    await signals().watch(["counter", "led"]);
    document.querySelector('#instruments .device-bar [data-device="logic"]').click();  // Another device takes its place
    await until(() => device().hidden, "the device hidden");
    await sf().loadExample("fpga_hello");
    await sf().waitFor((state) => state.design?.top === "hello" && state.running, 20000);
    await call("sf.pause");
    await sf().loadExample("fpga_blink");
    await sf().waitFor((state) => state.design?.top === "blink" && state.running, 20000);
    await call("sf.pause");
    expect((await signals().signals()).watched).toEqual(["led"]);  // What the application carried over
    expect(sf().state.design.revision).toBeGreaterThan(0);          // Each design installed has its number
    button().click();
    await until(() => !device().hidden, "the device shown");
    await until(() => sf().state.design.watched === 2, "the kept choice watched again");
    expect((await signals().signals()).watched).toEqual(["counter", "led"]);
    // The person watches nothing of this design: that choice is kept too, and nothing comes back.
    await signals().watch([]);
    expect(signals().kept("blink")).toEqual([]);
    await sf().loadExample("blink");
    await sf().waitFor((state) => state.processor === true, 20000);
    await sf().loadExample("fpga_blink");
    await sf().waitFor((state) => state.design?.top === "blink" && state.running, 20000);
    await call("sf.pause");
    button().click();
    await until(() => !device().hidden, "the device shown again");
    await new Promise((resolve) => setTimeout(resolve, 600));  // Several looks of the device at the design
    expect(sf().state.design.watched).toBe(0);
    expect(await signals().restore()).toBeNull();
    await sf().loadExample("blink");
    await sf().waitFor((state) => state.processor === true, 20000);
    expect(errors).toEqual([]);
  });
});
