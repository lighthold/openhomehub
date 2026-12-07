#!/usr/bin/env python3
"""Thiele-Small model of the Orb Music speaker: one Dayton ND65-4 in a sealed box with two ND65-PR passive radiators.

Lumped-element model (Small, "Passive-radiator loudspeaker systems", JAES 1974): driver (Re, Le, Bl, Mms, Cms, Rms),
box compliance Vb with leakage losses Ql, two passive radiators moving in phase (Mmp, Cmp, Rmp each), radiation into
half space (the Orb stands on a desk). Solves the coupled equations at each frequency for the driver and radiator
excursions and the far-field pressure at 1 m.

    python3 case/orb-music/tools/pr_box_model.py                 # the table for the chosen box
    python3 case/orb-music/tools/pr_box_model.py --sweep         # F3 and tuning over box volume and radiator mass
    python3 case/orb-music/tools/pr_box_model.py --svg out.svg   # response chart
    python3 case/orb-music/tools/pr_box_model.py --hpf 55        # with a 2nd-order high-pass in the firmware

Only the standard library is used.
"""
import argparse
import cmath
import math

RHO, C = 1.20, 343.0            # air at 20 °C
P_REF = 20e-6

# Dayton Audio ND65-4 (datasheet 290-204)
DRV = dict(Re=3.5, Le=0.44e-3, Fs=89.5, Qms=5.56, Qes=0.68, Mms=2.5e-3, Cms=1.26e-3, Sd=15.6e-4, Bl=2.68, Xmax=3.5e-3)
# Dayton Audio ND65-PR (datasheet 290-205), per radiator. The supplied add-on is a 4.3 g disc held by a wing nut on
# the radiator's rod; the nut's mass is not published, about 1 g (as case/cube-music/tools/pr_box.py counts it).
PR = dict(Fs=73.0, Qms=2.69, Mms=3.2e-3, Cms=1.45e-3, Sd=15.6e-4, Rms=0.56, Xmax=5e-3)
ADDON = 4.3e-3 + 1.0e-3

# The NS4150B on the board gives about 2.8 W into 4 ohm at 5 V.
P_FULL, Z_NOM = 2.8, 4.0


HPF = 0.0   # corner of a 2nd-order Butterworth high-pass in front of the amplifier (0: none)


def hpf_gain(f):
    if HPF <= 0:
        return 1.0
    s_ = 1j * f / HPF
    return s_ * s_ / (s_ * s_ + math.sqrt(2) * s_ + 1)


def solve(f, vb, mp_add, n_pr=2, ql=15.0, volts=2.83):
    """Return (spl_dB, xd_peak_m, xp_peak_m, |Z|) at frequency f for net box volume vb (m^3)."""
    volts = volts * hpf_gain(f)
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
    spl = 20 * math.log10(abs(p) / math.sqrt(2) / P_REF * math.sqrt(2))  # volts are rms, so p is rms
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


def tuning(vb, mp_add, n_pr=2):
    cab = vb / (RHO * C ** 2)
    kp = 1 / PR["Cms"] + n_pr * PR["Sd"] ** 2 / cab
    return math.sqrt(kp / (PR["Mms"] + mp_add)) / (2 * math.pi)


def summary(vb, mp_add, volts):
    fs = freqs()
    rows = [(f,) + solve(f, vb, mp_add, volts=volts) for f in fs]
    ref = sum(r[1] for r in rows if 400 <= r[0] <= 800) / len([r for r in rows if 400 <= r[0] <= 800])
    f3 = next((r[0] for r in rows if r[1] >= ref - 3), None)
    f6 = next((r[0] for r in rows if r[1] >= ref - 6), None)
    f10 = next((r[0] for r in rows if r[1] >= ref - 10), None)
    peak = max((r for r in rows if r[0] < 400), key=lambda r: r[1])
    # excursion maxima from 20 Hz up (with no high-pass, 40 Hz up)
    lo = 20 if HPF else 40
    xd = max((r for r in rows if r[0] >= lo), key=lambda r: r[2])
    xp = max((r for r in rows if r[0] >= lo), key=lambda r: r[3])
    return dict(ref=ref, f3=f3, f6=f6, f10=f10, peak=peak, xd=xd, xp=xp, rows=rows)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--vb", type=float, default=0.80, help="net box volume, litres")
    ap.add_argument("--sweep", action="store_true")
    ap.add_argument("--svg")
    ap.add_argument("--hpf", type=float, default=0.0, help="2nd-order Butterworth high-pass corner in Hz (firmware)")
    args = ap.parse_args()
    global HPF
    HPF = args.hpf
    v_full = math.sqrt(P_FULL * Z_NOM)
    if args.sweep:
        print("Vb_l  add_g  fb_Hz  F3_Hz  F6_Hz  F10_Hz  bump_dB@Hz   xd_mm@Hz(full)  xp_mm@Hz(full)")
        for vb in (0.35, 0.45, 0.55, 0.65, 0.75, 0.85, 1.0, 1.2):
            for add in (0.0, ADDON, 2 * ADDON):
                s = summary(vb / 1000, add, v_full)
                print(f"{vb:4.2f}  {add*1e3:4.1f}  {tuning(vb/1000, add):5.1f}  {s['f3']:5.1f}  {s['f6']:5.1f}  {s['f10']:5.1f}"
                      f"  {s['peak'][1]-s['ref']:+5.1f}@{s['peak'][0]:5.1f}"
                      f"   {s['xd'][2]*1e3:4.2f}@{s['xd'][0]:5.1f}    {s['xp'][3]*1e3:4.2f}@{s['xp'][0]:5.1f}")
        return
    vb = args.vb / 1000
    print(f"Net box volume {args.vb:.2f} l, two ND65-PR, full power {P_FULL} W into {Z_NOM} ohm = {v_full:.2f} V rms"
          + (f", {HPF:.0f} Hz high-pass" if HPF else ""))
    for add, label in ((0.0, "radiators as shipped (3.2 g)"), (ADDON, "with the 4.3 g disc and ~1 g wing nut on each (8.5 g)")):
        s = summary(vb, add, v_full)
        s1 = summary(vb, add, 2.83)
        print(f"\n{label}: tuning fb = {tuning(vb, add):.1f} Hz")
        print(f"  sensitivity 2.83 V / 1 m, half space, 400-800 Hz: {s1['ref']:.1f} dB; at full power {s['ref']:.1f} dB")
        print(f"  F3 {s['f3']:.1f} Hz, F6 {s['f6']:.1f} Hz, F10 {s['f10']:.1f} Hz, largest bass bump {s['peak'][1]-s['ref']:+.1f} dB at {s['peak'][0]:.0f} Hz")
        lo = 20 if HPF else 40
        print(f"  full power, from {lo} Hz: driver {s['xd'][2]*1e3:.2f} mm peak at {s['xd'][0]:.0f} Hz (Xmax 3.5),"
              f" each radiator {s['xp'][3]*1e3:.2f} mm peak at {s['xp'][0]:.0f} Hz (Xmax 5)")
        for f in (40, 50, 60, 70, 80, 90, 100, 120, 150, 200, 300, 500, 1000):
            spl, xd, xp, z = solve(f, vb, add, volts=v_full)
            print(f"    {f:5d} Hz  {spl - s['ref']:+6.1f} dB  driver {xd*1e3:5.2f} mm  radiator {xp*1e3:5.2f} mm  |Z| {z:5.2f} ohm")
    if args.svg:
        write_svg(args.svg, vb, v_full)


def write_svg(path, vb, volts):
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
    series = [(ADDON, "#1f5fbf", "two ND65-PR with disc and nut (5.3 g)"), (0.0, "#d0702a", "two ND65-PR as shipped")]
    sealed_ref = None
    for k, (add, col, name) in enumerate(series):
        s = summary(vb, add, volts)
        pts = " ".join(f"{xp(row[0]):.1f},{yp(max(dmin, row[1]-s['ref'])):.1f}" for row in s["rows"])
        out.append(f'<polyline fill="none" stroke="{col}" stroke-width="2.2" points="{pts}"/>')
        out.append(f'<text x="{w-r-10}" y="{t+18+k*18}" text-anchor="end" fill="{col}">{name}, fb {tuning(vb, add):.0f} Hz, F3 {s["f3"]:.0f} Hz</text>')
    # the same box sealed (radiators replaced by a wall) for comparison
    rows = [(f,) + solve(f, vb, 1e3) for f in freqs()]   # a 1 kg "radiator" does not move: sealed box
    ref = sum(r_[1] for r_ in rows if 400 <= r_[0] <= 800) / len([r_ for r_ in rows if 400 <= r_[0] <= 800])
    pts = " ".join(f"{xp(row[0]):.1f},{yp(max(dmin, row[1]-ref)):.1f}" for row in rows)
    out.append(f'<polyline fill="none" stroke="#999" stroke-dasharray="5 4" stroke-width="1.6" points="{pts}"/>')
    out.append(f'<text x="{w-r-10}" y="{t+18+2*18}" text-anchor="end" fill="#777">the same box sealed</text>')
    out.append("</svg>")
    with open(path, "w") as fh:
        fh.write("\n".join(out))


if __name__ == "__main__":
    main()
