import swaggerJsdoc from "swagger-jsdoc";

import { config } from "./config.js";

export const openApiSpec = swaggerJsdoc({
  definition: {
    openapi: "3.0.3",
    info: {
      title: "CAN Gateway API",
      version: "1.2.0",
      description: "CAN gateway control API with persistence and transport bridge.",
    },
    servers: [
      {
        url: `http://localhost:${config.port}/api/v1`,
        description: "Local API",
      },
    ],
    paths: {
      "/health": { get: { summary: "Health check", responses: { "200": { description: "OK" } } } },
      "/status": { get: { summary: "Gateway status", responses: { "200": { description: "Status" } } } },
      "/telemetry": { get: { summary: "Latest telemetry", responses: { "200": { description: "Telemetry" } } } },
      "/telemetry/history": { get: { summary: "Telemetry history", responses: { "200": { description: "History" } } } },
      "/telemetry/ingest": { post: { summary: "Ingest telemetry sample", responses: { "202": { description: "Accepted" } } } },
      "/can/filters": {
        get: { summary: "List CAN filters", responses: { "200": { description: "Filters" } } },
        post: { summary: "Create CAN filter", responses: { "201": { description: "Created" } } },
      },
      "/can/filters/{id}": { delete: { summary: "Delete CAN filter", responses: { "204": { description: "Deleted" } } } },
      "/can/frames": { get: { summary: "Recent CAN frames", responses: { "200": { description: "Frames" } } } },
      "/can/frames/send": { post: { summary: "Send CAN frame", responses: { "202": { description: "Accepted" } } } },
      "/commands": { get: { summary: "Recent commands", responses: { "200": { description: "Commands" } } } },
      "/commands/history": { get: { summary: "Command history", responses: { "200": { description: "History" } } } },
      "/commands/buttons": { post: { summary: "Button command", responses: { "202": { description: "Accepted" } } } },
      "/commands/drive-mode": { post: { summary: "Drive mode command", responses: { "202": { description: "Accepted" } } } },
      "/commands/igla/valet": { post: { summary: "Igla valet command", responses: { "202": { description: "Accepted" } } } },
      "/commands/virtual-cockpit/message": {
        post: { summary: "Virtual cockpit message command", responses: { "202": { description: "Accepted" } } },
      },
      "/config": {
        get: { summary: "Get runtime config", responses: { "200": { description: "Config" } } },
        patch: { summary: "Patch runtime config", responses: { "200": { description: "Updated config" } } },
      },
      "/diagnostics": { get: { summary: "Diagnostics snapshot", responses: { "200": { description: "Diagnostics" } } } },
    },
  },
  apis: [],
});
