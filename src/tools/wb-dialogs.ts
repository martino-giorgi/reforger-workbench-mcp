import type { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import { z } from "zod";
import { formatDialog, scanWorkbenchWindows } from "../workbench/windows.js";

export function registerWbDialogs(server: McpServer): void {
  server.registerTool(
    "wb_dialogs",
    {
      description:
        "See the Workbench from the outside: running processes, open windows and — most useful — the modal dialogs that block it " +
        '("Missing Addon", "Script Authorization Required", "save changes?", script errors). While a dialog is open every other wb_* call just times out. ' +
        "action=list reads title, text and buttons of each dialog; action=click presses one button. " +
        "Works even when the NET API is down. Never launches Workbench. " +
        "Do not answer a dialog that asks the user for a decision (authorizations, discarding changes) without their consent.",
      inputSchema: {
        action: z.enum(["list", "click"]).default("list").describe("list (default) or click"),
        button: z.string().optional().describe("Exact label of the button to press (for click), e.g. OK, Yes, Cancel"),
        title: z.string().optional().describe("Only click in a dialog whose title contains this text"),
      },
    },
    async ({ action, button, title }) => {
      if (action === "click" && !button) {
        return { content: [{ type: "text" as const, text: "Error: `button` is required for click." }], isError: true };
      }
      const scan = await scanWorkbenchWindows(action === "click" ? { button: button!, title } : undefined);
      if (!scan) {
        return {
          content: [{ type: "text" as const, text: "Window inspection is not available (Windows + PowerShell only)." }],
          isError: true,
        };
      }
      const lines: string[] = [];
      if (scan.processes.length === 0) {
        lines.push("**No Workbench process is running.**");
      } else {
        lines.push(
          `**Workbench processes:** ` +
            scan.processes.map((p) => `pid ${p.pid}${p.responding ? "" : " (NOT RESPONDING)"} "${p.title}"`).join(", ")
        );
        if (scan.windows.length) {
          lines.push(`**Windows:** ` + scan.windows.map((w) => `"${w.title}"${w.enabled ? "" : " (blocked)"}`).join(", "));
        }
        if (scan.dialogs.length === 0) lines.push("**Dialogs:** none");
        else {
          lines.push(`**Dialogs (${scan.dialogs.length}):**`);
          for (const d of scan.dialogs) lines.push(`- ${formatDialog(d)}`);
        }
      }
      if (action === "click") {
        if (scan.clicked) lines.push(`\nPressed [${scan.clicked.button}] in "${scan.clicked.dialog}".`);
        else lines.push(`\nNo dialog${title ? ` matching "${title}"` : ""} has a button labelled "${button}".`);
      }
      return { content: [{ type: "text" as const, text: lines.join("\n") }], isError: action === "click" && !scan.clicked };
    }
  );
}
