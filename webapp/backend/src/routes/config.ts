import { Router } from "express";

import { config as appConfig } from "../config.js";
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

    if (payload.sdkVersion) {
      process.env.SDK_VERSION = payload.sdkVersion;
    }
    if (payload.runtimeMode !== undefined) {
      process.env.RUNTIME_MODE = payload.runtimeMode;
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
