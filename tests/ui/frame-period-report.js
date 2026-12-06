// Loaded after a spec by measure-frame-period.sh: the measures of the spec. The report of a Jasmine run carries nothing but
// its failures and console.log does not reach the log of the process, so this spec fails on purpose, in its own name, and the
// script reads the measures in its message and ignores that one failure.
it("reports the measures", () => { fail((window.siliconForgeMeasures ?? []).join(" | ") || "no measure"); });
