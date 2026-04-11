# Webapp (Modern API + UI)

This folder contains:

- `backend/`: TypeScript Express API exposing all operational endpoints.
- `frontend/`: React + Vite UI consuming those endpoints.

## Run backend

```bash
cd webapp/backend
npm install
npm run dev
```

Backend default URL: `http://localhost:3000`

### Backend docs

- Swagger UI: `http://localhost:3000/docs`
- OpenAPI JSON: `http://localhost:3000/openapi.json`

## Run frontend

```bash
cd webapp/frontend
npm install
npm run dev
```

Frontend default URL: `http://localhost:5173`

## API endpoints

- `GET /api/v1/health`
- `GET /api/v1/status`
- `GET /api/v1/telemetry`
- `GET /api/v1/telemetry/history?limit=100`
- `POST /api/v1/telemetry/ingest`
- `GET /api/v1/can/filters`
- `POST /api/v1/can/filters`
- `DELETE /api/v1/can/filters/:id`
- `GET /api/v1/can/frames?limit=200`
- `POST /api/v1/can/frames/send`
- `GET /api/v1/commands?limit=100`
- `GET /api/v1/commands/history?limit=100`
- `POST /api/v1/commands/buttons`
- `POST /api/v1/commands/drive-mode`
- `POST /api/v1/commands/igla/valet`
- `POST /api/v1/commands/virtual-cockpit/message`
- `GET /api/v1/config`
- `PATCH /api/v1/config`
- `GET /api/v1/diagnostics`

## Persistence

State is persisted to disk in backend:

- default file: `webapp/backend/data/state.json`
- configurable via `DATA_FILE_PATH`

Persisted model includes:

- status
- telemetry history
- CAN frames
- command history
- filters
- config/runtime mode

## Transport bridge

The backend uses a bridge abstraction for runtime command/frame dispatch:

- mock mode (default): no external dependency
- HTTP bridge mode: forwards to an external bridge service

Environment variables:

- `RUNTIME_MODE=mock|hardware`
- `BRIDGE_BASE_URL=http://127.0.0.1:8080`
- `BRIDGE_TIMEOUT_MS=3000`

When `RUNTIME_MODE=hardware`, backend bridge forwarding is enabled (HTTP mode).
