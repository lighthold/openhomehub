# openhomehub-relay

A local service on a Mac between the desk devices (firmware in `../firmware/openhomehub`) and
[OpenCode](https://opencode.ai), the AI agent that answers them with the model of your choice. It runs on Node 24 with no cloud service of its own, and serves several devices at once, a Cube in the kitchen
and an Orb Mini in the kids' room, each with its own conversation ([Several devices](#several-devices)):

1. The device streams its microphone over a WebSocket on your LAN (PCM16, 16 kHz) after the wake word or a tap; after
   the wake word it starts with the 1.5 s before it, the name included, so the relay can check the name and start the
   question where the name ended ([Pre-roll and the wake-word check](#pre-roll-and-the-wake-word-check)).
2. The relay finds the end of the question (Silero VAD and Smart Turn, [End of speech](#end-of-speech)) and turns the
   audio into text with [Hex](https://github.com/anomalyco/hex), on the Mac.
3. It sends the text to OpenCode (`opencode acp`) over the [Agent Client Protocol](https://agentclientprotocol.com)
   (ACP). OpenCode reaches the model: OpenAI with a ChatGPT plan or an API key, Anthropic, Google and others.
4. The agent answers in text and can call the device's tools (time, weather, alarms, timer, volume, camera, Matter
   code, smart home) through an MCP server the relay hosts on `127.0.0.1`.
5. The relay speaks each finished sentence with Qwen3-TTS on the Mac's GPU (or a macOS voice, or an optional cloud
   voice) and streams the audio (PCM16, 24 kHz) to the device while the sentence is still being made ([Voice](#voice)).

The device sees the same protocol as before: `listening`, `thinking`, `speaking` and `idle` states, a tap cancels,
a new wake interrupts an answer, and the relay starts the good-morning turn after an alarm. A cancel carries a
sequence number and the relay answers it with `{"cancelled":n}` rather than `idle`, so a turn the device opens right
after it (the wake word said over a reply on the minis) is not ended by the stopped turn's late messages
(`src/device.ts`, `firmware/openhomehub/cancel_gate.h`); firmware without the number gets `idle` as before. On top of that it works
as a companion to the agent, through ACP and the relay's MCP tools:

- **Notifications:** the agent calls `notify(title, body, priority)`. The device shows a card; `normal` adds a chime,
  `high` also reads it out once the device is free. Missed ones wait behind a badge; a tap pages through them.
- **Approvals on the device:** a permission the policy does not grant by itself is asked on the device instead of
  refused: Allow and Deny on the P4 boards' screen, a spoken yes or no on all boards ([On-device approvals](#on-device-approvals)).
- **Live status:** while the agent works, the screen shows what it is doing: the tool call in progress or the plan step.
- **Quick notes:** "notiere, dass ...", "merk dir ...", "note that ..." saves a markdown file; the agent reads them
  with `list_notes` and `read_note`.
- **Meeting mode:** "starte das Meeting" / "start the meeting" records and transcribes in chunks into a transcript
  file; "Meeting beenden" / "stop the meeting" (or a tap on the REC mark) ends it and the agent summarises it with
  action items. The REC mark and the elapsed time stay on the screen for the whole recording.
- **Personal settings by voice:** "nenne dich Nova", "mach deine Augen blau", "Akzentfarbe orange", "sprich
  langsamer", "nimm die Stimme Petra" ("call yourself Nova", "make your eyes blue", "speak faster", "use the voice
  Daniel"). They are kept across restarts, per device.
- **Extra screens:** pages after the idle screens that the relay defines and the device only draws: a title, a few
  values, rows, bars and up to two buttons whose question goes to the agent. The agent sets them with `show_screen`,
  your scripts over an HTTP API, and the agent monitor shows your own OpenCode sessions
  ([Extra screens](#extra-screens)).
- **Several devices:** each device has its own conversation, alarms, settings and approvals, and two can be asked at
  the same moment. The agent knows which room a question came from, and can speak a message on another device ("sag
  dem Kinderzimmer, das Essen ist fertig").

## Requirements

- macOS on Apple Silicon, Node 24 or newer (`node --version`).
- [Hex](https://github.com/anomalyco/hex) 3.7 or newer in `/Applications`, with the `cohere_transcribe_2` model
  downloaded (`/Applications/Hex.app/Contents/MacOS/hex model list --json` shows what is installed; the relay downloads
  it on first start otherwise, 2.4 GB). The Hex app need not run:
  the relay starts Hex's helper (`hex service --embedded`) itself and keeps it loaded.
- [OpenCode](https://opencode.ai) 2.x (`opencode --version`) with a model provider connected ([Model and
  provider](#model-and-provider)).
- For the default voice (Qwen3-TTS): macOS 14 or newer, about 2.5 GB of free memory per speaking device (at most two
  Qwen helpers by default) and 2 GB of disk; `install.sh` sets it up. [uv](https://docs.astral.sh/uv/)
  (`brew install uv`) or Python 3.11 to 3.13.
- For bots with wake words of their own: `uv` and `espeak-ng` (`brew install uv espeak-ng`) and about 14 GB of free disk
  (6.5 GB stay; [Bots and wake words](#bots-and-wake-words)).
- The macOS voices you configure (the fallback voice). `say -v '?'` lists the installed ones; more are under System
  Settings, Accessibility, Spoken Content, System Voice, Manage Voices.

## Install

```sh
cd relay
./scripts/install.sh       # creates the data directory and config.json, installs and starts the launchd agent
$EDITOR ~/Library/Application\ Support/openhomehub/config.json   # your home location (and Home Assistant), then:
./scripts/install.sh       # again after editing, to check the config and restart
```

`install.sh` installs the npm dependencies, checks `config.json`, builds the macOS speech helper, installs the Qwen3-TTS
voice (a pinned Python environment and the model, about 2 GB, with progress; [Voice](#voice)), downloads the two
end-of-speech models (about 11 MB, [End of speech](#end-of-speech)), writes the launchd user agent
`~/Library/LaunchAgents/dev.openhomehub.relay.plist` and starts it. The agent starts at login and restarts the relay if
it stops ([launchd.plist](https://keith.github.io/xcode-man-pages/launchd.plist.5.html): `RunAtLoad`, `KeepAlive`).
It runs as your user in your login session, so the agent uses your logins and `say` your voices. The PATH of the shell
that ran `install.sh` goes into the plist, so run it from a shell where `node` and `opencode` are found.
`./scripts/uninstall.sh` stops and removes the agent and keeps the data directory and the logs.

**An install from before the rename.** The project was called Desk Orb before it was published as OpenHomeHub. Such
an install needs no step of its own: run `install.sh` again. It stops and removes the old agent
(`dev.desk-orb.relay`) and moves `~/Library/Application Support/desk-orb`, `~/Library/Logs/desk-orb` and
`~/.config/desk-orb` to their new names, unless a folder with the new name already exists (then both stay and the new
one is used). The relay itself makes the same moves for the data and key folders on its first start and logs
`renamed_dir`. The old environment variables (`DESK_ORB_*`) and keychain items (`desk-orb-elevenlabs`,
`desk-orb-fishaudio`) are still read when the new ones are not set. Devices on firmware 0.7 or older take the first
update only when it is signed in the old form (see [Firmware over the air](#firmware-over-the-air)).

Then pair each device ([Pairing a device](#pairing-a-device)): a device from the installer finds the relay on its
own and shows a code. macOS may ask once whether `node` may accept incoming connections: allow it. A device you build
yourself with a token in it (`make_secrets.sh`) needs the Mac's fixed address in `RELAY_URL`, not `<name>.local`
([`../SECURITY.md`](../SECURITY.md), [firmware/openhomehub/README_BUILD.md](../firmware/openhomehub/README_BUILD.md)).

Without installing anything:

```sh
npm ci
OPENHOMEHUB_DATA=/path/to/data node src/main.ts      # reads /path/to/data/config.json, logs to stdout
```

## Files

| Path | What |
| --- | --- |
| `~/Library/Application Support/openhomehub/config.json` | Your configuration, with the device and OTA tokens. Mode 600, never in the repository. `OPENHOMEHUB_DATA` moves the directory, `OPENHOMEHUB_CONFIG` the file. |
| `.../openhomehub/devices/<id>/state.json` | Per device: what it reported in hello, its alarms and timer, its saved agent session id, its MCP token and its personal settings. The single-device `state.json` of older versions is moved to the first device on the first start (the old file stays as `state.json.migrated`). |
| `.../openhomehub/firmware/<board>.bin`, `<board>.json` | One OTA image per board. |
| `.../openhomehub/workspace/` | The agent's working directory: empty, so a file tool finds nothing of yours. |
| `.../openhomehub/notes/` | Quick notes of the whole household, one markdown file each (`2026-12-07-143005-milch-kaufen.md`, front matter `created`, `source`, and `device` and `room` of the device that took it). Mode 600. `notes.dir` moves it. |
| `.../openhomehub/meetings/<date>-<HHMMSS>/` | One folder per meeting: `transcript.md` (`[hh:mm:ss] text` lines) and `summary.md`. A second meeting started in the same second gets `-2`, `-3` ...; an existing folder or file is never written over. `meeting.dir` moves it. |
| `.../openhomehub/models/` | The end-of-speech models `silero_vad.onnx` and `smart-turn-v3.2-cpu.onnx`, downloaded by `install.sh` ([End of speech](#end-of-speech)). |
| `.../openhomehub/bin/speechd-<hash>` | The macOS speech helper, built from `speechd/speechd.swift` at the first start (and again when the source changes). |
| `.../openhomehub/qwen/venv/`, `.../openhomehub/qwen/models/<model>/` | The Qwen3-TTS voice: its Python environment (from `qwend/requirements.txt`) and model files, installed by `scripts/install-qwen.sh`. Delete the folder to remove it. |
| `.../openhomehub/bots/` | `bots.json` (the bots, their wake words and which device loaded which model) and `models/` (the signed models). |
| `.../openhomehub/wakeword/` | The training pipeline's Python environment, voices, speech data and one folder per trained name (about 6.5 GB). Safe to delete; the next training sets it up again. |
| `.../openhomehub/control.token` | The key the pair script uses to ask the running relay (`POST /pair`), new at every start, mode 600. |
| `~/.config/openhomehub/wake-signing.key` | The relay's key for wake-word models (mode 600). It is also the relay's identity: paired devices pin its public half ([Pairing a device](#pairing-a-device)). |
| `~/.config/openhomehub/ota-signing.key` | Your OTA signing key (mode 600), made by `build.sh` or the pair script on first use ([Firmware over the air](#firmware-over-the-air)). |
| `~/Library/Logs/openhomehub/relay.log` | JSON lines, moved to `relay.log.1` at 10 MB. |
| `~/Library/Logs/openhomehub/relay.err.log` | Start errors and crashes. |

## Configuration

`config.example.json` lists every key. An empty string means the default.

| Key | Default | Meaning |
| --- | --- | --- |
| `host`, `port` | `0.0.0.0`, `8787` | Where the device's WebSocket and the firmware routes listen. |
| `advertise` | `true` | Announce the relay on the LAN as `_openhomehub._tcp` (`dns-sd -R`), so devices without an address find it ([Pairing a device](#pairing-a-device)). |
| `devices` | `[]` | The devices: `{"token": ..., "name": "Küche", "room": "kitchen"}` each. Pairing writes these entries for you, with `hw` (the chip id the device reported, so pairing it again replaces its token). A device built with its own token has it as `DEVICE_TOKEN` in its `secrets.h` (at least 16 characters, one per device); the firmware sends it in the `Authorization: Bearer` header (firmware 0.6 and older sends `?token=`, still accepted for now and logged as `token_in_query`). Optional: `id` (the state folder and log name; default the name in lower case, `Küche` becomes `kueche`; set it before you rename a device), `conversationGroup`, `sessionId`. See [Several devices](#several-devices). |
| `deviceTokens` | `[]` | The older form: tokens only. Each becomes a device named `Device 1`, `Device 2` ... without a room. |
| `otaToken` | empty | Bearer token for `POST /fw` and `GET /fw`. Empty turns firmware uploads off. |
| `timezone` | the Mac's | IANA name such as `Europe/Berlin`, for `get_time` and the agent's turn context. |
| `home.lat`, `home.lon`, `home.place` | `null`, `null`, empty | Your home for the weather tool and the persona. Without coordinates the weather tool says the location isn't set up. |
| `homeAssistant.url`, `homeAssistant.token` | empty | Home Assistant and a long-lived access token for every device's smart-home tool. The relay asks Home Assistant itself; the token stays in this file and never goes to a device. Empty: a device asks with what it was built with (`HA_URL`/`HA_TOKEN`), if anything ([`../docs/home_assistant.md`](../docs/home_assistant.md)). |
| `assistantName`, `ownerName` | `Orb`, empty | Names the persona uses. Keep `assistantName` the same as `ASSISTANT_NAME` in the firmware. |
| `defaultLanguage` | `de` | `de` or `en`: the language of turns the relay starts and of error phrases when it could not tell. |
| `conversationIdleSeconds` | `300` | A device's conversation (its agent session) ends this long after its last turn; the next question starts a fresh one. "Neues Gespräch" starts one at once. |
| `agent.*` | | The agent: see the next sections. |
| `stt.command`, `stt.model`, `stt.language`, `stt.timeoutSeconds` | Hex helper, `cohere_transcribe_2`, `auto`, `20` | Speech to text. |
| `stt.pool`, `tts.pool` | `0`, `0` | How many Hex helpers and macOS speech helpers run: `0` is one per device, at most 4. |
| `agent.idleStopMinutes` | `30` | A device's agent process stops after this long without a question and starts again with the next one (`0`: keep it running). |
| `duplicateWake.windowMs` | `1500` | Two devices that hear the same question within this time: only the one that heard the wake word more clearly (or, without a pre-roll, the question louder) answers (`0`: off). |
| `wakeVerify.enabled`, `wakeVerify.timeoutMs` | `true`, `1000` | Check the wake word in the device's pre-roll with Hex and drop a turn whose pre-roll holds running speech without the bot's name; a check that fails or takes longer than `timeoutMs` accepts ([Pre-roll and the wake-word check](#pre-roll-and-the-wake-word-check)). |
| `tts.engine` | `qwen` | The voice of every device: `qwen` (Qwen3-TTS on the Mac), `macos`, `elevenlabs` or `fishaudio` (cloud, your API key). A device can switch by voice. Older values: `auto` is `qwen`, `speechd` is `macos`, `say` is `macos` through `say` only. |
| `tts.firstChunkMs` | `1500` | A sentence whose engine sends no audio within this time (after it started on it) is spoken by the next engine: cloud, then Qwen, then macOS. |
| `tts.qwen.model`, `tts.qwen.speaker.de`, `tts.qwen.speaker.en` | `0.6B`, `eric`, `eric` | Qwen3-TTS model size (`0.6B` or `1.7B`) and preset speaker per language ([Voice](#voice)). |
| `tts.qwen.pool`, `tts.qwen.chunkMs` | `0`, `320` | Qwen helpers (`0`: one per device, at most 2; about 2.5 GB each) and the length of each streamed piece. |
| `tts.qwen.clone.audio`, `.text`, `.consent` | empty, empty, `false` | Voice clone from a recording you provide, with its transcript; needs `consent: true` ([Voice cloning](#voice-cloning)). |
| `tts.voices.de`, `tts.voices.en`, `tts.rate` | `Anna`, `Samantha`, `0` | macOS voice per answer language; `rate` in words per minute, 0 for the voice's own (followed by macOS, the cloud voices and Qwen 1.7B). Changes by voice win (see [Personal settings](#personal-settings)). |
| `tts.elevenlabs.voiceId`, `.modelId`, `.baseUrl` | `JBFqnCBsd6RMkjVDRZzb`, `eleven_flash_v2_5`, `https://api.elevenlabs.io` | ElevenLabs voice and model; the key is never here ([Cloud voices](#cloud-voices)). |
| `tts.fishaudio.referenceId`, `.model`, `.latency`, `.baseUrl` | empty, `s3-pro`, `balanced`, `https://api.fish.audio` | Fish Audio voice model id (empty: the model's default voice), model, latency mode. |
| `look.eyeColor`, `look.accentColor` | `#FFC56B`, `#FFC56B` | The colour of the face and the accent colour (labels, badge); both amber by default. |
| `approvals.enabled`, `approvals.timeoutSeconds` | `true`, `60` | Ask on the device for permissions the policy does not grant; deny after this many seconds without an answer. `false` refuses them as before. |
| `approvals.voice`, `approvals.touchOnly` | `true`, `["execute","edit","delete","move","other","fetch","switch_mode"]` | Whether a spoken yes counts; the kinds that need a tap on the screen (never a spoken yes). |
| `notes.dir` | `<data>/notes` | Where quick notes go. |
| `meeting.dir`, `meeting.maxMinutes`, `meeting.chunkSeconds`, `meeting.summaryTimeoutSeconds` | `<data>/meetings`, `180`, `30`, `300` | Meeting recordings: the folder, the longest recording, the longest chunk sent to Hex, how long the agent may take for the summary. |
| `notifications.keep`, `notifications.speakHigh` | `20`, `true` | How many notifications the relay keeps (in memory), and whether `high` ones are read out. |
| `vad.engine` | `auto` | `auto`: Silero VAD and Smart Turn when their models are installed, else the energy detector; `energy`: the energy detector only. |
| `vad.pauseMs`, `vad.maxPauseMs`, `vad.turnThreshold` | `200`, `2000`, `0.5` | After this much pause Smart Turn is asked; a turn it calls unfinished ends after `maxPauseMs` of pause; its probability that counts as finished. |
| `vad.speechThreshold`, `vad.silenceThreshold` | `0.5`, `0.35` | Silero's speech probability for speech, and below which a chunk is a pause. |
| `vad.maxTurnSeconds`, `vad.noSpeechSeconds`, `vad.minSpeechMs` | `15`, `8`, `200` | The longest question; no speech within this ends the turn without Hex; speech needed before a turn counts as started. |
| `vad.endSilenceMs`, `vad.thresholdDb`, `vad.marginDb` | `700`, `-45`, `12` | The energy detector: quiet that ends a turn, the fixed level floor and the margin above the background (also used by the model-based detector to tell a hum from speech). |
| `mcpPort` | `8788` | The device tools' MCP server on `127.0.0.1`. |
| `screens.apiKey` | empty | Bearer key (at least 16 characters) of the screen API on the relay's port ([The screen API](#the-screen-api)). Empty turns the API off. |
| `agentMonitor.enabled`, `.devices`, `.keepDoneMinutes`, `.serviceFile` | `false`, `[]`, `30`, empty | The agent monitor screen ([Agent monitor](#agent-monitor)): on or off, the devices that show it (names or rooms; empty: all), how long a finished session stays on it, and OpenCode's `service.json` (empty: `$XDG_STATE_HOME/opencode/service.json`, else `~/.local/state/opencode/service.json`). |
| `updates.check`, `.auto`, `.repo` | `true`, `false`, `lighthold/openhomehub` | Release updates ([Firmware over the air](#firmware-over-the-air)): look for a newer release every 6 hours, install it without asking (off: the devices show a card and `npm run update -- --install` installs it), the GitHub repository. |

The relay refuses to start with a `REPLACE_ME` device token, a token shorter than 16 characters, two devices with the
same token or id, an unknown time zone or half a home location, and says why in `relay.err.log`.

### Speech to text

Hex runs `cohere_transcribe_2`, Cohere Transcribe 2 (about 2B parameters, Apache-2.0): 14 languages including German
and English, and it detects the language by itself ([announcement](https://cohere.com/blog/transcribe-2),
[model card](https://huggingface.co/CohereLabs/cohere-transcribe-2.0)). On an M4 Pro a 3 s question takes about
105 ms (120 to 190 ms for a longer German one) and 47 s of meeting audio 1.1 s. It writes numbers as digits ("12
minutes") and often writes a spoken colon as a comma or a full stop; the voice commands accept both. The relay talks
to Hex through its TypeScript SDK `@kitlangton/hex`. SDK 0.3.1 predates Hex 3.7's catalog, but loading a model by id
works, so `stt.model` must name a model Hex knows (`hex model list --json`). `cohere_transcribe_2_nano` (450M, 527 MB)
is the lighter choice for a Mac with little memory; `parakeet_v3` and `whisper_large_v3_turbo` cover languages Cohere
lacks (Parakeet: 25 European languages).

A Hex helper takes one transcription at a time and refuses a second one at the same time (HTTP 429 `queue-full`), so
the relay runs one helper per device (`stt.pool`), each with the model loaded. Each helper's own memory is about
240 MB; the 2.3 GB of weights are a memory-mapped file that all helpers share through the page cache. A question takes
a free helper and waits only when all are busy.

### Voice

The relay speaks with one of four engines, chosen per device: `tts.engine` sets the default, and a device switches by
voice ("sprich mit der Qwen-Stimme", "nimm wieder die macOS-Stimme", "use the ElevenLabs voice") or through the
`personalize` tool; the choice is kept in its `state.json`.

| Engine | Where it runs | Streams | Default |
| --- | --- | --- | --- |
| `qwen` | [Qwen3-TTS](https://github.com/QwenLM/Qwen3-TTS) on the Mac's GPU, a persistent helper per device | yes, 0.32 s pieces | yes |
| `macos` | the Mac's voices through a persistent Swift helper (or `say`) | yes | the fallback |
| `elevenlabs` | ElevenLabs' cloud, your API key | yes | no |
| `fishaudio` | Fish Audio's cloud, your API key | yes | no |

Each sentence is synthesised as soon as the agent has written it, while the one before still plays. Its audio goes to
the device piece by piece while the rest is still being made, in 2 KB frames, at most 1.2 s ahead of real time, so a
tap stops the speech at once. The answer language comes from the words of the transcript and of the answer, German or
English.

**Fallback.** A sentence falls down the chain cloud voice, then Qwen, then macOS, when its engine is not set up, is
still loading, fails, or sends no audio within `tts.firstChunkMs` (1.5 s) after it started on the sentence. The device
is never left silent. A sentence that has already played in part is cut there (logged as `tts_cut`), not spoken twice.
A cloud voice that failed is skipped for a minute. Every switch is logged without the text:
`{"ev":"tts_fallback","from":"qwen","to":"macos","why":"no audio within 1500 ms","timeout":true}`.

**Qwen3-TTS (the default).** Qwen's open text-to-speech models (Apache-2.0) speak ten languages, German and English
among them. The official package runs on PyTorch and is written for CUDA GPUs, with no MLX or Apple GPU path, so the
relay runs the MLX port in
[mlx-audio](https://github.com/Blaizzy/mlx-audio) (MIT) on the GPU of Apple Silicon. Of the three community runtimes
for the Mac it is the one that streams Qwen3-TTS (audio before the sentence is finished), runs both model sizes, the
preset speakers and voice cloning, installs from a pinned, hash-checked package set, and is maintained (weekly
releases). [Qwen3-TTS-MLX](https://github.com/howon-kim/Qwen3-TTS-MLX) is a Gradio web app around the same mlx-audio
code; [voice-mlx](https://github.com/ningyos/voice-mlx) (Swift) has no server process, only the 0.6B model, and
German only by name. The helper `qwend/qwend.py` keeps one model loaded, reads one JSON line per sentence on stdin and
writes the speech helper's PCM frames on stdout; it never downloads anything and logs nothing of the text.

`install.sh` (or `scripts/install-qwen.sh` on its own, again at any time) installs it into the data directory:

- a Python 3.12 environment from `qwend/requirements.txt`: mlx-audio 0.6.6 and every dependency pinned with its
  SHA-256 (`--require-hashes`); uv fetches Python 3.12 if needed;
- the model from a pinned Hugging Face revision, each file checked against its SHA-256 (`src/qwenmodels.ts`): the 8-bit
  MLX conversions by mlx-community of Qwen's `Qwen3-TTS-12Hz-0.6B-CustomVoice` (2.0 GB, the default) or `-1.7B-`
  (3.1 GB, `tts.qwen.model` `1.7B`). After an interrupted download the next run keeps the files that are complete.

The relay starts the helpers when a device speaks with Qwen (loading and warming up takes 3.5 to 5.5 s, about 15 s
when the model is not in the disk cache yet; macOS speaks meanwhile). A helper makes one sentence at a time, so the relay runs one per device, at
most two (`tts.qwen.pool`): with one shared helper the second device waits for the first one's sentence (0.9 s median,
below). A third device speaking at the same moment as two others gets the macOS voice for its sentences when they
would wait longer than `tts.firstChunkMs`.

**Speakers.** The CustomVoice models have nine preset speakers: `eric`, `ryan`, `aiden`, `dylan`, `uncle_fu` (male),
`serena`, `vivian`, `sohee`, `ono_anna` (female). None is a native German speaker; Qwen lists Ryan and Aiden as
English, Eric and Dylan as Chinese (Sichuan and Beijing dialect) speakers. `eric` is the default for both languages: with the
same voice in German and English, it was among the clearest to Hex in both (the word error rate of Hex with
`parakeet_v3`, the default before Cohere Transcribe 2, on 20 German and 20 English sentences, 0.6B, as a stand-in for
listening; one wrong word is 1 to 2 %):

| Speaker | German | English |
| --- | --- | --- |
| `eric` | 4.7 % | 1.6 % |
| `dylan` | 4.5 % | 2.1 % |
| `aiden` | 5.1 % | 1.3 % |
| `sohee` | 5.1 % | 9.4 % |
| `serena` | 15.3 % | 4.2 % |

Pick another with `tts.qwen.speaker.de` / `.en`, or by voice: "nimm die Stimme Ryan" sets that speaker for both
languages (a name that is also an installed macOS voice picks the macOS voice unless the device speaks with Qwen).
The speaking rate ("sprich langsamer") reaches the 1.7B model as a style instruction: "Speak slowly." made six test
sentences about 30 % longer, "Speak quickly." about 17 % shorter. The 0.6B model speaks at its own pace and says so. Voice design from a text description needs Qwen's separate 1.7B VoiceDesign model
and is not offered.

**Measured** on an M4 Pro with 24 GB (`node scripts/tts-bench.ts --large`, 20 German and 20 English sentences per
engine, real models; first piece = from sending a sentence to its first audio; real-time factor = time to make a
sentence / its length; memory = the helper's physical footprint, GPU buffers included):

| | macOS (speechd, Anna / Samantha) | Qwen3-TTS 0.6B (`eric`) | Qwen3-TTS 1.7B (`eric`) |
| --- | --- | --- | --- |
| First piece, German, median / p90 | 30 / 36 ms | 111 / 117 ms | 135 / 144 ms |
| First piece, English, median / p90 | 10 / 14 ms | 98 / 113 ms | 142 / 157 ms |
| Real-time factor, German / English | 0.020 / 0.015 | 0.28 / 0.28 | 0.35 / 0.36 |
| Hex word error rate (`parakeet_v3`), German / English | 5.4 % / 3.7 % | 3.6 % / 1.9 % | 5.7 % / 2.4 % |
| Memory per helper | 11 MB | 2.3 to 2.7 GB | 3.6 GB |
| Start (load and warm up) | about 2 s | 3.6 to 5.4 s | 3.6 s |

Two devices speaking at once (0.6B, 10 pairs of sentences): with two helpers the first piece takes 156 ms (median,
p90 240 ms) and the slower sentence is made at 0.43 of real time; with one shared helper the second device waits for
the first one's sentence: 891 ms median, p90 1327 ms. Hence one helper per device, at most two by default.

In the whole relay (`npm run smoke`: real Hex, `opencode acp`, three turns each), from the agent's first sentence to
the first audio sent to the device (`text_to_audio_ms`):

| Engine | Turn 1 | Turn 2 | Turn 3 |
| --- | --- | --- | --- |
| Qwen3-TTS 0.6B (`eric`) | 158 ms | 122 ms | 128 ms |
| macOS (speechd, Anna / Samantha) | 108 ms | 113 ms | 27 ms |
| `say` per sentence (older versions) | 2311 ms | 1875 ms | 1713 ms |

The word error rate is no listening test: it says Hex understood the Qwen voice at least as well as Anna and
Samantha, not how natural it sounds.

**macOS voices.** A small Swift helper, `speechd/speechd.swift`, stays running and keeps the voices loaded. It uses
`AVSpeechSynthesizer.write(_:toBufferCallback:)`, converts to 24 kHz PCM16 and streams the samples back over stdout.
`install.sh` (or the first start) builds it with `swiftc` into the data directory. Without Xcode's command line tools,
or when the helper fails three times in a minute, the relay uses `say -v <voice> -o <file> --data-format=LEI16@24000`.
It needs about 2 s once at start to load both voices, renders one sentence at a time, and runs one per device
(`tts.pool`, about 45 MB each). The log says what runs (`{"ev":"tts_engine",...}`).

#### Voice cloning

Qwen3-TTS can speak in a voice it hears in a short recording (the Base models). The relay does this only with a
recording you put in the config, and never by default:

```json
"qwen": { "clone": { "audio": "/Users/<you>/voice/reference.wav", "text": "What is said in the recording, word for word.", "consent": true } }
```

**Only clone a voice you have permission to use**: your own, or that of a person who agreed to it. A cloned voice can
be mistaken for that person; do not use it to deceive anyone. The relay refuses a clone without `"consent": true`.
Use 5 to 15 s of clear speech without music, as a WAV file (tested with 24 kHz mono). Without `text` only the voice's
timbre is taken (untested).
`install-qwen.sh` then also downloads the Base model of the configured size (`Qwen3-TTS-12Hz-0.6B-Base`, 2.0 GB, 8-bit
MLX). With the clone, every device speaks with it while its engine is Qwen; the preset speakers are not available.
Measured (0.6B, a 6 s reference): first piece about 175 ms, real-time factor about 0.33; three sentences only.

#### Cloud voices

ElevenLabs and Fish Audio speak with your own account. Each sentence is one streaming HTTP request that returns raw
24 kHz PCM16, passed on to the device as it arrives:

- ElevenLabs: `POST /v1/text-to-speech/{voice_id}/stream?output_format=pcm_24000`
  ([reference](https://elevenlabs.io/docs/api-reference/text-to-speech/stream)), model `eleven_flash_v2_5` by default
  (about 100 ms model latency, German and English among 32 languages, [models](https://elevenlabs.io/docs/models));
  the voice is `tts.elevenlabs.voiceId` (default: George from the ElevenLabs library). A key:
  <https://elevenlabs.io/app/api/api-keys>.
- Fish Audio: `POST /v1/tts` with `format: "pcm"`, `sample_rate: 24000` and the model in the `model` header
  ([reference](https://docs.fish.audio/api-reference/endpoint/openapi-v1/text-to-speech)), model `s3-pro` by default;
  the voice is `tts.fishaudio.referenceId` (a voice model id from the Fish Audio library or your own). A key:
  <https://fish.audio/app/api-keys>.

The key never goes into `config.json`. Put it in the login keychain (the command asks for it, so it is not echoed or
kept in your shell history), then restart the relay (`./scripts/install.sh`):

```sh
security add-generic-password -a openhomehub -s openhomehub-elevenlabs -U -w     # ElevenLabs
security add-generic-password -a openhomehub -s openhomehub-fishaudio -U -w      # Fish Audio
```

`install.sh` offers this itself when `tts.engine` is a cloud voice. When you run the relay by hand,
`ELEVENLABS_API_KEY` or `FISH_API_KEY` in its environment work too (they win over the keychain). The relay reads the
key at start and redacts it (and anything that looks like a key or an auth header) from every log line and error. A
cloud voice whose key is missing cannot be chosen ("Die ElevenLabs-Stimme ist auf diesem Mac nicht eingerichtet").
Errors are logged by kind: `auth` (401/403), `quota` (402), `rate` (429), `server`, `network`; each falls back to Qwen
for that sentence.

**Privacy and cost.** With a cloud voice, the text of every answer goes to that vendor, and the vendor bills your
account: ElevenLabs per character, Fish Audio per UTF-8 byte (S3 Pro: $15 per million bytes,
[pricing](https://docs.fish.audio/developer-guide/models-pricing/models-overview)). Audio from the microphone never
goes there. Qwen and macOS keep everything on the Mac.

The cloud voices are tested against mock servers that follow the vendors' API references, not against the real
services (no key was available); the raw PCM format of Fish Audio (16-bit, little-endian, mono) is assumed from its
`pcm` format, not checked.

### End of speech

The relay decides when a question is over with two models, the way Pipecat does: [Silero VAD](https://github.com/snakers4/silero-vad)
marks speech, and [Smart Turn v3.2](https://github.com/pipecat-ai/smart-turn) listens to the melody of the last
8 s and says whether the speaker has finished ([src/smartturn.ts](src/smartturn.ts)).

- The mic stream is cut into 32 ms chunks. A chunk is speech when either detector hears it: Silero's probability is
  at least `speechThreshold` and the chunk stands `marginDb` above the background of the last 2 s, or the chunk is
  above the energy threshold (the louder of `thresholdDb` and that background plus `marginDb`) and Silero gives it at
  least 0.1. It is a pause when neither hears it and the level is below the energy threshold, and either Silero's
  probability is below `silenceThreshold` or the level is near the background. A quiet voice (a child, someone across
  the room) that stays under `thresholdDb` is still heard by Silero, and a voice Silero scores low is still heard by
  its level. A steady hum is the learned background, so it never holds a turn open even when Silero scores it as
  speech (Home Assistant's Voice Support ran to its 15 s cap that way,
  [OHF-Voice/app-voice-support#11](https://github.com/OHF-Voice/app-voice-support/issues/11)); a clatter Silero
  scores near 0 is not speech however loud it is.
- With the device's pre-roll the detectors start warm: the second before the command (the wake word and the room
  around it) primes Silero's state and the background level, so the first words are judged against the room, not
  against nothing. Silero gets a copy of the audio raised so that the wake word's loudest frame reaches -30 dBFS (at
  most 16 times, never lowered), the way Voice Support levels its detector input (voice/vad.py); the level rules, Smart
  Turn and Hex get the audio as it was. For the first 200 ms after a warm start Silero's answers count as neither
  speech nor pause, while its state settles on the new speaker.
- An answer that is not a probability (a warm-up value of -1, NaN) counts as neither speech nor pause and leaves
  both counters as they were (Home Assistant counted microVAD's warm-up -1 as silence,
  [home-assistant/core#188872](https://github.com/home-assistant/core/pull/188872)).
- Speech starts after `minSpeechMs` of speech. After `pauseMs` (200 ms) of pause, Smart Turn gets the whole turn so
  far. Finished (`turnThreshold`, 0.5): the turn ends at once. Not finished: the relay keeps listening; new words
  start over and the next pause asks again, and a pause of `maxPauseMs` (2 s) ends the turn anyway, so
  "Stell einen Wecker für … ähm … sieben" has room. `maxTurnSeconds` and `noSpeechSeconds` work as before.
- Both models are loaded once for the whole relay, each in its own worker thread (onnxruntime-node runs a model on
  the calling thread and blocks it), and shared by every device; each device's turn keeps its own Silero state and
  audio. The log says which detector ended a turn and how:
  `{"dev":"kueche","ev":"end_of_speech","engine":"smart","by":"smart_turn","pause_ms":224}` (`by`: `smart_turn`,
  `pause_cap`, `silence` for the energy detector, `max_length`, `no_speech`).
- **Fallback.** Without the models (not downloaded, a SHA-256 that does not match, a load error) the relay uses the
  energy detector and logs `{"ev":"vad_engine","engine":"energy","why":...}`; `vad.engine: "energy"` chooses it. It
  compares 20 ms frames with the same energy threshold and ends a turn after `endSilenceMs` (700 ms) of quiet. It also
  runs alongside every model-based turn and decides the rest of that turn when a model call fails or takes longer
  than 1 s (Silero) or 2 s (Smart Turn); a crashed model worker sends the next turns to it until the models load
  again (one try a minute).

| Model | File | Size | Licence |
| --- | --- | --- | --- |
| Silero VAD v6.2.3 | `silero_vad.onnx` | 2.3 MB | MIT |
| Smart Turn v3.2 (int8, CPU) | `smart-turn-v3.2-cpu.onnx` | 8.7 MB | BSD 2-Clause |

`install.sh` downloads both into `<data dir>/models` from URLs pinned to a release tag and a commit, and checks their
SHA-256 ([src/turnmodels.ts](src/turnmodels.ts)); the relay checks them again when it loads them. Both licences would
allow committing them, but 11 MB of binaries would stay in the repository's history for good, and the pinned
download is just as reproducible. The runtime is the npm package `onnxruntime-node` (MIT), 290 MB in
`node_modules` because it carries its Windows and Linux libraries too (87 MB for macOS). Licence notices: [`../NOTICE`](../NOTICE).

**Measured** on an M4 Pro with `node scripts/turn-bench.ts` (other jobs were running on the Mac, so CPU figures vary
between runs): 24 questions made with `say` (Anna and Flo in German, Samantha and Daniel in English), 12 of them with
one or two pauses of 0.7 to 1.5 s in the middle of the sentence, made twice: spliced (the sentence spoken in one go,
silence put in before a word) and with `[[slnc]]` (the voice ends a phrase before the pause). Speech at -26 dBFS in a
quiet room, with fan noise at -48 dBFS, and with a 50 Hz hum and its harmonics at -40 dBFS. "Cut" means the turn
ended in a pause in the middle of the sentence.

| Room | Detector | End of speech to decision, median / p90 | Mid-sentence pauses cut (spliced / slnc) | Did not end 4 s after the speech |
| --- | --- | --- | --- | --- |
| quiet | energy, 700 ms (before) | 700 / 700 ms | 24 of 24 / 24 of 24 | 0 of 72 |
| quiet | Silero + Smart Turn (now) | 229 / 1902 ms | 12 of 24 / 15 of 24 | 0 of 72 |
| fan | energy (before) | 690 / 1630 ms | 9 of 24 / 7 of 24 | 39 of 72 |
| fan | Silero + Smart Turn (now) | 216 / 1976 ms | 19 of 24 / 19 of 24 | 0 of 72 |
| hum | energy (before) | 590 / 660 ms | 17 of 24 / 16 of 24 | 2 of 72 |
| hum | Silero + Smart Turn (now) | 157 / 1948 ms | 15 of 24 / 16 of 24 | 0 of 72 |

- The median wait after the last word drops from 0.7 s to about 0.2 s. The p90 is the 2 s cap: questions Smart Turn
  took for unfinished (1 of the 24 plain questions in the quiet room, 4 of 24 with the hum).
- In the fan noise the energy detector never found 700 ms of quiet in 39 of 72 turns; on the device those run to the
  15 s cap. The models ended every turn in every room.
- With these synthetic voices Smart Turn tells a hesitation after a filler word apart well: 200 ms into the pause it
  called 2 of 16 pauses after "ähm", "um" or "uh" finished. After an ordinary word it called 28 of 48 finished, so a
  silent thinking pause without a filler is still cut about half the time in a quiet room (the energy detector cut
  every pause of 700 ms or more). `say` voices are not people: a person's voice usually stays up before a
  hesitation, and Smart Turn is trained on human speech, so these numbers are a floor, not a measurement of real
  questions. `pauseMs` 200 cut fewer pauses than 250 or 300 ms (12, 18 and 19 of 24 spliced in the quiet room) at
  the same p90.
- CPU: the energy detector 0.1 ms per second of audio; Silero 1 to 7 ms per second of audio per listening device
  (under 1 % of one core); one Smart Turn decision 50 to 60 ms of CPU and 20 to 30 ms of wall time (the log-mel
  features about 5 to 10 ms of it).
- Two devices at once do not slow each other: the time from the audio that decided a turn to the decision was 15.0 ms
  median for one device alone and 15.1 ms with two streaming in real time at once (p90 15.2 and 16.1 ms, 8 and 16
  turns); in a second run on a busier Mac 22.9 and 22.8 ms.

Not yet tested on the devices: real voices through the device microphones and their gain, real rooms and fans, and
how often thinking pauses are cut in real questions. The log's `end_of_speech` lines (`by`, `pause_ms`) show it. With
too many cut questions raise `turnThreshold`; with too many 2 s waits lower `maxPauseMs`; `vad.engine: "energy"`
brings back the old detector.

## The agent

The agent is OpenCode. The relay is an ACP client: it starts `opencode acp` (one process per device) and talks
JSON-RPC over its stdin and stdout with the official TypeScript SDK (`@agentclientprotocol/sdk`). For every
conversation it opens a session with `session/new`, passing its MCP server in `mcpServers`, sends each question with
`session/prompt`, and speaks the `agent_message_chunk` updates as they arrive. A tap sends `session/cancel`. An agent
that has not ended the turn 3 s after the cancel is restarted. A crashed agent is started again with the next question.
([ACP: session setup](https://agentclientprotocol.com/protocol/session-setup),
[prompt turn](https://agentclientprotocol.com/protocol/prompt-turn), [OpenCode ACP](https://opencode.ai/docs/acp/)).

ACP has no system prompt. The relay sends a short voice persona as the first text of each new session's first
message: short spoken answers, no markdown, units, which device tools exist. `agent.persona: false` turns it off.

### OpenCode

The relay adds a primary agent `orb` to your OpenCode configuration through `OPENCODE_CONFIG_CONTENT` and makes it
the default (`src/presets.ts`); your files are not changed. Your providers, models and logins stay as they are. The
`orb` agent may use the relay's tools (`openhomehub_*`), web fetch and web search, and nothing else: no shell, no file reads
or edits, no subagents ([OpenCode agents and permissions](https://opencode.ai/docs/agents/)). OpenCode adds the MCP
servers passed in a session to that session's directory for the life of the `opencode acp` process
([OpenCode ACP](https://opencode.ai/docs/acp/)). `OPENCODE_DISABLE_CLAUDE_CODE=1` keeps `CLAUDE.md`, skills and prompts
from `~/.claude` out of the orb's sessions.

| Key | Default | Meaning |
| --- | --- | --- |
| `agent.command` | `["opencode", "acp"]` | Another `opencode` binary, for example `["/opt/homebrew/bin/opencode", "acp"]`. |
| `agent.options` | `{}` | ACP session options set after `session/new`, for example `{"model": "provider/model"}`. |
| `agent.env` | `{}` | More environment for OpenCode, over the relay's own. |
| `agent.mcpScope` | `device-only` | `device-only`: OpenCode gets the device tools and `agent.extraMcpServers`, none of the MCP servers in your own OpenCode configuration ([MCP servers](#mcp-servers)). `inherit`: yours as well. |
| `agent.extraMcpServers` | `[]` | More MCP servers for every session, in the ACP form ([MCP servers](#mcp-servers)). |

The relay runs only OpenCode. A `config.json` from a version with agent presets still loads when it says
`"preset": "opencode"` and `"mcp": "auto"` or `"http"` (both keys are ignored); any other `agent.preset` or `agent.mcp`
stops the relay with a message to remove it.

### Model and provider

OpenCode picks the model; the relay uses whatever `opencode` uses on this Mac, unless `agent.options.model` names one.
Connect a provider once in OpenCode (`opencode`, then `/connect`, then `/models`), as the user the relay runs as. Models
are written `provider/model` ([OpenCode providers](https://opencode.ai/docs/providers/)):

- **OpenAI:** "Sign in with ChatGPT" uses a ChatGPT Plus or Pro plan (usage counts against the plan), or an OpenAI API
  key.
- **Anthropic:** the Anthropic provider takes an API key, billed per token. Claude Pro and Max logins in OpenCode's
  Anthropic provider are blocked by Anthropic since January 2026, and OpenCode removed that login in March 2026
  ([zbuild: OpenCode blocked by Anthropic](https://www.zbuild.io/resources/news/opencode-blocked-anthropic-2026)).
  OpenCode's separate **Claude Agent** provider (`claude-agent/...`) runs your installed Claude Code (2.1.248 or newer)
  with its own login instead; it loads none of Claude Code's settings, hooks or MCP servers, and Claude uses OpenCode's
  tools and permissions, so the `orb` agent's limits hold ([OpenCode Claude Agent](https://opencode.ai/docs/claude-agent/)).
  It adds a `claude` process of about 250 MB to each device's agent while a question runs.
- **Others** (Google, GitHub Copilot, OpenRouter, local models and more): see the provider list.

`opencode acp` reads the same logins as `opencode`, so test the model in `opencode` first. A model change applies to
the next agent start (`agent.idleStopMinutes`, or restart the relay).

### MCP servers

By default (`agent.mcpScope: "device-only"`) a device's agent gets the relay's device tools and the servers in
`agent.extraMcpServers`, and none of the MCP servers in your own OpenCode configuration. A device in the kitchen or the
kids' room should not reach your GitHub, cloud accounts, deploy tools or browser; the `orb` agent's permissions refuse
those tools anyway, but OpenCode would still start every one of those servers again for each device, about 0.9 GB on
the test Mac ([Several devices](#several-devices)).

How (`src/scope.ts`): when a device's agent starts, the relay runs `opencode debug config --standalone` in the
workspace and reads the MCP server names of every config source it lists (your global
`~/.config/opencode/opencode.json`, `OPENCODE_CONFIG`, the system and managed ones). It adds a disabled stub for each name
to `OPENCODE_CONFIG_CONTENT`, which OpenCode applies last, and a server of the same name in a later source replaces the
whole server ([OpenCode MCP servers](https://opencode.ai/docs/mcp-servers/)). `OPENCODE_DISABLE_PROJECT_CONFIG=1`
skips project `opencode.json` files above the workspace. Your files are not changed; only the names are read, and the
log has their count (`"ev":"agent_mcp_scope","disabled":23`), never names, commands, URLs or keys. The probe adds
about 0.4 s to an agent's start. If it fails, the agent starts with your servers and the log line says why
(`"warning":"cannot list OpenCode's MCP servers ..."`).

`agent.extraMcpServers` adds servers for every session, in the form of ACP `mcpServers`
([ACP: MCP servers](https://agentclientprotocol.com/protocol/session-setup#mcp-servers)), for example Home Assistant's
MCP server:

```json
"extraMcpServers": [
  { "type": "http", "name": "home-assistant", "url": "http://homeassistant.local:8123/api/mcp",
    "headers": [{ "name": "Authorization", "value": "Bearer <long-lived access token>" }] },
  { "name": "my-tool", "command": "/usr/local/bin/my-mcp", "args": [], "env": [] }
]
```

A name of letters, digits, `_` and `-`, not `openhomehub`. The `orb` agent asks permission for their tools
(`home-assistant_*`), so they go through [Permissions](#permissions): `agent.allow`, else the owner on the device.
`config.json` is mode 600; keep the token there, not in the repository.

### Sessions

`agent.session` decides how long an agent session lives:

- `conversation` (default): a new session for each conversation. Questions within `conversationIdleSeconds` of each
  other share it, so "and tomorrow?" works. Afterwards the relay closes it, or deletes or keeps it
  (`closeSessions`: `close`, `delete` or `keep`).
- `persistent`: one long-lived session per device. The relay creates it once and saves its id in the device's
  `state.json`, or attaches to the device's `sessionId` (in `devices`) when you set one, for example a session you also
  use from your desktop. `agent.sessionId` is the first device's, as before. It attaches with
  `session/resume` when the agent offers it, else with `session/load`, and never speaks the replayed history. A saved
  session the agent no longer has is replaced by a new one. In this mode each question carries a one-line marker that
  it is a voice message. "Neues Gespräch" saves a new session instead (the old one stays in the agent); a session set
  in the config stays.

### Permissions

When the agent asks permission for a tool call (`session/request_permission`), the relay approves the device tools
and what `agent.allow` lists: title patterns with `*`, or `kind:<kind>` such as `kind:fetch`. A device tool is
recognised only by its exact name as OpenCode gives it, `openhomehub_<tool>` for one of the tools in
[Device tools](#device-tools): the tool call's `name` where the agent sends one, else its whole title. A title that
only mentions openhomehub (`Fetch https://example.com/?q=openhomehub`, `gmail_send to=openhomehub@example.com`) is not
a device tool. It never approves `execute`, `edit`, `delete` or `move` by policy, whatever `agent.allow` says.
The relay only ever picks the agent's `allow_once` option, never `allow_always`: an agent that offers no `allow_once`
gets a refusal (logged as `"why":"no_allow_once"`), also after the owner said yes.
Everything else goes to the owner on the device (next section), or is refused when `approvals.enabled` is `false`.
When a refused request leaves the agent with nothing to say, the device says "I can't do that from here". The relay
offers the agent no file system and no terminal in `initialize`.

### On-device approvals

The relay pauses the turn, shows the request on the device and asks out loud: "Ich brauche deine Erlaubnis: <what>.
Ja oder nein?". The orb and the cube show Allow and Deny buttons and the seconds left; the minis (small screens) only listen.
After the question the device opens its mic, Hex transcribes what is said, and a yes allows once, a no (or
anything with "nicht", "cancel" ...) denies. A yes is the whole utterance, at most three words, and one of "ja",
"ja bitte", "yes", "yes please", "erlauben", "allow" or "genehmigen" (case and punctuation do not matter). Anything
else ("Okay, und dann gehen wir zum nächsten Punkt", "klar", "sure") is neither: the device keeps listening, and
without a clear answer the request times out to a deny. The kinds in `approvals.touchOnly` only take a tap, never a
spoken yes, so on the minis they are always denied. By default they are `execute`, `edit`, `delete` and `move`, plus
`other` (third-party MCP tools), `fetch` (web requests, which can carry data out) and `switch_mode`.

The card shows every URL in full, cut in the middle when it is too long so the host and the end (path and query)
stay, and adds "sendet Daten" / "sends data" when a URL has a query string or the request is a fetch with a body
(or a method other than GET). The spoken question names only the host, plus "mit Daten" / "with data".

Denied unless the owner allows: no answer within `approvals.timeoutSeconds` (60 s), no device connected, a tap that
cancels the turn, or a cancelled turn. The answer is logged as `{"ev":"approval","result":...,"how":"touch|voice|timeout|..."}`;
the time spent waiting does not count against the turn's timeout.

### Live status

The relay follows the agent's `tool_call`, `tool_call_update` and `plan` updates and sends the device a short line:
the newest tool call still pending or running ("Fetch example.com"), else the plan step in progress ("2/5 Draft the
reply"). The line shows while the face thinks or speaks and is cleared when the turn ends.

## Bots and wake words

A bot is one of your OpenCode agents with a wake word of its own. Every device also keeps the default bot: the `orb`
agent, woken by **"Okay Nabu"** (or a tap).

**Make a bot.** Add an agent in OpenCode as usual, for example `~/.config/opencode/agents/kira.md`, and put the tag
`#openhomehub` in its description ([OpenCode agents](https://opencode.ai/docs/agents/)):

```markdown
---
description: "Homework help for the kids #openhomehub"
mode: primary
---
You are Kira, a patient tutor ...
```

Quote the description: in YAML an unquoted `#` starts a comment and the tag is lost. The wake word is the agent's
name; `#openhomehub:Hey_Kira` sets another one (`_` is a space) and `#openhomehub:Kira:en` trains it for English speakers
(default: `defaultLanguage`). An agent in `opencode.json` works the same way. OpenCode's own agents (build, plan, ...)
never become bots.

The device stores up to 48 UTF-8 bytes for the OpenCode agent ID. A longer ID cannot have a wake word
and does not prevent other agents from updating.

**What happens then.** The relay sees the new agent within a few seconds, trains a wake word for "Kira" on this Mac,
signs it and sends it to the devices. Each device fetches it, checks it, loads it and says so; then it shows
"Kira ist bereit". Until then "Kira" does nothing: there is no stand-in that listens for the name some other way.
Saying "Kira" starts a turn with the Kira agent, in a conversation of its own on that device (each device and each
bot has its own; `conversationIdleSeconds` and `agent.idleStopMinutes` apply per bot). Changing the wake word in the
tag trains the new one. The relay keeps the two latest versions and the last version confirmed by each device,
so a device can miss several renames while offline. The device pauses detection during the transfer, checks the
new model in a spare flash slot and switches over after it has loaded the model and saved the directory. If the
update fails, the old model stays active. The relay retries when the list changes or the device reconnects.
Deleting the agent or tag ends that bot's conversations and removes its wake word on the next sync.

**How the relay finds them.** OpenCode lists its agents over ACP in the session option `mode`, with their
descriptions, and sends `config_option_update` when an agent file or `opencode.json` changes. The relay reads that list
from a short `opencode acp` run at start, from every device agent that is running, and again after a change in
`~/.config/opencode` (or `OPENCODE_CONFIG_DIR`) and once an hour. If OpenCode cannot be asked, nothing is removed.

**What a bot may do.** On a device a bot's agent gets exactly the orb's permissions (device tools, web fetch and web
search; no shell, no files) and the same MCP scope (`agent.mcpScope`), whatever its own definition allows. Its model,
prompt and description stay yours.

**Training.** `tools/wakeword/train.sh` runs on the Mac, one name at a time, in the background:
[microWakeWord](https://github.com/OHF-Voice/micro-wake-word) (Apache-2.0) trains a streaming model on the name
spoken by Piper voices ([piper-sample-generator](https://github.com/rhasspy/piper-sample-generator), MIT, with the
LibriTTS-R voice model and VCTK, CC BY 4.0, and the German voices Thorsten and Kerstin, CC0), each in its own
language's pronunciation, in generated rooms with noise and music, against real read speech (LibriSpeech and
Multilingual LibriSpeech, CC BY 4.0), similar sounding words, random sentences and noise. `espeak-ng` (GPL-3.0, run
as a separate program, not linked) turns the name into phonemes. It needs `uv` and `espeak-ng` (`brew install uv
espeak-ng`). The first run sets up about 10 GB in `<data>/wakeword` (Python 2.5 GB, voices 0.7 GB, speech downloads
1.3 GB, prepared speech and negatives 5.5 GB) and needs about 7 GB more while a name trains (deleted after it). On a
MacBook with 24 GB a name takes 11-15 minutes and up to 9.5 GB of memory. Measured on voices no training heard, a
model finds 71-78 % (Kira) and 66-74 % (Nova) of the name at under 0.5 false accepts per hour, not the 90 % aimed
for, and few of the Mac's own voices.
Each model reports its recall on voices no training heard (and on the Mac's own voices), false accepts per hour on
10 hours of real speech and how many similar sounding words it takes; the relay logs these (`wake_trained`). The
recipe, the test and every measurement are in [tools/wakeword/README.md](../tools/wakeword/README.md). A synthetic
test is not a real room: check a new name on the device (the serial command `WAKE?` shows each model's score), and
consider personal recordings.

**Personal recordings (opt-in; the relay side only).** The firmware does not send recordings yet: the relay can
receive, store and train on them, but the device side (`POST /ww/clip` from the pre-roll ring, server.ts) is not
written, so turning this on records nothing today. What follows is how the relay handles them once a device sends them.
With `"personalSamples": true` under `bots` the relay asks the devices for short
recordings of the household's own voices: a few seconds around each real wake, and around near misses (a score that
came close to the cutoff). A near miss followed by a wake of the same bot within 6 s counts as a wake (the name said
twice because the first went unheard); the others teach the model what is not the name. They are stored only on this
Mac, in `<data>/wakeword/personal/<bot>/wake` and `.../near` (16 kHz WAV, readable by your user only, at most 300 of
each), are never uploaded, and are used only to retrain that bot's wake word here. After `personalRetrainAfter` new
recordings (default 30) the relay retrains the bot with them; the new model replaces the old one only if it is not
worse on the same test, and every fifth real wake is kept back to measure recall on your own voices
(`recall_personal` in the model's report). Ask everyone in the household before you turn it on: it records them
when they say the name. Deleting: turn the option off and restart the relay (all recordings are deleted at start),
remove a bot or change its wake word (its recordings are deleted), or delete the folder.

**Limits.** A model runs every 30 ms on the device, so each board takes a few: the Orb and Cube (ESP32-P4) 6, the
minis (ESP32-S3) 3, the default bot included. When there are more bots than that, the device gets the default bot
and the oldest bots, and shows which ones it left out. `devices[].bots` chooses: `"bots": ["kira"]` gives that device
only Kira besides the default bot.

| Key | Default | Meaning |
| --- | --- | --- |
| `bots.enabled` | `true` | `false`: only the default bot. |
| `bots.quickTraining` | `false` | A short training run (about ten minutes the first time, then one) to try the pipeline; the models are weaker. |
| `bots.trainCommand` | `[]` | Another training command, called with `--home --name --lang --out` (and `--personal <dir>` with recordings). |
| `bots.personalSamples` | `false` | Ask devices for recordings of real wakes and near misses for retraining (above; the firmware does not send them yet). `false` deletes stored ones at start. |
| `bots.personalRetrainAfter` | `30` | New recordings of a bot that start its retraining; `0`: never. |
| `devices[].bots` | all | The bots this device may wake, by agent name. |

**Signing.** Models are signed with the relay's own ed25519 key, `~/.config/openhomehub/wake-signing.key`
(`OPENHOMEHUB_WAKE_KEY` elsewhere), made on first use; `firmware/build.sh` builds its public half into the firmware next
to the OTA key. The device refuses a model whose signature, size or SHA-256 does not match, or that does not load.
This key only signs wake-word models; firmware still needs your OTA key, which the relay never holds.

**Licences.** "Okay Nabu" is the ESPHome micro_wake_word model (Apache-2.0, Open Home Foundation; `models/NOTICE`).
ESPHome's "stop" model is no longer published under a licence
([esphome/home-assistant-voice-pe#611](https://github.com/esphome/home-assistant-voice-pe/issues/611)), so the minis
carry their own "Stopp"/"stop" model, trained with this project's trainer and built into the firmware (Apache-2.0
with the project; NOTICE, "Stop-word model"). It listens only while the device speaks or an alarm rings
(firmware/openhomehub/README_BUILD.md, "Stop word"); on the Orb and the Cube a tap stops an alarm. The models the
relay trains are yours.

### Pre-roll and the wake-word check

The device's microphone runs all the time for the wake word. Firmware with protocol 3 keeps the last 1.5 s of it in a
ring (PSRAM, 48 KB), and when a wake word fires it sends that ring first, then the live stream, with no gap. The wake
message says how much is pre-roll and where in it the detector fired:
`{"t":"wake","bot":"kira","pre":48000,"det":20,"rise":310}` (`pre` in bytes; `det` how many ms before the end of the
pre-roll the model fired; `rise` how long before that its score started to climb). A tap sends no pre-roll, and
older firmware sends none; both work as before.

**Where the question starts.** The model fires 50 to 380 ms after the name ends (median 190 ms), so the stream the
relay used to get started with the end of the name or the first word of the question. With the pre-roll the relay
starts the question 60 ms before the score began to climb (or, from firmware that does not report the climb, 190 ms
before the detection). Measured with "Okay Nabu" said by 18 macOS voices followed by a question after 0, 50 or
150 ms (63 detections): that cut lands within 80 ms before to 30 ms after the end of the name in 65 % of the turns,
late (in the first word) in 6 % and earlier in 29 % (a piece of the name stays in front of the question, which costs
less than a clipped first word). Cutting at the detection, as before, was late in every turn. The log line:
`{"ev":"preroll","ms":1500,"cut_ms":370,"rise":true,"clarity":27.4}` (`cut_ms`: how far before the detection the
question starts).

**The second check.** With `wakeVerify.enabled` the relay transcribes the pre-roll up to the detection with Hex,
while the device already listens to the question, and looks for the bot's name in it. The words are compared by
sound, not spelling ("Kyra", "Kiera" and "Kira" are the same; "Okay Nabu" also passes as "OK Na Boo" or just
"Nabu"), so it works for any name a bot is given, with no model per name ([src/verify.ts](src/verify.ts)). It refuses
only running speech without the name: two or more words, none of which sounds like it (a television, people talking
near the device). The device then goes back to idle without a word and the question never reaches the agent
(`{"ev":"wake_verify","ok":false,"why":"not_heard","ms":68}`). A name said alone gives Hex no context, so it often
writes it as some other short word ("Here.", "Cure." for "Kira") or, guessing the language, in Arabic script; an empty
transcript, one without Latin letters or a single word is `unclear` and accepted. The check also fails open: Hex down,
an error, no answer within `timeoutMs` or a turn without a pre-roll all accept (`why`: `failed`, `timeout`). The
question's own transcription waits for the verdict, which is in long before the question ends. Nothing Hex heard in
the pre-roll is logged.

**Measured** on an M4 Pro with a "Kira" model the trainer made (`tools/wakeword/train.sh --name Kira --lang de`:
cutoff 0.85, window 10) and the trainer's own held-out test material: each clip run through the model the firmware's
way, and the 1.5 s up to every detection checked with Hex (`cohere_transcribe_2`, language `auto`), 200 clips per set:

| Test set | Fired at cutoff 0.85 | Of those, the check accepts |
| --- | --- | --- |
| The name, voices no training heard | 412 of 500 | 199 of 200 (124 heard, 75 unclear) |
| The same in test rooms and noise | 205 of 500 | 194 of 200 |
| Similar sounding words | 20 of 200 | 19 of 20 |
| 10 h of real read speech (LibriSpeech, MLS German) | 3 false accepts | 0 of 3 |

The check took 64 to 91 ms per wake (median 64 ms). At lower cutoffs the model fires on more speech, and the check
refuses most of it: at 0.65, 11 false accepts in the 10 h of which it lets 2 through, at 0.45, 35 of which it lets 4
through, while it still accepts 98 to 100 % of the real wakes (94 to 97 % in noise). Refusing every transcript without the name, as a first
version did, lost 34 to 46 % of the real wakes to "Here." and Arabic script.

**The device's cutoff stays where the trainer put it.** A lower cutoff with the check on would find more of the name
(93 % instead of 82 % of the held-out clips at 0.65, 52 % instead of 40 % in noise) at fewer false accepts on speech
than now (0.2 instead of 0.3 per hour). But the check cannot tell a similar sounding word from the name (it passes as
one unclear word), so the device would take 19 % of the near-miss words instead of 9.5 %, twice the
trainer's limit, and with Hex down every false accept of the lower cutoff would get through. Eleven false accepts are
also too few to set a default on. The check therefore runs on top of the trained cutoff.

## Device tools

The MCP server (Streamable HTTP, `http://127.0.0.1:8788/mcp`) offers the agent the tools of its device. Each device
has its own bearer token (`mcpToken` in its `state.json`), and the token decides which device the tools act on: the
kitchen's agent sets the kitchen's timer, without choosing a device.

**Device confirmations.** Firmware speaking protocol 6 acknowledges changes to alarms, timers and volume.
The relay waits up to three seconds for a matching reply. A full alarm list (eight different times) or a failed
save leaves the previous alarms in place. Setting the same time updates its label. Volume replies give the actual
level, even when the speaker is already at its limit. Timer queries use the last countdown the device reported.

Older firmware still receives commands. With older firmware, a lost connection or a missing reply, the change
is unconfirmed. The relay never resends it automatically. Check the timer or alarm list before trying again.

| Tool | Does |
| --- | --- |
| `get_time` | Local date and time; the device shows its clock. |
| `get_weather` | Current weather, today's high and low and tomorrow's forecast from [Open-Meteo](https://open-meteo.com/en/docs), in °C and km/h. |
| `set_alarm`, `cancel_alarm`, `list_alarms` | Alarms on the device. |
| `set_timer`, `cancel_timer`, `check_timer` | The countdown timer. |
| `set_volume` | Speaker volume, 10 steps. |
| `look` | Only when hello says `"cam":true`. One picture from the camera, returned to the agent as an MCP image. |
| `list_matter_switches` | Lists [approved P4 aliases](../docs/hub.md) for the current connection only. |
| `set_matter_switch` | Requests an explicit on/off state for one listed alias. Waits up to 12 seconds for the accessory response. Never retries automatically. |
| `show_matter_code` | Only when hello says `"matter":true`. Shows the Matter pairing code. |
| `home_control` | Only when hello says `"home":true`. Passes one sentence to Home Assistant through the device. |
| `notify` | A notification card: `title`, `body`, `priority` `low` (card), `normal` (card and chime) or `high` (also read out). Works without a conversation; kept for when the device is offline. |
| `list_notifications` | The latest notifications and whether they were seen; marks them seen. |
| `add_note`, `list_notes`, `read_note` | Quick notes: save one, list or search them (newest first), read one by id. |
| `personalize` | Name, `eye_color`, `accent_color` (`#RRGGBB`), `engine` (`qwen`, `macos`, `elevenlabs`, `fishaudio`), `voice` (a Qwen speaker or a macOS voice) and `speech_rate` (words per minute, 0 = normal), for this device. |
| `list_devices` | With more than one device: every device's name, room, whether it is connected, and which one asks. |
| `show_screen` | An extra swipe screen ([Extra screens](#extra-screens)): `id`, `title`, `items`, `buttons` (`label` and the question `ask`), optional `target` (a device name, a room or `all`; default this device) and `minutes` (it goes away after that; default never). The same id replaces it. |
| `remove_screen` | Removes one by `id`, from this device or a `target`. |
| `announce` | With more than one device: `target` (a device name, a room or `all`) and `text`. Speaks the message on those devices once they are free and shows it as a card (a notification, never an approval). Never on the device that asked; a device that is offline gets the card when it is back, unspoken. |

The notification, note and household tools work while the device is not connected.

## Extra screens

Extensions without a firmware build: the relay defines extra pages that come after the device's idle screens (swipe
left or right), and the device only draws them in the faces' amber. Nothing on the device runs code from a screen.

A screen is an `id` (`a-z`, `0-9`, `_`, `-`, up to 32), a `title` (up to 24 characters), up to 6 items and up to 2
buttons:

| Item | Fields | Shows |
| --- | --- | --- |
| `value` | `label`, `value` (up to 10), `unit` (up to 6) | a big number with its unit and a label above it ("PV now", "3,2", "kW") |
| `text` | `text` (up to 48) | one line of text |
| `row` | `text`, `value`, `dot` (`on`, `warn`, `off` or none) | a list row: a status dot, the text and a short value on the right |
| `progress` | `label`, `percent` (0 to 100), `value` | a bar with a label and a value text |

A button is a `label` (up to 16) and a question `ask` (up to 300). A press sends the question to the agent as a turn
from the device it was pressed on, as if it had been asked aloud, and the answer is spoken there. The question stays
on the relay; the device knows only the label. So a button can do only what the agent may do anyway.

Texts may use the characters the device's fonts hold: Latin letters (others fold to their plain form, as in answers),
digits, punctuation, `°`, `€` and typographic quotes. A screen with an emoji, another script, a control character or a
line break is refused with the reason, never cut: the relay checks every screen once where it arrives, and what it
accepts fits every board. Labels and lines that are too wide for a small screen end in "...".

The P4 boards (orb, cube) keep 8 screens with 6 items and 2 buttons each, the minis 4 with 4 items and 1 button; hello
announces this (protocol 4) and the relay sends no more. Firmware without extra screens gets nothing. A device that
is offline gets its screens when it connects, and after a reconnect the relay sends them all again. `minutes`
(tool) or `ttlSeconds` (API) takes a screen down by itself. The relay keeps screens in memory: they are gone after it
restarts, until the agent or your script sends them again.

### The screen API

Your scripts (a PV inverter, a heater, a build) put screens on the devices over HTTP on the relay's port, with the
key from `screens.apiKey` in the `Authorization: Bearer` header:

```sh
curl -X PUT http://127.0.0.1:8787/api/screens/pv -H "Authorization: Bearer $SCREEN_KEY" \
  -H "content-type: application/json" -d '{
    "title": "Solar", "devices": ["kitchen"], "ttlSeconds": 900,
    "items": [{"type": "value", "label": "Jetzt", "value": "3,2", "unit": "kW"},
              {"type": "progress", "label": "Akku", "percent": 76, "value": "76 %"}],
    "buttons": [{"label": "Prognose", "ask": "Wie wird der Solarertrag morgen?"}]}'
```

| Request | Does |
| --- | --- |
| `GET /api/screens` | Every screen: id, where it came from (`agent`, `api`, `monitor`) and the devices that have it. |
| `PUT /api/screens/<id>` | Sets or replaces it. `devices`: a device name, a room, an id, `all`, or a list of them (default `all`); `ttlSeconds` (up to a week, default never). Answers `{"shown":[...],"later":[...],"full":[...],"old":[...]}`: the devices that show it now, that get it when they connect, that already have as many screens as they can show, and whose firmware shows none. |
| `DELETE /api/screens/<id>` | Removes it from every device, or from those named by `?device=...` (repeatable). |

Errors: 401 without the key or with a wrong one (logged as `screen_api_unauthorized`, without the key), 403 while
`screens.apiKey` is empty, 400 with the reason for a screen that does not fit, 404 when no device matches, 409 for
the id `agents` (the agent monitor's), 413 for a body over 16 KB. The API listens where the devices connect
(`host`, `port`); anyone on your LAN who has the key can put text on your screens and buttons that ask your agent
something, so treat the key like a password.

### Agent monitor

One screen, "OpenCode", with your own OpenCode sessions on this Mac: one row per session with the project folder and
the title, a coral dot when it waits for you (a permission or a question), an amber dot while it works and a dim one
when it is done, and how long it has been in that state (`4m`, `2h`; `!` when it failed). Sessions that wait come
first. Finished ones stay `agentMonitor.keepDoneMinutes`. Sub-agent sessions count towards their parent. With more
than six sessions the P4 boards show five and "and N more"; the minis show four items, so the first four sessions.

It is off by default (`agentMonitor.enabled`): it shows the titles of your sessions, and a device in the kids' room or
the kitchen need not. Turn it on and name the devices for your desk in `agentMonitor.devices`.

How it knows: OpenCode 2 runs one background service per user that the TUI, `opencode run` and the desktop app all
talk to. The service writes its address, process id and a password for HTTP Basic auth to
`~/.local/state/opencode/service.json` ([OpenCode server](https://opencode.ai/docs/server/),
[OpenAPI](https://opencode.ai/docs/openapi.json)). The monitor reads that file, checks the process with `GET /api/info`
as OpenCode's own clients do, takes a snapshot (`GET /api/session`, `/api/session/active`, and the open permissions
and questions of the running sessions) and then follows the service's event stream (`GET /api/event`), with a new
snapshot every minute and whenever the stream mentions a session it does not know. It only reads: it never starts
the service, answers a permission or touches a session, and it talks only to a loopback address. With no service
running the screen goes away and the monitor looks again every 30 s. The relay's own sessions (the devices' agents,
which work in `agent.cwd` inside the relay's data directory) are left out.

## Voice commands

The relay handles these itself, before the agent. The command must start what was said (after
the assistant's name, if any).

| Say | Does |
| --- | --- |
| "Notiere, dass ...", "Merk dir ...", "Schreib auf ...", "Note that ...", "Take a note ..." | Saves a quick note. |
| "Starte das Meeting", "Meeting-Modus", "Start the meeting", "Record this meeting" | Starts a meeting recording. |
| "Meeting beenden", "Stopp die Aufnahme", "Stop the meeting" | Ends it (the whole utterance must be the command). |
| "Nenne dich Nova", "Dein Name ist Nova", "Call yourself Nova" | Renames the assistant (shown on the device, used by the persona). |
| "Mach deine Augen blau", "Akzentfarbe orange", "Make your eyes red" | Eye or accent colour. |
| "Sprich langsamer / schneller / normal", "Speak slower" | Speaking rate in steps of 35 words per minute (100 to 320). |
| "Nimm die Stimme Petra", "Use the voice Daniel" | Another installed macOS voice for the language it speaks, or a Qwen speaker ("Nimm die Stimme Ryan") for both. |
| "Sprich mit der Qwen-Stimme", "Nimm wieder die macOS-Stimme", "Use the ElevenLabs voice", "Switch to Fish Audio" | The voice engine of this device ([Voice](#voice)); a cloud voice needs its key. |
| "Neues Gespräch", "Lass uns von vorne anfangen", "New conversation", "Start over" | The next question starts a fresh conversation with the agent. |

### Meeting mode

While a meeting runs, the device streams its mic without a wake word, keeps an idle face and shows a red REC mark with
the elapsed time on its top layer, where no card or face can cover it. Stray taps do nothing; a tap on the mark ends
the meeting. The relay cuts the audio at pauses (at least 4 s, at most `meeting.chunkSeconds`), transcribes each
chunk with Hex and appends it to `transcript.md` with its time. At the end, the agent gets the transcript and writes
`summary.md`: a short summary and the action items. The summary turn has no tools: the relay refuses every permission
request in it and the device tools refuse every call, so words in a transcript cannot make the agent act. Until
"Ich nehme die Besprechung auf" has played, a high-priority notification or an alarm greeting waits; only a tap or a
new wake call the start off (logged as `meeting_start_cancelled`). The device says so and leaves a notification card;
ask the agent ("what were the action items?") to hear them, or open the files. A dropped
connection pauses the recording until the device is back; `meeting.maxMinutes` ends it. Nothing of the meeting
leaves the Mac except the transcript in the summary request to your agent.

### Personal settings

Changes by voice or through `personalize` are kept per device in its `state.json` under `personal` and win over `config.json`
(`assistantName`, `look.*`, `tts.engine`, `tts.voices`, `tts.qwen.speaker`, `tts.rate`). Delete that entry to go back to `config.json`. The device keeps
its name and colours in flash, so they show before the relay connects.

**Look.** The relay sends `{"snap":{"id":n}}`. The device takes one picture, shows a camera mark while doing so, and
answers with one binary frame: `"SNAP"`, `n` as uint32 LE, then the JPEG. The JPEG goes to the agent as image content
and is not stored or logged. `look` works only while someone is talking to the device, so another client of a shared
agent session cannot take pictures. The agent's model needs image input.

**Home control.** The relay sends `{"home":{"id":n,"text":...,"lang":...}}`. The device posts the sentence to Home
Assistant's conversation API on the LAN and answers `{"t":"home","id":n,...}`. The relay holds no Home Assistant
address or token. Setup: [`../docs/home_assistant.md`](../docs/home_assistant.md).

## Pairing a device

A device from the [web installer](../README.md#setup) (or built without `secrets.h`) has no token and no relay address.
After it joins your Wi-Fi it looks for the relay on the LAN (multicast DNS, `_openhomehub._tcp`, which the relay
announces with macOS's own `dns-sd`; `advertise`), connects to the address that answers and shows a six-digit code.
Confirm it on the Mac, where the relay runs:

```sh
cd relay
npm run pair -- 123456 --name Küche --room kitchen
```

The relay makes the device a token, writes `{"token", "name", "room", "hw"}` into `devices` in `config.json` and starts
its session at once (no restart). The device keeps the token, the relay's address and two public keys: the relay's
identity (its wake-model key) and your OTA signing key, which the pair script reads from
`~/.config/openhomehub/ota-signing.key` (created on first use). From then on the device installs only firmware you
signed ([Firmware over the air](#firmware-over-the-air)) and, before it sends its token, checks that the relay signs
a fresh challenge for the address it dialled (`GET /id`). When the Mac's address changes the device finds its relay
again by the identity's fingerprint in the advert.

- **Check the address:** the device shows its IP address under the code, and `npm run pair` prints the address the
  paired device connected from. If they differ, a device that read the code off the screen paired in its place:
  unpair it at once (`npm run pair -- --unpair <id>`, [`SECURITY.md`](../SECURITY.md#pairing-and-finding-the-relay)
  says how).
- **No mDNS on your network** (some mesh systems and guest networks block it): type the Mac's address into the
  device's setup page (the "relay address" field, `192.0.2.10` or `192.0.2.10:8787`).
- **Codes** live 5 minutes; then the device shows a new one. A wrong code fails (the code is a password for a key
  exchange, CPace: nothing sent lets anyone try codes offline), and after three failed tries the device waits a minute
  (then longer) before it makes a new one.
- **Two devices waiting at once:** the code you type pairs the device that shows it. The other one counts a failed
  try, so pair them one after another.
- **Paired again** (after "forget pairing" on the device's setup page or `PAIR-FORGET` over USB): the same chip gets a
  new token in its old entry; the old token stops working at once.
- **Unpair:** `npm run pair -- --unpair kueche` removes the entry; the device's connection ends and its token is
  refused. The device keeps its pairing until you forget it there.

The exchange and why it is built this way are at the top of [`src/pairing.ts`](src/pairing.ts); the threats it
answers are in [`../SECURITY.md`](../SECURITY.md#pairing-and-finding-the-relay). An unpaired connection gets
nothing but the pairing exchange.

## Several devices

The relay serves every device in `devices` at once. A device is known by its token; devices with different tokens
never wait for each other.

| Per device | Shared |
| --- | --- |
| The connection, turns and speech | The notes folder: one household notebook, each note says which device and room took it |
| Its own agent process and conversation | The speech helpers (`stt.pool`, `tts.pool`, `tts.qwen.pool`: one per device) |
| `devices/<id>/state.json`: hello, alarms, timer, saved agent session, name, colours and voice, MCP token | Home Assistant (`homeAssistant`, or each device with its own) |
| Approvals, meeting recording, notifications | Firmware images, `config.json` |

**A second device.** Pair it ([Pairing a device](#pairing-a-device)). A device you build yourself gets its own
token by hand instead; add it to `devices`:

```sh
security add-generic-password -a openhomehub -s openhomehub-device-token-kids -w "$(openssl rand -hex 24)"
```

```json
"devices": [
  { "token": "<kitchen token>", "name": "Küche", "room": "kitchen" },
  { "token": "<kids' room token>", "name": "Kinderzimmer", "room": "kids room" }
]
```

Restart the relay (`./scripts/install.sh`). Build the second device's firmware with its token:
`DEVICE_TOKEN="$(security find-generic-password -s openhomehub-device-token-kids -w)" RELAY_URL=ws://<mac-ip>:8787/ws firmware/openhomehub/make_secrets.sh`,
then build and flash as usual. Two devices flashed with the same token knock each other out (the second gets 4409).

**Rooms.** Every question tells the agent the device's name and room, and the persona tells it that a request without
a room ("mach das Licht an") means that room. The agent passes the room on to Home Assistant.

**Messages to other devices.** With more than one device the agent has `list_devices` and `announce`: "sag dem
Kinderzimmer, das Essen ist fertig" speaks "Küche. Das Essen ist fertig." in the kids' room and leaves a card there. A
name, a room or "all" works; the device that asked never plays it.

**One question, two devices.** When two devices hear the same person, both start a turn. If they woke the same bot
within `duplicateWake.windowMs` (1.5 s) of each other and Hex heard nearly the same words on both, only one answers;
the other goes back to idle without a word (logged as `duplicate_wake`). Different questions at the same moment are
both answered. Which one answers:

- **With the pre-roll** (firmware with protocol 3, wake-word turns): the device that heard the wake word more clearly.
  Clarity is the spread of the wake word's 20 ms frame levels, the 90th percentile minus the 10th in dB: how far the
  voice stood above that device's own background. It is known before any transcript, does not depend on how each
  board's microphone gain is set, and favours the near device over a far one in a loud room. Home Assistant's Voice
  Support picks its satellite the same way ([voice/arbitration.py](https://github.com/OHF-Voice/app-voice-support),
  Apache-2.0). The clearer device does not wait: it answers as soon as its own transcript is in, and the less clear one
  drops out when its transcript turns out to be the same question.
- **Without it** (a tap, older firmware, a device whose pre-roll did not arrive): the device that heard the question
  louder. A device with its transcript waits for the other device's transcript (about 0.1 s), and for a device that is
  still listening at most 0.6 s past its own end of speech.

The log line names both devices and, with the pre-roll, both clarities:
`{"ev":"duplicate_wake","dropped":"kinderzimmer","kept":"kueche","db":-31,"kept_db":-24,"clarity":18.2,"kept_clarity":31.5}`.

**Agents and memory.** Each device gets its own `opencode acp` process, so conversations stay apart and run in
parallel. It starts with the device's first question and stops after `agent.idleStopMinutes` (30) without one.
Measured on an M4 Pro (`node scripts/agent-mem.ts`, three runs, and `node scripts/speech-bench.ts 30 --agent`), one more
device costs:

| Part | Memory |
| --- | --- |
| An `opencode acp` process (OpenCode 2.4.5), started with a session, no question yet, `agent.mcpScope` `device-only` (the default) | 0.4 to 0.7 GB, 2 processes |
| The same with `inherit`: OpenCode also starts the 23 MCP servers of the test Mac's own configuration | 1.3 to 1.6 GB, 15 processes |
| While a question runs with the Claude Agent provider: its `claude` process | about 250 MB |
| A Hex helper with `cohere_transcribe_2` loaded | about 240 MB, plus the 2.3 GB of weights shared by all helpers |
| A Qwen3-TTS helper (0.6B; at most two by default) | 2.3 to 2.7 GB |
| A macOS speech helper | about 45 MB |

With little memory, set `tts.qwen.pool` to 1 (a second device then waits for the first one's sentence, about 0.9 s, or
gets the macOS voice), `stt.pool` or `tts.pool` to 1 (devices wait for each other's speech, about 80 ms per question and 35 ms per sentence),
lower `agent.idleStopMinutes`, put devices in one conversation group, or use `tts.engine` `macos`.

**Conversation groups (opt-in).** Devices with the same `"conversationGroup": "wohnbereich"` in `devices` share one
agent process and one conversation, for an open-plan space where the next question may come from another device. Their
questions take turns, and the tools act on the device whose question is running. Off by default.

**Speed.** Two devices asking at the same moment, against one device alone (`node scripts/speech-bench.ts 30`,
medians, M4 Pro):

| Step | One device | Two at once, one helper each | Two at once, one shared helper |
| --- | --- | --- | --- |
| Hex (`cohere_transcribe_2`), a 3 s question | 104 ms | 126 ms | 185 ms |
| macOS speech helper, one sentence | 70 ms | 73 ms | 105 ms |

The extra 22 ms of Hex come from the two models sharing the GPU; against a whole turn (2 to 4 s to the first audio) it
is about 1 %. `SMOKE_TWO=1 npm run smoke` runs two devices with the real Hex, voices and agent.

## Firmware over the air

Installer previews include a Git revision, for example `0.9-dev.96bb1ca`. The relay offers only numeric releases.
A device on that preview can move to `0.9` or later. A device on `0.9` needs a higher version. Update the relay
along with the firmware so it recognises preview versions and can confirm device commands.

| Route | Auth | Does |
| --- | --- | --- |
| `POST /fw?board=<board>` | `Authorization: Bearer <otaToken>`, headers `x-fw-version` and `x-fw-sig` | Stores a signed image for `orb`, `cube`, `orb-mini` or `cube-mini`. |
| `GET /fw?board=<board>` | same | The stored image and what the device reported. |
| `GET /fw/bin?board=<board>` | `Authorization: Bearer <device token>` (`?token=` from firmware 0.6 and older, deprecated) | The image, with `x-fw-version` and `x-fw-sig`. |
| `GET /health` | none | `ok`. |

| `GET /id?n=<nonce>&at=<address>` | none | The relay's identity signature over the nonce and its own address ([Pairing a device](#pairing-a-device)); refused for any other address. |
| `GET /pair` (WebSocket), `POST /pair`, `POST /unpair` | none for the socket (pairing only); the control token from 127.0.0.1 for the POSTs | Pairing (`npm run pair`). |
| `POST /update` | the control token from 127.0.0.1 | Release updates waiting for you; `{"check":true}` looks now, `{"install":true}` agrees (`npm run update`). |

An upload is refused unless the image header's chip id fits the board (ESP32-P4 for orb and cube, ESP32-S3 for the
minis) and the image carries exactly one tag `OPENHOMEHUB-BOARD:<board>;`. On hello the relay offers the device the image
for its board when it is newer. `firmware/openhomehub/ota_push.sh` uploads a build. You can also place `<board>.bin`
and `<board>.json` in the data directory by hand (the `.json` needs the `sig`).

**Signed images.** Every image must carry its owner's ed25519 signature, or the relay refuses the upload and the
device refuses the download. The key is yours alone: `firmware/build.sh` creates it on first use at
`~/.config/openhomehub/ota-signing.key` (mode 600, outside the repository; `OPENHOMEHUB_OTA_KEY` points elsewhere) and
writes its public half into `firmware/openhomehub/ota_pubkey.h` (generated and git-ignored, like `secrets.h`), which
goes into the firmware. `ota_push.sh` signs the image (`relay/scripts/ota-sign.ts`) and sends the signature as
`x-fw-sig`; the relay stores it next to the image and passes it on with the download; the firmware checks it over the whole image before the image can boot. What is signed is a manifest with the board, the
version, the size and the SHA-256 of the image (`relay/src/otasign.ts`), so a signed image cannot be passed off for
another board or version. The relay never holds the private key: whoever controls the relay, or answers for it on
the LAN, can withhold updates but cannot make a device run an image you did not sign. Keep the key (back it up): a
device built with one key takes no image signed with another, and then needs one USB flash. The MD5 in the offer
stays as a transfer check.

**Devices from the installer** have no key built in. They take the key the pair script sent at pairing (the same
`ota-signing.key`) and refuse every image before that. They also trust the project's release key
(`firmware/openhomehub/ota_project_pubkey.h`), for release images only, and only for a version newer than the one they
run; a self-built image trusts your key alone. You can still push a release (or your own build) signed with your key:
`VERSION=<version> BOARD=<board> firmware/openhomehub/ota_push.sh <file>`, or install it from the web page over USB
(that keeps the Wi-Fi and the pairing unless you tick "erase" there).

**Release updates.** Every 6 hours (the first time a minute after start) the relay asks GitHub for the latest release
of `updates.repo` (a plain public request: no token, nothing about your devices). When it is newer than what a board's
devices run and than the image the relay already offers, the relay downloads that board's app image and its signature
(`openhomehub-<board>-<version>-app.bin` and `.sig`, which `.github/workflows/release.yml` signs with the project key)
and checks the signature against the project key in `src/projectkey.ts`. A verified image waits in
`<data dir>/firmware/available`, and the devices on an older version show a card "Update x.y.z verfügbar". Nothing is
installed until you agree:

```sh
cd relay
npm run update                 # what waits
npm run update -- --install    # offer it to the devices; they install when idle
```

Then it is stored and offered like an `ota_push.sh` upload. With `"updates": {"auto": true}` the relay does that
without asking; `"check": false` turns the checks off. Older releases and the same version are ignored, and a device
refuses a release image that is not newer than its firmware, so a relay cannot roll a device back to an older release.

Firmware 0.7 and older, from before the rename, checks the manifest under its old first line (`desk-orb-ota-v1`). Push
its first update with `LEGACY_SIG=1 BOARD=<board> firmware/openhomehub/ota_push.sh`. Versions 0.8 and newer
take both forms. The same old firmware also refuses wake-word models signed by this relay (their first line changed
to `openhomehub-wake-v1`), so it keeps the models it has until it runs 0.8 or later.

## Privacy and logs

The log has events, sizes, codes and timings only. It never has what was said, the transcript, the answer, a picture
or a Home Assistant sentence, and request URLs are not logged (firmware 0.6 and older still puts the device token in
them). A turn logs a line like:

```json
{"dev":"kueche","ev":"timings","kind":"voice","speech_ms":2080,"stt_ms":86,"first_text_ms":4235,"first_audio_ms":5451}
```

Extra screens are not logged either: no titles, texts, button labels or questions, no session titles or folders
from the agent monitor (it logs whether it is connected and how many sessions it shows), and the screen API logs a
refused key but not the key. The device's serial log shows `[relay] screen` without the content.

Every line about a device carries its id (`"dev":"kueche"`; a conversation group's agent `"group":...`).
`first_audio_ms` counts from the end of speech to the first audio sent to the device; `text_to_audio_ms` from the
agent's first sentence to the first audio. Notes, transcripts and summaries are files in the data directory and are
not logged either. Audio stays on the Mac: Hex, Qwen3-TTS
and the macOS voices run locally. What reaches the cloud is what OpenCode sends to its model provider: the text of the
question, the persona and tool results, and the picture when `look` is called; and with a cloud voice (`elevenlabs`,
`fishaudio`, off by default) the text of every answer goes to that vendor ([Cloud voices](#cloud-voices)).

A device's agent can use the device tools, web fetch and web search, and the servers in `agent.extraMcpServers` after
an approval; it starts none of the MCP servers of your own OpenCode configuration (`agent.mcpScope`,
[MCP servers](#mcp-servers)). So a device in the kids' room cannot reach your GitHub, cloud or browser tools, even if
someone talks the model into trying.

On the LAN the WebSocket and the firmware download are plain `ws://` and `http://`. The device token crosses your
home network unencrypted. Put a TLS reverse proxy in front and use `wss://` if your network is shared. A paired device
checks the relay's identity before it sends its token; a device with a token built in does not, so point its
`RELAY_URL` at the Mac's fixed IP address (a DHCP reservation), not at `<name>.local`: any device on the LAN can answer
a multicast DNS query and receive the token, which also lets it answer approvals ([`../SECURITY.md`](../SECURITY.md)).
Pairing logs events only (`pair_waiting`, `paired`, `pair_wrong_code`, `pair_refused`), never a code or a token.

## Limits

- One connection per device token. While a device is connected, a second connection with the same token is held
  for up to 2.5 s while the relay pings the first one: if the first answers, the newcomer gets
  `{"busy":{"reason":"token_in_use"}}`, is closed with code 4409 ("token already connected"), and the firmware retries
  after 6, 12, 24 and then every 30 s. If the first does not answer (a device that rebooted leaves a dead connection
  behind), the newcomer replaces it. Logged as `device_refused`. Devices with other tokens are never refused.
- Each device's agent is its own process, with its own memory ([Several devices](#several-devices)). A conversation
  group shares one, but its devices then take turns.
- One device's camera, timer and alarms are its own: "set a timer in the kitchen" asked in the kids' room sets it in the
  kids' room. `announce` is the only tool that reaches another device.
- The Mac must be awake. A sleeping Mac drops the device's connection, which comes back when the Mac wakes.
  System Settings, Battery, Options, "Prevent automatic sleeping when the display is off" keeps a MacBook on power
  awake.
- Speech starts after the agent has written its first sentence, plus about 0.13 s (Qwen3-TTS, streamed), 0.1 s (the
  macOS helper) or a second (`say`).
- Qwen3-TTS needs about 2.5 GB of memory per speaking device (at most two helpers by default) and loads for 4 to 6 s;
  the macOS voice speaks until it is ready. The 0.6B model ignores the speaking rate.
- Notifications are kept in memory; a restart of the relay forgets them. Notes and meetings are files and stay.
- No video clips: the devices have no video pipeline, so meetings and `look` use audio and single pictures only.
- Pairing and the identity check bind to the address the device dials (`ws://`), so a relay behind a TLS proxy or a
  port forward does not pair: build those devices with a token (`make_secrets.sh`). The relay is announced only where
  `/usr/bin/dns-sd` exists (macOS); elsewhere type its address into the device's setup page.

## Development

```sh
npm ci
npm run check            # TypeScript
npm test                 # vitest with fakes: a fake ACP agent over stdio for OpenCode, fake Hex, fake voice; no network
npm run smoke            # real Hex, real `opencode acp` and the real voice (Qwen when installed), driven by a fake device; prints timings
SMOKE_TTS=macos npm run smoke                # the same with the macOS voices
node scripts/tts-bench.ts --large            # macOS vs Qwen 0.6B and 1.7B: first piece, real-time factor, memory, Hex word error rate
node scripts/tts-bench.ts --speakers         # the Qwen speakers ranked by Hex's word error rate
npm run smoke -- "Wie spät ist es?"          # your own questions
SMOKE_TWO=1 npm run smoke                    # two devices asking at the same moment
node scripts/speech-bench.ts 30 --agent      # real Hex and voices: one device vs two at once, memory per helper
node scripts/agent-mem.ts                    # one agent's memory with agent.mcpScope inherit and device-only
node scripts/turn-bench.ts                   # end of speech: energy vs Silero + Smart Turn on `say` questions
OPENHOMEHUB_MODELS=<dir> npx vitest run test/turnmodels.real.test.ts   # the real models (skipped when not installed)
```

Node runs the TypeScript sources directly (type stripping), so there is no build step.
`SMOKE_URL=ws://127.0.0.1:8787/ws SMOKE_TOKEN=<device token> npm run smoke` drives an installed relay instead.
`OPENHOMEHUB_DEBUG_AGENT=1` passes the agent's stderr through.
