#!/usr/bin/env bash
# Creates or updates the labels CONTRIBUTING.md, the issue forms and the checks use. Safe to run again.
#   .github/scripts/labels.sh lighthold/openhomehub
# Needs the GitHub CLI (gh), signed in with write access to the repository.
set -euo pipefail
repo="${1:?usage: .github/scripts/labels.sh <owner/repo>}"

while IFS='|' read -r name color description; do
  gh label create "$name" --repo "$repo" --color "$color" --description "$description" --force
done <<'LABELS'
bug|d73a4a|Something does not work as described
feature|a2eeef|A new feature or user interface change
docs|0075ca|Documentation
good first issue|7057ff|Small and well described; good for a first contribution
help wanted|008672|A maintainer would welcome a pull request
needs-design|fbca04|Waiting for design approval; do not start the implementation yet
needs-issue|e99695|A fix, chore or test pull request without a linked issue
needs-template|e99695|The title, template or issue form is not filled in yet
LABELS
