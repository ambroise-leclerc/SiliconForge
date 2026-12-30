// The Pins view and the lamp of the LED of the board, which a frame of the emulation is given to (ui/siliconforge.js,
// `consumers`). Taken out of the root of the page (#310): each draws what it is given, and asks the page for what it
// cannot do itself.

/**
 * The list of the pins of the chip, digital and analog (the Pins view): a row per pin, with its mode, its level and,
 * for an analog pin, a slider that drives it. `forced` holds the pins the person drives (name -> 0 or 1), `cycle(name)`
 * drives an input in turn high, low, then releases it, and `setVoltage(name, volts)` gives a voltage to an analog pin.
 * A frame is read for every pin and written in the page only where it differs from what the row shows (#309).
 */
export const createPinsView = ({forced, cycle, setVoltage}) => {
  const $ = (id) => document.getElementById(id);
  const pinRows = new Map();  // Name of a pin -> its row of the Pins view, and what it shows

  function pinElement(pin, analog) {
    const element = document.createElement("div");
    element.className = "pin";
    element.dataset.pin = pin.name;
    for (const [kind, text] of [["label", pin.label || pin.name], ["port", pin.name], ["mode", ""], ["level", ""]]) {
      const span = document.createElement("span"); span.className = kind; span.textContent = text; element.append(span);
    }
    element.title = "Click to drive this input";
    element.addEventListener("click", (event) => {
      if (event.target.tagName === "INPUT") return;
      cycle(pin.name);
    });
    if (analog) {
      const slider = document.createElement("input");
      slider.type = "range";
      slider.min = 0;
      slider.max = 5;
      slider.step = 0.01;
      slider.value = 0;
      slider.title = "Analog voltage";
      slider.addEventListener("input", () => {
        delete pinRows.get(pin.name)?.shown.volts;  // The hand moved it: the next frame says where the pin is
        forced.delete(pin.name);
        setVoltage(pin.name, Number(slider.value));
        slider.title = `${Number(slider.value).toFixed(2)} V`;
      });
      element.append(slider);
    }
    return element;
  }

  /** Draws a frame: the rows are made for the pins of the chip when the lists are empty, then written where they differ. */
  function render(pins) {
    const digital = $("digital");
    const analog = $("analog");
    if (!digital.childElementCount) {
      const analogLabel = (pin) => /^A\d+$/.test(pin.label);
      const labels = new Intl.Collator(undefined, {numeric: true});
      const order = (a, b) => labels.compare(a.label || a.name, b.label || b.name);
      pinRows.clear();
      const add = (list, analogPin) => (p) => {
        const element = pinElement(p, analogPin);
        list.append(element);
        pinRows.set(p.name, {element, mode: element.querySelector(".mode"), slider: element.querySelector("input[type=range]"), shown: {}});
      };
      pins.filter((p) => !analogLabel(p)).sort(order).forEach(add(digital, false));
      pins.filter(analogLabel).sort(order).forEach(add(analog, true));
    }
    // A frame is read for every pin, and written in the page only where it differs from what the row shows (#309): a
    // frame in which a pin did not move costs it a few comparisons, shown or not.
    for (const pin of pins) {
      const row = pinRows.get(pin.name);
      if (!row) continue;
      const {element, shown} = row;
      const pwm = pin.output && pin.edges >= 2;  // Several edges in one frame: show the average level
      const set = (name, value, write) => { if (shown[name] !== value) { shown[name] = value; write(value); } };
      set("state", pin.state, (value) => { element.dataset.state = value; });
      set("output", pin.output, (value) => { element.dataset.output = value; });
      set("pwm", pwm, (value) => { element.dataset.pwm = value; });
      set("duty", `${(pin.duty * 100).toFixed(1)}%`, (value) => element.style.setProperty("--duty", value));
      set("forced", forced.has(pin.name) ? (forced.get(pin.name) ? "high" : "low") : "", (value) => { element.dataset.forced = value; });
      // The slider follows the pin, except under the hand that moves it: what it then misses is given once it is let go.
      if (row.slider && document.activeElement !== row.slider && !pin.output)
        set("volts", pin.volts, (value) => { row.slider.value = value; row.slider.title = `${value.toFixed(2)} V`; });
      set("mode", pin.output ? (pwm ? `OUT ${Math.round(pin.duty * 100)}%` : "OUT") : pin.pullUp ? "IN pull-up" : "IN", (value) => { row.mode.textContent = value; });
    }
  }

  /** Forgets the rows: the chip is another one, whose pins the next frame gives. */
  function reset() {
    $("digital").replaceChildren();
    $("analog").replaceChildren();
    pinRows.clear();
  }

  return {render, reset};
};

/**
 * The lamp of the LED the boards of the chip carry (#315): the description of the chip says the port it is on and its
 * name (`led` of sf.chip), and the lamp says the pin as the board labels it. A chip that names none has no lamp.
 */
export const createBoardLed = () => {
  const $ = (id) => document.getElementById(id);
  let boardLed = null;  // {port, name} of the chip shown

  /** Lights the lamp as the pin of the LED is driven, when the chip shown has one (show). */
  function render(pins) {
    const led = boardLed && pins.find((pin) => pin.name === boardLed.port);
    if (led) $("led-l").querySelector(".lamp").style.setProperty("--level", led.output ? led.duty : 0);
  }

  /** Names the lamp for the chip shown, or takes it away when the chip has no LED. */
  function show(chip) {
    const led = chip?.led && typeof chip.led.port === "string" ? chip.led : null;
    boardLed = led;
    const lamp = $("led-l");
    lamp.toggleAttribute("data-absent", !led);
    lamp.querySelector(".lamp").style.setProperty("--level", 0);
    if (!led) return;
    const pin = (chip.pins ?? []).find((candidate) => candidate.port === led.port);
    lamp.querySelector("[data-led=name]").textContent = led.name;
    lamp.querySelector("small").textContent = pin?.label || led.port;
  }

  return {show, render};
};
