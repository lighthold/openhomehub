# Closed-box estimate for the Visaton BF 32 (8 ohm) in the Cube Mini's speaker box.
#
# Thiele/Small values: Visaton's data sheet (BF 32, 09/2024) gives fs = 280 Hz, 2 W rated / 5 W max, 78 dB (1 W, 1 m),
# 150 to 20000 Hz; the full set (Qts, Vas, ...) is from hifisound.de's listing of the same driver:
#   https://www.visaton.de/sites/default/files/dd_product/BF%2032_2242_2243_0924_0.pdf
#   https://www.hifisound.de/Do-it-yourself-Products/Speaker-Drivers/Fullrange-Speakers/Visaton-BF-32-Mini-full-range.html
# Some shops list fs = 220 Hz for older batches; the table below shows both.
#
# Closed box (sealed, second-order high-pass): alpha = Vas / Vb, fc = fs * sqrt(1 + alpha), Qtc = Qts * sqrt(1 + alpha).
# Response relative to the driver's passband: |H| = (f/fc)^2 / sqrt((1 - (f/fc)^2)^2 + ((f/fc)/Qtc)^2).
# Leaks, the 5 mm chamber under the baffle and the slots in the sides and the back are not modelled; they shape the top end
# (above about 5 kHz) more than the bass.
#
# Usage: python3 sound.py [checks.json]   (the box's net air volume comes from checks.py's SolidCraft measurement)
import json
import math
import sys

FS, QTS, VAS_CM3 = 280.0, 1.2, 26.0
QES, QMS, RE, SD_CM2, MMS_G, BL = 2.2, 2.5, 7.1, 4.7, 0.39, 1.5
SPL_1W = 78.0                 # dB, 1 W / 1 m (Visaton)
VB_NET_CM3 = None             # read from checks.json

if len(sys.argv) > 1:
    with open(sys.argv[1]) as f:
        VB_NET_CM3 = json.load(f)["box_air_mm3"]["net"] / 1000
if VB_NET_CM3 is None:
    raise SystemExit("usage: python3 sound.py work/checks.json")


def box(fs, vb):
    a = VAS_CM3 / vb
    return fs * math.sqrt(1 + a), QTS * math.sqrt(1 + a)


def gain_db(f, fc, q):
    x = f / fc
    return 20 * math.log10(x * x / math.sqrt((1 - x * x) ** 2 + (x / q) ** 2))


def f3(fc, q):
    lo, hi = fc / 10, fc * 10
    for _ in range(80):
        mid = math.sqrt(lo * hi)
        if gain_db(mid, fc, q) < -3:
            lo = mid
        else:
            hi = mid
    return mid


print(f"net air in the box: {VB_NET_CM3:.1f} cm3 (Vas {VAS_CM3:.0f} cm3, alpha {VAS_CM3 / VB_NET_CM3:.2f})")
for fs in (FS, 220.0):
    fc, q = box(fs, VB_NET_CM3)
    peak = max(gain_db(f, fc, q) for f in [fc * 1.01 ** k for k in range(-200, 400)])
    print(f"fs {fs:.0f} Hz: fc {fc:.0f} Hz, Qtc {q:.2f}, F3 {f3(fc, q):.0f} Hz, peak {peak:+.1f} dB")
fc, q = box(FS, VB_NET_CM3)
print("response (fs 280 Hz), dB relative to the passband:")
for f in (150, 200, 250, 300, 350, 400, 500, 700, 1000, 2000):
    print(f"  {f:5d} Hz  {gain_db(f, fc, q):+6.1f}")
# loudness: the board's NS4150B amplifier gives 1.7 W into 8 ohm at 5 V and 10 % THD (its data sheet, which gives
# 2.8 W into 4 ohm; README, Sound); the BF 32 is rated 2 W, so the amplifier, not the driver, sets the limit
P_AMP = 1.7
print(f"SPL at 1 m, {P_AMP} W: at most about {SPL_1W + 10 * math.log10(P_AMP):.0f} dB in the passband")
