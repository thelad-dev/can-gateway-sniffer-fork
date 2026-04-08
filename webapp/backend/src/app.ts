import cors from "cors";
import express, { type NextFunction, type Request, type Response } from "express";
import helmet from "helmet";
import morgan from "morgan";
import swaggerUi from "swagger-ui-express";
import { ZodError } from "zod";

import { config } from "./config.js";
import { openApiSpec } from "./openapi.js";
import { apiRouter } from "./routes/index.js";

export const app = express();

app.use(helmet());
app.use(cors({ origin: config.corsOrigin }));
app.use(express.json({ limit: "1mb" }));
app.use(morgan("dev"));

app.get("/", (_req, res) => {
  res.json({
    name: "can-gateway-api",
    version: "1.2.0",
    endpointsBase: "/api/v1",
    docs: "/docs",
    openapi: "/openapi.json",
  });
});

app.get("/openapi.json", (_req, res) => {
  res.json(openApiSpec);
});

app.use("/docs", swaggerUi.serve, swaggerUi.setup(openApiSpec));

app.use("/api/v1", apiRouter);

app.use((err: unknown, _req: Request, res: Response, _next: NextFunction) => {
  if (err instanceof ZodError) {
    return res.status(400).json({
      ok: false,
      error: "ValidationError",
      details: err.flatten(),
    });
  }

  const message = err instanceof Error ? err.message : "Unknown error";
  return res.status(500).json({
    ok: false,
    error: message,
  });
});
