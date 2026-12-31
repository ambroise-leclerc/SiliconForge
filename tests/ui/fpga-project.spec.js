// An FPGA project in the window (#337, ADR 0014 and 0015): the FPGA is an environment of the New card, its chips sit on an
// adapter of their package, a design is loaded in place of a firmware, and an example blinks a LED of the circuit.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 30000;

describe("An FPGA project in the window", () => {
  const sf = () => window.siliconForge;
  const $ = (id) => document.getElementById(id);
  const call = (name, ...args) => webFront.cppFunction(name)(...args);
  const {until} = specSupport;
  const card = () => document.querySelector(".sf-card");
  const radios = (name) => [...card().querySelectorAll(`input[name=${name}]`)];
  const tileOf = (radio) => radio.closest("label");
  const support = (board) => card().querySelector(`input[name=support][value="board:${board}"]`);
  const {refusal} = specSupport;
  /** Gives the input of the firmware files, as the chooser would. */
  const choose = (files) => {
    const transfer = new DataTransfer();
    for (const [name, text] of files) transfer.items.add(new File([text], name));
    $("firmware-file").files = transfer.files;
    $("firmware-file").dispatchEvent(new Event("change", {bubbles: true}));
  };
  // out = NOT in, as Yosys writes it; placed on two pins of the QFN48.
  const inverter = JSON.stringify({modules: {inverter: {attributes: {top: "00000000000000000000000000000001"},
    ports: {in: {direction: "input", bits: [2]}, out: {direction: "output", bits: [3]}},
    cells: {not: {type: "$not", parameters: {A_SIGNED: "0", A_WIDTH: "1", Y_WIDTH: "1"}, connections: {A: [2], Y: [3]}}}, netnames: {}}}});
  const placement = "IO_LOC \"in\" 13;\nIO_LOC \"out\" 14;\n";

  const errors = [];
  const onError = (event) => errors.push(event.message ?? String(event.reason));
  beforeAll(async () => {
    window.addEventListener("error", onError);
    window.addEventListener("unhandledrejection", onError);
    await webFront.ready;
    await sf().waitFor((state) => state.mcu === "ATmega328P", 20000);
  }, 40000);
  afterAll(() => {
    window.removeEventListener("error", onError);
    window.removeEventListener("unhandledrejection", onError);
  });

  it("offers the FPGA as an environment of the New card, with its chips", async () => {
    $("circuit-new").click();
    await until(() => card()?.querySelector("input[name=chip]"), "the New card");
    const fpga = radios("environment").find((radio) => radio.value === "fpga");
    expect(fpga.disabled).toBe(false);
    fpga.click();
    // The chips shown are those of the environment, and the first one is chosen.
    const shown = radios("chip").filter((radio) => !tileOf(radio).hidden).map((radio) => radio.value);
    expect(shown).toEqual(["gw1nr-9", "gw1nsr-4c"]);
    expect(card().querySelector(".sf-choices-chip legend").textContent).toBe("FPGA");
    expect(card().querySelector(".sf-choice-about").textContent).toMatch(/design/);
    expect(radios("chip").find((radio) => radio.checked).value).toBe("gw1nr-9");
    expect(tileOf(radios("chip").find((radio) => radio.value === "gw1nsr-4c")).textContent).toContain("QFN48P · 48 pins");
    // Its support is its board, the Tang Nano 9K, before the adapter of its package (#343); that adapter is 44 columns
    // long, and asks for the long board.
    await until(() => support("tang-nano-9k")?.checked, "the Tang Nano 9K");
    expect(support("breakout-qfn88")).not.toBeNull();
    expect(radios("board-length").find((radio) => radio.checked).value).toBe("60");
    // The GW1NSR-4C comes on a board of its own, the Tang Nano 4K, which is chosen before the adapter of its package (#343).
    radios("chip").find((radio) => radio.value === "gw1nsr-4c").click();
    await until(() => support("tang-nano-4k")?.checked, "the Tang Nano 4K");
    expect(tileOf(support("tang-nano-4k")).textContent).toContain("Tang Nano 4K");
    expect(support("breakout-qfn48")).not.toBeNull();
    await Promise.all(card().getAnimations().map((animation) => animation.finished.catch(() => {})));
    if (window.webFrontCapture) await webFrontCapture.screenshot("new-card-fpga");
    // Back to the microcontrollers: its chips again, and one of them chosen.
    radios("environment").find((radio) => radio.value === "mcu").click();
    expect(radios("chip").filter((radio) => !tileOf(radio).hidden).map((radio) => radio.value)).toContain("atmega328p");
    expect(["atmega328p", "atmega2560", "attiny424"]).toContain(radios("chip").find((radio) => radio.checked).value);
    radios("environment").find((radio) => radio.value === "fpga").click();
    radios("chip").find((radio) => radio.value === "gw1nsr-4c").click();
    await until(() => support("tang-nano-4k")?.checked, "the Tang Nano 4K again");
  });

  it("creates the circuit of an FPGA: the chip on its adapter, no design yet", async () => {
    // The adapter is chosen instead of the board. The supports are filled again after each change of chip: the choice
    // is made once they have settled, and checked to have stayed.
    await until(async () => {
      if (!support("breakout-qfn48")?.checked) support("breakout-qfn48")?.click();
      await new Promise((resolve) => setTimeout(resolve, 250));
      return support("breakout-qfn48")?.checked;
    }, "the adapter chosen");
    card().querySelector("input[name=name]").value = "My FPGA";
    card().querySelector("button[type=submit]").click();
    await sf().waitFor((state) => state.mcu === "GW1NSR-4C", 20000);
    await until(() => !card(), "the card closed");
    const circuit = await sf().circuit();
    expect(circuit.name).toBe("My FPGA");
    expect(circuit.chip.board).toBe("breakout-qfn48");
    // The clock of its reference board, the crystal of a Tang Nano 4K, is in the circuit: there to read, and to change.
    expect(JSON.parse(await call("sf.circuit.text")).chip.oscillators).toEqual([{pin: 45, hz: 27000000}]);
    const state = sf().state;
    expect(state.environment).toBe("fpga");
    expect(state.processor).toBe(false);
    expect(state.design).toBeNull();
    expect(state.pins.length).toBe(39);
    await until(() => document.querySelector("#breadboard svg.breadboard .bb-board-pcb") !== null, "the adapter drawn");
    // The place of the firmware is the place of the design, and there is nothing to step.
    await until(() => $("firmware").textContent === "no design", "the design named in the bar");
    expect($("chip").textContent).toBe("GW1NSR-4C");  // No frequency: its clock is that of its board
    expect($("firmware-file").accept).toBe(".json,.cst");
    expect($("firmware-file").multiple).toBe(true);
    expect($("firmware-file").parentElement.textContent.trim()).toBe("Load design…");
    expect($("step").disabled).toBe(true);
    // The chip is fed with 3.3 V: the state says so, and the supply rail of its board carries it (#304).
    expect(sf().state.supplyVoltage).toBe(3.3);
    expect(sf().circuitEditor.net("T+5").label).toBe("3.3 V");
    // Nor a serial port of its own, nor the LEDs of an Arduino board: the monitor and the lamps are not shown.
    expect(getComputedStyle(document.querySelector(".panel.serial")).display).toBe("none");
    expect(getComputedStyle(document.querySelector(".leds")).display).toBe("none");
  });

  it("loads a design from its two files, and says what does not fit", async () => {
    choose([["inverter.json", inverter], ["pins.cst", placement]]);
    await sf().waitFor((state) => state.design?.top === "inverter", 10000);
    expect(sf().state.firmware).toBe("inverter.json");
    expect(sf().state.design).toEqual(jasmine.objectContaining({top: "inverter", cells: 1, registers: 0, ports: 2, settled: true}));
    // The design drives its pin: NOT of an input left floating is high.
    await sf().waitFor((state) => state.pins.find((pin) => pin.name === "IOB4B")?.output === true, 10000);
    expect(sf().state.pins.find((pin) => pin.name === "IOB4B").state).toBe(1);
    await call("sf.pause");

    // One file is not a design: the page says what is missing, and the design in use stays.
    choose([["inverter.json", inverter]]);
    await until(() => /chosen together/.test(document.body.textContent), "what a design is made of");
    expect(sf().state.design.top).toBe("inverter");
    // The two files again: the message goes.
    choose([["pins.cst", placement], ["inverter.json", inverter]]);  // In either order
    await until(() => !/chosen together/.test(document.body.textContent), "the message gone");
    await call("sf.pause");
    // What the bridge refuses says where: a constraint on a port the design does not have, at its line.
    const unknownPort = await refusal(sf().loadDesign("inverter.json", inverter, "IO_LOC \"in\" 13;\nIO_LOC \"nothing\" 14;\n"));
    expect(unknownPort.code).toBe("siliconforge.invalidDesign");
    expect(unknownPort.message).toMatch(/^constraints\/2: /);
    const broken = await refusal(sf().loadDesign("broken.json", "{}", placement));
    expect(broken.code).toBe("siliconforge.invalidDesign");
    expect(broken.message).toMatch(/^netlist\/modules: /);
    expect(sf().state.design.top).toBe("inverter");
  });

  it("creates the circuit of a Tang Nano 4K: the board beside a breadboard, its LED and its keys alive", async () => {
    $("circuit-new").click();
    await until(() => card()?.querySelector("input[name=chip]"), "the New card");
    radios("environment").find((radio) => radio.value === "fpga").click();
    radios("chip").find((radio) => radio.value === "gw1nsr-4c").click();
    await until(() => support("tang-nano-4k")?.checked, "the Tang Nano 4K");
    card().querySelector("input[name=name]").value = "My Tang Nano";
    card().querySelector("button[type=submit]").click();
    await until(() => !card(), "the card closed");
    await until(async () => (await sf().circuit()).name === "My Tang Nano", "the circuit");
    const text = JSON.parse(await call("sf.circuit.text"));
    expect(text.chip).toEqual({mcu: "gw1nsr-4c", board: "tang-nano-4k", oscillators: [{pin: 45, hz: 27000000}]});
    expect(text.board).toEqual(jasmine.objectContaining({layout: "half"}));
    const board = () => document.querySelector('#breadboard .bb-chip-board[data-board="tang-nano-4k"]');
    await until(() => board()?.querySelector(".tang-pcb"), "the board drawn");
    expect(board().querySelectorAll(".tang-pad").length).toBe(44);
    // The board lies above the breadboard: the view has grown to show it whole, though no part was drawn after it.
    const within = () => {
      const pcb = board().querySelector(".tang-pcb").getBoundingClientRect(), view = $("breadboard").getBoundingClientRect();
      return pcb.height > 20 && pcb.top >= view.top && pcb.bottom <= view.bottom && pcb.left >= view.left && pcb.right <= view.right;
    };
    await until(within, "the board in the view");
    // The help of an empty circuit is below the board, not over it.
    const help = document.querySelector(".ce-starter-help").getBoundingClientRect();
    expect(help.top).toBeGreaterThanOrEqual(board().querySelector(".tang-pcb").getBoundingClientRect().bottom);
    // Its 3V3 is the supply rail of the circuit, at the voltage of the chip.
    expect(sf().state.supplyVoltage).toBe(3.3);
    expect(sf().circuitEditor.net("T+5").label).toBe("3.3 V");
    // out = NOT in, with the key S2 (pin 15) as the input and the LED (pin 10) as the output: the key held lights the LED.
    await sf().loadDesign("inverter.json", inverter, "IO_LOC \"in\" 15;\nIO_LOC \"out\" 10;\n");
    await sf().waitFor((state) => state.design?.top === "inverter", 10000);
    await call("sf.run");
    await sf().waitFor((state) => state.running, 10000);
    await until(() => sf().component("board:s2") && (sf().component("board:led")?.brightness ?? 1) < 0.05, "the LED dark, the key released");
    expect(sf().state.pins.find((pin) => pin.name === "IOB5A").state).toBe(1);  // Held high by the pull-up of the board
    const key = board().querySelector('.tang-key[data-part="board:s2"]');
    expect(key.getAttribute("aria-label")).toBe("Key S2 of the board, on pin 15");
    key.dispatchEvent(new PointerEvent("pointerdown", {bubbles: true, pointerId: 1, button: 0}));
    await until(() => (sf().component("board:led")?.brightness ?? 0) > 0.5, "the LED lit under the key");
    expect(key.getAttribute("aria-pressed")).toBe("true");
    await until(() => board().querySelector(".mega-led.on"), "the LED of the board drawn lit");
    if (window.webFrontCapture) await webFrontCapture.screenshot("tang-nano-4k");
    key.dispatchEvent(new PointerEvent("pointerup", {bubbles: true, pointerId: 1, button: 0}));
    await until(() => (sf().component("board:led")?.brightness ?? 1) < 0.05, "the LED dark again");
    expect(key.getAttribute("aria-pressed")).toBe("false");
    // The other key, with the keyboard: it is another pin, the LED does not follow it.
    const other = board().querySelector('.tang-key[data-part="board:s1"]');
    other.focus();
    other.dispatchEvent(new KeyboardEvent("keydown", {key: " ", bubbles: true}));
    await until(() => sf().component("board:s1")?.pressed, "S1 held");
    expect(sf().component("board:led").brightness).toBeLessThan(0.05);
    other.dispatchEvent(new KeyboardEvent("keyup", {key: " ", bubbles: true}));
    await until(() => !sf().component("board:s1")?.pressed, "S1 released");
    await call("sf.pause");
    expect(errors).toEqual([]);
  });

  it("lays a Tang Nano 9K beside a breadboard: its LEDs are lit by a low pin", async () => {
    await call("sf.circuit.create", JSON.stringify({name: "My Tang Nano 9K", mcu: "gw1nr-9", board: "tang-nano-9k"}));
    await sf().waitFor((state) => state.mcu === "GW1NR-9", 20000);
    const text = JSON.parse(await call("sf.circuit.text"));
    expect(text.chip).toEqual({mcu: "gw1nr-9", board: "tang-nano-9k", oscillators: [{pin: 52, hz: 27000000}]});
    const board = () => document.querySelector('#breadboard .bb-chip-board[data-board="tang-nano-9k"]');
    await until(() => board()?.querySelector(".tang-pcb"), "the board drawn");
    expect(board().querySelectorAll(".tang-pad").length).toBe(48);
    expect(board().querySelectorAll(".mega-led").length).toBe(6);
    // out = NOT in, with the key S2 (pin 3) as the input and the LED 1 (pin 10) as the output. The key released reads
    // high, the pin 10 is low, and the LED, whose anode is on the 1.8 V of the board, is lit.
    await sf().loadDesign("inverter.json", inverter, "IO_LOC \"in\" 3;\nIO_LOC \"out\" 10;\n");
    await sf().waitFor((state) => state.design?.top === "inverter", 10000);
    await call("sf.run");
    await until(() => (sf().component("board:led1")?.brightness ?? 0) > 0.5, "the LED 1 lit by a low pin");
    expect(sf().state.pins.find((pin) => pin.name === "IOL15A").state).toBe(0);
    expect(sf().component("board:led2").brightness).toBeLessThan(0.05);  // No port drives its pin
    await until(() => board().querySelector('.mega-led.on[data-part="board:led1"]'), "the LED 1 drawn lit");
    if (window.webFrontCapture) await webFrontCapture.screenshot("tang-nano-9k");
    // The key held: the pin 10 goes high, to the 1.8 V of its bank, and the LED goes dark.
    const key = board().querySelector('.tang-key[data-part="board:s2"]');
    expect(key.getAttribute("aria-label")).toBe("Key S2 of the board, on pin 3");
    key.dispatchEvent(new PointerEvent("pointerdown", {bubbles: true, pointerId: 1, button: 0}));
    await until(() => (sf().component("board:led1")?.brightness ?? 1) < 0.05, "the LED 1 dark under the key");
    key.dispatchEvent(new PointerEvent("pointerup", {bubbles: true, pointerId: 1, button: 0}));
    await until(() => (sf().component("board:led1")?.brightness ?? 0) > 0.5, "the LED 1 lit again");
    await call("sf.pause");
    expect(errors).toEqual([]);
  });

  it("opens the example written in VHDL: the netlist GHDL made of it blinks the LED as the Verilog one does", async () => {
    const example = (await sf().examples()).find((entry) => entry.id === "fpga_blink_vhdl");
    expect(example).toEqual(jasmine.objectContaining({environment: "fpga", circuit: "fpga-blink"}));
    await sf().loadExample("fpga_blink_vhdl");
    await sf().waitFor((state) => state.mcu === "GW1NSR-4C" && state.design?.top === "blink" && state.running, 20000);
    // The same design, whatever the language it was written in: a counter of 24 bits and its adder.
    expect(sf().state.design).toEqual(jasmine.objectContaining({cells: 2, registers: 24, memoryBits: 0, settled: true}));
    expect(JSON.parse(await call("sf.design.signals")).signals.filter((signal) => !signal.hidden).map((signal) => signal.name).sort())
      .toEqual(["clk", "counter", "key", "led"]);
    await until(() => (sf().component("led")?.brightness ?? 0) > 0.5 && (sf().component("board:led")?.brightness ?? 0) > 0.5, "the LEDs on", 20000);
    await until(() => (sf().component("led")?.brightness ?? 1) < 0.1, "the LEDs off", 20000);
    await call("sf.pause");
    expect(errors).toEqual([]);
  });

  it("opens the FPGA example: a LED of the circuit blinks, and its key holds it off", async () => {
    const examples = await sf().examples();
    const example = examples.find((entry) => entry.id === "fpga_blink");
    expect(example).toEqual(jasmine.objectContaining({environment: "fpga", circuit: "fpga-blink"}));
    expect(examples.find((entry) => entry.id === "blink").environment).toBe("mcu");
    await sf().loadExample("fpga_blink");
    await sf().waitFor((state) => state.mcu === "GW1NSR-4C" && state.design?.top === "blink" && state.running, 20000);
    expect(sf().state.firmware).toBe("blink.json");
    expect(sf().state.design).toEqual(jasmine.objectContaining({cells: 2, registers: 24, memoryBits: 0, settled: true}));
    const circuit = await sf().circuit();
    expect(circuit.name).toBe("FPGA blink");
    // The chip is on its board, the Tang Nano 4K (#343), beside a breadboard.
    expect(circuit.chip).toEqual(jasmine.objectContaining({mcu: "gw1nsr-4c", board: "tang-nano-4k"}));
    expect(JSON.parse(await call("sf.circuit.text")).chip.oscillators).toEqual([{pin: 45, hz: 27000000}]);
    // The LED of the board (pin 10) and the one of the breadboard, wired from the same pin, go on and off together:
    // 0.62 s of the board a period.
    await until(() => (sf().component("led")?.brightness ?? 0) > 0.5 && (sf().component("board:led")?.brightness ?? 0) > 0.5, "the LEDs on", 20000);
    // The circuit has no issue: the pull-down of the board on the pin 10 does not make the LED look turned round.
    expect(sf().circuitEditor.diagnostics.diagnostics).toEqual([]);
    if (window.webFrontCapture) await webFrontCapture.screenshot("fpga-blink");
    // The inspector of the chip adds its currents up by I/O bank (#304): the pin 10 that lights the LEDs is of the bank 0.
    sf().circuitEditor.select([":chip"]);
    const currents = () => sf().circuitEditor.inspector.element.querySelector(".ins-currents")?.textContent ?? "";
    await until(() => currents().includes("Bank 0"), () => `the current of the bank, got ${currents()}`, 20000);
    expect(currents()).not.toContain("Port ");
    sf().circuitEditor.select([]);
    await until(() => (sf().component("led")?.brightness ?? 1) < 0.1 && (sf().component("board:led")?.brightness ?? 1) < 0.1, "the LEDs off", 20000);
    expect(sf().state.pins.find((pin) => pin.name === "IOT7A").output).toBe(true);
    // The key S2 of the board pulls the pin 15 low: the counter is held at zero, and the LEDs stay off.
    await sf().setComponent("board:s2", "pressed", 1);
    await new Promise((resolve) => setTimeout(resolve, 600));
    const held = sf().state.cycles;
    await sf().waitFor((state) => state.cycles > held + 54000000 * 0.7, 30000);  // More than a period of the LED
    expect(sf().component("led").brightness).toBeLessThan(0.1);
    expect(sf().component("board:led").brightness).toBeLessThan(0.1);
    await sf().setComponent("board:s2", "pressed", 0);
    await until(() => (sf().component("led")?.brightness ?? 0) > 0.5, "the LED on again", 20000);
    await call("sf.pause");
    expect(errors).toEqual([]);
  });

  it("opens the blinker on the other board: a Tang Nano 9K, whose LED is lit by a low pin", async () => {
    await sf().loadExample("fpga_blink_9k");
    await sf().waitFor((state) => state.mcu === "GW1NR-9" && state.design?.top === "blink" && state.running, 20000);
    const circuit = await sf().circuit();
    expect(circuit.name).toBe("FPGA blink 9K");
    expect(circuit.chip).toEqual(jasmine.objectContaining({mcu: "gw1nr-9", board: "tang-nano-9k"}));
    expect(JSON.parse(await call("sf.circuit.text")).chip.oscillators).toEqual([{pin: 52, hz: 27000000}]);
    expect(sf().state.pins.length).toBe(71);
    expect(sf().state.supplyVoltage).toBe(3.3);
    // The same netlist, placed by other constraints: the LED 1 of the board (pin 10) blinks. It is lit while its pin is
    // low: at the start, and again each time the top bit of the counter falls.
    const led = () => sf().component("board:led1")?.brightness ?? -1;
    const pin = () => sf().state.pins.find((entry) => entry.name === "IOL15A");
    await until(() => led() > 0.5 && pin().state === 0, "the LED lit by a low pin", 20000);
    if (window.webFrontCapture) await webFrontCapture.screenshot("fpga-blink-9k");
    await until(() => led() >= 0 && led() < 0.1 && pin().state === 1, "the LED dark under a high pin", 20000);
    expect(pin().output).toBe(true);
    // The key S2 (pin 3) holds the counter at zero: the pin stays low, and the LED stays lit.
    await sf().setComponent("board:s2", "pressed", 1);
    await until(() => led() > 0.5, "the LED lit under the key", 20000);
    const held = sf().state.cycles;
    await sf().waitFor((state) => state.cycles > held + 54000000 * 0.7, 30000);  // More than a period of the LED
    expect(led()).toBeGreaterThan(0.5);
    expect(pin().state).toBe(0);
    await sf().setComponent("board:s2", "pressed", 0);
    await call("sf.pause");
  });

  it("opens the counter: the six LEDs of a Tang Nano 9K count in binary, and its keys reset and stop the count", async () => {
    await sf().loadExample("fpga_counter_9k");
    await sf().waitFor((state) => state.mcu === "GW1NR-9" && state.design?.top === "counter" && state.running, 20000);
    expect((await sf().circuit()).name).toBe("FPGA counter 9K");
    expect(sf().state.design).toEqual(jasmine.objectContaining({registers: 29, settled: true}));
    // What the LEDs show, the LED 1 being the bit 0: a LED is lit by a low pin, and a lit LED is a 1. Read on the pins:
    // the brightness of a LED is an average in time.
    const ledPins = ["IOL15A", "IOL16B", "IOL21B", "IOL22B", "IOL25B", "IOL26B"];
    const countOf = (state) => ledPins.reduce((value, name, bit) => value | (state.pins.find((pin) => pin.name === name).state === 0 ? 1 << bit : 0), 0);
    const shown = () => countOf(sf().state);
    const seconds = () => sf().state.cycles / sf().state.clockHz;
    // Four counts a second of the board, from its start: in any frame, the count is the number of quarters of a second
    // gone by (a count comes one cycle before the quarter: 13 499 999 cycles of the 54 MHz time base).
    const first = shown();
    await until(() => shown() === ((first + 2) & 63), "two more counts", 10000);
    const frame = sf().state;
    expect(countOf(frame)).toBe(Math.floor((frame.cycles + 1) / 13500000) & 63);
    // A LED pin driven high is at the 1.8 V of its bank on this board, not at the 3.3 V of the chip (#304).
    const high = frame.pins.find((pin) => ledPins.includes(pin.name) && pin.state === 1);
    expect(high.output).toBe(true);
    expect(high.volts).toBe(1.8);
    expect(frame.supplyVoltage).toBe(3.3);
    // The LEDs of the board follow: one whose pin is low glows.
    const lit = ledPins.findIndex((name) => frame.pins.find((pin) => pin.name === name).state === 0) + 1;
    await until(() => (sf().component(`board:led${lit}`)?.brightness ?? 0) > 0.05, "a LED of the board lit");
    if (window.webFrontCapture) await webFrontCapture.screenshot("fpga-counter-9k");
    // The analyser of the example watches the six pins.
    expect(sf().instruments.channels().map((channel) => channel.pin)).toEqual(ledPins);
    // The key S2 stops the count where it is: half a second of the board later, it has not moved.
    await sf().setComponent("board:s2", "pressed", 1);
    const since = seconds();
    await sf().waitFor((state) => state.cycles / state.clockHz > since + 0.3, 10000);
    const stopped = shown();
    await sf().waitFor((state) => state.cycles / state.clockHz > since + 0.9, 10000);
    expect(shown()).toBe(stopped);
    await sf().setComponent("board:s2", "pressed", 0);
    await until(() => shown() === ((stopped + 1) & 63), "the count going on", 10000);
    // The key S1 puts it back to zero, and holds it there.
    await sf().setComponent("board:s1", "pressed", 1);
    await until(() => shown() === 0, "the count at zero", 10000);
    const reset = seconds();
    await sf().waitFor((state) => state.cycles / state.clockHz > reset + 0.6, 10000);
    expect(shown()).toBe(0);
    await sf().setComponent("board:s1", "pressed", 0);
    await until(() => shown() === 1, "the count from zero again", 10000);
    await call("sf.pause");
    expect(errors).toEqual([]);
  }, 60000);

  it("opens the PWM example: the LED of a Tang Nano 4K breathes, and its key holds the width of the pulse", async () => {
    await sf().loadExample("fpga_pwm");
    await sf().waitFor((state) => state.mcu === "GW1NSR-4C" && state.design?.top === "pwm" && state.running, 20000);
    expect((await sf().circuit()).name).toBe("FPGA PWM");
    expect(sf().state.design).toEqual(jasmine.objectContaining({registers: 24, settled: true}));
    const seconds = () => sf().state.cycles / sf().state.clockHz;
    const duty = () => sf().state.pins.find((pin) => pin.name === "IOT7A").duty;
    /** The lowest and the highest share of the time the pin 10 is high, frame after frame, over `span` seconds of the board. */
    const dutyOver = async (span) => {
      const from = seconds();
      let low = 1, high = 0;
      await until(() => { low = Math.min(low, duty()); high = Math.max(high, duty()); return seconds() > from + span; }, `${span} s of the board`, 20000);
      return {low, high};
    };
    // A breath is 0.62 s: over 0.7 s the pulse has been nearly as narrow and nearly as wide as it gets.
    const breath = await dutyOver(0.7);
    expect(breath.low).toBeLessThan(0.2);
    expect(breath.high).toBeGreaterThan(0.8);
    // The LED of the board and the one of the breadboard glow with it.
    await until(() => (sf().component("board:led")?.brightness ?? 0) > 0.3 && (sf().component("led")?.brightness ?? 0) > 0.3, "the LEDs glowing", 20000);
    if (window.webFrontCapture) await webFrontCapture.screenshot("fpga-pwm");
    // The key S2 holds the width where it is: the share of the time the pin is high no longer moves.
    await sf().setComponent("board:s2", "pressed", 1);
    await dutyOver(0.1);  // The frames in progress end
    const held = await dutyOver(0.4);
    // The share is that of a frame, which holds some 27 pulses (33 ms at 824 Hz): one that is cut at either end moves it
    // by up to 1/27 each way, whatever the width. Beyond that the width moves; it does by more than 0.3 once released.
    expect(held.high - held.low).toBeLessThan(0.1);
    await sf().setComponent("board:s2", "pressed", 0);
    const again = await dutyOver(0.4);
    expect(again.high - again.low).toBeGreaterThan(0.3);
    await call("sf.pause");
    expect(errors).toEqual([]);
  }, 90000);

  it("opens the clocks example: a LED on the PLL, one on the oscillator of the chip, and the section names each clock", async () => {
    await sf().loadExample("fpga_clocks");
    await sf().waitFor((state) => state.mcu === "GW1NSR-4C" && state.design?.top === "clocks" && state.running, 20000);
    await sf().waitFor((state) => state.design.clocks.every((clock) => clock.running), 10000);
    const clocks = sf().state.design.clocks.map(({name, primitive, hz, problem}) => [name, primitive, hz, problem]).sort();
    expect(clocks).toEqual([["osc.OSCOUT", "OSCZ", 1953125, ""], ["pll.CLKOUTD", "PLLVR", 187500, ""]]);
    await until(() => document.getElementById("special").textContent.includes("pll.CLKOUTD 187.5 kHz"), "the clocks in the section");
    expect(document.getElementById("special").textContent).toMatch(/osc\.OSCOUT 1\.9531[23] MHz/);  // Of 1.953125
    // Each LED changes every half second of the board.
    const pin = (state, name) => state.pins.find((entry) => entry.name === name).state;
    for (const name of ["IOT7A", "IOT26A"]) {
      const at = pin(sf().state, name);
      await until(() => pin(sf().state, name) !== at, `${name} changes`, 10000);
    }
    await until(() => (sf().component("led")?.brightness ?? 0) > 0.5 && (sf().component("board:led")?.brightness ?? 0) > 0.5, "both LEDs lit", 10000);
    // The section opened, for the picture of the guide: it names the clocks.
    const toggle = document.querySelector('.side-pane [data-fold="cpu"] .section-toggle');
    if (toggle.getAttribute("aria-expanded") === "false") toggle.click();
    if (window.webFrontCapture) await webFrontCapture.screenshot("fpga-clocks");
    toggle.click();
    await call("sf.pause");
    expect(errors).toEqual([]);
  });

  it("opens the 7-segment example: a display wired to a Tang Nano 4K shows the digits", async () => {
    await sf().loadExample("fpga_segments");
    await sf().waitFor((state) => state.mcu === "GW1NSR-4C" && state.design?.top === "segments" && state.running, 20000);
    expect((await sf().circuit()).name).toBe("FPGA 7-segment counter");
    expect(sf().state.design).toEqual(jasmine.objectContaining({registers: 28, memoryBits: 112, settled: true}));
    // The only thing the circuit says of itself: the decimal point of the display is not wired.
    expect(sf().circuitEditor.diagnostics.diagnostics.map((issue) => [issue.rule, issue.severity, issue.holes])).toEqual([["unconnected-terminal", "info", ["e24"]]]);
    // The segments a to g, as the pins drive them: a segment is lit by a high pin.
    const pins = ["IOT26A", "IOT26B", "IOT20A", "IOT20B", "IOT17A", "IOT11B", "IOT11A"];
    const patterns = [0b0111111, 0b0000110, 0b1011011, 0b1001111, 0b1100110, 0b1101101, 0b1111101, 0b0000111, 0b1111111, 0b1101111];
    const digitOf = (state) => patterns.indexOf(pins.reduce((value, name, bit) => value | (state.pins.find((pin) => pin.name === name).state === 1 ? 1 << bit : 0), 0));
    // A digit every half second of the board, from its start: in any frame, the digit is the number of half seconds
    // gone by, modulo 10 (a digit comes one cycle before the half second).
    const first = digitOf(sf().state);
    expect(first).toBeGreaterThanOrEqual(0);
    await until(() => digitOf(sf().state) === (first + 1) % 10, "the next digit", 10000);
    const frame = sf().state;
    expect(digitOf(frame)).toBe(Math.floor((frame.cycles + 1) / 27000000) % 10);
    // The display of the breadboard follows the pins: a segment whose pin is high glows, one whose pin is low is dark
    // (the brightness is an average in time: read once the digit has been there a while).
    const now = digitOf(frame);
    const since = frame.cycles;
    await sf().waitFor((state) => state.cycles > since + 54000000 * 0.3, 10000);
    if (digitOf(sf().state) === now) {
      const display = sf().component("display");
      "abcdefg".split("").forEach((segment, bit) => {
        const lit = (patterns[now] >> bit) & 1;
        if (lit) expect(display[`${segment}.brightness`]).withContext(segment).toBeGreaterThan(0.3);
      });
    }
    if (window.webFrontCapture) await webFrontCapture.screenshot("fpga-segments");
    // The key S2 holds the digit shown.
    await sf().setComponent("board:s2", "pressed", 1);
    const held = sf().state.cycles;
    await sf().waitFor((state) => state.cycles > held + 54000000 * 0.1, 10000);
    const stopped = digitOf(sf().state);
    await sf().waitFor((state) => state.cycles > held + 54000000 * 0.8, 20000);
    expect(digitOf(sf().state)).toBe(stopped);
    await sf().setComponent("board:s2", "pressed", 0);
    await until(() => digitOf(sf().state) === (stopped + 1) % 10, "the digit after", 10000);
    await call("sf.pause");
    expect(errors).toEqual([]);
  }, 90000);

  it("opens the serial example: the logic analyser reads what the design prints", async () => {
    await sf().loadExample("fpga_hello");
    await sf().waitFor((state) => state.mcu === "GW1NSR-4C" && state.design?.top === "hello" && state.running, 20000);
    expect((await sf().circuit()).name).toBe("FPGA serial hello");
    // A ROM of 14 characters of 8 bits, and the registers of the transmitter.
    expect(sf().state.design).toEqual(jasmine.objectContaining({memoryBits: 112, settled: true}));
    // The first message is on the line 1.3 ms after the start: 8N1, at the rate the design divides its clock to.
    await sf().waitFor((state) => state.cycles / state.clockHz > 0.004, 20000);
    await sf().instruments.sync();
    const decoded = sf().instruments.decodeUart("IOB13A", 0, 0, 0.002);
    expect(decoded.text).toBe("Hello, FPGA!\r\n");
    expect(Math.abs(decoded.baud - 115385)).toBeLessThan(600);
    // The analyser of the example shows the LED and the line, in the order of the pins, and decodes the line.
    expect(sf().instruments.channels().map((channel) => channel.pin)).toEqual(["IOT7A", "IOB13A"]);
    const line = sf().state.pins.findIndex((pin) => pin.name === "IOB13A");
    sf().instruments.set({uart: {source: line, baud: 0}});
    await until(() => sf().instruments.view.uart.source === line, "the line decoded");
    if (window.webFrontCapture) await webFrontCapture.screenshot("fpga-hello");
    sf().instruments.set({uart: {source: -1, baud: 0}});
    await webFront.cppFunction("sf.pause")();
  });

  it("goes back to a microcontroller: a firmware is loaded again where the design was", async () => {
    await sf().loadExample("blink");
    await sf().waitFor((state) => state.mcu === "ATmega328P" && state.processor === true, 20000);
    await until(() => $("firmware-file").accept === ".hex,.ihx,.elf", "the firmware files again");
    expect($("firmware-file").multiple).toBe(false);
    expect($("firmware-file").parentElement.textContent.trim()).toBe("Load firmware…");
    expect($("step").disabled).toBe(false);
    expect(sf().state.supplyVoltage).toBe(5);
    expect(getComputedStyle(document.querySelector(".panel.serial")).display).not.toBe("none");
    expect(getComputedStyle(document.querySelector(".leds")).display).not.toBe("none");
    expect(sf().state.design).toBeUndefined();
    await call("sf.pause");
    expect(errors).toEqual([]);
  });
});
