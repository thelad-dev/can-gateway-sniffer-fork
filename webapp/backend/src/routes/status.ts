import { Router } from "express";

import { stateStore } from "../services/stateStore.js";

export const statusRouter = Router();

statusRouter.get("/", (_req, res) => {
  stateStore.updateUptime();
  res.json({
    ok: true,
    data: stateStore.getStatus(),
  });
});
