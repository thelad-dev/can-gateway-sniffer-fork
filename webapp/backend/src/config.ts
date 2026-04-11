import path from "node:path";
import { fileURLToPath } from "node:url";

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);

const defaultDataPath = path.resolve(__dirname, "..", "data", "state.json");

export const config = {
  port: Number(process.env.PORT ?? 3000),
  corsOrigin: process.env.CORS_ORIGIN ?? "*",
  sdkVersion: process.env.SDK_VERSION ?? "SDK_10.0.10.118",
  buildType: "Release" as const,
  generator: "Unix Makefiles" as const,
  buildDir: "build/arm-release",
  runtimeMode: (process.env.RUNTIME_MODE ?? "mock") as "mock" | "hardware",
  dataFilePath: process.env.DATA_FILE_PATH ?? defaultDataPath,
  bridgeBaseUrl: process.env.BRIDGE_BASE_URL ?? "http://127.0.0.1:8080",
  bridgeTimeoutMs: Number(process.env.BRIDGE_TIMEOUT_MS ?? 3000),
};
