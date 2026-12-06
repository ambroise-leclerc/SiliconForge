// NPN transistor in a TO-92 package (breadboardDrawing.to92).
"use strict";

SiliconForge.components.define("transistor-npn", {
  create(ctx, component) {
    return SiliconForge.breadboardDrawing.to92(ctx, component, {
      legs: ["collector", "base", "emitter"], marking: "NPN", kind: "bjt",
      current: "collectorCurrent", regions: ["cutoff", "active", "saturation"],
    });
  },
});
