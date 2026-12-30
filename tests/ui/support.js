// What the specs of the page share (#308): listed first in the SPECS of every test (tests/CMakeLists.txt), it is loaded
// before the spec, in the page, once the page is loaded. A spec takes what it needs from `specSupport`.
window.specSupport = (() => {
  /**
   * Waits until `predicate()` holds, looking again every `everyMs` milliseconds; the predicate may be asynchronous.
   * Rejects after `timeoutMs` with "timeout waiting for <what>": `what` says, in the report of a failure, what did
   * not come, and may be a function that says more of the page at that instant.
   */
  const until = async (predicate, what = "a condition", timeoutMs = 10000, everyMs = 20) => {
    const deadline = performance.now() + timeoutMs;
    while (!(await predicate())) {
      if (performance.now() > deadline) throw new Error(`timeout waiting for ${typeof what === "function" ? what() : what}`);
      await new Promise((resolve) => setTimeout(resolve, everyMs));
    }
  };

  /** An `until` with other defaults: the time a spec gives its waits, and how often it looks. */
  const untilWithin = (timeoutMs, everyMs = 20) => (predicate, what, within = timeoutMs) => until(predicate, what, within, everyMs);

  /** The error a promise is rejected with; null when it is fulfilled. */
  const refusal = async (promise) => {
    try { await promise; } catch (error) { return error; }
    return null;
  };

  return {until, untilWithin, refusal};
})();
