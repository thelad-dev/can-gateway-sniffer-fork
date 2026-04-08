import { z } from "zod";

export const buttonActionSchema = z.enum([
  "start_stop_toggle",
  "drive_mode_efficiency",
  "drive_mode_dynamic",
  "drive_mode_auto",
]);

export const driveModeSchema = z.enum(["efficiency", "dynamic", "auto"]);

export const buttonCommandSchema = z.object({
  action: buttonActionSchema,
});

export const driveModeCommandSchema = z.object({
  mode: driveModeSchema,
});

export const iglaValetSchema = z.object({
  enabled: z.boolean().default(true),
});

export const vcMessageSchema = z.object({
  message: z.string().min(1).max(64),
});

export const telemetryIngestSchema = z.object({
  coolant_temp: z.number().optional(),
  air_temp: z.number().optional(),
  oil_temp: z.number().optional(),
  fuel: z.number().optional(),
  battery_flt: z.number().optional(),
});

export const canFilterSchema = z.object({
  id: z.string().min(1),
  bus: z.enum(["mcp0", "mcp1"]),
  canId: z.string().min(1),
  mask: z.string().min(1),
  active: z.boolean(),
});

export const canFrameSendSchema = z.object({
  bus: z.enum(["mcp0", "mcp1"]),
  canId: z.string().min(1),
  extended: z.boolean(),
  payloadHex: z
    .string()
    .regex(/^[0-9a-fA-F]*$/)
    .refine((v) => v.length % 2 === 0, "payloadHex length must be even")
    .refine((v) => v.length <= 128, "payloadHex max 64 bytes"),
});

export const patchConfigSchema = z.object({
  sdkVersion: z.string().min(1).optional(),
  runtimeMode: z.enum(["mock", "hardware"]).optional(),
});
