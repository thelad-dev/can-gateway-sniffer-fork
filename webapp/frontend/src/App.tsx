import { useEffect, useMemo, useState } from "react";

type StatusDto = {
  connected: boolean;
  canBus: "ok" | "degraded" | "offline";
  firmwareMode: "normal" | "diagnostic";
  sdkVersion: string;
  uptimeSeconds: number;
  updatedAt: string;
};

type TelemetryDto = {
  coolantTempC: number;
  airTempC: number;
  oilTempC: number;
  fuelPct: number;
  batteryV: number;
  updatedAt: string;
};

type CanFrame = {
  bus: number;
  channel: number;
  canId: number;
  extended: boolean;
  payloadHex: string;
  ts: string;
};

type CommandHistoryEntry = {
  action: string;
  mode?: string;
  timestamp: number;
};

type ConfigDto = {
  sdkVersion: string;
  buildType: string;
  generator: string;
  buildDir: string;
  simulationMode: boolean;
};

type DiagnosticsDto = {
  firmwareBranch: string;
  firmwareCommit: string;
  nodeVersion: string;
  platform: string;
  memoryMb: number;
  uptimeSeconds: number;
  timestamp: string;
  canFramesBuffered: number;
  commandsBuffered: number;
};

const API_BASE = import.meta.env.VITE_API_BASE_URL ?? "/api/v1";

async function fetchJson<T>(path: string, init?: RequestInit): Promise<T> {
  const response = await fetch(`${API_BASE}${path}`, {
    headers: { "Content-Type": "application/json" },
    ...init,
  });
  if (!response.ok) {
    const text = await response.text();
    throw new Error(text || `HTTP ${response.status}`);
  }
  return (await response.json()) as T;
}

export default function App() {
  const [status, setStatus] = useState<StatusDto | null>(null);
  const [telemetry, setTelemetry] = useState<TelemetryDto | null>(null);
  const [canFrames, setCanFrames] = useState<CanFrame[]>([]);
  const [commands, setCommands] = useState<CommandHistoryEntry[]>([]);
  const [config, setConfig] = useState<ConfigDto | null>(null);
  const [diagnostics, setDiagnostics] = useState<DiagnosticsDto | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [isLoading, setIsLoading] = useState(false);
  const [sending, setSending] = useState<string | null>(null);

  const telemetryRows = useMemo(() => {
    if (!telemetry) return [];
    return [
      ["Coolant", `${telemetry.coolantTempC} °C`],
      ["Air", `${telemetry.airTempC} °C`],
      ["Oil", `${telemetry.oilTempC} °C`],
      ["Fuel", `${telemetry.fuelPct.toFixed(1)} %`],
      ["Battery", `${telemetry.batteryV.toFixed(2)} V`],
    ];
  }, [telemetry]);

  async function refresh() {
    setIsLoading(true);
    setError(null);
    try {
      const [statusRes, telemetryRes, framesRes, cmdRes, configRes, diagnosticsRes] = await Promise.all([
        fetchJson<{ data: StatusDto }>("/status"),
        fetchJson<{ data: TelemetryDto }>("/telemetry"),
        fetchJson<{ data: CanFrame[] }>("/can/frames?limit=20"),
        fetchJson<{ data: CommandHistoryEntry[] }>("/commands/history"),
        fetchJson<{ data: ConfigDto }>("/config"),
        fetchJson<{ data: DiagnosticsDto }>("/diagnostics"),
      ]);
      setStatus(statusRes.data);
      setTelemetry(telemetryRes.data);
      setCanFrames(framesRes.data);
      setCommands(cmdRes.data);
      setConfig(configRes.data);
      setDiagnostics(diagnosticsRes.data);
    } catch (err) {
      setError(err instanceof Error ? err.message : "Unknown error");
    } finally {
      setIsLoading(false);
    }
  }

  async function sendButton(action: "start_stop_toggle" | "drive_mode_efficiency" | "drive_mode_dynamic" | "drive_mode_auto") {
    setSending(action);
    try {
      await fetchJson("/commands/buttons", {
        method: "POST",
        body: JSON.stringify({ action }),
      });
      await refresh();
    } catch (err) {
      setError(err instanceof Error ? err.message : "Failed to send command");
    } finally {
      setSending(null);
    }
  }

  async function sendVcMessage() {
    setSending("vc");
    try {
      await fetchJson("/commands/virtual-cockpit/message", {
        method: "POST",
        body: JSON.stringify({ message: "Hello from webapp" }),
      });
      await refresh();
    } catch (err) {
      setError(err instanceof Error ? err.message : "Failed to send VC message");
    } finally {
      setSending(null);
    }
  }

  async function sendManualFrame() {
    setSending("frame");
    try {
      await fetchJson("/can/frames/send", {
        method: "POST",
        body: JSON.stringify({
          bus: 0,
          channel: 0,
          canId: 0x65a,
          extended: false,
          payloadHex: "0000021000803D00",
        }),
      });
      await refresh();
    } catch (err) {
      setError(err instanceof Error ? err.message : "Failed to send frame");
    } finally {
      setSending(null);
    }
  }

  useEffect(() => {
    void refresh();
    const timer = window.setInterval(() => void refresh(), 3000);
    return () => window.clearInterval(timer);
  }, []);

  return (
    <div className="app">
      <h1>CAN Gateway Control Panel</h1>
      <p className="subtitle">All REST endpoints are integrated in this dashboard.</p>

      <div className="card row">
        <button onClick={() => void refresh()} disabled={isLoading}>
          {isLoading ? "Refreshing..." : "Refresh"}
        </button>
        {error ? <span className="muted">Error: {error}</span> : null}
      </div>

      <div className="card">
        <h3>Status</h3>
        <div className="grid">
          <div className="kv">Connected: {status?.connected ? "Yes" : "No"}</div>
          <div className="kv">CAN: {status?.canBus ?? "-"}</div>
          <div className="kv">Mode: {status?.firmwareMode ?? "-"}</div>
          <div className="kv">SDK: {status?.sdkVersion ?? "-"}</div>
        </div>
      </div>

      <div className="card">
        <h3>Telemetry</h3>
        <div className="grid">
          {telemetryRows.map(([k, v]) => (
            <div key={k} className="kv">
              {k}: {v}
            </div>
          ))}
        </div>
      </div>

      <div className="card">
        <h3>Commands</h3>
        <div className="row">
          <button disabled={!!sending} onClick={() => void sendButton("start_stop_toggle")}>
            {sending === "start_stop_toggle" ? "Sending..." : "Toggle Start/Stop"}
          </button>
          <button disabled={!!sending} onClick={() => void sendButton("drive_mode_efficiency")}>
            {sending === "drive_mode_efficiency" ? "Sending..." : "Drive: Efficiency"}
          </button>
          <button disabled={!!sending} onClick={() => void sendButton("drive_mode_dynamic")}>
            {sending === "drive_mode_dynamic" ? "Sending..." : "Drive: Dynamic"}
          </button>
          <button disabled={!!sending} onClick={() => void sendButton("drive_mode_auto")}>
            {sending === "drive_mode_auto" ? "Sending..." : "Drive: Auto"}
          </button>
          <button disabled={!!sending} onClick={() => void sendVcMessage()}>
            {sending === "vc" ? "Sending..." : "Send VC Message"}
          </button>
          <button disabled={!!sending} onClick={() => void sendManualFrame()}>
            {sending === "frame" ? "Sending..." : "Send Raw CAN Frame"}
          </button>
        </div>
      </div>

      <div className="card">
        <h3>Recent CAN Frames</h3>
        <pre>{JSON.stringify(canFrames, null, 2)}</pre>
      </div>

      <div className="card">
        <h3>Command History</h3>
        <pre>{JSON.stringify(commands, null, 2)}</pre>
      </div>

      <div className="card">
        <h3>Config</h3>
        <pre>{JSON.stringify(config, null, 2)}</pre>
      </div>

      <div className="card">
        <h3>Diagnostics</h3>
        <pre>{JSON.stringify(diagnostics, null, 2)}</pre>
      </div>
    </div>
  );
}
