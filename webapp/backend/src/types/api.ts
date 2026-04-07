export type CanBusState = "ok" | "degraded" | "offline";
export type FirmwareMode = "normal" | "diagnostic";
export type RuntimeMode = "mock" | "hardware";
export type CanBus = "mcp0" | "mcp1";

export type GatewayStatus = {
  connected: boolean;
  canBus: CanBusState;
  firmwareMode: FirmwareMode;
  sdkVersion: string;
  uptimeSeconds: number;
  updatedAt: string;
};

export type GatewayTelemetry = {
  coolantTempC: number;
  airTempC: number;
  oilTempC: number;
  fuelPct: number;
  batteryV: number;
  updatedAt: string;
};

export type TelemetryIngest = Partial<{
  coolant_temp: number;
  air_temp: number;
  oil_temp: number;
  fuel: number;
  battery_flt: number;
}>;

export type ButtonAction =
  | "start_stop_toggle"
  | "drive_mode_efficiency"
  | "drive_mode_dynamic"
  | "drive_mode_auto";

export type DriveMode = "efficiency" | "dynamic" | "auto";

export type CommandHistoryItem = {
  action: string;
  accepted: boolean;
  details: string;
  timestamp: number;
};

export type CanFrame = {
  bus: CanBus;
  canId: string;
  extended: boolean;
  payloadHex: string;
  ts: string;
};

export type CanFilterConfig = {
  id: string;
  bus: CanBus;
  canId: string;
  mask: string;
  active: boolean;
};

export type ConfigState = {
  sdkVersion: string;
  buildType: "Release";
  generator: "Unix Makefiles";
  buildDir: string;
  simulationMode: boolean;
  runtimeMode: RuntimeMode;
};

export type DiagnosticsData = {
  connected: boolean;
  busState: CanBusState;
  uptimeSeconds: number;
  activeFilters: number;
  framesBuffered: number;
  commandHistory: number;
  updatedAt: string;
};

