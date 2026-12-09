// The project's release signing key (public half): what release.yml signs each board's app image with (the private
// half is the OTA_PROJECT_KEY secret of the GitHub repository; tools/make_project_key.mjs makes a pair). The relay
// checks a release image against it before it offers the update to anyone (updates.ts); the installer's generic images
// carry the same bytes in firmware/openhomehub/ota_project_pubkey.h and check it again themselves.
// Empty while no key has been made: the relay then does not look for releases.
export const PROJECT_OTA_PUBKEY = "0862f92c2a9afc8555ef5d57acd11d3ae4316efadeb2ac173735fbf96c41ce5d";
