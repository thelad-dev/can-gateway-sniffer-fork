import { Router } from "express";
import { stateStore } from "../services/stateStore.js";
import { telemetryIngestSchema } from "../validation/schemas.js";

export const telemetryRouter = Router();

telemetryRouter.get("/", (_req, res) => {
  res.json({ ok: true, data: stateStore.latestTelemetry() });
});

telemetryRouter.get("/history", (req, res) => {
  const parsedLimit = Number.parseInt(String(req.query.limit ?? "100"), 10);
  const limit = Number.isNaN(parsedLimit) ? 100 : Math.min(Math.max(parsedLimit, 1), 500);
  res.json({ ok: true, data: stateStore.getTelemetry(limit) });
});

telemetryRouter.post("/ingest", (req, res, next) => {
  try {
    const payload = telemetryIngestSchema.parse(req.body);
    const sample = stateStore.pushTelemetry({
      coolantTempC: payload.coolant_temp,
      airTempC: payload.air_temp,
      oilTempC: payload.oil_temp,
      fuelPct: payload.fuel,
      batteryV: payload.battery_flt,
    });
    res.status(202).json({ ok: true, data: sample });
  } catch (error) {
    next(error);
  }
});
