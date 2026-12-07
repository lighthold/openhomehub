#!/usr/bin/env bash
# Installs the Qwen3-TTS voice (the relay's default voice) into the data directory; scripts/install.sh runs it, and it
# can run on its own (again) at any time:
#   relay/scripts/install-qwen.sh            (OPENHOMEHUB_DATA moves the data directory, as for the relay)
# What it does:
#   1. creates <data dir>/qwen/venv with Python 3.12 (uv, which fetches that Python if needed; else python3.11 to 3.13)
#      and installs qwend/requirements.txt into it: every package pinned and checked against its SHA-256 (--require-hashes)
#   2. downloads the model(s) the config needs (tts.qwen.model, and the Base model when tts.qwen.clone is set) into
#      <data dir>/qwen/models/ from a pinned Hugging Face revision and checks each file's SHA-256 (src/qwenmodels.ts)
# Needs macOS 14 or newer on Apple Silicon (MLX) and about 2 GB (0.6B) or 3 GB (1.7B) of disk per model.
# Without it the relay speaks with the macOS voices.
set -euo pipefail

RELAY_DIR="$(cd "$(dirname "$0")/.." && pwd)"
DATA_DIR="${OPENHOMEHUB_DATA:-${DESK_ORB_DATA:-$HOME/Library/Application Support/openhomehub}}"
VENV="$DATA_DIR/qwen/venv"
REQS="$RELAY_DIR/qwend/requirements.txt"
NODE="${NODE:-$(command -v node)}"

step() { printf '==> %s\n' "$*"; }
fail() { printf 'error: %s\n' "$*" >&2; exit 1; }

[ "$(uname -m)" = "arm64" ] || fail "the Qwen voice needs Apple Silicon (MLX); the relay uses the macOS voices"
MACOS_MAJOR="$(sw_vers -productVersion | cut -d. -f1)"
[ "$MACOS_MAJOR" -ge 14 ] || fail "the Qwen voice needs macOS 14 or newer (MLX); the relay uses the macOS voices"

mkdir -p "$DATA_DIR/qwen"
chmod 700 "$DATA_DIR" "$DATA_DIR/qwen"
# The requirements change only with a new qwend/requirements.txt: a stamp of its hash skips the reinstall.
STAMP="$VENV/.requirements-sha256"
WANT="$(shasum -a 256 "$REQS" | cut -d' ' -f1)"
if [ -x "$VENV/bin/python" ] && [ "$(cat "$STAMP" 2>/dev/null)" = "$WANT" ]; then
  step "Qwen runtime: present ($VENV)"
else
  step "Qwen runtime: Python environment with mlx-audio (pinned, hash-checked)"
  rm -rf "$VENV"
  if command -v uv >/dev/null 2>&1; then
    uv venv --quiet --python 3.12 "$VENV"
    uv pip install --quiet --python "$VENV/bin/python" --require-hashes --no-deps -r "$REQS"
  else
    PY=""
    for p in python3.12 python3.13 python3.11 python3; do
      if command -v "$p" >/dev/null 2>&1 && "$p" -c 'import sys; sys.exit(0 if (3, 11) <= sys.version_info[:2] <= (3, 13) else 1)'; then PY="$p"; break; fi
    done
    [ -n "$PY" ] || fail "no Python 3.11 to 3.13 found: install uv (brew install uv) or python@3.12 (brew install python@3.12) and run this again"
    "$PY" -m venv "$VENV"
    "$VENV/bin/python" -m pip install --quiet --disable-pip-version-check --require-hashes --no-deps -r "$REQS"
  fi
  printf '%s\n' "$WANT" > "$STAMP"
fi
"$VENV/bin/python" -I -c 'import mlx.core, mlx_audio' || fail "the Qwen runtime does not import; remove $VENV and run this again"

step "Qwen model download (pinned revision, SHA-256 per file; about 2 GB for 0.6B, 3 GB for 1.7B)"
OPENHOMEHUB_DATA="$DATA_DIR" "$NODE" --input-type=module -e "
  const { loadConfig } = await import('$RELAY_DIR/src/config.ts');
  const q = await import('$RELAY_DIR/src/qwenmodels.ts');
  const { join } = await import('node:path');
  let c;
  try { c = loadConfig(); } catch { c = null; }   // no config yet: the default model
  const size = c?.tts.qwen.model ?? '0.6B', clone = !!c?.tts.qwen.clone.audio;
  const names = [q.qwenModelName(size, false), ...(clone ? [q.qwenModelName(size, true)] : [])];
  for (const name of names) {
    const m = q.QWEN_MODELS[name], dir = join(q.qwenDir('$DATA_DIR'), 'models', name);
    if (q.modelReady(dir, m)) { console.log('    ' + name + ': present'); continue; }
    console.log('    ' + name + ': ' + (q.modelBytes(m) / 1e9).toFixed(1) + ' GB from https://huggingface.co/' + m.repo + ' (' + m.revision.slice(0, 7) + ')');
    await q.downloadQwenModel(dir, m, line => console.log('      ' + line));
    console.log('    ' + name + ': verified');
  }
" || fail "the Qwen model could not be downloaded or checked (see above); run scripts/install-qwen.sh again to resume"
