// A tiny ACP agent for the tests, speaking ACP over stdio with the official SDK. What it does in a turn depends on the
// last line of the prompt text:
//   say:<text>          streams <text> back in a few chunks
//   slow:<ms>:<text>    waits <ms>, then says <text> (two devices' turns overlap)
//   perm:<kind>:<title> asks for permission for a tool call, then says "allowed" or "denied"
//   permalways:<kind>:<title>  the same, but offers only "allow_always" and "reject_once"
//   permname:<name>:<title>    the same, with kind "other" and the tool's programmatic name
//   hang                waits for session/cancel, then ends with stopReason "cancelled"
//   deaf                ignores session/cancel and never ends
//   crash               exits at once
//   blocks              answers with the number of prompt blocks it got
//   status              reports a plan and a tool call (session/update), then says "done"
//   agents:<json>       sends config_option_update with these agents ([{value, name, description}]), then says "ok"
//   mode                says the agent (mode) the session runs
// FAKE_AGENT_MODES: the agents ([{value, name, description}]) session/new offers in the config option "mode".
// Everything it receives is appended to $FAKE_AGENT_LOG as JSON lines, for the tests to read.
// Env: FAKE_AGENT_LOAD=0 turns off loadSession, FAKE_AGENT_RESUME=1
// offers session/resume. Loading or resuming the session id "gone" fails like a deleted session.
import { appendFileSync } from "node:fs";
import { Readable, Writable } from "node:stream";
import * as acp from "@agentclientprotocol/sdk";

const logFile = process.env.FAKE_AGENT_LOG;
const note = (o: object) => { if (logFile) appendFileSync(logFile, JSON.stringify(o) + "\n"); };
const cancels = new Map<string, () => void>();
let n = 0;
const modes = new Map<string, string>();
const modeOption = (agents: { value: string; name: string; description?: string }[]): acp.SessionConfigOption[] =>
  [{ id: "mode", name: "Agent", category: "mode", type: "select", currentValue: "build", options: agents }];

const app = acp.agent({ name: "fake" })
  .onRequest(acp.methods.agent.initialize, async () => ({
    protocolVersion: acp.PROTOCOL_VERSION,
    agentCapabilities: { loadSession: process.env.FAKE_AGENT_LOAD !== "0", mcpCapabilities: { http: true },
                         sessionCapabilities: { close: {}, delete: {}, ...(process.env.FAKE_AGENT_RESUME === "1" ? { resume: {} } : {}) } },
    agentInfo: { name: "fake", version: "1" },
  }))
  .onRequest(acp.methods.agent.session.new, async ({ params }) => {
    const sessionId = `s${++n}`;
    note({ m: "new", sessionId, cwd: params.cwd, mcpServers: params.mcpServers,
           env: Object.fromEntries(["OPENCODE_DISABLE_PROJECT_CONFIG", "OPENCODE_CONFIG_CONTENT"].map(k => [k, process.env[k]])) });
    modes.set(sessionId, "build");
    return { sessionId, ...(process.env.FAKE_AGENT_MODES ? { configOptions: modeOption(JSON.parse(process.env.FAKE_AGENT_MODES)) } : {}) };
  })
  .onRequest(acp.methods.agent.session.resume, async ({ params }) => {
    note({ m: "resume", sessionId: params.sessionId });
    if (params.sessionId === "gone") throw acp.RequestError.resourceNotFound(params.sessionId);
    return {};
  })
  .onRequest(acp.methods.agent.session.load, async ({ params, client }) => {
    note({ m: "load", sessionId: params.sessionId, mcpServers: params.mcpServers });
    if (params.sessionId === "gone") throw acp.RequestError.resourceNotFound(params.sessionId);
    // History replay: the client must not speak this.
    await client.notify(acp.methods.client.session.update, { sessionId: params.sessionId, update: { sessionUpdate: "agent_message_chunk", content: { type: "text", text: "OLD HISTORY. " } } });
    return {};
  })
  .onRequest(acp.methods.agent.session.close, async ({ params }) => { note({ m: "close", sessionId: params.sessionId }); return {}; })
  .onRequest(acp.methods.agent.session.delete, async ({ params }) => { note({ m: "delete", sessionId: params.sessionId }); return {}; })
  .onRequest(acp.methods.agent.session.setConfigOption, async ({ params }) => {
    note({ m: "option", sessionId: params.sessionId, configId: params.configId, value: params.value });
    if (params.configId === "bogus") throw acp.RequestError.invalidParams({ configId: "unknown" });
    if (params.configId === "mode") modes.set(params.sessionId, String(params.value));
    return { configOptions: [] };
  })
  .onNotification(acp.methods.agent.session.cancel, async ({ params }) => { note({ m: "cancel", sessionId: params.sessionId }); cancels.get(params.sessionId)?.(); })
  .onRequest(acp.methods.agent.session.prompt, async ({ params, client }) => {
    const texts = params.prompt.map(b => (b.type === "text" ? b.text : `[${b.type}]`));
    note({ m: "prompt", sessionId: params.sessionId, texts });
    const cmd = texts.join("\n").split("\n").at(-1) ?? "";
    const say = (text: string) => client.notify(acp.methods.client.session.update, { sessionId: params.sessionId, update: { sessionUpdate: "agent_message_chunk", content: { type: "text", text } } });
    if (cmd.startsWith("say:")) {
      const text = cmd.slice(4);
      for (let i = 0; i < text.length; i += 7) await say(text.slice(i, i + 7));
      return { stopReason: "end_turn" };
    }
    if (cmd.startsWith("slow:")) {
      const [, ms, ...rest] = cmd.split(":");
      note({ m: "slow_start", sessionId: params.sessionId, at: Date.now() });
      await new Promise(r => setTimeout(r, Number(ms)));
      note({ m: "slow_end", sessionId: params.sessionId, at: Date.now() });
      await say(rest.join(":"));
      return { stopReason: "end_turn" };
    }
    if (/^perm(?:always|name)?:/.test(cmd)) {
      const [verb, a, ...rest] = cmd.split(":"), title = rest.join(":");
      const once = verb !== "permalways", named = verb === "permname";
      const r = await client.request(acp.methods.client.session.requestPermission, {
        sessionId: params.sessionId,
        toolCall: { toolCallId: "t1", title, kind: (named ? "other" : a) as acp.ToolKind, status: "pending", ...(named ? { name: a } : {}) },
        options: [...(once ? [{ optionId: "ok", name: "Allow", kind: "allow_once" as const }] : []), { optionId: "always", name: "Always", kind: "allow_always" },
                  { optionId: "no", name: "Reject", kind: "reject_once" }],
      });
      note({ m: "perm_answer", outcome: r.outcome });
      if (r.outcome.outcome === "selected" && r.outcome.optionId === "ok") await say("allowed");
      return { stopReason: "end_turn" };
    }
    if (cmd === "hang") { await new Promise<void>(res => cancels.set(params.sessionId, res)); return { stopReason: "cancelled" }; }
    if (cmd === "deaf") { await new Promise(() => {}); }
    if (cmd === "crash") process.exit(3);
    if (cmd === "status") {
      const upd = (update: acp.SessionUpdate) => client.notify(acp.methods.client.session.update, { sessionId: params.sessionId, update });
      await upd({ sessionUpdate: "plan", entries: [{ content: "Look up the weather", priority: "high", status: "in_progress" }, { content: "Answer", priority: "medium", status: "pending" }] });
      await upd({ sessionUpdate: "tool_call", toolCallId: "w1", title: "openhomehub_get_weather", kind: "other", status: "in_progress" });
      await upd({ sessionUpdate: "tool_call_update", toolCallId: "w1", status: "completed" });
      await upd({ sessionUpdate: "plan", entries: [{ content: "Look up the weather", priority: "high", status: "completed" }, { content: "Answer", priority: "medium", status: "completed" }] });
      await say("done");
      return { stopReason: "end_turn" };
    }
    if (cmd.startsWith("agents:")) {
      await client.notify(acp.methods.client.session.update, { sessionId: params.sessionId, update: { sessionUpdate: "config_option_update", configOptions: modeOption(JSON.parse(cmd.slice(7))) } });
      await say("ok");
      return { stopReason: "end_turn" };
    }
    if (cmd === "mode") { await say(`mode ${modes.get(params.sessionId)}`); return { stopReason: "end_turn" }; }
    if (cmd === "blocks") { await say(String(params.prompt.length)); return { stopReason: "end_turn" }; }
    return { stopReason: "end_turn" };
  });

app.connect(acp.ndJsonStream(Writable.toWeb(process.stdout) as WritableStream<Uint8Array>, Readable.toWeb(process.stdin) as ReadableStream<Uint8Array>));
