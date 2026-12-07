# Passive-radiator box model for the Cube Music: a Dayton ND65-4 and two ND65-PR in a closed box.
# A lumped Thiele-Small model (driver, two passive radiators moving together, box compliance with leakage), solved at
# each frequency; it gives the far-field level on the desk (half space), the driver's and the radiators' excursion at
# the amplifier's full power, the tuning and F3, for a sweep of net volumes and for the radiators with and without the
# add-on weight.
#   uv run --with numpy --with matplotlib python case/cube-music/tools/pr_box.py [out.png]
# Datasheets: ND65-4 https://www.daytonaudio.com/product/63/nd65-4-2-1-2-aluminum-cone-full-range-driver-4-ohm
#             ND65-PR https://www.parts-express.com/Dayton-Audio-ND65-PR-2-1-2-Aluminum-Cone-Passive-Radiator-290-205
import math
import sys

import numpy as np

RHO, C_AIR = 1.18, 343.0
# ND65-4 (Dayton's datasheet)
RE, LE, BL = 3.5, 0.44e-3, 2.68
MMS, CMS, SD, QMS, FS = 2.5e-3, 1.26e-3, 15.6e-4, 5.56, 89.5
XMAX = 3.5e-3
RMS = 2 * math.pi * FS * MMS / QMS
# ND65-PR (Dayton's datasheet): one radiator; it comes with a 4.3 g disc held by a wing nut on a rod on its back
MMP, CMP, SP, RMP, XMAXP = 3.2e-3, 1.45e-3, 15.6e-4, 0.56, 5.0e-3
WEIGHT = 4.3e-3 + 1.0e-3        # the disc and its wing nut (the nut's mass is not published: about 1 g)
N_PR = 2
QL = 15.0                       # box leakage: gasketed and screwed, wire holes puttied; the radiators' surrounds the main path
V_AMP = math.sqrt(2.8 * 4.0)    # NS4150B at 5 V: about 2.8 W into the nominal 4 ohm, 3.35 V rms
F = np.geomspace(20, 2000, 2000)
VB_DESIGN = 0.70                # net volume of the Cube Music's box, litres (see the README: 0.65 modelled with solid
                                # stand-ins for the driver and the radiators, about 0.74 with their open baskets)
HP, HP_ORDER = 56.0, 4          # the firmware's nd65 cube profile: Butterworth high-pass at 0.8 x fb (70 Hz), 4th order


def highpass(fc=HP, order=HP_ORDER):
    """Magnitude of a Butterworth high-pass at F (the firmware's protective filter before the amplifier)."""
    r = (F / fc) ** order
    return r / np.sqrt(1 + r ** 2)


def solve(vb, added=0.0, v=V_AMP, prs=True):
    """Level at 1 m (dB SPL, half space) and peak excursions (mm) of the driver and of each radiator."""
    w = 2 * np.pi * F
    s = 1j * w
    cab = vb / (RHO * C_AIR ** 2)                     # acoustic compliance of the box
    mp = N_PR * (MMP + added)
    cp = CMP / N_PR
    rp = N_PR * RMP
    spt = N_PR * SP
    fb = 1 / (2 * np.pi * math.sqrt(mp / (1 / cp + spt ** 2 / cab))) if prs else 0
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
    print("net volume | F3 / tuning / peak above the mid level, radiators bare | the same with the weights | "
          "max excursion at 2.8 W above 50 Hz, driver / each radiator (weighted)")
    for vb_l in (0.3, 0.4, 0.5, 0.55, 0.6, 0.65, 0.7, 0.8):
        vb = vb_l / 1000
        out = []
        for added in (0.0, WEIGHT):
            spl, xd, xp, fb = solve(vb, added)
            f, _ = f3(spl)
            out.append((f, fb, ripple(spl), xd, xp))
        sl = F > 50
        print(f"  {vb_l:4.2f} l | {out[0][0]:5.1f} Hz / {out[0][1]:5.1f} Hz / {out[0][2]:+4.1f} dB | "
              f"{out[1][0]:5.1f} Hz / {out[1][1]:5.1f} Hz / {out[1][2]:+4.1f} dB | "
              f"{out[1][3][sl].max():.2f} / {out[1][4][sl].max():.2f} mm")
    spl_c, xd_c, _, _ = solve(VB_DESIGN / 1000, prs=False)
    print(f"closed {VB_DESIGN:.2f} l without radiators: F3 {f3(spl_c)[0]:.1f} Hz")
    spl, xd, xp, fb = solve(VB_DESIGN / 1000, WEIGHT)
    over = F[xd > XMAX * 1e3]
    print(f"{VB_DESIGN:.2f} l, weighted: driver beyond Xmax from {over.min():.0f} to {over.max():.0f} Hz, "
          f"peak {xd.max():.2f} mm at {F[xd.argmax()]:.0f} Hz")
    for fc in (50, HP, 60):
        h = highpass(fc)
        print(f"  with a {fc:.0f} Hz {HP_ORDER}th-order high-pass: driver {(xd * h).max():.2f} mm, each radiator "
              f"{(xp * h).max():.2f} mm, F3 {f3(spl + 20 * np.log10(h))[0]:.1f} Hz")
    if len(sys.argv) > 1:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        VB = float(sys.argv[2]) / 1000 if len(sys.argv) > 2 else VB_DESIGN / 1000
        h = highpass()
        spl_w, xd_w, xp_w, fb_w = solve(VB, WEIGHT)
        curves = [("closed box, no radiators", solve(VB, prs=False), "#f47230"),
                  ("2 radiators, bare", solve(VB, 0.0), "#00b894"),
                  ("2 radiators with their weights", (spl_w, xd_w, xp_w, fb_w), "#257de0")]
        plt.rcParams.update({"font.size": 10, "axes.edgecolor": "#999999", "axes.labelcolor": "#191919",
                             "xtick.color": "#666666", "ytick.color": "#666666"})
        fig, (a1, a2) = plt.subplots(1, 2, figsize=(11, 4.2), dpi=150)
        for name, (spl, xd, xp, fb), col in curves:
            a1.semilogx(F, spl, color=col, lw=2, label=name + (f" (tuned {fb:.0f} Hz)" if fb else ""))
        a1.semilogx(F, spl_w + 20 * np.log10(h), color="#257de0", lw=1.5, ls="--",
                    label=f"with weights and the {HP:.0f} Hz {HP_ORDER}th-order high-pass")
        a1.set_title(f"Level at 1 m on a desk, 2.8 W, {VB * 1000:.2f} l net", loc="left", color="#191919")
        a1.set_ylabel("dB SPL")
        a1.set_ylim(60, 100)
        a2.semilogx(F, xd_w, color="#257de0", lw=2, label="driver (Xmax 3.5 mm)")
        a2.semilogx(F, xd_w * h, color="#257de0", lw=1.5, ls="--", label=f"driver with the {HP:.0f} Hz high-pass")
        a2.semilogx(F, xp_w, color="#6a4ce2", lw=2, label="each radiator (Xmax 5 mm)")
        a2.semilogx(F, xp_w * h, color="#6a4ce2", lw=1.5, ls="--", label=f"each radiator with the {HP:.0f} Hz high-pass")
        a2.axhline(3.5, color="#257de0", lw=1, ls=":")
        a2.axhline(5.0, color="#6a4ce2", lw=1, ls=":")
        a2.set_title("Peak excursion at 2.8 W, radiators with their weights", loc="left", color="#191919")
        a2.set_ylabel("mm")
        a2.set_ylim(0, 8)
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
