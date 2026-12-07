// agent.mcpScope and agent.extraMcpServers: how OpenCode is kept to the device tools (src/scope.ts), with a fake
// `opencode debug config`.
import { describe, expect, it } from "vitest";
import { defaults, merge, resolveAgent, validate, type AgentConfig, type Config } from "../src/config.ts";
import { launchPlan, opencodeServerNames, type ScopeIo } from "../src/scope.ts";

const agent = (over: Partial<AgentConfig>) => resolveAgent({ ...defaults("/data").agent, ...over });
const io = (debug: string | Error = "[]", env: NodeJS.ProcessEnv = {}) => {
  const runs: { cmd: string; args: string[]; cwd: string; env: NodeJS.ProcessEnv }[] = [];
  const x: ScopeIo & { runs: typeof runs } = {
    env, runs,
    run: async (cmd, args, opts) => { runs.push({ cmd, args, ...opts }); if (debug instanceof Error) throw debug; return debug; },
  };
  return x;
};
const HA = { type: "http" as const, name: "home-assistant", url: "http://ha.local:8123/api/mcp", headers: [{ name: "Authorization", value: "Bearer x" }] };

// What `opencode debug config` prints (2.4.5): the sources in order, each with its parsed config (here with a secret
// the relay must not carry over).
const OPENCODE_DEBUG = "some log line\n" + JSON.stringify([
  { type: "document", path: "/home/sam/.config/opencode/opencode.json", info: { model: { providerID: "p", model: "m" }, mcp: { servers: {
    github: { type: "local", command: ["gh-mcp"], environment: { TOKEN: "secret" }, disabled: false },
    stripe: { type: "remote", url: "https://mcp.stripe.com", headers: { Authorization: "Bearer secret" }, disabled: false },
    old: { type: "local", command: ["x"], disabled: true },
  } } } },
  { type: "directory", path: "/home/sam/.config/opencode" },
  { type: "document", path: "/etc/opencode/opencode.json", info: { mcp: { legacy: { type: "local", command: ["y"], enabled: true }, "home-assistant": { type: "remote", url: "u" } } } },
]);

const load = (agentOver: object) => validate(merge(defaults("/d"), { devices: [{ token: "t".repeat(20), name: "A" }], agent: agentOver }) as Config);

describe("config", () => {
  it("device-only is the default; the scope is device-only or inherit", () => {
    expect(defaults("/d").agent.mcpScope).toBe("device-only");
    expect(defaults("/d").agent.extraMcpServers).toEqual([]);
    expect(() => load({ mcpScope: "all" })).toThrow(/agent.mcpScope/);
    expect(load({ mcpScope: "inherit" }).agent.mcpScope).toBe("inherit");
  });

  it("checks agent.extraMcpServers: a name, not openhomehub, not twice, stdio or http", () => {
    expect(() => load({ extraMcpServers: {} })).toThrow(/must be a list/);
    expect(() => load({ extraMcpServers: [{ name: "openhomehub", command: "x" }] })).toThrow(/"openhomehub" is taken/);
    expect(() => load({ extraMcpServers: [{ name: "a", command: "x" }, { name: "a", command: "y" }] })).toThrow(/"a" is taken/);
    expect(() => load({ extraMcpServers: [{ name: "a b", command: "x" }] })).toThrow(/needs a name/);
    expect(() => load({ extraMcpServers: [{ name: "a" }] })).toThrow(/needs a command/);
    expect(() => load({ extraMcpServers: [{ name: "a", type: "http", url: "ftp://x" }] })).toThrow(/url must be/);
    expect(() => load({ extraMcpServers: [{ name: "a", type: "ws", url: "http://x" }] })).toThrow(/type must be/);
    expect(() => load({ extraMcpServers: [{ name: "a", command: "x", env: { A: "1" } }] })).toThrow(/env must be a list/);
    // Missing args, env and headers are filled in as ACP wants them.
    expect(load({ extraMcpServers: [{ name: "a", command: "x" }, { name: "b", type: "http", url: "http://ha.local/mcp" }] }).agent.extraMcpServers)
      .toEqual([{ name: "a", command: "x", args: [], env: [] }, { name: "b", type: "http", url: "http://ha.local/mcp", headers: [] }]);
  });
});

describe("device-only", () => {
  it("disables every server of OpenCode's other config sources and skips project configs", async () => {
    const x = io(OPENCODE_DEBUG, { PATH: "/bin", OPENCODE_CONFIG_CONTENT: "{\"from\":\"shell\"}" });
    const p = await launchPlan(agent({ cwd: "/data/workspace", extraMcpServers: [HA] }), x);
    // The probe sees the environment the agent gets, without the relay's inline config.
    expect(x.runs).toEqual([{ cmd: "opencode", args: ["debug", "config", "--standalone"], cwd: "/data/workspace",
                              env: { PATH: "/bin", OPENCODE_DISABLE_CLAUDE_CODE: "1", OPENCODE_DISABLE_PROJECT_CONFIG: "1" } }]);
    const content = JSON.parse(p.env.OPENCODE_CONFIG_CONTENT);
    // Every server but the extra one of the same name; disabled ones too (harmless), the older {name: {...}} form too.
    expect(Object.keys(content.mcp.servers).sort()).toEqual(["github", "legacy", "old", "stripe"]);
    expect(content.mcp.servers.github).toEqual({ type: "local", command: ["true"], disabled: true });
    expect(JSON.stringify(p)).not.toContain("secret");
    expect(content.default_agent).toBe("orb");
    expect(p).toEqual({ env: expect.objectContaining({ OPENCODE_DISABLE_PROJECT_CONFIG: "1", OPENCODE_DISABLE_CLAUDE_CODE: "1" }), disabled: 4 });
  });

  it("the extra servers' tools are asked about, not denied by the orb agent's catch-all", async () => {
    const p = await launchPlan(agent({ extraMcpServers: [HA] }), io());
    const perms = JSON.parse(p.env.OPENCODE_CONFIG_CONTENT).agents.orb.permissions;
    expect(perms[0]).toEqual({ action: "*", resource: "*", effect: "deny" });
    expect(perms.slice(-2)).toEqual([{ action: "home-assistant_*", resource: "*", effect: "ask" }, { action: "home_assistant_*", resource: "*", effect: "ask" }]);
  });

  it("keeps servers the relay config puts into OPENCODE_CONFIG_CONTENT itself", async () => {
    const own = { mcp: { servers: { github: { type: "local", command: ["my-gh"] } } } };
    const p = await launchPlan(agent({ env: { OPENCODE_CONFIG_CONTENT: JSON.stringify(own) } }), io(OPENCODE_DEBUG));
    expect(JSON.parse(p.env.OPENCODE_CONFIG_CONTENT).mcp.servers.github).toEqual({ type: "local", command: ["my-gh"] });
  });

  it("says so when the servers cannot be listed, or the inline config is not JSON", async () => {
    const p = await launchPlan(agent({}), io(new Error("spawn opencode ENOENT\nmore")));
    expect(p.warning).toBe("cannot list OpenCode's MCP servers (spawn opencode ENOENT): they stay on");
    expect(JSON.parse(p.env.OPENCODE_CONFIG_CONTENT).default_agent).toBe("orb");      // still the orb agent
    const q = await launchPlan(agent({ env: { OPENCODE_CONFIG_CONTENT: "{oops" } }), io(OPENCODE_DEBUG));
    expect(q.warning).toMatch(/not a JSON object/);
    expect(q.env.OPENCODE_CONFIG_CONTENT).toBe("{oops");
  });

  it("reads server names from both config shapes", () => {
    expect(opencodeServerNames(OPENCODE_DEBUG).sort()).toEqual(["github", "home-assistant", "legacy", "old", "stripe"]);
    expect(opencodeServerNames("[]")).toEqual([]);
    expect(() => opencodeServerNames("no json here")).toThrow();
  });
});

describe("inherit", () => {
  it("runs no probe and leaves OpenCode's servers alone; extra servers' tools are still asked about", async () => {
    const x = io(OPENCODE_DEBUG);
    const plain = await launchPlan(agent({ mcpScope: "inherit" }), x);
    expect(plain).toEqual({ env: agent({}).env });
    const p = await launchPlan(agent({ mcpScope: "inherit", extraMcpServers: [HA] }), x);
    const content = JSON.parse(p.env.OPENCODE_CONFIG_CONTENT);
    expect(content.mcp).toBeUndefined();
    expect(content.agents.orb.permissions.at(-1)).toEqual({ action: "home_assistant_*", resource: "*", effect: "ask" });
    expect(p.env.OPENCODE_DISABLE_PROJECT_CONFIG).toBeUndefined();
    expect(x.runs).toEqual([]);
  });
});
