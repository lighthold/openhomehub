// The device tools as an MCP server (Streamable HTTP, stateless, JSON responses) on 127.0.0.1 only, with a bearer
// token. The relay hands it to OpenCode in ACP session/new (brain.ts). Tool calls are logged by name and timing only.
// Each device has its own token, and the token decides which device's tools answer: an agent can only act on the device
// it talks for, without choosing one (household.ts).
import http from "node:http";
import { Server } from "@modelcontextprotocol/sdk/server/index.js";
import { StreamableHTTPServerTransport } from "@modelcontextprotocol/sdk/server/streamableHttp.js";
import { CallToolRequestSchema, ListToolsRequestSchema } from "@modelcontextprotocol/sdk/types.js";
import { bearer, safeEqual } from "./logic.ts";
import { DEVICE_SERVER } from "./scope.ts";
import type { ToolDef, ToolResult } from "./tools.ts";

export type ToolHost = { list(): ToolDef[]; call(name: string, args: Record<string, unknown>): Promise<ToolResult>; log?(ev: object): void };
// The tool host a bearer token belongs to, or null. Must compare every token (logic.ts safeEqual), not stop early.
export type Route = (token: string) => ToolHost | null;
// One host behind one token.
export const single = (token: string, host: ToolHost): Route => t => safeEqual(t, token) ? host : null;

function mcpServer(host: ToolHost, log: (ev: object) => void): Server {
  const s = new Server({ name: DEVICE_SERVER, version: "1.0.0" }, { capabilities: { tools: {} } });
  s.setRequestHandler(ListToolsRequestSchema, async () => ({ tools: host.list() }));
  s.setRequestHandler(CallToolRequestSchema, async req => {
    const name = req.params.name, t0 = Date.now();
    if (!host.list().some(t => t.name === name)) return { content: [{ type: "text", text: "Unknown tool." }], isError: true };
    try {
      const r = await host.call(name, (req.params.arguments ?? {}) as Record<string, unknown>);
      log({ ev: "tool", name, ms: Date.now() - t0 });
      return { content: [
        ...(r.image ? [{ type: "image" as const, data: Buffer.from(r.image.data).toString("base64"), mimeType: r.image.mimeType }] : []),
        { type: "text" as const, text: r.text },
      ] };
    } catch (e) {
      log({ ev: "tool_error", name, err: (e as Error).name });
      return { content: [{ type: "text", text: "The tool failed." }], isError: true };
    }
  });
  return s;
}

export function startMcp(route: Route, port: number, log: (ev: object) => void): Promise<http.Server> {
  const srv = http.createServer(async (req, res) => {
    if (!req.url?.startsWith("/mcp")) { res.writeHead(404).end(); return; }
    const host = route(bearer(req.headers.authorization));
    if (!host) { res.writeHead(401).end(); return; }
    const server = mcpServer(host, host.log ?? log);
    const transport = new StreamableHTTPServerTransport({ sessionIdGenerator: undefined, enableJsonResponse: true });
    res.on("close", () => { transport.close().catch(() => {}); server.close().catch(() => {}); });
    try { await server.connect(transport); await transport.handleRequest(req, res); }
    catch { if (!res.headersSent) res.writeHead(500).end(); }
  });
  return new Promise((resolve, reject) => { srv.once("error", reject); srv.listen(port, "127.0.0.1", () => resolve(srv)); });
}
