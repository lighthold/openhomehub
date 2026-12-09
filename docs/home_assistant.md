# Lights and plugs by voice (Home Assistant)

Say "turn off the desk lamp", "Schalte das Licht im Wohnzimmer aus" or "is the kitchen light on?" and the device
asks your Home Assistant to do it, then says what Home Assistant answered ("Turned off the desk lamp"). Anything
Home Assistant can control works: Matter, Zigbee, Hue, HomeKit devices it has added, cloud integrations. You set it up
once on the relay, for every device (the way for devices from the web installer), or on each device built with it.

## How it works

1. The voice model calls the tool `home_control` with the request as one short sentence and its language (`de` or
   `en`). The relay offers this tool when `homeAssistant` is set in its `config.json`, or when the device's hello
   says `"home":true`, which it does once a Home Assistant URL and token are set on the device.
2. With `homeAssistant` set, the relay itself posts the sentence (`relay/src/homeassistant.ts`, the same request and
   answer as below) and nothing goes to the device. Otherwise it sends the device
   `{"home":{"id":3,"text":"turn off the desk lamp","lang":"en"}}`.
3. The device posts the sentence to Home Assistant's conversation API on your network:
   `POST <url>/api/conversation/process` with `{"text":..,"language":..}` and the header
   `Authorization: Bearer <token>`. This runs in its own task, so the conversation keeps going while it waits.
4. Home Assistant's built-in agent works out what is meant and switches the devices. The device sends back
   `{"t":"home","id":3,"ok":true,"type":"action_done","speech":"Turned off the desk lamp"}`, and the relay hands
   that answer to the agent, which says it in the language you spoke.

Either way Home Assistant is reached on the local network, so it needs no address on the internet (no Nabu Casa,
no tunnel, no open port). Set on the relay, the token stays in `config.json` on the Mac (mode 600) and never goes to
a device: a device from the web installer holds no Home Assistant token at all. Set on a device, it stays on that
device and the relay's Mac needs no access to Home Assistant. The relay never stores or logs the sentence or the
answer; its log line carries only success, the answer type, the error code and the time taken.

## What Home Assistant may switch

Only the entities exposed to Assist: **Settings > Voice assistants**, then the "exposed entities" count at the bottom
of the assistant's card. With "Expose new entities" on (the default), Home Assistant exposes new lights, switches,
fans, covers, climate devices, humidifiers, water heaters, vacuums, media players, scenes and to-do lists. Covers
include garage doors and gates. Locks, alarm panels and scripts stay unexposed until you add them yourself. Check
that list once: the device can do exactly what is in it, so take out a garage door you don't want switched by voice.

Names that work are the entity, device and area names and their aliases (the same page, an entity's settings >
Voice assistants > Aliases). The answers: `action_done` (it switched something), `query_answer` ("is the light on?"),
or `error` with `data.code` `no_valid_targets` (no exposed device of that name), `no_intent_match` (it did not
understand) or `failed_to_handle`. The assistant turns each into one spoken sentence.

## Setup

1. **Token:** in Home Assistant open your profile (bottom left) > **Security** > **Long-lived access tokens** >
   **Create token**, name it after the device, copy it. It is shown only once. Use an account that is not an
   administrator if you want to limit what the token can do beyond the exposed entities.
2. **Address:** Home Assistant's URL on your network, e.g. `http://192.0.2.20:8123`. Use the IP address
   (reserve it in your router); the device does not resolve `homeassistant.local`. `https://` works when Home
   Assistant has a certificate from a public CA; a self-signed one is refused.
3. **Put both on the relay** (every device, the installer's too): in `config.json`,
   `"homeAssistant": { "url": "http://192.0.2.20:8123", "token": "<token>" }`, then restart the relay
   ([`relay/README.md`](../relay/README.md#configuration)). The relay checks the URL and refuses a half-filled entry.
   **Or on one device**, which then asks Home Assistant itself while the relay's entry is empty:
   - When building: store them in the Keychain and regenerate `secrets.h`, then build and flash:
     ```sh
     security add-generic-password -a openhomehub -s openhomehub-ha-url -w http://192.0.2.20:8123
     security add-generic-password -a openhomehub -s openhomehub-ha-token -w '<token>'
     RELAY_URL=ws://<your-mac-ip>:8787/ws firmware/openhomehub/make_secrets.sh
     ```
     (`HA_URL=` and `HA_TOKEN=` in the environment work too.)
   - On a device that is already running, over USB serial: `HA http://192.0.2.20:8123 <token>`. It saves both and
     restarts. `HA?` shows the URL and whether a token is set (never the token), `HA off` switches it off,
     `HA default` goes back to what the image was built with.
4. Say "turn on the desk lamp". On the serial port a request shows as `[home] <id> -> 200 in 180 ms`.

## When it says it can't

- "The smart home isn't set up yet": no `homeAssistant` on the relay and no URL or token on the device (`HA?`).
- "needs to be set up again": Home Assistant answered 401: the token was deleted or mistyped.
- "isn't answering": the device could not reach the URL, or Home Assistant took longer than 8 s (the relay gives up
  after 12 s).
- "couldn't find that device": the name is not an exposed entity, alias or area (see above).

## Sources

- Home Assistant conversation API (request fields, response types, error codes):
  https://contributors.home-assistant.io/core/internals/conversation-api/
- Exposing entities to Assist: https://www.home-assistant.io/voice_control/voice_remote_expose_devices/
- Long-lived access tokens and the REST API: https://developers.home-assistant.io/docs/api/rest/
