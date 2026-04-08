import { Router } from "express";

import { config } from "../config.js";
import { bridge } from "../bridge/transportBridge.js";
import { stateStore } from "../services/stateStore.js";

export const diagnosticsRouter = Router();

diagnosticsRouter.get("/", (_req, res) => {
  const status = stateStore.getStatus();
  res.json({
    ok: true,
    data: {
      connected: status.connected,
      busState: status.canBus,
      uptimeSeconds: status.uptimeSeconds,
      activeFilters: stateStore.getFilters().length,
      framesBuffered: stateStore.getRecentFrames(1000).length,
      commandHistory: stateStore.getRecentCommands(1000).length,
      latestTelemetry: stateStore.latestTelemetry(),
      sdkVersion: config.sdkVersion,
      bridgeMode: bridge.getMode(),
      updatedAt: new Date().toISOString(),
    },
  });
});
