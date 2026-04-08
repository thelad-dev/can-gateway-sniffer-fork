import { setTimeout as delay } from "node:timers/promises";

import { config } from "../config.js";
import type { BridgeCommand, CanFrame, CommandResult, RuntimeMode } from "../types/api.js";

type BridgeMode = "mock" | "http";

type TransportBridge = {
  sendCommand(payload: BridgeCommand): Promise<CommandResult>;
  sendCanFrame(frame: CanFrame): Promise<CommandResult>;
  getMode(): BridgeMode;
  setMode(mode: RuntimeMode): BridgeMode;
};

let mode: BridgeMode = config.runtimeMode === "hardware" ? "http" : "mock";

async function postJson(url: string, body: unknown): Promise<CommandResult> {
  const response = await fetch(url, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  });

  if (!response.ok) {
    return {
      accepted: false,
      details: `Bridge HTTP ${response.status}`,
    };
  }

  return {
    accepted: true,
    details: "Bridge HTTP accepted",
  };
}

export const bridge: TransportBridge = {
  async sendCommand(payload: BridgeCommand): Promise<CommandResult> {
    if (mode === "mock") {
      await delay(5);
      return { accepted: true, details: "Mock bridge accepted command" };
    }

    return postJson(`${config.bridgeBaseUrl}/bridge/command`, payload);
  },

  async sendCanFrame(frame: CanFrame): Promise<CommandResult> {
    if (mode === "mock") {
      await delay(5);
      return { accepted: true, details: "Mock bridge queued CAN frame" };
    }

    return postJson(`${config.bridgeBaseUrl}/bridge/can-frame`, frame);
  },

  getMode(): BridgeMode {
    return mode;
  },

  setMode(nextMode: RuntimeMode): BridgeMode {
    mode = nextMode === "hardware" ? "http" : "mock";
    return mode;
  },
};
