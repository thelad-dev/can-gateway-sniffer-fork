import { Router } from "express";

import { config as appConfig } from "../config.js";
import { bridge } from "../bridge/transportBridge.js";
import { stateStore } from "../services/stateStore.js";
import { patchConfigSchema } from "../validation/schemas.js";

export const configRouter = Router();

configRouter.get("/", (_req, res) => {
  res.json({
    ok: true,
    data: stateStore.getConfig(),
  });
});

configRouter.patch("/", (req, res, next) => {
  try {
    const payload = patchConfigSchema.parse(req.body);
    const nextConfig = stateStore.patchConfig(payload);
    if (payload.runtimeMode) {
      bridge.setMode(payload.runtimeMode);
    }
    res.json({
      ok: true,
      data: {
        ...nextConfig,
        sdkVersion: nextConfig.sdkVersion ?? appConfig.sdkVersion,
      },
    });
  } catch (error) {
    next(error);
  }
});
