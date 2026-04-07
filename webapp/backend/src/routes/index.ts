import { Router } from "express";

import { canRouter } from "./can.js";
import { commandsRouter } from "./commands.js";
import { configRouter } from "./config.js";
import { diagnosticsRouter } from "./diagnostics.js";
import { healthRouter } from "./health.js";
import { statusRouter } from "./status.js";
import { telemetryRouter } from "./telemetry.js";

export const apiRouter = Router();

apiRouter.use("/health", healthRouter);
apiRouter.use("/status", statusRouter);
apiRouter.use("/telemetry", telemetryRouter);
apiRouter.use("/can", canRouter);
apiRouter.use("/commands", commandsRouter);
apiRouter.use("/config", configRouter);
apiRouter.use("/diagnostics", diagnosticsRouter);
