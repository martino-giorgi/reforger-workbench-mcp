// Raw NET API call, for developing the handlers without going through the MCP server.
//   node scripts/wb-call.mjs <APIFunc> ['{"json":"params"}'] [timeoutMs]
import { Socket } from "node:net";

const [func, json = "{}", timeoutArg = "15000"] = process.argv.slice(2);
if (!func) {
  console.error("usage: node scripts/wb-call.mjs <APIFunc> ['{...}'] [timeoutMs]");
  process.exit(2);
}

const str = (s) => {
  const b = Buffer.from(s, "utf8");
  const l = Buffer.alloc(4);
  l.writeInt32LE(b.length);
  return Buffer.concat([l, b]);
};
const ver = Buffer.alloc(4);
ver.writeInt32LE(1);
const payload = JSON.stringify({ ...JSON.parse(json), APIFunc: func });
const req = Buffer.concat([ver, str("EnfusionMCP"), str("JsonRPC"), str(payload)]);

const chunks = [];
const sock = new Socket();
sock.setTimeout(Number(timeoutArg), () => {
  console.log("TIMEOUT");
  sock.destroy();
});
sock.on("data", (c) => chunks.push(c));
sock.on("error", (e) => console.log("ERROR", e.message));
sock.on("close", () => {
  const b = Buffer.concat(chunks);
  if (b.length < 4) return console.log("(empty response)");
  const l1 = b.readInt32LE(0);
  const status = b.toString("utf8", 4, 4 + l1);
  if (status !== "Ok") return console.log("Workbench:", status);
  const l2 = b.readInt32LE(4 + l1);
  const body = b.toString("utf8", 8 + l1, 8 + l1 + l2);
  try {
    const o = JSON.parse(body);
    for (const [k, v] of Object.entries(o)) {
      if (typeof v === "string" && v.includes("\n")) console.log(`${k}:\n${v}`);
      else console.log(`${k}: ${typeof v === "object" ? JSON.stringify(v) : v}`);
    }
  } catch {
    console.log(body);
  }
});
sock.connect(5775, "127.0.0.1", () => sock.end(req));
