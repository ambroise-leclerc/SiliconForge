// Generic MOSFET: the TO-92 package of breadboard.js, its channel written on it.
"use strict";

SiliconForge.components.define("mosfet", {
  create(ctx, component) {
    return SiliconForge.breadboardDrawing.to92(ctx, component, {
      legs: ["drain", "gate", "source"], marking: component.properties.polarity === "p" ? "P-MOS" : "N-MOS", kind: "mosfet",
      current: "drainCurrent", regions: ["cutoff", "ohmic", "saturation"],
    });
  },
});
