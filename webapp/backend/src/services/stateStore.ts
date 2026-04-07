import type { CanFilterConfig, CanFrame, CommandHistoryItem, ConfigState, GatewayStatus, GatewayTelemetry, RuntimeMode } from "../types/api.js";

const nowIso = (): string => new Date().toISOString();

const statusState: GatewayStatus = {
  connected: true,
  canBus: "ok",
  firmwareMode: "normal",
  sdkVersion: "SDK_10.0.10.118",
  uptimeSeconds: 0,
  updatedAt: nowIso(),
};

const telemetryHistory: GatewayTelemetry[] = [
  {
    coolantTempC: 88,
    airTempC: 30,
    oilTempC: 90,
    fuelPct: 45,
    batteryV: 12.5,
    updatedAt: nowIso(),
  },
];

const canFrames: CanFrame[] = [];
const commands: CommandHistoryItem[] = [];
const filters: CanFilterConfig[] = [
  { id: "f-console", bus: "mcp0", canId: "0x65A", mask: "0x7FF", active: true },
  { id: "f-wheel", bus: "mcp0", canId: "0x5BF", mask: "0x7FF", active: true },
  { id: "f-obd-rsp", bus: "mcp1", canId: "0x7E8", mask: "0x7FF", active: true },
];

const configState: ConfigState = {
  sdkVersion: "SDK_10.0.10.118",
  buildType: "Release",
  generator: "Unix Makefiles",
  buildDir: "build/arm-release",
  simulationMode: true,
  runtimeMode: "mock",
};

let runtimeMode: RuntimeMode = "mock";

function clamp(limit: number, fallback: number, max: number): number {
  if (!Number.isFinite(limit) || limit <= 0) return fallback;
  return Math.min(limit, max);
}

export const stateStore = {
  updateUptime(): GatewayStatus {
    statusState.uptimeSeconds += 3;
    statusState.updatedAt = nowIso();
    return { ...statusState };
  },

  getStatus(): GatewayStatus {
    return { ...statusState };
  },

  setStatus(next: Partial<GatewayStatus>): GatewayStatus {
    Object.assign(statusState, next, { updatedAt: nowIso() });
    return { ...statusState };
  },

  getTelemetry(limit = 100): GatewayTelemetry[] {
    return telemetryHistory.slice(0, clamp(limit, 100, 1000));
  },

  latestTelemetry(): GatewayTelemetry {
    return telemetryHistory[0];
  },

  pushTelemetry(next: Partial<GatewayTelemetry>): GatewayTelemetry {
    const merged: GatewayTelemetry = {
      ...telemetryHistory[0],
      ...next,
      updatedAt: nowIso(),
    };
    telemetryHistory.unshift(merged);
    telemetryHistory.splice(500);
    return merged;
  },

  getRecentFrames(limit = 200): CanFrame[] {
    return canFrames.slice(0, clamp(limit, 200, 1000));
  },

  pushFrame(frame: Omit<CanFrame, "ts"> & { ts?: string }): CanFrame {
    const withTs: CanFrame = {
      ...frame,
      ts: frame.ts ?? nowIso(),
    };
    canFrames.unshift(withTs);
    canFrames.splice(500);
    return withTs;
  },

  clearFrames(): void {
    canFrames.length = 0;
  },

  getFilters(): CanFilterConfig[] {
    return [...filters];
  },

  upsertFilter(filter: CanFilterConfig): CanFilterConfig {
    const index = filters.findIndex((f) => f.id === filter.id);
    if (index >= 0) {
      filters[index] = filter;
    } else {
      filters.unshift(filter);
    }
    return filter;
  },

  deleteFilter(id: string): boolean {
    const index = filters.findIndex((f) => f.id === id);
    if (index < 0) return false;
    filters.splice(index, 1);
    return true;
  },

  setFilters(next: CanFilterConfig[]): CanFilterConfig[] {
    filters.length = 0;
    filters.push(...next);
    return [...filters];
  },

  pushCommand(item: CommandHistoryItem): CommandHistoryItem {
    commands.unshift(item);
    commands.splice(200);
    return item;
  },

  getCommands(limit = 100): CommandHistoryItem[] {
    return commands.slice(0, clamp(limit, 100, 500));
  },

  getRecentCommands(limit = 200): CommandHistoryItem[] {
    return commands.slice(0, clamp(limit, 200, 500));
  },

  getRecentActions(limit = 200): CommandHistoryItem[] {
    return commands.slice(0, clamp(limit, 200, 500));
  },

  getConfig(): ConfigState {
    return { ...configState };
  },

  patchConfig(patch: Partial<ConfigState>): ConfigState {
    Object.assign(configState, patch);
    return { ...configState };
  },

  getRuntimeMode(): RuntimeMode {
    return runtimeMode;
  },

  setRuntimeMode(mode: RuntimeMode): RuntimeMode {
    runtimeMode = mode;
    configState.runtimeMode = mode;
    return runtimeMode;
  },
};
