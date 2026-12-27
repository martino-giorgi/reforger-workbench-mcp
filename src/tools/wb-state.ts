import type { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import type { WorkbenchClient } from "../workbench/client.js";
import { formatConnectionStatus } from "../workbench/status.js";

export function registerWbState(server: McpServer, client: WorkbenchClient): void {
  server.registerTool(
    "wb_state",
    {
      description:
        "Get a full snapshot of the current Workbench state: mode (edit / play / no_world), loaded world, sub-scene, active layer, editor camera, player position (in play), entity count, selection, terrain bounds. Never launches Workbench.",
      inputSchema: {},
    },
    async () => {
      try {
        const result = await client.call<Record<string, unknown>>("EMCP_WB_GetState", {}, { skipAutoLaunch: true });

        const lines: string[] = ["**Workbench State**\n"];

        if (result.mode) lines.push(`- **Mode:** ${result.mode}`);
        if (result.worldPath) lines.push(`- **World:** ${result.worldPath}`);
        if (result.activeLayer) lines.push(`- **Active Layer:** ${result.activeLayer} (id ${result.activeLayerId})`);
        if (result.cameraPos) lines.push(`- **Camera:** ${result.cameraPos} looking ${result.cameraDir}`);
        if (result.playerPos) lines.push(`- **Player:** ${result.playerPos}`);
        if (result.entityCount !== undefined) lines.push(`- **Entity Count:** ${result.entityCount}`);
        if (result.selectedCount !== undefined) lines.push(`- **Selected:** ${result.selectedCount}`);

        // Selected entity names (handler packs as selectedNames array)
        if (Array.isArray(result.selectedNames) && result.selectedNames.length > 0) {
          const names = result.selectedNames.filter((n: unknown) => typeof n === "string" && n.length > 0);
          if (names.length > 0) {
            lines.push(`- **Selected Entities:** ${names.join(", ")}`);
          }
        }

        if (result.currentSubScene !== undefined) lines.push(`- **Sub-Scene:** ${result.currentSubScene} of ${result.subSceneCount ?? "?"}`);
        if (result.isPrefabEditMode !== undefined) lines.push(`- **Prefab Edit Mode:** ${result.isPrefabEditMode}`);

        if (result.boundsMin || result.boundsMax) {
          lines.push(`- **Terrain Bounds:** ${result.boundsMin || "?"} to ${result.boundsMax || "?"}`);
        }

        if (result.message) lines.push(`\n${result.message}`);
        if (client.handlersOutOfDate()) {
          lines.push(
            "\n**The handler scripts loaded in Workbench are older than this server.** Run `wb_connect` (or `wb_reload`) to update them."
          );
        }

        return { content: [{ type: "text" as const, text: lines.join("\n") + formatConnectionStatus(client) }] };
      } catch (e) {
        const msg = e instanceof Error ? e.message : String(e);
        return {
          content: [
            {
              type: "text" as const,
              text: `Error getting Workbench state: ${msg}${formatConnectionStatus(client)}`,
            },
          ],
          isError: true,
        };
      }
    }
  );
}
