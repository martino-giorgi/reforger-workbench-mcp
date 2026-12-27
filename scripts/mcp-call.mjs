// Call one tool of the built MCP server (dist/) over stdio, the way an MCP host does.
//   node scripts/mcp-call.mjs <tool> ['{"json":"args"}']
//   node scripts/mcp-call.mjs --list            names of all the tools
import { Client } from "@modelcontextprotocol/sdk/client/index.js";
import { StdioClientTransport } from "@modelcontextprotocol/sdk/client/stdio.js";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const [tool, json = "{}"] = process.argv.slice(2);
if (!tool) {
  console.error("usage: node scripts/mcp-call.mjs <tool> ['{...}'] | --list");
  process.exit(2);
}

const entry = resolve(dirname(fileURLToPath(import.meta.url)), "..", "dist", "index.js");
const transport = new StdioClientTransport({ command: process.execPath, args: [entry], stderr: "ignore" });
const client = new Client({ name: "mcp-call", version: "1.0.0" });
await client.connect(transport);
try {
  if (tool === "--list") {
    const { tools } = await client.listTools();
    console.log(tools.map((t) => t.name).join("\n"));
  } else {
    const result = await client.callTool({ name: tool, arguments: JSON.parse(json || "{}") }, undefined, { timeout: 400_000 });
    for (const part of result.content ?? []) {
      console.log(part.type === "text" ? part.text : `[${part.type}]`);
    }
    if (result.isError) console.log("(isError)");
  }
} finally {
  await client.close();
}
