#!/usr/bin/env bash
# Make a public copy of this repository with a fresh, one-commit history.
#
# The private repository's history keeps things that must not be published (earlier versions of files, author
# addresses), so the public repository starts from a clean snapshot of the current tree instead of a history rewrite.
#
#   tools/make-public-copy.sh <out-dir> <private-patterns-file>
#
# <out-dir>                must not exist; the copy is made there as a new git repository with one commit.
# <private-patterns-file>  required, kept OUTSIDE the repository: one grep -E pattern per line (case-insensitive) for
#                          things that must never appear (your name, email, street, city, network names, LAN
#                          addresses). Blank lines and lines starting with # are ignored. Every file is checked, binary
#                          files (images, models, fonts) through `strings`. Any match stops the script; it names the
#                          files, never the matched text.
#
# Needs gitleaks (brew install gitleaks): the copy is not made without a secret scan.
#
# It never pushes. After checking the copy, create the public GitHub repository and push it yourself:
#   cd <out-dir> && git remote add origin git@github.com:<you>/openhomehub.git && git push -u origin main
set -euo pipefail

usage="usage: tools/make-public-copy.sh <out-dir> <private-patterns-file>"
out="${1:?$usage}"
patterns="${2:?$usage (the private patterns file is required)}"
repo="$(git -C "$(dirname "${BASH_SOURCE[0]}")" rev-parse --show-toplevel)"

command -v gitleaks >/dev/null 2>&1 || { echo "gitleaks is required for the secret scan (brew install gitleaks)" >&2; exit 1; }
command -v strings >/dev/null 2>&1 || { echo "strings is required to check binary files (Xcode command line tools or binutils)" >&2; exit 1; }
[ -f "$patterns" ] || { echo "$patterns not found" >&2; exit 1; }
case "$(cd "$(dirname "$patterns")" && pwd -P)/" in
  "$(cd "$repo" && pwd -P)"/*) echo "keep the patterns file outside the repository" >&2; exit 1 ;;
esac
[ -e "$out" ] && { echo "$out exists; choose a new directory" >&2; exit 1; }
if [ -n "$(git -C "$repo" status --porcelain)" ]; then
  echo "the working tree has uncommitted changes; commit or remove them first" >&2; exit 1
fi

email="$(git -C "$repo" config user.email || true)"
name="$(git -C "$repo" config user.name || true)"
case "$email" in
  *@users.noreply.github.com) ;;
  *) echo "set this repository's user.email to your GitHub no-reply address first (GitHub > Settings > Emails)" >&2; exit 1 ;;
esac

# The patterns without blank and comment lines (an empty pattern would match everything).
pat="$(mktemp)"
trap 'rm -f "$pat"' EXIT
grep -v -E '^[[:space:]]*(#|$)' "$patterns" > "$pat" || true
[ -s "$pat" ] || { echo "$patterns has no patterns" >&2; exit 1; }

# Only tracked files of the current commit: nothing ignored (secrets.h, .dev.vars, build output) can slip in.
mkdir -p "$out"
git -C "$repo" archive --format=tar HEAD | tar -x -C "$out"

gitleaks dir --no-banner --redact -c "$out/.gitleaks.toml" "$out"

# Private patterns: text files with grep (UTF-8 names included), every file again through strings, which also reads
# text inside binary files (EXIF and PNG text chunks, model and font metadata). File names only, never the match.
hits="$(
  {
    grep -r -I -l -i -E -f "$pat" "$out" || true
    find "$out" -type f -print0 | while IFS= read -r -d '' f; do
      # grep -c reads to the end: with grep -q, strings would die of SIGPIPE and pipefail would hide the match
      n="$(strings -a "$f" 2>/dev/null | grep -c -i -E -f "$pat" || true)"
      if [ "${n:-0}" -gt 0 ]; then printf '%s\n' "$f"; fi
    done
  } | sed "s|^$out/||" | sort -u
)"
if [ -n "$hits" ]; then
  echo "private patterns found in these files (contents not shown); the copy in $out is left without a commit:" >&2
  printf '%s\n' "$hits" | sed 's/^/  /' >&2
  exit 1
fi

git -C "$out" init -q -b main
git -C "$out" add -A
git -C "$out" -c user.name="$name" -c user.email="$email" commit -q -m "OpenHomeHub"
echo "public copy ready: $out ($(git -C "$out" ls-files | wc -l | tr -d ' ') files, one commit by $name)"
