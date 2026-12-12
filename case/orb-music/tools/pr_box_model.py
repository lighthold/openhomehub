#!/usr/bin/env python3
"""Thiele-Small model of the Orb Music speaker: one Dayton ND65-4 in a sealed box with two bare DMA58-PR radiators.

Lumped-element model (Small, "Passive-radiator loudspeaker systems", JAES 1974): driver (Re, Le, Bl, Mms, Cms, Rms),
box compliance Vb with leakage losses Ql, two passive radiators moving in phase (Mmp, Cmp, Rmp each, nothing added to
their rods), radiation into half space (the Orb stands on a desk). Solves the coupled equations at each frequency for
the driver and radiator excursions and the far-field pressure at 1 m, at the firmware's ceiling for the amplifier kit
(TAS2780 on 9 V) and for the board's own amplifier, behind the firmware's protective high-pass.

    python3 case/orb-music/tools/pr_box_model.py                 # the table for the chosen box
    python3 case/orb-music/tools/pr_box_model.py --sweep         # tuning, F3 and excursion over the box volume
    python3 case/orb-music/tools/pr_box_model.py --svg out.svg   # response chart
    python3 case/orb-music/tools/pr_box_model.py --hpf 0         # without the high-pass
    python3 case/orb-music/tools/pr_box_model.py --hpf 59 --hpf-order 2

Only the standard library is used.
"""
import argparse
import math

RHO, C = 1.20, 343.0            # air at 20 °C: rho c2 = 141.2 kPa (the firmware's model uses 141.65 kPa: +0.1 Hz)
P_REF = 20e-6

# Dayton Audio ND65-4 (datasheet 290-204)
DRV = dict(Re=3.5, Le=0.44e-3, Fs=89.5, Qms=5.56, Qes=0.68, Mms=2.5e-3, Cms=1.26e-3, Sd=15.6e-4, Bl=2.68, Xmax=3.5e-3)
# Dayton Audio DMA58-PR (spec sheet 295-593), per radiator, "with no additional mass": the wing nut on the rod is
# taken off. The suspension's stiffness comes from Fs and Mms, as in the firmware (the sheet's rounded Cms is 2.4 mm/N).
PR = dict(Fs=39.8, Qms=3.93, Mms=6.7e-3, Sd=14.5e-4, Rms=0.43, Xmax=7e-3)
PR["Cms"] = 1 / ((2 * math.pi * PR["Fs"]) ** 2 * PR["Mms"])

# The firmware's ceiling (-1 dBFS) in volts rms at the speaker: the amplifier kit (Pimoroni TAS2780 module at
# 15.5 dBV on 9 V: 7.51 V peak) and the board's own NS4150B (3.63 V peak). docs/sound.md has the gain staging.
V_KIT, V_BOARD = 7.51 / math.sqrt(2), 3.63 / math.sqrt(2)
# The firmware's limiter holds the driver at 90 % of Xmax and the radiators at 90 % of theirs.
LIM_DRV, LIM_PR = 0.9 * DRV["Xmax"], 0.9 * PR["Xmax"]
# Open areas of the case (README, design numbers), for the air speed.
A_GRILLE, A_EXIT, A_RING = 127 * math.pi * (1.525e-3 ** 2), 936e-6, 784e-6

HPF, HPF_ORDER = None, 4   # corner (None: 0.8 x the tuning, as the firmware's nd65 profile; 0: none), Butterworth order
VB_DEFAULT = 0.58          # litres: the box's net volume from CAD (README); the firmware's profile says 0.59


def hpf_corner(vb):
    return 0.8 * tuning(vb) if HPF is None else HPF


def hpf_gain(f, fc):
    """Butterworth high-pass of order 2 or 4 (the firmware's is 4th order)."""
    if fc <= 0:
        return 1.0
    s_ = 1j * f / fc
    if HPF_ORDER == 2:
        return s_ * s_ / (s_ * s_ + math.sqrt(2) * s_ + 1)
    g = 1.0
    for k in (1, 2):   # two biquads with Q = 1 / (2 cos((2k - 1) pi / 8)): 0.541 and 1.307
        g *= s_ * s_ / (s_ * s_ + 2 * math.cos((2 * k - 1) * math.pi / 8) * s_ + 1)
    return g


def solve(f, vb, mp_add=0.0, n_pr=2, ql=15.0, volts=2.83, fc=0.0):
    """Return (spl_dB, xd_peak_m, xp_peak_m, |Z|) at frequency f for net box volume vb (m^3)."""
    volts = volts * hpf_gain(f, fc)
    w = 2 * math.pi * f
    s = 1j * w
    d = DRV
    rms_d = 1 / (2 * math.pi * d["Fs"] * d["Qms"] * d["Cms"])
    mmp = PR["Mms"] + mp_add
    # box: pressure from volume change, with a leakage resistance set by Ql at the box tuning
    cab = vb / (RHO * C ** 2)
    kp = 1 / PR["Cms"] + n_pr * PR["Sd"] ** 2 / cab
    wb = math.sqrt(kp / mmp)
    ral = ql / (wb * cab)
    yb = s * cab + 1 / ral                 # box admittance: volume velocity -> pressure
    # unknowns: current i, driver velocity vd, radiator velocity vp (outward positive)
    # pressure in the box pb = -(Sd vd + n Sp vp) / yb
    zm_d = s * d["Mms"] + rms_d + 1 / (s * d["Cms"])
    zm_p = s * mmp + PR["Rms"] + 1 / (s * PR["Cms"])
    sd, sp = d["Sd"], PR["Sd"]
    ze = d["Re"] + s * d["Le"]
    # equations:
    #   ze i + Bl vd = V
    #   zm_d vd = Bl i + sd pb  ->  zm_d vd - Bl i + sd (sd vd + n sp vp)/yb = 0
    #   zm_p vp = sp pb         ->  zm_p vp + sp (sd vd + n sp vp)/yb = 0
    a = [[ze, d["Bl"], 0],
         [-d["Bl"], zm_d + sd * sd / yb, n_pr * sd * sp / yb],
         [0, sp * sd / yb, zm_p + n_pr * sp * sp / yb]]
    b = [volts, 0, 0]
    i, vd, vp = gauss(a, b)
    u = sd * vd + n_pr * sp * vp          # net volume velocity out of the cabinet
    p = RHO * s * u / (2 * math.pi * 1.0)  # half space, 1 m
    spl = 20 * math.log10(max(abs(p), 1e-12) / P_REF)  # volts are rms, so p is rms
    return spl, abs(vd / s) * math.sqrt(2), abs(vp / s) * math.sqrt(2), abs(volts / i) if abs(i) else float("inf")


def gauss(a, b):
    n = len(b)
    m = [row[:] + [b[k]] for k, row in enumerate(a)]
    for c in range(n):
        piv = max(range(c, n), key=lambda r: abs(m[r][c]))
        m[c], m[piv] = m[piv], m[c]
        for r in range(n):
            if r != c:
                fct = m[r][c] / m[c][c]
                for k in range(c, n + 1):
                    m[r][k] -= fct * m[c][k]
    return [m[r][n] / m[r][r] for r in range(n)]


def freqs(lo=20, hi=2000, per_oct=48):
    n = int(math.log2(hi / lo) * per_oct) + 1
    return [lo * 2 ** (k / per_oct) for k in range(n)]


def tuning(vb, mp_add=0.0, n_pr=2):
    """Box tuning in Hz: the radiators' mass on their own suspensions and the box's air spring."""
    cab = vb / (RHO * C ** 2)
    kp = 1 / PR["Cms"] + n_pr * PR["Sd"] ** 2 / cab
    return math.sqrt(kp / (PR["Mms"] + mp_add)) / (2 * math.pi)


def summary(vb, volts, fc=0.0, mp_add=0.0):
    fs = freqs()
    rows = [(f,) + solve(f, vb, mp_add, volts=volts, fc=fc) for f in fs]
    mid = [r for r in rows if 400 <= r[0] <= 800]
    ref = sum(r[1] for r in mid) / len(mid)
    f3 = next((r[0] for r in rows if r[1] >= ref - 3), None)
    f6 = next((r[0] for r in rows if r[1] >= ref - 6), None)
    f10 = next((r[0] for r in rows if r[1] >= ref - 10), None)
    peak = max((r for r in rows if r[0] < 400), key=lambda r: r[1])
    xd = max(rows, key=lambda r: r[2])
    xp = max(rows, key=lambda r: r[3])
    return dict(ref=ref, f3=f3, f6=f6, f10=f10, peak=peak, xd=xd, xp=xp, rows=rows)


def limited(s):
    """Radiator peak and air speeds with the firmware's limiter holding the driver and the radiators at their limits."""
    xp_max = v_grille = v_exit = v_ring = 0.0
    for f, _, xd, xp, _ in s["rows"]:
        k = min(1.0, LIM_DRV / max(xd, 1e-12), LIM_PR / max(xp, 1e-12))
        w = 2 * math.pi * f
        xp_max = max(xp_max, xp * k)
        v_grille = max(v_grille, PR["Sd"] * w * xp * k / A_GRILLE)
        v_exit = max(v_exit, DRV["Sd"] * w * xd * k / A_EXIT)
        v_ring = max(v_ring, DRV["Sd"] * w * xd * k / A_RING)
    return xp_max, v_grille, v_exit, v_ring


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--vb", type=float, default=VB_DEFAULT, help="net box volume, litres")
    ap.add_argument("--sweep", action="store_true")
    ap.add_argument("--svg")
    ap.add_argument("--hpf", type=float, default=None,
                    help="Butterworth high-pass corner in Hz (default: 0.8 x the tuning, as the firmware; 0: none)")
    ap.add_argument("--hpf-order", type=int, choices=(2, 4), default=4, help="its order (the firmware's is 4)")
    args = ap.parse_args()
    global HPF, HPF_ORDER
    HPF, HPF_ORDER = args.hpf, args.hpf_order
    if args.sweep:
        print("Vb_l  fb_Hz  F3_Hz  F3hp_Hz  bump_dB@Hz   kit, behind the high-pass: xd_mm@Hz  xp_mm@Hz   board: xd_mm  xp_mm")
        for vb in (0.45, 0.50, 0.55, 0.57, 0.58, 0.59, 0.60, 0.65, 0.75, 0.85, 1.0):
            fc = hpf_corner(vb / 1000)
            s0 = summary(vb / 1000, V_KIT)
            s = summary(vb / 1000, V_KIT, fc)
            sb = summary(vb / 1000, V_BOARD, fc)
            print(f"{vb:4.2f}  {tuning(vb/1000):5.1f}  {s0['f3']:5.1f}  {s['f3']:6.1f}"
                  f"  {s0['peak'][1]-s0['ref']:+5.1f}@{s0['peak'][0]:5.1f}"
                  f"   {s['xd'][2]*1e3:4.2f}@{s['xd'][0]:5.1f}  {s['xp'][3]*1e3:4.2f}@{s['xp'][0]:5.1f}"
                  f"   {sb['xd'][2]*1e3:4.2f}  {sb['xp'][3]*1e3:4.2f}")
        return
    vb = args.vb / 1000
    fc = hpf_corner(vb)
    fb = tuning(vb)
    print(f"Net box volume {args.vb:.2f} l, two bare DMA58-PR (6.7 g each): tuning fb = {fb:.1f} Hz")
    s1 = summary(vb, 2.83)
    print(f"  sensitivity 2.83 V / 1 m, half space, 400-800 Hz: {s1['ref']:.1f} dB")
    print(f"  no filter: F3 {s1['f3']:.1f} Hz, F6 {s1['f6']:.1f} Hz, F10 {s1['f10']:.1f} Hz,"
          f" largest bass bump {s1['peak'][1]-s1['ref']:+.1f} dB at {s1['peak'][0]:.0f} Hz")
    if fc > 0:
        sh = summary(vb, 2.83, fc)
        print(f"  behind the {fc:.0f} Hz high-pass (order {HPF_ORDER}): F3 {sh['f3']:.1f} Hz, F6 {sh['f6']:.1f} Hz,"
              f" F10 {sh['f10']:.1f} Hz")
    for name, volts in (("amplifier kit", V_KIT), ("board's own amplifier", V_BOARD)):
        s0 = summary(vb, volts)
        s = summary(vb, volts, fc)
        print(f"\n{name} at the firmware's ceiling, {volts:.2f} V rms ({volts**2/DRV['Re']:.1f} W into {DRV['Re']} ohm):"
              f" {s['ref']:.1f} dB at 1 m from 400 to 800 Hz")
        print(f"  no filter, 20 Hz up: driver {s0['xd'][2]*1e3:.2f} mm peak at {s0['xd'][0]:.0f} Hz (Xmax 3.5),"
              f" each radiator {s0['xp'][3]*1e3:.2f} mm at {s0['xp'][0]:.0f} Hz (Xmax 7)")
        if fc > 0:
            print(f"  behind the high-pass: driver {s['xd'][2]*1e3:.2f} mm at {s['xd'][0]:.0f} Hz,"
                  f" each radiator {s['xp'][3]*1e3:.2f} mm at {s['xp'][0]:.0f} Hz")
        xp_lim, vg, ve, vr = limited(s)
        print(f"  with the limiter holding the driver at {LIM_DRV*1e3:.2f} mm and the radiators at {LIM_PR*1e3:.1f} mm:"
              f" each radiator {xp_lim*1e3:.2f} mm")
        print(f"  peak air speed: {vg:.1f} m/s in each grille, {ve:.1f} m/s in the exit holes,"
              f" {vr:.1f} m/s in the gap round the driver's rim")
        for f in (40, 50, 60, 70, 80, 90, 100, 120, 150, 200, 300, 500, 1000):
            spl, xd, xp, z = solve(f, vb, volts=volts, fc=fc)
            print(f"    {f:5d} Hz  {spl - s['ref']:+6.1f} dB  driver {xd*1e3:5.2f} mm  radiator {xp*1e3:5.2f} mm  |Z| {z:5.2f} ohm")
    if args.svg:
        write_svg(args.svg, vb, fc)


def write_svg(path, vb, fc):
    w, h, l, r, t, b = 760, 420, 60, 20, 20, 50
    fmin, fmax, dmin, dmax = 20, 2000, -30, 6

    def xp(f):
        return l + (w - l - r) * math.log10(f / fmin) / math.log10(fmax / fmin)

    def yp(db):
        return t + (h - t - b) * (dmax - db) / (dmax - dmin)

    out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" font-family="Helvetica,Arial" font-size="12">',
           f'<rect width="{w}" height="{h}" fill="#fff"/>']
    for f in (20, 30, 40, 50, 60, 70, 80, 90, 100, 200, 300, 400, 500, 1000, 2000):
        out.append(f'<line x1="{xp(f):.1f}" y1="{t}" x2="{xp(f):.1f}" y2="{h-b}" stroke="#e4e4e4"/>')
        if f in (20, 50, 100, 200, 500, 1000, 2000):
            out.append(f'<text x="{xp(f):.1f}" y="{h-b+16}" text-anchor="middle" fill="#555">{f}</text>')
    for db in range(dmin, dmax + 1, 3):
        out.append(f'<line x1="{l}" y1="{yp(db):.1f}" x2="{w-r}" y2="{yp(db):.1f}" stroke="{"#bbb" if db == 0 else "#e4e4e4"}"/>')
        if db % 6 == 0:
            out.append(f'<text x="{l-8}" y="{yp(db)+4:.1f}" text-anchor="end" fill="#555">{db:+d}</text>')
    out.append(f'<text x="{(l+w-r)/2}" y="{h-12}" text-anchor="middle" fill="#333">Hz</text>')
    out.append(f'<text x="14" y="{(t+h-b)/2}" fill="#333" transform="rotate(-90 14 {(t+h-b)/2})" text-anchor="middle">dB (re 400–800 Hz)</text>')
    s = summary(vb, 2.83)
    ref = s["ref"]
    series = [(s["rows"], "#1f5fbf", "", 2.2,
               f"two bare DMA58-PR, {vb*1000:.2f} l: fb {tuning(vb):.0f} Hz, F3 {s['f3']:.0f} Hz")]
    if fc > 0:
        sh = summary(vb, 2.83, fc)
        series.append((sh["rows"], "#1f5fbf", ' stroke-dasharray="7 4"', 1.6,
                       f"behind the firmware's {fc:.0f} Hz high-pass (order {HPF_ORDER}): F3 {sh['f3']:.0f} Hz"))
    # the same box sealed (radiators replaced by a wall) for comparison: a 1 kg "radiator" does not move
    rows = [(f,) + solve(f, vb, 1e3) for f in freqs()]
    mid = [r_ for r_ in rows if 400 <= r_[0] <= 800]
    series.append(([(r_[0], r_[1] - sum(m[1] for m in mid) / len(mid) + ref) + r_[2:] for r_ in rows], "#999",
                   ' stroke-dasharray="5 4"', 1.6, "the same box sealed"))
    for k, (rows, col, dash, width, name) in enumerate(series):
        pts = " ".join(f"{xp(row[0]):.1f},{yp(max(dmin, row[1]-ref)):.1f}" for row in rows)
        out.append(f'<polyline fill="none" stroke="{col}" stroke-width="{width}"{dash} points="{pts}"/>')
        out.append(f'<text x="{w-r-10}" y="{t+18+k*18}" text-anchor="end" fill="{"#777" if col == "#999" else col}">{name}</text>')
    out.append("</svg>")
    with open(path, "w") as fh:
        fh.write("\n".join(out))


if __name__ == "__main__":
    main()
