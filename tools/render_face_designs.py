#!/usr/bin/env python3
"""Render OpenHomeHub's screen face, Crescent (docs/design/faces/README.md), in every state on every screen.

Crescent is one round-capped arc: smiling eyes at rest, ring eyes while listening, spinner eyes while thinking, and a
cup mouth while speaking. It is drawn from a handful of continuous parameters (eye openness, gaze, listen/think/speak
blend, speech level, mic level, time), the way the firmware's 30 ms Face::step() in ui.cpp eases toward per-state
targets. The same model renders the still states and the animated preview, so what the GIF shows is what the
firmware draws. Geometry is in the 360 px design space of ui.cpp (centre 180,180) and scaled to each screen like
UI_SCALE does.

Outputs (in --out, default docs/design/faces):
  crescent/<state>_<screen>.png   9 states x 4 screens (orb 800 round, cube 720 square, orb-mini 360 round, cube-mini 240 square)
  crescent_overview.png           all states on the four screens
  crescent.gif                    idle (blink) -> listening -> thinking -> speaking -> idle

Usage: uv run --with pillow python3 tools/render_face_designs.py [--out DIR]
"""
import argparse, math, os, random
from PIL import Image, ImageDraw, ImageFont

FONT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fonts", "openmono", "OpenMono-SemiCondensedMedium.ttf")
FONT_BOLD = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fonts", "openmono", "OpenMono-SemiCondensedBold.ttf")

# Screens: name, size, round, the board's UI font sizes in panel px (tools/make_ui_fonts.sh: large, mid and mini set).
SCREENS = [("orb", 800, True, 40, 46), ("cube", 720, False, 40, 46), ("orb-mini", 360, True, 18, 21), ("cube-mini", 240, False, 14, 16)]
STATES = ["idle", "blink", "listening", "thinking", "speaking", "setup", "approval", "notification", "recording"]
NAME = "ORB"                       # ASSISTANT_NAME default, shown while speaking
RED = (255, 59, 48)
GREY = (154, 154, 154)


def rgb(h):
    return ((h >> 16) & 255, (h >> 8) & 255, h & 255)


def clamp01(v):
    return 0.0 if v < 0 else 1.0 if v > 1 else v


# ---------------------------------------------------------------- canvas in design space
class Canvas:
    """Draws in the 360 px design space on a supersampled panel-sized image. push() scales a group (mini faces)."""

    def __init__(self, W, round_, small, medium, bg, ss):
        self.W, self.round, self.ss = W, round_, ss
        self.k = W / 360.0 * ss                       # design px -> supersampled px
        self.small, self.medium = small, medium       # panel px
        self.img = Image.new("RGBA", (W * ss, W * ss), bg + (255,))
        self.d = ImageDraw.Draw(self.img)
        self.tf = [(0.0, 0.0, 1.0)]                    # local transform stack: x' = ox + s*x

    def push(self, cx, cy, s):                         # draw the next group around (cx, cy) at scale s (its 180,180)
        ox, oy, k = self.tf[-1]
        self.tf.append((ox + k * (cx - 180 * s), oy + k * (cy - 180 * s), k * s))

    def pop(self):
        self.tf.pop()

    def P(self, x, y):
        ox, oy, s = self.tf[-1]
        return ((ox + s * x) * self.k, (oy + s * y) * self.k)

    def L(self, v):
        return v * self.tf[-1][2] * self.k

    def _layer(self, alpha):
        if alpha >= 0.999:
            return self.d, None
        lay = Image.new("RGBA", self.img.size, (0, 0, 0, 0))
        return ImageDraw.Draw(lay), lay

    def _done(self, lay, alpha):
        if lay is not None:
            a = lay.getchannel("A").point(lambda v: int(v * alpha))
            lay.putalpha(a)
            self.img.alpha_composite(lay)

    def circle(self, cx, cy, r, col, alpha=1.0):
        if alpha <= 0.01 or r <= 0: return
        d, lay = self._layer(alpha)
        x, y = self.P(cx, cy); R = self.L(r)
        d.ellipse([x - R, y - R, x + R, y + R], fill=col)
        self._done(lay, alpha)

    def rrect(self, x0, y0, x1, y1, rad, col, alpha=1.0, outline=None, ow=0):
        if alpha <= 0.01: return
        d, lay = self._layer(alpha)
        a, b = self.P(x0, y0), self.P(x1, y1)
        rr = min(self.L(rad), (b[0] - a[0]) / 2, (b[1] - a[1]) / 2)
        d.rounded_rectangle([a[0], a[1], b[0], b[1]], radius=max(0, rr), fill=col,
                            outline=outline, width=int(round(self.L(ow))) if outline else 0)
        self._done(lay, alpha)

    def arc(self, cx, cy, r, a0, a1, w, col, alpha=1.0):
        """Round-capped stroke along a circle, angles in degrees clockwise from 3 o'clock (lv_arc's convention)."""
        if alpha <= 0.01 or a1 <= a0: return
        d, lay = self._layer(alpha)
        x, y = self.P(cx, cy); R, Wd = self.L(r), self.L(w)
        if a1 - a0 >= 359.9:
            d.ellipse([x - R - Wd / 2, y - R - Wd / 2, x + R + Wd / 2, y + R + Wd / 2], outline=col, width=max(1, int(round(Wd))))
        else:
            n = max(12, int((a1 - a0) / 2))
            pts = [(x + (R + Wd / 2) * math.cos(math.radians(a0 + (a1 - a0) * i / n)),
                    y + (R + Wd / 2) * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]
            pts += [(x + max(0, R - Wd / 2) * math.cos(math.radians(a1 - (a1 - a0) * i / n)),
                     y + max(0, R - Wd / 2) * math.sin(math.radians(a1 - (a1 - a0) * i / n))) for i in range(n + 1)]
            d.polygon(pts, fill=col)
            for a in (a0, a1):
                ex, ey = x + R * math.cos(math.radians(a)), y + R * math.sin(math.radians(a))
                d.ellipse([ex - Wd / 2, ey - Wd / 2, ex + Wd / 2, ey + Wd / 2], fill=col)
        self._done(lay, alpha)

    def line(self, x0, y0, x1, y1, w, col, alpha=1.0):
        if alpha <= 0.01: return
        d, lay = self._layer(alpha)
        a, b, Wd = self.P(x0, y0), self.P(x1, y1), self.L(w)
        d.line([a, b], fill=col, width=max(1, int(round(Wd))))
        for p in (a, b): d.ellipse([p[0] - Wd / 2, p[1] - Wd / 2, p[0] + Wd / 2, p[1] + Wd / 2], fill=col)
        self._done(lay, alpha)

    def curve(self, cx, y0, chord, sag, w, col, alpha=1.0):
        """A mouth: round-capped arc through (cx -/+ chord/2, y0), lowest (sag > 0) or highest (sag < 0) at y0 + sag."""
        if abs(sag) < 0.4:
            self.line(cx - chord / 2, y0, cx + chord / 2, y0, w, col, alpha); return
        s = abs(sag); r = (chord * chord / 4 + s * s) / (2 * s)
        half = math.degrees(math.asin(min(1.0, chord / 2 / r)))
        if sag > 0: self.arc(cx, y0 + sag - r, r, 90 - half, 90 + half, w, col, alpha)
        else: self.arc(cx, y0 + sag + r, r, 270 - half, 270 + half, w, col, alpha)

    def segment(self, cx, top, R, h, col, alpha=1.0):
        """Open mouth: the bottom cap (height h) of a circle of radius R; flat top at `top`. In LVGL: a circle inside a
        clipping container whose top edge cuts it."""
        if alpha <= 0.01 or h <= 0.3: return
        h = min(h, 2 * R)
        d, lay = self._layer(alpha)
        ccy = top + h - R
        hw = math.sqrt(max(0.0, R * R - (top - ccy) ** 2))
        a_r = math.degrees(math.atan2(top - ccy, hw)); a_l = 180 - a_r
        n = 48
        pts = [self.P(cx + R * math.cos(math.radians(a_r + (a_l - a_r) * i / n)), ccy + R * math.sin(math.radians(a_r + (a_l - a_r) * i / n))) for i in range(n + 1)]
        d.polygon(pts, fill=col)
        self._done(lay, alpha)

    def text(self, x, y, s, px, col, bold=False, alpha=1.0, anchor="mm"):
        """Text at panel font size px (the board's real font), centred on design point (x, y). Lines stack."""
        if alpha <= 0.01 or not s: return
        d, lay = self._layer(alpha)
        f = ImageFont.truetype(FONT_BOLD if bold else FONT, int(round(px * self.ss * self.tf[-1][2])))
        lines = s.split("\n"); lh = px * 1.18 / (self.k / self.ss)    # line height in design px
        for i, ln in enumerate(lines):
            yy = y + (i - (len(lines) - 1) / 2) * lh
            d.text(self.P(x, yy), ln, font=f, fill=col, anchor=anchor)
        self._done(lay, alpha)

    def finish(self):
        out = self.img.resize((self.W, self.W), Image.LANCZOS)
        if self.round:
            m = Image.new("L", (self.W * 4, self.W * 4), 0)
            ImageDraw.Draw(m).ellipse([0, 0, self.W * 4 - 1, self.W * 4 - 1], fill=255)
            out.putalpha(m.resize((self.W, self.W), Image.LANCZOS))
        return out


# ---------------------------------------------------------------- parameters
# p: open (1 open .. 0 shut), gx/gy gaze, listen/think/speak blend 0..1, level (speech loudness), mic (mic loudness),
# t (seconds, drives spinners and dots). STATE_P are the eased targets per firmware state.
BASE = dict(open=1.0, gx=0.0, gy=0.0, listen=0.0, think=0.0, speak=0.0, level=0.0, mic=0.0, t=0.0)
STATE_P = {
    "idle": {}, "setup": {}, "recording": {},
    "blink": dict(open=0.12),
    "listening": dict(listen=1.0, mic=0.75),
    "thinking": dict(think=1.0, t=0.35),
    "speaking": dict(speak=1.0, level=0.65),
    "approval": {}, "notification": dict(gy=-9.0),
}


# ---------------------------------------------------------------- the face: Crescent
class Crescent:
    name, title = "crescent", "Crescent"
    bg, face, accent = rgb(0x100E0C), rgb(0xFFC56B), rgb(0xFFC56B)
    blurb = "everything is one round-capped arc"

    def label_color(self, p): return self.accent

    @staticmethod
    def eye(cv, x, y, r, sweep, mid, w, col):
        """An arc eye centred visually on (x, y): `sweep` degrees around angle `mid` (270 = top)."""
        if sweep >= 359.5:
            cv.arc(x, y, r, 0, 360, w, col); return
        cy = y + r * (1 + math.cos(math.radians(sweep / 2))) / 2 if abs(mid - 270) < 1 else y
        cv.arc(x, cy, r, mid - sweep / 2, mid + sweep / 2, w, col)

    def draw(self, cv, p):
        L, T, S, O = p["listen"], p["think"], p["speak"], p["open"]
        gx, gy = p["gx"], p["gy"]
        # The 300 px animation previews the full-size face. Only the two mini panels enlarge the idle smile.
        idle = max(0, 1 - L - T - S) if cv.W in (240, 360) else 0
        r = 44 + 6.6 * idle + (31 - 44) * max(L, T)
        sweep = min(360, 100 + (360 - 100) * L + (150 - 100) * T)
        w = 16 + 2.4 * idle + 4 * L * p["mic"]
        spin = T > 0.02
        if O < 0.999 and not spin:                                    # blink: flatten into a line, chord kept
            chord = 2 * r * math.sin(math.radians(min(sweep, 180) / 2))
            rb = r + (1 - O) * 190
            r = rb; sweep = 2 * math.degrees(math.asin(min(1.0, chord / 2 / rb)))
        for sx in (-1, 1):
            x, y = 180 + sx * 62 + gx, 162 + gy
            if spin and sweep < 359.5:
                # both eyes turn together, clockwise; while morphing from a smile or a ring the arc's centre moves
                # from the middle of that shape's height to the eye's centre, so nothing jumps
                turn = T * ((p["t"] * 330) % 360)
                mid = 270 + turn
                off = r * (1 + math.cos(math.radians(sweep / 2))) / 2 * (1 - T) * max(0, 1 - turn / 90)
                cv.arc(x, y + off, r, mid - sweep / 2, mid + sweep / 2, w, self.face)
            else:
                self.eye(cv, x, y, r, sweep, 270, w, self.face)
            if L > 0.5 and O > 0.6:                                   # pupils while the rings are open
                cv.circle(x + gx * 0.15, y + 2, 9, self.face, (L - 0.5) * 2)
        # speaking: a cup mouth whose depth follows the level
        if S > 0.01:
            cv.arc(180 + gx * 0.6, 206 + gy * 0.6, 27, 90 - (35 + 45 * p["level"]), 90 + (35 + 45 * p["level"]), 15, self.face, S)

    def mini(self, cv, cx, cy, s, p):
        cv.push(cx, cy, s); self.draw(cv, dict(BASE, listen=1.0, mic=0.0, gy=-2)); cv.pop()


FACES = [Crescent()]


# ---------------------------------------------------------------- shared overlays (ui.cpp / ui_agent.cpp layout)
def labels(cv, D, state, p):
    small, med = cv.small, cv.medium
    col = D.label_color(p)
    if state == "listening": cv.text(180, 310, "LISTENING", med, col)
    if state == "speaking":  cv.text(180, 310, NAME, med, col)
    if state == "thinking":  cv.text(180, 288, "Checking weather", small, (200, 200, 200))
    if state == "setup":     cv.text(180, 282, "Join Wi-Fi\nOrb-3F2A\npassword 7k4m9p2x", med, (255, 255, 255))


def badge(cv, D):
    y = (30 if cv.round else 16) + 17
    cv.circle(180, y, 17, D.accent)
    cv.text(180, y, "2", cv.small, (0, 0, 0), bold=True)


def rec_mark(cv):
    w = 136 if cv.round else 150; y0 = 22 if cv.round else 12
    cv.rrect(180 - w / 2, y0, 180 + w / 2, y0 + 36, 18, (0, 0, 0), 0.8)
    cv.rrect(180 - w / 2, y0, 180 + w / 2, y0 + 36, 18, None, 1.0, outline=RED, ow=2)
    cv.circle(180 - w / 2 + 19, y0 + 18, 7, RED)
    cv.text(180 - w / 2 + 32, y0 + 18, "REC 12:34", cv.small, (255, 255, 255), anchor="lm")
    cv.text(180, y0 + 36 + 16, "Tap to stop", cv.small, GREY)


def approval(cv, D, buttons):
    """Approval card (ui_agent.cpp): a small asking face at the top, the request, Allow / Deny or "say yes or no"."""
    cv.rrect(0, 0, 360, 360, 0, D.bg)
    D.mini(cv, 180, 70, 0.5, BASE)
    title_col = D.accent
    cv.text(180, 124, "May I?", cv.medium, title_col)
    cv.text(180, 172, "Empty the Downloads\nfolder (214 files)?", cv.small, (255, 255, 255))
    if buttons:
        cv.rrect(180 - 118, 236, 180 - 6, 290, 27, D.face)
        cv.text(180 - 62, 263, "Allow", cv.small, D.bg)
        cv.rrect(180 + 6, 236, 180 + 118, 290, 27, None, 1.0, outline=GREY, ow=2.5)
        cv.text(180 + 62, 263, "Deny", cv.small, (230, 230, 230))
        cv.text(180, 312, "Tap only  24 s", cv.small, GREY)
    else:
        cv.text(180, 262, "Say yes or no  24 s", cv.small, GREY)


def render_state(D, state, W, round_, small, medium, ss, p=None):
    cv = Canvas(W, round_, small, medium, D.bg, ss)
    p = dict(BASE, **STATE_P[state]) if p is None else p
    if state == "approval":
        approval(cv, D, buttons=W >= 720)
        return cv.finish()
    D.draw(cv, p)
    labels(cv, D, state, p)
    if state == "notification": badge(cv, D)
    if state == "recording": rec_mark(cv)
    return cv.finish()


def save_png(img, path):
    q = img.quantize(colors=96, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE)
    q.save(path, optimize=True)


# ---------------------------------------------------------------- overview sheet
def overview(D, tiles, out):
    T, pad, lab = 240, 18, 150
    cols = len(STATES)
    W = lab + cols * (T + pad) + pad; H = 92 + len(SCREENS) * (T + pad) + 40
    sheet = Image.new("RGBA", (W, H), (30, 31, 34, 255)); d = ImageDraw.Draw(sheet)
    fb, fs = ImageFont.truetype(FONT_BOLD, 34), ImageFont.truetype(FONT, 20)
    d.text((pad, 18), f"{D.title}: {D.blurb}", font=fb, fill=(240, 240, 240))
    for c, st in enumerate(STATES):
        d.text((lab + c * (T + pad) + T / 2, 80), st, font=fs, fill=(200, 200, 200), anchor="mm")
    for r, (sname, size, round_, *_x) in enumerate(SCREENS):
        y = 100 + r * (T + pad)
        d.text((pad, y + T / 2 - 12), sname, font=fs, fill=(200, 200, 200))
        d.text((pad, y + T / 2 + 14), f"{size} {'round' if round_ else 'square'}", font=ImageFont.truetype(FONT, 16), fill=(140, 140, 140))
        for c, st in enumerate(STATES):
            im = tiles[(st, sname)]
            if im.width != T: im = im.resize((T, T), Image.LANCZOS)
            sheet.alpha_composite(im, (lab + c * (T + pad), y))
    d.text((pad, H - 32), "orb, cube and orb-mini scaled down to 240 px; cube-mini at its real 240 px size",
           font=ImageFont.truetype(FONT, 16), fill=(140, 140, 140))
    save_png(sheet, out)


# ---------------------------------------------------------------- animated preview
def animate(D, out, size=300, fps=15):
    """idle (a blink, a glance) -> listening -> thinking -> speaking -> idle, eased like Face::step() (k 0.25 / 30 ms)."""
    rnd = random.Random(7)
    seq = [("idle", 2.2), ("listening", 1.8), ("thinking", 1.9), ("speaking", 2.4), ("idle", 0.9)]
    dt = 1.0 / fps; k = 1 - (1 - 0.25) ** (dt / 0.03)
    cur = dict(BASE); frames = []; t = 0.0; level = 0.0
    for state, dur in seq:
        tgt = dict(BASE, **{kk: v for kk, v in STATE_P[state].items() if kk in ("listen", "think", "speak")})
        n = int(dur * fps)
        for i in range(n):
            tl = i * dt
            for kk in ("listen", "think", "speak"):
                cur[kk] += (tgt[kk] - cur[kk]) * k
            gxT, gyT = (0.0, 0.0)
            if state == "idle" and dur > 2 and 1.3 < tl < 2.0: gxT, gyT = 12.0, -5.0
            cur["gx"] += (gxT - cur["gx"]) * k * 0.9; cur["gy"] += (gyT - cur["gy"]) * k * 0.9
            ms = (tl - 0.7) * 1000 if state == "idle" and dur > 2 else -1       # blink: 90 close, 40 hold, 130 open
            cur["open"] = 1 - 0.88 * ms / 90 if 0 <= ms < 90 else 0.12 if 90 <= ms < 130 else 0.12 + 0.88 * (ms - 130) / 130 if 130 <= ms < 260 else 1.0
            cur["mic"] = clamp01(0.55 + 0.45 * math.sin(tl * 9) * math.sin(tl * 2.3 + 1)) if state == "listening" else 0.0
            if state == "speaking":
                env = clamp01(0.5 + 0.5 * math.sin(tl * 11) + 0.25 * math.sin(tl * 4.1 + rnd.random()))
                level += (env - level) * 0.6
            else: level *= 0.5
            cur["level"] = level; cur["t"] = t
            lab = state if cur[{"listening": "listen", "thinking": "think", "speaking": "speak"}.get(state, "listen")] > 0.5 or state == "idle" else "idle"
            frames.append(render_state(D, lab, size, True, 15, 17, 2, p=dict(cur)))
            t += dt
    pal = []
    flat = [f.convert("RGBA") for f in frames]
    bg = Image.new("RGBA", (size, size), (30, 31, 34, 255))
    conv = [Image.alpha_composite(bg, f).convert("RGB").quantize(colors=48, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE) for f in flat]
    conv[0].save(out, save_all=True, append_images=conv[1:], duration=int(1000 / fps), loop=0, optimize=True, disposal=1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "design", "faces"))
    a = ap.parse_args()
    for D in FACES:
        os.makedirs(os.path.join(a.out, D.name), exist_ok=True)
        tiles = {}
        for st in STATES:
            for sname, size, round_, small, med in SCREENS:
                im = render_state(D, st, size, round_, small, med, ss=2 if size >= 720 else 4)
                save_png(im, os.path.join(a.out, D.name, f"{st}_{sname}.png"))
                tiles[(st, sname)] = im
        overview(D, tiles, os.path.join(a.out, f"{D.name}_overview.png"))
        animate(D, os.path.join(a.out, f"{D.name}.gif"))
        print("rendered", D.name)


if __name__ == "__main__":
    main()
