// A client that has not joined the MCP server of the window is reported to the person (#169). The script of
// tests/ui/fake-client stands for OpenCode: it joins when a line is typed in its terminal. The cases share the session.
jasmine.getEnv().configure({random: false});
jasmine.DEFAULT_TIMEOUT_INTERVAL = 60000;

describe("A client that has not joined the window", () => {
  const terminal = () => window.siliconForge.terminal;
  const warning = () => document.querySelector("#terminal [data-readout=unjoined]");
  const until = async (predicate, what, ms = 20000) => {
    const end = Date.now() + ms;
    while (Date.now() < end) {
      if (predicate()) return;
      await new Promise((resolve) => setTimeout(resolve, 50));
    }
    throw new Error(`timeout waiting for ${what}`);
  };

  beforeAll(async () => {
    await webFront.ready;
    await terminal().ready;
    terminal().joinDelay = 1000;
    terminal().joinPeriod = 100;
    document.getElementById("terminal-toggle").click();
  });

  it("is reported once the delay has passed", async () => {
    await terminal().open("opencode");
    expect(warning().hidden).toBe(true);
    await until(() => !warning().hidden, "the warning");
    expect(warning().textContent).toContain("OpenCode has not connected");
  });

  it("is no longer reported once it joins", async () => {
    terminal().terminal.input("join\r", true);
    await until(() => warning().hidden, "the warning to go");
  });

  it("has to join again after its session is restarted", async () => {
    await terminal().hangUp();
    await until(() => !terminal().state.running, "the end of the session");
    await terminal().open("opencode", true);
    await until(() => !warning().hidden, "the warning of the new session");
  });
});
