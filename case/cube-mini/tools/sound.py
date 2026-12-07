# Closed-box numbers for the Cube Mini's Visaton BF 32 (8 ohm) in the pod, and the sound chamber under it.
# The box's air is SolidCraft's measurement (README, Sound): a D49 cylinder from the seat to the deck, less the pod's
# bosses, the deck screws and the driver stand-in, which is solid (a real basket is open and displaces less, so the
# box is between BOX_MIN and BOX_MAX). Run: python3 sound.py
import math

C_AIR = 343.0                       # m/s
# Thiele/Small values. Visaton publishes only fs (280 Hz) for the BF 32; the rest is from hifisound.de's listing of
# the 8 ohm BF 32 (fs 280 Hz, Qts 1.2, Vas 0.026 l). KLANG+TON 3/2019 measured the 4 ohm BF 32 S at fs 302 Hz,
# Qts 1.12, Vas 0.03 l, which is the second set.
DRIVERS = {"BF 32 8 ohm (hifisound.de)": (280.0, 1.2, 26.0), "BF 32 S 4 ohm (KLANG+TON)": (302.0, 1.12, 30.0)}
BOX_MIN, BOX_MAX = 24.6, 28.0      # ml: the solid stand-in, and with the basket displacing about 3.5 ml less
CHAMBER = 14.1                      # ml, under the seat (SolidCraft)
HOLES, HOLE_R, WALL = 136, 0.9, 2.0 # grille holes: count, radius and wall (mm)


def closed_box(fs, qts, vas, vb):
    a = vas / vb
    fc, qtc = fs * math.sqrt(1 + a), qts * math.sqrt(1 + a)
    x = 1 / (2 * qtc * qtc) - 1
    f3 = fc * math.sqrt(x + math.sqrt(x * x + 1))
    peak = 20 * math.log10(qtc * qtc / math.sqrt(qtc * qtc - 0.25)) if qtc > 1 / math.sqrt(2) else 0.0
    fpk = fc / math.sqrt(1 - 1 / (2 * qtc * qtc)) if qtc > 1 / math.sqrt(2) else float("nan")
    return fc, qtc, f3, peak, fpk


def report():
    for name, (fs, qts, vas) in DRIVERS.items():
        for vb in (BOX_MIN, BOX_MAX):
            fc, qtc, f3, peak, fpk = closed_box(fs, qts, vas, vb)
            print(f"{name}, {vb:.1f} ml: fc {fc:.0f} Hz, Qtc {qtc:.2f}, peak +{peak:.1f} dB at {fpk:.0f} Hz, "
                  f"-3 dB at {f3:.0f} Hz")
    area = HOLES * math.pi * HOLE_R ** 2
    l_eff = (WALL + 1.7 * HOLE_R) / 1000                     # each hole: the wall and both end corrections
    f_h = C_AIR / (2 * math.pi) * math.sqrt(area * 1e-6 / (CHAMBER * 1e-6 * l_eff))
    print(f"grille: {HOLES} holes, {area:.0f} mm2 open (cone Sd 470 mm2: {area / 470:.0%}); "
          f"chamber {CHAMBER} ml resonates near {f_h / 1000:.1f} kHz")


if __name__ == "__main__":
    report()
