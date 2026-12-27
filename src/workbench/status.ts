import type { WorkbenchClient } from "./client.js";

/** A cached mode older than this is re-read before a tool decides it cannot run. */
const MODE_MAX_AGE_MS = 1_500;

/**
 * Build a status footer line showing current Workbench connection state.
 * Appended to all wb_* tool responses so the LLM always knows the mode.
 */
export function formatConnectionStatus(client: WorkbenchClient): string {
  const { connected, mode } = client.state;
  if (!connected) return "\n\n---\n`Workbench: disconnected`";
  if (mode === "play") return "\n\n---\n`Workbench: play mode`";
  if (mode === "edit") return "\n\n---\n`Workbench: edit mode`";
  if (mode === "no_world") return "\n\n---\n`Workbench: connected, no world loaded`";
  return "\n\n---\n`Workbench: connected (mode unknown)`";
}

/**
 * Make sure the cached mode is current.
 *
 * The mode used to be whatever the last tool call happened to report, so the guards
 * below refused to work ("mode is unknown, call wb_state first") or, worse, trusted a
 * mode that the user had changed by hand in the meantime. They now ask Workbench.
 */
async function freshMode(client: WorkbenchClient): Promise<string | null> {
  const { mode, lastUpdated, connected } = client.state;
  if (connected && mode !== "unknown" && Date.now() - lastUpdated < MODE_MAX_AGE_MS) return null;
  const state = await client.refreshState();
  if (!state.connected) {
    return "Workbench is not reachable. Use `wb_launch` to start it, or `wb_dialogs` to check whether a dialog is blocking it.";
  }
  return null;
}

/**
 * Check that Workbench is in edit mode with a world loaded.
 * Returns a message explaining why the tool cannot proceed, or null if it can.
 */
export async function requireEditMode(client: WorkbenchClient, toolAction: string): Promise<string | null> {
  const unreachable = await freshMode(client);
  if (unreachable) return `Cannot ${toolAction}: ${unreachable}`;
  const mode = client.state.mode;
  if (mode === "play") {
    return `Cannot ${toolAction} while in play mode. Call \`wb_stop\` first to return to edit mode.`;
  }
  if (mode === "no_world") {
    return `Cannot ${toolAction}: no world is loaded in the World Editor. Open one with \`wb_open_resource\` (a .ent path).`;
  }
  if (mode === "unknown") {
    return `Cannot ${toolAction}: Workbench did not report its mode. Call \`wb_state\` to see why.`;
  }
  return null;
}

/**
 * Poll Workbench until it reports the wanted mode. Play and stop are asynchronous:
 * the handler answers at once and the switch (compile, load, spawn) happens afterwards.
 */
export async function waitForMode(
  client: WorkbenchClient,
  wanted: "edit" | "play",
  timeoutMs: number
): Promise<boolean> {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    const state = await client.refreshState();
    if (state.connected && state.mode === wanted) return true;
    await new Promise((r) => setTimeout(r, 1000));
  }
  return false;
}

/**
 * Check that the game is running (play mode).
 * Returns a message explaining why the tool cannot proceed, or null if it can.
 */
export async function requirePlayMode(client: WorkbenchClient, toolAction: string): Promise<string | null> {
  const unreachable = await freshMode(client);
  if (unreachable) return `Cannot ${toolAction}: ${unreachable}`;
  const mode = client.state.mode;
  if (mode === "edit") {
    return `Cannot ${toolAction} while in edit mode. Call \`wb_play\` first to enter play mode.`;
  }
  if (mode === "no_world") {
    return `Cannot ${toolAction}: no world is loaded in the World Editor. Open one with \`wb_open_resource\`, then \`wb_play\`.`;
  }
  if (mode === "unknown") {
    return `Cannot ${toolAction}: Workbench did not report its mode. Call \`wb_state\` to see why.`;
  }
  return null;
}
