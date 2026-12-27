/**
 * Looks at the Workbench from the outside: its processes, its windows and, above all,
 * the dialogs that block it.
 *
 * A modal dialog ("Missing Addon", "Script Authorization Required", "save changes?")
 * freezes the NET API: every call just times out, and from inside the protocol there is
 * no way to tell why. This reads the dialogs through Windows UI Automation (it works for
 * both native message boxes and Workbench's Qt dialogs) and can press one of their buttons.
 */

import { execFile } from "node:child_process";
import { existsSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

export interface WorkbenchProcess {
  pid: number;
  title: string;
  responding: boolean;
  started: string;
}

export interface WorkbenchDialog {
  pid: number;
  title: string;
  native: boolean;
  text: string[];
  buttons: string[];
}

export interface WorkbenchWindows {
  processes: WorkbenchProcess[];
  windows: Array<{ pid: number; title: string; enabled: boolean }>;
  dialogs: WorkbenchDialog[];
  clicked: { dialog: string; button: string } | null;
}

const SCRIPT = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..", "scripts", "wb-windows.ps1");

/** PowerShell hands back a bare object instead of a one-element array. */
function asArray<T>(value: T | T[] | null | undefined): T[] {
  if (value === null || value === undefined) return [];
  return Array.isArray(value) ? value : [value];
}

/**
 * List Workbench processes, windows and dialogs; optionally press a dialog button.
 * Never throws: on a platform or setup where the scan cannot run it resolves to null.
 */
export function scanWorkbenchWindows(click?: { button: string; title?: string }): Promise<WorkbenchWindows | null> {
  if (process.platform !== "win32" || !existsSync(SCRIPT)) return Promise.resolve(null);

  const args = ["-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", SCRIPT];
  if (click) {
    args.push("-Click", click.button);
    if (click.title) args.push("-Title", click.title);
  }

  return new Promise((done) => {
    execFile("powershell.exe", args, { timeout: 20_000, windowsHide: true }, (err, stdout) => {
      if (err) return done(null);
      try {
        const raw = JSON.parse(stdout.trim()) as Record<string, unknown>;
        done({
          processes: asArray(raw.processes as WorkbenchProcess[]),
          windows: asArray(raw.windows as WorkbenchWindows["windows"]),
          dialogs: asArray(raw.dialogs as WorkbenchDialog[]).map((d) => ({
            ...d,
            text: asArray(d.text),
            buttons: asArray(d.buttons),
          })),
          clicked: (raw.clicked as WorkbenchWindows["clicked"]) ?? null,
        });
      } catch {
        done(null);
      }
    });
  });
}

/** One dialog as a short human-readable block. */
export function formatDialog(d: WorkbenchDialog): string {
  const text = d.text.filter((t) => t.trim() !== "").join(" / ");
  const buttons = d.buttons.length ? ` — buttons: ${d.buttons.map((b) => `[${b}]`).join(" ")}` : "";
  return `"${d.title}"${text ? `: ${text}` : ""}${buttons}`;
}

/**
 * Explain a call that got no answer: is Workbench gone, hung, or waiting on a dialog?
 * Returns an empty string when there is nothing useful to add.
 */
export async function explainUnresponsive(): Promise<string> {
  const scan = await scanWorkbenchWindows();
  if (!scan) return "";
  if (scan.processes.length === 0) return "\nNo Workbench process is running.";
  if (scan.dialogs.length > 0) {
    return (
      `\nWorkbench is blocked by ${scan.dialogs.length === 1 ? "a dialog" : "dialogs"}: ` +
      scan.dialogs.map(formatDialog).join("; ") +
      `. Answer it with \`wb_dialogs\` (action "click"), or ask the user.`
    );
  }
  if (scan.processes.some((p) => !p.responding)) {
    return "\nThe Workbench window is not responding (busy loading or compiling?). Wait and retry.";
  }
  return "";
}

/** Exposed for the bundled-script check in diagnostics. */
export const WINDOWS_SCRIPT_PATH = SCRIPT;
export const WINDOWS_SCRIPT_DIR = join(SCRIPT, "..");
