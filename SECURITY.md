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

- **Relay** (`relay/`, the Node service on the owner's Mac): device authentication (`devices` tokens, one per device; `deviceTokens`), pairing (the `/pair` socket, `GET /id`, `POST /pair` with
  the control token; [Pairing and finding the relay](#pairing-and-finding-the-relay)), its Home Assistant client
  (`homeAssistant`), firmware upload
  and download (`otaToken`, board and chip checks), the device tools' MCP server on `127.0.0.1` (`mcpToken`), the
  agent permission policy (a voice question that gets the agent to run a command, edit a file or take a picture
  outside a conversation), anything that lets a device or a stranger on the LAN reach the agent, another device's
  session, its alarms or its pictures, and anything spoken, seen or answered that ends up in a log or a file. Also
  the screen API (`/api/screens`, `screens.apiKey`) and the agent monitor, which reads OpenCode's service password
  from `service.json` and must only ever send it to a loopback address.
- **Firmware** (`firmware/`): the Wi-Fi setup portal and USB setup commands, pairing and the relay identity check
  (`pairing.cpp`, `trust.cpp`, `pair_proto.h`), OTA image checks (the ed25519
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
  which any device on the same LAN (a guest's phone, a compromised smart plug) can answer first. A device built with
  such a `RELAY_URL` and a token (`make_secrets.sh`) then connects to that host and sends its token. Use the Mac's
  fixed IP address (a DHCP reservation in the router) in `RELAY_URL`, or `wss://` with certificate checks. Firmware
  images are signed (`relay/README.md`, "Signed images"), so a spoofed relay cannot install firmware, but it can take
  the token. A paired device (the web installer's) also finds the relay over mDNS, but sends its token only to a relay
  that proves the identity it pinned when it paired (below).
- A relay run with weak or reused tokens, or an OpenCode `orb` agent the owner gave more rights than the relay sets
  up: wider `agent.allow` patterns, `agent.mcpScope: "inherit"` (the device's agent then also starts the owner's own
  MCP servers; the `orb` agent's permissions still refuse their tools) or `agent.extraMcpServers`.
- Denial of service by flooding a relay with traffic.

## Pairing and finding the relay

A device from the web installer holds nothing of its owner. It finds the relay over mDNS (`_openhomehub._tcp`, or the
address typed into its setup page), shows a six-digit code, and the owner confirms the code on the Mac
(`npm run pair`). The code is the password of a CPace run (draft-irtf-cfrg-cpace-21, ristretto255 with SHA-512;
`relay/src/cpace.ts`, `firmware/openhomehub/cpace.h`); the exchange is described at the top of
`relay/src/pairing.ts`. This is what it is meant to stop and what it does not.

The fact the design rests on: what goes over the network during pairing (nonces, the relay's identity key, each side's
CPace share, key confirmation tags) lets nobody test codes offline. A share is a uniformly random group element
whatever the code. A tag is made with a key that only someone who used the right code in that run can compute, and
the relay sends its tag only after the device's tag matched. So each run is one online guess at a six-digit code for
whoever takes part in it, and both sides count runs. The run binds the session (both nonces), the relay's identity
key, the device's id and the address the device dialled, so a run cannot be relayed into another connection.
Both implementations pass the draft's test vectors and each other's (`relay/test/cpace.test.ts`,
`firmware/openhomehub/pair_host`).

What an attacker on the same LAN can do, and what stops it:

- **A rogue relay** (answers the device's mDNS query, or takes the relay's IP address) gets one guess per run: the
  device answers its share, and the answer tells it only whether the code it used was right. After three failed runs
  the device waits a minute, then twice as long each round up to an hour, and shows a new code (`pair_guard`,
  `pair_proto.h`). So it cannot hand the device its own token, identity or OTA key.
- **A paired device** pins the relay's identity key (the relay's wake-model key) and the owner's OTA key. Before every
  connection that carries its token it asks `GET /id` with a fresh nonce and the address it dials and checks the
  ed25519 signature; the relay signs only for the address the request reached it on, so a host that took over the
  relay's IP address or forwards to it cannot answer. When the address stops answering, the device searches mDNS for
  the advert with the identity's fingerprint and checks that one the same way. It installs only firmware signed with
  the pinned OTA key, and wake-word models signed with the pinned identity key.
- **A rogue device** that connects to `/pair` gets nothing but the relay's nonce and identity key: no session, a
  1 KB message limit, at most 2 waiting connections per address and 8 in all, 10 hellos per address in 10 minutes.
  When the owner confirms a code, every waiting device gets its own run; only the one that shows that code can answer
  it, and a stranger's device spends one guess (5 wrong answers close its connection).
- **A rogue relay and a rogue device together** (the attacker's relay holds the owner's device while the attacker's
  device waits at the real relay) get the same: the real relay's share gives the attacker's device one guess, not an
  offline search.
- **`POST /pair` and `/unpair`** answer only on loopback with the control token (`control.token` in the relay's data
  folder, mode 600, new at every start), so only someone on the Mac can confirm a code.

What it does not stop:

- **Someone who reads the code off the device's screen** and runs a device that answers before the owner's. The device
  shows its own IP address under the code and `npm run pair` prints the address the paired device connected from: if
  they differ, unpair it at once (`npm run pair -- --unpair <id>`).
- **Someone between the device and the relay** (ARP spoofing, a hostile access point) who passes the traffic through
  unchanged sees the token: the device socket is plain `ws://` on the LAN, as before. The identity check only proves
  that the relay at that address answers.
- **Physical access**: three quick power cycles open the setup hotspot, whose password is on the screen. From there
  the pairing can be forgotten and another relay address entered. A paired device still checks that address's
  identity; a device with a token built in (`make_secrets.sh`) does not, and sends its token to the address typed
  there.

The installer's image holds no secret: GitHub Actions builds it from the tag's source
(`.github/workflows/release.yml`). It does hold the public half of the project's release key.

## Optional P4 hub

The [hub](docs/hub.md) trusts physical access to the USB console. The Thread dataset contains network
credentials stored in device flash. Never include it in issue reports, terminal recordings or relay settings.
Use `THREAD FORGET` with the radio connected before disposal and erase the flash before transferring a device.
Matter reset and relay removal leave the independent Thread router configured.

Switch aliases are shared with the paired relay and can reach the model provider. Use non-sensitive names.
Restrict the P4 node on each accessory to the On/Off cluster and a low-risk endpoint. Anyone able to issue
commands through the paired relay could switch an allowed target. Removing an alias does not revoke the
accessory's ACL. Revoke that separately when changing owners.

## Release images and the project key

`release.yml` signs each board's app image with the project key (an ed25519 key; the private half is only the
repository secret `OTA_PROJECT_KEY`, made with `tools/make_project_key.mjs` and kept offline otherwise; the run fails
without it, or when it is not the key in `relay/src/projectkey.ts`). The signature covers the same manifest as the
owner's (board, version, size, SHA-256).

- **Who installs a release:** the owner's relay checks the signature against the committed public key before it keeps
  an image, and offers it only after the owner agreed on the Mac (`npm run update -- --install`, or `updates.auto`).
  The device checks it again before the image can boot.
- **Which devices trust the project key:** only generic images (the installer's, `GENERIC=1`), next to the owner's
  key pinned at pairing. A self-built image trusts its owner's key alone.
- **Downgrades:** the relay ignores a release that is not newer than what it offers and what the board's devices run;
  a device refuses a project-signed image that is not newer than its firmware, so neither a relay nor someone
  answering for it can roll it back to an older release.
- **What a stolen project key would do:** whoever holds it can sign an image that installer devices accept, but it
  reaches a device only through its owner's relay, which installs nothing the owner did not agree to (unless
  `updates.auto` is on). Rotating the key means a new public key in both files and a release that the devices take,
  signed with the old key, before the new one is used.
- **The release check** is a plain unauthenticated request to the GitHub API every 6 hours: no token, nothing about
  the household.

## Secrets in this repository

No secret belongs in git. Each one has a committed example with placeholders and lives only on the owner's machine,
on the device or in the relay's data directory on the owner's Mac:

| Secret | Where it lives | Example |
|---|---|---|
| `devices[].token` (`deviceTokens`), `otaToken`, `homeAssistant.token` (and the home location) | `~/Library/Application Support/openhomehub/config.json` on the relay's Mac, mode 600 (`OPENHOMEHUB_DATA` moves it); `npm run pair` adds device tokens | `relay/config.example.json` |
| Control token (lets `npm run pair` confirm a code over `127.0.0.1`) | `control.token` in the same directory, mode 600, new at every relay start | none |
| `screens.apiKey` (the screen API: whoever has it can put text on the screens and buttons that ask the agent) | `config.json`, mode 600 | `relay/config.example.json` |
| OpenCode's service password (read by the agent monitor, when it is on) | OpenCode's `~/.local/state/opencode/service.json`, written by OpenCode; the relay reads it at each connect, sends it only to the loopback URL in the same file, and never logs or stores it | none |
| `mcpToken` (the device tools' MCP server, one per device; it binds the tools to that device) | `devices/<id>/state.json` in the same directory, generated on first start | none |
| Project release signing key (ed25519; signs the release images) | the repository secret `OTA_PROJECT_KEY` (GitHub Actions); `tools/make_project_key.mjs` makes it at `~/.config/openhomehub/ota-project.key`, mode 600, to be kept offline; its public half is committed in `relay/src/projectkey.ts` and `firmware/openhomehub/ota_project_pubkey.h` | none |
| OTA upload token for `ota_push.sh` | `OTA_TOKEN` in the environment or the macOS Keychain (service `openhomehub-relay-ota`) | none |
| OTA signing key (ed25519; its public half goes into the firmware) | `~/.config/openhomehub/ota-signing.key`, mode 600, created by `firmware/build.sh` on first use (`OPENHOMEHUB_OTA_KEY` moves it); the generated `firmware/openhomehub/ota_pubkey.h` holds only the public key and is git-ignored | none |
| Model provider logins and API keys | OpenCode's own configuration (`/connect` in `opencode`; the Claude Agent provider uses Claude Code's login); the relay never reads them. With `agent.mcpScope: "device-only"` it reads only the MCP server names OpenCode's `debug config` lists, to disable those servers, and logs their count | none |
| Tokens of `agent.extraMcpServers` (for example a Home Assistant access token in `headers`) | `config.json`, mode 600; passed to OpenCode in each ACP session, never logged | none |
| `RELAY_URL`, `DEVICE_TOKEN`, `HA_URL`, `HA_TOKEN` (optional: only for an image built with them) | `firmware/openhomehub/secrets.h`, generated by `make_secrets.sh` from the environment or the macOS Keychain | `firmware/openhomehub/secrets.example.h` |
| A paired device's token, the relay's address and the pinned public keys | the device's flash (NVS), written when it pairs | none |
| Wi-Fi name and password | the device's flash (setup portal or `tools/wifi-setup.sh`) | none: never in a file |
| Matter setup code | the device's flash, random per device | none |

`.gitignore` keeps these files out, `tools/git-hooks/pre-commit` stops a commit that contains a secret, and CI runs
[gitleaks](https://github.com/gitleaks/gitleaks) with `.gitleaks.toml` on every pull request and push. If a secret
reached a commit anyway, rotate it first (new device tokens in `config.json` and `secrets.h`, a new OTA token), then
remove it from the history.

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
- **Pages** for the web installer: Settings → Pages → Source "GitHub Actions", and under Settings → Environments →
  `github-pages` → Deployment branches and tags a rule of type Tag, `v*` (`.github/workflows/release.yml`).
