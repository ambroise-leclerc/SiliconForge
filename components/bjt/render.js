// Generic bipolar transistor: the TO-92 package of breadboard.js, its polarity written on it.
"use strict";

SiliconForge.components.define("bjt", {
  create(ctx, component) {
    return SiliconForge.breadboardDrawing.to92(ctx, component, {
      legs: ["collector", "base", "emitter"], marking: component.properties.polarity === "pnp" ? "PNP" : "NPN", kind: "bjt",
      current: "collectorCurrent", regions: ["cutoff", "active", "saturation"],
    });
  },
});
