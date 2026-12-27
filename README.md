# enfusion-mcp

MCP server for Arma Reforger modding. Describe what you want to build, and Claude handles everything — API research, code generation, project scaffolding, Workbench control, and in-editor testing. Zero modding experience required.

## What this fork adds

This repository is a fork of [steffenbk/enfusion-mcp-BK](https://github.com/steffenbk/enfusion-mcp-BK). It keeps every tool of the original and reworks the live Workbench side so that an agent can run the whole edit → reload → play → check loop without a person clicking or pasting logs.

| Tool | What it does |
|------|--------------|
| `wb_exec` | Run Enforce Script in the running Workbench, in edit or play mode, with no reload. Compile errors come back with a line number; runtime faults are read from the log. |
| `wb_input` | Simulated player input in play mode: walk, look, aim, fire, jump, drive. Fed to the engine every frame, no window focus needed, everything expires by itself. |
| `wb_game` | Play-mode test bench: player status, teleport, give items, spawn prefabs, time, weather, health, enter/exit vehicles, nearby entities, list and perform user actions, open menus, dump the widget tree. |
| `wb_reload` | Validate, leave play mode, save, reload scripts through the built-in `ReloadScripts`, answer the known "Resources are leaking" assertion, report the new errors, optionally re-enter play. |
| `wb_validate_scripts` | Compile-check the scripts on disk without reloading anything. |
| `wb_wait` | Wait for a condition (mode, player spawned, log line, script expression) instead of sleeping; stops early if a dialog blocks Workbench. |
| `wb_log` | Read the log of the running Workbench: marks, filters, and a grouped verdict (`summary`). |
| `wb_dialogs` | See and answer the modal dialogs that freeze the NET API (Qt and native), from outside the process. |
| `wb_world` | Camera, entities around a point, batch create/move/delete resting on the terrain, in a layer by name. Works in sub-scene worlds. |
| `wb_screenshot` | The 3D viewport rendered by the engine, or the whole editor window including HUD and menus. |

Other changes:

- **Handlers live in the Workbench profile** (`<profile>/scripts/WorkbenchGame/EnfusionMCP`), not in your mod: one copy serves every project and nothing can be published with a mod by accident. `wb_connect` installs and updates them and removes copies left in mods by older versions.
- **Mode detection** is `edit` / `play` / `no_world`, asked from Workbench each time. The editor API stays valid during play, so the old "API is null means play" test was wrong in both directions.
- **No surprise second instance**: when a Workbench process exists but its NET API is not answering, the server reports why (starting up, blocked by a dialog) instead of launching another one.
- **Launch** passes `-addonsDir` (avoids the "Missing Addon" dialog) and `-scriptAuthorizeAll`.
- Fixed: layers by name, terrain height in sub-scene worlds, entity rotation (`angles`, not `angleY`), target layer of `wb_entity_create`, `wb_projects list`, resource registration returning the GUID.

The window, dialog and capture tools need Windows (PowerShell and UI Automation).

## Credits and inspiration

This is a fork of [steffenbk/enfusion-mcp-BK](https://github.com/steffenbk/enfusion-mcp-BK), itself built on the original enfusion-mcp: the offline tools, the NET API client and most of the handlers come from there.

The additions were written for this repository, but the ideas behind them were found by reading how other people solved the same problems. No code was copied; these projects are where each technique was first seen, and they are worth a look:

| Project | What it taught |
|---------|----------------|
| [alexshupen/kim-mcp](https://github.com/alexshupen/kim-mcp) | Running Enforce Script at runtime with `ScriptModule.CompileScript`; player input through `InputManager.SetActionValue` every frame, and that toggles want a one-frame press; seating the player in a vehicle. |
| [ShelbyJenkins/milslop](https://github.com/ShelbyJenkins/milslop) | The built-in `ReloadScripts` NET API function and how it behaves; runtime script execution in game builds; input contexts for vehicles; thorough, measured notes on the NET API. |
| [Goldwep/enfusion-workbench-mcp](https://github.com/Goldwep/enfusion-workbench-mcp) | The catalogue of built-in NET API functions (`ValidateScripts`, `IsWorkbenchRunning`, …) and how a blocked Workbench looks from the client side. |
| [lanka-community/arma-reforger-tools-mcp](https://github.com/lanka-community/arma-reforger-tools-mcp) | That a handler added while Workbench runs is loaded by `ReloadScripts`, with no restart. |
| [burn0ut7/reforger-mcp-server](https://github.com/burn0ut7/reforger-mcp-server) | Installing the handlers in the Workbench profile instead of the mod; the `-scriptAuthorizeAll` launch flag. |
| [willy92wins/dayz-mcp](https://github.com/willy92wins/dayz-mcp) | A single "wait for a condition" tool that explains its timeouts; simulated input that always expires; reporting what an action actually did. |
| [covalschi/dayz-agentic-modding-mcp](https://github.com/covalschi/dayz-agentic-modding-mcp) | A structured verdict instead of raw logs: lines grouped by shape, a fixed order of judgement, known noise kept apart; watching for modal dialogs while waiting. |
| [GdC-Framework/gdc-enfusion-mcp](https://github.com/GdC-Framework/gdc-enfusion-mcp) | Log summaries, real menu action names, and a long list of Workbench pitfalls. |
| [Shadow-Haven-Studios/reforger-vehicle-pipeline](https://github.com/Shadow-Haven-Studios/reforger-vehicle-pipeline) | Why a server must never open a second Workbench by itself; picking the log of the running instance. |
| [victoryil/reforger-ai-mission-kit](https://github.com/victoryil/reforger-ai-mission-kit), [jecacs/enfusion-mcp](https://github.com/jecacs/enfusion-mcp), [fma-rc/enfusion-mcp](https://github.com/fma-rc/enfusion-mcp) | Log-driven testing outside Workbench, editor-busy guards, Linux/Proton launching — read and noted, not implemented here yet. |

The NET API itself is documented by Bohemia Interactive in the [Enfusion Script API](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/Page_NetApi.html).

## Install

### Claude Code (Windows)

```bash
claude mcp add --scope user enfusion-mcp -- cmd /c npx -y enfusion-mcp
```

### Claude Code (macOS / Linux)

```bash
claude mcp add --scope user enfusion-mcp -- npx -y enfusion-mcp
```

Restart Claude Code. Verify with `/mcp`.

### Claude Desktop

Add to your `claude_desktop_config.json`:

**Windows:**

```json
{
  "mcpServers": {
    "enfusion-mcp": {
      "command": "cmd",
      "args": ["/c", "npx", "-y", "enfusion-mcp"]
    }
  }
}
```

**macOS / Linux:**

```json
{
  "mcpServers": {
    "enfusion-mcp": {
      "command": "npx",
      "args": ["-y", "enfusion-mcp"]
    }
  }
}
```

Restart Claude Desktop. Verify with `/mcp`.

### Workbench Plugin

The live Workbench tools (`wb_*`) require handler scripts running inside Workbench. These ship with the package in `mod/Scripts/WorkbenchGame/EnfusionMCP/` and are installed into the Workbench profile (`<profile>/scripts/WorkbenchGame/EnfusionMCP`) by `wb_connect`, `wb_reload` and `wb_launch`, and loaded into a running Workbench without a restart.

## Usage

Just ask Claude to make a mod:

- *"Create a HUD widget that shows player health and stamina"*
- *"Make a zombie survival game mode with wave spawning"*
- *"Create a custom faction called CSAT with desert camo soldiers"*
- *"Add an interactive object that heals the player when used"*
- *"Override the damage system to add armor mechanics"*

Or use the guided prompts for structured workflows:

| Prompt | Description |
|--------|-------------|
| `/create-mod` | Full guided mod creation — from idea to built addon |
| `/modify-mod` | Modify or extend an existing mod project |

Claude will:

1. **Assess complexity** — simple mods are built in one pass; large mods (e.g., a DayZ-style overhaul) get broken into phases with a plan you approve before any code is written
2. **Research** the Enfusion API (8,693 indexed classes), the Arma Reforger wiki (250+ guides), and base game assets (read directly from `.pak` archives) to find the right approach
3. **Scaffold** the full addon — `.gproj`, scripts, prefabs, configs, UI layouts
4. **Launch Workbench** if it's not already running
5. **Load the project**, reload scripts, register resources
6. **Validate and build** the addon
7. **Enter play mode** so you can test in-game

For complex mods, a `MODPLAN.md` is written to the project root tracking the full vision, completed phases, and what's next — so any future session can pick up right where the last one left off via `/modify-mod`.

## Tools

### Offline Tools

Work without Workbench running — API search, mod scaffolding, code generation, validation, and building.

| Tool | What it does |
|------|-------------|
| `api_search` | Search 8,693 Enfusion/Arma Reforger API classes and methods — includes inherited members, enum-like class detection, related sibling classes, and `format: 'tree'` for ASCII inheritance hierarchy visualization |
| `component_search` | Search ScriptComponent descendants — filter by category (character, vehicle, weapon, damage, inventory, ai, ui, etc.) and event handlers |
| `wiki_search` | Search 250+ tutorials and guides from the Enfusion engine docs and BI Community Wiki |
| `wiki_read` | Read the full content of a wiki page by title — no truncation, includes code examples |
| `wb_knowledge` | Search the bundled Arma Reforger modding knowledge base — distilled patterns covering scripting, audio, weapons, vehicles, AI, UI, game modes, animation, and more |
| `game_browse` | Browse base game files — loose files and `.pak` archives transparently |
| `game_read` | Read base game files — scripts, prefabs, configs from loose files or `.pak` |
| `prefab_inspect` | Inspect a prefab's full inheritance chain — merges all components across ancestors, showing which level each value comes from. Solves the problem of `.et` files only showing overrides. |
| `asset_search` | Search game assets by name across loose files and `.pak` archives |
| `project_browse` | List files in a mod project directory |
| `project_read` | Read any project file |
| `project_write` | Write or update project files |
| `mod_create` | Scaffold a complete addon with directory structure and `.gproj` |
| `script_create` | Generate Enforce Script (`.c`) files — 7 types: component, gamemode, action, entity, manager, modded, basic. Auto-fetches overridable parent methods from API index when `parentClass` is specified |
| `prefab_create` | Generate Entity Template (`.et`) prefabs — 7 types: character, vehicle, weapon, spawnpoint, gamemode, interactive, generic |
| `layout_create` | Generate UI layout (`.layout`) files — 5 types: hud, menu, dialog, list, custom |
| `config_create` | Generate config files — factions, missions, entity catalogs, editor placeables |
| `server_config` | Generate dedicated server config for local testing |
| `mod_validate` | Validate project structure, scripts, prefabs, configs, and naming |
| `mod_build` | Build the addon using the Workbench CLI |

### Live Workbench Tools

Control a running Workbench instance over TCP. Requires the handler scripts installed (see setup above).

| Tool | What it does |
|------|-------------|
| `wb_launch` | Start Workbench if not running, wait for NET API |
| `wb_connect` | Test connection to Workbench |
| `wb_state` | Full state snapshot — mode, world, entity count, selection |
| `wb_play` | Switch to game mode (Play in Editor) |
| `wb_stop` | Return to edit mode |
| `wb_save` | Save the current world |
| `wb_undo_redo` | Undo or redo the last action |
| `wb_open_resource` | Open a resource in its editor |
| `wb_reload` | Reload scripts or plugins without restarting |
| `wb_execute_action` | Run any Workbench menu action by path |
| `wb_entity_create` | Create entity from prefab at a position |
| `wb_entity_delete` | Delete entity by name |
| `wb_entity_list` | List and search entities in the world |
| `wb_entity_inspect` | Get entity details — properties, components, children |
| `wb_entity_modify` | Move, rotate, rename, reparent, set/clear/get/list properties, list/add/remove array items |
| `wb_entity_select` | Select, deselect, clear, get current selection |
| `wb_component` | Add, remove, list entity components — supports lookup by name or index (for unnamed entities) |
| `wb_terrain` | Query terrain height and world bounds |
| `wb_layers` | Create, delete, rename layers, set visibility/active |
| `wb_resources` | Register resources, rebuild database |
| `wb_prefabs` | Create templates, save, GUID lookup |
| `wb_clipboard` | Copy, cut, paste, duplicate entities |
| `wb_script_editor` | Read/write lines in the open script file |
| `wb_localization` | String table CRUD for localization |
| `wb_projects` | List loaded projects, open `.gproj` files |
| `wb_validate` | Material and texture validation |

### Mod Patterns

10 built-in templates for `mod_create`:

`game-mode` `custom-faction` `custom-action` `spawn-system` `custom-component` `modded-behavior` `admin-tool` `custom-vehicle` `weapon-reskin` `hud-widget`

### MCP Resources

| URI | Description |
|-----|-------------|
| `enfusion://class/{className}` | Full class docs with inheritance, methods, ancestors/descendants |
| `enfusion://pattern/{patternName}` | Mod pattern definition with all templates |
| `enfusion://group/{groupName}` | API group with class list |

## Configuration

All optional. Sensible defaults are used when nothing is set.

| Environment Variable | Description | Default |
|---------------------|-------------|---------|
| `ENFUSION_PROJECT_PATH` | Default mod output directory | `~/Documents/My Games/ArmaReforgerWorkbench/addons` |
| `ENFUSION_WORKBENCH_PATH` | Path to Arma Reforger Tools | `C:\Program Files (x86)\Steam\steamapps\common\Arma Reforger Tools` |
| `ENFUSION_GAME_PATH` | Path to the Arma Reforger game install (used as CWD when launching Workbench so base-game addons resolve correctly) | Auto-detected from sibling of `ENFUSION_WORKBENCH_PATH` |
| `ENFUSION_WORKBENCH_HOST` | NET API host | `127.0.0.1` |
| `ENFUSION_WORKBENCH_PORT` | NET API port | `5775` |

Config can also be loaded from `~/.enfusion-mcp/config.json`. Environment variables take priority.

## Requirements

- **Node.js 20+**
- **Arma Reforger Tools** (Steam) — needed for `mod_build` and all `wb_*` tools

## Development

```bash
git clone https://github.com/steffenbk/enfusion-mcp-BK.git
cd enfusion-mcp-BK
npm install
npm run scrape   # Build API index from Workbench docs
npm run build
npm test         # 187 tests
```

## License

MIT
