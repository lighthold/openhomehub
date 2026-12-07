#!/usr/bin/env bash
# Trains a wake-word model for one name on this Mac (the relay runs this for every new bot).
#   tools/wakeword/train.sh --home <dir> --name Kira --lang de --out <dir> [--ipa "kˈiːʁa"] [--quick] [--fresh]
#   tools/wakeword/train.sh --home <dir> --setup        only build the environment
# <home> is the relay's <data dir>/wakeword. It holds the Python environment (venv/, about 2.5 GB), the pinned sources
# of microWakeWord and piper-sample-generator (src/), the voices (voices/, about 0.5 GB), the negative speech and its
# features (downloads/ and data/, about 2 GB) and one folder per trained name (runs/). Nothing of it goes into git.
# Needs: uv (https://docs.astral.sh/uv/, brew install uv) for Python 3.12, and espeak-ng (brew install espeak-ng) for
# the phonemes. Progress goes to stdout as one JSON line per step.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
HOME_DIR=""; SETUP_ONLY=0; ARGS=()
while [ $# -gt 0 ]; do
  case "$1" in
    --home) HOME_DIR="$2"; shift 2 ;;
    --setup) SETUP_ONLY=1; shift ;;
    *) ARGS+=("$1"); shift ;;
  esac
done
[ -n "$HOME_DIR" ] || { echo '{"error":"--home missing"}'; exit 2; }
mkdir -p "$HOME_DIR"
command -v uv >/dev/null || { echo '{"error":"uv is missing: brew install uv"}'; exit 3; }
command -v espeak-ng >/dev/null || { echo '{"error":"espeak-ng is missing: brew install espeak-ng"}'; exit 3; }

# Pinned sources (both read, never modified): microWakeWord's training code and piper-sample-generator's piper_train
# model classes, which the .pt voice generator needs.
MWW_REPO=https://github.com/OHF-Voice/micro-wake-word; MWW_REV=4665173cd35f1cff9a61e06fc427f124766c488e
PSG_REPO=https://github.com/rhasspy/piper-sample-generator; PSG_REV=2971426a55072f7d22fec416ca7800df8bd23207
src() {   # name repo rev
  local d="$HOME_DIR/src/$1"
  if [ "$(git -C "$d" rev-parse HEAD 2>/dev/null || true)" != "$3" ]; then
    rm -rf "$d"; git clone -q "$2" "$d"; git -C "$d" checkout -q "$3"
  fi
}
src micro-wake-word "$MWW_REPO" "$MWW_REV"
src piper-sample-generator "$PSG_REPO" "$PSG_REV"

REQ="$HERE/requirements.txt"
STAMP="$HOME_DIR/venv/.requirements"
if [ ! -x "$HOME_DIR/venv/bin/python" ] || ! cmp -s "$REQ" "$STAMP"; then
  echo '{"step":"python environment"}'
  uv venv -q --allow-existing --python 3.12 "$HOME_DIR/venv"
  uv pip install -q --python "$HOME_DIR/venv/bin/python" -r "$REQ"
  cp "$REQ" "$STAMP"
fi
[ "$SETUP_ONLY" = 1 ] && { echo '{"step":"setup done"}'; exit 0; }
# -P: the script's folder is not put first on sys.path by Python (train.py adds its own folder explicitly).
export PYTHONPATH="$HOME_DIR/src/micro-wake-word:$HOME_DIR/src/piper-sample-generator"
export TF_CPP_MIN_LOG_LEVEL=2 PYTHONWARNINGS=ignore
exec "$HOME_DIR/venv/bin/python" -P "$HERE/train.py" --home "$HOME_DIR" "${ARGS[@]}"
