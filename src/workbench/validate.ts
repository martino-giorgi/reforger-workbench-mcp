/**
 * Script validation through the built-in NET API function "ValidateScripts".
 *
 * It compiles the scripts as they are on disk and returns the errors with file and line,
 * WITHOUT touching the script VM that is loaded: nothing is reloaded, the handlers keep
 * working. That makes it the safe check to run before a reload — a reload of scripts
 * that do not compile takes the NET API handlers down with it.
 */

import type { WorkbenchClient } from "./client.js";

export interface ScriptIssue {
  error: string;
  file: string;
  fileAbs?: string;
  addon?: string;
  line?: number;
}

export interface ValidationResult {
  success: boolean;
  errors: ScriptIssue[];
  warnings: ScriptIssue[];
}

export async function validateScripts(client: WorkbenchClient, configuration = "WORKBENCH"): Promise<ValidationResult> {
  const raw = await client.call<Record<string, unknown>>(
    "ValidateScripts",
    { Configuration: configuration },
    { timeout: 180_000, skipAutoLaunch: true }
  );
  const list = (value: unknown): ScriptIssue[] =>
    Array.isArray(value) ? (value.filter((v) => v && typeof v === "object") as ScriptIssue[]) : [];
  const errors = list(raw.Errors);
  return { success: raw.Success === true && errors.length === 0, errors, warnings: list(raw.Warnings) };
}

export function formatIssue(issue: ScriptIssue): string {
  const where = `${issue.file}${issue.line !== undefined ? `:${issue.line}` : ""}`;
  return `${where} — ${issue.error}${issue.addon ? ` [${issue.addon}]` : ""}`;
}

/** Warnings of the base game are noise for someone working on a mod. */
export function ownWarnings(warnings: ScriptIssue[]): ScriptIssue[] {
  return warnings.filter((w) => w.addon !== undefined && w.addon !== "ArmaReforger" && w.addon !== "core");
}
