// The sessions of the service by URL (ADR 0012, decision 3, #93): the window opens /new/, which hands out a session and
// redirects to /s/<id>/. The page shows the link of the session and copies it; an unknown identifier gets a page that
// offers a new session. Each session has its own emulation: the spec loads an example in a first session, opens a
// second one, then comes back to the first by its URL, which finds the same emulation. Last, the root of the service
// leads to a new session. The window goes from page to
// page, and the specs start again in each: sessionStorage tells them where they are.
jasmine.getEnv().configure({random: false});

describe("The sessions of the service", () => {
  const sf = () => window.siliconForge;
  const $ = (id) => document.getElementById(id);
  const sessionPath = /^\/s\/[a-z2-7]{26}\/$/;
  const key = "siliconforge.sessions.spec";
  const memory = JSON.parse(sessionStorage.getItem(key) ?? "{}");
  const remember = (next) => sessionStorage.setItem(key, JSON.stringify(next));
  const until = async (condition) => {
    while (!condition()) await new Promise((resolve) => setTimeout(resolve, 20));
  };
  // Leaves for another page: the specs go on there, so this one never ends. The page is replaced, not added to the
  // history, so that the last page can still close the window of the test.
  const leaveFor = (url) => new Promise(() => location.replace(url));

  beforeAll(async () => {
    await webFront.ready;
    await until(() => sf().mode && sf().state);
  });

  if (!memory.phase) {
    it("opens on a session of its own", () => {
      expect(location.pathname).toMatch(sessionPath);
      expect(sf().mode.mode).toBe("saas");
    });

    it("shows the link of the session, says that it gives the controls, and copies it", async () => {
      expect($("session-share").hidden).toBe(false);
      expect($("session-url").value).toBe(location.origin + location.pathname);
      expect($("session-share").textContent).toContain("Anyone who has this link can see and drive this session.");
      $("session-copy").click();
      await until(() => $("session-copied").dataset.copied);
      // The clipboard needs a secure context and the permission of the engine: without them, the link is selected.
      expect(["clipboard", "selected"]).toContain($("session-copied").dataset.copied);
      if ($("session-copied").dataset.copied === "selected")
        expect(document.getSelection().toString() || $("session-url").value.substring($("session-url").selectionStart, $("session-url").selectionEnd))
          .toBe($("session-url").value);
    });

    it("hands out a new session at /new/, another one each time", async () => {
      const first = await fetch("/new/");
      const second = await fetch("/new/");
      expect(first.status).toBe(200);
      expect(first.redirected).toBe(true);
      const paths = [first, second].map((response) => new URL(response.url).pathname);
      paths.forEach((path) => expect(path).toMatch(sessionPath));
      expect(paths[0]).not.toBe(paths[1]);
      expect(paths).not.toContain(location.pathname);
    });

    it("answers an unknown identifier with a page that offers a new session", async () => {
      for (const path of [`/s/${"a".repeat(26)}/`, "/s/not-a-session/"]) {
        const response = await fetch(path);
        expect(response.status).toBe(404);
        const page = await response.text();
        expect(page).toContain("This session does not exist, or it expired.");
        expect(page).toContain('href="/new/"');
      }
    });

    it("keeps the link of a session to its own pages", async () => {
      const response = await fetch(location.pathname);
      expect(response.headers.get("Referrer-Policy")).toBe("no-referrer");
      expect(response.headers.get("X-Content-Type-Options")).toBe("nosniff");
    });

    it("runs an emulation of its own, then opens another session", async () => {
      await sf().loadExample("blink");
      await sf().waitFor((state) => state.running && state.firmware === "blink.hex");
      remember({phase: "second", first: location.pathname});
      await leaveFor("/new/");
    });
  } else if (memory.phase === "second") {
    it("is another session, with an emulation of its own", async () => {
      expect(location.pathname).toMatch(sessionPath);
      expect(location.pathname).not.toBe(memory.first);
      expect(sf().state.firmware).not.toBe("blink.hex");
      await sf().loadExample("counter");
      await sf().waitFor((state) => state.firmware === "counter.hex");
      remember({phase: "back", first: memory.first, second: location.pathname});
      await leaveFor(memory.first);
    });
  } else if (memory.phase === "back") {
    it("finds the first session by its URL, with the same emulation", async () => {
      expect(location.pathname).toBe(memory.first);
      await sf().waitFor((state) => state.running && state.firmware === "blink.hex");
      expect($("session-url").value).toBe(location.origin + memory.first);
      remember({...memory, phase: "root"});
      await leaveFor("/");
    });
  } else if (memory.phase === "root") {
    it("goes from the root of the service to a new session", () => {
      expect(location.pathname).toMatch(sessionPath);
      expect([memory.first, memory.second]).not.toContain(location.pathname);
      sessionStorage.removeItem(key);
    });
  }
});
