#!/usr/bin/env bash
# Stops the OpenHomeHub relay's launchd user agent and removes it. The data directory (config.json, state, firmware) and
# the logs are kept; the script prints where they are.
set -euo pipefail
LABEL="dev.openhomehub.relay"
PLIST="$HOME/Library/LaunchAgents/$LABEL.plist"
launchctl bootout "gui/$(id -u)/$LABEL" 2>/dev/null && echo "stopped $LABEL" || echo "$LABEL was not running"
rm -f "$PLIST"
echo "removed $PLIST"
# The agent of an install from before the rename (Desk Orb), if one is left
OLD="dev.desk-orb.relay"
launchctl bootout "gui/$(id -u)/$OLD" 2>/dev/null && echo "stopped $OLD" || true
rm -f "$HOME/Library/LaunchAgents/$OLD.plist"
echo "kept: ${OPENHOMEHUB_DATA:-$HOME/Library/Application Support/openhomehub} and $HOME/Library/Logs/openhomehub (delete them by hand if you want)"
