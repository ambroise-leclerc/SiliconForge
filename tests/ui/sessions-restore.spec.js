// A session of the service survives the end of its emulation (ADR 0012, decision 6, #94): started with --max-sessions 1
// and --grace 1, the spec sets up a first session (an example, a component moved and one turned, a speed, the settings
// of the instruments), then opens a second one, which only opens once the emulation of the first has stopped and saved
// it. Back to the URL of the first, after the second stopped in turn, the session is opened again from its directory:
// the same firmware, circuit, settings and speed, the microcontroller started again from a reset, and the page says so.
// The window goes from page to page, and the specs start again in each: sessionStorage tells them where they are.
jasmine.getEnv().configure({random: false});

describe("A session started again from what it saved", () => {
  const sf = () => window.siliconForge;
  const $ = (id) => document.getElementById(id);
  const sessionPath = /^\/s\/[a-z2-7]{26}\/$/;
  const key = "siliconforge.sessions-restore.spec";
  const memory = JSON.parse(sessionStorage.getItem(key) ?? "{}");
  const remember = (next) => sessionStorage.setItem(key, JSON.stringify(next));
  const until = async (condition) => {
    while (!condition()) await new Promise((resolve) => setTimeout(resolve, 20));
  };
  const leaveFor = (url) => new Promise(() => location.replace(url));
  const component = (plugged, id) => plugged.components.find((entry) => entry.id === id);

  beforeAll(async () => {
    await webFront.ready;
    await until(() => sf().mode && sf().state && sf().session);
  });

  if (!memory.phase) {
    it("is a new session", () => {
      expect(location.pathname).toMatch(sessionPath);
      expect(sf().session.origin).toBe("new");
      expect(sf().session.warnings).toEqual([]);
      expect($("session-restored").hidden).toBe(true);
    });

    it("loads an example, moves and turns its components, slows it down and sets its instruments", async () => {
      await sf().loadExample("demo");
      await sf().waitFor((state) => state.running && state.firmware === "demo.hex");
      await sf().moveComponent("r-d13", {b: "h21"});
      await sf().setComponent("pot-a0", "position", 0.25);
      await sf().setSpeed(0.5);
      sf().instruments.set({mode: "scope", span: 0.004, auto: false, channels: [sf().state.pins.indexOf(sf().pin("D6"))]});
      await sf().saveSettings();
      await sf().waitFor((state) => state.speed === 0.5 && Math.abs(state.components["pot-a0"].position - 0.25) < 1e-9);
      remember({phase: "other", first: location.pathname});
      await leaveFor("/new/");
    });
  } else if (memory.phase === "other") {
    it("opens another session once the first one stopped", async () => {
      expect(location.pathname).not.toBe(memory.first);
      expect(sf().session.origin).toBe("new");
      remember({...memory, phase: "back"});
      await leaveFor(memory.first);
    });
  } else if (memory.phase === "back") {
    it("opens the first session again from its directory, and says so", () => {
      expect(location.pathname).toBe(memory.first);
      expect(sf().session.origin).toBe("disk");
      expect(sf().session.warnings).toEqual([]);
      expect($("session-restored").hidden).toBe(false);
      expect($("session-restored-message").textContent).toContain("started again from a reset");
    });

    it("finds the firmware, the speed and the components as they were left", async () => {
      const state = await sf().waitFor((s) => s.running && s.firmware === "demo.hex");
      expect(state.speed).toBe(0.5);
      expect($("speed").value).toBe("0.5");
      expect(state.components["pot-a0"].position).toBeCloseTo(0.25, 9);
      const plugged = await sf().circuit();
      expect(plugged.id).toBe("arduino-demo");
      expect(component(plugged, "r-d13").at).toEqual({a: "h15", b: "h21"});
    });

    it("finds the settings of the instruments", () => {
      const view = sf().instruments.view;
      expect(view.mode).toBe("scope");
      expect(view.span).toBe(0.004);
      expect(view.auto).toBe(false);
      expect(view.channels.map((index) => sf().state.pins[index].label)).toEqual(["D6"]);
      sessionStorage.removeItem(key);
    });
  }
});
