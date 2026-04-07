export const config = {
  port: Number(process.env.PORT ?? 3000),
  corsOrigin: process.env.CORS_ORIGIN ?? "*",
  simulationMode: (process.env.SIMULATION_MODE ?? "true") === "true",
  sdkVersion: process.env.SDK_VERSION ?? "SDK_10.0.10.118",
  buildType: "Release" as const,
  generator: "Unix Makefiles" as const,
  buildDir: "build/arm-release",
};
