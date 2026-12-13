#!/usr/bin/env python3
"""Patches a checkout of esp32-arduino-lib-builder (build_p4_matter_libs.sh) so that its ESP32-P4 build
- includes esp-matter (a local copy, pinned to the version the core's ESP32-S3 libraries carry) without CHIPoBLE (on-network commissioning),
- pins every component to the version in pinned_versions.txt (the stock esp32p4-libs versions.txt),
- builds only the v3.x silicon variant (esp32p4, not esp32p4_es), and
- checks out arduino-esp32 at $AR_COMMIT (tools/install-arduino.sh).
Usage: p4_matter_patch.py <lib-builder dir> <esp-matter version>"""
import json
import re
import sys
from pathlib import Path

lb = Path(sys.argv[1])
matter_version = sys.argv[2]

# 1. main/idf_component.yml: esp_matter for the P4, exact versions for everything in versions.txt.
pins = {}
for line in (lb / "pinned_versions.txt").read_text().splitlines():
    name, _, ver = line.partition(":")
    name, ver = name.strip(), ver.strip().split(" ")[0] if ver.strip() else ""
    if "__" in name and ver:                       # espressif__esp_hosted: 2.13.1 -> espressif/esp_hosted
        pins[name.replace("__", "/", 1)] = ver
yml_path = lb / "main" / "idf_component.yml"
yml = yml_path.read_text()
yml, n = re.subn(r'(  espressif/esp_matter:\n    version: )"[^"]*"\n', r'\g<1>"%s"\n    override_path: "../components/espressif__esp_matter"\n' % matter_version, yml)
assert n == 1, "esp_matter entry not found"
# The local esp_matter copy (build_p4_matter_libs.sh): accept the core's esp_wifi_remote 1.x.
em_path = lb / "components" / "espressif__esp_matter" / "idf_component.yml"
em = em_path.read_text()
em, n = re.subn(r'(  espressif/esp_wifi_remote:\n    rules:\n    - if: target in \[esp32p4\]\n    version: )\^0\.7\.0', r"\g<1>'>=0.7.0'", em)
assert n == 1, "esp_wifi_remote constraint not found in esp_matter"
# esp_insights only feeds connectedhomeip's optional tracing (CONFIG_ENABLE_ESP_INSIGHTS_TRACE, off as on the S3), and
# it drags in the RainMaker components, which switch the Arduino RainMaker library on (its headers are not on the
# arduino component's path on the P4): leave it out on the P4.
em, n = re.subn(r'(  espressif/esp_insights:\n    require: public\n    rules:\n    - if: idf_version >=5.0\n    - if: target != esp32h2\n)',
                r'\g<1>    - if: target != esp32p4\n', em)
assert n == 1, "esp_insights dependency not found in esp_matter"
em_path.write_text(em)
yml, n = re.subn(r'target not in \[esp32c2, esp32p4, esp32c61\]', 'target not in [esp32c2, esp32c61]', yml)
assert n == 1, "esp_matter rule not found"
for comp, ver in sorted(pins.items()):
    entry = re.search(r'^  %s:\n((?:    .*\n)*)' % re.escape(comp), yml, re.M)
    if entry:                                      # already a direct dependency: make its version exact
        body = entry.group(1)
        if 'git:' in body:
            continue
        new_body = re.sub(r'    version: .*\n', '    version: "==%s"\n' % ver, body, count=1)
        yml = yml[:entry.start(1)] + new_body + yml[entry.end(1):]
    else:                                          # a transitive one: pin it for the P4 only
        yml += '  %s:\n    version: "==%s"\n    rules:\n      - if: "target in [esp32p4]"\n' % (comp, ver)
yml_path.write_text(yml)

# 2. configs/builds.json: only the v3.x silicon (CHIP_VARIANT=postv3, what arduino_env.sh builds for).
bj_path = lb / "configs" / "builds.json"
bj = json.loads(bj_path.read_text())
bj["targets"] = [t for t in bj["targets"] if t["target"] != "esp32p4" or t.get("chip_variant", "esp32p4") == "esp32p4"]
bj_path.write_text(json.dumps(bj, indent=2) + "\n")

# 3. configs/defconfig.esp32p4: the Matter settings the ESP32-S3 libraries use, minus CHIPoBLE.
with open(lb / "configs" / "defconfig.esp32p4", "a") as f:
    # No CHIPoBLE: the Arduino Matter library's BLE memory handling needs a native BT controller (SOC_BT_SUPPORTED),
    # which the P4 lacks; the boards commission on-network (docs/matter.md).
    f.write("\n# Matter (openhomehub build_p4_matter_libs.sh)\n# CONFIG_ENABLE_CHIPOBLE is not set\n"
            "CONFIG_ESP_MATTER_MAX_DYNAMIC_ENDPOINT_COUNT=32\nCONFIG_ESP_MATTER_MAX_DEVICE_TYPE_COUNT=32\n"
            # esp_matter pulls in esp_insights, whose Kconfig would switch on the Arduino Insights library; arduino's
            # own manifest leaves esp_insights out on the P4, so its headers are not on arduino's include path.
            "# CONFIG_ESP_INSIGHTS_ENABLED is not set\n")

    # Keep Matter on the Wi-Fi interface and start the independent Thread router only after USB setup.
    f.write("""CONFIG_ESP_MATTER_CONTROLLER_ENABLE=y
CONFIG_ESP_MATTER_ENABLE_OPENTHREAD=n
CONFIG_ENABLE_MATTER_OVER_THREAD=n
CONFIG_OPENTHREAD_ENABLED=y
CONFIG_OPENTHREAD_FTD=y
CONFIG_OPENTHREAD_BORDER_ROUTER=y
CONFIG_OPENTHREAD_RADIO_SPINEL_UART=y
CONFIG_OPENTHREAD_TASK_SIZE=8192
CONFIG_OPENTHREAD_CONSOLE_ENABLE=n
CONFIG_OPENTHREAD_CLI=n
CONFIG_OPENTHREAD_PLATFORM_MSGPOOL_MANAGEMENT=y
CONFIG_LWIP_IPV6_FORWARD=y
CONFIG_LWIP_IPV6_NUM_ADDRESSES=12
CONFIG_LWIP_MULTICAST_PING=y
CONFIG_LWIP_NETIF_STATUS_CALLBACK=y
CONFIG_LWIP_HOOK_IP6_INPUT_CUSTOM=y
CONFIG_LWIP_HOOK_IP6_SELECT_SRC_ADDR_CUSTOM=y
CONFIG_LWIP_PPP_SERVER_SUPPORT=y
CONFIG_ESP_SYSTEM_EVENT_TASK_STACK_SIZE=4096
CONFIG_ESP_MATTER_BINDING_TABLE_SIZE=12
CONFIG_MBEDTLS_KEY_EXCHANGE_ECJPAKE=y
""")
common = lb / "configs" / "defconfig.common"
common.write_text(common.read_text().replace("CONFIG_LWIP_HOOK_IP6_SELECT_SRC_ADDR_DEFAULT=y\n", ""))

# 4. tools/install-arduino.sh: use arduino-esp32 at $AR_COMMIT (build_p4_matter_libs.sh fetched it) instead of a
#    branch head; the branch the core was built from (idf-release/v5.5) no longer exists.
ia = lb / "tools" / "install-arduino.sh"
s = ia.read_text()
marker = 'echo "Updating ESP32 Arduino..."\n'
assert marker in s, "install-arduino.sh changed"
s = s.replace(marker, marker + 'if [ -n "$AR_COMMIT" ]; then git -C "$AR_COMPS/arduino" checkout -q "$AR_COMMIT" && exit 0; exit 1; fi\n', 1)
ia.write_text(s)
print("patched %s: esp_matter %s for esp32p4, %d pinned components" % (lb, matter_version, len(pins)))
