import type { ButtonAction, CanFrame, DriveMode } from "../types/api.js";

export const hardwareClient = {
  async sendCommand(_command: Record<string, unknown>): Promise<{ accepted: boolean; details: string }> {
    return { accepted: true, details: "accepted" };
  },

  async sendButtonAction(_action: ButtonAction): Promise<boolean> {
    return true;
  },

  async setDriveMode(_mode: DriveMode): Promise<boolean> {
    return true;
  },

  async setIglaValet(_enabled: boolean): Promise<boolean> {
    return true;
  },

  async sendVirtualCockpitMessage(_message: string): Promise<boolean> {
    return true;
  },

  async sendCanFrame(_frame: CanFrame): Promise<boolean> {
    return true;
  },
};
