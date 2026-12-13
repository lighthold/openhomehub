// Matter accessory: see matter_accessory.h and docs/matter.md.
// The Arduino Matter library wraps esp-matter (Espressif's SDK for Matter, Apache-2.0) and connectedhomeip (the
// Matter SDK, Apache-2.0); both come precompiled with the esp32 core. It compiles to stubs on a core whose libraries
// for this chip have no esp-matter (CONFIG_ESP_MATTER_ENABLE_DATA_MODEL unset: the stock ESP32-P4 libraries).
#include "matter_accessory.h"
#include "hub.h"
#include "config.h"
#include "audio.h"
#include "ui.h"
#include <sdkconfig.h>
#include <Preferences.h>

#ifndef MATTER_ENABLED
#define MATTER_ENABLED 1          // 0 = never start Matter, even where the core has it
#endif

#if MATTER_ENABLED && defined(CONFIG_ESP_MATTER_ENABLE_DATA_MODEL)
#include <Matter.h>
#include <atomic>
#include <app/server/Server.h>
#include <app/server/Dnssd.h>
#include "net.h"   // net_entropy_on()
#include <nvs.h>

// Commissioning over Bluetooth LE (CHIPoBLE) where the core compiled it in. Off by default: every board joins Wi-Fi
// through its own setup page first, so controllers find it on the network (DNS-SD _matterc._udp); BLE keeps the
// NimBLE host and its internal RAM reserved until the device is commissioned. MATTER_BLE=1 to turn it on.
#ifndef MATTER_BLE
#define MATTER_BLE 0
#endif

using namespace chip::app::Clusters;

// Matter's Speaker device type: On/Off is "sound on" (off = muted), Level Control is the volume.
static constexpr uint32_t DEVICE_TYPE_SPEAKER = 0x0022;
static constexpr uint8_t  DEVICE_TYPE_SPEAKER_REV = 1;

// Volume level (0..levels-1) <-> Matter CurrentLevel (1..254): level i is (i+1)/levels of 254; any CurrentLevel maps
// to the nearest level, so a controller's slider lands on one of the firmware's steps.
static uint8_t to_matter(int lvl) { int n = audio_volume_levels(); return (uint8_t)(((lvl + 1) * 254 + n / 2) / n); }
static int to_level(uint8_t m) {
  int n = audio_volume_levels();
  return constrain(((int)m * n + 127) / 254 - 1, 0, n - 1);
}

// Writes from controllers arrive on the CHIP task; the loop task applies them (audio, NVS and the codec are not
// thread safe). -1 = nothing pending.
static std::atomic<int> pendingLevel{-1}, pendingSound{-1};
// When a controller switches the speaker on or off, Matter's Level Control (OnOff feature) first drops CurrentLevel to
// the minimum and then moves it back (connectedhomeip level-control.cpp, the OnOff effect). Those interim levels are
// not volume changes: level writes are ignored for this long after an OnOff write.
static constexpr uint32_t kOnOffLevelQuietMs = 500;
static std::atomic<uint32_t> onOffAtMs{0};   // millis() | 1 of the last OnOff write, 0 = none
static std::atomic<bool> identifyPending{false};

class SpeakerEndpoint : public MatterEndPoint {
public:
  bool begin(uint8_t level, bool on) {
    if (!ensureMatterNode()) return false;
    endpoint_t* ep = endpoint::create(node::get(), ENDPOINT_FLAG_NONE, (void*)this);
    if (!ep) { log_e("speaker endpoint"); return false; }
    endpoint::add_device_type(ep, DEVICE_TYPE_SPEAKER, DEVICE_TYPE_SPEAKER_REV);
    cluster::descriptor::config_t d;
    cluster::descriptor::create(ep, &d, CLUSTER_FLAG_SERVER);
    cluster::identify::config_t id;
    id.identify_type = chip::to_underlying(Identify::IdentifyTypeEnum::kAudibleBeep);
    cluster::identify::create(ep, &id, CLUSTER_FLAG_SERVER);
    cluster::on_off::config_t oo; oo.on_off = on;
    cluster::on_off::create(ep, &oo, CLUSTER_FLAG_SERVER);
    cluster::level_control::config_t lc;
    lc.current_level = level; lc.min_level = 1; lc.max_level = 254;
    cluster_t* lcc = cluster::level_control::create(ep, &lc, CLUSTER_FLAG_SERVER);
    if (lcc) cluster::level_control::feature::on_off::add(lcc);
    setEndPointId(endpoint::get_id(ep));
    started = true;
    return true;
  }
  bool attributeChangeCB(uint16_t ep, uint32_t cluster, uint32_t attr, esp_matter_attr_val_t* val) override {
    if (!started || ep != getEndPointId()) return true;
    if (cluster == OnOff::Id && attr == OnOff::Attributes::OnOff::Id) { pendingSound = val->val.b ? 1 : 0; onOffAtMs = millis() | 1; }
    else if (cluster == LevelControl::Id && attr == LevelControl::Attributes::CurrentLevel::Id && val->val.u8 != 0xFF) {
      uint32_t t = onOffAtMs;
      if (t && millis() - t < kOnOffLevelQuietMs) return true;   // the OnOff effect's interim level: not a volume change
      pendingLevel = to_level(val->val.u8);
    }
    return true;   // accept: the loop applies it, then sync() writes back the level the firmware actually uses
  }
  // Firmware -> Matter. Leaves the attribute alone while it already maps to the same level (no fighting a
  // controller's level transition, no snapping of a slider that is already on the right step).
  void sync(int lvl, bool on) {
    if (!started) return;
    esp_matter_attr_val_t v = esp_matter_invalid(NULL);
    if (getAttributeVal(OnOff::Id, OnOff::Attributes::OnOff::Id, &v) && v.val.b != on) {
      v.val.b = on; updateAttributeVal(OnOff::Id, OnOff::Attributes::OnOff::Id, &v);
    }
    v = esp_matter_invalid(NULL);
    if (getAttributeVal(LevelControl::Id, LevelControl::Attributes::CurrentLevel::Id, &v) &&
        (v.val.u8 == 0xFF || to_level(v.val.u8) != lvl)) {
      v.val.u8 = to_matter(lvl); updateAttributeVal(LevelControl::Id, LevelControl::Attributes::CurrentLevel::Id, &v);
    }
  }
private:
  bool started = false;
};

static SpeakerEndpoint speaker;        // endpoint 1
static MatterOnOffPlugin soundSwitch;  // endpoint 2: "Sound" on/off (Apple Home shows it as an outlet or a switch)
static MatterGenericSwitch button;     // endpoint 3: momentary button
static bool started = false, off = false;
static bool cardShown = false;         // the pairing card is up because of us (boot or a request)
static uint32_t bootCardUntil = 0;     // after start: show the card once the boot commissioning window is open
static std::atomic<bool> commissionedEvent{false}, windowClosedEvent{false};

static void on_volume_change() { if (started) { speaker.sync(audio_volume_level(), !audio_muted()); soundSwitch.setOnOff(!audio_muted()); } }

// A setup code of our own per device (stored once in NVS), instead of the SDK's test default 20202021 / 3840 that
// every development device shares: with the default, anyone on the network could add the device while the
// commissioning window is open. Rules for valid codes: Matter Core Specification 5.1.7.1 (SetupPayload::IsValidSetupPIN).
static bool valid_passcode(uint32_t p) {
  if (p == 0 || p > 99999998) return false;
  if (p == 12345678 || p == 87654321) return false;
  for (uint32_t d = 1; d <= 8; d++) if (p == d * 11111111u) return false;
  return true;
}
static void load_setup_code(uint32_t& passcode, uint16_t& discriminator) {
  Preferences p; p.begin("matter", false);
  passcode = p.getULong("pin", 0); discriminator = p.getUShort("disc", 0xFFFF);
  if (!valid_passcode(passcode) || discriminator > 0xFFF) {
    net_entropy_on();   // no radio on the P4: esp_random() needs the SAR ADC entropy source (net.cpp)
    do passcode = 1 + esp_random() % 99999998u; while (!valid_passcode(passcode));
    discriminator = esp_random() & 0xFFF;
    p.putULong("pin", passcode); p.putUShort("disc", discriminator);
  }
  p.end();
}

static const char* product_name() {
#if defined(BOARD_CUBE)
  return "OpenHomeHub Cube";
#elif defined(BOARD_ORB_MINI)
  return "OpenHomeHub Orb Mini";
#elif defined(BOARD_CUBE_MINI)
  return "OpenHomeHub Cube Mini";
#else
  return "OpenHomeHub Orb";
#endif
}

bool matter_available() { return started; }

void matter_begin() {
  { Preferences p; p.begin("matter", true); off = p.getBool("off", false); p.end(); }
  if (off) { Serial.println("[matter] off (MATTER-ON to start it)"); return; }
  uint32_t pin; uint16_t disc; load_setup_code(pin, disc);
  // Identity in Basic Information. Vendor and product IDs stay the SDK's test IDs (0xFFF1 / 0x8000), which the
  // built-in test attestation certificate (DAC) is issued for: this is an uncertified DIY device.
  Matter.setVendorName("OpenHomeHub (DIY)");
  Matter.setProductName(product_name());
  Matter.setDeviceName(ASSISTANT_NAME);
  { char sn[17]; snprintf(sn, sizeof sn, "%012llX", (unsigned long long)ESP.getEfuseMac()); Matter.setSerialNumber(sn); }
  Matter.setSoftwareVersionString(FW_VERSION);
  Matter.setSetupPasscode(pin);
  Matter.setSetupDiscriminator(disc);
  Matter.setBLECommissioningEnabled(MATTER_BLE);

  int lvl = audio_volume_level(); bool on = !audio_muted();
  if (!speaker.begin(to_matter(lvl), on)) { Serial.println("[matter] ERR speaker endpoint"); return; }
  soundSwitch.begin(on);
  soundSwitch.onChange([](bool v) { pendingSound = v ? 1 : 0; return true; });
  button.begin(MatterGenericSwitch::FEATURE_SIMPLE);
  speaker.onIdentify([](bool active) { if (active) identifyPending = true; return true; });

  Matter.onEvent([](matterEvent_t e, const chip::DeviceLayer::ChipDeviceEvent*) {   // CHIP task: flags only
    if (e == MATTER_COMMISSIONING_COMPLETE) commissionedEvent = true;
    else if (e == MATTER_COMMISSIONING_WINDOW_CLOSED) windowClosedEvent = true;
  });
  Matter.begin();
  if (!Matter.isStackStarted()) { Serial.println("[matter] ERR stack did not start"); return; }
  started = true;
  // Matter restores its stored attributes on start (and may have queued writes meanwhile): the firmware's saved volume
  // and mute win, so drop anything pending and write them back.
  pendingLevel = -1; pendingSound = -1;
  on_volume_change();
  audio_on_volume_change(on_volume_change);
  Serial.printf("[matter] started, %s, pairing code %s\n", Matter.isDeviceCommissioned() ? "commissioned" : "not commissioned",
                Matter.getManualPairingCode().c_str());
  bootCardUntil = millis() + 10000;   // matter_loop shows the code once CHIP has opened its boot window
}

bool matter_commissioned() { return started && Matter.isDeviceCommissioned(); }

bool matter_window_open() {
  if (!started) return false;
  esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
  return chip::Server::GetInstance().GetCommissioningWindowManager().IsCommissioningWindowOpen();
}

bool matter_codes(String& qr, String& manual) {
  if (!started) return false;
  manual = Matter.getManualPairingCode();
  String url = Matter.getOnboardingQRCodeUrl();   // https://project-chip.github.io/...?data=MT%3A...
  int at = url.indexOf("data=");
  if (at < 0 || manual.length() != 11) return false;
  qr = url.substring(at + 5);
  qr.replace("%3A", ":"); qr.replace("%2D", "-"); qr.replace("%2E", "."); qr.replace("%2B", "+");
  manual = manual.substring(0, 4) + "-" + manual.substring(4, 7) + "-" + manual.substring(7);   // 1234-567-8901
  return qr.startsWith("MT:");
}

void matter_open_window() {
  if (!started) return;
  esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
  auto& mgr = chip::Server::GetInstance().GetCommissioningWindowManager();
  if (mgr.IsCommissioningWindowOpen()) return;
  // 15 minutes, the longest a basic window may stay open (Matter Core Specification 5.4.2.3.1). Once commissioned
  // the BLE host is gone, so advertise on the network only.
  CHIP_ERROR err = mgr.OpenBasicCommissioningWindow(chip::System::Clock::Seconds16(900),
      Matter.isDeviceCommissioned() ? chip::CommissioningWindowAdvertisement::kDnssdOnly
                                    : chip::CommissioningWindowAdvertisement::kAllSupported);
  Serial.printf("[matter] commissioning window %s\n", err == CHIP_NO_ERROR ? "open for 15 min" : "FAILED to open");
}

void matter_factory_reset() {
#if HUB_ENABLED
  if (!hub_revoke()) Serial.println("[hub] could not remove targets");
#endif
  Serial.println("[matter] factory reset: forgetting every ecosystem, restarting");
  ui_banner("MATTER RESET");
  delay(300);
  if (started) Matter.decommission();   // esp_matter::factory_reset(): Matter's NVS namespaces only, then a restart
  else { delay(200); ESP.restart(); }
}

void matter_button_press() { if (started && Matter.isDeviceCommissioned()) button.click(); }

// CHIP owns _matter._tcp / _matterc._udp / _matterd._udp in the shared ESP mdns component; anything that calls
// mdns_service_remove_all() deletes them too. This puts them back (on the CHIP thread; safe from any task).
void matter_dnssd_refresh() {
  if (started) chip::DeviceLayer::PlatformMgr().ScheduleWork([](intptr_t) { chip::app::DnssdServer::Instance().StartServer(); });
}

static uint32_t cardRequestAt = 0;   // matter_request_card: show the card when the voice session has ended
void matter_request_card() { if (started) cardRequestAt = millis() | 1; }

static void show_card() {
  matter_open_window();
  String qr, code;
  if (matter_codes(qr, code)) { ui_matter_card(true, qr.c_str(), code.c_str()); cardShown = true; }
}

void matter_loop() {
  if (!started) return;
  int s = pendingSound.exchange(-1);
  if (s >= 0) audio_set_muted(s == 0);
  int l = pendingLevel.exchange(-1);
  if (l >= 0 && l != audio_volume_level()) audio_set_volume_level(l, true, false);   // tick, but a muted orb stays muted
  else if (l >= 0) on_volume_change();
  if (identifyPending.exchange(false)) audio_chime(0);
  if (cardRequestAt && millis() - cardRequestAt > 60000) cardRequestAt = 0;   // the session never went idle
  else if (cardRequestAt && ui_get_state() == UI_IDLE) { cardRequestAt = 0; show_card(); }
  // Not added to any ecosystem yet: show the code while the commissioning window CHIP opens at boot is open (15 min).
  static uint32_t lastBootCheck = 0;
  if (bootCardUntil && millis() - lastBootCheck > 1000) {
    lastBootCheck = millis();
    if ((int32_t)(millis() - bootCardUntil) > 0 || Matter.isDeviceCommissioned()) bootCardUntil = 0;
    else if (matter_window_open()) {
      bootCardUntil = 0;
      String qr, code;
      if (matter_codes(qr, code)) { ui_matter_card(true, qr.c_str(), code.c_str()); cardShown = true; }
    }
  }
  if (commissionedEvent.exchange(false)) {
    Serial.printf("[matter] commissioned (%u fabric(s))\n", (unsigned)chip::Server::GetInstance().GetFabricTable().FabricCount());
    if (cardShown) { ui_matter_card(false, "", ""); cardShown = false; }
    audio_chime(0);
    on_volume_change();
  }
  if (windowClosedEvent.exchange(false) && cardShown) { ui_matter_card(false, "", ""); cardShown = false; }
}

void matter_serial_command(const String& line) {
  if (line == "MATTER?") {
    String qr, code; bool ok = matter_codes(qr, code);
    Serial.printf("[matter] %s commissioned %d (%u fabrics) window %d online %d code %s qr %s\n",
                  off ? "off" : started ? "running" : "not started", (int)matter_commissioned(),
                  started ? (unsigned)chip::Server::GetInstance().GetFabricTable().FabricCount() : 0u,
                  (int)matter_window_open(), (int)(started && Matter.isOnline()), ok ? code.c_str() : "-", ok ? qr.c_str() : "-");
    nvs_stats_t st;   // the "nvs" partition holds Wi-Fi, settings and every fabric: watch how full it gets
    if (nvs_get_stats(NULL, &st) == ESP_OK)
      Serial.printf("[matter] nvs entries used %u of %u (free %u), namespaces %u\n", (unsigned)st.used_entries,
                    (unsigned)st.total_entries, (unsigned)st.free_entries, (unsigned)st.namespace_count);
  } else if (line == "MATTER-PAIR") {
    show_card();
  } else if (line == "MATTER-RESET") {
    matter_factory_reset();
  } else if (line == "MATTER-OFF" || line == "MATTER-ON") {
    Preferences p; p.begin("matter", false); p.putBool("off", line == "MATTER-OFF"); p.end();
    Serial.printf("[matter] OK %s after a restart\n", line == "MATTER-OFF" ? "off" : "on"); delay(300); ESP.restart();
  }
}

// Screen gestures (ui.cpp): hold 1 s and let go before 5 s = the Matter button; hold 5 s = pairing card; on the card, hold
// 10 s = Matter factory reset. Called from the loop with ui_hold_event()'s result.
void matter_hold(int ev) {
  if (!started) return;
  if (ev == HOLD_PRESS) {
    if (Matter.isDeviceCommissioned()) { matter_button_press(); audio_chime(2); Serial.println("[matter] button pressed"); }
    else show_card();             // nothing listens to the button yet: show how to add the device instead
  } else if (ev == HOLD_LONG) show_card();
  else if (ev == HOLD_RESET) matter_factory_reset();
}

#else   // no esp-matter in this core's libraries for this chip (or MATTER_ENABLED 0)

bool matter_available() { return false; }
void matter_begin() { Serial.println("[matter] not in this build (docs/matter.md)"); }
void matter_loop() {}
bool matter_commissioned() { return false; }
bool matter_window_open() { return false; }
bool matter_codes(String&, String&) { return false; }
void matter_open_window() {}
void matter_request_card() {}
void matter_dnssd_refresh() {}
void matter_factory_reset() {}
void matter_button_press() {}
void matter_hold(int) {}
void matter_serial_command(const String& line) {
  if (line.startsWith("MATTER")) Serial.println("[matter] ERR not in this build (docs/matter.md)");
}
#endif
