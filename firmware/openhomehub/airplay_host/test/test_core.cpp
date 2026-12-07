// Host unit tests for the AirPlay protocol core, with the vectors of docs/airplay2/SPEC.md Appendix A.
// Build and run: firmware/openhomehub/airplay_host/build.sh test
#include "test.h"
#include "core/bplist.h"
#include "core/cipher_channel.h"
#include "core/crypto.h"
#include "core/features.h"
#include "core/pairing.h"
#include "core/ptp.h"
#include "core/resampler.h"
#include "core/rtp.h"
#include "core/rtsp.h"
#include "core/srp.h"
#include "core/tlv8.h"
#include <mbedtls/sha256.h>
#include <math.h>
#include <string.h>

using namespace ap;

static std::string sha256hex(const std::vector<uint8_t>& v) {
  uint8_t h[32];
  mbedtls_sha256(v.data(), v.size(), h, 0);
  return to_hex(h, 32);
}
static std::vector<uint8_t> H(const char* hex) { return from_hex(hex); }

// ---------------- A.1 SRP ----------------
TEST(srp_vectors) {
  auto salt = H("0102030405060708090a0b0c0d0e0f10");
  auto a = H("a0a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebf");
  auto b = H("b0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0c1c2c3c4c5c6c7c8c9cacbcccdcecf");
  SrpServer s;
  CHECK(s.begin("Pair-Setup", "3939", salt.data(), 16, b.data(), b.size()));
  CHECK_EQ(to_hex(s.x_hash(), 64), std::string("aa7038e03e3beb22ea9d990a0dc1b3b9e301a4dea07fe38a5142e6b02a99cd11"
                                                "970fed25c51e661c5e0d7aa3fb591b41e69d46b69d1d67cdc6baaf5ece8d92ca"));
  CHECK_EQ(to_hex(s.k_hash(), 64), std::string("a9c2e2559bf0ebb53f0cbbf62282906bede7f2182f00678211fbd5bde5b28503"
                                                "3a4993503b87397f9be5ec02080fedbc0835587ad039060879b8621e8c3659e0"));
  CHECK_EQ(sha256hex(s.v_padded()), std::string("580679825af3796b0fa788b2f29565779487261a47180c1214bb1d5da5d5118f"));
  CHECK_EQ(s.B_padded().size(), (size_t)384);
  CHECK_EQ(to_hex(s.B_padded().data(), 16), std::string("8b33187d6a0f6494d8964614907ac877"));
  CHECK_EQ(sha256hex(s.B_padded()), std::string("f18c41cef5b9a31c02dd82fdc380b7c3111d72dcbc922bf7e455719cc75a33d6"));
  SrpClient c;
  CHECK(c.begin("Pair-Setup", "3939", a.data(), a.size()));
  CHECK_EQ(to_hex(c.A_padded().data(), 16), std::string("11bcd2fb3828ada587fdfe77c913bd1c"));
  CHECK_EQ(sha256hex(c.A_padded()), std::string("c04c962b74f438471fa7f7e364b73c7c1c7f840d3ccabdcd994d01c971aeb9c8"));
  CHECK(s.set_A(c.A_padded().data(), c.A_padded().size()));
  CHECK_EQ(to_hex(s.u_hash(), 64), std::string("23ab367dddc7013452a49522b60498cc778d6edda95931a102b78f3854b5699b"
                                                "0b1a62bc874d5ef10f019a1e6f655aa363675243accd21c379c1ed9fabfb8598"));
  CHECK_EQ(s.S_bytes().size(), (size_t)384);
  CHECK_EQ(sha256hex(s.S_bytes()), std::string("c7bfcae6aef3b23b1ba8c3f42b79274d36cc35500a6b3564db8cecb45156f54e"));
  const char* K = "bdef84a9f879569e11b620021648e514511fa4c8caa1e6dfde81cbd575b40a13"
                  "86e17da549ec1158a841bda9668361d09870472a4f99167a62ffd1e1c538bcc9";
  const char* M1 = "7a09b8efac19ba207d6e8c3b613e8dab435b6083e192efa92b90d9c1067a5e31"
                   "d79f6e82c5baf9f0347e349d111c03e2f9a19c7b0cb4dc8c92d0f79d4736b5f9";
  const char* M2 = "52dbf24b773e4adc8478a106243a6956336e9480e17c68b8c43905fb1e49cd29"
                   "71480551c1ec3d445fe5ef4e18541fb1b61f610a6db49a075412aa8dae7409ca";
  CHECK_EQ(to_hex(s.K(), 64), std::string(K));
  CHECK_EQ(to_hex(s.M1(), 64), std::string(M1));
  CHECK_EQ(to_hex(s.M2(), 64), std::string(M2));
  CHECK(c.set_salt_B(salt.data(), 16, s.B_padded().data(), 384));
  CHECK_EQ(to_hex(c.K(), 64), std::string(K));
  CHECK_EQ(to_hex(c.M1(), 64), std::string(M1));
  CHECK(s.verify_M1(c.M1(), 64));
  uint8_t bad[64];
  memcpy(bad, c.M1(), 64);
  bad[10] ^= 1;
  CHECK(!s.verify_M1(bad, 64));
}

// SPEC Appendix B #4: leading-zero edge cases. Random a/b: client and server must agree every time (the formulas
// pad A/B in u, strip them in M1/M2/K). 200 runs here; the hardware loop is still open.
TEST(srp_random_agreement) {
  for (int i = 0; i < 200; i++) {
    uint8_t salt[16], a[32], b[32];
    random_bytes(salt, 16); random_bytes(a, 32); random_bytes(b, 32);
    SrpServer s; SrpClient c;
    CHECK(s.begin("Pair-Setup", "3939", salt, 16, b, 32));
    CHECK(c.begin("Pair-Setup", "3939", a, 32));
    CHECK(s.set_A(c.A_padded().data(), 384));
    CHECK(c.set_salt_B(salt, 16, s.B_padded().data(), 384));
    CHECK(memcmp(s.K(), c.K(), 64) == 0);
    CHECK(s.verify_M1(c.M1(), 64));
    CHECK(memcmp(s.M2(), c.M2(), 64) == 0);
  }
}

// ---------------- A.2 / A.3 channel keys and frames ----------------
static const char* kK = "bdef84a9f879569e11b620021648e514511fa4c8caa1e6dfde81cbd575b40a13"
                        "86e17da549ec1158a841bda9668361d09870472a4f99167a62ffd1e1c538bcc9";

TEST(channel_keys) {
  auto K = H(kK);
  ChannelKeys ctl, ev;
  CHECK(derive_channel_keys(K.data(), ChannelKind::Control, ctl));
  CHECK(derive_channel_keys(K.data(), ChannelKind::Events, ev));
  CHECK_EQ(to_hex(ctl.encrypt, 32), std::string("f6f2371fd1cdb49f20f0264ede0aa116318cf96a5b74f3c2e220862d4201d9ee"));
  CHECK_EQ(to_hex(ctl.decrypt, 32), std::string("acf0a1c5b58c4fc4b0f48bfe9dd46b63d66f5b6bc003f485df62f0767c1362e3"));
  CHECK_EQ(to_hex(ev.decrypt, 32), std::string("985bc547cf380a2599ad81b3ef62e6513d27a13c1af81ef85867120cf9c62ec1"));
  CHECK_EQ(to_hex(ev.encrypt, 32), std::string("6f1f23f128e0e493edbb56e06b3e50f8458ab80a7f94eea7ed9b397ef555071d"));
  ChannelKeys sender;
  CHECK(derive_channel_keys(K.data(), ChannelKind::Control, sender, false));
  CHECK(memcmp(sender.encrypt, ctl.decrypt, 32) == 0 && memcmp(sender.decrypt, ctl.encrypt, 32) == 0);
}

TEST(control_frames) {
  auto K = H(kK);
  ChannelKeys ctl;
  derive_channel_keys(K.data(), ChannelKind::Control, ctl);
  const char* pt = "RTSP/1.0 200 OK\r\nCSeq: 1\r\nServer: AirTunes/366.0\r\n\r\n";
  CHECK_EQ(strlen(pt), (size_t)52);
  FrameEncryptor enc;
  enc.set_key(ctl.encrypt);
  std::vector<uint8_t> f0, f1;
  enc.encrypt((const uint8_t*)pt, 52, f0);
  enc.encrypt((const uint8_t*)pt, 52, f1);
  CHECK_EQ(to_hex(f0), std::string("3400215fe19333016d70d401dfd6115fbf630104b3bd278c4945de18271d84477a16001b108aee884f0c6256f404e006dca06abc1337744b8333c28f511d5d06dae773f798fd"));
  CHECK_EQ(to_hex(f1), std::string("3400c29f82a8151a9a44119692e6a189b42e5b106322ed01aac788b79f6dc0eb23877c5551ef719e76fe8666f709049b875094ce21c612775f0892838cbe327f359123d24018"));
  // The sender decrypts them, fed one byte at a time.
  ChannelKeys snd;
  derive_channel_keys(K.data(), ChannelKind::Control, snd, false);
  FrameDecryptor dec;
  dec.set_key(snd.decrypt);
  std::vector<uint8_t> both = f0, out;
  both.insert(both.end(), f1.begin(), f1.end());
  for (uint8_t byte : both) CHECK(dec.feed(&byte, 1, out));
  CHECK_EQ(std::string(out.begin(), out.end()), std::string(pt) + pt);
  // Long messages are split into 1024-byte frames; a flipped bit is fatal.
  std::vector<uint8_t> big(3000, 'x'), frames, back;
  FrameEncryptor e2; e2.set_key(ctl.encrypt);
  e2.encrypt(big.data(), big.size(), frames);
  CHECK_EQ(frames.size(), (size_t)(3000 + 3 * 18));
  FrameDecryptor d2; d2.set_key(snd.decrypt);
  CHECK(d2.feed(frames.data(), frames.size(), back));
  CHECK(back == big);
  frames[100] ^= 1;
  FrameDecryptor d3; d3.set_key(snd.decrypt);
  std::vector<uint8_t> junk;
  CHECK(!d3.feed(frames.data(), frames.size(), junk));
}

// ---------------- A.4 audio packet ----------------
TEST(audio_packet) {
  auto shk = H("404142434445464748494a4b4c4d4e4f505152535455565758595a5b5c5d5e5f");
  auto hdr = H("80e00001000001601234abcd");
  auto pt = H("c0c1c2c3c4c5c6c7c8c9cacbcccdcecf");
  auto tail = H("0102030405060708");
  std::vector<uint8_t> pkt = hdr;
  audio_encrypt(shk.data(), hdr.data(), pt.data(), pt.size(), tail.data(), pkt);
  CHECK_EQ(to_hex(pkt), std::string("80e00001000001601234abcd" "bcb32184d2e5ec0168d18120851446c2"
                                    "cfaf9344ac0b00e768fb3513af8879bb" "0102030405060708"));
  RtpHeader h;
  CHECK(rtp_parse(pkt.data(), pkt.size(), h));
  CHECK(h.marker);
  CHECK_EQ(h.payloadType, 0x60);
  CHECK_EQ(h.seq, 1u);
  CHECK_EQ(h.timestamp, 0x160u);
  CHECK_EQ(h.ssrc, 0x1234abcdu);
  std::vector<uint8_t> out;
  CHECK(audio_decrypt(shk.data(), pkt.data(), pkt.data() + 12, pkt.size() - 12, out));
  CHECK(out == pt);
  pkt[20] ^= 0x40;
  CHECK(!audio_decrypt(shk.data(), pkt.data(), pkt.data() + 12, pkt.size() - 12, out));
  // Buffered layout: 0x0036 length prefix, 0x80 + 23-bit sequence word; AAD unchanged (timestamp + SSRC).
  pkt[20] ^= 0x40;
  std::vector<uint8_t> buf = {0x00, 0x36, 0x80, 0x00, 0x00, 0x01};
  buf.insert(buf.end(), pkt.begin() + 4, pkt.end());
  CHECK_EQ(buf.size(), (size_t)0x36);
  CHECK(buffered_parse(buf.data() + 2, buf.size() - 2, h));
  CHECK_EQ(h.seq, 1u);
  CHECK(audio_decrypt(shk.data(), buf.data() + 2, buf.data() + 14, buf.size() - 14, out));
  CHECK(out == pt);
}

TEST(formats_and_seq) {
  CHECK(format_from_ssrc(0x16000000)->codec == Codec::AAC);
  CHECK_EQ(format_from_ssrc(0x17000000)->rate, 48000);
  CHECK(format_from_ssrc(0x15000000)->codec == Codec::ALAC && format_from_ssrc(0x15000000)->bits == 24);
  CHECK(format_from_ssrc(0x12000000)->rate == 44100);
  CHECK(format_from_ssrc(0) == nullptr);
  CHECK(format_from_ssrc(0x27000000) == nullptr);
  CHECK(format_from_mask(0x40000)->codec == Codec::ALAC);
  CHECK_EQ(seq16_diff(2, 65535), 3);
  CHECK_EQ(seq16_diff(65535, 2), -3);
  CHECK_EQ(seq23_diff(1, 0x7FFFFF), 2);
  CHECK_EQ(seq23_diff(0x7FFFFF, 1), -2);
  CHECK_EQ(ts_diff(10, 0xFFFFFFF0u), 26);
  uint8_t rr[8];
  build_retransmit_request(0x0102, 0xFFFE, 3, rr);
  CHECK_EQ(to_hex(rr, 8), std::string("80d50102fffe0003"));
  uint8_t ta[28] = {0x90, 0xD7, 0, 7, 0, 0, 0x10, 0, 0, 0, 0, 1, 0, 0, 0, 2, 0, 1, 0x2d, 0x47, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
  TimeAnnounce t;
  CHECK(parse_time_announce(ta, 28, t));
  CHECK_EQ(t.rtpNow, 0x1000u);
  CHECK_EQ(t.networkTimeNs, 0x100000002ull);
  CHECK_EQ(t.rtpSent, 0x12d47u);
  CHECK_EQ(t.clockId, 0x1122334455667788ull);
}

// ---------------- A.5 pair-verify M2 ----------------
TEST(pair_verify_m2) {
  Identity id;
  id.deviceId = "AA:BB:CC:DD:EE:FF";
  uint8_t seed[32]; memset(seed, 0x33, 32);
  ed25519_from_seed(seed, id.edPublic, id.edSecret);
  CHECK_EQ(to_hex(id.edPublic, 32), std::string("17cb79fb2b4120f2b1ec65e4198d6e08b28e813feb01e4a400839b85e18080ce"));
  uint8_t ctrlPriv[32], ctrlPub[32], accPriv[32];
  memset(ctrlPriv, 0x11, 32); memset(accPriv, 0x22, 32);
  x25519_public(ctrlPub, ctrlPriv);
  CHECK_EQ(to_hex(ctrlPub, 32), std::string("7b4e909bbe7ffe44c465a220037d608ee35897d31ef972f07f74892cb0f73f13"));
  PairVerify pv(id);
  pv.set_fixed_ephemeral(accPriv);
  Tlv8Writer m1;
  m1.add_u8(kTlvState, 1);
  m1.add(kTlvPublicKey, ctrlPub, 32);
  std::vector<uint8_t> reply;
  CHECK_EQ((int)pv.handle(m1.bytes().data(), m1.bytes().size(), reply), (int)PairVerify::kContinue);
  CHECK_EQ(to_hex(pv.shared_secret(), 32), std::string("9e004098efc091d4ec2663b4e9f5cfd4d7064571690b4bea97ab146ab9f35056"));
  CHECK_EQ(to_hex(reply), std::string("06010203200faa684ed28867b97f4a6a2dee5df8ce974e76b7018e3f22a1c4cf2678570f200565551cd362787ca1830db54b438a316877d5c13b0ede78a61ab7435608f65cdf00cdf34b60d96f39923a11c26960514c09b03a0e2b90536ee36e5d5b3b88877a57a542f2e305008ffdda3336001b7e23d8b7a56a5f3b59602481db182d5f702aefac8b2099b6"));
  uint8_t key[32];
  hkdf_sha512(pv.shared_secret(), 32, "Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info", key, 32);
  CHECK_EQ(to_hex(key, 32), std::string("1629fe1ca955c6333ffcf020cfdfd64e51dd42dfdc22c5801a0e700eabb0566c"));
  // Controller M3: encrypted sub-TLV with its id and a signature (not checked by us); a bad tag gets Error=2.
  Tlv8Writer sub;
  sub.add(kTlvIdentifier, std::string("controller"));
  uint8_t sig[64] = {0};
  sub.add(kTlvSignature, sig, 64);
  std::vector<uint8_t> enc(sub.bytes().size() + 16);
  uint8_t nonce[12];
  nonce_label(nonce, "PV-Msg03");
  aead_seal(key, nonce, nullptr, 0, sub.bytes().data(), sub.bytes().size(), enc.data());
  Tlv8Writer m3;
  m3.add_u8(kTlvState, 3);
  m3.add(kTlvEncryptedData, enc);
  CHECK_EQ((int)pv.handle(m3.bytes().data(), m3.bytes().size(), reply), (int)PairVerify::kDone);
  CHECK_EQ(to_hex(reply), std::string("060104"));
  // again with a corrupted M3
  pv.handle(m1.bytes().data(), m1.bytes().size(), reply);
  enc[3] ^= 1;
  Tlv8Writer m3b;
  m3b.add_u8(kTlvState, 3);
  m3b.add(kTlvEncryptedData, enc);
  CHECK_EQ((int)pv.handle(m3b.bytes().data(), m3b.bytes().size(), reply), (int)PairVerify::kFailed);
  CHECK_EQ(to_hex(reply), std::string("0601040701" "02"));
}

// ---------------- transient pair-setup M1..M4 ----------------
TEST(pair_setup_transient) {
  auto salt = H("0102030405060708090a0b0c0d0e0f10");
  auto a = H("a0a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebf");
  auto b = H("b0b1b2b3b4b5b6b7b8b9babbbcbdbebfc0c1c2c3c4c5c6c7c8c9cacbcccdcecf");
  PairSetup ps;
  ps.set_fixed_values(salt.data(), b.data());
  Tlv8Writer m1;
  m1.add_u8(kTlvState, 1); m1.add_u8(kTlvMethod, 0); m1.add_u8(kTlvFlags, 0x10);
  std::vector<uint8_t> reply;
  CHECK_EQ((int)ps.handle(m1.bytes().data(), m1.bytes().size(), reply), (int)PairSetup::kContinue);
  std::vector<Tlv8Item> items;
  CHECK(tlv8_parse(reply.data(), reply.size(), items));
  CHECK_EQ(tlv8_int(items, kTlvState), 2);
  CHECK(*tlv8_find(items, kTlvSalt) == salt);
  const std::vector<uint8_t>* B = tlv8_find(items, kTlvPublicKey);
  CHECK(B && B->size() == 384);
  // the 384-byte key is two items: 255 + 129
  CHECK_EQ(reply.size(), (size_t)(3 + 18 + 2 + 255 + 2 + 129));
  SrpClient c;
  c.begin("Pair-Setup", "3939", a.data(), a.size());
  c.set_salt_B(salt.data(), 16, B->data(), B->size());
  Tlv8Writer m3;
  m3.add_u8(kTlvState, 3); m3.add(kTlvPublicKey, c.A_padded()); m3.add(kTlvProof, c.M1(), 64);
  CHECK_EQ((int)ps.handle(m3.bytes().data(), m3.bytes().size(), reply), (int)PairSetup::kDone);
  CHECK(tlv8_parse(reply.data(), reply.size(), items));
  CHECK_EQ(tlv8_int(items, kTlvState), 4);
  CHECK(memcmp(tlv8_find(items, kTlvProof)->data(), c.M2(), 64) == 0);
  CHECK_EQ(to_hex(ps.session_key(), 64), std::string(kK));
  // wrong proof
  PairSetup ps2;
  ps2.handle(m1.bytes().data(), m1.bytes().size(), reply);
  CHECK(tlv8_parse(reply.data(), reply.size(), items));
  SrpClient c2;
  c2.begin("Pair-Setup", "3940", a.data(), a.size());   // wrong PIN
  c2.set_salt_B(tlv8_find(items, kTlvSalt)->data(), 16, tlv8_find(items, kTlvPublicKey)->data(), 384);
  Tlv8Writer m3b;
  m3b.add_u8(kTlvState, 3); m3b.add(kTlvPublicKey, c2.A_padded()); m3b.add(kTlvProof, c2.M1(), 64);
  CHECK_EQ((int)ps2.handle(m3b.bytes().data(), m3b.bytes().size(), reply), (int)PairSetup::kFailed);
  CHECK_EQ(to_hex(reply), std::string("060104070102"));
  // non-transient: M2 normally, then Error=2 at M3 (SPEC 3.3)
  PairSetup ps3;
  Tlv8Writer m1n;
  m1n.add_u8(kTlvState, 1); m1n.add_u8(kTlvMethod, 0);
  CHECK_EQ((int)ps3.handle(m1n.bytes().data(), m1n.bytes().size(), reply), (int)PairSetup::kContinue);
  CHECK(tlv8_parse(reply.data(), reply.size(), items));
  SrpClient c3;
  c3.begin("Pair-Setup", "3939", a.data(), a.size());
  c3.set_salt_B(tlv8_find(items, kTlvSalt)->data(), 16, tlv8_find(items, kTlvPublicKey)->data(), 384);
  Tlv8Writer m3c;
  m3c.add_u8(kTlvState, 3); m3c.add(kTlvPublicKey, c3.A_padded()); m3c.add(kTlvProof, c3.M1(), 64);
  CHECK_EQ((int)ps3.handle(m3c.bytes().data(), m3c.bytes().size(), reply), (int)PairSetup::kFailed);
}

TEST(tlv8) {
  Tlv8Writer w;
  std::vector<uint8_t> big(600);
  for (size_t i = 0; i < big.size(); i++) big[i] = (uint8_t)i;
  w.add_u8(kTlvState, 3);
  w.add(kTlvPublicKey, big);
  w.add(kTlvIdentifier, std::string("a"));
  w.separator();
  w.add(kTlvIdentifier, std::string("b"));
  std::vector<Tlv8Item> items;
  CHECK(tlv8_parse(w.bytes().data(), w.bytes().size(), items));
  CHECK_EQ(items.size(), (size_t)4);
  CHECK(items[1].value == big);
  CHECK_EQ(std::string(items[2].value.begin(), items[2].value.end()), std::string("a"));
  CHECK_EQ(std::string(items[3].value.begin(), items[3].value.end()), std::string("b"));
  CHECK_EQ(tlv8_int(items, kTlvState), 3);
  uint8_t trunc[] = {0x06, 0x02, 0x01};
  CHECK(!tlv8_parse(trunc, 3, items));
}

// ---------------- A.6 features, TXT, /info ----------------
static DeviceInfo test_device() {
  DeviceInfo d;
  d.name = "OpenHomeHub";
  d.deviceId = "AA:BB:CC:DD:EE:FF";
  d.model = "OpenHomeHubOrb1,1";
  d.pi = "2e388006-13ba-4041-9a67-25dd4a43d536";
  d.psi = "8c5c2e61-0000-4000-8000-000000000001";
  for (int i = 0; i < 32; i++) d.pk[i] = (uint8_t)i;
  return d;
}

TEST(features) {
  CHECK_EQ(features_txt(kFeaturesFairPlay), std::string("0x405C4A00,0x1C340"));
  CHECK_EQ(features_fex(kFeaturesFairPlay), std::string("AEpcQEDDAQA"));
  CHECK_EQ(features_txt(kFeaturesBit51), std::string("0x405C0A00,0x9C340"));
  CHECK_EQ(features_fex(kFeaturesBit51), std::string("AApcQEDDCQA"));
  CHECK_EQ(kFeaturesFairPlay, 496155701824000ull);
  DeviceInfo d = test_device();
  CHECK_EQ(raop_instance_name(d), std::string("AABBCCDDEEFF@OpenHomeHub"));
  TxtRecord t = airplay_txt(d);
  bool sawPk = false;
  for (auto& kv : t) if (kv.first == "pk") { sawPk = true; CHECK_EQ(kv.second.size(), (size_t)64); }
  CHECK(sawPk);
  auto rd = txt_rdata({{"a", "b"}, {"cd", ""}});
  CHECK_EQ(to_hex(rd), std::string("03613d6203" "63643d"));
  uint8_t u[16] = {0};
  CHECK_EQ(uuid_from_bytes(u), std::string("00000000-0000-4000-8000-000000000000"));
}

TEST(bplist_roundtrip_info) {
  DeviceInfo d = test_device();
  Plist info = info_plist(d, -15.5, "192.0.2.20:50000");
  std::vector<uint8_t> bin = bplist_write(info);
  CHECK(memcmp(bin.data(), "bplist00", 8) == 0);
  Plist back;
  CHECK(bplist_parse(bin.data(), bin.size(), back));
  CHECK_EQ(back.get("deviceID").str(), std::string("AA:BB:CC:DD:EE:FF"));
  CHECK_EQ(back.get("features").as_uint(), kFeaturesBit51);
  CHECK_EQ(back.get("initialVolume").as_real(), -15.5);
  CHECK_EQ(back.get("pk").str().size(), (size_t)32);
  CHECK_EQ(back.get("supportedFormats").get("bufferStream").as_uint(), kBufferStreamFormats);
  CHECK_EQ(back.get("playbackCapabilities").get("supportsInterstitials").as_bool(true), false);
  CHECK_EQ(back.get("audioLatencies").size(), (size_t)2);
  CHECK(bplist_write(back) == bin);   // byte-identical round trip
  // Values that need the 128-bit int form, negative ints, UTF-16 strings, nested containers.
  Plist p = Plist::dict();
  p.set("big", Plist::uinteger(0xF123456789ABCDEFull));
  p.set("neg", Plist::integer(-5));
  p.set("utf", Plist::string("K\xC3\xBC" "che \xF0\x9F\x8E\xB5"));
  Plist arr = Plist::array();
  for (int i = 0; i < 20; i++) arr.push(Plist::integer(i * 1000));
  p.set("arr", arr);
  p.set("date", Plist::date(12.5));
  p.set("t", Plist::boolean(true));
  bin = bplist_write(p);
  CHECK(bplist_parse(bin.data(), bin.size(), back));
  CHECK_EQ(back.get("big").as_uint(), 0xF123456789ABCDEFull);
  CHECK_EQ(back.get("neg").as_int(), -5);
  CHECK_EQ(back.get("utf").str(), std::string("K\xC3\xBC" "che \xF0\x9F\x8E\xB5"));
  CHECK_EQ(back.get("arr").size(), (size_t)20);
  CHECK_EQ(back.get("arr").at(19).as_int(), 19000);
  CHECK(back.get("t").as_bool());
  CHECK(bplist_write(back) == bin);
}

TEST(bplist_hostile) {
  // Truncations and random corruption must fail cleanly (no crash).
  Plist info = info_plist(test_device(), 0, "x");
  std::vector<uint8_t> bin = bplist_write(info);
  Plist out;
  for (size_t n = 0; n < bin.size(); n += 7) bplist_parse(bin.data(), n, out);
  uint32_t seed = 1;
  for (int i = 0; i < 3000; i++) {
    std::vector<uint8_t> c = bin;
    for (int k = 0; k < 4; k++) { seed = seed * 1103515245 + 12345; c[(seed >> 8) % c.size()] = (uint8_t)(seed >> 16); }
    bplist_parse(c.data(), c.size(), out);
  }
  // A self-referencing array (object 0 = array containing object 0) is refused.
  uint8_t cyc[] = {'b', 'p', 'l', 'i', 's', 't', '0', '0', 0xA1, 0x00, 0x08,
                   0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10};
  CHECK(!bplist_parse(cyc, sizeof cyc, out));
  // A shared-reference blow-up (each array holds the next one twice, 30 levels) is refused by depth/node limits.
  std::vector<uint8_t> bomb = {'b', 'p', 'l', 'i', 's', 't', '0', '0'};
  std::vector<uint8_t> offs;
  for (int i = 0; i < 30; i++) { offs.push_back((uint8_t)bomb.size()); bomb.push_back(0xA2); bomb.push_back((uint8_t)(i + 1)); bomb.push_back((uint8_t)(i + 1)); }
  offs.push_back((uint8_t)bomb.size()); bomb.push_back(0x09);
  uint8_t table = (uint8_t)bomb.size();
  bomb.insert(bomb.end(), offs.begin(), offs.end());
  uint8_t tr[32] = {0};
  tr[6] = 1; tr[7] = 1; tr[15] = 31; tr[23] = 0; tr[31] = table;
  bomb.insert(bomb.end(), tr, tr + 32);
  CHECK(!bplist_parse(bomb.data(), bomb.size(), out));
}

// ---------------- RTSP ----------------
TEST(rtsp_parser) {
  RtspParser p(64);
  std::string req = "GET /info RTSP/1.0\r\nCSeq: 3\r\nX-Apple-ProtocolVersion: 1\r\n\r\n"
                    "SETRATEANCHORTIME rtsp://10.0.0.2/123 RTSP/1.0\r\ncontent-length: 5\r\nCSeq: 4\r\n\r\nhello"
                    "POST /big RTSP/1.0\r\nContent-Length: 100\r\nCSeq: 5\r\n\r\n";
  std::string body100(100, 'z');
  std::string all = req + body100 + "OPTIONS * RTSP/1.0\r\nCSeq: 6\r\n\r\n";
  for (char ch : all) CHECK(p.feed((const uint8_t*)&ch, 1));
  RtspMessage m;
  CHECK(p.next(m));
  CHECK_EQ(m.method, std::string("GET"));
  CHECK_EQ(m.uri, std::string("/info"));
  CHECK_EQ(m.header_or("cseq"), std::string("3"));
  CHECK(p.next(m));
  CHECK_EQ(m.method, std::string("SETRATEANCHORTIME"));
  CHECK_EQ(std::string(m.body.begin(), m.body.end()), std::string("hello"));
  CHECK(p.next(m));
  CHECK(m.bodyDropped && m.body.empty() && m.contentLength == 100);
  CHECK(p.next(m));
  CHECK_EQ(m.method, std::string("OPTIONS"));
  CHECK(!p.next(m));
  RtspParser bad;
  std::string junk = "GARBAGE\r\n\r\n";
  CHECK(!bad.feed((const uint8_t*)junk.data(), junk.size()));
  RtspResponse r;
  r.set_text("volume: -15.000000\r\n", "text/parameters");
  std::vector<uint8_t> s = r.serialize("7");
  CHECK_EQ(std::string(s.begin(), s.end()), std::string("RTSP/1.0 200 OK\r\nCSeq: 7\r\nServer: AirTunes/366.0\r\n"
           "Content-Type: text/parameters\r\nContent-Length: 20\r\n\r\nvolume: -15.000000\r\n"));
}

// ---------------- PTP ----------------
TEST(ptp_parse_and_follow) {
  // Sync (two-step) + Follow_Up from clock 0x0011223344556677, seq 9.
  uint8_t sync[44] = {0x10, 0x02, 0, 44, 0, 0, 0x02, 0x08};
  sync[20] = 0x00; sync[21] = 0x11; sync[22] = 0x22; sync[23] = 0x33; sync[24] = 0x44; sync[25] = 0x55; sync[26] = 0x66; sync[27] = 0x77;
  sync[31] = 9; sync[33] = (uint8_t)-3;
  PtpMessage m;
  CHECK(ptp_parse(sync, 44, m));
  CHECK_EQ(m.type, kPtpSync);
  CHECK(m.two_step());
  CHECK_EQ(m.clockId, 0x0011223344556677ull);
  CHECK_EQ(m.logInterval, -3);
  uint8_t fu[44];
  memcpy(fu, sync, 44);
  fu[0] = 0x18;
  // preciseOriginTimestamp = 1000 s + 500 ns, correction 2 ns (2 << 16)
  fu[38] = 0x03; fu[39] = 0xE8; fu[43] = 0xF4; fu[42] = 0x01; fu[13] = 0x02;
  CHECK(ptp_parse(fu, 44, m));
  CHECK_EQ(m.type, kPtpFollowUp);
  CHECK_EQ(m.timestamp_ns(), 1000000000500LL);
  CHECK_EQ(m.correctionNs16 >> 16, 2);

  // Follower against a simulated master: master = local * (1 + 30 ppm) + 5 s, Syncs every 125 ms, one-way delay
  // 2 ms + exponential-ish jitter, a few 40 ms spikes.
  PtpFollower f;
  const double ppm = 30e-6;
  const uint64_t cid = 0xABCDEF;
  int64_t local = 1000000000LL;
  uint32_t rnd = 7;
  int64_t worst = 0;
  for (int i = 0; i < 8 * 120; i++) {   // 2 minutes
    local += 125000000;
    rnd = rnd * 1664525 + 1013904223;
    int64_t delay = 2000000 + (int64_t)((rnd >> 8) % 3000000);   // 2..5 ms
    if (i % 97 == 50) delay += 40000000;
    int64_t sendLocal = local - delay;
    int64_t master = (int64_t)((double)sendLocal * (1 + ppm)) + 5000000000LL;
    PtpMessage s; s.type = kPtpSync; s.flags = 0x0200; s.clockId = cid; s.sequenceId = (uint16_t)i;
    f.on_message(s, local);
    PtpMessage u; u.type = kPtpFollowUp; u.clockId = cid; u.sequenceId = (uint16_t)i;
    u.tsSeconds = (uint64_t)(master / 1000000000LL); u.tsNanos = (uint32_t)(master % 1000000000LL);
    f.on_message(u, local + 1000000);
    if (i > 8 * 30) {   // after 30 s: the estimate is the true offset minus the minimum delay (2 ms), within 1 ms
      int64_t est;
      CHECK(f.local_to_master(cid, local, est));
      int64_t truth = (int64_t)((double)local * (1 + ppm)) + 5000000000LL;
      int64_t err = truth - est - 2000000;
      if (err < 0) err = -err;
      if (err > worst) worst = err;
    }
  }
  CHECK(worst < 1000000);
  auto st = f.stats(local);
  CHECK_EQ(st.size(), (size_t)1);
  CHECK(fabs(st[0].ppm - 30) < 5);
  int64_t back;
  CHECK(f.master_to_local(cid, 7000000000LL, local, back));
  CHECK(!f.master_to_local(0x999, 7000000000LL, local, back));
  printf("    ptp: worst offset error %.3f ms, drift %.2f ppm (true 30)\n", worst / 1e6, st[0].ppm);
}

// ---------------- resampler + drift loop ----------------
TEST(resampler_sine) {
  // 1 kHz at 44.1 kHz -> 48 kHz: the output is a 1 kHz sine of the same amplitude.
  Resampler r;
  r.set_step(44100.0 / 48000.0);
  std::vector<int16_t> in(2 * 44100);
  for (int i = 0; i < 44100; i++) in[2 * i] = in[2 * i + 1] = (int16_t)(10000 * sin(2 * M_PI * 1000 * i / 44100.0));
  std::vector<float> out(2 * 48000);
  size_t got = 0, fed = 0;
  while (got < 47000) {
    if (fed < 44100) fed += r.push(&in[2 * fed], 44100 - fed > 512 ? 512 : 44100 - fed);
    size_t n = r.produce(&out[2 * got], 48000 - got);
    got += n;
    if (!n && fed >= 44100) break;
  }
  CHECK(got > 47000);
  // Compare against the ideal sine at the resampler's position (frame 0 of the input = output frame 0).
  double errMax = 0;
  for (size_t j = 1000; j < 46000; j++) {
    double t = j / 48000.0;
    double ideal = 10000 * sin(2 * M_PI * 1000 * t);
    double e = fabs(out[2 * j] - ideal);
    if (e > errMax) errMax = e;
  }
  printf("    resampler: max error %.1f of 10000 (%.1f dB)\n", errMax, 20 * log10(errMax / 10000));
  CHECK(errMax < 100);   // better than -40 dB with 16 taps
  // read_position tracks input frames
  CHECK(fabs(r.read_position() - got * 44100.0 / 48000.0) < 1.0);
}

TEST(drift_controller) {
  // Input clock 120 ppm fast relative to our output: the loop must settle with |e| < 0.1 ms.
  DriftController c;
  double e = 0.001;   // start 1 ms off
  double pos = 0;
  double worst = 0;
  for (int i = 0; i < 3000; i++) {   // 10 ms steps, 30 s
    double dt = 0.01;
    double eps = c.update(e, dt);
    // desired advances at (1 + 120 ppm), actual at (1 + eps)
    e += (120e-6 - eps) * dt;
    pos += dt;
    if (pos > 20) worst = fmax(worst, fabs(e));
  }
  printf("    drift: |e| after 20 s %.4f ms, eps %.1f ppm\n", worst * 1e3, c.eps() * 1e6);
  CHECK(worst < 0.0001);
  CHECK(fabs(c.eps() - 120e-6) < 10e-6);
}

TEST_MAIN()
