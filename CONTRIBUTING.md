# Contributing to OpenHomeHub

Thanks for helping. By taking part you agree to the [Code of Conduct](CODE_OF_CONDUCT.md). Security problems go
through the private route in [SECURITY.md](SECURITY.md), never a public issue. The style guide for people and coding
agents is [AGENTS.md](AGENTS.md).

## What we are likely to accept

These are the changes most likely to be merged without a design discussion:

- Bug fixes
- Board and driver fixes on a supported board (display, touch, audio, camera, Wi-Fi)
- Performance: latency, memory, speech, start-up time
- Case fixes that print or fit better
- Missing standard behaviour
- Documentation and translation improvements

New features, user interface changes (screens, faces, the voice flow), new boards, new relay tools and protocol
changes need design approval first: open a [feature request](https://github.com/lighthold/openhomehub/issues/new?template=feature_request.yml) that
describes the problem, why it belongs in OpenHomeHub and the approach you have in mind. It starts with the
`needs-design` label; wait until a maintainer has agreed on the design and removed it before you open the
implementation pull request.

Not sure where to start? Pick an issue labelled [`good first issue`](https://github.com/lighthold/openhomehub/issues?q=is%3Aissue%20state%3Aopen%20label%3A%22good%20first%20issue%22),
[`help wanted`](https://github.com/lighthold/openhomehub/issues?q=is%3Aissue%20state%3Aopen%20label%3A%22help%20wanted%22) or
[`bug`](https://github.com/lighthold/openhomehub/issues?q=is%3Aissue%20state%3Aopen%20label%3Abug). Want to take one? Leave a comment on it; a
maintainer assigns it to you unless someone is already working on it.

> [!NOTE]
> Pull requests that ignore these guardrails will likely be closed.

### OpenCode is the agent

OpenHomeHub hands every question to [OpenCode](https://opencode.ai) on the owner's Mac, which reaches the models
and providers. Support for another agent, and paths that answer a request without the agent (for example a
Home Assistant intent filter in front of it), will not be accepted; Home Assistant, Matter and the device tools are
tools the agent calls. A new model or provider belongs in OpenCode, not here.

## Development

### One-time setup

```sh
git clone https://github.com/lighthold/openhomehub.git
cd openhomehub
git config core.hooksPath tools/git-hooks   # the pre-commit secret scan
brew install gitleaks                       # or a release binary from github.com/gitleaks/gitleaks
```

The hook runs `gitleaks` on what you stage and blocks the commit if it finds a secret.

### Build and test

Run what covers the code you changed before opening a pull request. CI runs relay checks, firmware host tests,
contribution checks and a secret scan on every pull request. The AirPlay host tests run when that code changes.

**Relay** (Node 24 service for a Mac):

```sh
cd relay
npm ci
npm run check     # tsc for src/, test/ and scripts/
npm test          # vitest with a fake ACP agent, fake Hex and a fake voice; no network
```

**Firmware** (Arduino-ESP32, pinned toolchain, about 1.5 GB on the first run):

```sh
firmware/setup_toolchain.sh          # once
BOARD=orb firmware/build.sh          # or cube, orb-mini, cube-mini
```

Build every board your change touches. Without `secrets.h` the device pairs with the relay on the LAN.
For flashing and over-the-air updates, see [README_BUILD.md](firmware/openhomehub/README_BUILD.md).

Pull requests that change firmware build inputs or the firmware or release workflows compile all four boards.
To reproduce a CI build, run `GENERIC=1 BOARD=orb firmware/build.sh` with the stock toolchain. The release
workflow runs CI on the selected commit, builds the P4 Matter libraries and checks each image for Matter and
the expected firmware version before signing.

**Host tests of firmware code** (macOS or Linux):

```sh
firmware/openhomehub/airplay_host/build.sh test   # AirPlay receiver core; brew install libsodium ffmpeg
firmware/openhomehub/ota_sig_host/build.sh        # OTA signature check; needs libsodium
firmware/openhomehub/dsp_host/build.sh            # speaker processing
firmware/openhomehub/echo_host/build.sh           # playback reference and amplifier recovery
firmware/openhomehub/controls_host/build.sh       # device controls
firmware/openhomehub/cancel_gate_host/build.sh    # which relay messages count after a cancel
firmware/openhomehub/preroll_host/build.sh        # the wake word's pre-roll ring and score rise
firmware/openhomehub/wake_host/build.sh           # model replacement and benchmark timing
python3 -B -m unittest discover -s tools -p 'test_*.py'  # simulated USB and speaker tests
firmware/openhomehub/screens_host/build.sh        # what the device keeps of the relay's extra screens
firmware/openhomehub/pair_host/build.sh           # pairing (CPace) and the relay identity check; Node 24 and libsodium
```

**Case**: the cases are SolidCraft timelines (`case/*/*.solidcraft.json`) with STEP and STL exports. Change the
model, re-export STEP, STL and the renders together, and say in the pull request what you printed to test it.

**Contribution checks** (the scripts behind the pull request and issue checks):

```sh
node --test .github/scripts/triage.test.cjs
```

## Pull requests

Base your branch on `main` and target `main`. Unlike OpenCode, which works on a `dev` branch, OpenHomeHub has no
separate development branch. Fill in the [pull request template](.github/pull_request_template.md) and keep its
headings.

### Link issues when required

Bug fixes, chores and tests must reference an existing issue: write `Closes #123` (or `Fixes #123`) under
"Issue for this PR". Documentation, refactor and feature pull requests are exempt from this check, but a feature or
user interface change still needs the design-approved issue described above; link it too.

### Keep it focused

- One topic per pull request; keep unrelated fixes apart.
- Explain the problem and why the change fixes it. Check first whether the behaviour already exists.
- For screen, face or case changes, include before-and-after screenshots, photos or a short recording.
- For firmware, board or case changes, say which board(s) you tested on and what you printed (part, material,
  printer). A change that only compiles is fine to open, but say so.
- Update the README or the docs in the same pull request when behaviour, setup or wiring changes.

### Keep it brief

Long, AI-generated descriptions and issues may be ignored. Write a short explanation in your own words; if you are not
sure why your change works, say so. If the change cannot be explained briefly, the pull request is probably too large.
Using a coding agent is fine, but you are the author: read and test what it wrote.

### Use conventional titles

Use `type(scope): summary`. The types are `feat`, `fix`, `docs`, `chore`, `refactor` and `test`. The scope is
optional and is one area: `relay`, `firmware`, `case`, `airplay`, `matter`, `home-assistant`, `tools`, `ci`, or a
board (`orb`, `cube`, `orb-mini`, `cube-mini`). Pull requests are squash-merged, so the title becomes the commit
subject on `main`.

- `fix(relay): keep the agent session after a reconnect`
- `feat(firmware): show the timer on the face`
- `docs(case): print settings for the Cube`

### Automated checks

A bot checks every pull request from outside the maintainer team: the title format, the template's sections, at
least one "Type of change" box, every checklist box, and a linked issue where one is required. It labels the pull
request `needs-template` or `needs-issue` and leaves one comment listing what to fix; the comment updates and the
labels come off when you edit the title or description. Drafts are checked once you mark them ready for review. The
bot never closes anything, but a maintainer may close a pull request or issue that stays flagged for a week without
an answer. If the bot got it wrong, say so in the pull request.

Every pull request needs green CI and a maintainer's review before it is merged.

### No secrets, no personal data

- Never commit a secret: API keys, device, OTA or bot tokens, Home Assistant tokens, Wi-Fi names or passwords,
  certificates or private keys. Secrets live in git-ignored files that have a committed example with placeholders:
  the relay's `config.json` outside the repository (`relay/config.example.json`) and `firmware/openhomehub/secrets.h`
  (`firmware/openhomehub/secrets.example.h`, optional, generated by `make_secrets.sh`). The table in
  [SECURITY.md](SECURITY.md#secrets-in-this-repository) lists every secret and where it lives.
- Keep your own details out of code, docs, tests, logs and screenshots: your home location (keep it in the relay's
  `config.json`; in tests use an example city), names, addresses on your network (use the documentation ranges
  `192.0.2.x` or `198.51.100.x`), host names, MAC addresses (use `AA:BB:CC:DD:EE:FF`), local paths such as
  `/Users/<you>`.
- Strip metadata from photos before adding them (`exiftool -all= photo.jpg`), and check what is visible in them.
- Commit with an address you are happy to publish. On GitHub, "Keep my email addresses private" gives you a
  `noreply` address; set it with `git config user.email <id>+<user>@users.noreply.github.com`.
- If a secret reaches a commit, rotate it first, then tell a maintainer; a later commit that deletes it does not
  remove it from the history.

### Third-party code, models and art

- Only add code, fonts, images or models whose licence allows redistribution under this project's terms
  (Apache-2.0 compatible: Apache-2.0, MIT, BSD, ISC, zlib, OFL for fonts). Keep its licence file and copyright lines,
  and add it to [NOTICE](NOTICE).
- Do not add photos, renders or models of someone else's product, or copies of their design, without their written
  permission.
- A vendored third-party file you change gets a "Modified for OpenHomeHub from <source>: <what>." line at the
  top, and [NOTICE](NOTICE) says so.
- Wake-word models and their training data stay out of the repository (their data is usually non-commercial).

## Issues

Bug reports and feature requests must use their [issue forms](https://github.com/lighthold/openhomehub/issues/new/choose); blank issues are turned off.
Setup help, how-to questions and open-ended ideas go to [GitHub Discussions](https://github.com/lighthold/openhomehub/discussions).

Keep issues short and in your own words: what you saw, how to reproduce it, the board and version. Pasted
AI-generated walls of text may be ignored or closed. A bot flags an issue that was not opened from a form or leaves
a required field empty (`needs-template`) and comments once; edit the issue and the flag clears.

## Labels

| Label | Meaning |
| --- | --- |
| `bug` | Something does not work as described |
| `feature` | A new feature or user interface change |
| `docs` | Documentation |
| `good first issue` | Small and well described; good for a first contribution |
| `help wanted` | A maintainer would welcome a pull request |
| `needs-design` | Waiting for design approval; do not start the implementation yet |
| `needs-issue` | A fix, chore or test pull request without a linked issue |
| `needs-template` | The title, template or issue form is not filled in yet |

Maintainers create them with `.github/scripts/labels.sh <owner/repo>`.

## Licence of contributions

OpenHomeHub is licensed under the [Apache License 2.0](LICENSE). Under its section 5, anything you submit for
inclusion is licensed under the same terms, with no extra agreement: there is no CLA and no `Signed-off-by` (DCO)
requirement. Submit only work you have the right to license this way.
