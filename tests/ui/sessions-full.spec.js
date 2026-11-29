// The emulations of the service are bounded (ADR 0012, decisions 3 and 5, #93): started with --max-sessions 1 and
// --grace 1, the server refuses a second session while the first runs, with a page that says so and tries again. Once
// the page of the first session is gone, its emulation stops after the grace delay, and the second session opens. The
// window goes from page to page, and the specs start again in each: sessionStorage tells them where they are.
jasmine.getEnv().configure({random: false});

describe("The limit of the sessions of the service", () => {
  const sf = () => window.siliconForge;
  const sessionPath = /^\/s\/[a-z2-7]{26}\/$/;
  const key = "siliconforge.sessions-full.spec";
  const memory = JSON.parse(sessionStorage.getItem(key) ?? "{}");
  const until = async (condition) => {
    while (!condition()) await new Promise((resolve) => setTimeout(resolve, 20));
  };

  beforeAll(async () => {
    await webFront.ready;
    await until(() => sf().mode && sf().state);
  });

  if (!memory.phase) {
    it("refuses a second session while the first one runs", async () => {
      expect(location.pathname).toMatch(sessionPath);
      const response = await fetch("/new/");
      expect(new URL(response.url).pathname).toMatch(sessionPath);
      expect(response.status).toBe(503);
      const page = await response.text();
      expect(page).toContain("The server is full");
      expect(page).toContain("location.reload()");
    });

    it("stops a session without a page after its grace delay, which makes room for another", async () => {
      sessionStorage.setItem(key, JSON.stringify({phase: "next", first: location.pathname}));
      // The next session is refused while this one is in its grace delay; its page tries again and opens it.
      await new Promise(() => location.replace("/new/"));
    });
  } else {
    it("opened the next session once the first one stopped", async () => {
      expect(location.pathname).toMatch(sessionPath);
      expect(location.pathname).not.toBe(memory.first);
      expect(sf().mode.mode).toBe("saas");
      // The first session is kept on disk, but it has no room to run while this one does.
      expect((await fetch(memory.first)).status).toBe(503);
      sessionStorage.removeItem(key);
    });
  }
});
