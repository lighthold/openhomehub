# AirPlay 2 receiver: open questions

Questions the implementation hit where [SPEC.md](SPEC.md) was unclear, wrong or silent. Each entry gives the reading the
code uses today. Code comments point here by number (`QUESTIONS.md Qn`). Numbers are stable; answered questions stay
in the list, marked **Answered**.

## Q1. Does bit 51 instead of bit 14 let a sender skip FairPlay? (SPEC 1.5, 9.3)

**Answered for macOS 27.2.1 (Music, 2026-12-06): no.** With bit 51 and no bit 14 (`0x0009C340405C0A00`), the Mac's
AirPlay stack starts pair-setup as "MFi Transient Public" (sender log: `PairSetupClient, 0x8000011 < MFi Transient
Public >`). Our M4 has no MFi signature, so the sender stops with `MFi verify failed ... kMFiVerifyErr` and never
sends SETUP. Without bit 51 and bit 14 the sender says `No supported authentication types`. With bit 14 it pairs, opens
the encrypted channel and sends `POST /fp-setup`. A current Mac will therefore not play to this receiver unless
`/fp-setup` is answered (Q2). The flags on the wire are 0x10 (transient) in every case; the MFi requirement exists
only inside the sender.

Not tested: iPhone/iPad (no iOS device was available), older macOS.

Code: `kFeaturesBit51` stays the default because the task asked for the bit-51 path; `kFeaturesFairPlay` plus the hook
in Q2 is the way forward. SPEC 9.3 already names the next step: "option 1 if [option 2] fails".

**Decision for the maintainers:** supply the four 142-byte fp-setup reply messages as a data file (SPEC 9.3 option 1) and switch
the default to `kFeaturesFairPlay`, or keep AirPlay off until that is settled.

## Q2. FairPlay `/fp-setup` (SPEC 2.6, 9.3)

The four message-1 replies are fixed tables that this clean-room implementation does not have and does not ship.
`ReceiverConfig::fpSetupReply1` is a hook: a function returning the 142-byte reply for mode 0..3. Without it, message 1
gets `501 Not Implemented` and the log line `/fp-setup message 1: FairPlay tables not included`. Message 2 needs no
table and is always answered (12-byte header from SPEC 2.6 followed by the last 20 bytes of the request). Verified live
only up to message 1 (sender: `FP-Setup failed: 200501/0x30F35 Not Implemented`).

## Q3. Pair-verify M3: check the controller's signature? (SPEC 3.5)

SPEC 3.5 describes M3 as carrying the controller's signature but transient pairing stores no controller long-term
key, so there is nothing to check it against. The code decrypts M3 (a wrong key fails the AEAD and gets error 2 /
authentication) and then replies State=4 without checking the signature.

## Q4. Formats offered in `bufferStream` (SPEC 2.4, 4.4)

SPEC gives `0x400000 | 0x800000 | 0x40000 | 0x100000 | 0x200000` (AAC-LC 44.1/48 and ALAC 44.1/16, 48/16, 48/24).
Implemented as given (without the two AAC bits when `AIRPLAY_AAC` is 0). The ALAC 24-bit decode path is tested on the
host; which format a sender picks was not observed (no sender got past Q1).

## Q5. bplist integers above 2^63 (SPEC Appendix B)

Apple's binary plist format stores such values as 128-bit integers (marker 0x14). The writer uses that form for
unsigned values ≥ 2^63, and the reader keeps the low 64 bits of a 128-bit integer. SPEC does not say whether senders
ever send these. `networkTimeFrac` is the only field where they could appear.

## Q6. `streamID` in stream SETUP (SPEC 2.5.5)

SPEC mentions both a sender-chosen `streamID` and `supportsDynamicStreamID`. Code: echo the sender's `streamID` if
present. If absent and `supportsDynamicStreamID` is true, assign one (counting from 1 per session). Otherwise send
none.

## Q7. `networkTimeFrac` to nanoseconds (SPEC 2.7)

SPEC defines the fraction as a 64-bit binary fraction of a second. Code: `ns = ((frac >> 32) * 1e9) >> 32` (no 128-bit
arithmetic on the ESP32 toolchains; the error is below 1 ns).

## Q8. Samples per frame of buffered ALAC (SPEC 4.3.4)

SPEC gives 352 for realtime ALAC; for buffered ALAC it is not explicit. Code: the stream SETUP's `spf` if the sender
gives one, else 352. AAC-LC is always 1024.

## Q9. Which PTP clock to follow; what SETPEERS means (SPEC 5.2, 2.9)

SPEC leaves open whether SETPEERS restricts the clocks we may follow. Code: log SETPEERS, keep statistics for every
clock heard on ports 319/320, and map each anchor through the clock its `networkTimeTimelineID` names. Until that clock
has samples, play against the local clock from the moment the anchor arrived (SPEC 8.5 phase 4 behaviour; the status
line shows `local clock`).

## Q10. Default AirPlay volume (SPEC 2.4, 7.1)

SPEC uses −15 dB only as an example. Code: −15 dB on first start, then the last volume a sender set, saved 2 s after it
changes. The device's own 10-step volume applies on top, to music and speech alike.

## Q11. IPv6 (SPEC 8.3)

SPEC expected IPv4. The Mac sender connected to the host receiver over IPv6 (a ULA address, and once over link-local)
even though an IPv4 address was announced, so the host build listens dual-stack. The ESP32 build listens on IPv4
only: the firmware never calls `WiFi.enableIPv6()`, so the board has no IPv6 address and mDNS announces only the IPv4
one. A sender should then connect over IPv4, but this is unverified. Check it first on hardware.

## Q12. `volumeControlType` in `/info` (SPEC 2.4)

Set to 3 as SPEC says; its meaning is unverified.

## Q13. Output latency on the ESP32 (SPEC 5.4)

SPEC 5.4 wants DMA completion times. The Arduino I2S wrapper does not expose them. Code: `play_task` asks for music
that will be heard 1320 frames (27.5 ms) after the write call: the I2S driver has 6 × 240-frame DMA buffers and a write
blocks until one is free. The first block after a pause is up to 27 ms early. Needs a measurement on hardware with two
speakers (SPEC 8.5 phase 5).

## Q14. Echo cancellation for the wake word during music (SPEC 8.4)

Not implemented. The wake word keeps running without AEC while music plays; tap-to-talk always works and ducks the
music. SPEC's software-reference AEC ("MR"/"MMR") is phase 7 work and needs measurements on the boards.

## Q15. HE-AAC (SBR/PS) code in the image (SPEC 8.6 step 1)

The esp_audio_codec archive pulls in its SBR code even with `aac_plus_enable = false` (visible in the link map). The
minis still have 284 KB free, so trimming was not needed. Removing it would need a different AAC build.

## Q16. Ports (SPEC 8.3)

SPEC suggests fixed ports (7000, 7001, 6000, 6001, 7002). Code: 7000 for RTSP (any free port if taken, which the mDNS
announcement then carries), ephemeral ports for event, data and control (allowed by SPEC: "any free port is
allowed"). PTP must be 319/320.

## Q17. `cn` (compression types) in the `_raop._tcp` TXT record (SPEC 1.3)

Set to `0,1,2` (PCM, ALAC, AAC), or `0,1` when `AIRPLAY_AAC` is 0. SPEC says `0,1` also works; listing 2 is unverified.

## Q18. Receiver and sender on the same Mac

When the host receiver runs on the Mac that also plays (Music), the device appears in the list but selecting it fails
(Music error −15014; AirPlayXPCHelper never connects). Every live test therefore used a second Mac. This is a test-setup
limit, not a receiver bug; noted so nobody repeats it.
