#!/bin/zsh
# Sends Wi-Fi credentials to the device over USB: tools/wifi-setup.sh [SSID]
# The device takes them with its serial command WIFI {"ssid":..,"pass":..} (firmware/openhomehub/net.cpp), stores them
# in its flash and restarts to connect. The password is read hidden and passed to Python through the environment (not
# the command line), then over the cable. Nothing is written to disk or logged.
# The port is found by its USB product name ("USB JTAG/serial debug unit": the ESP32-P4 port labelled "USB", the XIAO's
# USB-C); set DEVICE_PORT=/dev/cu.usbmodemXXXX when more than one device is plugged in. Needs uv (pyserial) or python3
# with pyserial.
set -eu
ssid="${1:-}"
[[ -n "$ssid" ]] || { print -n "Wi-Fi name: "; read -r ssid; }
print -n "Password (empty for an open network): "; read -rs pass; print
export WIFI_SSID="$ssid" WIFI_PASS="$pass" DEVICE_PORT="${DEVICE_PORT:-}"
py=(python3 -I)
command -v uv >/dev/null 2>&1 && py=(uv run -q --with pyserial==3.5 python3 -I)
"${py[@]}" - <<'PY'
import json, os, sys, time
import serial
from serial.tools import list_ports
port = os.environ["DEVICE_PORT"]
if not port:
    found = sorted({p.device for p in list_ports.comports()
                    if "jtag" in f"{p.product} {p.description}".lower() and "/cu." in p.device})
    if len(found) != 1:
        sys.exit(f"found {len(found)} devices ({', '.join(found) or 'none'}): plug in one, or set DEVICE_PORT")
    port = found[0]
ssid, pw = os.environ["WIFI_SSID"], os.environ["WIFI_PASS"]
if not 1 <= len(ssid.encode()) <= 32: sys.exit("the Wi-Fi name must be 1 to 32 bytes")
if pw and not 8 <= len(pw) <= 63: sys.exit("a WPA password has 8 to 63 characters")
with serial.Serial(port, 115200, timeout=0.2) as s:
    time.sleep(0.3); s.reset_input_buffer()
    s.write(b"WIFI " + json.dumps({"ssid": ssid, "pass": pw}).encode() + b"\n")
    buf, t = b"", time.time()
    while time.time() - t < 5:
        buf += s.read(512)
        for line in buf.decode(errors="replace").splitlines():
            if line.startswith("[wifi] OK") or line.startswith("[wifi] ERR"):
                print(f"{port}: {line}"); sys.exit(0 if " OK" in line else 1)
sys.exit(f"{port}: no answer from the device (is it running the OpenHomeHub firmware?)")
PY
