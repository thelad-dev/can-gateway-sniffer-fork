import { bridge } from "../bridge/transportBridge.js";
import type { ButtonAction, CanFrame, CommandResult, DriveMode } from "../types/api.js";

export const hardwareClient = {
  async sendButtonAction(action: ButtonAction): Promise<CommandResult> {
    return bridge.sendCommand({ action });
  },

  async setDriveMode(mode: DriveMode): Promise<CommandResult> {
    return bridge.sendCommand({ action: "drive_mode", mode });
  },

  async setIglaValet(enabled: boolean): Promise<CommandResult> {
    return bridge.sendCommand({ action: "igla_valet", enabled });
  },

  async sendVirtualCockpitMessage(message: string): Promise<CommandResult> {
    return bridge.sendCommand({ action: "virtual_cockpit_message", message });
  },

  async sendCanFrame(frame: CanFrame): Promise<CommandResult> {
    return bridge.sendCanFrame(frame);
  },
};
