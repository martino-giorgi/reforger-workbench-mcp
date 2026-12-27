/**
 * Reads the Workbench log files (console.log, script.log, error.log of the newest
 * logs_* session folder) so that errors can be read back without anyone pasting them.
 */

import { closeSync, existsSync, openSync, readdirSync, readSync, statSync } from "node:fs";
import { join, resolve } from "node:path";
import type { Config } from "../config.js";
import { scanWorkbenchWindows } from "./windows.js";

export type LogFile = "console" | "script" | "error";

/** Folder that holds the logs_YYYY-MM-DD_HH-MM-SS session folders. */
export function logsRoot(config: Config): string {
  return resolve(config.projectPath, "..", "logs");
}

/** Newest session folder, i.e. the running (or last run) Workbench. Names sort chronologically. */
export function latestLogDir(config: Config): string | null {
  const root = logsRoot(config);
  if (!existsSync(root)) return null;
  const names = readdirSync(root, { withFileTypes: true })
    .filter((e) => e.isDirectory() && e.name.startsWith("logs_"))
    .map((e) => e.name)
    .sort();
  // The newest folder by name is not always the running Workbench: a command-line build
  // started later gets a newer folder and then exits. Among the recent folders take the
  // one whose console.log was written last.
  let best: string | null = null;
  let bestTime = -1;
  for (const name of names.slice(-8)) {
    const console = join(root, name, "console.log");
    if (!existsSync(console)) continue;
    const time = statSync(console).mtimeMs;
    if (time >= bestTime) {
      best = join(root, name);
      bestTime = time;
    }
  }
  return best;
}

export function logPath(config: Config, file: LogFile): string | null {
  const dir = latestLogDir(config);
  if (!dir) return null;
  const path = join(dir, `${file}.log`);
  return existsSync(path) ? path : null;
}

export function logSize(path: string | null): number {
  if (!path || !existsSync(path)) return 0;
  return statSync(path).size;
}

/** Text of a log from a byte offset to the end (capped to the last maxBytes). */
export function readLogFrom(path: string, offset: number, maxBytes = 4 * 1024 * 1024): string {
  const size = statSync(path).size;
  let start = Math.max(0, Math.min(offset, size));
  if (size - start > maxBytes) start = size - maxBytes;
  const length = size - start;
  if (length <= 0) return "";
  const buf = Buffer.alloc(length);
  const fd = openSync(path, "r");
  try {
    readSync(fd, buf, 0, length, start);
  } finally {
    closeSync(fd);
  }
  return buf.toString("utf8");
}

export interface LogFilter {
  level?: "all" | "warnings" | "errors";
  contains?: string;
  ignore?: string[];
}

const ERROR_RE = /\(E\)\s*:|Can't compile/;
const WARNING_RE = /\(W\)\s*:/;

export function filterLog(text: string, filter: LogFilter): string[] {
  let contains: RegExp | null = null;
  if (filter.contains) {
    try {
      contains = new RegExp(filter.contains, "i");
    } catch {
      contains = new RegExp(filter.contains.replace(/[.*+?^${}()|[\]\\]/g, "\\$&"), "i");
    }
  }
  const ignore = (filter.ignore ?? []).map((s) => s.toLowerCase());
  const out: string[] = [];
  for (const raw of text.split(/\r?\n/)) {
    const line = raw.trimEnd();
    if (!line) continue;
    if (filter.level === "errors" && !ERROR_RE.test(line)) continue;
    if (filter.level === "warnings" && !ERROR_RE.test(line) && !WARNING_RE.test(line)) continue;
    if (contains && !contains.test(line)) continue;
    const lower = line.toLowerCase();
    if (ignore.some((i) => lower.includes(i))) continue;
    out.push(line);
  }
  return out;
}

/** Collapse runs of identical messages (ignoring the timestamp) into "line  (xN)". */
export function collapseRepeats(lines: string[]): string[] {
  const out: string[] = [];
  const key = (l: string) => l.replace(/^\d\d:\d\d:\d\d\.\d+\s*/, "");
  let i = 0;
  while (i < lines.length) {
    let n = 1;
    while (i + n < lines.length && key(lines[i + n]) === key(lines[i])) n++;
    out.push(n > 1 ? `${lines[i]}  (x${n})` : lines[i]);
    i += n;
  }
  return out;
}

/**
 * Log folder of the Workbench that is running right now: the folder is named after the
 * moment the process started, so it can be matched to the process. Falls back to
 * latestLogDir() when no Workbench runs or no folder matches.
 */
export async function activeLogDir(config: Config): Promise<string | null> {
  const root = logsRoot(config);
  const scan = await scanWorkbenchWindows();
  if (scan && scan.processes.length > 0 && existsSync(root)) {
    let best: string | null = null;
    let bestDelta = 60_000;
    for (const entry of readdirSync(root, { withFileTypes: true })) {
      const m = /^logs_(\d{4})-(\d\d)-(\d\d)_(\d\d)-(\d\d)-(\d\d)$/.exec(entry.name);
      if (!entry.isDirectory() || !m) continue;
      const stamp = new Date(+m[1], +m[2] - 1, +m[3], +m[4], +m[5], +m[6]).getTime();
      for (const proc of scan.processes) {
        const delta = Math.abs(stamp - new Date(proc.started).getTime());
        if (delta < bestDelta) {
          best = join(root, entry.name);
          bestDelta = delta;
        }
      }
    }
    if (best) return best;
  }
  return latestLogDir(config);
}

export async function activeLogPath(config: Config, file: LogFile): Promise<string | null> {
  const dir = await activeLogDir(config);
  if (!dir) return null;
  const path = join(dir, `${file}.log`);
  return existsSync(path) ? path : null;
}

export interface LogGroup {
  count: number;
  sample: string;
}

export interface LogSummary {
  lines: number;
  verdict: "clean" | "warnings" | "errors" | "broken";
  compileErrors: string[];
  faults: number;
  errors: LogGroup[];
  errorLines: number;
  warnings: LogGroup[];
  warningLines: number;
  noiseLines: number;
}

/** Messages every Reforger session prints and nobody can fix from a mod. */
export const KNOWN_NOISE = [
  "Wrong GUID/name for resource",
  "Leaked 'EMCP_WB_",
  "PATHFINDING",
  "has invalid slot GridWidgetSlot",
];

/** Same message, different numbers and names: one group. */
function shapeOf(line: string): string {
  return line
    .replace(/^\d\d:\d\d:\d\d\.\d+\s*/, "")
    .replace(/"[^"]*"/g, '"…"')
    .replace(/'[^']*'/g, "'…'")
    .replace(/\{[0-9A-F]{16}\}/g, "{…}")
    .replace(/-?\d+(\.\d+)?/g, "#")
    .replace(/\s+/g, " ")
    .trim();
}

function groupLines(lines: string[], cap: number): LogGroup[] {
  const groups = new Map<string, LogGroup>();
  for (const line of lines) {
    const key = shapeOf(line);
    const g = groups.get(key);
    if (g) g.count++;
    else groups.set(key, { count: 1, sample: line.trim() });
  }
  return [...groups.values()].sort((a, b) => b.count - a.count).slice(0, cap);
}

/**
 * Turn a stretch of log into a verdict: what is broken, grouped and counted, instead of
 * a wall of lines. Order of judgement: compile errors and script faults first (the code
 * does not work), then other errors, then warnings; known noise never counts.
 */
export function summarizeLog(text: string, extraNoise: string[] = []): LogSummary {
  const noise = [...KNOWN_NOISE, ...extraNoise].map((n) => n.toLowerCase());
  const all = text.split(/\r?\n/).filter((l) => l.trim() !== "");
  const errors: string[] = [];
  const warnings: string[] = [];
  const compileErrors: string[] = [];
  let faults = 0;
  let noiseLines = 0;
  for (const line of all) {
    const isError = ERROR_RE.test(line);
    const isWarning = WARNING_RE.test(line);
    if (!isError && !isWarning) continue;
    if (line.includes("Virtual Machine Exception")) {
      faults++;
      errors.push(line);
      continue;
    }
    if (/Can't compile|SCRIPT\s+\(E\).*@"[^"]+\.c,\d+"/.test(line)) {
      compileErrors.push(line.trim());
      continue;
    }
    const lower = line.toLowerCase();
    if (noise.some((n) => lower.includes(n))) {
      noiseLines++;
      continue;
    }
    if (isError) errors.push(line);
    else warnings.push(line);
  }
  let verdict: LogSummary["verdict"] = "clean";
  if (compileErrors.length > 0 || faults > 0) verdict = "broken";
  else if (errors.length > 0) verdict = "errors";
  else if (warnings.length > 0) verdict = "warnings";
  return {
    lines: all.length,
    verdict,
    compileErrors: compileErrors.slice(0, 30),
    faults,
    errors: groupLines(errors, 25),
    errorLines: errors.length,
    warnings: groupLines(warnings, 15),
    warningLines: warnings.length,
    noiseLines,
  };
}
