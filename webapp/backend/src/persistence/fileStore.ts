import fs from "node:fs";
import path from "node:path";

import { config } from "../config.js";
import type { PersistedState } from "../types/api.js";

function ensureDirFor(filePath: string): void {
  const dir = path.dirname(filePath);
  if (!fs.existsSync(dir)) {
    fs.mkdirSync(dir, { recursive: true });
  }
}

export const fileStore = {
  load(defaults: PersistedState): PersistedState {
    try {
      if (!fs.existsSync(config.dataFilePath)) {
        return defaults;
      }
      const raw = fs.readFileSync(config.dataFilePath, "utf-8");
      return { ...defaults, ...(JSON.parse(raw) as PersistedState) };
    } catch {
      return defaults;
    }
  },
  save(snapshot: PersistedState): void {
    ensureDirFor(config.dataFilePath);
    fs.writeFileSync(config.dataFilePath, JSON.stringify(snapshot, null, 2), "utf-8");
  },
};
