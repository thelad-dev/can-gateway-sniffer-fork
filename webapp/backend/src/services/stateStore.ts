import { fileStore } from "../persistence/fileStore.js";
import type {
  CanFilterConfig,
  CanFrame,
  CommandHistoryItem,
  ConfigState,
  GatewayStatus,
  GatewayTelemetry,
  PersistedState,
  RuntimeMode,
} from "../types/api.js";

const nowIso = (): string => new Date().toISOString();

const defaults: PersistedState = {
  status: {
    connected: true,
    canBus: "ok",
    firmwareMode: "normal",
    sdkVersion: "SDK_10.0.10.118",
    uptimeSeconds: 0,
    updatedAt: nowIso(),
  },
  telemetryHistory: [
    {
      coolantTempC: 88,
      airTempC: 30,
      oilTempC: 90,
      fuelPct: 45,
      batteryV: 12.5,
      updatedAt: nowIso(),
    },
  ],
  canFrames: [],
  commands: [],
  filters: [
    { id: "f-console", bus: "mcp0", canId: "0x65A", mask: "0x7FF", active: true },
    { id: "f-wheel", bus: "mcp0", canId: "0x5BF", mask: "0x7FF", active: true },
    { id: "f-obd-rsp", bus: "mcp1", canId: "0x7E8", mask: "0x7FF", active: true },
  ],
  config: {
    sdkVersion: "SDK_10.0.10.118",
    buildType: "Release",
    generator: "Unix Makefiles",
    buildDir: "build/arm-release",
    runtimeMode: "mock",
    bridgeMode: "simulated",
    bridgeBaseUrl: "http://127.0.0.1:8080",
  },
};

const restored = fileStore.load(defaults);

const statusState: GatewayStatus = restored.status;
const telemetryHistory: GatewayTelemetry[] = restored.telemetryHistory;
const canFrames: CanFrame[] = restored.canFrames;
const commands: CommandHistoryItem[] = restored.commands;
const filters: CanFilterConfig[] = restored.filters;
const configState: ConfigState = restored.config;

function persist(): void {
  fileStore.save({
    status: statusState,
    telemetryHistory,
    canFrames,
    commands,
    filters,
    config: configState,
  });
}

function clamp(limit: number, fallback: number, max: number): number {
  if (!Number.isFinite(limit) || limit <= 0) return fallback;
  return Math.min(limit, max);
}

export const stateStore = {
  updateUptime(): GatewayStatus {
    statusState.uptimeSeconds += 1;
    statusState.updatedAt = nowIso();
    persist();
    return { ...statusState };
  },

  getStatus(): GatewayStatus {
    return { ...statusState };
  },

  setStatus(next: Partial<GatewayStatus>): GatewayStatus {
    Object.assign(statusState, next, { updatedAt: nowIso() });
    persist();
    return { ...statusState };
  },

  latestTelemetry(): GatewayTelemetry {
    return telemetryHistory[0];
  },

  getTelemetry(limit = 100): GatewayTelemetry[] {
    return telemetryHistory.slice(0, clamp(limit, 100, 500));
  },

  pushTelemetry(next: Partial<GatewayTelemetry>): GatewayTelemetry {
    const merged: GatewayTelemetry = {
      ...telemetryHistory[0],
      ...next,
      updatedAt: nowIso(),
    };
    telemetryHistory.unshift(merged);
    telemetryHistory.splice(500);
    persist();
    return merged;
  },

  getRecentFrames(limit = 200): CanFrame[] {
    return canFrames.slice(0, clamp(limit, 200, 1000));
  },

  pushFrame(frame: CanFrame): CanFrame {
    const normalized: CanFrame = {
      ...frame,
      ts: frame.ts ?? nowIso(),
    };
    canFrames.unshift(normalized);
    canFrames.splice(1000);
    persist();
    return normalized;
  },

  clearFrames(): void {
    canFrames.length = 0;
    persist();
  },

  getFilters(): CanFilterConfig[] {
    return [...filters];
  },

  setFilters(next: CanFilterConfig[]): CanFilterConfig[] {
    filters.length = 0;
    filters.push(...next);
    persist();
    return [...filters];
  },

  pushCommand(item: CommandHistoryItem): CommandHistoryItem {
    commands.unshift(item);
    commands.splice(500);
    persist();
    return item;
  },

  getRecentCommands(limit = 100): CommandHistoryItem[] {
    return commands.slice(0, clamp(limit, 100, 500));
  },

  getConfig(): ConfigState {
    return { ...configState };
  },

  patchConfig(patch: Partial<ConfigState>): ConfigState {
    Object.assign(configState, patch);
    persist();
    return { ...configState };
  },

  getRuntimeMode(): RuntimeMode {
    return configState.runtimeMode;
  },

  setRuntimeMode(mode: RuntimeMode): RuntimeMode {
    configState.runtimeMode = mode;
    persist();
    return mode;
  },

  exportSnapshot(): PersistedState {
    return {
      status: { ...statusState },
      telemetryHistory: [...telemetryHistory],
      canFrames: [...canFrames],
      commands: [...commands],
      filters: [...filters],
      config: { ...configState },
    };
  },
};
