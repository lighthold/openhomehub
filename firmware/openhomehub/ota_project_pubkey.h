#pragma once
// The project's release signing key (public half), the same bytes as relay/src/projectkey.ts; written by
// tools/make_project_key.mjs. Only a generic image (build.sh GENERIC=1, the web installer's) trusts it, next to the
// owner's key it pinned at pairing (trust.cpp trust_project_key): release images from GitHub install on installer
// devices once their owner agreed on the relay (relay/src/updates.ts). All zero: no project key yet, none is trusted.
static const unsigned char OTA_PROJECT_PUBKEY[32] = {
  0x08, 0x62, 0xf9, 0x2c, 0x2a, 0x9a, 0xfc, 0x85, 0x55, 0xef, 0x5d, 0x57, 0xac, 0xd1, 0x1d, 0x3a,
  0xe4, 0x31, 0x6e, 0xfa, 0xde, 0xb2, 0xac, 0x17, 0x37, 0x35, 0xfb, 0xf9, 0x6c, 0x41, 0xce, 0x5d
};
