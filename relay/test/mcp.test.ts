// The device tools as an MCP server (mcp.ts), with the official MCP client.
import type http from "node:http";
import type { AddressInfo } from "node:net";
import { resolve } from "node:path";
import { Client } from "@modelcontextprotocol/sdk/client/index.js";
import { StdioClientTransport } from "@modelcontextprotocol/sdk/client/stdio.js";
import { StreamableHTTPClientTransport } from "@modelcontextprotocol/sdk/client/streamableHttp.js";
import { afterEach, describe, expect, it } from "vitest";
import { single, startMcp, type ToolHost } from "../src/mcp.ts";
import { toolDefs } from "../src/tools.ts";
import { JPEG } from "./fixtures.ts";

const TOKEN = "mcp-token-0123456789";
let srv: http.Server | null = null, clients: Client[] = [];
afterEach(async () => {
  for (const c of clients) await c.close().catch(() => {});
  clients = [];
  if (srv) await new Promise(r => { srv!.closeAllConnections(); srv!.close(r); });
  srv = null;
});

async function start(host?: Partial<ToolHost>) {
  const calls: [string, Record<string, unknown>][] = [], logs: object[] = [];
  const h: ToolHost = {
    list: () => toolDefs({ camera: true }),
    call: async (name, args) => {
      calls.push([name, args]);
      if (name === "look") return { text: "A picture.", image: { data: JPEG, mimeType: "image/jpeg" } };
      if (name === "set_timer") throw new Error("boom");
      return { text: "It is 09:00." };
    },
    ...host,
  };
  srv = await startMcp(single(TOKEN, h), 0, e => logs.push(e));
  const url = `http://127.0.0.1:${(srv.address() as AddressInfo).port}/mcp`;
  return { url, calls, logs };
}
async function client(url: string, token = TOKEN) {
  const c = new Client({ name: "test", version: "1" });
  await c.connect(new StreamableHTTPClientTransport(new URL(url), { requestInit: { headers: { Authorization: `Bearer ${token}` } } }));
  clients.push(c);
  return c;
}

describe("MCP server", () => {
  it("listens on 127.0.0.1 only and needs the token", async () => {
    const { url } = await start();
    expect((srv!.address() as AddressInfo).address).toBe("127.0.0.1");
    await expect(client(url, "wrong-token-000000000")).rejects.toThrow();
    expect((await fetch(url.replace("/mcp", "/other"))).status).toBe(404);
  });

  it("lists the device tools and runs them, logging names and timings only", async () => {
    const { url, calls, logs } = await start();
    const c = await client(url);
    const names = (await c.listTools()).tools.map(t => t.name);
    expect(names).toContain("get_time");
    expect(names).toContain("look");
    const r = await c.callTool({ name: "get_time", arguments: { secret: "words" } });
    expect(r.content).toEqual([{ type: "text", text: "It is 09:00." }]);
    expect(calls).toEqual([["get_time", { secret: "words" }]]);
    expect(logs).toEqual([{ ev: "tool", name: "get_time", ms: expect.any(Number) }]);
    expect(JSON.stringify(logs)).not.toContain("words");
  });

  it("returns the camera picture as MCP image content", async () => {
    const { url } = await start();
    const r = await client(url).then(c => c.callTool({ name: "look", arguments: {} }));
    expect(r.content).toEqual([{ type: "image", data: Buffer.from(JPEG).toString("base64"), mimeType: "image/jpeg" }, { type: "text", text: "A picture." }]);
  });

  it("reports unknown and failing tools as tool errors", async () => {
    const { url, logs } = await start();
    const c = await client(url);
    expect(await c.callTool({ name: "home_control", arguments: {} })).toMatchObject({ isError: true, content: [{ text: "Unknown tool." }] });
    expect(await c.callTool({ name: "set_timer", arguments: {} })).toMatchObject({ isError: true, content: [{ text: "The tool failed." }] });
    expect(logs).toContainEqual({ ev: "tool_error", name: "set_timer", err: "Error" });
  });

});
