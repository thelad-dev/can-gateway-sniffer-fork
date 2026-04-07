import { Router } from "express";

import { hardwareClient } from "../services/hardwareClient.js";
import { stateStore } from "../services/stateStore.js";
import {
  buttonCommandSchema,
  driveModeCommandSchema,
  iglaValetSchema,
  vcMessageSchema,
} from "../validation/schemas.js";

export const commandsRouter = Router();

commandsRouter.get("/", (req, res) => {
  const parsed = Number.parseInt(String(req.query.limit ?? "100"), 10);
  const limit = Number.isNaN(parsed) ? 100 : Math.min(Math.max(parsed, 1), 500);
  res.json({ ok: true, data: stateStore.getRecentCommands(limit) });
});

commandsRouter.get("/history", (req, res) => {
  const parsed = Number.parseInt(String(req.query.limit ?? "100"), 10);
  const limit = Number.isNaN(parsed) ? 100 : Math.min(Math.max(parsed, 1), 500);
  res.json({ ok: true, data: stateStore.getRecentCommands(limit) });
});

commandsRouter.post("/buttons", async (req, res, next) => {
  try {
    const payload = buttonCommandSchema.parse(req.body);
    const result = await hardwareClient.sendButtonAction(payload.action);
    const entry = stateStore.pushCommand({
      action: payload.action,
      accepted: result,
      details: result ? "Button command accepted" : "Button command rejected",
      timestamp: Date.now(),
    });
    res.status(202).json({ ok: true, data: entry });
  } catch (error) {
    next(error);
  }
});

commandsRouter.post("/drive-mode", async (req, res, next) => {
  try {
    const payload = driveModeCommandSchema.parse(req.body);
    const result = await hardwareClient.setDriveMode(payload.mode);
    const entry = stateStore.pushCommand({
      action: `drive_mode_${payload.mode}`,
      accepted: result,
      details: result ? "Drive mode command accepted" : "Drive mode command rejected",
      timestamp: Date.now(),
    });
    res.status(202).json({ ok: true, data: entry });
  } catch (error) {
    next(error);
  }
});

commandsRouter.post("/igla/valet", async (req, res, next) => {
  try {
    const payload = iglaValetSchema.parse(req.body);
    const result = await hardwareClient.setIglaValet(payload.enabled);
    const entry = stateStore.pushCommand({
      action: "igla_valet",
      accepted: result,
      details: result ? "Igla valet command accepted" : "Igla valet command rejected",
      timestamp: Date.now(),
    });
    res.status(202).json({ ok: true, data: entry });
  } catch (error) {
    next(error);
  }
});

commandsRouter.post("/virtual-cockpit/message", async (req, res, next) => {
  try {
    const payload = vcMessageSchema.parse(req.body);
    const result = await hardwareClient.sendVirtualCockpitMessage(payload.message);
    const entry = stateStore.pushCommand({
      action: "virtual_cockpit_message",
      accepted: result,
      details: result ? "Virtual cockpit message accepted" : "Virtual cockpit message rejected",
      timestamp: Date.now(),
    });
    res.status(202).json({ ok: true, data: entry });
  } catch (error) {
    next(error);
  }
});
