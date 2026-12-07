// The agent: OpenCode, started as `opencode acp` (the relay talks ACP to it over stdio). OpenCode reaches the model
// providers itself (OpenAI, Anthropic, Google and others; https://opencode.ai/docs/providers/), so the relay needs no
// other agent. agent.command can point at another opencode binary; agent.env and agent.options are added on top.

// OpenCode reads extra config from OPENCODE_CONFIG_CONTENT on top of the user's own (models, providers and logins
// stay theirs). It adds a primary agent "orb" that can use only the relay's device tools (MCP server "openhomehub", so the
// tools are named openhomehub_*) and web fetch/search: no shell, no file reads or edits, no subagents. The permission
// list is evaluated last-match-wins (https://opencode.ai/docs/agents/), so the catch-all deny comes first.
export const OPENCODE_ORB_AGENT = {
  agents: {
    orb: {
      description: "OpenHomeHub voice assistant",
      mode: "primary",
      system: "You are a voice assistant that talks through a small speaker on a desk. Follow the voice instructions in the conversation: short spoken answers, no markdown, in the language the person spoke.",
      permissions: [
        { action: "*", resource: "*", effect: "deny" },
        { action: "openhomehub_*", resource: "*", effect: "allow" },
        { action: "webfetch", resource: "*", effect: "allow" },
        { action: "websearch", resource: "*", effect: "allow" },
      ],
    },
  },
  default_agent: "orb",
};

export const OPENCODE_COMMAND = ["opencode", "acp"];
// OPENCODE_DISABLE_CLAUDE_CODE: no CLAUDE.md, skills or prompts from ~/.claude in the orb's sessions.
export const OPENCODE_ENV: Record<string, string> = {
  OPENCODE_CONFIG_CONTENT: JSON.stringify(OPENCODE_ORB_AGENT),
  OPENCODE_DISABLE_CLAUDE_CODE: "1",
};
