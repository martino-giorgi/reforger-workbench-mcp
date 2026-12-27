import type { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import { z } from "zod";
import type { Config } from "../config.js";
import type { WorkbenchClient } from "../workbench/client.js";
import { activeLogPath, logSize, readLogFrom } from "../workbench/logs.js";
import { formatConnectionStatus, requirePlayMode } from "../workbench/status.js";
import { formatDialog, scanWorkbenchWindows } from "../workbench/windows.js";

const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

const ENTRY = "EMCP_Run";
const WRAP_HEAD = `void ${ENTRY}(EMCP_WB_ExecContext ctx)\n{\n`;
/** Lines the wrapper puts before the caller's first line. */
const WRAP_LINES = 2;

interface ExecResult {
  status: string;
  message?: string;
  output?: string;
  error?: string;
  errorLine?: number;
  kept?: number;
}

/**
 * A script fault at runtime (null access, bad cast, division by zero) does not fail the
 * call: the VM logs "Virtual Machine Exception" with the reason and a stack, abandons the
 * statement and carries on. Without reading the log a broken snippet looks like a success.
 */
function vmExceptions(logText: string): string[] {
  const lines = logText.split(/\r?\n/);
  const blocks: string[] = [];
  for (let i = 0; i < lines.length; i++) {
    if (!lines[i].includes("Virtual Machine Exception")) continue;
    const block = [lines[i].trim()];
    for (let j = i + 1; j < lines.length && block.length < 14; j++) {
      const next = lines[j];
      if (/^\d\d:\d\d:\d\d\.\d+\s+\S/.test(next) && !/SCRIPT/.test(next)) break;
      if (next.includes("Virtual Machine Exception")) break;
      if (next.trim()) block.push(next.trim());
      i = j;
    }
    blocks.push(block.join("\n"));
    if (blocks.length >= 3) break;
  }
  return blocks;
}

export async function runScript(
  client: WorkbenchClient,
  config: Config,
  code: string,
  opts: { arg?: string; keep?: boolean; timeout?: number } = {}
): Promise<{ ok: boolean; text: string; output: string }> {
  const wrapped = !code.includes(`${ENTRY}(`);
  const source = wrapped ? `${WRAP_HEAD}${code}\n}\n` : code;

  const log = await activeLogPath(config, "console");
  const before = logSize(log);

  const result = await client.call<ExecResult & Record<string, unknown>>(
    "EMCP_WB_Exec",
    { code: source, arg: opts.arg ?? "", keep: opts.keep ? 1 : 0 },
    { timeout: opts.timeout ?? 60_000, tolerateErrorStatus: true }
  );

  const output = (result.output ?? "").trimEnd();

  if (result.status === "compileError") {
    // The engine counts lines from 0; take the wrapper's own lines back out
    const engineLine = (result.errorLine ?? 0) + 1;
    const line = wrapped ? engineLine - WRAP_LINES : engineLine;
    const lines = code.split(/\r?\n/);
    const quoted = line >= 1 && line <= lines.length ? `\n> ${lines[line - 1].trim()}` : "";
    return { ok: false, output, text: `**Compile error** at line ${line}: ${result.error}${quoted}\nNothing was executed.` };
  }

  if (result.status !== "ok") {
    return { ok: false, output, text: `**Not executed:** ${result.message ?? "unknown error"}${output ? `\n\`\`\`\n${output}\n\`\`\`` : ""}` };
  }

  // Give the log a moment to receive what the script printed, then look for faults
  await sleep(150);
  const faults = log ? vmExceptions(readLogFrom(log, before)) : [];
  const parts: string[] = [];
  parts.push(faults.length ? "**Executed with script faults**" : "**Executed**");
  if (output) parts.push("```\n" + output + "\n```");
  else parts.push("(no output: report with `ctx.Out(...)`)");
  if (faults.length) {
    parts.push(
      `**Virtual Machine Exception** — the faulting statement was abandoned and the rest still ran:\n\`\`\`\n${faults.join("\n---\n")}\n\`\`\``
    );
  }
  if (opts.keep) parts.push(`Module kept alive (${result.kept ?? "?"} kept). Free with action "release".`);
  return { ok: faults.length === 0, output, text: parts.join("\n") };
}

export function registerWbRuntime(server: McpServer, client: WorkbenchClient, config: Config): void {
  // ---------------------------------------------------------------- wb_exec
  server.registerTool(
    "wb_exec",
    {
      description:
        "Run Enforce Script in the running Workbench right now, in edit mode or play mode, with NO reload: the text is compiled into a throw-away module that sees every game and Workbench class. " +
        "The universal tool for inspecting and driving the editor or the running game when no dedicated tool exists: read any component, call any method, spawn, modify, query.\n" +
        "Write plain statements; they run inside `void EMCP_Run(EMCP_WB_ExecContext ctx)`. Report with `ctx.Out(string)`; `ctx.arg` is the `arg` string you pass. " +
        "To declare classes or helper functions, give the whole script and define `void EMCP_Run(EMCP_WB_ExecContext ctx)` yourself.\n" +
        "A compile error returns the message and line and executes nothing. A runtime fault (null access) is reported from the log.\n" +
        "keep=true keeps the module loaded after the call — REQUIRED if the code registers callbacks (GetGame().GetCallqueue().CallLater, ScriptInvoker.Insert), otherwise the engine later calls freed code. action=release frees all kept modules (calling their optional `void EMCP_Stop()` first).\n" +
        "Useful entry points: `GetGame()` (GetWorld, GetPlayerController().GetControlledEntity(), GetPlayerManager, GetMenuManager, GetInputManager, GetCallqueue), `Workbench.GetModule(WorldEditor).GetApi()` (WorldEditorAPI, edit mode), `entity.FindComponent(Type)`. " +
        "Enforce reminders: no ternary operator; `int + string` does not compile (use `.ToString()` or start with a string); variables are function-scoped (no reuse of a name in sibling blocks); string methods like ToLower() modify in place.",
      inputSchema: {
        action: z.enum(["run", "release"]).default("run").describe("run (default) or release the kept modules"),
        code: z.string().optional().describe("Enforce Script: plain statements, or a full script defining void EMCP_Run(EMCP_WB_ExecContext ctx)"),
        arg: z.string().optional().describe("String available to the script as ctx.arg"),
        keep: z.boolean().default(false).describe("Keep the compiled module alive (needed for callbacks)"),
      },
    },
    async ({ action, code, arg, keep }) => {
      try {
        if (action === "release") {
          const r = await client.call<Record<string, unknown>>("EMCP_WB_Exec", { action: "release" });
          return { content: [{ type: "text" as const, text: `${r.message ?? "Released"}${formatConnectionStatus(client)}` }] };
        }
        if (!code || !code.trim()) {
          return { content: [{ type: "text" as const, text: "Error: `code` is required." }], isError: true };
        }
        const result = await runScript(client, config, code, { arg, keep });
        return { content: [{ type: "text" as const, text: result.text + formatConnectionStatus(client) }], isError: !result.ok };
      } catch (e) {
        const msg = e instanceof Error ? e.message : String(e);
        return { content: [{ type: "text" as const, text: `Error running script: ${msg}${formatConnectionStatus(client)}` }], isError: true };
      }
    }
  );

  // ---------------------------------------------------------------- wb_input
  server.registerTool(
    "wb_input",
    {
      description:
        "Simulate the player's input in play mode: walk, look, aim, fire, jump, drive. Input actions are fed to the engine every frame, as if the keys were held; no window focus is needed and no real key is pressed. Everything expires by itself.\n" +
        "- hold: keep analog/held actions at a value for some seconds, several at once. The call waits until they expire and reports how far the player moved.\n" +
        "- press: a short press (default ONE frame — toggles such as crouch fire twice on longer presses).\n" +
        "- release: stop all simulated input now.  - status: what is held.  - list: engine action names matching a filter (671 exist).\n" +
        "- context: keep an input context active (vehicles need 'CarContext' while driving).\n" +
        "Common actions — move: CharacterForward (value -1 = backward), CharacterRight (-1 = left), CharacterSprint. Look: CharacterAimRight / CharacterAimLeft / CharacterAimUp / CharacterAimDown. " +
        "Buttons: CharacterJump, CharacterCrouch, CharacterProne, CharacterStand, CharacterRaiseWeapon, CharacterWeaponADS, CharacterReload, CharacterFire, CharacterAction (use/interact). " +
        "Vehicle: CarThrust, CarBrake, CarSteering, CarHandBrake. Use list to find others.",
      inputSchema: {
        action: z.enum(["hold", "press", "release", "status", "list", "context"]),
        holds: z
          .array(z.object({ action: z.string(), value: z.number().default(1), seconds: z.number().positive().max(30) }))
          .optional()
          .describe("hold: the actions to hold"),
        name: z.string().optional().describe("press: action name. context: context name. list: filter text"),
        frames: z.number().int().min(1).max(600).default(1).describe("press: how many frames"),
        seconds: z.number().positive().max(120).default(10).describe("context: how long to keep it active"),
        wait: z.boolean().default(true).describe("hold/press: wait until the input has expired and report the movement"),
      },
    },
    async ({ action, holds, name, frames, seconds, wait }) => {
      const modeErr = await requirePlayMode(client, `simulate input (${action})`);
      if (modeErr) {
        return { content: [{ type: "text" as const, text: modeErr + formatConnectionStatus(client) }], isError: true };
      }
      try {
        const position = async (): Promise<number[] | null> => {
          const s = await client.call<Record<string, unknown>>("EMCP_WB_Game", { action: "status" }, { tolerateErrorStatus: true });
          const m = /pos (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)/.exec(String(s.data ?? ""));
          return m ? [Number(m[1]), Number(m[2]), Number(m[3])] : null;
        };

        let data = "";
        let waitMs = 0;
        if (action === "hold") {
          if (!holds?.length) throw new Error("`holds` is required for hold.");
          data = holds.map((h) => `${h.action.trim()} ${h.value} ${h.seconds}`).join(";");
          waitMs = Math.max(...holds.map((h) => h.seconds)) * 1000 + 250;
        } else if (action === "press") {
          if (!name) throw new Error("`name` (the action) is required for press.");
          data = `${name.trim()} ${frames}`;
          waitMs = 400;
        } else if (action === "context") {
          if (!name) throw new Error("`name` (the context) is required for context.");
          data = `${name.trim()} ${seconds}`;
        } else if (action === "list") {
          data = name ?? "";
        }

        const measure = wait && (action === "hold" || action === "press");
        const start = measure ? await position() : null;
        const result = await client.call<Record<string, unknown>>("EMCP_WB_Input", { action, data });
        const lines: string[] = [`**input ${action}** — ${result.message ?? "done"}`];
        if (typeof result.data === "string" && result.data.trim()) lines.push("```\n" + result.data.trimEnd() + "\n```");

        if (measure) {
          await sleep(waitMs);
          const end = await position();
          if (start && end) {
            const dx = end[0] - start[0];
            const dz = end[2] - start[2];
            const dist = Math.hypot(dx, dz);
            lines.push(
              `Player: ${start.map((n) => n.toFixed(1)).join(" ")} → ${end.map((n) => n.toFixed(1)).join(" ")} ` +
                `(moved ${dist.toFixed(2)} m on the ground, ${(end[1] - start[1]).toFixed(2)} m in height)`
            );
          }
        }
        return { content: [{ type: "text" as const, text: lines.join("\n") + formatConnectionStatus(client) }] };
      } catch (e) {
        const msg = e instanceof Error ? e.message : String(e);
        return { content: [{ type: "text" as const, text: `Error simulating input: ${msg}${formatConnectionStatus(client)}` }], isError: true };
      }
    }
  );

  // ---------------------------------------------------------------- wb_wait
  server.registerTool(
    "wb_wait",
    {
      description:
        "Wait until something is true, instead of sleeping for a guessed time. Conditions:\n" +
        "- mode: Workbench reports `value` = edit | play.\n" +
        "- player: the player has a controlled entity in play mode (spawn finished).\n" +
        "- log: a line matching the regex `value` appears in console.log after the call started (or since the last wb_log mark with sinceMark).\n" +
        "- script: the Enforce expression `value` evaluates to true in the running Workbench (e.g. `GetGame().GetWorld().FindEntityByName(\"Gate\") != null`).\n" +
        "Returns as soon as the condition holds. On timeout it says what it last observed. It ends early, with the dialog's text, if a modal dialog blocks Workbench or the process disappears.",
      inputSchema: {
        condition: z.enum(["mode", "player", "log", "script"]),
        value: z.string().optional().describe("mode: edit|play. log: regex. script: boolean Enforce expression"),
        timeout: z.number().positive().max(600).default(60).describe("Seconds to wait at most"),
        interval: z.number().min(0.2).max(30).default(1).describe("Seconds between checks"),
      },
    },
    async ({ condition, value, timeout, interval }) => {
      if (condition !== "player" && !value) {
        return { content: [{ type: "text" as const, text: `Error: \`value\` is required for condition "${condition}".` }], isError: true };
      }
      const started = Date.now();
      const deadline = started + timeout * 1000;
      const log = condition === "log" ? await activeLogPath(config, "console") : null;
      const logFrom = logSize(log);
      let regex: RegExp | null = null;
      if (condition === "log") {
        try {
          regex = new RegExp(value!, "i");
        } catch (e) {
          return { content: [{ type: "text" as const, text: `Error: invalid regex: ${e instanceof Error ? e.message : e}` }], isError: true };
        }
      }

      let observed = "nothing yet";
      let checks = 0;
      const done = (text: string, isError = false) => ({
        content: [{ type: "text" as const, text: text + formatConnectionStatus(client) }],
        isError,
      });

      while (Date.now() < deadline) {
        checks++;
        try {
          if (condition === "mode") {
            const state = await client.refreshState();
            observed = state.connected ? `mode ${state.mode}` : "Workbench not answering";
            if (state.connected && state.mode === value) return done(`**Condition met** after ${((Date.now() - started) / 1000).toFixed(1)} s: ${observed}`);
          } else if (condition === "player") {
            const s = await client.call<Record<string, unknown>>("EMCP_WB_Game", { action: "status" }, { tolerateErrorStatus: true, skipAutoLaunch: true, timeout: 5000 });
            observed = String(s.status === "ok" ? s.data : s.message);
            if (s.status === "ok") return done(`**Condition met** after ${((Date.now() - started) / 1000).toFixed(1)} s: ${observed}`);
          } else if (condition === "log" && log && regex) {
            const text = readLogFrom(log, logFrom);
            const hit = text.split(/\r?\n/).find((l) => regex!.test(l));
            observed = `${text.split(/\r?\n/).length - 1} new log line(s), no match`;
            if (hit) return done(`**Condition met** after ${((Date.now() - started) / 1000).toFixed(1)} s:\n\`\`\`\n${hit.trim()}\n\`\`\``);
          } else if (condition === "script") {
            const r = await runScript(client, config, `bool emcpResult = (${value});\nctx.Out(emcpResult.ToString());`, { timeout: 10_000 });
            if (r.text.startsWith("**Compile error**")) return done(`The condition does not compile.\n${r.text}`, true);
            observed = r.output || r.text;
            if (r.output.trim() === "true") return done(`**Condition met** after ${((Date.now() - started) / 1000).toFixed(1)} s (${checks} check(s)).`);
          }
        } catch (e) {
          observed = e instanceof Error ? e.message.split("\n")[0] : String(e);
        }

        // Do not sit out the timeout in front of a dialog
        if (checks % 3 === 0) {
          const scan = await scanWorkbenchWindows();
          if (scan && scan.processes.length === 0) return done(`**Stopped waiting:** the Workbench process is gone. Last observed: ${observed}`, true);
          if (scan && scan.dialogs.length > 0) {
            return done(`**Stopped waiting:** Workbench is blocked by a dialog: ${scan.dialogs.map(formatDialog).join("; ")}\nLast observed: ${observed}`, true);
          }
        }
        await sleep(interval * 1000);
      }
      return done(`**Timed out** after ${timeout} s (${checks} check(s)). Last observed: ${observed}`, true);
    }
  );
}
