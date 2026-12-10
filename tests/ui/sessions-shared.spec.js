// Two pages on the same session at once (ADR 0012, decision 3, #234): both see and drive the same emulation, and a
// page of another session sees none of it. The other pages are frames of the window, which only the test executable
// lets open the bridge (apps/siliconforge/main.cpp).
//
// WebFront's harness tests the newest page, and starts the specs again in it. The first page therefore only opens the
// others and waits: a page of another session, then a second page of its own, where the specs run while it stays.
jasmine.getEnv().configure({random: false});

describe("Two pages of the service", () => {
  const sessionPath = /^\/s\/[a-z2-7]{26}\/$/;
  const framed = window.parent !== window;
  const second = framed && location.pathname === window.parent.location.pathname;

  const until = async (condition, what) => {
    const deadline = performance.now() + 15000;
    while (!condition()) {
      if (performance.now() > deadline) throw new Error("timeout waiting for " + what);
      await new Promise((resolve) => setTimeout(resolve, 20));
    }
  };
  const ready = (page) => until(() => page.siliconForge?.mode && page.siliconForge.state && page.siliconForge.session,
    "the page of " + page.location.pathname);

  if (!framed) {
    it("waits for the specs of its second page", async () => {
      const open = async (url) => {
        const frame = document.createElement("iframe");
        frame.style.width = "1200px";
        frame.style.height = "800px";
        frame.src = url;
        document.body.append(frame);
        await until(() => frame.contentWindow.location.pathname !== "blank", "a frame");
        await until(() => sessionPath.test(frame.contentWindow.location.pathname) && frame.contentWindow.webFront, "the page of " + url);
        await ready(frame.contentWindow);
      };
      await ready(window);
      await open("/new/");
      await open(location.pathname);
      await new Promise(() => {});  // The specs of the second page report, and close the window.
    }, 55000);
    return;
  }
  if (!second) {
    it("is the page of another session, left alone", async () => new Promise(() => {}), 55000);
    return;
  }

  const sf = () => window.siliconForge;
  const first = () => window.parent.siliconForge;
  const other = () => window.parent.frames[0].siliconForge;

  beforeAll(async () => {
    window.close = () => window.parent.close();  // The harness closes the page under test: a frame has no window.
    await webFront.ready;
    await ready(window);
  }, 20000);

  it("is a second page of the session of the first one", () => {
    expect(location.pathname).toMatch(sessionPath);
    expect(window.parent.frames[0].location.pathname).not.toBe(location.pathname);
    expect(sf().session.origin).toBe("memory");
  });

  it("shows in the first page what the second one does", async () => {
    await sf().loadExample("blink");
    await first().waitFor((state) => state.running && state.firmware === "blink.hex");
  }, 20000);

  it("shows in the second page what the first one does", async () => {
    await first().setSpeed(0.5);
    await sf().waitFor((state) => state.speed === 0.5);
    await first().pause();
    await sf().waitFor((state) => !state.running);
    expect(sf().state.cycles).toBeGreaterThan(0);
  }, 20000);

  it("shows none of it in the other session", () => {
    expect(other().state.firmware).not.toBe("blink.hex");
    expect(other().state.speed).toBe(1);
  });
});
