import type { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import type { WorkbenchClient } from "../workbench/client.js";
import { formatConnectionStatus } from "../workbench/status.js";

export function registerWbConnect(server: McpServer, client: WorkbenchClient): void {
  server.registerTool(
    "wb_connect",
    {
      description:
        "Connect to the running Arma Reforger Workbench: installs or updates this server's handler scripts in the Workbench profile (not in any mod), loads them with a script reload if they changed, and returns the connection status and editor mode. Run it once after updating this MCP server, or when a tool reports an unknown API function. Never launches Workbench.",
      inputSchema: {},
    },
    async () => {
      try {
        // Install or update the handler scripts (in the Workbench profile) and load them
        const sync = await client.syncHandlers();
        const alive = await client.ping();
        if (!alive) {
          return {
            content: [
              {
                type: "text" as const,
                text: "**Connection Failed**\n\nCould not reach Workbench. Ensure:\n1. Arma Reforger Tools (Workbench) is running\n2. NET API is enabled: File > Options > General > Net API\n3. The EnfusionMCP handler addon is loaded in Workbench",
              },
            ],
            isError: true,
          };
        }

        // Get detailed state — Ping returns: status, mode, message
        const details = await client.call<Record<string, unknown>>("EMCP_WB_Ping");

        const lines: string[] = [];
        lines.push("**Workbench Connected**\n");
        lines.push(`- **Status:** Connected`);
        lines.push(`- **Handlers:** ${sync.note}`);
        if (details.mode) lines.push(`- **Mode:** ${details.mode}`);
        if (details.message) lines.push(`- **Info:** ${details.message}`);

        return { content: [{ type: "text" as const, text: lines.join("\n") + formatConnectionStatus(client) }] };
      } catch (e) {
        const msg = e instanceof Error ? e.message : String(e);
        return {
          content: [
            {
              type: "text" as const,
              text: `**Connection Failed**\n\n${msg}\n\nEnsure Workbench is running with NET API enabled (File > Options > General > Net API).${formatConnectionStatus(client)}`,
            },
          ],
          isError: true,
        };
      }
    }
  );
}
