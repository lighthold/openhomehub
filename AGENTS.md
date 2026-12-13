# OpenHomeHub style guide

For people and coding agents working in this repository. [CONTRIBUTING.md](CONTRIBUTING.md) has the process (what
needs an issue or design approval first, the pull request template, the checks); this file says how the code is
built, tested and written.

## The project

OpenHomeHub is a voice and touch device for the desk and its relay. The device (an ESP32 board in a printed case)
listens for its wake word and streams the question to the relay on the owner's Mac; the relay turns speech into text,
asks OpenCode over the Agent Client Protocol, and speaks the answer back.

| Path | What it is |
| --- | --- |
| `relay/` | Node 24 service on the Mac: speech to text, OpenCode over ACP, the device tools as an MCP server, voices, firmware updates |
| `firmware/` | Arduino-ESP32 firmware for every board (`firmware/openhomehub/`), the build and toolchain scripts, host tests |
| `case/` | One folder per case: the SolidCraft timeline, STEP, STL, renders |
| `docs/` | Home Assistant, Matter, sound, AirPlay notes |
| `tools/` | Font, face and render generators, the git hooks, the public-copy script |
| `.github/` | CI, the pull request and issue checks (`.github/scripts/triage.cjs`), templates |

## Ground rules

- **OpenCode is the only supported agent.** Every question goes to OpenCode over ACP; OpenCode reaches the models and
  providers. Do not add another agent, a second agent list, or a path that answers or routes a request before the
  agent (Home Assistant, Matter and the device tools are tools the agent calls). New models and providers belong in
  OpenCode.
- **No personal data.** No real names, email addresses, GitHub handles, cities or home locations, Wi-Fi names, IP or
  MAC addresses, host names or local paths (`/Users/<name>`) in code, tests, docs, logs, commit messages or images.
  Use `192.0.2.x` or `198.51.100.x`, `AA:BB:CC:DD:EE:FF`, an example city, `/Users/<you>`.
- **No secrets.** Tokens, keys and passwords live only in git-ignored files with a committed example
  (`relay/config.example.json`, `firmware/openhomehub/secrets.example.h`); [SECURITY.md](SECURITY.md#secrets-in-this-repository)
  lists them. Install the hook (`git config core.hooksPath tools/git-hooks`) and never bypass it with `--no-verify`;
  a false positive gets a precise allowlist entry in `.gitleaks.toml` in the same commit.
- **Licences.** Third-party code, fonts, images and models need an Apache-2.0 compatible licence and a line in
  [NOTICE](NOTICE). A vendored file you change gets a "Modified for OpenHomeHub from <source>: <what>." line at the top
  (Apache-2.0 §4(b)), and NOTICE says so.
- **One topic per change.** Keep unrelated fixes in their own pull request.

## Build and test

Run the checks for every part you touched before you say a change works, and report what you ran. A firmware change
that was only compiled is "compiles", not "works".

| Part | Command | Notes |
| --- | --- | --- |
| Relay | `cd relay && npm ci && npm run check && npm test` | Typecheck and vitest with fakes; no network |
| Relay, real services | `cd relay && npm run smoke` | Needs Hex, `opencode acp` and macOS voices; optional |
| Firmware | `firmware/setup_toolchain.sh` once, then `BOARD=<board> firmware/build.sh` | Boards: `orb`, `cube`, `orb-mini`, `cube-mini`; build each one you touched |
| AirPlay core | `firmware/openhomehub/airplay_host/build.sh test` | macOS, `brew install libsodium ffmpeg` |
| OTA signature | `firmware/openhomehub/ota_sig_host/build.sh` | Needs libsodium |
| Speaker DSP | `firmware/openhomehub/dsp_host/build.sh` | Host build of `speaker_dsp.cpp` |
| Playback reference | `firmware/openhomehub/echo_host/build.sh` | Host test of codec slots, echo cancellation decisions and amplifier recovery |
| Alarm controls | `firmware/openhomehub/controls_host/build.sh` | Alarm capacity, persistence, failed writes and UTF-8 labels |
| Cancel gate | `firmware/openhomehub/cancel_gate_host/build.sh` | Host build of `cancel_gate.h`: which relay messages count after a cancel |
| Pre-roll | `firmware/openhomehub/preroll_host/build.sh` | Host build of `preroll.h`: the microphone ring a wake-word turn starts with, where the score rose |
| Relay screens | `firmware/openhomehub/screens_host/build.sh` | Host build of `screens.h`: the limits, UTF-8 cuts and store of the relay's extra screens |
| Pairing | `firmware/openhomehub/pair_host/build.sh` | Host build of `cpace.h` and `pair_proto.h` against the CPace draft's test vectors and the shares, tags and signatures of `relay/src/pairing.ts`; Node 24, libsodium |
| Installer images | `GENERIC=1 BOARD=<board> firmware/build.sh` | The web installer's image (no secrets, no keys) and its merged `.bin` in `firmware/build/<board>-generic/web/` |
| Contribution checks | `node --test .github/scripts/triage.test.cjs` | After changing `.github/scripts/` or the templates |
| Secrets | `gitleaks git --no-banner --redact -c .gitleaks.toml .` | CI runs it on every pull request |

## Code

### General

- Start each file with a short comment that says what it is for and why it works the way it does; comment the why,
  not the what.
- Keep changes small and in the existing style of the file. Do not reformat code you did not change.
- Validate input once where it enters (a device message, a config file, a tool call) and pass typed values inward.
- Logs never contain what was said, seen or answered, nor tokens; follow the rules in `relay/README.md` (Privacy and
  logs).
- Update the README or the docs in the same change when behaviour, setup or wiring changes.

### Relay (TypeScript)

- Node runs the sources directly (type stripping): only erasable syntax, so no `enum`, `namespace` or constructor
  parameter properties. Import with the `.ts` extension and mark type-only imports with `type`.
- Strict TypeScript with no build step; `npm run check` covers `src/`, `test/` and `scripts/`.
- Prefer type aliases and plain functions; pin dependency versions exactly.
- Tests live in `relay/test/` and use the fakes there (fake ACP agent, fake Hex, fake voice). Tests never reach the
  network, a real agent or a real device.

### Firmware (C++)

- Arduino-ESP32 with the pinned toolchain from `firmware/setup_toolchain.sh`. Board differences live in the
  `board_*.h` headers, chosen by `BOARD` in `firmware/build.sh`; keep shared code board-neutral.
- Every string shown on screen goes through `i18n.h` (German and English) and must use characters the UI fonts hold.
- Logic that can run on a host (DSP, OTA signature, AirPlay) gets a host test next to it.

### Case

- The SolidCraft timeline (`case/*/*.solidcraft.json`) is the source. Change it, then re-export STEP, STL and the
  renders together. Do not replace a case with meshes from another tool.
- Say in the pull request what you printed and on which printer and material.

## Commits, branches and pull requests

- Branch names: short, at most three words, separated by hyphens, no `feat/` or `fix/` prefixes
  (`relay-reconnect`, `cube-touch-fix`).
- Pull request titles: `type(scope): summary` with type `feat`, `fix`, `docs`, `chore`, `refactor` or `test` and one
  optional scope (`relay`, `firmware`, `case`, `airplay`, `matter`, `home-assistant`, `tools`, `ci`, or a board).
  Pull requests are squash-merged, so the title becomes the commit subject.
- Base branches on `main` and target `main`; there is no `dev` branch.
- Use `.github/pull_request_template.md` as it is: keep the `###` headings, tick at least one "Type of change" box,
  and tick a checklist box only when it is true. `fix`, `chore` and `test` pull requests reference an existing issue
  (`Closes #123`); a `feat` needs an issue whose design a maintainer approved.
- Keep descriptions short and in plain words: the problem, the change, how you verified it, the board you tested on
  and what you printed. Do not paste long generated summaries.
