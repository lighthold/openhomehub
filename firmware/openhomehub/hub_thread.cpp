// The P4 owns Thread state. The H2 is a serial radio, so starting it must never replace the C6 Wi-Fi firmware.
#include "hub.h"
#if HUB_ENABLED
#include <Arduino.h>
#include <Preferences.h>
#include <esp_openthread_border_router.h>
#include <esp_openthread_lock.h>
#include <esp_openthread_netif_glue.h>
#include <esp_vfs_eventfd.h>
#include <openthread/dataset.h>
#include <openthread/ip6.h>
#include <openthread/thread.h>
#include <mbedtls/platform_util.h>

namespace {
bool started;
bool routing;

bool auto_start(bool enable) {
  Preferences p;
  return p.begin("hub", false) && p.putBool("thread", enable) == 1;
}

bool start_stack() {
  if (started) return true;
  auto* wifi = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (!wifi || !esp_netif_is_netif_up(wifi)) return false;
  esp_vfs_eventfd_config_t events = { .max_fds = 3 };
  if (esp_vfs_eventfd_register(&events) != ESP_OK) return false;
  esp_openthread_set_backbone_netif(wifi);
  static esp_openthread_config_t cfg = { .netif_config = ESP_NETIF_DEFAULT_OPENTHREAD() };
  auto& port = cfg.platform_config;
  port.radio_config.radio_mode = RADIO_MODE_UART_RCP;
  auto& radio = port.radio_config.radio_uart_config;
  radio.port = UART_NUM_1;
  radio.rx_pin = (gpio_num_t)PIN_THREAD_RX;
  radio.tx_pin = (gpio_num_t)PIN_THREAD_TX;
  radio.uart_config.baud_rate = 460800;
  radio.uart_config.data_bits = UART_DATA_8_BITS;
  radio.uart_config.parity = UART_PARITY_DISABLE;
  radio.uart_config.stop_bits = UART_STOP_BITS_1;
  radio.uart_config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  radio.uart_config.source_clk = UART_SCLK_DEFAULT;
  port.host_config.host_connection_mode = HOST_CONNECTION_MODE_NONE;
  port.port_config = { "nvs", 10, 10 };
  started = esp_openthread_start(&cfg) == ESP_OK;
  return started;
}

bool join(otOperationalDatasetTlvs* dataset) {
  // IDF can restart on a missing or incompatible RCP. Disarm before probing to avoid a permanent boot loop.
  if (routing || !auto_start(false) || !start_stack() || !esp_openthread_lock_acquire(pdMS_TO_TICKS(1500))) return false;
  auto* ot = esp_openthread_get_instance();
  bool ready = ot && (!dataset || otDatasetSetActiveTlvs(ot, dataset) == OT_ERROR_NONE)
    && otDatasetIsCommissioned(ot) && esp_openthread_border_router_init() == ESP_OK
    && otIp6SetEnabled(ot, true) == OT_ERROR_NONE && otThreadSetEnabled(ot, true) == OT_ERROR_NONE;
  esp_openthread_lock_release();
  routing = ready;
  if (ready && !auto_start(true)) Serial.println("[thread] enabled until restart only");
  return ready;
}

bool import_dataset(const char* hex) {
  otOperationalDatasetTlvs tlvs{};
  tlvs.mLength = hub::decode(hex, tlvs.mTlvs, sizeof tlvs.mTlvs);
  otOperationalDataset data{};
  const auto& c = data.mComponents;
  const bool valid = tlvs.mLength && otDatasetParseTlvs(&tlvs, &data) == OT_ERROR_NONE &&
    c.mIsActiveTimestampPresent && c.mIsNetworkKeyPresent && c.mIsNetworkNamePresent &&
    c.mIsExtendedPanIdPresent && c.mIsMeshLocalPrefixPresent && c.mIsPanIdPresent &&
    c.mIsChannelPresent && c.mIsPskcPresent && c.mIsSecurityPolicyPresent && c.mIsChannelMaskPresent &&
    !c.mIsPendingTimestampPresent && !c.mIsDelayPresent && data.mChannel >= 11 && data.mChannel <= 26 &&
    (data.mChannelMask & (1UL << data.mChannel));
  bool ok = valid && join(&tlvs);
  mbedtls_platform_zeroize(&data, sizeof data);
  mbedtls_platform_zeroize(&tlvs, sizeof tlvs);
  return ok;
}
}

void hub_thread_begin() {
  Preferences p;
  if (!p.begin("hub", true) || !p.getBool("thread", false)) return;
  p.end();
  if (!join(nullptr)) Serial.println("[thread] startup failed");
}

bool hub_thread_running() { return routing; }

void hub_thread_command(const char* cmd) {
  if (!strcmp(cmd, "STATUS")) {
    if (!routing) { Serial.println("[thread] off"); return; }
    if (!esp_openthread_lock_acquire(pdMS_TO_TICKS(500))) { Serial.println("[thread] busy"); return; }
    auto role = otThreadGetDeviceRole(esp_openthread_get_instance());
    esp_openthread_lock_release();
    Serial.printf("[thread] %s\n", otThreadDeviceRoleToString(role));
  } else if (!strcmp(cmd, "OFF") || !strcmp(cmd, "FORGET")) {
    if (!auto_start(false)) { Serial.println("[thread] could not disable startup"); return; }
    if (*cmd == 'F') {
      if (!start_stack() || !esp_openthread_lock_acquire(pdMS_TO_TICKS(1500))) {
        Serial.println("[thread] could not erase"); return;
      }
      auto* ot = esp_openthread_get_instance();
      bool erased = otThreadSetEnabled(ot, false) == OT_ERROR_NONE && otIp6SetEnabled(ot, false) == OT_ERROR_NONE &&
                    otInstanceErasePersistentInfo(ot) == OT_ERROR_NONE;
      esp_openthread_lock_release();
      if (!erased) { Serial.println("[thread] could not erase"); return; }
    }
    Serial.println("[thread] off, restarting");
    ESP.restart();
  } else if (!strcmp(cmd, "ON") || !strncmp(cmd, "JOIN ", 5)) {
    if (routing) { Serial.println("[thread] already started, use THREAD OFF first"); return; }
    bool ok = *cmd == 'O' ? join(nullptr) : import_dataset(cmd + 5);
    Serial.println(ok ? "[thread] started, check THREAD STATUS for attachment" : "[thread] startup failed");
  }
}
#endif
