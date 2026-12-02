// The target chosen in a session is saved with it and comes back with its pinout (#102). Started with --max-sessions 1
// and --grace 1, like sessions-restore.spec.js: a first session loads the ATtiny424 example, a second one the ATmega2560
// example, which only opens once the first stopped and saved its state. Each session is then opened again from its
// directory: its chip, its pinout and the circuit of its example come back, and its firmware toggles the pin of its LED.
// The window goes from page to page, and the specs start again in each: sessionStorage tells them where they are.
jasmine.getEnv().configure({random: false});

describe("The target of a session opened again", () => {
  const sf = () => window.siliconForge;
  const sessionPath = /^\/s\/[a-z2-7]{26}\/$/;
  const key = "siliconforge.sessions-targets.spec";
  const memory = JSON.parse(sessionStorage.getItem(key) ?? "{}");
  const remember = (next) => sessionStorage.setItem(key, JSON.stringify(next));
  const until = async (condition) => {
    while (!condition()) await new Promise((resolve) => setTimeout(resolve, 20));
  };
  const leaveFor = (url) => new Promise(() => location.replace(url));
  const targets = {
    tiny: {example: "attiny424_tca", mcu: "ATtiny424", circuit: "attiny424-demo", legs: 14, pin: "PA7"},
    mega: {example: "atmega2560_far", mcu: "ATmega2560", circuit: "atmega2560-demo", legs: 100, points: 82, pin: "PE4"},
  };

  beforeAll(async () => {
    await webFront.ready;
    await until(() => sf().mode && sf().state && sf().session);
  });

  const choose = (target) => async () => {
    expect(location.pathname).toMatch(sessionPath);
    expect(sf().session.origin).toBe("new");
    await sf().loadExample(target.example);
    await sf().waitFor((state) => state.mcu === target.mcu && state.running && state.firmware === `${target.example}.hex`, 10000);
  };

  const findBack = (target) => async () => {
    expect(sf().session.origin).toBe("disk");
    expect(sf().session.warnings).toEqual([]);
    await sf().waitFor((state) => state.mcu === target.mcu && state.firmware === `${target.example}.hex`, 10000);
    expect((await sf().circuit()).id).toBe(target.circuit);
    // The ATmega2560 is on a board of its own (#130): its name is on the board, and its connectors are the points that light.
    await until(() => (target.points ? document.querySelector("#breadboard .mega-chip-name")?.textContent === "ATMEGA2560"
                       : document.querySelector("#breadboard .bb-chip-name")?.textContent === target.mcu.toLowerCase()));
    expect(document.querySelectorAll("#breadboard .bb-leg").length).toBe(target.points ?? target.legs);
    expect(document.querySelectorAll("#pinout .po-leg").length).toBe(target.legs);
    expect(document.querySelector(`#pinout .po-io[data-pin="${target.pin}"]`)).not.toBeNull();
    // The firmware starts again from a reset and its timer interrupt toggles the pin of the LED.
    await sf().waitFor((state) => (state.pins.find((pin) => pin.name === target.pin)?.edges ?? 0) >= 2, 10000);
  };

  if (!memory.phase) {
    it("chooses the ATtiny424 in a first session", async () => {
      await choose(targets.tiny)();
      remember({phase: "second", tiny: location.pathname});
      await leaveFor("/new/");
    }, 30000);
  } else if (memory.phase === "second") {
    it("chooses the ATmega2560 in a second session", async () => {
      expect(location.pathname).not.toBe(memory.tiny);
      await choose(targets.mega)();
      remember({...memory, phase: "tiny", mega: location.pathname});
      await leaveFor(memory.tiny);
    }, 30000);
  } else if (memory.phase === "tiny") {
    it("finds the ATtiny424, its pinout and its signal in the first session", async () => {
      expect(location.pathname).toBe(memory.tiny);
      await findBack(targets.tiny)();
      remember({...memory, phase: "mega"});
      await leaveFor(memory.mega);
    }, 30000);
  } else if (memory.phase === "mega") {
    it("finds the ATmega2560, its pinout and its signal in the second session", async () => {
      expect(location.pathname).toBe(memory.mega);
      await findBack(targets.mega)();
      sessionStorage.removeItem(key);
    }, 30000);
  }
});
