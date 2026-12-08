# Passive-radiator box model for the Cube Music: a Dayton ND65-4 and two bare DMA58-PR in a closed box.
# A lumped Thiele-Small model (driver, two passive radiators moving together, box compliance with leakage), solved at
# each frequency; it gives the far-field level on the desk (half space), the driver's and the radiators' excursion at
# the amplifier's ceiling, the tuning and F3, for a sweep of net volumes, for the amplifier kit (TAS2780 on 9 V) and for
# the board's own amplifier, and the air speed in the grilles and the foot band.
#   uv run --with numpy --with matplotlib python case/cube-music/tools/pr_box.py [out.png]
# Datasheets: ND65-4 https://www.daytonaudio.com/product/63/nd65-4-2-1-2-aluminum-cone-full-range-driver-4-ohm
#             DMA58-PR https://www.daytonaudio.com/images/resources/295-593--dayton-audio-dma58-pr-specification-sheet.pdf
import math
import sys

import numpy as np

RHO, C_AIR = 1.18, 343.0        # rho c2 = 138.8 kPa; the firmware's model uses 141.65 kPa and so tunes 0.5 Hz higher
# ND65-4 (Dayton's datasheet)
RE, LE, BL = 3.5, 0.44e-3, 2.68
MMS, CMS, SD, QMS, FS = 2.5e-3, 1.26e-3, 15.6e-4, 5.56, 89.5
XMAX = 3.5e-3
RMS = 2 * math.pi * FS * MMS / QMS
# DMA58-PR (Dayton's spec sheet): one radiator, bare: the wing nut on its rod is taken off and no mass is added
MMP, CMP, SP, RMP, XMAXP = 6.7e-3, 2.4e-3, 14.5e-4, 0.43, 7.0e-3
N_PR = 2
QL = 15.0                       # box leakage: gasketed and screwed, wire holes puttied; the radiators' surrounds the main path
V_AMP = 7.51 / math.sqrt(2)     # the amplifier kit at the firmware's ceiling: TAS2780 at 15.5 dBV, -1 dBFS, 5.31 V rms
V_BOARD = 2.57                  # the board's own NS4150B at the firmware's ceiling, V rms (the build without the kit)
F = np.geomspace(20, 2000, 2000)
VB_DESIGN = 0.70                # net volume of the Cube Music's box, litres (see the README: 0.60 l of air in CAD with
                                # solid stand-ins for the driver and the radiators, about 0.70 l with their open baskets)
FB_FW = 69.3                    # the firmware's tuning for 0.70 l (its air constants)
HP, HP_ORDER = 0.8 * FB_FW, 4   # the firmware's nd65 cube profile: Butterworth high-pass at 0.8 x fb (55 Hz), 4th order
A_GRILLE = 173 * math.pi * 1.0e-3 ** 2      # one grille: 173 holes D2
A_BAND = 431 * math.pi * 1.0e-3 ** 2        # the foot band: 431 holes D2


def highpass(fc=HP, order=HP_ORDER):
    """Magnitude of a Butterworth high-pass at F (the firmware's protective filter before the amplifier)."""
    r = (F / fc) ** order
    return r / np.sqrt(1 + r ** 2)


def tuning(vb):
    """Box tuning with the two bare radiators, Hz."""
    cab = vb / (RHO * C_AIR ** 2)
    return 1 / (2 * np.pi * math.sqrt(N_PR * MMP / (N_PR / CMP + (N_PR * SP) ** 2 / cab)))


def solve(vb, v=V_AMP, prs=True):
    """Level at 1 m (dB SPL, half space) and peak excursions (mm) of the driver and of each radiator."""
    w = 2 * np.pi * F
    s = 1j * w
    cab = vb / (RHO * C_AIR ** 2)                     # acoustic compliance of the box
    mp = N_PR * MMP
    cp = CMP / N_PR
    rp = N_PR * RMP
    spt = N_PR * SP
    fb = tuning(vb) if prs else 0
    fref = fb if prs else FS
    ral = QL / (2 * np.pi * fref * cab)                # leakage resistance from QL at the tuning
    ybox = s * cab + 1 / ral                           # box: p = -(flow out of the box) / ybox
    zd = s * MMS + RMS + 1 / (s * CMS)
    ze = RE + s * LE
    zp = s * mp + rp + 1 / (s * cp)
    # unknowns per frequency: i, xd, xp (x outward). Equations:
    #   ze i + BL s xd = v
    #   zd s xd = BL i + p SD,   zp s xp = p spt (radiators), p = -s (SD xd + spt xp) / ybox
    xd = np.zeros_like(F, dtype=complex)
    xp = np.zeros_like(F, dtype=complex)
    for k in range(len(F)):
        kb = 1 / ybox[k]
        a = np.array([[ze[k], BL * s[k], 0],
                      [-BL, zd[k] * s[k] + SD * SD * s[k] * kb, SD * spt * s[k] * kb],
                      [0, spt * SD * s[k] * kb, zp[k] * s[k] + spt * spt * s[k] * kb]], dtype=complex)
        if not prs:
            a[2] = [0, 0, 1]
        sol = np.linalg.solve(a, np.array([v, 0, 0], dtype=complex))
        xd[k], xp[k] = sol[1], sol[2]
    u = s * (SD * xd + spt * xp)                       # volume velocity out of the box's radiating surfaces
    p = RHO * s * u / (2 * np.pi * 1.0)                # half space (on a desk), 1 m
    spl = 20 * np.log10(np.abs(p) / 20e-6)            # v is rms, so p is rms
    return spl, np.abs(xd) * math.sqrt(2) * 1e3, np.abs(xp) * math.sqrt(2) * 1e3, fb


def f3(spl):
    ref = np.mean(spl[(F > 300) & (F < 1000)])
    below = np.where(spl < ref - 3)[0]
    below = below[F[below] < 300]
    return F[below[-1]] if len(below) else F[0], ref


def ripple(spl):
    ref = np.mean(spl[(F > 300) & (F < 1000)])
    band = (F > 60) & (F < 300)
    return np.max(spl[band]) - ref


if __name__ == "__main__":
    h = highpass()
    w = 2 * np.pi * F
    print(f"high-pass {HP:.1f} Hz, order {HP_ORDER}; amplifier kit {V_AMP:.2f} V rms, board's amplifier {V_BOARD:.2f} V rms")
    print("net volume | tuning / F3 / peak above the mid level | F3 with the high-pass | peak excursion with the "
          "high-pass, driver / each radiator: amplifier kit | board's amplifier")
    for vb_l in (0.5, 0.6, 0.65, 0.7, 0.75, 0.8):
        spl, xd, xp, fb = solve(vb_l / 1000)
        _, xd_b, xp_b, _ = solve(vb_l / 1000, V_BOARD)
        print(f"  {vb_l:4.2f} l | {fb:5.1f} Hz / {f3(spl)[0]:5.1f} Hz / {ripple(spl):+4.1f} dB | "
              f"{f3(spl + 20 * np.log10(h))[0]:5.1f} Hz | {(xd * h).max():.2f} / {(xp * h).max():.2f} mm | "
              f"{(xd_b * h).max():.2f} / {(xp_b * h).max():.2f} mm")
    vb = VB_DESIGN / 1000
    print(f"closed {VB_DESIGN:.2f} l without radiators: F3 {f3(solve(vb, prs=False)[0])[0]:.1f} Hz")
    for name, volt in (("amplifier kit", V_AMP), ("board's amplifier", V_BOARD)):
        spl, xd, xp, fb = solve(vb, volt)
        mid = f3(spl)[1]
        over = F[xd > XMAX * 1e3]
        print(f"{VB_DESIGN:.2f} l, {name}, {volt:.2f} V rms: tuned {fb:.1f} Hz, {mid:.1f} dB at 1 m from 300 Hz to 1 kHz")
        print(f"  no filter: driver peak {xd.max():.2f} mm at {F[xd.argmax()]:.0f} Hz" +
              (f", beyond Xmax from {over.min():.0f} to {over.max():.0f} Hz" if len(over) else ", within Xmax") +
              f"; each radiator {xp.max():.2f} mm at {F[xp.argmax()]:.0f} Hz")
        xdh, xph = xd * h, xp * h
        overh = F[xdh > XMAX * 1e3]
        print(f"  with the high-pass: driver {xdh.max():.2f} mm at {F[xdh.argmax()]:.0f} Hz" +
              (f", beyond Xmax from {overh.min():.0f} to {overh.max():.0f} Hz" if len(overh) else ", within Xmax") +
              f"; each radiator {xph.max():.2f} mm at {F[xph.argmax()]:.0f} Hz; F3 {f3(spl + 20 * np.log10(h))[0]:.1f} Hz")
        # with the excursion limiter holding the driver at Xmax: the drive is scaled down where the driver would pass it
        lim = np.minimum(1.0, XMAX * 1e3 / np.maximum(xdh, 1e-9))
        print(f"  with the limiter holding the driver at {XMAX * 1e3:.1f} mm: each radiator {(xph * lim).max():.2f} mm")
        vg = (SP * w * xph * lim * 1e-3 / A_GRILLE).max()
        vf = (SD * w * xdh * lim * 1e-3 / A_BAND).max()
        print(f"  peak air speed: {vg:.1f} m/s in each grille ({A_GRILLE * 1e6:.0f} mm2), {vf:.1f} m/s in the foot band "
              f"({A_BAND * 1e6:.0f} mm2)")
    if len(sys.argv) > 1:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        VB = float(sys.argv[2]) / 1000 if len(sys.argv) > 2 else VB_DESIGN / 1000
        spl_a, xd_a, xp_a, fb_a = solve(VB)
        spl_b, xd_b, xp_b, _ = solve(VB, V_BOARD)
        spl_c = solve(VB, prs=False)[0]
        blue, violet, orange, grey = "#257de0", "#6a4ce2", "#f47230", "#8a8a8a"
        plt.rcParams.update({"font.size": 10, "axes.edgecolor": "#999999", "axes.labelcolor": "#191919",
                             "xtick.color": "#666666", "ytick.color": "#666666"})
        fig, (a1, a2) = plt.subplots(1, 2, figsize=(11, 4.2), dpi=150)
        a1.semilogx(F, spl_c, color=orange, lw=2, label="closed box, no radiators")
        a1.semilogx(F, spl_a, color=blue, lw=2, label=f"2 radiators (tuned {fb_a:.0f} Hz)")
        a1.semilogx(F, spl_a + 20 * np.log10(h), color=blue, lw=1.5, ls="--",
                    label=f"with the {HP:.0f} Hz {HP_ORDER}th-order high-pass")
        a1.semilogx(F, spl_b + 20 * np.log10(h), color=grey, lw=1.5, ls="--",
                    label=f"board's own amplifier ({V_BOARD:.2f} V), high-pass")
        a1.set_title(f"Level at 1 m on a desk, {V_AMP:.2f} V rms, {VB * 1000:.2f} l net", loc="left", color="#191919")
        a1.set_ylabel("dB SPL")
        a1.set_ylim(60, 100)
        a2.semilogx(F, xd_a, color=blue, lw=2, label="driver (Xmax 3.5 mm)")
        a2.semilogx(F, xd_a * h, color=blue, lw=1.5, ls="--", label=f"driver with the {HP:.0f} Hz high-pass")
        a2.semilogx(F, xp_a, color=violet, lw=2, label="each radiator (Xmax 7 mm)")
        a2.semilogx(F, xp_a * h, color=violet, lw=1.5, ls="--", label=f"each radiator with the {HP:.0f} Hz high-pass")
        a2.semilogx(F, xd_b * h, color=grey, lw=1.5, ls="--", label="driver, board's own amplifier, high-pass")
        a2.axhline(3.5, color=blue, lw=1, ls=":")
        a2.axhline(7.0, color=violet, lw=1, ls=":")
        a2.set_title(f"Peak excursion at {V_AMP:.2f} V rms, before the limiter", loc="left", color="#191919")
        a2.set_ylabel("mm")
        a2.set_ylim(0, 10)
        for a in (a1, a2):
            a.set_xlim(20, 2000)
            a.set_xlabel("Hz")
            a.grid(True, which="both", color="#e5e5e5", lw=0.6)
            a.legend(frameon=False, loc="lower right" if a is a1 else "upper right")
            for sp in ("top", "right"):
                a.spines[sp].set_visible(False)
        fig.tight_layout()
        fig.savefig(sys.argv[1])
        print("wrote", sys.argv[1])
