// The instruments in the real window, on the demonstration circuit running firmware/src/demo.c: the red LED on D13
// toggles every 0.5 s and Timer0 drives the green LED on D6 with a Fast PWM of 16 MHz / 8 / 256 = 7812.5 Hz.
//
// The capture is not sampled: every edge carries the clock cycle it happened on, so the measurements are exact
// whatever the emulation speed, and the tolerances below are those of arithmetic, not of timing.
jasmine.getEnv().configure({random: false});

describe("Instruments", () => {
  const sf = () => window.siliconForge;
  const scope = () => sf().instruments;
  const simulated = (state) => state.cycles / state.clockHz;

  beforeAll(async () => {
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P" && state.firmware === "demo.hex", 20000);
    await sf().pause();
    await sf().reset();
    await sf().waitFor((state) => !state.running && state.cycles === 0, 5000);  // No frame from before the reset
    await sf().setSpeed(0);
    await sf().run();
    await sf().waitFor((state) => simulated(state) > 2.6, 30000);
    await sf().pause();
    await sf().waitFor((state) => !state.running, 5000);
    await scope().sync();
  }, 60000);  // Wall-clock limits for a loaded machine; the measurements themselves are in simulated time

  it("measures the blink of D13 to the cycle, including what the firmware loses to its own code", () => {
    // demo.c waits 50 x _delay_ms(10) between toggles and computes the PWM ramp in between: the half-period is 0.5 s
    // plus that code, about 0.06 % more. A cycle-exact instrument shows it; every half-period is the same to within
    // the few cycles by which the branches of the loop differ.
    const blink = scope().measure("D13");
    expect(blink.period).toBeGreaterThan(1.0);
    expect(blink.period).toBeLessThan(1.002);
    expect(blink.frequency).toBeCloseTo(1 / blink.period, 9);
    expect(blink.duty).toBeCloseTo(0.5, 4);
    const {t, s} = scope().samples("D13");
    const edges = t.filter((time, i) => i > 0 && s[i] !== s[i - 1]);
    expect(edges.length).toBeGreaterThanOrEqual(5);
    const halves = edges.slice(1).map((time, i) => Math.round((time - edges[i]) * sf().state.clockHz));
    for (const half of halves) expect(Math.abs(half - halves[0])).toBeLessThan(200, `half-periods in cycles: ${halves.join(", ")}`);
  });

  it("measures the PWM frequency of D6 and a duty cycle that follows the firmware", () => {
    // Around t = 1 s the firmware is at the top of its breathing ramp (OCR0A = 247): duty (247 + 1) / 256.
    const top = scope().measure("D6", 0.990, 0.999);
    expect(top.frequency).toBeCloseTo(7812.5, 0);
    expect(top.duty).toBeCloseTo(248 / 256, 2);
    expect(top.vavg).toBeCloseTo(5 * 248 / 256, 1);
    expect(top.vmax - top.vmin).toBe(5);
    // A quarter of the ramp earlier (step 25, OCR0A = 62): about a quarter of the brightness.
    const quarter = scope().measure("D6", 0.251, 0.259);
    expect(quarter.frequency).toBeCloseTo(7812.5, 0);
    expect(quarter.duty).toBeCloseTo(63 / 256, 2);
  });

  it("shows the pins of the circuit and draws their traces", async () => {
    const names = scope().shown().map((index) => sf().state.pins[index].label);
    for (const name of ["D13", "D6", "D2", "A0"]) expect(names).toContain(name);
    scope().set({mode: "logic", live: false, right: 1.0, span: 0.002, cursors: [null, null]});
    await new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    const canvas = document.querySelector("#instruments canvas");
    expect(canvas.width).toBeGreaterThan(300);
    const pixels = canvas.getContext("2d").getImageData(0, 0, canvas.width, canvas.height).data;
    const colours = new Set();
    for (let i = 0; i < pixels.length; i += 4 * 7) colours.add((pixels[i] << 16) | (pixels[i + 1] << 8) | pixels[i + 2]);
    expect(colours.size).toBeGreaterThan(8);  // Background, grid, labels and several traces
    expect(document.querySelector("#instruments [data-readout=timebase]").textContent).toBe("200 µs/div");
  });

  it("triggers on an edge, live, and holds a single capture", async () => {
    const d6 = sf().state.pins.findIndex((pin) => pin.label === "D6");
    scope().set({live: true, span: 0.001, trigger: {source: d6, rising: true, single: true}, triggered: null});
    await sf().setSpeed(1);
    await sf().run();
    await sf().waitFor(() => scope().view.triggered !== null && !scope().view.live, 20000);
    await sf().pause();
    const {t, s} = scope().samples("D6");
    const at = t.indexOf(scope().view.triggered);
    expect(at).toBeGreaterThan(0);  // The trigger instant is a recorded edge...
    expect(s[at]).toBe(1);          // ...a rising one
    expect(s[at - 1]).toBe(0);
    expect(document.querySelector("#instruments [data-action=live]").textContent).toBe("Held");
    scope().set({live: true, trigger: {source: -1, rising: true, single: false}, triggered: null});
  }, 30000);

  it("measures an interval between two cursors placed with the mouse", async () => {
    scope().set({mode: "scope", live: false, right: 1.0, span: 0.001, cursors: [null, null]});
    await new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    const canvas = document.querySelector("#instruments canvas");
    const bounds = canvas.getBoundingClientRect();
    const click = (x, shiftKey) => {
      for (const type of ["pointerdown", "pointerup"])
        canvas.dispatchEvent(new PointerEvent(type, {clientX: bounds.left + x, clientY: bounds.top + 40, shiftKey, bubbles: true}));
    };
    click(200, false);
    click(300, true);
    await new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    const [a, b] = scope().view.cursors;
    expect(b).toBeGreaterThan(a);
    const readout = document.querySelector("#instruments [data-readout=cursors]");
    const clear = document.querySelector("#instruments [data-action=clear-cursors]");
    expect(readout.textContent).toMatch(/^Δt \d+(\.\d+)? µs {3}1\/Δt \d+(\.\d+)? kHz$/);
    // The reading is written on the trace, between the cursors; the text kept for assistive technologies says the same.
    expect(scope().reading).toBe(readout.textContent);
    expect(clear.hidden).toBe(false);
    expect(document.querySelector("#instruments .analyser > .hint")).toBeNull();  // No line of instructions under the trace
    clear.click();
    await new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    expect(scope().view.cursors).toEqual([null, null]);
    expect(scope().reading).toBe("");
    expect(readout.textContent).toBe("");
    expect(clear.hidden).toBe(true);
    // One cursor reads its instant.
    click(200, false);
    await new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    expect(scope().reading).toMatch(/^A \d+\.\d{6} s$/);
  });

  it("shows each channel as a chip that bears the number and the colour of the ring on its leg", async () => {
    const frame = () => new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    const index = (label) => sf().state.pins.findIndex((pin) => pin.label === label);
    scope().set({mode: "logic", auto: false, channels: [index("D6"), index("D13")].sort((a, b) => a - b), hidden: new Set()});
    await frame();
    await sf().waitFor(() => document.querySelectorAll("#breadboard .bb-channel-mark").length === 2, 5000);
    const chips = () => [...document.querySelectorAll("#instruments [data-list=chips] [data-chip]")];
    const marks = () => [...document.querySelectorAll("#breadboard .bb-channel-mark")];
    const ring = (mark) => ({pin: mark.dataset.pin, number: mark.querySelector("text").textContent, colour: mark.querySelector("circle").getAttribute("stroke")});
    const shown = scope().channels();
    const label = (name) => sf().state.pins.find((pin) => pin.name === name).label;
    expect(shown.map((channel) => label(channel.pin)).sort()).toEqual(["D13", "D6"]);
    expect(chips().map((chip) => chip.textContent)).toEqual(shown.map((channel) => `${channel.number} ${label(channel.pin)}`));
    expect(shown.map((channel) => channel.number)).toEqual([1, 2]);
    // The ring of each leg is the chip's: same number, same colour.
    for (const channel of shown) {
      const mark = marks().find((candidate) => candidate.dataset.pin === channel.pin);
      expect(ring(mark)).toEqual({pin: channel.pin, number: String(channel.number), colour: channel.colour});
    }
    const dot = (chip) => getComputedStyle(chip.querySelector("i")).backgroundColor;
    const probe = document.createElement("i");
    document.body.append(probe);
    const rgb = (colour) => { probe.style.background = colour; return getComputedStyle(probe).backgroundColor; };
    expect(chips().map(dot)).toEqual(shown.map((channel) => rgb(channel.colour)));
    probe.remove();

    // A click folds the first lane away: the second channel keeps its number and its colour, on the chip and on the leg.
    const second = shown[1];
    chips()[0].focus();
    chips()[0].click();
    await frame();
    await sf().waitFor(() => marks().length === 1, 5000);
    expect(chips().map((chip) => chip.getAttribute("aria-pressed"))).toEqual(["false", "true"]);
    expect(scope().channels()).toEqual([second]);
    expect(ring(marks()[0])).toEqual({pin: second.pin, number: "2", colour: second.colour});
    expect(document.activeElement).toBe(chips()[0]);
    chips()[0].click();
    await frame();
    await sf().waitFor(() => marks().length === 2, 5000);
    expect(chips().map((chip) => chip.getAttribute("aria-pressed"))).toEqual(["true", "true"]);
  });

  it("lights the leg of the channel pointed at in the instrument, and the chip of the leg pointed at on the board", async () => {
    const frame = () => new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    const chips = () => [...document.querySelectorAll("#instruments [data-list=chips] [data-chip]")];
    const mark = (pin) => document.querySelector(`#breadboard .bb-channel-mark[data-pin="${pin}"]`);
    const [first, second] = scope().channels();
    chips()[0].dispatchEvent(new PointerEvent("pointerover", {bubbles: true}));
    await frame();
    expect(mark(first.pin).classList.contains("lit")).toBe(true);
    expect(mark(second.pin).classList.contains("lit")).toBe(false);
    expect(chips()[0].classList.contains("lit")).toBe(true);
    // The whole net of the leg is lit with it, as pointing at the leg does.
    const strips = () => document.querySelectorAll("#breadboard .ce-halo .ce-strip").length;
    expect(strips()).toBeGreaterThan(0);
    chips()[0].dispatchEvent(new PointerEvent("pointerout", {bubbles: true, relatedTarget: document.body}));
    await frame();
    expect(strips()).toBe(0);
    expect(mark(first.pin).classList.contains("lit")).toBe(false);
    // The keyboard does the same: the focus of a chip is its pointer.
    chips()[1].focus();
    await frame();
    expect(mark(second.pin).classList.contains("lit")).toBe(true);
    chips()[1].blur();
    await frame();
    expect(mark(second.pin).classList.contains("lit")).toBe(false);
    // From the board to the instrument.
    mark(second.pin).dispatchEvent(new PointerEvent("pointerenter"));
    await frame();
    expect(scope().hovered).toBe(second.pin);
    expect(chips().map((chip) => chip.classList.contains("lit"))).toEqual([false, true]);
    expect(mark(second.pin).classList.contains("lit")).toBe(true);  // The ring pointed at lights up too
    const pointed = mark(second.pin);
    mark(second.pin).dispatchEvent(new PointerEvent("pointerleave"));
    await frame();
    expect(scope().hovered).toBeNull();
    expect(mark(second.pin)).toBe(pointed);  // Drawn once: a ring rebuilt under the pointer would lose it
    expect(pointed.classList.contains("lit")).toBe(false);
    // The lane under the pointer, on the trace itself.
    const canvas = document.querySelector("#instruments canvas");
    const bounds = canvas.getBoundingClientRect();
    canvas.dispatchEvent(new PointerEvent("pointermove", {clientX: bounds.left + 200, clientY: bounds.top + 20, bubbles: true}));
    await frame();
    expect(scope().hovered).toBe(first.pin);
    expect(mark(first.pin).classList.contains("lit")).toBe(true);
    canvas.dispatchEvent(new PointerEvent("pointerleave"));
    await frame();
    expect(mark(first.pin).classList.contains("lit")).toBe(false);
  });

  it("adds a pin to the channels with Alt-click on its leg, and leaves a plain click to force its level", async () => {
    const frame = () => new Promise((resolve) => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    const leg = (label) => document.querySelector(`#breadboard .bb-leg[data-pin="${sf().state.pins.find((pin) => pin.label === label).name}"]`);
    const labels = () => scope().channels().map((channel) => sf().state.pins.find((pin) => pin.name === channel.pin).label);
    expect(labels().sort()).toEqual(["D13", "D6"]);
    leg("D2").dispatchEvent(new MouseEvent("click", {altKey: true, bubbles: true}));
    await frame();
    expect(labels().sort()).toEqual(["D13", "D2", "D6"]);
    expect(scope().view.auto).toBe(false);
    expect(leg("D2").dataset.forced || "").toBe("");  // The level of the pin was not forced
    leg("D2").dispatchEvent(new MouseEvent("click", {altKey: true, bubbles: true}));
    await frame();
    expect(labels().sort()).toEqual(["D13", "D6"]);
  });

  it("exports the capture as a VCD file with one time unit per clock cycle", () => {
    const d13 = sf().state.pins.findIndex((pin) => pin.label === "D13");
    const text = scope().vcd([d13]);
    expect(text).toContain("$timescale 62500 ps $end");
    expect(text).toContain("$var wire 1 ! D13 $end");
    const changes = text.split("\n").filter((line) => line === "0!" || line === "1!");
    const {t, s} = scope().samples("D13");
    expect(changes.length).toBe(t.filter((time, i) => i === 0 || s[i] !== s[i - 1]).length);
    // Times are clock cycles: the first fall of D13 is the recorded edge, to the cycle.
    const fall = Math.round(t[s.findIndex((state, i) => i > 0 && state === 0 && s[i - 1] === 1)] * sf().state.clockHz);
    expect(fall).toBeGreaterThan(8000000);
    expect(text).toContain(`\n#${fall}\n0!\n`);
  });

  it("restarts the capture with the firmware", async () => {
    await sf().reset();
    await scope().sync();
    const {t} = scope().samples("D13");
    expect(t.length).toBeLessThan(4);
    expect(t.every((time) => time < 0.01)).toBe(true);
  });
});
