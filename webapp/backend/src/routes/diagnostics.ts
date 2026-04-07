import { Router } from "express";

import { config } from "../config.js";
import { stateStore } from "../services/stateStore.js";

export const diagnosticsRouter = Router();

diagnosticsRouter.get("/", (_req, res) => {
  const status = stateStore.getStatus();
  const frames = stateStore.getRecentFrames(1000);
  const commands = stateStore.getCommands();
  const latestTelemetry = stateStore.latestTelemetry();

  res.json({
    ok: true,
    data: {
      connected: status.connected,
      busState: status.canBus,
      uptimeSeconds: status.uptimeSeconds,
      activeFilters: stateStore.getFilters().length,
      framesBuffered: frames.length,
      commandHistory: commands.length,
      latestTelemetry,
      sdkVersion: config.sdkVersion,
      updatedAt: new Date().toISOString(),
    },
  });
});
