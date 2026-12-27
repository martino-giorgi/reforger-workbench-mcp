import type { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import { z } from "zod";
import type { WorkbenchClient } from "../workbench/client.js";
import { formatConnectionStatus, requireEditMode } from "../workbench/status.js";

const entityRow = z.object({
  prefab: z.string().optional().describe("Prefab resource path with GUID (required for create)"),
  name: z.string().describe("Entity name. For move: the entity to move, or '@text' for the first entity whose prefab path contains text"),
  x: z.number().describe("World X"),
  z: z.number().describe("World Z"),
  yaw: z.number().default(0).describe("Heading in degrees"),
  dy: z.number().default(0).describe("Height above the terrain"),
});

/** The handlers take one record per line with "|" separators: keep those out of the values. */
function clean(value: string): string {
  return value.replace(/[|\r\n]/g, " ").trim();
}

export function registerWbWorld(server: McpServer, client: WorkbenchClient): void {
  server.registerTool(
    "wb_world",
    {
      description:
        "World-building operations for the World Editor (edit mode). Unlike the single-entity tools these work in sub-scene worlds, " +
        "rest entities on the terrain and take batches.\n" +
        "- camera: move the editor camera to `position` looking at `lookAt` (or along `direction`). Use before wb_screenshot.\n" +
        "- query: every entity of the loaded world (including the parent world's trees, buildings, roads) within `radius` of x,z; rows are `prefab|name|x|y|z|yaw|local bounds minX maxX minZ maxZ height`.\n" +
        "- find: editable entities of the current sub-scene whose name or prefab contains `text`; rows are `name|class|prefab|layer|x y z`.\n" +
        "- create: create `entities` on the terrain in `layer` (created if missing; default = active layer).\n" +
        "- move: move existing `entities` (by name) to new x,z,yaw,dy.\n" +
        "- delete: delete every entity whose name starts with `prefix` (min 3 chars).",
      inputSchema: {
        action: z.enum(["camera", "query", "find", "create", "move", "delete"]),
        position: z.string().optional().describe("camera: 'x y z'"),
        lookAt: z.string().optional().describe("camera: point to look at, 'x y z'"),
        direction: z.string().optional().describe("camera: look direction 'dx dy dz' (alternative to lookAt; default straight down)"),
        x: z.number().optional().describe("query: centre X"),
        z: z.number().optional().describe("query: centre Z"),
        radius: z.number().optional().describe("query: radius in metres"),
        text: z.string().optional().describe("query/find: only entities whose prefab or name contains this (single word for query)"),
        entities: z.array(entityRow).optional().describe("create/move: the entities"),
        layer: z.string().optional().describe("create: target layer name or path"),
        prefix: z.string().optional().describe("delete: name prefix"),
      },
    },
    async ({ action, position, lookAt, direction, x, z: zCoord, radius, text, entities, layer, prefix }) => {
      const modeErr = await requireEditMode(client, `run world ${action}`);
      if (modeErr) {
        return { content: [{ type: "text" as const, text: modeErr + formatConnectionStatus(client) }], isError: true };
      }
      try {
        let data = "";
        if (action === "camera") {
          if (!position) throw new Error("`position` is required for camera.");
          let dir = direction ?? "0 -1 0.01";
          if (lookAt) {
            const p = position.trim().split(/[\s,]+/).map(Number);
            const l = lookAt.trim().split(/[\s,]+/).map(Number);
            dir = [l[0] - p[0], l[1] - p[1], l[2] - p[2]].join(" ");
          }
          data = `${position}|${dir}`;
        } else if (action === "query") {
          if (x === undefined || zCoord === undefined || radius === undefined) {
            throw new Error("`x`, `z` and `radius` are required for query.");
          }
          data = `${x} ${zCoord} ${radius}${text ? " " + text.trim().split(/\s+/)[0] : ""}`;
        } else if (action === "find") {
          data = text ?? "";
        } else if (action === "create" || action === "move") {
          if (!entities || entities.length === 0) throw new Error("`entities` is required for " + action + ".");
          data = entities
            .map((e) => {
              if (action === "create") {
                if (!e.prefab) throw new Error(`Entity "${e.name}" has no prefab.`);
                return [clean(e.prefab), clean(e.name), e.x, e.z, e.yaw, e.dy].join("|");
              }
              return [clean(e.name), e.x, e.z, e.yaw, e.dy].join("|");
            })
            .join("\n");
        } else if (action === "delete") {
          if (!prefix || prefix.length < 3) throw new Error("`prefix` (at least 3 characters) is required for delete.");
          data = prefix;
        }

        const result = await client.call<Record<string, unknown>>(
          "EMCP_WB_World",
          { action, data, layer: layer ?? "" },
          { timeout: 120_000 }
        );
        const body = typeof result.data === "string" && result.data.trim() !== "" ? "\n```\n" + result.data.trimEnd() + "\n```" : "";
        return {
          content: [{ type: "text" as const, text: `**world ${action}** — ${result.message ?? "done"}${body}${formatConnectionStatus(client)}` }],
        };
      } catch (e) {
        const msg = e instanceof Error ? e.message : String(e);
        return {
          content: [{ type: "text" as const, text: `Error in world ${action}: ${msg}${formatConnectionStatus(client)}` }],
          isError: true,
        };
      }
    }
  );
}
