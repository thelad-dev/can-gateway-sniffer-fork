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
- `GET /api/v1/telemetry/history`
- `GET /api/v1/can/frames/recent`
- `POST /api/v1/can/frames/send`
- `DELETE /api/v1/can/frames/recent`
- `GET /api/v1/can/filters`
- `PUT /api/v1/can/filters`
- `GET /api/v1/commands`
- `POST /api/v1/commands`
- `GET /api/v1/config`
- `PATCH /api/v1/config`
- `GET /api/v1/diagnostics`

## Notes

- API is structured for easy integration with real hardware transport:
  - replace internals in `backend/src/services/hardwareClient.ts`.
- In current form, the backend keeps an in-memory state model and command/event history for development and integration.
