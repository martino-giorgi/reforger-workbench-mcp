import type { McpServer } from "@modelcontextprotocol/sdk/server/mcp.js";
import { z } from "zod";
import type { Config } from "../config.js";
import { collapseRepeats, filterLog, latestLogDir, activeLogPath, logSize, readLogFrom, summarizeLog, type LogFile } from "../workbench/logs.js";

/** Byte offsets remembered by action=mark, per log file path. */
const marks = new Map<string, number>();

export function registerWbLog(server: McpServer, config: Config): void {
  server.registerTool(
    "wb_log",
    {
      description:
        "Read the log of the running Workbench (newest logs_* folder): console.log (everything, including the game in play mode), script.log (script compilation) or error.log. " +
        "Typical use: action=mark before doing something (reload, play, an in-game test), then action=read with sinceMark=true to get only what that produced. " +
        "action=summary answers 'did that work?': verdict CLEAN / WARNINGS / ERRORS / BROKEN (compile errors or script faults), with similar lines grouped and counted and known engine noise left out. " +
        "level=errors keeps only error lines; `contains` is a case-insensitive regex; `ignore` drops lines containing any of the given texts (known noise). Identical consecutive lines are collapsed.",
      inputSchema: {
        action: z
          .enum(["read", "mark", "summary"])
          .default("read")
          .describe("read (default), mark (remember the current end of the log) or summary (a verdict: errors grouped and counted, known noise left out)"),
        file: z.enum(["console", "script", "error"]).default("console").describe("Which log file"),
        level: z.enum(["all", "warnings", "errors"]).default("all").describe("all, warnings (warnings + errors) or errors"),
        contains: z.string().optional().describe("Keep only lines matching this regex (case-insensitive)"),
        ignore: z.array(z.string()).optional().describe("Drop lines containing any of these texts"),
        sinceMark: z.boolean().default(false).describe("Only what was written after the last action=mark on this file"),
        tail: z.number().int().min(1).max(2000).default(150).describe("Return at most the last N matching lines"),
      },
    },
    async ({ action, file, level, contains, ignore, sinceMark, tail }) => {
      const path = await activeLogPath(config, file as LogFile);
      if (!path) {
        return {
          content: [{ type: "text" as const, text: `No ${file}.log found (latest log folder: ${latestLogDir(config) ?? "none"}).` }],
          isError: true,
        };
      }
      if (action === "mark") {
        marks.set(path, logSize(path));
        return { content: [{ type: "text" as const, text: `Marked ${path} at byte ${marks.get(path)}.` }] };
      }
      const from = sinceMark ? marks.get(path) ?? 0 : 0;
      if (action === "summary") {
        const sum = summarizeLog(readLogFrom(path, from), ignore);
        const out: string[] = [];
        out.push(
          `**Log verdict: ${sum.verdict.toUpperCase()}** — ${sum.lines} line(s)${sinceMark && marks.has(path) ? " since the mark" : ""}`
        );
        if (sum.compileErrors.length) {
          out.push(`\n**Compile errors (${sum.compileErrors.length}):**\n` + sum.compileErrors.map((l) => `- ${l}`).join("\n"));
        }
        if (sum.faults) {
          out.push(
            `\n**Script faults (Virtual Machine Exception): ${sum.faults}** — read the stacks with action=read, contains="Virtual Machine|Reason:|Function"`
          );
        }
        if (sum.errors.length) {
          out.push(
            `\n**Errors: ${sum.errorLines} line(s) in ${sum.errors.length} group(s)**\n` +
              sum.errors.map((g) => `- x${g.count}  ${g.sample}`).join("\n")
          );
        }
        if (sum.warnings.length) {
          out.push(
            `\n**Warnings: ${sum.warningLines} line(s), top groups**\n` + sum.warnings.map((g) => `- x${g.count}  ${g.sample}`).join("\n")
          );
        }
        if (sum.noiseLines) out.push(`\n(${sum.noiseLines} line(s) of known noise left out)`);
        return { content: [{ type: "text" as const, text: out.join("\n") + `\n\n\`${path}\`` }], isError: sum.verdict === "broken" };
      }
      const lines = collapseRepeats(filterLog(readLogFrom(path, from), { level, contains, ignore }));
      const shown = lines.slice(-tail);
      const head =
        `**${file}.log** — ${lines.length} matching line(s)` +
        (shown.length < lines.length ? `, showing the last ${shown.length}` : "") +
        (sinceMark ? (marks.has(path) ? " since the mark" : " (no mark set: whole file)") : "") +
        `\n\`${path}\`\n`;
      return { content: [{ type: "text" as const, text: head + (shown.length ? "\n```\n" + shown.join("\n") + "\n```" : "\n(nothing)") }] };
    }
  );
}
