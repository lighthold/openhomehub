# Security policy

## Reporting a vulnerability

Report it privately: open this repository's **Security** tab and choose **Report a vulnerability**. Only the
maintainers see the report. Please do not open a public issue, pull request or discussion for a security problem.

Include what you found, where (file and line, or the request and response), how to reproduce it, and what an attacker
gains. A proof of concept against your own device and your own relay is welcome; never test against someone else's.

You get an answer within 7 days. Once a fix is out we publish an advisory and credit you, unless you prefer not to be
named.

## Supported versions

Only the latest commit on `main` and the latest firmware image built from it get fixes. Devices update over the air
from their owner's relay, so a fix reaches a device when its owner rebuilds and pushes the image.

## Scope

In scope:

- **Relay** (`relay/`, the Node service on the owner's Mac): device authentication (`devices` tokens, one per device; `deviceTokens`), firmware upload
  and download (`otaToken`, board and chip checks), the device tools' MCP server on `127.0.0.1` (`mcpToken`), the
  agent permission policy (a voice question that gets the agent to run a command, edit a file or take a picture
  outside a conversation), anything that lets a device or a stranger on the LAN reach the agent, another device's
  session, its alarms or its pictures, and anything spoken, seen or answered that ends up in a log or a file.
- **Firmware** (`firmware/`): the Wi-Fi setup portal and USB setup commands, OTA image checks (the ed25519
  signature, `firmware/openhomehub/ota_sig.h`), TLS certificate checks
  towards a `wss://` relay, the Home Assistant client, the Matter accessory and its setup code, the AirPlay receiver
  (`firmware/openhomehub/src/airplay/`, off by default), parsing of anything that arrives over the network.
- **Build and setup scripts** (`firmware/*.sh`, `firmware/openhomehub/*.sh`, `tools/`): anything that leaks a
  secret into a file, a log, the command line or a commit.
- **This repository**: a secret or personal data committed by mistake.

Out of scope:

- Bugs in third-party software and services (OpenCode and its model providers, Hex, macOS, Node.js,
  ESP-IDF, arduino-esp32, LVGL, esp-matter): report those to their projects. A way this project uses them insecurely
  is in scope.
- Attacks that need physical access to an unlocked device, its USB port or the owner's Mac, or control of the owner's
  Wi-Fi network, agent account or Home Assistant, unless the project makes them worse than they need to be. A plain
  `ws://` relay sends the device token unencrypted on the LAN by design (`relay/README.md`).

What the device token is worth, and how it can leak without any control of the Wi-Fi:

- **The device token also authorises approvals.** Whoever holds it can connect as the device and answer the relay's
  `{"approve":...}` questions (`{"t":"approve","allow":true}`), that is, allow the agent's permission requests that
  the policy leaves to the owner (fetches, third-party tools; never shell, edits, deletes or moves by policy, but a
  tap on Allow covers those too). It also reads notifications and the screen status. Treat it like a password: one per
  device, at least 16 random characters, rotated if a device is lost.
- **mDNS spoofing needs no Wi-Fi control.** A `RELAY_URL` with a `<name>.local` host is resolved by multicast DNS,
  which any device on the same LAN (a guest's phone, a compromised smart plug) can answer first. The device then
  connects to that host and sends its token. Use the Mac's fixed IP address (a DHCP reservation in the router) in
  `RELAY_URL`, as `relay/scripts/install.sh` suggests, or `wss://` with certificate checks. Firmware images are
  signed (`relay/README.md`, "Signed images"), so a spoofed relay cannot install firmware, but it can take the
  token.
- A relay run with weak or reused tokens, or an OpenCode `orb` agent the owner gave more rights than the relay sets
  up: wider `agent.allow` patterns, `agent.mcpScope: "inherit"` (the device's agent then also starts the owner's own
  MCP servers; the `orb` agent's permissions still refuse their tools) or `agent.extraMcpServers`.
- Denial of service by flooding a relay with traffic.

## Secrets in this repository

No secret belongs in git. Each one has a committed example with placeholders and lives only on the owner's machine,
on the device or in the relay's data directory on the owner's Mac:

| Secret | Where it lives | Example |
|---|---|---|
| `devices[].token` (`deviceTokens`), `otaToken` (and the home location) | `~/Library/Application Support/openhomehub/config.json` on the relay's Mac, mode 600 (`OPENHOMEHUB_DATA` moves it) | `relay/config.example.json` |
| `mcpToken` (the device tools' MCP server, one per device; it binds the tools to that device) | `devices/<id>/state.json` in the same directory, generated on first start | none |
| OTA upload token for `ota_push.sh` | `OTA_TOKEN` in the environment or the macOS Keychain (service `openhomehub-relay-ota`) | none |
| OTA signing key (ed25519; its public half goes into the firmware) | `~/.config/openhomehub/ota-signing.key`, mode 600, created by `firmware/build.sh` on first use (`OPENHOMEHUB_OTA_KEY` moves it); the generated `firmware/openhomehub/ota_pubkey.h` holds only the public key and is git-ignored | none |
| Model provider logins and API keys | OpenCode's own configuration (`/connect` in `opencode`; the Claude Agent provider uses Claude Code's login); the relay never reads them. With `agent.mcpScope: "device-only"` it reads only the MCP server names OpenCode's `debug config` lists, to disable those servers, and logs their count | none |
| Tokens of `agent.extraMcpServers` (for example a Home Assistant access token in `headers`) | `config.json`, mode 600; passed to OpenCode in each ACP session, never logged | none |
| `RELAY_URL`, `DEVICE_TOKEN`, `HA_URL`, `HA_TOKEN` | `firmware/openhomehub/secrets.h`, generated by `make_secrets.sh` from the environment or the macOS Keychain | `firmware/openhomehub/secrets.example.h` |
| Wi-Fi name and password | the device's flash (setup portal or `tools/wifi-setup.sh`) | none: never in a file |
| Matter setup code | the device's flash, random per device | none |

`.gitignore` keeps these files out, `tools/git-hooks/pre-commit` stops a commit that contains a secret, and CI runs
[gitleaks](https://github.com/gitleaks/gitleaks) with `.gitleaks.toml` on every pull request and push. If a secret
reached a commit anyway, rotate it first (new device tokens in `config.json` and `secrets.h`, a new OTA token), then
remove it from the history.

## Publishing a public copy

The public repository starts from a fresh one-commit history made by `tools/make-public-copy.sh <out-dir>
<private-patterns-file>`. It copies only the tracked files of the current commit, refuses to run unless the
repository commits with a GitHub no-reply address, and refuses to run without gitleaks or without the private pattern
list (names, addresses, places, LAN addresses) that the maintainer keeps outside the repository. It scans the copy
with gitleaks and checks every file against the pattern list, binary files (images, models, fonts) through `strings`,
naming the files that match but never the matched text. It never pushes.

## Repository settings to enable when the repository is public

The maintainers switch these on in the repository's settings when it goes public:

- **Private vulnerability reporting** (Settings → Advanced Security), so the reporting route above works
  ([GitHub docs](https://docs.github.com/en/code-security/security-advisories/working-with-repository-security-advisories/configuring-private-vulnerability-reporting-for-a-repository)).
- **Secret scanning**, which runs automatically and free on public repositories, and **push protection**, which is
  off by default and must be enabled for the repository
  ([secret scanning](https://docs.github.com/en/code-security/secret-scanning/introduction/about-secret-scanning),
  [push protection](https://docs.github.com/en/code-security/secret-scanning/introduction/about-push-protection)).
- **Dependabot alerts** and **Dependabot security updates**; version updates are configured in
  `.github/dependabot.yml` (relay npm packages and GitHub Actions).
- **Code scanning** with CodeQL's default setup (JavaScript/TypeScript and C/C++).
- A **branch ruleset** on `main`: pull requests only, the `CI` workflow's checks required, no force pushes.
- **Actions**: workflow permissions read-only by default, and approval required before workflows run for
  first-time contributors' pull requests.
