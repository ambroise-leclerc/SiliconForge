// N-channel MOSFET in a TO-92 package (breadboardDrawing.to92).
"use strict";

SiliconForge.components.define("mosfet-n", {
  create(ctx, component) {
    return SiliconForge.breadboardDrawing.to92(ctx, component, {
      legs: ["drain", "gate", "source"], marking: "N-MOS", kind: "mosfet",
      current: "drainCurrent", regions: ["cutoff", "ohmic", "saturation"],
    });
  },
});
