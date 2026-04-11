import { Router } from "express";
import { z } from "zod";

import { hardwareClient } from "../services/hardwareClient.js";
import { stateStore } from "../services/stateStore.js";
import { canFilterSchema, canFrameSendSchema } from "../validation/schemas.js";

export const canRouter = Router();

canRouter.get("/filters", (_req, res) => {
  res.json({ ok: true, data: stateStore.getFilters() });
});

canRouter.post("/filters", (req, res, next) => {
  try {
    const parsed = canFilterSchema.parse(req.body);
    const nextFilters = stateStore.setFilters([...stateStore.getFilters(), parsed]);
    res.status(201).json({ ok: true, data: nextFilters });
  } catch (error) {
    next(error);
  }
});

canRouter.delete("/filters/:id", (req, res) => {
  const remaining = stateStore.getFilters().filter((f) => f.id !== req.params.id);
  if (remaining.length === stateStore.getFilters().length) {
    return res.status(404).json({ ok: false, error: "FilterNotFound" });
  }
  stateStore.setFilters(remaining);
  return res.status(204).send();
});

canRouter.get("/frames", (req, res, next) => {
  try {
    const query = z
      .object({
        limit: z.coerce.number().int().min(1).max(1000).default(200),
      })
      .parse(req.query);
    res.json({ ok: true, data: stateStore.getRecentFrames(query.limit) });
  } catch (error) {
    next(error);
  }
});

canRouter.post("/frames/send", async (req, res, next) => {
  try {
    const payload = canFrameSendSchema.parse(req.body);
    const frame = stateStore.pushFrame({
      ...payload,
      ts: new Date().toISOString(),
    });
    const accepted = await hardwareClient.sendCanFrame(frame);
    res.status(202).json({ ok: true, accepted, data: frame });
  } catch (error) {
    next(error);
  }
});
