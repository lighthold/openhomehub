#!/usr/bin/env bash
# Installs the OpenHomeHub relay as a launchd user agent on this Mac: it starts at login and restarts if it stops.
#   relay/scripts/install.sh          (run as the user who is logged in; no sudo)
# What it does:
#   1. checks Node 24+, Hex and the agent command, and runs `npm ci` in relay/
#   2. creates the data directory (OPENHOMEHUB_DATA, default ~/Library/Application Support/openhomehub) and copies
#      config.example.json to config.json there if there is none yet (edit it, then run this script again)
#   3. builds the macOS speech helper (speechd/speechd.swift) into the data directory's bin/ when swiftc is there, and
#      installs the Qwen3-TTS voice (the default voice; scripts/install-qwen.sh: a pinned Python environment and the
#      model, about 2 GB, SHA-256 checked); for a cloud voice (tts.engine elevenlabs or fishaudio) it offers to keep
#      the API key in the login keychain
#   4. downloads the end-of-speech models (Silero VAD, Smart Turn v3.2; about 11 MB) into the data directory's models/
#      from pinned URLs and checks their SHA-256 (src/turnmodels.ts); without them the relay uses its energy detector
#   5. writes ~/Library/LaunchAgents/dev.openhomehub.relay.plist and (re)starts the agent
# An install from before the project was renamed (Desk Orb: agent dev.desk-orb.relay, folders named desk-orb) is taken
# over first: the old agent is stopped and removed, and its data, log and key folders are moved to the new names when
# those do not exist yet. Keychain items keep working under their old names (the relay reads both).
# Logs: ~/Library/Logs/openhomehub/relay.log (JSON lines; timings and codes only) and relay.err.log (crashes).
# Remove it with relay/scripts/uninstall.sh.
set -euo pipefail

LABEL="dev.openhomehub.relay"
RELAY_DIR="$(cd "$(dirname "$0")/.." && pwd)"
DATA_DIR="${OPENHOMEHUB_DATA:-${DESK_ORB_DATA:-$HOME/Library/Application Support/openhomehub}}"
LOG_DIR="$HOME/Library/Logs/openhomehub"
PLIST="$HOME/Library/LaunchAgents/$LABEL.plist"
DOMAIN="gui/$(id -u)"

say_step() { printf '==> %s\n' "$*"; }
fail() { printf 'error: %s\n' "$*" >&2; exit 1; }

NODE="$(command -v node || true)"
[ -n "$NODE" ] || fail "node not found on PATH (Node 24 or newer is needed)"
NODE_MAJOR="$("$NODE" -p 'process.versions.node.split(".")[0]')"
[ "$NODE_MAJOR" -ge 24 ] || fail "Node $NODE_MAJOR found at $NODE; Node 24 or newer is needed"
NODE="$(cd "$(dirname "$NODE")" && pwd -P)/$(basename "$NODE")"   # a fixed path, not a shim that changes with the shell

LEGACY_LABEL="dev.desk-orb.relay"
LEGACY_PLIST="$HOME/Library/LaunchAgents/$LEGACY_LABEL.plist"
if [ -f "$LEGACY_PLIST" ] || launchctl print "$DOMAIN/$LEGACY_LABEL" >/dev/null 2>&1; then
  say_step "Removing the old launchd agent $LEGACY_LABEL"
  launchctl bootout "$DOMAIN/$LEGACY_LABEL" 2>/dev/null || true
  rm -f "$LEGACY_PLIST"
fi
move_dir() {   # old new: move a folder from before the rename unless the new one exists
  if [ -d "$1" ] && [ ! -e "$2" ]; then mkdir -p "$(dirname "$2")"; mv "$1" "$2"; printf '    moved %s to %s\n' "${1/#$HOME/~}" "${2/#$HOME/~}"; fi
}
[ -z "${OPENHOMEHUB_DATA:-}${DESK_ORB_DATA:-}" ] && move_dir "$HOME/Library/Application Support/desk-orb" "$DATA_DIR"
move_dir "$HOME/Library/Logs/desk-orb" "$LOG_DIR"
move_dir "$HOME/.config/desk-orb" "$HOME/.config/openhomehub"

say_step "Installing dependencies"
(cd "$RELAY_DIR" && npm ci --no-audit --no-fund --omit=dev >/dev/null)

say_step "Data directory: $DATA_DIR"
mkdir -p "$DATA_DIR" "$LOG_DIR"
chmod 700 "$DATA_DIR"
if [ ! -f "$DATA_DIR/config.json" ]; then
  cp "$RELAY_DIR/config.example.json" "$DATA_DIR/config.json"
  chmod 600 "$DATA_DIR/config.json"
  printf '    created %s (devices are added when you pair them; set your home location there)\n' "${DATA_DIR/#$HOME/~}/config.json"
fi
chmod 600 "$DATA_DIR/config.json"
OPENHOMEHUB_DATA="$DATA_DIR" "$NODE" --input-type=module -e "
  const { loadConfig } = await import('$RELAY_DIR/src/config.ts');
  const c = loadConfig();
  console.log('    agent: OpenCode (' + c.agent.command.join(' ') + ', MCP ' + c.agent.mcpScope + '), port ' + c.port);
  const { spawnSync } = await import('node:child_process');
  if (spawnSync(c.agent.command[0], ['--version'], { encoding: 'utf8' }).status !== 0)
    console.error('warning: ' + c.agent.command[0] + ' does not run here; install OpenCode (https://opencode.ai) or set agent.command');
" || fail "config.json is not valid (see the message above)"

say_step "Building the macOS speech helper (speechd, swiftc)"
OPENHOMEHUB_DATA="$DATA_DIR" "$NODE" --input-type=module -e "
  const { buildSpeechd } = await import('$RELAY_DIR/src/tts.ts');
  const bin = await buildSpeechd('$DATA_DIR/bin');
  console.log(bin ? '    ' + bin : '    not built (no swiftc: xcode-select --install); the relay uses say instead');
"

say_step "The voice: Qwen3-TTS (about 2 GB the first time; progress below)"
if NODE="$NODE" OPENHOMEHUB_DATA="$DATA_DIR" "$RELAY_DIR/scripts/install-qwen.sh"; then
  :
else
  printf 'warning: the Qwen voice is not installed (see the message above). The relay speaks with the macOS voices until
         scripts/install-qwen.sh runs through; it resumes where it stopped.
' >&2
fi

# A cloud voice needs its API key: from the environment of the relay, or (offered here) the login keychain. Never in
# config.json.
CLOUD="$(OPENHOMEHUB_DATA="$DATA_DIR" "$NODE" --input-type=module -e "
  const { loadConfig } = await import('$RELAY_DIR/src/config.ts');
  const e = loadConfig().tts.engine; if (e === 'elevenlabs' || e === 'fishaudio') console.log(e);
" 2>/dev/null || true)"
if [ -n "$CLOUD" ]; then
  SERVICE="openhomehub-$CLOUD"
  if security find-generic-password -s "$SERVICE" >/dev/null 2>&1; then
    printf '    %s API key: in the keychain (%s)\n' "$CLOUD" "$SERVICE"
  elif [ -t 0 ]; then
    printf '    tts.engine is %s: store its API key in the login keychain now? [y/N] ' "$CLOUD"
    read -r ANSWER
    if [ "$ANSWER" = "y" ] || [ "$ANSWER" = "Y" ]; then
      # -w last: security asks for the key itself, so it is neither echoed nor in the process list.
      security add-generic-password -a openhomehub -s "$SERVICE" -U -w || printf 'warning: the key was not stored\n' >&2
    fi
  else
    printf 'warning: tts.engine is %s but no API key is in the keychain (service %s); see README, Voice\n' "$CLOUD" "$SERVICE" >&2
  fi
fi

say_step "End-of-speech models (Silero VAD, Smart Turn)"
OPENHOMEHUB_DATA="$DATA_DIR" "$NODE" --input-type=module -e "
  const { downloadModels } = await import('$RELAY_DIR/src/turnmodels.ts');
  for (const line of await downloadModels('$DATA_DIR/models')) console.log('    ' + line);
" || printf 'warning: the models could not be downloaded; the relay uses its energy detector until this script runs again\n' >&2

[ -x /Applications/Hex.app/Contents/MacOS/hex ] || printf 'warning: Hex is not in /Applications; install it from https://github.com/anomalyco/hex or set stt.command\n' >&2

say_step "Writing $PLIST"
mkdir -p "$(dirname "$PLIST")"
xml() { printf '%s' "$1" | sed -e 's/&/\&amp;/g' -e 's/</\&lt;/g' -e 's/>/\&gt;/g'; }
cat > "$PLIST" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key><string>$LABEL</string>
  <key>ProgramArguments</key>
  <array>
    <string>$(xml "$NODE")</string>
    <string>$(xml "$RELAY_DIR/src/main.ts")</string>
  </array>
  <key>WorkingDirectory</key><string>$(xml "$RELAY_DIR")</string>
  <key>EnvironmentVariables</key>
  <dict>
    <key>OPENHOMEHUB_DATA</key><string>$(xml "$DATA_DIR")</string>
    <key>OPENHOMEHUB_LOG</key><string>$(xml "$LOG_DIR/relay.log")</string>
    <key>PATH</key><string>$(xml "$PATH")</string>
  </dict>
  <key>RunAtLoad</key><true/>
  <key>KeepAlive</key><true/>
  <key>ThrottleInterval</key><integer>10</integer>
  <key>ProcessType</key><string>Interactive</string>
  <key>StandardOutPath</key><string>$(xml "$LOG_DIR/relay.err.log")</string>
  <key>StandardErrorPath</key><string>$(xml "$LOG_DIR/relay.err.log")</string>
</dict>
</plist>
PLIST
plutil -lint "$PLIST" >/dev/null

say_step "Starting $LABEL"
launchctl bootout "$DOMAIN/$LABEL" 2>/dev/null || true
launchctl bootstrap "$DOMAIN" "$PLIST"
launchctl kickstart -k "$DOMAIN/$LABEL"
sleep 2
launchctl print "$DOMAIN/$LABEL" | grep -E '^\s*(state|pid) =' || true
# Devices from the installer find the relay by itself and pair (README "Pairing a device"). A self-built device's
# RELAY_URL: this Mac's LAN address, not its .local name. Any guest on the LAN can answer a multicast DNS query for
# <name>.local (no control of the Wi-Fi needed), and a device with a built-in token would hand it to whoever answers.
LAN_IP=$(ipconfig getifaddr en0 2>/dev/null || ipconfig getifaddr en1 2>/dev/null || true)
printf '\nLogs: %s\n' "$LOG_DIR/relay.log"
printf 'Pair a device: plug it in; once it shows a code, run  npm run pair -- <code> --name <name> --room <room>\n'
printf 'No mDNS on your network? Type %s into the device'"'"'s setup page.\n' "${LAN_IP:-<the IP address of this Mac>}"
printf 'A device you build with a token (secrets.h) needs RELAY_URL=ws://%s:<port>/ws; give this Mac a fixed address\n' "${LAN_IP:-<the IP address of this Mac>}"
printf '(a DHCP reservation in the router). Avoid ws://<name>.local: any device on the LAN can answer that name.\n'
