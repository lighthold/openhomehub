# AirPlay 2 audio receiver: clean-room specification for OpenHomeHub

Status: draft 2, 2026-12-06. Research side of a two-party clean-room job. Draft 2 adds the Home app
(HomeKit) pairing flow in section 11 and updates sections 1–3, 7, 8 and the appendices to match.

This document says what an AirPlay 2 audio receiver must put on the wire and what it must do with what
it receives. It is written for an implementer who will not read any existing AirPlay implementation.
Everything here is either a protocol fact (constants, field names chosen by Apple, packet layouts,
crypto parameters, observed message sequences), a test vector generated for this document, or a
design decision for OpenHomeHub. All prose is original. No source code, identifiers, file layout or
comments of any implementation are reproduced.

Items marked **UNVERIFIED** are not confirmed by two independent sources or by a test. Each one says
what would confirm it. The implementer should treat them as the first thing to check on real
hardware, not as settled.

Conventions:

- "Sender" is the iPhone, iPad, Mac or Apple TV that plays. "Receiver" is our device.
- BE = big-endian, LE = little-endian. Byte offsets start at 0.
- bplist = Apple binary property list (section 2.9). "dict", "array", "string", "int", "real",
  "bool", "data" are bplist types.
- Hex dumps are lowercase with no separators unless spaced for reading.

Contents:

1. Discovery (mDNS)
2. Control channel (RTSP over TCP)
3. Pairing and channel encryption
4. Audio streams
5. Timing (PTP and the older NTP-style protocol)
6. Codecs
7. Volume, metadata, remote control, minimum subset
8. Integration plan for OpenHomeHub
9. Legal notes and clean-room procedure
10. Sources
11. HomeKit: adding the speaker to the Home app

Appendix A: test vectors. Appendix B: open questions (UNVERIFIED list).

---

## 1. Discovery (mDNS)

### 1.1 Services

The receiver announces two DNS-SD services on the local link, both pointing at the **same TCP port**
(the control port, section 2). Port 7000 is what Apple devices use. Any free port works because
senders read it from the SRV record. Use 7000 unless it is taken.

| Service | Instance name | Purpose |
|---|---|---|
| `_airplay._tcp` | Human-readable name, e.g. `OpenHomeHub` | The AirPlay 2 service. Its TXT record is what current senders read. |
| `_raop._tcp` | `<deviceid without colons, 12 uppercase hex>@<name>`, e.g. `AABBCCDDEEFF@OpenHomeHub` | Legacy RAOP name. Still read by senders to list audio targets; must be present and consistent. |

Both need A records for the host name (AAAA too if IPv6 is up). The instance names must stay stable
across reboots; the sender remembers receivers by `deviceid`/`pi`.

### 1.2 `_airplay._tcp` TXT record

Each entry is `key=value`. Keys are case-sensitive. Values below are what working third-party
receivers send; "ours" is the value OpenHomeHub should send.

| Key | Meaning | Ours |
|---|---|---|
| `acl` | Access control level. 0 = everyone on the network may play. After the Home app configures the speaker it is the `Access_Control_Level` from `POST /configure` (11.6). | `0` until configured |
| `deviceid` | Receiver ID in MAC address form, uppercase hex with colons. Use the Wi-Fi station MAC. Must equal the `deviceid` in `/info` and the RAOP instance prefix. | e.g. `AA:BB:CC:DD:EE:FF` |
| `features` | Feature bitmask, 64 bits, written as two hex numbers: `0x<low 32 bits>,0x<high 32 bits>`. See 1.4. | `0x405C4A00,0x1C340` |
| `fex` | The same 64-bit features value as 8 bytes little-endian, base64-encoded, trailing `=` padding removed. | `AEpcQEDDAQA` |
| `flags` | Status flags, hex. Bit 2 (0x4) = "audio cable attached" i.e. the output is usable. Full table in 1.4.1. | `0x4`; `0x404` once in a Home |
| `gid` | Group UUID. When not in a group, set it to the `pi` value. | = `pi` |
| `igl` | "Is group leader". | `0` |
| `gcgl` | "Group contains group leader". | `0` |
| `pgid` | Parent group UUID (optional; same as `gid` when ungrouped). | = `pi` |
| `pgcgl` | Parent group contains group leader (optional). | `0` |
| `model` | Model identifier. Must not be an Apple model string. | `OpenHomeHubOrb1,1` (cube: `OpenHomeHubCube1,1`; minis `OpenHomeHubOrb2,1` / `OpenHomeHubCube2,1`) |
| `manufacturer` | Optional free text. | `OpenHomeHub` |
| `protovers` | Protocol version. | `1.1` |
| `pi` | Public/persistent ID: a random UUID (lowercase, with dashes) generated once and stored in NVS. | e.g. `2e388006-13ba-4041-9a67-25dd4a43d536` |
| `psi` | Public "system" ID, also a UUID; senders use it to identify the pairing identity. Generate once, store, keep separate from `pi`. | UUID |
| `pk` | The receiver's long-term Ed25519 public key, 64 lowercase hex characters. Generated once, stored. Must never change: the Home app pins it at pairing time (11.9). | 64 hex |
| `pw` | Password required. Send `pw=true` only while the Home app has set a password (11.6). Omit otherwise. | omit |
| `srcvers` | AirPlay "source version" of the receiver. Gates features: buffered audio needs ≥ 354.54.6, PTP needs ≥ 366. | `366.0` |
| `vv` | Optional "vodka version". Third-party receivers send 2. | `2` |
| `osvers`, `fv`, `serialNumber`, `btaddr`, `rsf`, `hkid`, `hgid`, `hmid`, `gpn`, `tsid` | Optional; seen on Apple devices. Not needed. | omit |

Notes:

- TXT strings longer than 255 bytes are not allowed by DNS-SD; none of these come close.
- Change `gid`/`pgid`/`igl`/`gcgl` only if we ever implement being a group leader. We will not
  (section 7.4).
- After a TXT change, re-announce (the mDNS stack does this) so senders update.

### 1.3 `_raop._tcp` TXT record

| Key | Meaning | Ours |
|---|---|---|
| `cn` | Audio codecs supported for RAOP-style streams: 0 = PCM, 1 = ALAC, 2 = AAC, 3 = AAC-ELD. | `0,1,2` (UNVERIFIED whether listing 2 changes sender behaviour; `0,1` is also used by working receivers) |
| `da` | "Digest auth" / RFC 2617 support flag; working receivers send `true`. | `true` |
| `et` | Encryption types: 0 none, 1 RSA (legacy), 3 FairPlay, 4 MFi, 5 FairPlay SAPv2.5. | `0,1` (one ESP32 receiver sends `0,1,3,5`; either works per its reports) |
| `ft` | Features, same format and value as `features` above. | same as `features` |
| `sf` | Status flags, same value as `flags` (1.4.1). | `0x4` |
| `pw` | `true` while a Home password is set (11.6), else `false`. | `false` |
| `md` | Metadata types: 0 text, 1 artwork, 2 progress. | `0,1,2` |
| `am` | Model, same as `model`. | `OpenHomeHubOrb1,1` |
| `pk` | Same as `_airplay._tcp` `pk`. | 64 hex |
| `tp` | Transport for RAOP audio. | `UDP` |
| `vn` | RAOP version. | `65537` |
| `vs` | Source version, same as `srcvers`. | `366.0` |
| `vv` | Same as above. | `2` |
| `ov`, `fv`, `sr`, `ss`, `ch` | Optional (OS version, firmware, sample rate 44100, sample size 16, channels 2). | omit, or `sr=44100 ss=16 ch=2` |

### 1.4 Feature bits

The features value tells the sender which protocol paths to use. Bits that matter for an audio-only,
multi-room-capable receiver:

| Bit | Mask | Name / meaning | Set? |
|---|---|---|---|
| 9 | 0x200 | Audio receiver | **yes** |
| 11 | 0x800 | Audio redundant (sender may send redundant packets) | **yes** (all working receivers set it) |
| 14 | 0x4000 | FairPlay authentication ("Authentication_4") — makes the sender run `/fp-setup` | **yes**, see 1.5 |
| 15 | 0x8000 | Metadata: artwork | optional (phase 8) |
| 16 | 0x10000 | Metadata: progress | optional (phase 8) |
| 17 | 0x20000 | Metadata: DAAP/DMAP text (title, artist, album) | optional (phase 8) |
| 18 | 0x40000 | Audio format 1 | **yes** |
| 19 | 0x80000 | Audio format 2 | **yes** |
| 20 | 0x100000 | Audio format 3 | **yes** |
| 22 | 0x400000 | Undocumented; set on Apple's AirPort Express and by one working ESP32 receiver | **yes** (harmless; UNVERIFIED meaning) |
| 23 | 0x800000 | RSA authentication (legacy AirPort) | **no** — not supported for AirPlay 2 sessions |
| 26 | 0x4000000 | MFi authentication — sender sends `/auth-setup` and expects a signature from an Apple authentication chip | **no** |
| 27 | 0x8000000 | Legacy pairing | **no** |
| 30 | 0x40000000 | Unified advertiser info / RAOP on the same port as AirPlay | **yes** |
| 32 | 0x1_00000000 | Is CarPlay — disables volume control on the sender | **no** |
| 38 | 0x40_00000000 | Unified media control | **yes** |
| 40 | 0x100_00000000 | Buffered audio (stream type 103) | **yes** |
| 41 | 0x200_00000000 | PTP clock | **yes** |
| 43 | 0x800_00000000 | System pairing (`psi` identity) | no. Not needed for the Home app (section 11). |
| 46 | 0x4000_00000000 | HomeKit pairing and access control. Makes the Home app offer the speaker under Add Accessory (11.2). | **yes** |
| 47 | 0x8000_00000000 | Undocumented; needed for the receiver to appear correctly in the Home app context | **yes** |
| 48 | 0x10000_00000000 | Transient pairing (CoreUtils pairing) | **yes** |
| 50 | 0x40000_00000000 | Now-playing metadata as bplist via `POST /command` (replaces bit 17 when set) | no |
| 51 | 0x80000_00000000 | Unified pair-setup and MFi | no (see 1.5 alternative) |
| 58 | 0x4000000_00000000 | "Hangdog" remote control: the Home app's now-playing tile and controls. Reported to be honoured only for Apple models (11.10). | **no** |

**Recommended value:** bits 9, 11, 14, 18, 19, 20, 22, 30, 38, 40, 41, 46, 47, 48 =
`0x0001C340405C4A00`.

- `features=0x405C4A00,0x1C340`
- `fex=AEpcQEDDAQA`
- `/info` `features` int: 496155701824000 (decimal) = 0x1C340405C4A00.

Other values in use, for comparison (facts, from public sources):

| Receiver | Value | Difference to ours |
|---|---|---|
| shairport-sync (AirPlay 2 build) | 0x1C340401C4A00 | no bit 22 |
| ShairportQt PR #45 | 0x18340405C4A00 plus 15/16/17 | no bit 46; metadata bits added |
| Minimal set from Cozzi's notes | 0x8030040000A00 (bits 9, 11, 30, 40, 41, 51) | no FairPlay, uses bit 51 |

With metadata (phase 8): add bits 15, 16, 17 → `0x1C340405FCA00`, i.e. `features=0x405FCA00,0x1C340`.
Recompute `fex` from the final value.

### 1.4.1 Status flags (`flags`, `sf`, `/info` `statusFlags`)

One 32-bit value, sent in three places: TXT `flags` (hex), TXT `sf` (hex) and `/info` `statusFlags`
(int). Keep them equal. Re-announce mDNS when it changes.

| Bit | Mask | Meaning | Ours |
|---|---|---|---|
| 2 | 0x4 | Audio cable attached (output usable) | always 1 |
| 3 | 0x8 | PIN required: the sender posts `/pair-pin-start` and asks the user for a code | 0 (see 11.7) |
| 7 | 0x80 | Password required | 1 while a Home password is set (11.6) |
| 9 | 0x200 | One-time pairing required | 0 |
| 10 | 0x400 | Device was set up for HomeKit access control | 1 after `/configure` turns it on (11.6); 0 when not in a Home |
| 11 | 0x800 | Supports relay (senders connect to read now-playing) | 0 |
| 17 | 0x20000 | Receiver session is active | optional: 1 while an audio session plays (UNVERIFIED effect) |

Bits 0, 1, 4–6, 8, 12–16 and 18–19: 0.

Typical values: not in a Home `0x4`. In a Home `0x404` (a Sonos One sends the same value). In a Home
with a password `0x484`.

### 1.5 Is FairPlay required?

**Answer: in practice yes — the receiver must advertise bit 14 and answer `/fp-setup`. It does not
need FairPlay decryption.**

Evidence:

1. ShairportQt PR #45 (tested with a real iPhone in 2025) reports that an iPhone disconnects right
   after pairing unless bit 14 is advertised and `/fp-setup` is answered.
2. shairport-sync and airplay-esp32, the two most-used third-party AirPlay 2 receivers, both set bit
   14 and both answer `/fp-setup` with fixed reply messages (section 2.6). Neither performs any
   FairPlay cryptography. This works with current iOS and macOS according to their issue trackers.
3. In AirPlay 2 with HomeKit/transient pairing the audio key (`shk`, section 2.5.6) arrives inside the
   ChaCha20-encrypted control channel. FairPlay does not protect the audio. The `/fp-setup` exchange is
   a gate the sender insists on, not a key exchange we depend on.

Alternative, **UNVERIFIED**: Cozzi's notes say that bit 51 without bit 14 lets the sender skip the
authentication step "as of iOS 13.3". No source confirms this on iOS 17+ / macOS 14+. To test, build
a variant with `features=0x405C0A00,0x9C340` (fex `AApcQEDDCQA`) and see whether a current iPhone
plays. If it does, the `/fp-setup` tables (and their legal question, section 9) can be dropped.

### 1.6 Implementation notes for OpenHomeHub

- Use the ESP-IDF mDNS component (`espressif/mdns`, Apache-2.0, shipped with the Arduino core 3.3.13 as
  1.15.1, not linked today). Register both services on the same port, with the TXT records above.
- Host name: `orb-XXXXXX` (last 3 MAC bytes). Instance names: user-visible device name.
- mDNS uses multicast 224.0.0.251:5353 (and ff02::fb). On the P4 boards Wi-Fi runs on the C6 over
  esp-hosted with all traffic forwarded to the P4's lwIP (network split disabled). **UNVERIFIED**:
  that multicast frames reach the P4 lwIP through esp-hosted 2.13.1. Confirm in phase 1 by running
  `dns-sd -B _airplay._tcp` on a Mac and seeing the device, and `dns-sd -L "OpenHomeHub" _airplay._tcp`
  showing the TXT record.

---

## 2. Control channel (RTSP over TCP)

### 2.1 Transport and message format

- The sender opens a TCP connection to the advertised port. One connection = one session. It stays
  open for the whole session.
- Messages look like RTSP/1.0 (HTTP-like): a request line `METHOD URI RTSP/1.0`, CRLF-separated
  headers, an empty line, then `Content-Length` bytes of body. Some requests use a path as URI (e.g.
  `/info`), others an `rtsp://<ip>/<number>` URL. Treat the URI as opaque except for the paths listed
  below.
- Method names can be longer than common HTTP methods (e.g. `SETRATEANCHORTIME`, 17 characters).
  Accept at least 32 characters.
- Header names are case-insensitive. Bodies can be several hundred KB (artwork); accept at least 1 MB on
  the P4 and 256 KB on the minis, and discard larger ones without breaking the connection.
- The receiver answers every request with `RTSP/1.0 <code> <reason>`, copying the request's `CSeq`
  header, and adding `Server: AirTunes/366.0`. Include `Content-Length` (0 if no body) and
  `Content-Type` when there is a body.
- After transient pairing completes, every byte in both directions is encrypted (section 3.6). The
  RTSP text is the plaintext inside the encrypted frames.

Request headers seen from senders (informational; the receiver does not need to validate them):
`CSeq`, `X-Apple-ProtocolVersion: 1`, `User-Agent: AirPlay/<version>`, `X-Apple-HKP: 3` or `4`
(HomeKit pairing variant, 4 = transient), `X-Apple-Client-Name`, `X-Apple-Device-ID`,
`X-Apple-Session-ID`, `X-Apple-AbsoluteTime`, `X-Apple-PD`, `Content-Type`, `DACP-ID` and
`Active-Remote`. iOS 17 logs show `DACP-ID` and `Active-Remote` on AirPlay 2 pairing requests too;
ignore them. `X-Apple-HKP` values are listed in 11.4.

### 2.2 Status codes used

| Code | When |
|---|---|
| 200 OK | Success. |
| 400 Bad Request | Malformed body (e.g. `/info` qualifier not understood, bplist parse failure). |
| 451 | Malformed body on `/pair-add`, `/pair-remove`, `/pair-list` (11.5). Logical errors are sent as TLV errors with 200. |
| 453 Not Enough Bandwidth | Optional: refuse a second session while busy (we do not refuse; see 2.10). |
| 470 Connection Authorization Required | Pairing failed, or a request that needs an encrypted session (or an admin session, 11.8) arrives without one. |
| 500 Internal Server Error | Internal error. |
| 501 Not Implemented | Unknown method or path. Senders tolerate 501 on optional endpoints. |

### 2.3 Observed request order (current iPhone/Mac, buffered music playback)

| # | Request | Encrypted? | Body | Reply |
|---|---|---|---|---|
| 1 | `GET /info` | no | bplist `{qualifier: ["txtAirPlay"]}` | 200, bplist (2.4) |
| 2 | `POST /pair-verify` (state 1..4) | no | TLV8 | 200, TLV8 (3.5). Optional: iOS may try this first with a stored identity; see 3.5. |
| 3 | `POST /pair-setup` M1→M4 (transient) | no | TLV8 | 200, TLV8 (3.3). Encryption starts **after** the M4 reply is sent. |
| 4 | `POST /fp-setup` (message 1) | yes | binary, 16 bytes | 200, 142 bytes (2.6) |
| 5 | `POST /fp-setup` (message 2) | yes | binary, 164 bytes | 200, 32 bytes (2.6) |
| 6 | `SETUP rtsp://…` (session setup) | yes | bplist (2.5.2) | 200, bplist with `eventPort` |
| 7 | `GET /info` | yes | none | 200, bplist (same as 1) |
| 8 | `RECORD` | yes | none | 200 |
| 9 | `SETPEERS` / `SETPEERSX` | yes | bplist array of peer addresses | 200 |
| 10 | `POST /command` | yes | bplist | 200 |
| 11 | `GET_PARAMETER` / `SET_PARAMETER` (volume) | yes | text | 200 |
| 12 | `SETUP` (stream setup) | yes | bplist with `streams` (2.5.4) | 200, bplist with ports |
| 13 | `SETRATEANCHORTIME`, `FLUSHBUFFERED`, `SET_PARAMETER`, `POST /feedback` (every ~2 s) | yes | | 200 |
| 14 | `TEARDOWN` (stream), then `TEARDOWN` (session) or connection close | yes | bplist | 200 |

The order of 6–12 varies between senders and versions. The receiver must accept any of them in any
order after encryption is on, and must not require RECORD before the stream SETUP.

Realtime playback (stream type 96) uses the same sequence, with `FLUSH` and `RTP-Info` instead of
`SETRATEANCHORTIME`/`FLUSHBUFFERED`, and timing from the control port (section 4.2).

`OPTIONS` may appear at any time. Reply 200 with:

```
Public: ANNOUNCE, SETUP, RECORD, PAUSE, FLUSH, FLUSHBUFFERED, TEARDOWN, OPTIONS, POST, GET, PUT
```

### 2.4 `GET /info`

Request: either no body, or a bplist dict `{qualifier: ["txtAirPlay"]}` (the first, unencrypted
request). If a body is present but is not that form, reply 400.

Reply: 200, `Content-Type: application/x-apple-binary-plist`, a bplist dict:

| Key | Type | Value / meaning |
|---|---|---|
| `deviceID` | string | Same as TXT `deviceid`. |
| `features` | int | 64-bit feature value (0x1C340405C4A00). |
| `featuresEx` (optional) | string | Same as TXT `fex`. |
| `statusFlags` | int | Same value as TXT `flags` (1.4.1): 4, or 0x404 once in a Home. |
| `name` | string | Device name. The Home app may change it (`Device_Name`, 11.6). |
| `model` | string | Same as TXT `model`. |
| `manufacturer` | string (optional) | `OpenHomeHub` |
| `pi` | string | Same as TXT `pi`. |
| `psi` | string | Same as TXT `psi`. |
| `pk` | data (32 bytes) | Ed25519 public key (raw bytes, not hex). |
| `protocolVersion` | string | `1.1` |
| `sourceVersion` | string | `366.0` |
| `vv` | int | 2 |
| `initialVolume` | real | Current AirPlay volume in dB (−30.0 … 0.0, or −144.0 muted). |
| `volumeControlType` | int | 3 (value used by working receivers; UNVERIFIED meaning) |
| `senderAddress` | string | The sender's `ip:port` as seen on this connection. |
| `keepAliveLowPower` | bool (optional) | true |
| `keepAliveSendStatsAsBody` | bool | false |
| `canRecordScreenStream` | bool | false |
| `screenDemoMode` | bool | false |
| `receiverHDRCapability` | string (optional) | `4k60` is what Apple TVs send; omit. |
| `playbackCapabilities` | dict | `{supportsInterstitials: false, supportsFPSSecureStop: false, supportsUIForAudioOnlyContent: false}` |
| `supportedFormats` | dict | `{audioStream: 0x40000, bufferStream: <mask>}` — restricts what the sender will pick; see 4.4. |
| `audioLatencies` | array (optional) | e.g. `[{type: 100, audioType: "default", inputLatencyMicros: 0, outputLatencyMicros: <ours>}, {type: 102, …}]`. Tells the sender our output latency. UNVERIFIED whether senders compensate for it; we compensate locally anyway (5.5). |
| `txtAirPlay` | data | The `_airplay._tcp` TXT record encoded as DNS TXT rdata: for each entry one length byte then `key=value`. |

`bufferStream` for OpenHomeHub: `0x400000 | 0x800000 | 0x40000 | 0x100000 | 0x200000` (AAC-LC
44.1k and 48k, ALAC 44.1/16, 48/16, 48/24). Do not include 5.1/7.1 (bits 39, 40). Do not include
AAC-ELD or Opus (no decoder planned).

### 2.5 `SETUP`

There are two kinds of SETUP on the same session. Tell them apart by the body: if the bplist has a
`streams` key it is a stream setup; otherwise it is a session setup.

#### 2.5.1 Session setup request

bplist dict. Keys seen (all optional from the receiver's point of view except where noted):

| Key | Type | Meaning |
|---|---|---|
| `timingProtocol` | string | `PTP` (AirPlay 2 multi-room), `NTP` (older), or `None` (remote-control-only connection). |
| `timingPeerInfo` | dict | `{Addresses: [string…], ID: string, SupportsClockPortMatchingOverride: bool}` — the sender's PTP identity and addresses. |
| `timingPeerList` | array of dicts | Same shape; all clocks in the group. |
| `isRemoteControlOnly` | bool | true = this connection only carries remote control; no audio will follow. |
| `deviceID`, `macAddress` | string | Sender identity. |
| `sessionUUID` | string | Session ID. |
| `groupUUID` | string | Multi-room group UUID. |
| `groupContainsGroupLeader` | bool | |
| `isMultiSelectAirPlay` | bool | true when the user picked several speakers. |
| `model`, `name`, `osName`, `osVersion`, `osBuildVersion`, `sourceVersion` | string | Sender info (log it). |
| `senderSupportsRelay` | bool | |
| `ekey`, `eiv`, `et` | data, data, int | Legacy FairPlay-wrapped key material; ignore. |
| `statsCollectionEnabled`, `wantsDedicatedSocket`, `isScreenMirroringSession` | various | ignore |

#### 2.5.2 Session setup response

200, bplist dict:

| Key | Type | Value |
|---|---|---|
| `eventPort` | int | A TCP port the receiver is **already listening on**. The sender connects to it right away. If nothing accepts, the session stalls. |
| `timingPort` | int | 0 for PTP (PTP uses the fixed ports 319/320). For `NTP`, the UDP timing port (section 5.6). |
| `timingPeerInfo` | dict | `{Addresses: [our IPv4 (and IPv6 if up) as strings], ID: <our IPv4 string>}` (only when PTP). |

On `timingProtocol: PTP`, start (or keep) the PTP follower and add the sender's addresses from
`timingPeerInfo` and `timingPeerList` to the set of acceptable clocks.

#### 2.5.3 Event channel

The sender connects to `eventPort` over TCP. The connection is encrypted with the **Events** keys
(section 3.6) derived from the same pairing secret. It carries RTSP-formatted messages *from the
receiver to the sender* (remote control, section 7.3), and the sender's replies. If the receiver has
nothing to send, it just keeps the connection open and reads (and discards or logs) whatever arrives.
One event connection per session; close it when the session ends.

#### 2.5.4 Stream setup request

bplist `{streams: [ { … } ]}`, usually one entry:

| Key | Type | Meaning |
|---|---|---|
| `type` | int | 96 = realtime audio (UDP), 103 = buffered audio (TCP), 130 = remote-control data stream. |
| `audioFormat` | int | One bit from the audio format table (4.4) — the format the sender will use. |
| `ct` | int | Compression type. Sources disagree on values (1 = LPCM, 2 = ALAC, 4 = AAC, 8 = AAC-ELD, 32/64 = Opus per two sources; another says 3 = AAC). **Do not rely on `ct`.** Use `audioFormat` and, for buffered audio, the SSRC (4.3.3). |
| `spf` | int | Samples (frames) per packet: 352 for ALAC realtime, 1024 for AAC. |
| `sr` | int | Sample rate. |
| `shk` | data (32 bytes) | **The audio decryption key** (ChaCha20-Poly1305, section 4). |
| `controlPort` | int | The sender's UDP control port (realtime only). Send retransmit requests there. |
| `latencyMin`, `latencyMax` | int | In frames, realtime only (e.g. 11025 / 88200). |
| `audioMode` | string | `default` or `moviePlayback`. |
| `isMedia` | bool | |
| `supportsDynamicStreamID` | bool | |
| `streamConnectionID` | int | Sender's ID for this stream; echo it in logs. |
| `clientID`, `clientTypeUUID`, `seed` | various | For type 130 only (`seed` feeds the data-stream key, 3.6). |

#### 2.5.5 Stream setup response

200, bplist `{streams: [ { … } ]}`, one entry per requested stream, same order:

| Key | Type | Value |
|---|---|---|
| `type` | int | Echo the requested type. |
| `dataPort` | int | Type 96: our UDP port for audio packets. Type 103: our TCP port (listening) for the buffered stream. |
| `controlPort` | int | Type 96: our UDP control port. Type 103: 0 (or omit). |
| `audioBufferSize` | int | Type 103 only: bytes of compressed audio we can buffer. The sender will not send further ahead than this. Ours: 4 MiB on P4, 1 MiB on minis (8.1). |
| `streamID` | int | Optional; echo back if `supportsDynamicStreamID`. |

For `type: 130`: **UNVERIFIED** what a minimal receiver must return. We do not advertise features that
ask for it, so it should not arrive. If it does, reply 200 with `{streams: [{type: 130, dataPort:
<a listening TCP port that accepts and discards>}]}` and log it.

#### 2.5.6 What to keep from SETUP

Store per session: `shk`, `type`, `audioFormat`, `spf`, `sr`, sender `controlPort` and the sender
address, our allocated ports, `timingProtocol`, clock peer addresses, and `groupUUID`.

### 2.6 `POST /fp-setup` (FairPlay setup handshake)

Content-Type `application/octet-stream`. Two request/response pairs. All multi-byte integers BE.

**Message 1 request** (16 bytes):

| Offset | Size | Value |
|---|---|---|
| 0 | 4 | ASCII `FPLY` (46 50 4c 59) |
| 4 | 1 | 3 (major version) |
| 5 | 1 | 1 |
| 6 | 1 | 1 (sequence: message 1) |
| 7..13 | 7 | header/length fields (not needed) |
| 14 | 1 | **mode**, 0..3 |
| 15 | 1 | |

**Message 1 reply** (142 bytes): one of **four fixed byte strings**, selected by `mode`. Each starts
`46 50 4c 59 03 01 02 00 00 00 00 82 02 <mode>` followed by 128 bytes that differ per mode. These
strings are constants taken from Apple devices years ago. They are not derivable; the implementer must
receive them as a data file (see 9.3 for where they come from and the licence question). Reply with
`Content-Type: application/octet-stream`.

**Message 2 request** (164 bytes): starts `FPLY 03 01 03 …` (sequence byte at offset 6 = 3).

**Message 2 reply** (32 bytes): the fixed 12-byte header `46 50 4c 59 03 01 04 00 00 00 00 14`
followed by **the last 20 bytes of the message 2 request**, unchanged.

Any other sequence value: reply 400. Nothing from this exchange is used later.

### 2.7 `RECORD`

No body. Reply 200. Means "the session may start playing". Realtime: may carry `RTP-Info`. No action
needed beyond marking the session active.

### 2.8 Other requests

**`SETRATEANCHORTIME`** (buffered and PTP realtime). bplist dict:

| Key | Type | Meaning |
|---|---|---|
| `rate` | int | Bit 0: 1 = play, 0 = pause. Other bits: ignore. |
| `rtpTime` | int | Stream frame number (RTP timestamp) of the anchor. |
| `networkTimeSecs` | int | Anchor time, whole seconds, in the timeline named below. |
| `networkTimeFrac` | int | Anchor time, fraction of a second as a 64-bit binary fraction (value / 2^64 s). Nanoseconds = (frac × 10^9) >> 64. |
| `networkTimeTimelineID` | int | 64-bit PTP clock identity whose timeline the time refers to. |
| `networkTimeFlags` | int | ignore |

Meaning: "frame `rtpTime` of the stream must be at the speaker output when the clock
`networkTimeTimelineID` reads `networkTimeSecs + frac`". When `rate` is 0, pause: stop output at
once, keep the buffer, keep the anchor. A later message with rate 1 carries a new anchor; use it.
Some messages carry only `rate` (no time keys) — then keep the old anchor. Reply 200.

**`FLUSHBUFFERED`** (buffered). bplist dict:

| Key | Meaning |
|---|---|
| `flushFromSeq`, `flushFromTS` | Optional. If present, the flush is deferred: when playback reaches this sequence/timestamp, start dropping. |
| `flushUntilSeq`, `flushUntilTS` | Drop all packets before this sequence number / timestamp. |

Without `flushFrom*`: flush now — stop output, drop everything buffered with sequence < `flushUntilSeq`,
and wait for a new anchor. With `flushFrom*`: keep playing until `flushFromSeq`, then drop up to
`flushUntilSeq` and continue (used for skip-to-next-track while the next track is already buffered).
Observed quirk: HomePod OS 27-era senders may send a flush up to sequence 0; treat "until 0" as "drop
everything". Reply 200.

**`FLUSH`** (realtime). Header `RTP-Info: seq=<n>;rtptime=<t>`. Drop all queued packets before seq
`n`, stop output until new packets and timing arrive. Reply 200.

**`TEARDOWN`**. bplist body. If it contains `streams: [{type, streamID}]`, stop and free those streams
(close their sockets), keep the session. If the body is an empty dict or absent, end the session: stop
all streams, close the event connection, and expect the control connection to close. Reply 200.

**`SETPEERS`** (Content-Type `/peer-list-changed`) and **`SETPEERSX`**. Body: bplist array. For
`SETPEERS` it is an array of IP address strings — the multi-room group's members (PTP peers). For
`SETPEERSX` it is an array of dicts `{Addresses: [..], ID: string, …}`. Replace the PTP acceptable-peer
set with these addresses. Reply 200.

**`GET_PARAMETER`**. Body `text/parameters`, one parameter name per line. For `volume`, reply 200 with
body `volume: <current dB, e.g. -15.000000>\r\n`. Unknown names: reply 200 with empty body.

**`SET_PARAMETER`**. By `Content-Type`:

- `text/parameters`: lines `name: value`.
  - `volume: <dB>` — float, −30.0 … 0.0, or −144.0 for mute. Apply (7.1).
  - `progress: <start>/<current>/<end>` — three RTP timestamps (phase 8).
- `image/jpeg`, `image/png`, `image/none` — artwork (phase 8; `image/none` = clear).
- `application/x-dmap-tagged` — track metadata (7.2).
- Reply 200 for all, including types we ignore.

**`POST /feedback`**. Sent by the sender about every 2 s as a keep-alive. Body empty or bplist. Reply
200, empty body. Use it as a liveness signal: no request at all for 30 s on an active session → end
the session (timeout value is our choice).

**`POST /command`**. bplist. Examples: `{type: "updateMRSupportedCommands", …}`, and with bit 50 the
now-playing info. Reply 200 with empty body.

**`POST /audioMode`**. bplist `{audioMode: "default"}`. Reply 200.

**`PAUSE`** (rare in AirPlay 2): treat like rate 0. Reply 200.

**`POST /pair-pin-start`, `/pair-add`, `/pair-list`, `/pair-remove`, `/configure`**: the Home app and
access control. Specified in section 11 (build phase 10, 8.5). Until phase 10 is built, reply 501;
plain playback does not need them.

Any other method or path: reply 501.

### 2.9 Binary property list (bplist) essentials

The implementer needs a small reader and writer. Format facts (Apple published the format in
CoreFoundation's open-source release):

- Header: ASCII `bplist00` (8 bytes).
- Object table: each object starts with a marker byte; high nibble = type, low nibble = size or
  `0xF` meaning "an int object follows with the real count".
  - `0x08` false, `0x09` true.
  - `0x1n` int, 2^n bytes BE (n = 0..3; 8-byte ints are signed).
  - `0x2n` real, 2^n bytes BE (n = 2 float, 3 double).
  - `0x33` date (8-byte double, seconds since 2001-01-01).
  - `0x4n` data, n bytes.
  - `0x5n` ASCII string, n chars. `0x6n` UTF-16BE string, n code units.
  - `0x8n` UID, n+1 bytes (only inside keyed archives).
  - `0xAn` array of n object references. `0xDn` dict of n key refs followed by n value refs.
- Offset table: one offset per object, each `offsetIntSize` bytes BE.
- Trailer (last 32 bytes): 6 unused, 1 byte `offsetIntSize`, 1 byte `objectRefSize`, 8 bytes object
  count BE, 8 bytes top object index BE, 8 bytes offset table start BE.
- The writer may always use 1- or 2-byte refs and plain (non-deduplicated) objects.

The reader must reject reference cycles, out-of-range offsets and nesting deeper than e.g. 16, because
the input comes from the network.

### 2.10 Several senders

Only one audio session plays at a time. When a new connection completes `SETUP` while a session is
active, end the old one (close its sockets and connection) and accept the new one. This matches how
Apple speakers behave (the newest sender takes over). Remote-control-only connections
(`isRemoteControlOnly`) may exist alongside an audio session; keep them, they do not take over.

### 2.11 Endpoint summary

"Session" is the pairing state of the connection (11.8): **plain** (no pairing yet), **T** (encrypted
after transient pair-setup), **V** (encrypted after pair-verify with a stored controller), **U** (encrypted
after pair-verify with an unknown controller, 3.5), **V-admin** (V, and that controller has admin
permission).

| Method and path | Allowed on | Body in / out | Section | Phase |
|---|---|---|---|---|
| `GET /info` | any | bplist or none / bplist | 2.4 | 1 |
| `OPTIONS` | any | none / none | 2.3 | 2 |
| `POST /pair-setup` (transient) | plain | TLV8 / TLV8 | 3.3 | 2 |
| `POST /pair-setup` (normal, M1–M6) | plain | TLV8 / TLV8 | 3.4, 11.8 | 10 |
| `POST /pair-verify` | plain | TLV8 / TLV8 | 3.5 | 2 (accept), 10 (check) |
| `POST /pair-pin-start` | plain | none / none | 11.7 | 10, optional |
| `POST /fp-setup` | T, U, V | binary / binary | 2.6 | 2 |
| `SETUP`, `RECORD`, `SETRATEANCHORTIME`, `FLUSH`, `FLUSHBUFFERED`, `TEARDOWN`, `SETPEERS`, `SETPEERSX`, `GET_PARAMETER`, `SET_PARAMETER`, `POST /feedback`, `POST /command`, `POST /audioMode`, `PAUSE` | T, U, V (subject to `acl`, 11.8) | various | 2.5–2.8 | 3–8 |
| `POST /pair-add` | V-admin (setup window: T, 11.8) | TLV8 / TLV8 | 11.5 | 10 |
| `POST /pair-remove` | V-admin (setup window: T) | TLV8 / TLV8 | 11.5 | 10 |
| `POST /pair-list` | V-admin (setup window: T) | TLV8 / TLV8 | 11.5 | 10 |
| `POST /configure` | V-admin (setup window: T) | bplist / bplist | 11.6 | 10 |
| `POST /auth-setup` | — | — | not supported (MFi) | — |
| anything else | — | — | reply 501 | — |

A request on a connection whose session type is not allowed gets 470 and no state change.

---

## 3. Pairing and channel encryption

### 3.1 Overview

AirPlay 2 uses the HomeKit Accessory Protocol pairing messages over the RTSP connection:

- **Transient pair-setup** (what Control Centre / Music use for a speaker that is not in the Home
  app): SRP-6a with the fixed PIN `3939`, four messages, no long-term keys stored. Its result `K`
  keys the control channel.
- **Pair-verify**: X25519 + Ed25519, for controllers that have a stored pairing. A receiver that only
  supports transient pairing still has to answer it sensibly (3.5).
- **Normal pair-setup** (M1–M6 with long-term key exchange): used when adding the speaker to the Home
  app (section 11). Not required for plain playback. Messages in 3.4.
- **Pairing management** (`/pair-add`, `/pair-remove`, `/pair-list`) and `/configure`: Home app only
  (11.5, 11.6).

All pairing bodies are TLV8 with `Content-Type: application/octet-stream`. Requests: `POST
/pair-setup`, `POST /pair-verify`.

### 3.2 TLV8

Each item: 1 byte type, 1 byte length (0..255), then `length` bytes of value. A value longer than 255
bytes is split into consecutive items of the same type (255, 255, …, remainder); the reader joins
consecutive items with the same type. Two different items of the same type must be separated by a
`0xFF` separator item (length 0). Integer values (state, method, error, flags) are little-endian,
using the fewest bytes (1 byte for all values here).

| Type | Name | Format |
|---|---|---|
| 0x00 | Method | int |
| 0x01 | Identifier | UTF-8 string |
| 0x02 | Salt | 16 bytes |
| 0x03 | PublicKey | bytes (SRP: 384; X25519/Ed25519: 32) |
| 0x04 | Proof | 64 bytes |
| 0x05 | EncryptedData | bytes, ciphertext followed by 16-byte tag |
| 0x06 | State | int (1..6) |
| 0x07 | Error | int |
| 0x08 | RetryDelay | int, seconds |
| 0x09 | Certificate | bytes |
| 0x0A | Signature | 64 bytes |
| 0x0B | Permissions | int |
| 0x0C | FragmentData | bytes |
| 0x0D | FragmentLast | bytes |
| 0x13 | Flags | int (bitmask) |
| 0xFF | Separator | empty |

(One public write-up has these types shifted by one from 0x09 upward; the table above matches the
HomeKit specification and working implementations.)

Methods: 0 pair-setup, 1 pair-setup with MFi auth, 2 pair-verify, 3 add pairing, 4 remove pairing,
5 list pairings.

Errors: 1 unknown, 2 authentication (wrong proof or signature), 3 backoff, 4 max peers, 5 max tries,
6 unavailable, 7 busy.

Flags: bit 4 (value 0x10) = **transient** pairing. Bit 24 (value 0x01000000) = split pairing; it
arrives as a 4-byte little-endian value (`00 00 00 01`); ignore it. Read Flags as a little-endian
integer of 1–4 bytes. (Draft 1 said split was bit 0; that was wrong.)

Permissions (type 0x0B): 0x00 = regular controller, 0x01 = admin (may add, remove and list pairings).

Identifiers (type 0x01): the controller's pairing ID is a UTF-8 string of at most 36 bytes (a UUID in
practice). Ours is the `deviceid` string (3.5).

### 3.3 Transient pair-setup (SRP-6a)

#### Parameters

- Group: RFC 5054 3072-bit group. N = the 3072-bit prime from RFC 5054 Appendix A, **g = 5**.
  Byte length of N: 384.
- Hash H = SHA-512 (64-byte output).
- Username I = ASCII `Pair-Setup`. Password P = ASCII `3939`, or the Home password while one is set
  (11.6, UNVERIFIED for transient pairing).
- Salt s: 16 random bytes. Generate a salt whose first byte is non-zero (avoids a leading-zero
  ambiguity, see below).
- Receiver private value b: 32 random bytes (256 bits is the HomeKit convention; any size ≥ 256 bits
  works).

#### Computations (receiver side)

Notation: `PAD(x)` = x as BE bytes left-padded with zeros to 384 bytes. `BYTES(x)` = x as BE bytes
with no leading zeros. `||` = concatenation.

```
x  = H( s || H( I || ":" || P ) )            as integer (BE)
v  = g^x mod N
k  = H( BYTES(N) || PAD(g) )                 as integer
B  = ( k*v + g^b mod N ) mod N
-- receive A from the controller --
reject if A mod N == 0
u  = H( PAD(A) || PAD(B) )                   as integer
S  = ( A * v^u mod N )^b mod N
K  = H( BYTES(S) )                           64 bytes — the session secret
M1 = H( (H(BYTES(N)) XOR H(BYTES(g))) || H(I) || s || BYTES(A) || BYTES(B) || K )
M2 = H( BYTES(A) || M1 || K )
```

The details that matter for interoperability:

- In M1, `H(g)` hashes g as **one byte `05`**, not padded to 384 bytes. In `k`, g **is** padded to
  384 bytes. Mixing these up gives a wrong proof.
- In M1 and M2, A and B are hashed without padding (`BYTES`). In `u` they are padded.
- K hashes S without padding.
- ESP-IDF's protocomm SRP helper hashes g padded in M1, so its proof does not match Apple's. Do not
  use it; write the SRP steps on top of mbedTLS bignum (`mbedtls_mpi_exp_mod` uses the hardware MPI
  accelerator on ESP32-S3 and ESP32-P4).
- **UNVERIFIED**: behaviour when A, B or S happen to start with a zero byte (probability ~1/256 each).
  The formulas above (padding in `u`/`k`, none in `M1`/`M2`/`K`) match the srptools library (which
  pyatv uses to talk to Apple devices successfully). Confirm with a fuzz test against srptools with
  random a/b over 2000 runs, and on hardware by pairing 300+ times in a loop.

The test vector in Appendix A.1 was computed with these formulas and cross-checked with srptools
1.0.1; both give the same K, M1 and M2.

#### Messages

All four are `POST /pair-setup`, request body TLV8, reply 200 with TLV8.

| Msg | Direction | TLV items |
|---|---|---|
| M1 | sender → us | State=1, Method=0, Flags=0x10 (transient) |
| M2 | us → sender | State=2, Salt=s (16), PublicKey=PAD(B) (384, split over two items) |
| M3 | sender → us | State=3, PublicKey=A (384), Proof=M1 (64) |
| M4 | us → sender | State=4, Proof=M2 (64) |

Errors: if the received M1 proof does not match, reply M4 as `State=4, Error=2` and close the
connection after sending. If M1 arrives while a pairing is in progress on this connection, restart.

After sending the M4 reply **in plaintext**, switch the connection to encrypted mode (3.6) using K
(all 64 bytes) as input keying material. The very next byte the sender sends is an encrypted frame.

If M1 lacks the transient flag (no Flags item, or Flags without bit 4), the sender wants normal
pair-setup: the Home app adding the speaker. M1–M4 are the same as above, with these differences:

- Do **not** switch on encryption after M4. Wait for M5 (3.4).
- Before answering M1, apply the policy checks in 11.8 (already paired, busy, too many failures). A
  failed check is answered as `State=2, Error=<code>`.
- Until phase 10 is built, answer M3 of a normal pair-setup with `State=4, Error=2`.

### 3.4 Normal pair-setup M5/M6 (Home app)

After M4, a non-transient pairing continues with M5 (controller long-term identity) and M6 (accessory
long-term identity). Both are `POST /pair-setup`.

| Msg | Direction | TLV items |
|---|---|---|
| M5 | sender → us | State=5, EncryptedData = encrypt(sub-TLV{Identifier, PublicKey (32), Signature (64)}) |
| M6 | us → sender | State=6, EncryptedData = encrypt(sub-TLV{Identifier, PublicKey (32), Signature (64)}) |

Keys and nonces:

- Encryption key: HKDF-SHA512(ikm = K (64 bytes), salt = `Pair-Setup-Encrypt-Salt`, info =
  `Pair-Setup-Encrypt-Info`, 32 bytes). ChaCha20-Poly1305, no AAD.
- Nonces: 4 zero bytes followed by ASCII `PS-Msg05` (M5) or `PS-Msg06` (M6).
- EncryptedData = ciphertext followed by the 16-byte tag.

M5 handling, in this order:

1. Decrypt. Tag failure → `State=6, Error=2`.
2. Parse the sub-TLV. Identifier missing or longer than 36 bytes, PublicKey not 32 bytes, Signature
   not 64 bytes → `State=6, Error=1`.
3. `ctrlX = HKDF-SHA512(K, "Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info", 32)`.
   Verify the Ed25519 signature over `ctrlX || Identifier || PublicKey` with that PublicKey. Failure →
   `State=6, Error=2`, count a failed attempt (11.8).
4. Store the pairing {Identifier, PublicKey, Permissions = 0x01 admin} in NVS (11.9). Store full (16)
   → `State=6, Error=4`. NVS write error → `State=6, Error=1`. The write must finish before M6 is sent.

M6 generation:

1. `accX = HKDF-SHA512(K, "Pair-Setup-Accessory-Sign-Salt", "Pair-Setup-Accessory-Sign-Info", 32)`.
2. Sign `accX || deviceid (ASCII, as in TXT) || pk (32 raw bytes)` with our long-term Ed25519 key.
3. Sub-TLV: Identifier = `deviceid`, PublicKey = `pk`, Signature. Encrypt with nonce `PS-Msg06`.
4. Reply `State=6, EncryptedData`.

Encryption is **not** switched on after M6. The controller follows with pair-verify, on the same or a
new connection. Appendix A.7 has an M5/M6 pair built on the A.1 `K`.

### 3.5 Pair-verify

Messages are `POST /pair-verify`, TLV8 bodies.

| Msg | Direction | TLV items |
|---|---|---|
| M1 | sender → us | State=1, PublicKey=controller ephemeral X25519 public key (32) |
| M2 | us → sender | State=2, PublicKey=our ephemeral X25519 public key (32), EncryptedData (below) |
| M3 | sender → us | State=3, EncryptedData = encrypt(sub-TLV{Identifier=controller id, Signature}) |
| M4 | us → sender | State=4 (or State=4, Error=2 on failure) |

Our M2:

1. Generate an ephemeral X25519 key pair. `shared = X25519(our secret, controller public)`.
2. `sig = Ed25519-sign(long-term secret key, our eph. public || deviceid (ASCII, as in TXT) || controller eph. public)`.
3. Sub-TLV: `Identifier = deviceid`, `Signature = sig`.
4. Session key `SK = HKDF-SHA512(ikm = shared, salt = "Pair-Verify-Encrypt-Salt", info =
   "Pair-Verify-Encrypt-Info", 32 bytes)`.
5. `EncryptedData = ChaCha20-Poly1305(SK, nonce = 00000000 || "PV-Msg02", aad = none, sub-TLV)`
   (ciphertext then 16-byte tag).

M3: decrypt with SK and nonce `00000000 || "PV-Msg03"`. Tag failure → M4 with Error=2.

The controller's signature covers `controller eph. public || controller id || our eph. public`. It is
checked against the long-term Ed25519 key stored for that controller id (11.9). M3 handling:

| Controller id in M3 | Signature | Reply | Session afterwards (11.8) |
|---|---|---|---|
| stored | valid | `State=4` | **V** (or **V-admin** if its Permissions is 0x01) once encryption starts |
| stored | invalid | `State=4, Error=2` | plain; count nothing |
| not stored, `acl` = 0 | not checkable | `State=4` (what working receivers do) | plain; a later transient pair-setup is expected |
| not stored, `acl` ≥ 1 | not checkable | `State=4, Error=2` | plain |

Before phase 10 the store is empty, so every M3 falls in row 3. **UNVERIFIED** whether `State=4,
Error=2` for an unknown controller (the HAP answer) also works with `acl` = 0; it may make some
senders give up (Appendix B #3).

**When does encryption start after pair-verify?** Senders differ:

- iOS, for a receiver it has no Home pairing with, may run pair-verify (`X-Apple-HKP: 6`) and then,
  whatever the result, run transient pair-setup **in plaintext** (ShairportQt PR #45; a shairport-sync
  log in issue 1757 shows it stop after M2 and switch to transient).
- A controller with a real stored pairing encrypts right after M4, using keys derived from the
  pair-verify shared secret (owntone does this towards Apple TVs; airplay-esp32 and airplay2-receiver
  switch on encryption after pair-verify).

Rule that serves both: after a successful M4 (row 1 or row 3), derive the channel keys from the
pair-verify shared secret (3.6) and **arm** encryption, but decide on the first two bytes of the next
data the sender sends:

- byte 1 ≤ 0x04 → it is an encrypted frame (length ≤ 1024, little-endian). Switch on encryption with
  the pair-verify keys and process it.
- byte 1 ≥ 0x41 → it is plaintext RTSP (every method name starts with two uppercase ASCII letters, so
  as a length it would be ≥ 0x4100). Drop the armed keys and stay plain.
- anything else → close the connection.

This test is exact because an encrypted frame is never longer than 1024 bytes. A connection that
switches to encryption after row 3 (unknown controller) gets session type **U** (11.8): it may play
when `acl` = 0 and may not use admin endpoints.

### 3.6 Encrypted framing (control and event channels)

#### Keys

All keys are HKDF-SHA512 (RFC 5869), 32-byte output. Input keying material (IKM): the 64-byte `K`
from transient pair-setup, or the 32-byte X25519 shared secret from pair-verify (3.5). Same salts and
infos in both cases:

| Channel | Receiver **decrypts** with (info) | Receiver **encrypts** with (info) | Salt |
|---|---|---|---|
| Control (RTSP connection) | `Control-Write-Encryption-Key` | `Control-Read-Encryption-Key` | `Control-Salt` |
| Event (eventPort connection) | `Events-Read-Encryption-Key` | `Events-Write-Encryption-Key` | `Events-Salt` |
| Data stream type 130 (not used) | `DataStream-Input-Encryption-Key` (UNVERIFIED direction) | `DataStream-Output-Encryption-Key` | `DataStream-Salt` followed by the decimal `seed` from SETUP |

"Read"/"Write" in the info strings are from the sender's point of view on the control channel, and
from the receiver's point of view on the event channel. The table already resolves this; the
directions above match working receivers. Appendix A.2 has the four derived keys for the A.1 `K`;
Appendix A.8 has them for the A.5 pair-verify shared secret.

#### Frame format

The byte stream in each direction is a sequence of frames:

| Field | Size | Content |
|---|---|---|
| length | 2 | Plaintext length `n`, **little-endian**, 1 ≤ n ≤ 1024 |
| ciphertext | n | ChaCha20 (IETF, 96-bit nonce) encryption of the plaintext |
| tag | 16 | Poly1305 tag |

- AEAD: ChaCha20-Poly1305 per RFC 8439.
- AAD: the 2 length bytes.
- Nonce (12 bytes): 4 zero bytes followed by a 64-bit **little-endian** counter.
- Each direction of each channel has its own counter, starting at 0 for the first frame, +1 per frame.
- A message longer than 1024 bytes is split into several frames. Frame boundaries carry no meaning;
  the decrypted bytes form one continuous RTSP byte stream.
- Tag mismatch or length 0 / > 1024: close the connection (do not try to resync).

Appendix A.3 has two encrypted frames (counter 0 and 1) to test against.

---

## 4. Audio streams

### 4.1 Common: decryption

Both stream types encrypt each audio packet's payload with ChaCha20-Poly1305 (RFC 8439):

- Key: `shk` from the stream SETUP (32 bytes).
- Packet layout after the 12-byte header: `ciphertext || tag (16 bytes) || nonce tail (8 bytes)`.
  The last 8 bytes of the packet are the nonce tail; the 16 bytes before them are the tag.
- Nonce (12 bytes): 4 zero bytes followed by the 8-byte nonce tail, as transmitted.
- AAD: header bytes 4..11 (the 4-byte timestamp and the 4-byte SSRC), 8 bytes.
- Plaintext length = packet length − 12 − 16 − 8.

(One write-up draws the nonce before the tag. That is wrong; the tag comes first, the nonce last.)

Tag failure: drop the packet and count it. Do not end the session; a burst of failures (e.g. > 50
in a row) means the key is wrong — log loudly.

Appendix A.4 has a full encrypted packet.

### 4.2 Realtime stream (type 96, UDP)

Used for system audio on a Mac, video soundtracks, games, phone calls, apps that do not use the
buffered API, and older senders.

#### 4.2.1 Data packets (our `dataPort`)

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | 0x80 (RTP version 2) |
| 1 | 1 | Payload type 0x60 (96); 0xE0 when the marker bit is set (first packet after start/flush) |
| 2 | 2 | Sequence number, BE, wraps at 65536 |
| 4 | 4 | RTP timestamp, BE, in frames at the stream sample rate |
| 8 | 4 | SSRC |
| 12 | n | Encrypted payload, tag, nonce tail (4.1) |

- Payload: one ALAC frame of `spf` = 352 frames, 44.1 kHz, 16-bit, stereo (`audioFormat` 0x40000).
- Packets smaller than 12 + 16 + 8 + 1 bytes are invalid; drop them.
- Order packets by sequence number using serial-number arithmetic (signed 16-bit difference).
- The RTP timestamp increments by 352 per packet.

#### 4.2.2 Control packets (our `controlPort`, sender → us)

All start with byte 0 = 0x80 or 0x90 (bit 4 = 0x10 marks the first packet after start/flush) and
byte 1 = packet type.

**Time announce, type 0xD7 (215)**, 28 bytes, sent about once per second when `timingProtocol` is PTP:

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | 0x80 / 0x90 |
| 1 | 1 | 0xD7 |
| 2 | 2 | sequence |
| 4 | 4 | RTP frame that should be **at the output now** (BE) |
| 8 | 8 | PTP network time in nanoseconds (BE), in the timeline of the clock below |
| 16 | 4 | RTP frame of the packet being sent now (BE) |
| 20 | 8 | PTP clock identity of the timeline |

The difference between offset 16 and offset 4 is the sender's latency (77175 frames ≈ 1.75 s at
44.1 kHz in observed traffic). Anchor = (frame at offset 4, network time at offset 8). Use it the same
way as a `SETRATEANCHORTIME` anchor (5.5). **UNVERIFIED**: one implementation adds a further 11025
frames (250 ms) to the realtime latency; test by playing a click track to our device and a HomePod
together and measuring the offset (phase 6).

If no time announce arrives for 7 s while playing, treat the anchor as lost: stop output and wait
for the next one.

**Retransmitted audio, type 0xD6 (214)**: 4-byte header (`0x80 0xD6 <seq BE16>`) followed by a
complete original audio packet (12-byte RTP header + encrypted payload). Process the inner packet as if
it came on the data port.

**Legacy sync, type 0xD4 (212)**: NTP-timeline sync (5.6), only when `timingProtocol` is NTP.

#### 4.2.3 Retransmit requests (us → sender's `controlPort`)

When a sequence gap is detected and there is still time before the missing packets are due to play
(at least ~50 ms), send to the sender's address and the `controlPort` from SETUP:

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | 0x80 |
| 1 | 1 | 0xD5 (213) |
| 2 | 2 | our own request counter, BE |
| 4 | 2 | first missing sequence number, BE |
| 6 | 2 | number of missing packets, BE |

Send from our control socket (the sender replies to the source address). Re-request each missing
range at most 2–3 times, 30–50 ms apart; after that, play silence for the gap (ALAC frames are
independent, so the next packet decodes normally).

#### 4.2.4 Buffer

Keep at least `latencyMax` frames (≈ 2 s) of packets. With 352-frame packets that is ~250 packets of
≤ 1.5 KB (encrypted ALAC worst case ≈ 1420 bytes): 400 KB per stream. Store packets in PSRAM.

### 4.3 Buffered stream (type 103, TCP)

Used by Music, Podcasts, Spotify, YouTube Music and most media apps on iOS/macOS when the receiver
advertises bit 40. Required for multi-room with HomePods. The sender pushes audio well ahead of the
play time (up to `audioBufferSize`), so Wi-Fi hiccups do not cause dropouts.

#### 4.3.1 Connection

The sender connects to our `dataPort` (TCP). One connection per stream. The byte stream is a
sequence of length-prefixed packets. TCP is reliable, so there are no retransmits; flow control is TCP
back-pressure: when our buffer is full, stop reading the socket.

#### 4.3.2 Packet format

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | Total packet length **including these 2 bytes**, BE |
| 2 | 4 | Byte 2 = 0x80; the low 23 bits of this BE 32-bit word are the sequence number (mask 0x7FFFFF) |
| 6 | 4 | Timestamp (frame number), BE |
| 10 | 4 | SSRC — encodes the audio format (4.3.3) |
| 14 | n | Encrypted payload, tag, nonce tail (4.1) |

Note the 12-byte "RTP header" here is at offsets 2..13. The AAD is header bytes 4..11, i.e. packet
offsets 6..13 (timestamp + SSRC). Sequence numbers wrap at 2^23; compare them with modulo-2^23
arithmetic. Observed packet sizes ≤ 16 KB (4 KB typical); reject lengths < 2 + 12 + 24 or > 64 KB
by closing the stream.

#### 4.3.3 SSRC → format

The top byte of the SSRC is the bit index of the format in the audio format table (4.4):

| SSRC | Format |
|---|---|
| 0x00000000 | No audio / filler packet — skip, but its timestamp still counts |
| 0x12000000 | ALAC 44100/16/2 (bit 18) |
| 0x14000000 | ALAC 48000/16/2 (bit 20) |
| 0x15000000 | ALAC 48000/24/2 (bit 21) |
| 0x16000000 | AAC-LC 44100/2 (bit 22) |
| 0x17000000 | AAC-LC 48000/2 (bit 23) |
| 0x27000000 | AAC 5.1 (bit 39) — must not occur if not advertised |
| 0x28000000 | AAC 7.1 (bit 40) — must not occur if not advertised |

0x12/0x14 follow the pattern of the observed values (0x15, 0x16, 0x17, 0x27, 0x28) and are
**UNVERIFIED** as wire values; confirm by logging SSRCs during phase 4 tests with lossless music.

The format may change between packets (e.g. AAC to ALAC when the next track is lossless). Re-create
the decoder when the SSRC changes. The timestamp is in frames at the sample rate of the packet's
format.

#### 4.3.4 Payloads

- **AAC-LC**: one raw AAC access unit per packet (no ADTS header), 1024 frames. Configure the decoder
  with the AudioSpecificConfig for the format: 44.1 kHz stereo = `12 10`, 48 kHz stereo = `11 90`.
  (If a decoder only accepts ADTS, synthesise a 7-byte ADTS header per frame.)
- **ALAC**: one ALAC frame per packet. The decoder needs a "magic cookie" (ALACSpecificConfig, 24
  bytes, BE), which the sender does not send for AirPlay 2 — build it from the format:

| Field | Size | Value |
|---|---|---|
| frameLength | 4 | 352 (UNVERIFIED for buffered ALAC; it is 352 for realtime. Take it from `spf` in SETUP when present.) |
| compatibleVersion | 1 | 0 |
| bitDepth | 1 | 16 or 24 |
| pb | 1 | 40 |
| mb | 1 | 10 |
| kb | 1 | 14 |
| numChannels | 1 | 2 |
| maxRun | 2 | 255 |
| maxFrameBytes | 4 | 0 (unknown) |
| avgBitRate | 4 | 0 |
| sampleRate | 4 | 44100 or 48000 |

#### 4.3.5 Playback state

The buffered stream does not start playing on arrival. Packets are decrypted and buffered (decoded or
compressed — see 8.1) until `SETRATEANCHORTIME` with rate 1 gives an anchor. Then each frame plays at
its scheduled time (5.5). Pause = rate 0. Skip/seek = `FLUSHBUFFERED` + new anchor.

#### 4.3.6 Buffer size

`audioBufferSize` in the SETUP response bounds how far ahead the sender sends. Compressed AAC at
256 kbit/s is 32 KB/s; ALAC 48/24 stereo is up to ~250 KB/s. Our choice (section 8.1): P4 4 MiB,
minis 1 MiB, in PSRAM. Working receivers use between 512 KB and 8 MB; 512 KB is reported working on
ESP32.

### 4.4 Audio format bits (`audioFormat`, `supportedFormats`)

| Bit | Mask | Format | OpenHomeHub |
|---|---|---|---|
| 2–17 | 0x4–0x20000 | PCM at 8/16/24/32/44.1/48 kHz, 16/24 bit, mono/stereo | no |
| 18 | 0x40000 | ALAC 44100/16/2 | **yes** (realtime + buffered) |
| 19 | 0x80000 | ALAC 44100/24/2 | yes |
| 20 | 0x100000 | ALAC 48000/16/2 | yes |
| 21 | 0x200000 | ALAC 48000/24/2 | yes |
| 22 | 0x400000 | AAC-LC 44100/2 | **yes** |
| 23 | 0x800000 | AAC-LC 48000/2 | **yes** |
| 24–27, 31–32 | | AAC-ELD variants | no |
| 28–30 | | Opus 16k/24k/48k mono | no |
| 39 | 0x80_00000000 | AAC 5.1 | no |
| 40 | 0x100_00000000 | AAC 7.1 | no |

---

## 5. Timing

### 5.1 Goal

Each device in a multi-room group plays sample N of the stream at the same wall-clock instant. The
sender (or a HomePod/Apple TV it chose) is the PTP grandmaster. Every receiver follows that clock,
gets anchors "frame F plays at master time T", and converts master time to its own clock.

### 5.2 PTP messages we must understand

IEEE 1588-2008 (PTPv2) over UDP/IPv4. Event messages arrive on port **319**, general messages on
port **320**. The receiver must bind both ports (privileged ports are not an issue on lwIP).

Common 34-byte header (all fields BE):

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | High nibble transportSpecific (Apple sends 1), low nibble messageType |
| 1 | 1 | versionPTP (low nibble = 2) |
| 2 | 2 | messageLength |
| 4 | 1 | domainNumber (0) |
| 5 | 1 | reserved |
| 6 | 2 | flagField (bit 0x0200 of the word = twoStepFlag) |
| 8 | 8 | correctionField (ns × 2^16, signed) |
| 16 | 4 | reserved |
| 20 | 8 | clockIdentity of the sender port |
| 28 | 2 | portNumber |
| 30 | 2 | sequenceId |
| 32 | 1 | controlField |
| 33 | 1 | logMessageInterval (Sync: −3 = every 125 ms) |

Message types used:

| Type | Name | Port | Body after header |
|---|---|---|---|
| 0x0 | Sync | 319 | originTimestamp (10 bytes: 48-bit seconds, 32-bit ns), zero in two-step mode |
| 0x8 | Follow_Up | 320 | preciseOriginTimestamp (10 bytes), then TLVs |
| 0xB | Announce | 320 | originTimestamp, currentUtcOffset, grandmaster priority1, clockQuality, priority2, grandmasterIdentity (8), stepsRemoved, timeSource, then TLVs (path trace) |
| 0xC | Signaling | 320 | targetPortIdentity, TLVs |
| 0x1 / 0x9 | Delay_Req / Delay_Resp | 319 / 320 | not needed (see 5.3) |

Follow_Up TLVs seen: IEEE 802.1AS organisation extension (organisation ID 00-80-C2, sub-type 1,
cumulative rate offset etc.) and an Apple organisation extension (organisation ID 00-0D-93). Both
can be ignored.

### 5.3 Follower algorithm (passive, no Delay_Req)

Apple senders operate PTP with an 802.1AS-like profile. Third-party receivers that sync within a
millisecond of HomePods do **not** send Delay_Req; they treat network delay as constant and small
(Wi-Fi one-way latency is on the order of 1–5 ms with jitter; the minimum is what matters).

For each Sync/Follow_Up pair from the clock we follow (matched by sequenceId and clockIdentity):

1. `t_rx` = local monotonic time (ns) when the Sync datagram arrived. Take it as early as possible —
   in the receive task right after `recvfrom` returns, at high task priority (8.3).
2. `t_master` = preciseOriginTimestamp (s × 10^9 + ns) + correctionField / 2^16.
3. `sample = t_master − t_rx` (master time minus local time).
4. Filter: keep `offset` such that new samples that are **larger** than the current offset (packet
   arrived faster than before) are accepted at once, and **smaller** samples (packet delayed) lower
   the offset only slowly — at most 2.5 ms per update, and only after several consistent samples.
   This tracks the minimum-delay path, which is the best estimate of the true offset, and rejects
   delayed packets.
5. Also track drift: fit the offset over the last ~60 s (linear regression or a PI loop) to estimate
   the rate difference (ppm) between our clock and the master. Use it to extrapolate between Syncs.

Conversion: `master_time(t_local) = t_local + offset(t_local)`; `local_time(T_master) = T_master −
offset`.

Choice of clock to follow: the one whose clockIdentity equals the `networkTimeTimelineID` of the
current anchor (or the identity in the 0xD7 packet). Keep offsets for every clock that sends us
Syncs from an address in the peer set (SETUP `timingPeerInfo`/`timingPeerList`, `SETPEERS`). When the
group's master changes, a new timeline ID arrives with a new anchor; switch to that clock's offset.
Do not trust a newly seen clock until it has sent Syncs for at least 400 ms.

**UNVERIFIED**: whether Apple masters send Sync/Follow_Up as unicast to each peer address or as
multicast to 224.0.1.129. Third-party receivers receive them in both cases by binding 0.0.0.0:319/320
and joining 224.0.1.129. Confirm in phase 5 with `sudo tcpdump -ni en0 'udp port 319 or udp port 320'`
on a Mac while it plays to a HomePod and our device: look at the destination addresses. Join the
multicast group regardless; it costs nothing.

#### "Waking" a silent master

Some masters stop sending Sync to a receiver after a while (e.g. when paused). Observed technique of
a working receiver: send a unicast Announce to the master's port 320 advertising a priority1 slightly
better than the master's, then 150 ms later one slightly worse. The master reacts by resuming Sync.
**UNVERIFIED** whether this is needed with current senders; implement only if phase 5 shows Sync
stopping while a session is active (log the interval between Syncs).

### 5.4 Output timing on our side

To place a frame on the speaker at a given local time we need to know when a sample written to I2S
actually leaves the DAC:

- Use a fixed I2S DMA buffer size and record `esp_timer_get_time()` (or the cycle counter) in the
  I2S "sent" callback/event for each DMA buffer. That gives, for each buffer, the local time its first
  sample started playing.
- Add the codec/amplifier latency (ES8311 DAC path on P4; MAX98357A on minis — both are sub-ms,
  measure once with a scope or a microphone, phase 5) as a per-board constant.
- Result: for the next buffer to be filled, we know the local time T at which its first sample will be
  heard.

### 5.5 Anchor mapping and scheduling

Given an anchor `(rtpA, TA_master)` and a stream sample rate `sr`:

```
local time when frame F is heard = (TA_master − offset) + (F − rtpA) / sr      [seconds]
```

The play task, when filling the buffer that will be heard at local time T, needs frame:

```
F(T) = rtpA + (T − (TA_master − offset)) × sr
```

- If `F(T)` is before the first buffered frame: output silence (start not reached).
- If it is far after (more than one buffer behind): drop frames until in range.
- Start-up: at the first anchor, position the read pointer exactly at `F(T)` (fractional part goes into
  the resampler phase, 5.7).
- During playback, compute the error `e = (frame we are about to output) − F(T)` once per DMA buffer
  and feed it to the drift loop (5.7). Do not jump unless |e| > 20 ms; then re-seek.

### 5.6 Older NTP-style timing (optional)

When `timingProtocol` is `NTP` (older senders, AirPlay 1 style) the receiver must run the timing
exchange itself. OpenHomeHub does **not** implement this in the first version; we always reply to SETUP
with PTP when the sender offers PTP. If a sender insists on NTP, playback without multi-room accuracy
still works by anchoring to the 0xD4 packets with a crude offset. Facts for later:

- The receiver sends timing requests (type 0xD2) from its timing port to the sender's timing port
  every ~3 s; the sender replies with 0xD3.
- Both are 32 bytes: 8-byte header (`0x80 0xD2/0xD3 0x00 0x07 00 00 00 00`), then reference/origin,
  receive and transmit timestamps, each 8 bytes NTP format (32-bit seconds since 1900, 32-bit
  fraction). NTP epoch to Unix epoch: 0x83AA7E80 s (2208988800).
- Standard NTP offset/delay computation applies.
- Sync packets 0xD4 (20 bytes) on the control port: 4-byte header (extension bit 0x10 set on the first
  after RECORD/FLUSH), 4 bytes RTP timestamp "now minus latency", 8 bytes NTP time, 4 bytes RTP
  timestamp of the next packet.
- One major open-source receiver does not support AirPlay 2 with NTP timing at all; Apple senders
  that support AirPlay 2 use PTP when the receiver advertises bit 41.

### 5.7 Sample rate conversion and drift correction

Design decision: the output runs at one fixed rate, **48 kHz stereo**, the rate the board's codec path
already uses. The voice assistant path also ends at 48 kHz.

- Streams at 44.1 kHz need 44.1 → 48 kHz conversion; 48 kHz streams need 48 → 48 kHz.
- Use one asynchronous polyphase resampler (windowed-sinc, e.g. 32 phases × 16–24 taps, linear
  interpolation between phases, Q15/Q31 fixed point or float — the P4 and S3 both have single-precision
  FPU) whose ratio is **variable**: `ratio = sr_in / 48000 × (1 + ε)`.
- ε is the drift correction, set by a PI controller on the scheduling error `e` (5.5): proportional
  term on e, integral term for the steady-state clock difference (crystal tolerances are ±20–50 ppm
  per device; allow ±200 ppm range).
- The same resampler handles 48 → 48 kHz with ε near zero, so there is one code path.
- No sample dropping/duplication in steady state; no audible artefacts.
- Target: |e| < 1 ms steady state (sync with HomePods within the human echo threshold, ~5 ms for
  speakers in different spots; 1 ms gives margin). Measure in phase 5.

---

## 6. Codecs

### 6.1 What is needed

| Codec | Used for | Required? |
|---|---|---|
| ALAC 44.1/16 | Realtime stream (type 96): Mac system audio, video, games | yes (phase 6) |
| AAC-LC 44.1k / 48k stereo | Buffered stream (type 103): almost all music apps | **yes** (phase 4) |
| ALAC 48/16, 48/24, 44.1/24 | Buffered lossless (Apple Music lossless when supported) | yes (cheap once ALAC exists) |
| AAC-ELD, Opus, PCM | Not advertised | no |
| HE-AAC (SBR/PS) | Not used by AirPlay buffered streams (AAC-LC only) | no — disable if the decoder allows |

### 6.2 Decoder options

| Decoder | Licence | Flash (approx.) | RAM | Notes |
|---|---|---|---|---|
| Apple ALAC reference decoder (`macosforge/alac`, "ALACDecoder") | Apache-2.0 | 10–25 KB | < 20 KB + output buffer | Apple's own open-source code. Portable C++. Compatible with our Apache-2.0 project. |
| `esp_audio_codec` 2.6.x (Espressif, in esp-adf-libs) — ALAC | Espressif Modified MIT: may only be used with Espressif chips | ~10 KB (measured from the S3 archive; contains Apple's ALAC decoder) | small | Prebuilt static libs for esp32s3 and esp32p4. |
| `esp_audio_codec` — AAC-LC decoder | same | ~60–90 KB measured from the archive (LC only); SBR+PS adds ~44 KB if pulled in | ~51 KB heap for 48 kHz stereo; ~20 KB task stack | Espressif reports 6.75 % CPU on S3 at 48 kHz stereo. Prebuilt, tuned for Xtensa/RISC-V. |
| Helix AAC (fixed-point) | RealNetworks RPSL/RCSL (open but not OSI-compatible with GPL; usable with care) | ~50 KB | ~30 KB | The common Arduino wrapper for it is GPL-3 — do not use the wrapper. |
| Fraunhofer FDK-AAC | FDK licence (permissive-ish, patent clause, not OSI approved) | 200+ KB | needs PSRAM, ~50 KB stack | Too big for the minis. |
| FAAD2 | GPL-2 | | | **excluded** (GPL). |
| FFmpeg | LGPL/GPL | | | excluded (size, licence). |

AAC patents: AAC decoding is covered by a patent pool (Via LA, formerly Via Licensing). Many basic AAC
patents have expired, but not all. Espressif chips sold through Espressif may carry no pool licence.
For personal, non-commercial use the practical risk is low; for a commercial product it is a real
cost item (section 9). ALAC is royalty-free (Apple released it under Apache-2.0 in 2011).

### 6.3 Recommendation per chip

| Chip | ALAC | AAC-LC | Why |
|---|---|---|---|
| ESP32-P4 (orb, cube) | Apple ALAC reference decoder (Apache-2.0), compiled from source | `esp_audio_codec` AAC decoder (prebuilt), LC only | Flash is not tight (6 MB app, 64 % used). Apple's ALAC source has the cleanest licence; esp_audio_codec's AAC is optimised and Espressif-licensed for Espressif chips. |
| ESP32-S3 (minis) | `esp_audio_codec` ALAC or Apple ALAC — whichever links smaller (measure) | `esp_audio_codec` AAC decoder, LC only | ~660 KB free in the app partition. esp_audio_codec's AAC-LC is the smallest proven AAC decoder for Xtensa. |

As built (2026-12-06): ALAC is our own clean-room decoder (`engine/alac_decoder.cpp`, written from public format
descriptions, no Apple or FFmpeg source) on both chips and on the host; AAC-LC comes from `esp_audio_codec`. The host
tests use FFmpeg's libavcodec only to encode test streams and cross-check (THIRD_PARTY.md).

Integration notes:

- `esp_audio_codec` ships as a precompiled static library per chip. In the Arduino build it must be
  wrapped as a precompiled Arduino library (library.properties with `precompiled=true` and the `.a` under
  `src/esp32s3/` and `src/esp32p4/`), or linked through `build_opt.h`/extra flags. Confirm that its
  headers do not drag in esp-adf dependencies.
- Use the "simple decoder" or the raw AAC decoder API with the AudioSpecificConfig; avoid the HE-AAC
  path. **UNVERIFIED** whether the linker drops SBR/PS code when only LC is used; check the link map in
  phase 4 and phase 9.
- The `.a` archives are large (3.6–4.4 MB) because they contain every codec; only referenced objects
  are linked.

---

## 7. Volume, metadata, remote control, minimum subset

### 7.1 Volume

- The sender's slider (Control Centre, Music app, Mac menu bar) sends `SET_PARAMETER volume: <dB>`.
  Range −30.0 (slider minimum above zero) to 0.0 (maximum); −144.0 = mute (slider at zero).
- The sender reads it back with `GET_PARAMETER volume` and from `/info` `initialVolume`.
- With multi-room, the sender sends each speaker its own volume and a group master volume; each
  receiver only sees its own `volume`.
- Bit 32 (CarPlay) disables volume control; never set it.

OpenHomeHub design:

- **The device's own volume (10 steps, NVS key `vol10`, touch/button) stays the master volume.** It
  sets the codec/amplifier gain as today.
- **AirPlay volume is a stream gain** applied to AirPlay audio only, before mixing: gain_dB = AirPlay
  dB value (−30…0), mute at −144. Ramp gain changes over 20 ms to avoid clicks.
- Report the current AirPlay dB in `/info` and `GET_PARAMETER`. Persist the last AirPlay volume (NVS)
  so `initialVolume` is stable across reboots. Start new sessions at the stored value.
- **UNVERIFIED**: whether the receiver can push its own volume changes to the sender's slider in
  AirPlay 2 (AirPlay 1 used DACP; AirPlay 2 senders do not send DACP-ID). Not needed: the device's
  buttons control the master volume, which the sender does not need to know.

### 7.2 Metadata and artwork (optional, phase 8)

Only sent when bits 15/16/17 are advertised (or bit 50).

- `SET_PARAMETER` with `application/x-dmap-tagged`: DMAP items, each `4-byte ASCII code || 4-byte BE
  length || value`. The body is usually one `mlit` container holding: `minm` (title, UTF-8),
  `asar` (artist), `asal` (album), `asgn` (genre), `astm` (duration ms, int), `caps` (play state),
  `mper` (persistent ID, 8 bytes). Unknown codes: skip by length.
- `SET_PARAMETER` `image/jpeg` / `image/png`: cover art, often 600×600; `image/none` clears it. The orb's
  round LVGL display could show it (decode with the ESP JPEG decoder into PSRAM, scale to 240/360 px).
- `SET_PARAMETER` `text/parameters` `progress: start/current/end` (RTP timestamps; position = (current −
  start)/sr, duration = (end − start)/sr).

### 7.3 Remote control (optional)

The receiver can send media commands to the sender over the event connection (section 2.5.3). The
message is an RTSP-style request **from the receiver**, encrypted with the Events keys:

```
POST /command RTSP/1.0
CSeq: <n>
Content-Type: application/x-apple-binary-plist
Content-Length: <len>

<bplist>
```

bplist body:

| Key | Type | Value |
|---|---|---|
| `type` | string | `sendMediaRemoteCommand` |
| `modernMediaRemoteCommand` | string | Command number as decimal string (below) |
| `params` | dict | `kMRMediaRemoteOptionCommandID`: a fresh UUID string; `kMRMediaRemoteOptionIsRedirectingCommand`: true; `kMRMediaRemoteOptionSendOptionsNumber`: int; `kMRMediaRemoteOptionDestinationDeviceUIDs`: data (an NSKeyedArchiver archive of an array of device UID strings) |

Command numbers: 0 play, 1 pause, 2 toggle play/pause, 3 stop, 4 next track, 5 previous track,
6 shuffle, 7 repeat, 8 begin fast-forward, 9 end fast-forward, 10 begin rewind, 11 end rewind.

**UNVERIFIED**: the exact required set of `params` keys and the content of the keyed archive; one
working receiver builds a fixed archive. Phase 8 only (a "tap to pause music" gesture). Not needed for
playback. The sender replies with an RTSP response (expect 200).

Another message on the same channel: `{type: "updateInfo", value: <same dict as /info>}` — tells
the sender our capabilities changed. Not needed.

### 7.4 Minimum subset

**iPhone and Mac playback (Music app, Control Centre speaker picker):**

- mDNS: both services, TXT as in 1.2/1.3, features `0x405C4A00,0x1C340`.
- `GET /info` (plain and encrypted), `OPTIONS`.
- Transient pair-setup M1–M4, pair-verify M1–M4 (accept, no encryption change).
- Encrypted control channel.
- `/fp-setup` both messages.
- Session `SETUP` + event port listener.
- Stream `SETUP` for type 103 (buffered). Type 96 needed for Mac system audio and video apps.
- `RECORD`, `SETRATEANCHORTIME`, `FLUSHBUFFERED`, `FLUSH`, `TEARDOWN`, `SETPEERS`/`SETPEERSX`,
  `GET_PARAMETER`/`SET_PARAMETER` (volume; ignore the rest), `POST /feedback`, `POST /command`,
  `POST /audioMode`.
- AAC-LC decoder; ALAC decoder for realtime.
- PTP follower (even single-speaker buffered playback is scheduled against PTP time).

**Control Centre volume:** `SET_PARAMETER volume` + `GET_PARAMETER volume` + `initialVolume`, and no
bit 32.

**Multi-room with HomePods:** everything above, plus a PTP follower that follows the master named in
the anchors (often a HomePod or Apple TV, not the phone), handles `SETPEERS` and master changes, and
keeps |e| < 1 ms (5.7). We are never group leader: we do not advertise the bits that make us one,
and `igl=0`.

**Home app, room, Siri by room name (phase 10):** everything above, plus normal pair-setup M1–M6,
pair-verify against stored controllers, `/pair-add`, `/pair-remove`, `/pair-list`, `/configure`,
the status flags of 1.4.1 and the NVS store of 11.9. Section 11.

**Not needed:** MFi `/auth-setup`, AirPlay 1 RSA/ANNOUNCE/SDP, NTP timing, video/mirroring,
remote-control data stream (type 130), metadata, `_hap._tcp` (11.11).

---

## 8. Integration plan for OpenHomeHub

### 8.1 Memory budget

PSRAM (P4 32 MB, minis 8 MB):

| Item | P4 | Mini (S3) |
|---|---|---|
| Buffered compressed audio (`audioBufferSize`) | 4 MiB | 1 MiB (UNVERIFIED that senders behave with 1 MiB; 512 KB reported working) |
| Realtime packet buffer (~2 s ALAC) | 512 KB | 400 KB |
| Decoded PCM ring at 48 kHz stereo 16-bit (after resampler), 1 s | 192 KB | 192 KB |
| AAC decoder state | ~51 KB | ~51 KB |
| ALAC decoder state + output | ~40 KB | ~40 KB |
| Artwork (phase 8, optional) | 1 MB | skip |
| RTSP receive buffer | 1 MB max | 256 KB max |
| **Total** | ~6.8 MB | ~1.9 MB |

The minis already use PSRAM for the 1 MB speaker ring, camera frame buffers and ESP-SR models.
Measure free PSRAM (`heap_caps_get_free_size(MALLOC_CAP_SPIRAM)`) at idle on a mini before phase 4;
if < 3 MB free, use 512 KB `audioBufferSize`.

Internal RAM: keep AirPlay buffers out of it. Task stacks (below) ~60 KB total; put the stacks of
tasks that never touch flash in PSRAM if internal RAM is short (allowed by the current config, but
not for tasks that write NVS).

Flash (app partition):

| Item | Estimate |
|---|---|
| libsodium parts (X25519, Ed25519, ChaCha20-Poly1305; already in the core, not linked today) | ~100 KB (Ed25519 reference tables are the bulk) |
| mDNS component (not linked today) | 50–77 KB |
| AAC-LC decoder (esp_audio_codec) | 60–90 KB (UNVERIFIED until linked) |
| ALAC decoder | 10–25 KB |
| Our code: RTSP, bplist, TLV8, SRP (on mbedTLS), HKDF (mbedTLS), PTP, scheduler, resampler | 80–120 KB |
| fp-setup tables | < 1 KB |
| HomeKit management (section 11): normal pair-setup M5/M6, pairing store, `/configure`, flags | 8–15 KB |
| **Total** | **~380–455 KB** |

- P4: 4,083,248 B used of 6 MB → ~2.2 MB free. No issue.
- Minis: 3,207,024 B used of 0x3B0000 (3,866,624 B) → ~660 KB free → ~205–280 KB left after AirPlay.
  Tight but fits. If more room is needed, see 8.6.

NVS: the HomeKit store needs about 1.4 KB (11.9). Both partition tables have a 20 KB (`0x5000`) NVS
partition; it fits.

Crypto library choice:

- SHA-512, HMAC, HKDF, bignum (SRP): mbedTLS (already linked; hardware SHA and MPI on S3 and P4).
- ChaCha20-Poly1305, X25519, Ed25519: **libsodium** (in the Arduino core 3.3.13 as 1.0.21, ISC licence).
  mbedTLS in the core has ChaCha20/Poly1305 disabled and has no Ed25519.
- Alternative if libsodium's Ed25519 tables are too big for the minis: Monocypher (CC0 or BSD-2) with
  its optional Ed25519/SHA-512 module is smaller. **UNVERIFIED** size; measure only if needed.

### 8.2 Tasks, priorities, cores

Current firmware (for reference): lwIP TCP/IP task prio 18 core 0; `play_task` core 0 prio 5;
`mic_task` core 1 prio 4; ESP-SR wake word core 1 prio 5; TFLM wake core 0 prio 3; LVGL core 0 prio 4;
`loop()` relay pump. FreeRTOS tick 1 kHz.

Proposed AirPlay tasks:

| Task | Core | Prio | Stack | Work |
|---|---|---|---|---|
| PTP receive | 0 | 10 | 4 KB | Blocks on ports 319/320; timestamps Sync arrival; updates offset. Short, must run promptly for good timestamps. |
| Audio receive | 1 | 7 | 6 KB | Realtime: UDP data + control sockets, decrypt, reorder, retransmit requests. Buffered: reads the TCP stream into the compressed buffer, decrypts. |
| Decode + resample | 1 | 6 | 24 KB (AAC needs ~20 KB) | Takes packets due within the next ~200 ms, decodes, resamples into the AirPlay PCM ring (48 kHz). |
| RTSP + event | 1 | 3 | 12 KB | Control connection, event connection, pairing (SRP takes 100–500 ms of modexp; at low priority it does not disturb audio), mDNS callbacks. |
| `play_task` (existing) | 0 | 5 | 6 KB | Unchanged role: fills I2S DMA. New: pulls AirPlay PCM at the frame given by the scheduler (5.5) and mixes with assistant audio (8.4). Records DMA completion times (5.4). |

- The SRP step must finish within the sender's pairing timeout (several seconds). **UNVERIFIED**:
  actual time on S3/P4 for two 3072-bit modexps; measure in phase 2 (expected < 0.5 s with hardware
  MPI).
- AAC at 6.75 % of one S3 core and ALAC at less leaves room next to the wake word on core 1.
  **UNVERIFIED** with AEC enabled (8.4); measure CPU per core with FreeRTOS run-time stats in phase 7.

### 8.3 Networking (esp-hosted on P4, native Wi-Fi on S3)

- `WiFi.setSleep(false)` is already set — keep it. Modem sleep would add tens of ms of jitter to PTP
  and drop multicast.
- P4: all traffic is delivered from the C6 to the P4's lwIP (network split disabled), so UDP 319/320,
  the RTSP port, data/control ports and mDNS all terminate on the P4. **UNVERIFIED**: (a) multicast
  (224.0.0.251 for mDNS, 224.0.1.129 for PTP) passes the C6 and reaches the P4; (b) the extra SDIO/SPI
  hop adds jitter to Sync arrival times. Test (a) in phase 1, (b) in phase 5 by logging the spread of
  `t_master − t_rx` samples (expect a minimum floor with a tail; the filter keeps the floor).
- S3: lwIP UDP receive mailbox is 6 and TCP window 5760 in the precompiled core config. These cannot be
  changed without rebuilding the core libraries. Mitigations: dedicated receive tasks that drain sockets
  immediately; 6 slots is enough for PTP (8 Sync/s) and realtime audio (~125 packets/s) if the task runs
  promptly. The small TCP window limits buffered throughput to roughly window/RTT ≈ 5760 B / 5 ms ≈
  9 Mbit/s on a quiet LAN — enough for ALAC 48/24 (~2–3 Mbit/s) and far more than AAC.
- Ports: pick fixed ports to simplify firewall-free debugging: control 7000, event 7001 (or
  ephemeral), realtime data 6000, realtime control 6001, buffered data 7002. Any free port is
  allowed.
- IPv6: AirPlay works over IPv4 alone. Advertise only IPv4 addresses in `timingPeerInfo` unless IPv6 is
  enabled in the core's lwIP. **UNVERIFIED** whether iOS prefers IPv6 when the mDNS record has an AAAA
  entry; if pairing connects over IPv6 link-local, the code must handle IPv6 sockets.

### 8.4 Sharing the speaker with the voice assistant

Priority order: **alarm > voice assistant > AirPlay**.

| Event | Behaviour |
|---|---|
| Alarm fires | Mute AirPlay output (ramp 50 ms), keep receiving and decoding (stay in sync). After the alarm, ramp back over 300 ms. |
| Wake word / tap → LISTENING | Duck AirPlay to −25 dB within 100 ms (so the mic hears the user). Keep decoding. |
| THINKING | Stay ducked. |
| SPEAKING (assistant reply) | Mute AirPlay (or duck to −30 dB; product choice — default mute) and mix the reply at full level. |
| Back to IDLE | Ramp AirPlay back to full over 300 ms. |
| Long interaction (> 30 s) | Optionally send `pause` (command 1) over the event channel (7.3) and `play` afterwards. Off by default (UNVERIFIED command format). |

Keeping the decoder running while muted is important: the stream stays aligned to the anchor, so
music resumes in sync with the other speakers instead of from a stale position.

**Wake word during music**: the speaker will play loud music into its own microphone. Without echo
cancellation the wake word fails or false-triggers.

- Enable the ESP-SR AFE with AEC (today it runs with AEC off, input format "MM"/"M"). Feed AEC a
  **software reference**: the exact 48 kHz mix that `play_task` wrote to I2S, decimated to 16 kHz, time-
  aligned with the mic using the measured output latency (5.4). The AFE input format becomes mic(s) +
  reference ("MR" / "MMR").
- P4 option: the ES7210's MIC3 can carry a hardware loopback of the DAC output, but only in TDM mode,
  which the firmware does not use today. Use the software reference first.
- **UNVERIFIED**: CPU cost of AEC on S3 next to AAC decoding (Espressif's figures suggest AEC is the most
  expensive AFE stage). Measure in phase 7. If the minis cannot afford AEC, the wake word stays off while
  AirPlay is playing on the minis and tap-to-talk (which ducks the music, as above) is the way to talk to
  the assistant during music.

### 8.5 Build order (each phase ends with a test)

| Phase | Build | Test that must pass |
|---|---|---|
| 0 | bplist reader/writer, TLV8, HKDF, ChaCha frame codec, SRP, as host-side unit tests (run on the Mac) | All vectors in Appendix A reproduce byte-for-byte. bplist round-trip of the `/info` dict. |
| 1 | mDNS: both services, TXT records; RTSP listener answering `GET /info` (plain) | `dns-sd -B _airplay._tcp` and `dns-sd -B _raop._tcp` on a Mac list the device; `dns-sd -L` shows the TXT. The device appears in the iPhone Control Centre speaker list and in macOS Sound settings. |
| 2 | Transient pair-setup, pair-verify handling, encrypted control channel, encrypted `GET /info`, `/fp-setup`, OPTIONS | Selecting the device on an iPhone and a Mac gets past pairing: logs show encrypted `SETUP` arriving. Pairing succeeds 100/100 times in a loop (select/deselect). |
| 3 | Session SETUP, event port, stream SETUP (103), RECORD, TEARDOWN, FLUSHBUFFERED, SETRATEANCHORTIME parsing, feedback, SET/GET_PARAMETER | iPhone shows the device as "playing" and does not drop it for 5 min; logs show buffered packets arriving and anchors being parsed. |
| 4 | Buffered packet decrypt, SSRC format switch, AAC-LC + ALAC decode, resampler at a fixed ratio, playback **without** sync (start on first anchor, local clock) | Music from Apple Music (AAC) and a lossless track play cleanly for 30 min; pause/resume/skip work. Log of SSRCs confirms 4.3.3. |
| 5 | PTP follower, output timing (5.4), anchor scheduling (5.5), drift PI loop (5.7) | Play to a HomePod + our device together; record both with one microphone (or one with a wire tap); offset < 1 ms after 30 s, < 2 ms over 1 h. tcpdump settles the unicast/multicast question. |
| 6 | Realtime stream (type 96): UDP data/control, 0xD7 anchors, retransmit requests, ALAC | Mac "system audio" to our device + a HomePod; YouTube in Safari on iPhone; induced 5 % packet loss (Network Link Conditioner on the Mac) with no audible dropouts. |
| 7 | Volume (stream gain + persistence), ducking/muting with the assistant, AEC with software reference | Control Centre slider changes level and persists; wake word works with music at the default level ≥ 8/10 tries; CPU < 80 % per core. |
| 8 | Optional: metadata/artwork on the display, remote-control pause on long interactions | Title/artist/art shown on the orb; `pause` from the device pauses the iPhone. |
| 9 | Minis: size trim and RAM check | Mini build links with ≥ 100 KB app partition free; phases 1–7 tests pass on orb-mini and cube-mini. |
| 10 | HomeKit: normal pair-setup M5/M6, pairing store in NVS, pair-verify checks, `/pair-add`, `/pair-remove`, `/pair-list`, `/configure`, status flags, access levels, "Remove from Home" on the device (section 11) | Host tests reproduce Appendix A.7–A.9. iPhone test plan 11.15 passes T1–T12. |

### 8.6 What to disable or trim on the minis (in this order, only if needed)

1. Do not link HE-AAC/SBR/PS (check the map file).
2. Leave out metadata/artwork (phase 8).
3. Use the smaller ALAC option (6.3).
4. Remove the camera driver if the mini SKU does not use the camera for anything else.
5. Drop the coredump partition (64 KB) or the realtime stream (type 96; loses Mac system audio).

Measure with the link map (`firmware/build/<board>/openhomehub.ino.map`) after each step.

---

## 9. Legal notes

Not legal advice. Facts and risk assessment for the maintainers to decide on.

### 9.1 Licence table

| Source | Licence | How used here |
|---|---|---|
| Emanuele Cozzi, "AirPlay 2 Internals" notes | No licence stated (all rights reserved) | Read for protocol facts only. No text copied. |
| openairplay/airplay-spec ("Unofficial AirPlay Protocol Specification") | No licence file (all rights reserved) | Read for facts only. |
| lmcgartland/airplay2-rs `AIRPLAY_2_SPEC.md` | GPL-3.0 (repository) | Read for facts only; its TLV table found to be off by one. |
| mikebrady/shairport-sync | Per file; the core RTSP/player files are MIT-style (James Laird 2013, Mike Brady 2014–2026); bundled parts BSD-3/MIT | Facts; the fp-setup reply tables live in an MIT-licensed file (9.3). |
| mikebrady/nqptp | GPL-2.0 (commercial licence available) | Facts about PTP follower behaviour only. |
| openairplay/airplay2-receiver (Python) | No licence file (all rights reserved) | Facts only (Home app endpoints, `/configure` keys, status-flag use). |
| rbouteiller/airplay-esp32 | GPL-3.0 with an exception for Espressif binary components | Facts only (feature value, buffer sizes, `et` values). |
| Frank-Friemel/ShairportQt PR #45 | GPL-3.0 | Observed iOS behaviour only. |
| ejurgensen/pair_ap | MIT | Facts about pair-verify signature handling and pairing-management message shapes. |
| apple/HomeKitADK | Apache-2.0 | Pairing TLV types, SRP conventions, pairing record limits (16 pairings, 36-byte IDs) and add/remove/list rules (Apple's own code). |
| owntone/owntone-server | GPL-2.0 | Facts only: status-flag meanings and the PIN/password pairing flow as seen by a sender. |
| postlund/pyatv (docs and issues) | MIT | Facts only: `/pair-pin-start` and the on-screen PIN flow. |
| Apple ALAC (macosforge/alac) | Apache-2.0 | **May be used as a decoder** in our firmware. |
| espressif esp_audio_codec | Espressif Modified MIT (Espressif chips only) | **May be used** as AAC (and ALAC) decoder on ESP32-S3/P4. |
| libsodium | ISC | **May be used** (crypto). |
| mbedTLS | Apache-2.0 (or GPL-2.0+ dual) | Already used. |
| ESP-IDF mdns | Apache-2.0 | **May be used**. |
| srptools (Python) | MIT | Used only to cross-check the test vectors. |
| RFC 5054, 5869, 7748, 8032, 8439; IEEE 1588 / 802.1AS | Standards | Normative references. |

OpenHomeHub is Apache-2.0. Nothing in the planned firmware links GPL code. Using GPL projects as
reading material for protocol facts does not make our code a derivative work, as long as the facts
are re-expressed (this document) and the implementer writes the code from this document.

### 9.2 Interoperability law, Apple trademarks and MFi

- EU Software Directive 2009/24/EC Art. 6, implemented in Germany as §69e UrhG, allows
  decompilation and use of interface information for interoperability of an independently created
  program. Observing network traffic and reading third-party documentation is less than that and is
  generally lawful. Protocol facts (message formats, constants) are not protected by copyright as such.
- Apple's official route for AirPlay receivers is the MFi programme and the "Works with Apple AirPlay"
  certification, with Apple's SDK and an authentication coprocessor. OpenHomeHub is not certified and
  must not claim to be.
- Trademarks: "AirPlay", "HomePod", "Apple" are Apple trademarks. Do not use the AirPlay logo or badge,
  do not name the product or its features "AirPlay" in marketing or packaging. Describing compatibility
  in plain text ("plays audio from iPhone over AirPlay 2 (not certified by Apple)") is nominative use;
  for personal, non-commercial devices the risk is low. A commercial product should get legal advice.
- Apple could change senders to reject uncertified receivers (e.g. by enforcing FairPlay or MFi). That
  is a product risk, not a legal one.

### 9.3 The FairPlay fp-setup tables

The four 142-byte reply messages (2.6) are fixed data that originally came from captures of Apple
devices. They are not a cipher or key; answering with them does not decrypt anything (the audio key
arrives separately over the pairing-encrypted channel). Options:

1. **Use them from shairport-sync's MIT-licensed source as a data file**, keeping its copyright notice
   in our NOTICE file. MIT is compatible with Apache-2.0. This is how every known third-party receiver
   handles it. The implementer receives the tables as a data file from the maintainers; they do not need to read
   the source. Risk: Apple might argue the handshake is a technological protection measure (EU InfoSoc
   Directive Art. 6 / §95a UrhG). Counter-points: the measure protects nothing in this flow, and the
   use is for interoperability. Low risk for personal use; uncertain for commercial use.
2. **Test the bit-51 path** (1.5). If current iOS plays without `/fp-setup`, the tables are not needed.
3. Capture our own: not practical, because the replies travel inside the encrypted channel.

**Decision for the maintainers**: option 2 first (one test), option 1 if it fails.

### 9.4 Clean-room procedure

1. **Roles**: the spec writer (this agent) read public write-ups and implementations and wrote this
   document. The implementer never reads any AirPlay implementation (source or docs of shairport-sync,
   nqptp, airplay2-receiver, airplay-esp32, ShairportQt, airplay2-rs, pyatv, owntone, etc.).
2. **Implementer may read**: this SPEC.md; RFCs 5054, 5869, 7748, 8032, 8439; IEEE 1588-2008 and
   802.1AS; Apple's public descriptions of the binary plist format; DMAP/DAAP code lists; documentation
   of ESP-IDF, Arduino-ESP32, mbedTLS, libsodium, esp_audio_codec, ALAC; packet captures made with our
   own devices.
3. **Questions** go to the spec writer in writing. Answers are appended to this file (Appendix C,
   to be created) with a date, so the record shows what information crossed the wall.
4. **Data crossing the wall** that is not a protocol fact (only the fp-setup tables) is handed over as a
   separate file with its licence notice, decided by the maintainers.
5. **Record**: keep this document, its git history, and the Q&A log. Note in the commit message of the
   first implementation commit that it was written from this spec.
6. **Test vectors** in Appendix A were generated for this document by the spec writer with independent
   tools; they are facts, not code.

---

## 10. Sources

Read for this document (accessed 2026-11/12):

- Emanuele Cozzi, "AirPlay 2 Internals": https://emanuelecozzi.net/docs/airplay2/ — sections
  discovery, features, rtsp, audio, rtp (https://emanuelecozzi.net/docs/airplay2/features/,
  https://emanuelecozzi.net/docs/airplay2/rtsp, https://emanuelecozzi.net/docs/airplay2/audio,
  https://emanuelecozzi.net/docs/airplay2/rtp). Note: the site's TLS certificate was expired at access
  time.
- openairplay, "Unofficial AirPlay Protocol Specification": https://openairplay.github.io/airplay-spec/
  (features: https://openairplay.github.io/airplay-spec/features.html, status flags:
  https://openairplay.github.io/airplay-spec/status_flags.html, HomeKit pairing:
  https://openairplay.github.io/airplay-spec/pairing/hkp.html, auth-setup:
  https://openairplay.github.io/airplay-spec/audio/rtsp_requests/post_auth_setup.html)
- airplay2-rs, AIRPLAY_2_SPEC.md: https://github.com/lmcgartland/airplay2-rs/blob/master/AIRPLAY_2_SPEC.md
- shairport-sync: https://github.com/mikebrady/shairport-sync (including its AirPlay 2 notes,
  https://github.com/mikebrady/shairport-sync/blob/master/AIRPLAY2.md)
- nqptp: https://github.com/mikebrady/nqptp
- openairplay/airplay2-receiver: https://github.com/openairplay/airplay2-receiver
- airplay-esp32: https://github.com/rbouteiller/airplay-esp32
- ShairportQt PR #45: https://github.com/Frank-Friemel/ShairportQt/pull/45
- pair_ap: https://github.com/ejurgensen/pair_ap
- Apple HomeKit ADK: https://github.com/apple/HomeKitADK
- Apple ALAC: https://github.com/macosforge/alac
- esp_audio_codec: https://components.espressif.com/components/espressif/esp_audio_codec and
  https://github.com/espressif/esp-adf-libs/tree/master/esp_audio_codec (licence:
  https://raw.githubusercontent.com/espressif/esp-adf-libs/master/esp_audio_codec/LICENSE)
- ESP-IDF mdns: https://components.espressif.com/components/espressif/mdns
- libsodium: https://doc.libsodium.org/
- srptools: https://pypi.org/project/srptools/

HomeKit / Home app (section 11, accessed 2026-12-06):

- shairport-sync, adding to Home: https://github.com/mikebrady/shairport-sync/blob/master/ADDINGTOHOME.md ;
  release notes 4.1: https://github.com/mikebrady/shairport-sync/blob/master/RELEASENOTES.md ;
  source read for facts: `rtsp.c` (handlers for `/pair-add`, `/pair-remove`, `/pair-list`,
  `/configure`, `/pair-pin-start`) and `bonjour_strings.c`
- shairport-sync issues: 1246 (first Home adds), 1385 (stable identifier), 1541, 1612, 1666 (access
  setting), 1543 and 2182 (Not Playing, Controls not available), 1757 (log with `X-Apple-HKP: 6`
  pair-verify then transient), 1802 and 1869 (No Response), 1861 (Siri via HomePod mini):
  https://github.com/mikebrady/shairport-sync/issues/1246 , …/1385 , …/1541 , …/1543 , …/1612 ,
  …/1666 , …/1757 , …/1802 , …/1861 , …/1869 , …/2182
- openairplay/airplay2-receiver README and source (`ap2-receiver.py`, `ap2/pairing/hap.py`,
  `ap2/bitflags.py`): https://github.com/openairplay/airplay2-receiver
- airplay-esp32 RTSP pairing handlers: https://github.com/rbouteiller/airplay-esp32
- ShairportQt PR #45 (limits stated in the PR text): https://github.com/Frank-Friemel/ShairportQt/pull/45
- owntone AirPlay sender (`src/outputs/airplay.c`, status flags and pairing flow):
  https://github.com/owntone/owntone-server
- pair_ap (server-side pairing): https://github.com/ejurgensen/pair_ap
- Apple HomeKit ADK (`HAP/HAPPairing.h`, `HAPPairingPairings.c`, `HAPAccessoryServer.c`):
  https://github.com/apple/HomeKitADK
- openairplay spec, status flags and service discovery:
  https://openairplay.github.io/airplay-spec/status_flags.html ,
  https://openairplay.github.io/airplay-spec/service_discovery.html ,
  https://openairplay.github.io/airplay-spec/pairing/hkp.html
- pyatv protocol notes and the PIN issue: https://pyatv.dev/documentation/protocols/ ,
  https://github.com/postlund/pyatv/issues/2866 , https://github.com/postlund/pyatv/pull/2894
- Apple Support, "Use Siri to play music and podcasts" (speakers must be in the Home app):
  https://support.apple.com/en-us/105053
- Apple Support, HomePod guide, "Let other people play audio on HomePod" (Speakers & TV access
  options, Require Password): https://support.apple.com/en-my/guide/homepod/apdb68d3dec5/homepod
- Apple Support, "Add a smart home accessory to the Home app": https://support.apple.com/en-ie/HT204893
- Apple, AirPlay page (Siri plays to speakers added to Home): https://www.apple.com/airplay/
- Apple Platform Security, "Verifying accessories" (AirPlay and the authentication IC):
  https://support.apple.com/guide/security/verifying-accessories-sec70a4f377d/web
- Apple Developer, "Developing apps and accessories for the home" (HAP needs MFi):
  https://developer.apple.com/apple-home/
- Third-party how-tos for the Home add steps: https://www.macrumors.com/how-to/airplay-2-speakers-homekit/ ,
  https://support.bang-olufsen.com/hc/en-us/articles/4416255240593-How-do-I-add-AirPlay-speakers-to-the-Apple-Home-app

Standards:

- RFC 5054 (SRP for TLS, 3072-bit group): https://www.rfc-editor.org/rfc/rfc5054
- RFC 5869 (HKDF): https://www.rfc-editor.org/rfc/rfc5869
- RFC 7748 (X25519): https://www.rfc-editor.org/rfc/rfc7748
- RFC 8032 (Ed25519): https://www.rfc-editor.org/rfc/rfc8032
- RFC 8439 (ChaCha20-Poly1305): https://www.rfc-editor.org/rfc/rfc8439
- RFC 6762 / 6763 (mDNS, DNS-SD): https://www.rfc-editor.org/rfc/rfc6762, https://www.rfc-editor.org/rfc/rfc6763
- IEEE 1588-2008 (PTPv2) and IEEE 802.1AS (gPTP) — paywalled; the message layouts in 5.2 are from the
  standard.
- EU Directive 2009/24/EC (software): https://eur-lex.europa.eu/eli/dir/2009/24/oj ; §69e UrhG:
  https://www.gesetze-im-internet.de/urhg/__69e.html

Local firmware files read for section 8 (OpenHomeHub repo): `firmware/openhomehub/audio.cpp`, `audio.h`,
`net.cpp`, `net.h`, `openhomehub.ino`, `config.h`, board headers, `partitions_p4.csv`,
`partitions_s3.csv`, `build.sh`, the core 3.3.13 `sdkconfig` files, and the link maps of the orb and
orb-mini builds.

## 11. HomeKit: adding the speaker to the Home app

### 11.1 Goal and short answer

Goal: the owner adds the device in the Home app on an iPhone as an AirPlay speaker, gives it a name and
a room, and then plays to it by room name with Siri ("play jazz in the office") and from Home
automations.

**Short answer: this works without MFi hardware and without FairPlay cryptography.** Two
independent receivers without an Apple authentication chip are added to the Home app by users today:
shairport-sync (since version 4.1) and openairplay/airplay2-receiver. Both do it over the AirPlay
control port alone. Neither advertises `_hap._tcp`. Sources: shairport-sync `ADDINGTOHOME.md`,
`AIRPLAY2.md` ("can be added to the Home app") and release notes 4.1; airplay2-receiver README
("HomeKit non-transient pairing"); shairport-sync issue 2182 (2026, table row "addable to Home ✅").

What such a receiver does **not** get (reported for shairport-sync from 2022 to 2026, and for
airplay2-receiver in shairport-sync issue 1543):

- The Home tile often shows "Not Playing" while it plays, and the detail view can say "Controls not
  available" (issues 1543, 1541, 2182).
- Some setups show "No Response" (issues 1802, 1869). One reported cause is a broken IPv6 mDNS setup
  on the host; **UNVERIFIED** for us.
- A third-party analysis (issue 2182) says the now-playing tile and its controls are gated on the
  receiver being classed as an Apple HomePod or Apple TV (by its `model` string, plus feature bit 58).
  Faking an Apple model made the iPhone hide the device. **UNVERIFIED**; we do not try it (9.2).

HomeKit and Matter: this section is only about how Apple's Home app manages an **AirPlay** speaker.
Matter is a different protocol. It is handled by a separate task and document. Nothing here depends on
Matter, and the two must not share keys or NVS keys.

### 11.2 What the Home app does

Sequence as far as public sources show. Steps 3–5 are **UNVERIFIED** in their order and in which
connection carries them; the receiver must accept them in any order (11.8).

1. **Discovery.** The Home app browses `_airplay._tcp`. It lists a speaker under Add Accessory → "More
   options…" (older iOS: "I Don't Have a Code or Cannot Scan") when the speaker advertises feature bit
   46 and is not yet in a Home. Status flag bit 10 set is reported to hide it from that list
   (airplay2-receiver comment; **UNVERIFIED**). Some users had to play to the speaker once before it
   appeared (shairport-sync issue 1541).
2. **Pair-setup M1–M6** (normal, no transient flag), SRP password `3939`. The user is not asked for a
   code (ADDINGTOHOME.md; MacRumors and Bang & Olufsen guides). The iPhone's controller identity is
   stored as admin.
3. **Pair-verify** with the new long-term keys; the connection becomes encrypted (3.5).
4. **`POST /configure`** with the access settings of the Home. The speaker stores them, sets status
   flag bit 10 and re-announces mDNS (11.6).
5. **`POST /pair-add`** for the Home's other controllers: other devices of the owner, other members,
   home hubs (HomePod, Apple TV). Possibly `/pair-list`. A shairport-sync log shows a `pair-add` on a
   "remote control" connection right before the client closed it (issue 1612).
6. The Home app asks the user for a **name and a room**. Both live in the user's Home data in iCloud,
   not on the speaker. The speaker only learns `Device_Name` (11.6).
7. **Later.** Home hubs and iPhones open pair-verify sessions (`X-Apple-HKP: 6`) and often
   remote-control-only sessions (`isRemoteControlOnly`, 2.5.1) to watch the speaker. Senders with
   access play as usual.

Common failure (shairport-sync issues 1541, 1612, 1666): adding fails unless the Home setting
"Speakers & TV" access is "Anyone On the Same Network" with "Require Password" off. Shairport-sync
does not enforce access levels or passwords, so the other settings cannot work there. This spec
implements them (11.8), but the first test (11.15) uses that setting.

### 11.3 mDNS before and after

| Key | Not in a Home | In a Home |
|---|---|---|
| `acl` | `0` | `Access_Control_Level` from `/configure` |
| `flags`, `sf`, `/info` `statusFlags` | `0x4` | `0x404`; `0x484` with a password (1.4.1) |
| `pw` (`_airplay._tcp` and `_raop._tcp`) | omitted / `false` | `true` only with a password |
| instance names, `/info` `name` | device name | `Device_Name` from `/configure`, if sent |
| `features`, `fex` | unchanged | unchanged |
| `deviceid`, `pi`, `psi`, `pk` | unchanged | **unchanged, ever** |
| `gid`, `pgid`, `igl`, `gcgl` | as in 1.2 | as in 1.2 (rooms do not change them) |

Apple devices also send `hgid` (Home group UUID) and `hmid` (household ID). We never learn their
values, and shairport-sync works without them. Do not send them.

### 11.4 `X-Apple-HKP` request header

Informational. Log it with every pairing request. Never branch on it: sources disagree and the receiver
can decide everything from the TLV bodies.

| Value | Meaning (sources: airplay2-receiver comments, owntone, shairport-sync logs) |
|---|---|
| 0 | No pairing (no transient or system pairing features) |
| 2 | Seen after pair-setup, before pair-verify |
| 3 | Normal ("system") pair-setup or pair-verify. owntone sends it for PIN/password pairing. |
| 4 | Transient pairing |
| 6 | HomeKit identity (pair-verify by a Home controller) |
| 7 | HomeKit administration |

### 11.5 Pairing management: add, remove, list (methods 3, 4, 5)

Requests are `POST /pair-add`, `POST /pair-remove`, `POST /pair-list` on the control connection,
**after** encryption is on. Bodies are TLV8 (3.2). Reply 200 with a TLV8 body and `Content-Type:
application/octet-stream`. Who may call them: 11.8. A body that is not valid TLV8, or lacks State=1
and the right Method: reply 451, no body.

**Add pairing** (`/pair-add`). Request: State=1, Method=3, Identifier, PublicKey (32), Permissions
(1 byte).

| Check, in order | Reply |
|---|---|
| Identifier empty or > 36 bytes, PublicKey not 32 bytes, Permissions missing | State=2, Error=1 |
| Identifier already stored, PublicKey differs | State=2, Error=1 |
| Identifier already stored, same PublicKey | update Permissions; State=2 |
| New, store holds 16 pairings | State=2, Error=4 |
| New | store it; State=2 |
| NVS write fails | State=2, Error=1 |

After a successful add that leaves **no** admin in the store (an admin downgraded to regular),
remove all pairings (HAP rule: no admin, no pairings) and go to "not in a Home" (11.8).

**Remove pairing** (`/pair-remove`). Request: State=1, Method=4, Identifier.

1. Identifier not stored → State=2 (success).
2. Remove it from NVS. Failure → State=2, Error=1.
3. If no admin pairing is left: remove all pairings, clear the `/configure` settings, go to "not in a
   Home" (11.8).
4. Send the reply. Then close every connection whose session was verified as the removed controller
   (including this one, if it removed itself), and stop their audio streams.

**List pairings** (`/pair-list`). Request: State=1, Method=5. Reply: State=2, then for each stored
pairing Identifier, PublicKey, Permissions. Put a Separator item (`ff 00`) between two pairings. Do
not list the speaker itself. With 16 pairings the body is at most 1,233 bytes.

Byte examples are in Appendix A.9.

### 11.6 `POST /configure`

Request: `Content-Type: application/x-apple-binary-plist`, a dict with one key
`ConfigurationDictionary` (dict). Every inner key is optional:

| Key | Type | Meaning |
|---|---|---|
| `Enable_HK_Access_Control` | bool | true = the speaker is managed by a Home |
| `Access_Control_Level` | int | 0 = everyone / anyone on the same network, 1 = only people sharing this Home, 2 = admins only (**UNVERIFIED**: the meaning of 2) |
| `Device_Name` | string | Name the user gave in the Home app |
| `Password` | string | The Home's speaker password; empty string = no password |

Behaviour:

1. Apply each key that is present. Keep the old value for keys that are absent.
2. Enable true → status flag bit 10 on. Enable false → bit 10 off, `acl` back to 0, password cleared.
3. Password non-empty → status bit 7 on, `pw=true`. Empty → bit 7 off, `pw` omitted/`false`.
   **UNVERIFIED**: whether Apple speakers also set bit 9 here; airplay2-receiver sets 7 and 9, owntone
   reads 9 as "ask for a one-time PIN". Use bit 7 only; test the other in T10.
4. `Device_Name`: trim to 63 bytes of UTF-8 (on a character boundary), store, rename the mDNS
   instances (`<name>` and `<DEVICEID>@<name>`) and `/info` `name`.
5. Write everything to NVS (11.9) **before** replying.
6. Reply 200, `Content-Type: application/x-apple-binary-plist`, dict:

| Key | Type | Value |
|---|---|---|
| `Identifier` | string | our `pi` (shairport-sync sends `pi`; airplay2-receiver sends its pairing ID, which is also its `pi`) |
| `Enable_HK_Access_Control` | bool | current value |
| `PublicKey` | data (32) | `pk`, raw bytes |
| `Device_Name` | string | current name |
| `Access_Control_Level` | int | current level |
| `Password` | string | only when a password is set |

7. After the reply, re-announce both mDNS services with the new TXT values.

The Home app also sends `/configure` when the owner later changes "Speakers & TV" access or the
password (airplay2-receiver comment notes iOS can be slow to send it if the setting is flipped quickly).

### 11.7 Setup codes and showing a PIN on the display

- **Home app, AirPlay speaker:** no code is shown or entered. The SRP password for normal pair-setup is
  `3939` (shairport-sync and airplay2-receiver both use it when no password is set; the Home app adds
  both). **UNVERIFIED** that every iOS version uses `3939` here; T3 confirms it.
- **HAP setup codes** (8 digits `XXX-XX-XXX`, QR or NFC labels) belong to `_hap._tcp` accessories. They
  are not used for AirPlay speakers. We have none.
- **On-screen PIN (Apple TV style), optional.** A receiver that sets status bit 3 (PIN required) gets a
  `POST /pair-pin-start` (no body) before pair-setup. The receiver shows a random 4-digit code. The
  user types it on the sender, and the following pair-setup uses it as SRP password. Senders must send
  `X-Apple-Client-Name`; tvOS 27 hides the PIN without it (pyatv issue 2866, PR 2894). OpenHomeHub has a
  display, so this is possible:
  - On `/pair-pin-start`: make 4 random digits (draw a 32-bit `esp_random()` value, redraw while it
    is ≥ 4,294,960,000, take it mod 10,000, print with leading zeros). Show "AirPlay code 1234" and
    the client name for 60 s. Reply 200.
  - The next pair-setup on that connection within 60 s uses the code as P. Hide the code when M4
    succeeds or fails, or after 60 s.
  - **Off by default.** The Home app add flow does not need it. **UNVERIFIED** whether iOS shows a code
    entry for a third-party speaker with bit 3; test T11 only if the owner wants a code.
- **Status on the display (recommended).** While a normal pair-setup runs, show "Adding to Home…" and
  the `X-Apple-Client-Name`. Show "Added" after `/configure`. This helps the owner see which phone did
  it.

### 11.8 Sessions, access levels and the pairing state machine

**Device states** (stored in NVS):

| State | Meaning | Status bit 10 | Normal pair-setup M1 |
|---|---|---|---|
| UNPAIRED | no admin pairing stored | 0 | allowed |
| PAIRED | admin stored, `Enable_HK_Access_Control` not yet true | 0 | `State=2, Error=6` (unavailable) |
| IN_HOME | admin stored and enabled by `/configure` | 1 | `State=2, Error=6` |

Transitions: UNPAIRED → PAIRED when M5 stores the first admin. PAIRED → IN_HOME on `/configure` with
enable true. IN_HOME → PAIRED on enable false. Any → UNPAIRED when the last admin is removed, or on
"Remove from Home" on the device. UNPAIRED clears all pairings, the `/configure` settings and the
failure counter. It keeps the long-term key, `pi` and `psi`.

If the owner deletes the speaker in the Home app while the speaker is off, the speaker never gets the
`/pair-remove`. It then refuses the next add with Error=6. So the device needs a local **"Remove from
Home"** action (settings screen, or a long press during boot). It shows a confirmation and goes to
UNPAIRED.

**Normal pair-setup policy** (checked at M1):

- Not UNPAIRED → `State=2, Error=6`.
- Another normal pair-setup in progress on another connection (not finished or timed out after 30 s)
  → `State=2, Error=7`.
- 100 or more failed normal pair-setup proofs stored → `State=2, Error=5` until "Remove from Home".
  Count a failure at M3 (wrong proof) and at M5 (bad signature). Do not count transient failures: the
  transient password is public.

**Session types** of a connection: plain, T (after transient pair-setup), U (after pair-verify with an
unknown controller, `acl` = 0 only), V (after pair-verify with a stored controller), V-admin (V with
Permissions 0x01).

**Who may play** (any request in the playback rows of 2.11):

| `acl` | T | U | V | V-admin |
|---|---|---|---|---|
| 0 | yes | yes | yes | yes |
| 1 | no | no | yes | yes |
| 2 | no | no | no | yes |

With `acl` ≥ 1, refuse transient pair-setup at M1 with `State=2, Error=2`, so the sender does not
waste an SRP run. **UNVERIFIED** how Apple speakers refuse; the sender should then retry with
pair-verify or show "not allowed". Test T9.

**Password.** While a password is set, it replaces `3939` as SRP password for transient and normal
pair-setup. **UNVERIFIED** for transient; airplay2-receiver does this and owntone sends a configured
password through normal pair-setup. Test T10.

**Who may manage** (`/pair-add`, `/pair-remove`, `/pair-list`, `/configure`):

- V-admin sessions: always.
- **Setup window:** for 5 minutes after a successful M6, also T, U and V sessions from the same IP
  address as the M6 connection. **UNVERIFIED** whether the Home app ever sends these on a transient
  session; the window keeps the add flow working if it does, and limits the risk to the add moment.
- Anything else → 470, no body, no state change. Log the session type, path and client name, so T4
  can show which case happened.

**Concurrency.** Several connections can hold sessions at once (an audio sender, a hub's remote-control session, the Home app); allow at least 8 (our choice). Guard the pairing store with a mutex.
Read it at pair-verify M3 and in the management handlers; write it only in M5 and the management
handlers. NVS writes must run in a task whose stack is in internal RAM (8.1).

### 11.9 Persistent storage

NVS namespace `airplay` (shared with the existing `pi`, `psi` and volume keys). All sizes in bytes.

| Key | Type | Size | Content | Written |
|---|---|---|---|---|
| `id_seed` | blob | 32 | Ed25519 seed of the long-term identity. Secret. The 32-byte public key (`pk`) is derived from it at boot. | once, at first boot |
| `pi` | string | 36 (+1) | UUID, as in 1.2 | once |
| `psi` | string | 36 (+1) | UUID, as in 1.2 | once |
| `hk_pairs` | blob | 1,128 max | version (1) = 1, count (1), reserved (2), 16 records × 70, CRC-32 (4) over the rest | M5, add, remove |
| `hk_cfg` | blob | 73 max | version (1), state (1: 0 UNPAIRED, 1 PAIRED, 2 IN_HOME), enable (1), acl (1), password length (1), password (0–64, UTF-8), CRC-32 (4) | `/configure`, reset |
| `hk_name` | string | ≤ 63 (+1) | `Device_Name` | `/configure` |
| `hk_fail` | u16 | 2 | failed normal pair-setup proofs | on failure, reset |

Pairing record (70 bytes, the same layout Apple's HomeKit ADK uses):

| Offset | Size | Field |
|---|---|---|
| 0 | 36 | controller Identifier, UTF-8, zero-padded |
| 36 | 1 | Identifier length (1–36) |
| 37 | 32 | controller Ed25519 public key |
| 69 | 1 | Permissions (0x00 regular, 0x01 admin) |

Total: about 1.4 KB. The 20 KB NVS partition has room.

Rules:

- Write the new blob as a whole (`nvs_set_blob` + `nvs_commit`) and reply only after the commit
  returns OK. NVS replaces a key atomically, so a power cut leaves either the old or the new list.
- On boot, a blob with a bad CRC or version is treated as empty and logged. That leaves the speaker
  UNPAIRED; the owner re-adds it.
- Never regenerate `id_seed`, `pi` or `psi` except on a full factory reset (erase of the whole
  namespace). A new `pk` makes every Home entry and every iPhone's stored pairing stale ("No Response";
  shairport-sync issue 1385 shows this after its device ID changed).
- `id_seed` and the pairings are plain in NVS unless NVS encryption is on. NVS encryption needs flash
  encryption; that is a separate decision for the owner and not required here.
- Never log `id_seed`, the password, `K` or session keys. Log controller Identifiers and the first 4
  bytes of public keys only.

### 11.10 What the owner gets, and the limits

| Feature | Expected | Source |
|---|---|---|
| Speaker listed in Home, named, in a room | yes | shairport-sync ADDINGTOHOME.md, issue 1246 |
| Control Centre / Music playback | yes (unchanged) | section 7.4 |
| Siri on iPhone or HomePod: "play … in the office" | yes, speaker must be in Home | Apple support 105053; shairport-sync issue 1861 (owner: works with a HomePod mini as hub) |
| Siri volume: "set the office to 20 percent" | yes, arrives as `SET_PARAMETER volume` (7.1) | issue 1861; mapping of percent to dB **UNVERIFIED** |
| Home automation "play audio" on the speaker | probably; it runs on a home hub that then sends AirPlay | third-party guides; **UNVERIFIED** for non-MFi speakers |
| Now-playing on the Home tile, Home transport controls | no (reported Apple-model gate) | shairport-sync issues 1543, 2182 |
| "Not Playing" / "No Response" glitches | possible | issues 1543, 1802, 1869 |
| Software update through Home | no | — |

Siri on a Mac: **UNVERIFIED**. Apple's page does not list devices.

How Siri targets the speaker: Siri on the iPhone (or HomePod) resolves "office" or the speaker name
from the owner's Home data. The device that runs Siri then becomes the AirPlay sender, or hands the
music to a home hub that becomes the sender (**UNVERIFIED** which one in each case). For the speaker it
is an ordinary AirPlay session: with `acl` = 0 it may arrive with transient pairing, with `acl` ≥ 1 with
pair-verify. Nothing extra is needed beyond 7.4 and this section. Siri knows the name and room from the
Home app, so the name the owner types there is what Siri matches.

### 11.11 Does the Home app speak HAP (`_hap._tcp`) to the speaker?

No, not for an AirPlay speaker. All management above runs over the AirPlay control port with the HAP
*pairing* messages only. Evidence: shairport-sync and airplay2-receiver are added to Home and register
only `_airplay._tcp` and `_raop._tcp` (checked in their sources). Third-party TVs that show HomeKit TV
controls (inputs, power) are separate HAP accessories with `_hap._tcp`, as the analysis in
shairport-sync issue 2182 assumes; **UNVERIFIED**. HAP accessories sold to the public need the MFi
programme (Apple Developer, "Developing apps and accessories for the home"). OpenHomeHub does not advertise
`_hap._tcp`. Exposing the device's other functions (buttons, sensors) to Home is a Matter question
(other task).

### 11.12 MFi and FairPlay

- **MFi:** Apple says "AirPlay also uses the authentication IC to verify that receivers have been
  approved by Apple" (Apple Platform Security, "Verifying accessories"). Senders ask for it only when
  the receiver advertises bit 26 or 51 (1.4). With neither bit, current iOS plays and the Home app adds
  the speaker (11.1 sources). A non-MFi receiver **can**: be added, named, put in a room, be played to
  by Siri and from Control Centre, join multi-room groups, honour Home access levels and passwords. It
  **cannot**: carry the "Works with Apple AirPlay" badge, get the Home now-playing tile and controls
  (11.10), use `/auth-setup`. Apple can change senders at any time (9.2).
- **FairPlay:** nothing new. The Home add flow in public sources has no FairPlay step. If a sender
  sends `/fp-setup` on a Home session, answer it as in 2.6. **UNVERIFIED** whether the Home flow sends
  it; T4 logs it.

### 11.13 How existing open receivers handle it

| Project | Home add | Long-term key | Pairings stored | Access level, password | Notes |
|---|---|---|---|---|---|
| shairport-sync (C) | yes, since 4.1 | derived from the device ID, so stable across restarts | in RAM only (lost on restart) | not enforced; Home must use "Anyone On the Same Network", no password | does not switch on encryption after pair-verify; answers `/configure` with `pi` and sets bit 10; `/pair-pin-start` answered empty |
| openairplay/airplay2-receiver (Python) | yes | random, stored in a file | JSON file, with permissions | stores `acl`, name and password from `/configure`; sets bits 7 and 9 for a password, 10 for access control | uses `pi` as its pairing ID; encrypts after pair-verify; checks pair-verify signatures; its add check tests the *new* controller's permission instead of the requester's (a bug; do not copy the behaviour) |
| airplay-esp32 (C, ESP32) | no (`/pair-add`, `/configure` not implemented) | random, stored in NVS | — | — | encrypts after pair-verify |
| ShairportQt PR #45 (C++) | no (explicitly unsupported) | — | — | — | source of the "iOS sends plaintext after pair-verify" observation |
| owntone (C) | — (it is a sender) | — | stores keys for Apple TVs it paired with | — | shows the sender side: status bits 3, 7, 9 lead to `/pair-pin-start` or password pairing |
| pyatv (Python) | — (sender/remote) | — | — | — | documents the on-screen PIN flow |

### 11.14 Rules for the clean-side implementer (summary)

1. Advertise bit 46 (already in the recommended features value). Keep status flags per 1.4.1.
2. Generate `id_seed`, `pi`, `psi` once; derive `pk`; never change them.
3. Normal pair-setup M1–M6 with the policy of 11.8; store the first controller as admin.
4. Pair-verify: check stored controllers; arm encryption and decide by the next two bytes (3.5).
5. `/pair-add`, `/pair-remove`, `/pair-list`, `/configure` per 11.5 and 11.6, allowed per 11.8.
6. Enforce `acl` and the password per 11.8.
7. NVS layout per 11.9; reply only after the commit.
8. "Remove from Home" on the device.
9. Show pairing status on the display (11.7).

### 11.15 Test plan with an iPhone

Setup: an iPhone on a current iOS, signed in to iCloud, with a Home. Best with a home hub (HomePod
mini or Apple TV), and once without one. A Mac on the same Wi-Fi for `dns-sd`. The device's serial log
at debug level shows, for every request: method, path, `CSeq`, `X-Apple-HKP`,
`X-Apple-Client-Name`, session type, pairing state numbers and TLV errors. It never prints keys.

Start: Home app → Home Settings → Speakers & TV → "Anyone On the Same Network", Require Password off.
On the device: "Remove from Home", reboot.

| # | Step | Pass |
|---|---|---|
| T1 | `dns-sd -L "<name>" _airplay._tcp` on the Mac | `flags=0x4`, `acl=0`, features bit 46 set, `pk` = the logged public key |
| T2 | Play from Control Centre for 1 min | works as in phase 3–7; session type T in the log |
| T3 | Home app → + → Add Accessory → More options…; tap the device | log shows normal pair-setup M1 (no transient flag), M3 proof OK with `3939`, M5 signature OK, M6 sent; one admin record in NVS; no code prompt on the iPhone |
| T4 | Continue: name it, pick a room | log shows pair-verify (session V-admin), `/configure` with enable true, any `/pair-add` and `/pair-list`; note which session type each used and whether `/fp-setup` appeared; `dns-sd -L` shows `flags=0x404`; the Home app shows the speaker in the room |
| T5 | Reboot the device, wait 2 min, open the Home app | speaker present, not "No Response"; pairings loaded from NVS (log count) |
| T6 | "Hey Siri, play some jazz in <room>" on the iPhone; then on the HomePod (if any) | audio plays; log shows which device connected and with which session type |
| T7 | "Hey Siri, set the volume in <room> to 20 percent" | `SET_PARAMETER volume` arrives; log the dB value |
| T8 | In the Home app, add a second Home member (or use a second iPhone in the Home) and play from that phone | the member's pairing appears via `/pair-add` (log), and their phone plays |
| T9 | Speakers & TV → "Only People Sharing This Home" | `/configure` with level 1; `acl=1` in mDNS. Home member plays (session V). An iPhone not in the Home is refused (transient M1 → Error=2) and shows an error. Record what iOS shows |
| T10 | Turn on Require Password, set one | `/configure` with `Password`; bits 0x80 set, `pw=true`. A guest iPhone is asked for the password and plays after entering it. If it fails, retry with bits 7 and 9 (`flags=0x684`) and record the result |
| T11 | Optional: set bit 3, play from a guest iPhone | `/pair-pin-start` arrives; the display shows a 4-digit code; entering it on the iPhone pairs |
| T12 | Remove the speaker in the Home app | `/pair-remove` for the admin; store empty; `flags=0x4`, `acl=0`; it can be added again (repeat T3) |
| T13 | Remove it in the Home app while the device is off; switch it on; try to add again | add refused (Error=6); after "Remove from Home" on the device, add works |
| T14 | 20 × add/remove cycles (T3, T4, T12) | 20/20 succeed; NVS has no stale records; no heap loss (log free heap at each step) |

Host-side (phase 0 style, before any phone test): Appendix A.7 (M5/M6), A.8 (pair-verify channel
keys), A.9 (management TLVs) reproduce byte for byte; a pairing-store unit test covers add, update,
remove, list, 16-entry limit, last-admin removal and a corrupted CRC.

---

## Appendix A. Test vectors

Generated for this document with Python 3 (`hashlib`, `hmac`) and the `cryptography` package 44.0.0;
SRP cross-checked with srptools 1.0.1 (identical K, M1, M2). All values hex.

### A.1 SRP (transient pair-setup)

Inputs:

```
I     = "Pair-Setup", P = "3939", N = RFC 5054 3072-bit, g = 5, H = SHA-512
salt  = 0102030405060708090a0b0c0d0e0f10
a     = a0a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebf      (controller private)
b     = b0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0c1c2c3c4c5c6c7c8c9cacbcccdcecf      (receiver private)
```

Outputs:

```
x  = aa7038e03e3beb22ea9d990a0dc1b3b9e301a4dea07fe38a5142e6b02a99cd11
     970fed25c51e661c5e0d7aa3fb591b41e69d46b69d1d67cdc6baaf5ece8d92ca
k  = a9c2e2559bf0ebb53f0cbbf62282906bede7f2182f00678211fbd5bde5b28503
     3a4993503b87397f9be5ec02080fedbc0835587ad039060879b8621e8c3659e0
u  = 23ab367dddc7013452a49522b60498cc778d6edda95931a102b78f3854b5699b
     0b1a62bc874d5ef10f019a1e6f655aa363675243accd21c379c1ed9fabfb8598
A (384 bytes) starts 11bcd2fb3828ada587fdfe77c913bd1c, SHA-256(A) = c04c962b74f438471fa7f7e364b73c7c1c7f840d3ccabdcd994d01c971aeb9c8
B (384 bytes) starts 8b33187d6a0f6494d8964614907ac877, SHA-256(B) = f18c41cef5b9a31c02dd82fdc380b7c3111d72dcbc922bf7e455719cc75a33d6
SHA-256(PAD(v)) = 580679825af3796b0fa788b2f29565779487261a47180c1214bb1d5da5d5118f
SHA-256(BYTES(S)) = c7bfcae6aef3b23b1ba8c3f42b79274d36cc35500a6b3564db8cecb45156f54e   (S is 384 bytes)
K  = bdef84a9f879569e11b620021648e514511fa4c8caa1e6dfde81cbd575b40a13
     86e17da549ec1158a841bda9668361d09870472a4f99167a62ffd1e1c538bcc9
M1 = 7a09b8efac19ba207d6e8c3b613e8dab435b6083e192efa92b90d9c1067a5e31
     d79f6e82c5baf9f0347e349d111c03e2f9a19c7b0cb4dc8c92d0f79d4736b5f9
M2 = 52dbf24b773e4adc8478a106243a6956336e9480e17c68b8c43905fb1e49cd29
     71480551c1ec3d445fe5ef4e18541fb1b61f610a6db49a075412aa8dae7409ca
```

(x, k, u as 64-byte hashes, i.e. the integer's BE bytes.)

### A.2 Channel keys from the A.1 K

```
Control-Salt / Control-Read-Encryption-Key  (receiver encrypts) = f6f2371fd1cdb49f20f0264ede0aa116318cf96a5b74f3c2e220862d4201d9ee
Control-Salt / Control-Write-Encryption-Key (receiver decrypts) = acf0a1c5b58c4fc4b0f48bfe9dd46b63d66f5b6bc003f485df62f0767c1362e3
Events-Salt  / Events-Read-Encryption-Key   (receiver decrypts) = 985bc547cf380a2599ad81b3ef62e6513d27a13c1af81ef85867120cf9c62ec1
Events-Salt  / Events-Write-Encryption-Key  (receiver encrypts) = 6f1f23f128e0e493edbb56e06b3e50f8458ab80a7f94eea7ed9b397ef555071d
```

HKDF-SHA512, IKM = K (64 bytes), salt and info as ASCII without terminator, L = 32.

### A.3 Encrypted control frames

Key = Control-Read-Encryption-Key from A.2 (receiver → sender). Plaintext (52 bytes):

```
"RTSP/1.0 200 OK\r\nCSeq: 1\r\nServer: AirTunes/366.0\r\n\r\n"
```

Counter 0 (length 3400 = 52 LE, ciphertext, tag):

```
3400215fe19333016d70d401dfd6115fbf630104b3bd278c4945de18271d84477a16001b108aee884f0c6256f404e006dca06abc1337744b8333c28f511d5d06dae773f798fd
```

Counter 1, same plaintext:

```
3400c29f82a8151a9a44119692e6a189b42e5b106322ed01aac788b79f6dc0eb23877c5551ef719e76fe8666f709049b875094ce21c612775f0892838cbe327f359123d24018
```

### A.4 Encrypted audio packet (realtime layout)

```
shk        = 404142434445464748494a4b4c4d4e4f505152535455565758595a5b5c5d5e5f
header     = 80e00001000001601234abcd        (marker set, seq 1, ts 0x160, SSRC 0x1234abcd)
plaintext  = c0c1c2c3c4c5c6c7c8c9cacbcccdcecf
nonce tail = 0102030405060708                 (nonce = 00000000 0102030405060708)
AAD        = 000001601234abcd                 (header bytes 4..11)
packet     = 80e00001000001601234abcd bcb32184d2e5ec0168d18120851446c2 cfaf9344ac0b00e768fb3513af8879bb 0102030405060708
             (header | ciphertext | tag | nonce tail)
```

For the buffered layout, prefix the packet with its total length + 2 as BE uint16 (here 0x0036 for 54
bytes total) and replace bytes 0..3 of the header with the 0x80 + 23-bit sequence word.

### A.5 Pair-verify M2

```
controller X25519 private = 1111…11 (32 bytes of 0x11)
controller X25519 public  = 7b4e909bbe7ffe44c465a220037d608ee35897d31ef972f07f74892cb0f73f13
accessory  X25519 private = 2222…22
accessory  X25519 public  = 0faa684ed28867b97f4a6a2dee5df8ce974e76b7018e3f22a1c4cf2678570f20
shared secret             = 9e004098efc091d4ec2663b4e9f5cfd4d7064571690b4bea97ab146ab9f35056
accessory Ed25519 seed    = 3333…33
accessory Ed25519 public  = 17cb79fb2b4120f2b1ec65e4198d6e08b28e813feb01e4a400839b85e18080ce
deviceid                  = "AA:BB:CC:DD:EE:FF"
signature over (acc. eph. pub || deviceid || ctrl eph. pub)
  = 21125b12cd9358367c800602e9c4822c9e3f0bd193b361168afa692f4c1f264f
    9e5d99db0ad6d4c5548eb692b6bb88b33a43f7c04aebedce5135da08b22d1a0d
Pair-Verify key (HKDF)    = 1629fe1ca955c6333ffcf020cfdfd64e51dd42dfdc22c5801a0e700eabb0566c
sub-TLV = 01 11 "AA:BB:CC:DD:EE:FF" 0a 40 <signature>             (85 bytes)
M2 TLV body:
06010203200faa684ed28867b97f4a6a2dee5df8ce974e76b7018e3f22a1c4cf2678570f200565551cd362787ca1830db54b438a316877d5c13b0ede78a61ab7435608f65cdf00cdf34b60d96f39923a11c26960514c09b03a0e2b90536ee36e5d5b3b88877a57a542f2e305008ffdda3336001b7e23d8b7a56a5f3b59602481db182d5f702aefac8b2099b6
```

(Ed25519 signatures are deterministic, so this vector is exact.)

### A.6 Feature strings

```
0x0001C340405C4A00 → features=0x405C4A00,0x1C340  fex=AEpcQEDDAQA     (recommended)
0x0009C340405C0A00 → features=0x405C0A00,0x9C340  fex=AApcQEDDCQA     (bit-51 test, no FairPlay)
```

### A.7 Normal pair-setup M5/M6 (on the A.1 `K`)

Generated with the `cryptography` package 44.0.0; M5 and M6 decrypted and the M6 signature
re-created with libsodium (PyNaCl 1.5.0) as a cross-check.

```
K                         = A.1 K
Pair-Setup encrypt key    = 3831a917753013f248e7ad3b6c2dc992a9cf615ead2839f3fe4f2ca5a6f2105c
controller Ed25519 seed   = 4444…44 (32 bytes of 0x44)
controller Ed25519 public = d759793bbc13a2819a827c76adb6fba8a49aee007f49f2d0992d99b825ad2c48
controller Identifier     = "11111111-2222-3333-4444-555555555555"   (36 bytes)
ctrlX                     = c863d094446faec15fb5c4c057d6e7df6b1664ac124c56ae9386a960f3abf84e
controller signature      = 2bde64dfb230f9583346e19f7506b328b368dd9cf4229ab26f70e1dc14881b14
                            c01990d12593a95202975751692c2d74b0971b3b1311f0484781ea23768a6303
M5 sub-TLV                = 01 24 <Identifier> 03 20 <public> 0a 40 <signature>   (138 bytes)
M5 body (159 bytes):
060105059ac0e052016e1182d59a00132b2dc81b778bf52cc77546c21d4f80ec68f50df71df5a4c263b0a5fc0abf373cb56f200765986ce58f98fa3e5202cd0f9d2e8a78e3f2ca53f73b7705b3075ac964e64f53c2ddf4346aa7353184d6aa030adafa0fd307d20cc5c6d48fa8ca784f8bdc9d24f9cc54351e7ff7fb1178e907c73995ab373f588ce301bd99f3e7bbfaa796de3d1823343f8a89945617130a

accessory Ed25519 seed    = 3333…33 (as A.5), public = 17cb79fb2b4120f2b1ec65e4198d6e08b28e813feb01e4a400839b85e18080ce
accessory Identifier      = "AA:BB:CC:DD:EE:FF"
accX                      = b61fa353efcc8e31eccf3537cca78350b832d143caad8c7042a2e6c3c81d8c0c
accessory signature       = af583dca3e6d6086751195eded88b97fb4cedd45822c21d91e7bdca7435d3e14
                            2033a0803a05f9e6d7136a5ea6ac3859a9f35b65d58620dd86eb3c73031c3306
M6 sub-TLV                = 01 11 <Identifier> 03 20 <public> 0a 40 <signature>   (119 bytes)
M6 body (140 bytes):
0601060587d4f215bb68fd9f1ddc6148e7c15258b6dd7f2a967106cabbdc4120e91caac929c42eebff8446c5d17b1287113cc8858771d9905118d58b1ef0014c7d8b7a510301ac6afa9ec34367e325bf54adcdc5b8520fec70902c8e40b8303ab77e0c11a52c641782147440785d02bcbec2389e8e36524303bbd1d7053f39922dcb22bf88170e355a690a4e
```

Both EncryptedData values are shorter than 255 bytes (M5: 154, M6: 135), so each is a single TLV
item. A real M5 with a longer Identifier still stays under 255.

### A.8 Pair-verify with a stored controller (on the A.5 keys)

The controller of A.7 answers the A.5 M2. Its M3, and the channel keys that follow (IKM = the 32-byte
A.5 shared secret):

```
controller signature over (ctrl eph. pub || Identifier || acc. eph. pub)
  = 0be088a504aa7407cda1a6db7b6ba799d39e2e2a61f4969dc5c964ecfb9a4c6d
    7998e46595a56bd7d3923f8349654329a72604326de7927f2fded68979a1fa01
M3 body (125 bytes):
060103057870b4b1067a82ddbba6863122f3c63a07a9ffdd19816e7a96afc5360e365aafd863c3a7889ec56838a63b617236e034c3b0cd75d3a42b1159676486df99f16cab19165f64adfce0530b026dde52df8f3e6b13e13b0662ea94dd6e13fa5dd5a269dede32866e2e3b8470c8eb95cc797bc721df4e94f1764f6d

Control-Salt / Control-Read-Encryption-Key  (receiver encrypts) = c0fb291f833f40cf969d9a2c00003007978a1468f980e7d1d7fc0c93ca88232d
Control-Salt / Control-Write-Encryption-Key (receiver decrypts) = 4431fad39b8d2fdb0cc80e0a67e498f11721e09954bf253fda59aa00dcf1fcb4
Events-Salt  / Events-Read-Encryption-Key   (receiver decrypts) = 99c0c481dbf34a2aedf2e5f7e6cc4f7ea84d1433cdf1f1b5a635cf9f30af1d01
Events-Salt  / Events-Write-Encryption-Key  (receiver encrypts) = 9db74bd45ed95f6081e7fb96a47bc04ee0f852aba2e0a78be14f8f96a6f2d413
```

With the A.7 controller stored (any Permissions), the receiver must accept this M3 and reply `060104`.
With nothing stored and `acl` = 1, it must reply `060104070102`.

### A.9 Pairing-management TLVs

Second controller: seed `5555…55`, public
`c6822637c7d310ec57627be00ba259d253749f4aaf644470cffbe53a35f73242`, Identifier
`"66666666-7777-8888-9999-aaaaaaaaaaaa"`, Permissions 0 (regular).

```
pair-add request (81 bytes, as a sender may order the items):
060101000103012436363636363636362d373737372d383838382d393939392d6161616161616161616161610320c6822637c7d310ec57627be00ba259d253749f4aaf644470cffbe53a35f732420b0100
pair-add / pair-remove success reply:  060102
error reply (Error=2, authentication):  060102070102
pair-remove request:
060101000104012436363636363636362d373737372d383838382d393939392d616161616161616161616161
pair-list request:  060101000105
pair-list reply with the A.7 controller (admin) and the second controller (155 bytes):
060102012431313131313131312d323232322d333333332d343434342d3535353535353535353535350320d759793bbc13a2819a827c76adb6fba8a49aee007f49f2d0992d99b825ad2c480b0101ff00012436363636363636362d373737372d383838382d393939392d6161616161616161616161610320c6822637c7d310ec57627be00ba259d253749f4aaf644470cffbe53a35f732420b0100
```

A parser must accept the request items in any order.

---

## Appendix B. Open questions (all UNVERIFIED items)

| # | Question | How to confirm | Phase |
|---|---|---|---|
| 1 | Does mDNS/PTP multicast reach the P4 through esp-hosted? | `dns-sd -B` from a Mac; PTP packet counters | 1, 5 |
| 2 | Does bit 51 without bit 14 play on current iOS/macOS (no fp-setup)? | Build with A.6 second value; try iPhone + Mac | 2 |
| 3 | Pair-verify M3 reply: State=4 vs State=4 + Error=2 | Try both; 100 pairings each | 2 |
| 4 | SRP edge cases with leading zero bytes | Fuzz vs srptools; 300+ hardware pairings | 0, 2 |
| 5 | SRP duration on S3/P4 | Time it | 2 |
| 6 | Any plain-playback flow needing `/pair-add` etc. (before phase 10) | Watch logs for 501s during tests | 2–3 |
| 7 | Type 130 stream minimal reply | Only if it arrives | 3 |
| 8 | SSRC values 0x12/0x14 and buffered ALAC frame length | Log SSRC and `spf` with lossless tracks | 4 |
| 9 | AAC decoder flash size; SBR/PS dropped by linker | Link map | 4, 9 |
| 10 | PTP unicast vs multicast; Sync stopping (need for "waking") | tcpdump on the Mac; Sync interval log | 5 |
| 11 | Extra 11025-frame realtime offset | Click-track comparison with a HomePod | 6 |
| 12 | `volumeControlType` meaning; pushing volume to the sender | Try values 1–4; sender behaviour | 7 |
| 13 | AEC CPU cost on S3/P4 next to AAC | FreeRTOS run-time stats | 7 |
| 14 | Remote-control `params` and keyed-archive content | Send pause; check the sender reacts | 8 |
| 15 | 1 MiB `audioBufferSize` on minis | Long playback with skips | 4, 9 |
| 16 | IPv6: does iOS connect over IPv6 when AAAA is advertised? | Log peer address family | 1–2 |
| 17 | `cn`/`et` values in `_raop._tcp` | Compare discovery and playback with variants | 1 |
| 18 | `audioLatencies`: does the sender compensate? | Toggle the key, measure offset vs HomePod | 5 |
| 19 | Order of pair-verify, `/configure`, `/pair-add`, `/pair-list` in the Home add flow, and the session type each arrives on | Test T4 log (11.15) | 10 |
| 20 | Status bit 10 hides the speaker from Add Accessory | T12: with bit 10 forced on, is it listed? | 10 |
| 21 | SRP password for the Home add is `3939` on current iOS | T3 | 10 |
| 22 | Encryption after pair-verify: sniff rule (3.5) covers every sender | Log the decision for every pair-verify in T2–T9 | 2, 10 |
| 23 | `Access_Control_Level` 2 meaning; how to refuse transient pairing at `acl` ≥ 1 | T9 | 10 |
| 24 | Password: SRP password for transient pairing; bit 7 alone or 7 + 9 | T10 | 10 |
| 25 | Identifier choice: `deviceid` in M6/pair-verify and `pi` in `/configure` (shairport-sync) vs `pi` everywhere (airplay2-receiver) | If T3–T5 fail, switch to `pi` everywhere and retry | 10 |
| 26 | Does iOS show a code entry for a third-party speaker with status bit 3? | T11 | 10 |
| 27 | Siri from a Mac; Home automation "play audio" on a non-MFi speaker | T6 variant on a Mac; one automation | 10 |
| 28 | Does the Home add flow send `/fp-setup`? | T4 log | 10 |
