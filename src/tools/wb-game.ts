import type { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import { z } from "zod";
import { existsSync, mkdirSync, statSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { execFile } from "node:child_process";
import type { WorkbenchClient } from "../workbench/client.js";
import { formatConnectionStatus, requirePlayMode } from "../workbench/status.js";

const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

const CAPTURE_SCRIPT = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..", "scripts", "wb-capture.ps1");

interface WindowShot {
  ok: boolean;
  error?: string;
  window?: string;
  width?: number;
  height?: number;
}

/** PrintWindow capture of one Workbench window, UI included. */
function captureWindow(file: string, title: string): Promise<WindowShot> {
  if (process.platform !== "win32" || !existsSync(CAPTURE_SCRIPT)) {
    return Promise.resolve({ ok: false, error: "window capture needs Windows and scripts/wb-capture.ps1" });
  }
  const args = ["-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", CAPTURE_SCRIPT, "-Out", file, "-Title", title];
  return new Promise((done) => {
    execFile("powershell.exe", args, { timeout: 30_000, windowsHide: true }, (err, stdout) => {
      if (err) return done({ ok: false, error: err.message });
      try {
        done(JSON.parse(stdout.trim()) as WindowShot);
      } catch {
        done({ ok: false, error: `unexpected output: ${stdout.slice(0, 200)}` });
      }
    });
  });
}

export function registerWbGame(server: McpServer, client: WorkbenchClient): void {
  server.registerTool(
    "wb_game",
    {
      description:
        "Test bench for play mode: drive the game running inside the World Editor (start it with wb_play). Workbench hosts the game, so this acts with server authority. " +
        "All arguments go in `data`:\n" +
        "- status: player position, health, time of day, open menu\n" +
        "- teleport: 'x z' (on the terrain) or 'x y z', optionally '|yaw'\n" +
        "- give: 'prefab [count]' — items into the player's inventory\n" +
        "- spawn: 'prefab' (3 m in front of the player) or 'prefab|x|z|yaw|dy' — vehicles, characters, props\n" +
        "- cleanup: delete everything created with spawn\n" +
        "- time: hours as a number (21.5 = 21:30); empty = just read it\n" +
        "- weather: weather state name (e.g. Clear, Rainy)\n" +
        "- health: 0..1 (1 or empty = full heal, 0 = kill)\n" +
        "- vehicle: 'enter [filter] [driver|passenger|gunner]' seats the player in the nearest matching vehicle within 30 m (then drive with wb_input: context CarContext + CarThrust/CarSteering/CarBrake), 'exit' gets out\n" +
        "- nearby: 'radius [filter]' — rows `prefab|name|distance|x y z`\n" +
        "- actions: 'radius [filter]' — user actions on nearby entities, rows `prefab|name|distance|action name|action class|canBeShown|canBePerformed`\n" +
        "- act: 'entityFilter|actionFilter[|radius]' — perform the first matching user action on the nearest matching entity (talk to a merchant, use an ATM, get in a vehicle)\n" +
        "- menu: 'open <ChimeraMenuPreset name>', 'close' (all menus) or 'top' (which menu is open)\n" +
        "- ui: 'dump' — widget tree of the open menu with texts and handler classes; 'dump all' includes hidden widgets; 'dump <widgetName>' a subtree; 'dump workspace' everything including the HUD\n" +
        "- click: widget name — deliver a click to that widget's handlers (buttons of a menu)\n" +
        "To walk, aim, fire or drive use wb_input; for anything not covered here use wb_exec.",
      inputSchema: {
        action: z.enum([
          "status",
          "teleport",
          "give",
          "spawn",
          "cleanup",
          "time",
          "weather",
          "health",
          "vehicle",
          "nearby",
          "actions",
          "act",
          "menu",
          "ui",
          "click",
        ]),
        data: z.string().default("").describe("Arguments of the action, see the tool description"),
      },
    },
    async ({ action, data }) => {
      const modeErr = await requirePlayMode(client, `run game ${action}`);
      if (modeErr) {
        return { content: [{ type: "text" as const, text: modeErr + formatConnectionStatus(client) }], isError: true };
      }
      try {
        const result = await client.call<Record<string, unknown>>("EMCP_WB_Game", { action, data }, { timeout: 30_000 });
        const parts: string[] = [];
        if (typeof result.message === "string" && result.message) parts.push(result.message);
        if (typeof result.data === "string" && result.data.trim() !== "") {
          parts.push(result.data.includes("\n") ? "```\n" + result.data.trimEnd() + "\n```" : result.data);
        }
        return {
          content: [{ type: "text" as const, text: `**game ${action}** — ${parts.join("\n") || "done"}${formatConnectionStatus(client)}` }],
        };
      } catch (e) {
        const msg = e instanceof Error ? e.message : String(e);
        return {
          content: [{ type: "text" as const, text: `Error in game ${action}: ${msg}${formatConnectionStatus(client)}` }],
          isError: true,
        };
      }
    }
  );

  server.registerTool(
    "wb_screenshot",
    {
      description:
        "Save a screenshot to a PNG file and return its path (read the file to look at it). Two sources:\n" +
        "- viewport: the engine renders the 3D view alone, full quality, WITHOUT any UI (no HUD, no menus). In edit mode it is the editor camera (aim it with wb_world camera). " +
        "The first use in a Workbench session opens a 'Script Authorization Required' dialog for MakeScreenshot that the user has to accept.\n" +
        "- window: a capture of the whole World Editor window (or another Workbench window by title), UI included: the only way to see HUD and menus in play mode. It reads the window content, not the screen, so it works while the window is covered, but not while it is minimized.\n" +
        "auto (default) = window in play mode, viewport in edit mode.",
      inputSchema: {
        source: z.enum(["auto", "viewport", "window"]).default("auto").describe("What to capture (see description)"),
        windowTitle: z.string().optional().describe("window source: text contained in the title of the window to capture (default 'World Editor')"),
        path: z
          .string()
          .optional()
          .describe("Absolute output path without extension ('.png' is appended). Default: a new file in the system temp folder."),
      },
    },
    async ({ path, source, windowTitle }) => {
      try {
        let base = path;
        if (!base) {
          const dir = join(tmpdir(), "enfusion-mcp");
          mkdirSync(dir, { recursive: true });
          base = join(dir, `shot-${Date.now()}`);
        }
        base = base.replace(/\.png$/i, "").replace(/\\/g, "/");
        const file = `${base}.png`;

        let mode = source;
        if (mode === "auto") {
          const state = await client.refreshState();
          mode = state.mode === "play" ? "window" : "viewport";
        }

        if (mode === "window") {
          const shot = await captureWindow(file, windowTitle ?? "World Editor");
          if (!shot.ok) {
            return {
              content: [{ type: "text" as const, text: `Window capture failed: ${shot.error ?? "PrintWindow returned false"}${formatConnectionStatus(client)}` }],
              isError: true,
            };
          }
          return {
            content: [
              {
                type: "text" as const,
                text: `**Screenshot saved:** ${file}\nWindow "${shot.window}" (${shot.width} x ${shot.height}), whole window including the editor panels.${formatConnectionStatus(client)}`,
              },
            ],
          };
        }

        await client.call<Record<string, unknown>>("EMCP_WB_Game", { action: "screenshot", data: base }, { timeout: 30_000 });

        // The engine writes the file at the end of the frame: wait for it to appear and stop growing
        let size = -1;
        for (let i = 0; i < 40; i++) {
          await sleep(250);
          if (!existsSync(file)) continue;
          const now = statSync(file).size;
          if (now > 0 && now === size) break;
          size = now;
        }
        if (!existsSync(file)) {
          return {
            content: [{ type: "text" as const, text: `Screenshot requested but ${file} did not appear.${formatConnectionStatus(client)}` }],
            isError: true,
          };
        }
        return { content: [{ type: "text" as const, text: `**Screenshot saved:** ${file}${formatConnectionStatus(client)}` }] };
      } catch (e) {
        const msg = e instanceof Error ? e.message : String(e);
        return {
          content: [{ type: "text" as const, text: `Error taking screenshot: ${msg}${formatConnectionStatus(client)}` }],
          isError: true,
        };
      }
    }
  );
}
