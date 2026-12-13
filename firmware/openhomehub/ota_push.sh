#!/bin/sh
# Sends one board's firmware image to the relay, which offers it to the devices of that board when they are idle.
#
#   [BOARD=orb|cube|orb-mini|cube-mini] ./ota_push.sh [image.bin]
#
# BOARD defaults to orb and the image to ../build/$BOARD/openhomehub.ino.bin (where build.sh puts it).
# The version sent is FW_RELEASE from config.h; raise it before building, or devices will not take the image. For an
# image you did not build (a release's openhomehub-<board>-<version>-app.bin), VERSION=<version> gives its version.
# The relay address is RELAY_URL from the environment or secrets.h, else the relay on this Mac (ws://127.0.0.1:8787/ws):
# ws://h:8787/ws uploads to http://h:8787/fw and wss://h/ws to https://h/fw. The upload is authorised with the relay's
# otaToken: OTA_TOKEN, else the Keychain item openhomehub-relay-ota (or desk-orb-relay-ota from before the rename).
# Before uploading, the script checks the image's board tag ("OPENHOMEHUB-BOARD:<board>;", ota.cpp) and signs the
# image for this board and version with your OTA key (~/.config/openhomehub/ota-signing.key from build.sh, or
# OPENHOMEHUB_OTA_KEY); devices refuse unsigned images. Signing needs Node 24.
# LEGACY_SIG=1 signs the way firmware 0.7 and older expect, for the single update that moves such a device to 0.8.
set -e

fail() { echo "$*" >&2; exit 1; }

here=$(cd "$(dirname "$0")" && pwd)
board=${BOARD:-orb}
case "$board" in
  orb | cube | orb-mini | cube-mini) ;;
  *) fail "BOARD must be one of orb, cube, orb-mini, cube-mini" ;;
esac
image=${1:-$here/../build/$board/openhomehub.ino.bin}
[ -f "$image" ] || fail "no image at $image; build it with BOARD=$board ../build.sh"

version=${VERSION:-$(sed -n 's/^#define FW_RELEASE "\([^"]*\)".*/\1/p' "$here/config.h")}
[ -n "$version" ] || fail "FW_RELEASE not found in config.h"
node -e '
  const [image, version] = process.argv.slice(1);
  if (!/^\d{1,9}(\.\d{1,9}){0,3}$/.test(version)) throw Error("VERSION must look like 0.9");
  if (!require("node:fs").readFileSync(image).includes(version + "\0")) throw Error("VERSION does not match the image. Check VERSION or rebuild.");
' -- "$image" "$version"

relay=${RELAY_URL:-$(sed -n 's/^#define RELAY_URL *"\([^"]*\)".*/\1/p' "$here/secrets.h" 2>/dev/null)}
case "$relay" in "" | *relay.invalid*) relay="ws://127.0.0.1:8787/ws" ;; esac
http_base=$(printf '%s' "$relay" | sed -n -e 's#^wss://\(.*\)/ws$#https://\1#p' -e 's#^ws://\(.*\)/ws$#http://\1#p')
[ -n "$http_base" ] || fail "RELAY_URL (environment or secrets.h) must look like ws://host:port/ws or wss://host/ws"

tags=$(LC_ALL=C grep -ao 'OPENHOMEHUB-BOARD:[a-z0-9-]*;' "$image" | sort -u | tr '\n' ' ')
[ "$tags" = "OPENHOMEHUB-BOARD:$board; " ] || fail "$image is not a $board build (found: ${tags:-no board tag})"

token=${OTA_TOKEN:-}
if [ -z "$token" ]; then
  token=$(security find-generic-password -s openhomehub-relay-ota -w 2>/dev/null ||
    security find-generic-password -s desk-orb-relay-ota -w 2>/dev/null || true)
fi
[ -n "$token" ] || fail "no OTA token: set OTA_TOKEN or store it in the Keychain as openhomehub-relay-ota"

legacy=""
if [ "${LEGACY_SIG:-0}" = 1 ]; then
  legacy="--legacy"
  echo "signing for firmware 0.7 and older (LEGACY_SIG=1)"
fi
signature=$(node "$here/../../relay/scripts/ota-sign.ts" sign $legacy "$image" "$board" "$version") || fail "signing $image failed"

echo "uploading $(basename "$image") for $board, version $version, $(wc -c < "$image" | tr -d ' ') bytes, signed"
# The token goes to curl on stdin, so it never shows in the process list.
printf 'header = "Authorization: Bearer %s"\n' "$token" |
  curl -sS --fail-with-body -K - -X POST \
    -H "x-fw-version: $version" -H "x-fw-sig: $signature" -H "content-type: application/octet-stream" \
    --data-binary "@$image" "$http_base/fw?board=$board"
echo
