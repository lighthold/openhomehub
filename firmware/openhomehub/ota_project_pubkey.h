#pragma once
// The project's release signing key (public half), the same bytes as relay/src/projectkey.ts; written by
// tools/make_project_key.mjs. Only a generic image (build.sh GENERIC=1, the web installer's) trusts it, next to the
// owner's key it pinned at pairing (trust.cpp trust_project_key): release images from GitHub install on installer
// devices once their owner agreed on the relay (relay/src/updates.ts). All zero: no project key yet, none is trusted.
static const unsigned char OTA_PROJECT_PUBKEY[32] = {
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};
