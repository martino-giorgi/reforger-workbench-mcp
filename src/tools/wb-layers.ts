import type { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import { z } from "zod";
import type { WorkbenchClient } from "../workbench/client.js";
import { formatConnectionStatus, requireEditMode } from "../workbench/status.js";

const MUTATING_LAYER_ACTIONS = new Set(["create", "setActive", "moveEntity", "lock", "unlock", "toggleLock"]);

export function registerWbLayers(server: McpServer, client: WorkbenchClient): void {
  server.registerTool(
    "wb_layers",
    {
      description:
        "Manage the layers of the current sub-scene in the World Editor: list them (id, path, entity count, visible, locked, active), create one, set the active layer (where new entities go), move an entity to a layer, get info, lock/unlock. A layer is given by name/path or numeric id. Deleting, renaming and hiding layers is not exposed by the Workbench script API.",
      inputSchema: {
        action: z
          .enum([
            "list",
            "getActive",
            "create",
            "setActive",
            "moveEntity",
            "getEntityLayer",
            "lock",
            "unlock",
            "isVisible",
            "getInfo",
            "toggleLock",
          ])
          .describe("Layer management action to perform"),
        subScene: z
          .number()
          .optional()
          .describe("list only: sub-scene index to list (default: the current one; 0 is the parent world)"),
        entityName: z
          .string()
          .optional()
          .describe("Entity name for moveEntity / getEntityLayer"),
        layerPath: z
          .string()
          .optional()
          .describe("Layer path (e.g., 'default/MyLayer'). Required for most actions except list and create."),
        name: z
          .string()
          .optional()
          .describe("Layer name for create or new name for rename"),
        parentPath: z
          .string()
          .optional()
          .describe("Parent layer path for create (e.g., 'default')"),
      },
    },
    async ({ action, subScene, entityName, layerPath, name, parentPath }) => {
      if (MUTATING_LAYER_ACTIONS.has(action)) {
        const modeErr = await requireEditMode(client, `${action} layer`);
        if (modeErr) {
          return { content: [{ type: "text" as const, text: modeErr + formatConnectionStatus(client) }] };
        }
      }
      try {
        const params: Record<string, unknown> = { action };
        if (subScene !== undefined) params.subScene = subScene;
        if (entityName) params.entityName = entityName;
        if (layerPath) params.layerPath = layerPath;
        if (name) params.name = name;
        if (parentPath) params.parentPath = parentPath;

        const result = await client.call<Record<string, unknown>>("EMCP_WB_Layers", params);

        if (action === "list") {
          const layers = (Array.isArray(result.layers) ? result.layers : []).filter((l) => l && typeof l === "object");
          if (layers.length === 0) {
            return {
              content: [{ type: "text" as const, text: `**No layers found.**${formatConnectionStatus(client)}` }],
            };
          }

          const lines = [`**Layers** (sub-scene ${subScene ?? result.currentSubScene})\n`];
          for (const layer of layers) {
            const l = layer as Record<string, unknown>;
            const path = l.path || l.name || "(unnamed)";
            const flags: string[] = [];
            if (l.active) flags.push("ACTIVE");
            if (l.locked) flags.push("LOCKED");
            if (l.visible === false) flags.push("HIDDEN");
            const flagStr = flags.length > 0 ? ` [${flags.join(", ")}]` : "";
            const entityCount = l.entityCount !== undefined ? ` (${l.entityCount} entities)` : "";
            lines.push(`- ${path} (id ${l.layerID})${flagStr}${entityCount}`);
          }

          if (result.activeLayer) {
            lines.push(`\nActive layer: **${result.activeLayer}**`);
          }

          return { content: [{ type: "text" as const, text: lines.join("\n") + formatConnectionStatus(client) }] };
        }

        if (action === "isVisible" || action === "getInfo") {
          const lines = [`**Layer ${layerPath || result.layerID}**\n`];
          if (result.layerVisible !== undefined) lines.push(`- **Visible:** ${result.layerVisible}`);
          if (result.layerLocked !== undefined) lines.push(`- **Locked:** ${result.layerLocked}`);
          if (result.layerActive !== undefined) lines.push(`- **Active:** ${result.layerActive}`);
          if (result.layerEntityCount !== undefined) lines.push(`- **Entities:** ${result.layerEntityCount}`);
          if (result.layerID !== undefined) lines.push(`- **Layer ID:** ${result.layerID}`);
          return { content: [{ type: "text" as const, text: lines.join("\n") + formatConnectionStatus(client) }] };
        }

        if (action === "toggleLock") {
          const nowLocked = result.layerLocked;
          return {
            content: [{
              type: "text" as const,
              text: `**Layer Lock Toggled**\n\nLayer "${layerPath}" is now ${nowLocked ? "locked" : "unlocked"}${formatConnectionStatus(client)}`,
            }],
          };
        }

        const actionLabels: Record<string, string> = {
          create: `Created layer "${name || "(unnamed)"}"${parentPath ? ` under ${parentPath}` : ""}`,
          setActive: `Set active layer to "${layerPath}"`,
          lock: `Locked layer "${layerPath}"`,
          unlock: `Unlocked layer "${layerPath}"`,
          isVisible: `Queried visibility of layer "${layerPath}"`,
          getInfo: `Got info for layer "${layerPath}"`,
          toggleLock: `Toggled lock on layer "${layerPath}"`,
        };

        return {
          content: [
            {
              type: "text" as const,
              text: `**Layer Updated**\n\n${actionLabels[action] || action}${result.message ? `\n${result.message}` : ""}${formatConnectionStatus(client)}`,
            },
          ],
        };
      } catch (e) {
        const msg = e instanceof Error ? e.message : String(e);
        return {
          content: [
            { type: "text" as const, text: `Error managing layers (${action}): ${msg}${formatConnectionStatus(client)}` },
          ],
          isError: true,
        };
      }
    }
  );
}
