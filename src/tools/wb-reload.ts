import type { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import { z } from "zod";
import type { Config } from "../config.js";
import type { WorkbenchClient } from "../workbench/client.js";
import { WorkbenchError } from "../workbench/client.js";
import { collapseRepeats, filterLog, activeLogPath, logSize, readLogFrom } from "../workbench/logs.js";
import { formatConnectionStatus, waitForMode } from "../workbench/status.js";
import { explainUnresponsive, formatDialog, scanWorkbenchWindows } from "../workbench/windows.js";
import { formatIssue, ownWarnings, validateScripts } from "../workbench/validate.js";

const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

/**
 * Reloading right after leaving play mode crashes Workbench (seen repeatedly at ~5 s,
 * never at 20 s): the game world is still being torn down.
 */
const SETTLE_AFTER_STOP_MS = 20_000;
const RELOAD_TIMEOUT_MS = 180_000;
/** The reload kills the handler that asked for it mid-call: Workbench logs its objects as leaked. */
const OWN_NOISE = ["Leaked 'EMCP_WB_Reload"];

export function registerWbReload(server: McpServer, client: WorkbenchClient, config: Config): void {
  server.registerTool(
    "wb_validate_scripts",
    {
      description:
        "Compile-check all scripts as they are on disk, in the running Workbench, and return the errors with file and line. " +
        "Nothing is reloaded and the running game/editor is not touched, so it is safe at any time (also in play mode) and much faster than a reload. " +
        "Use it after every script edit, before wb_reload. Warnings of the base game are hidden unless allWarnings is set.",
      inputSchema: {
        configuration: z
          .enum(["WORKBENCH", "PC", "PLAYSTATION", "XBOX"])
          .default("WORKBENCH")
          .describe("Script configuration to compile for. WORKBENCH includes the WorkbenchGame scripts; PC is what a game client/server compiles."),
        allWarnings: z.boolean().default(false).describe("Also list the warnings of the base game"),
      },
    },
    async ({ configuration, allWarnings }) => {
      try {
        const check = await validateScripts(client, configuration);
        const warnings = allWarnings ? check.warnings : ownWarnings(check.warnings);
        const lines: string[] = [];
        lines.push(
          check.errors.length === 0
            ? `**Scripts compile** (${configuration}).`
            : `**${check.errors.length} script error(s)** (${configuration}):`
        );
        for (const e of check.errors.slice(0, 80)) lines.push(`- ${formatIssue(e)}`);
        if (warnings.length > 0) {
          lines.push(`\n**${warnings.length} warning(s)${allWarnings ? "" : " in mods"}:**`);
          for (const w of warnings.slice(0, 60)) lines.push(`- ${formatIssue(w)}`);
        } else if (check.warnings.length > 0) {
          lines.push(`\nNo warnings in mods (${check.warnings.length} in the base game, hidden).`);
        }
        return {
          content: [{ type: "text" as const, text: lines.join("\n") + formatConnectionStatus(client) }],
          isError: check.errors.length > 0,
        };
      } catch (e) {
        const msg = e instanceof Error ? e.message : String(e);
        return {
          content: [{ type: "text" as const, text: `Error validating scripts: ${msg}${formatConnectionStatus(client)}` }],
          isError: true,
        };
      }
    }
  );

  server.registerTool(
    "wb_reload",
    {
      description:
        "Recompile and reload all scripts (game and Workbench ones) in the running Workbench, then report the script errors it produced. " +
        "Use after editing .c files: play mode does NOT pick up script changes by itself. " +
        "Handles the whole sequence: leaves play mode if needed (and waits for it to settle), saves the world first so the 'save changes?' dialog cannot block the reload, " +
        "reloads through the built-in ReloadScripts (which also registers NET API handler classes added since Workbench started), then returns the new error lines of the log. " +
        "New prefab classes and new input configs can still need a full Workbench restart.",
      inputSchema: {
        save: z.boolean().default(true).describe("Save the world before reloading (default true). With false, unsaved changes open a blocking dialog."),
        play: z.boolean().default(false).describe("Enter play mode once the reload is done"),
        validate: z
          .boolean()
          .default(true)
          .describe("Compile-check the scripts first and do not reload if they have errors (default true)"),
        ignore: z.array(z.string()).optional().describe("Error lines containing any of these texts are left out of the report (known noise)"),
      },
    },
    async ({ save, play, ignore, validate }) => {
      const steps: string[] = [];
      try {
        let state = await client.refreshState();
        if (!state.connected) {
          return {
            content: [{ type: "text" as const, text: `Workbench is not reachable.${await explainUnresponsive()}${formatConnectionStatus(client)}` }],
            isError: true,
          };
        }

        // Bring our own handler scripts up to date first: this reload will load them
        if (client.installHandlers()) steps.push("handler scripts updated");

        // Compile check first, on the files as they are on disk. Reloading scripts that do
        // not compile would take the NET API handlers down with everything else.
        if (validate) {
          const check = await validateScripts(client);
          if (check.errors.length > 0) {
            return {
              content: [
                {
                  type: "text" as const,
                  text:
                    `**Reload NOT started: the scripts do not compile** (${check.errors.length} error(s)). Nothing was changed in Workbench.\n\n` +
                    check.errors.slice(0, 60).map((e) => `- ${formatIssue(e)}`).join("\n") +
                    formatConnectionStatus(client),
                },
              ],
              isError: true,
            };
          }
          steps.push("scripts compile");
        }

        if (state.mode === "play") {
          await client.call("EMCP_WB_EditorControl", { action: "stop" });
          if (!(await waitForMode(client, "edit", 60_000))) throw new Error("Play mode did not stop within 60 s.");
          steps.push("left play mode");
          await sleep(SETTLE_AFTER_STOP_MS);
        }

        const log = await activeLogPath(config, "console");
        const before = logSize(log);

        if (save && state.mode === "edit") {
          const saved = await client.call<Record<string, unknown>>("EMCP_WB_EditorControl", { action: "save" }, { timeout: 60_000, tolerateErrorStatus: true });
          steps.push(String(saved.message ?? "world saved").toLowerCase());
        }

        // The reload itself. "ReloadScripts" is a built-in NET API function: it answers when the
        // reload is done, keeps the loaded handlers if the compilation fails, and registers
        // handler classes added since Workbench started. While it runs, watch for dialogs.
        const result: { outcome: "ok" | "compilation_failed" | "no_native" | "no_reply" } = { outcome: "no_reply" };
        let failure = "";
        const reload = client
          .call<Record<string, unknown>>("ReloadScripts", {}, { timeout: RELOAD_TIMEOUT_MS, skipAutoLaunch: true, skipDiagnosis: true })
          .then(() => {
            result.outcome = "ok";
          })
          .catch((e) => {
            const msg = e instanceof Error ? e.message : String(e);
            if (msg.includes("Compilation failed")) result.outcome = "compilation_failed";
            else if (msg.includes("Undefined API func")) result.outcome = "no_native";
            else if (e instanceof WorkbenchError && (e.code === "TIMEOUT" || e.code === "PROTOCOL_ERROR")) result.outcome = "no_reply";
            else failure = msg;
          });

        let finished = false;
        void reload.finally(() => {
          finished = true;
        });
        let blockedBy = "";
        while (!finished) {
          await Promise.race([reload, sleep(4000)]);
          if (finished) break;
          const scan = await scanWorkbenchWindows();
          // A script reload can trip the engine assertion "Resources are leaking!". It is
          // harmless and its only sensible answer is Ignore — Abort would kill Workbench.
          const leak = scan?.dialogs.find(
            (d) => d.buttons.includes("Ignore") && d.text.some((t) => t.includes("Resources are leaking"))
          );
          if (leak) {
            await scanWorkbenchWindows({ button: "Ignore", title: leak.title });
            steps.push('ignored the "Resources are leaking" assertion');
            continue;
          }
          if (scan && scan.dialogs.length > 0) {
            blockedBy = scan.dialogs.map(formatDialog).join("; ");
            break;
          }
          if (scan && scan.processes.length === 0) {
            blockedBy = "the Workbench process is gone (crashed?)";
            break;
          }
        }
        if (blockedBy) {
          return {
            content: [
              {
                type: "text" as const,
                text:
                  `Reload started (${steps.join("; ")}) but is blocked: ${blockedBy}.\n` +
                  `Answer the dialog with \`wb_dialogs\` (or ask the user), then call \`wb_state\` to confirm Workbench is back.` +
                  formatConnectionStatus(client),
              },
            ],
            isError: true,
          };
        }
        if (failure) throw new Error(failure);

        if (result.outcome === "no_native") {
          // Older Workbench: fall back to the menu action through our own handler
          try {
            await client.call("EMCP_WB_Reload", { save: 0 }, { timeout: 30_000, skipDiagnosis: true });
          } catch (e) {
            if (!(e instanceof WorkbenchError) || (e.code !== "TIMEOUT" && e.code !== "PROTOCOL_ERROR")) throw e;
          }
          steps.push("reload triggered through the menu action");
        } else if (result.outcome === "compilation_failed") {
          const failed = log ? collapseRepeats(filterLog(readLogFrom(log, before), { level: "errors", ignore: OWN_NOISE })) : [];
          return {
            content: [
              {
                type: "text" as const,
                text:
                  `**Reload refused by Workbench: compilation failed.** The previously loaded scripts are still running.\n` +
                  `(Also returned when the Animation Editor is open, or while the game is running.)\n\n` +
                  (failed.length ? "```\n" + failed.slice(0, 60).join("\n") + "\n```" : "No error lines in the log: run `wb_validate_scripts`.") +
                  formatConnectionStatus(client),
              },
            ],
            isError: true,
          };
        } else {
          steps.push(result.outcome === "ok" ? "scripts reloaded" : "reload sent (no reply)");
        }

        // Make sure the handlers answer again
        const deadline = Date.now() + 120_000;
        let back = false;
        while (Date.now() < deadline) {
          if (await client.ping()) {
            back = true;
            break;
          }
          await sleep(2000);
        }
        if (!back) {
          return {
            content: [
              {
                type: "text" as const,
                text:
                  `Reload done (${steps.join("; ")}) but the handlers do not answer.` +
                  (await explainUnresponsive()) +
                  `\nRead the errors with \`wb_log\` (level "errors").` +
                  formatConnectionStatus(client),
              },
            ],
            isError: true,
          };
        }
        state = await client.refreshState();

        const errors = log ? collapseRepeats(filterLog(readLogFrom(log, before), { level: "errors", ignore: [...OWN_NOISE, ...(ignore ?? [])] })) : [];

        if (play && errors.length === 0) {
          await client.call("EMCP_WB_EditorControl", { action: "play" });
          steps.push((await waitForMode(client, "play", 120_000)) ? "play mode started" : "play mode did NOT start within 120 s");
        } else if (play) {
          steps.push("play skipped because of the errors below");
        }

        const report =
          errors.length === 0
            ? "No error lines in the log since the reload."
            : `**${errors.length} error line(s) since the reload:**\n\`\`\`\n${errors.slice(0, 80).join("\n")}\n\`\`\`` +
              (errors.length > 80 ? `\n(${errors.length - 80} more: use wb_log)` : "");

        return {
          content: [{ type: "text" as const, text: `**Reload complete** — ${steps.join("; ")}\n\n${report}${formatConnectionStatus(client)}` }],
        };
      } catch (e) {
        const msg = e instanceof Error ? e.message : String(e);
        return {
          content: [
            { type: "text" as const, text: `Error reloading (${steps.join("; ") || "nothing done"}): ${msg}${formatConnectionStatus(client)}` },
          ],
          isError: true,
        };
      }
    }
  );
}
