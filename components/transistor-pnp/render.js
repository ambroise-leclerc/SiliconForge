// PNP transistor in a TO-92 package (breadboardDrawing.to92).
"use strict";

SiliconForge.components.define("transistor-pnp", {
  create(ctx, component) {
    return SiliconForge.breadboardDrawing.to92(ctx, component, {
      legs: ["collector", "base", "emitter"], marking: "PNP", kind: "bjt",
      current: "collectorCurrent", regions: ["cutoff", "active", "saturation"],
    });
  },
});
