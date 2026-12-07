#pragma once
// Example of secrets.h, the git-ignored file the firmware reads its secrets from. Do not put real values here.
// Normally you don't write secrets.h by hand: make_secrets.sh generates it from environment variables or the macOS
// Keychain, and build.sh writes a placeholder (no relay, no Home Assistant) when it is missing:
//   RELAY_URL=ws://<your-mac-ip>:8787/ws DEVICE_TOKEN=<token> ./make_secrets.sh
// To write it by hand instead: cp secrets.example.h secrets.h, then fill in your values.
#define RELAY_URL    "ws://relay.invalid:8787/ws" // your relay's WebSocket URL, ending in /ws (ws:// on the LAN, wss:// behind TLS)
#define DEVICE_TOKEN "REPLACE_ME"                 // one of deviceTokens in the relay's config.json
#define HA_URL       ""                           // optional: Home Assistant on your LAN, e.g. "http://192.0.2.10:8123"
#define HA_TOKEN     ""                           // optional: a Home Assistant long-lived access token
