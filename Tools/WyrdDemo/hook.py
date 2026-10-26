#!/usr/bin/env python3
"""Wyrd Hands demo: the opening scene (about 13 s, 1920x1080, 30 fps), drawn in code so it needs no game render.
Candlelight and drifting embers; "WYRD" and the old word for fate; threads of fate weaving across the dark, pulling
straight as the narrator says "follow them"; the real board glimpsed behind them; then the title card.

    python Tools/WyrdDemo/hook.py --out hook.mkv [--bg board_frame.png] [--workers 11]

Timing follows narration.py: h1 0.8 s, h2 3.8 s, h3 6.4 s, "Wyrd Hands." at 10.0 s (see CUES below).
Frames are made by a pool of worker processes and piped in order to ffmpeg (lossless x264, for the compositor).
"""
import argparse, math, os, subprocess
from multiprocessing import Pool
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
W, H, FPS = 1920, 1080, 30
FONTS = os.path.join(ROOT, "Content", "UI", "Fonts")
TITLE_FONT = os.path.join(FONTS, "CinzelDecorative-Black.ttf")
BODY_FONT = os.path.join(FONTS, "LilitaOne-Regular.ttf")
DURATION = 13.2
# (spoken line start in seconds, id) of the narration lines the picture follows.
CUES = {"h1": 0.8, "h2": 3.8, "h3": 6.4, "title": 10.0}

GOLD, EMBER, LAV = (255, 196, 84), (255, 140, 40), (190, 160, 255)


def ease(x):
    x = min(max(x, 0.0), 1.0)
    return x * x * (3 - 2 * x)


def window(t, a, b, fade=0.5):
    """1 between a and b, easing in and out over `fade` seconds."""
    return ease((t - a) / fade) * ease((b - t) / fade)


# ---- once per worker -------------------------------------------------------------------------------------------
_S = {}


def text_layer(text, size, fill, y, font_path, spacing=0, glow=True):
    """Full-frame float RGBA layer holding centred text with a shadow and a soft glow."""
    font = ImageFont.truetype(font_path, size)
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    width = sum(d.textlength(c, font=font) + spacing for c in text) - spacing
    x = (W - width) / 2
    for c in text:
        d.text((x + 4, y + 5), c, font=font, fill=(0, 0, 0, 200), anchor="lm")
        d.text((x, y), c, font=font, fill=fill + (255,), anchor="lm")
        x += d.textlength(c, font=font) + spacing
    arr = np.asarray(img, np.float32) / 255.0
    if glow:
        g = img.filter(ImageFilter.GaussianBlur(size * 0.22))
        _S.setdefault("glow", {})[id(arr)] = None
        ga = np.asarray(g, np.float32)[..., 3] / 255.0
        return arr, ga
    return arr, None


def init(bg_path):
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    d = np.sqrt(((xx - W / 2) / (W * 0.62)) ** 2 + ((yy - H * 0.5) / (H * 0.66)) ** 2)
    vig = np.clip(1.0 - d ** 2 * 0.9, 0.0, 1.0)
    _S["vig"] = vig[..., None]
    base = np.zeros((H, W, 3), np.float32)
    base[...] = np.array([7, 5, 16], np.float32)
    base += (np.clip(1.0 - np.abs(yy - H * 0.95) / (H * 0.7), 0, 1) ** 2)[..., None] * np.array([26, 12, 6], np.float32)
    _S["base"] = base
    qy, qx = np.mgrid[0:H // 4, 0:W // 4].astype(np.float32) * 4
    _S["qx"], _S["qy"] = qx, qy
    _S["wyrd"] = text_layer("WYRD", 230, GOLD, H * 0.40, TITLE_FONT, spacing=26)
    _S["old"] = text_layer("the old word for fate", 54, (232, 214, 190), H * 0.545, BODY_FONT, spacing=3, glow=False)
    _S["pts"] = text_layer("Every tile points somewhere.", 74, (240, 226, 204), H * 0.46, BODY_FONT, spacing=2, glow=False)
    _S["fol"] = text_layer("Follow them, and the dark gives way.", 74, (255, 214, 140), H * 0.46, BODY_FONT, spacing=2, glow=False)
    _S["tt"] = text_layer("WYRD HANDS", 190, GOLD, H * 0.44, TITLE_FONT, spacing=16)
    _S["sub"] = text_layer("a dark folklore tile game", 62, LAV, H * 0.60, BODY_FONT, spacing=4, glow=False)
    _S["tag"] = text_layer("Some nights, fate is yours to point.", 76, (240, 226, 204), H * 0.70, BODY_FONT, spacing=3, glow=False)
    _S["sub2"] = text_layer("a dark folklore tile game", 56, LAV, H * 0.585, BODY_FONT, spacing=4, glow=False)
    bg = None
    if bg_path and os.path.exists(bg_path):
        im = Image.open(bg_path).convert("RGB").resize((W, H), Image.LANCZOS).filter(ImageFilter.GaussianBlur(11))
        bg = np.asarray(im, np.float32)
    _S["bg"] = bg


def over(frame, layer, alpha, glow_gain=0.0):
    """Alpha-composite a prepared text layer; the glow is added on top for the big titles."""
    arr, ga = layer
    if alpha <= 0.001:
        return
    a = arr[..., 3:4] * alpha
    frame *= (1 - a)
    frame += arr[..., :3] * 255.0 * a
    if ga is not None and glow_gain > 0:
        frame += ga[..., None] * glow_gain * alpha * np.array([255, 170, 60], np.float32)


def glow_disc(frame, cx, cy, radius, color, gain):
    d2 = ((_S["qx"] - cx) ** 2 + (_S["qy"] - cy) ** 2) / (radius * radius)
    g = np.exp(-d2 * 2.2) * gain
    small = g[..., None] * np.array(color, np.float32)
    big = np.asarray(Image.fromarray(np.clip(small, 0, 255).astype(np.uint8)).resize((W, H), Image.BILINEAR), np.float32)
    frame += big


def threads_layer(t):
    """Threads of fate: sine-woven lines that pull straight and gather on the centre line near the end."""
    pull = ease((t - 7.4) / 2.0)                      # 0 -> 1: all threads gather
    img = Image.new("RGB", (W // 2, H // 2), (0, 0, 0))
    d = ImageDraw.Draw(img)
    n = 17
    for i in range(n):
        y0 = H * (0.18 + 0.64 * i / (n - 1)) * (1 - pull) + H * 0.5 * pull
        amp = (90 + 20 * math.sin(i)) * (1 - pull) ** 1.5
        pts = []
        for x in range(-40, W + 60, 20):
            y = (y0 + amp * math.sin(0.0042 * x * (1 + 0.08 * i) + 0.9 * t + i * 0.7)
                 + 0.4 * amp * math.sin(0.011 * x - 1.3 * t + i * 1.9))
            pts.append((x / 2, y / 2))
        col = GOLD if i % 3 else LAV
        w = 1 if i % 4 else 2
        d.line(pts, fill=col, width=w)
    sharp = np.asarray(img, np.float32)
    blur = np.asarray(img.filter(ImageFilter.GaussianBlur(5)), np.float32)
    lay = sharp * 0.85 + blur * 1.9
    return np.asarray(Image.fromarray(np.clip(lay, 0, 255).astype(np.uint8)).resize((W, H), Image.BILINEAR), np.float32)


def embers_layer(t, bright):
    img = Image.new("RGB", (W // 2, H // 2), (0, 0, 0))
    d = ImageDraw.Draw(img)
    for i in range(70):
        seed = (i * 7919) % 1000 / 1000.0
        life = 7.0 + 6.0 * ((i * 31) % 17) / 17.0
        ph = ((t + seed * life) / life) % 1.0
        x = ((i * 397) % W) + 50 * math.sin(t * 0.7 + i) + 25 * math.sin(t * 1.9 + i * 3)
        y = H * (1.04 - ph * 1.1)
        a = (1 - ph) * min(ph * 6, 1) * (0.55 + 0.45 * math.sin(t * 9 + i * 5)) * bright
        r = 1.2 + (i % 3) * 0.7
        c = (int(255 * a), int((130 + (i % 5) * 20) * a), int(40 * a))
        d.ellipse(((x - r) / 2, (y - r) / 2, (x + r) / 2, (y + r) / 2), fill=c)
    sharp = np.asarray(img, np.float32)
    blur = np.asarray(img.filter(ImageFilter.GaussianBlur(3)), np.float32)
    lay = sharp * 1.4 + blur * 2.2
    return np.asarray(Image.fromarray(np.clip(lay, 0, 255).astype(np.uint8)).resize((W, H), Image.BILINEAR), np.float32)


def candle(frame, t, strength):
    """A candle low in the frame: wax stick, a flickering teardrop flame and its warm light on the dark."""
    cx = W * 0.5 + 3 * math.sin(t * 2.1)
    flick = 0.82 + 0.10 * math.sin(t * 13.1) + 0.06 * math.sin(t * 7.3 + 1) + 0.05 * math.sin(t * 23.7)
    glow_disc(frame, cx, H * 0.80, 700, (255, 120, 40), 0.55 * strength * flick)
    glow_disc(frame, cx, H * 0.80, 260, (255, 190, 100), 0.55 * strength * flick)
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    top = H * 0.835
    d.rounded_rectangle((cx - 26, top, cx + 26, H * 1.02), 8, fill=(224, 206, 170, 255))
    d.rectangle((cx - 26, top, cx + 26, top + 16), fill=(250, 238, 205, 255))
    d.line((cx, top - 2, cx, top - 18), fill=(40, 28, 20, 255), width=3)
    sway = 5 * math.sin(t * 6.3) + 3 * math.sin(t * 15)
    hgt = 74 * (0.9 + 0.2 * flick)
    outer = [(cx + sway * (k / 8) ** 2, top - 18 - hgt * k / 8 + 0.0) for k in range(9)]
    # teardrop built from widths along the height
    left, right = [], []
    for k in range(9):
        u = k / 8
        wd = 19 * math.sin(math.pi * min(u * 1.05, 1.0)) ** 0.8 * (1 - u * 0.15)
        px, py = outer[k]
        left.append((px - wd, py)); right.append((px + wd, py))
    d.polygon(left + right[::-1], fill=(255, 150, 40, 255))
    inner = [((l[0] + r[0]) / 2 + (l[0] - r[0]) * 0.28, l[1] + 4) for l, r in zip(left, right)] + \
            [((l[0] + r[0]) / 2 - (l[0] - r[0]) * 0.28, l[1] + 4) for l, r in zip(left, right)][::-1]
    d.polygon(inner, fill=(255, 236, 170, 255))
    blur = img.filter(ImageFilter.GaussianBlur(10))
    ba = np.asarray(blur, np.float32)
    frame += ba[..., :3] * (ba[..., 3:4] / 255.0) * 0.8 * strength
    a = np.asarray(img, np.float32)
    al = a[..., 3:4] / 255.0 * strength
    frame *= (1 - al)
    frame += a[..., :3] * al


def make_frame(i):
    t = i / FPS
    S = _S
    f = S["base"].copy()
    bright = 1.0
    # the board seen through the threads, from 7.6 s, kept dark under the title card
    if S["bg"] is not None:
        k = ease((t - 7.6) / 1.8) * (0.50 - 0.12 * ease((t - 10.0) / 1.0))
        f = f * (1 - k) + S["bg"] * k * 0.55
    candle(f, t, strength=ease((t - 0.1) / 1.0) * (1.0 - 0.45 * ease((t - 7.0) / 2.5)))
    f += embers_layer(t, ease((t - 0.3) / 1.2))
    th = window(t, 3.4, 9.9, 0.9) * 0.9
    if th > 0.01:
        band = 1.0 - 0.62 * np.exp(-(((np.arange(H, dtype=np.float32) - H * 0.46) / 95.0) ** 2))   # keep the words readable
        f += threads_layer(t) * th * band[:, None, None]
    # words
    w = window(t, CUES["h1"], 3.5, 0.5)
    over(f, S["wyrd"], w, 0.55)
    over(f, S["old"], window(t, CUES["h1"] + 0.9, 3.4, 0.5))
    over(f, S["pts"], window(t, CUES["h2"], 6.2, 0.45))
    over(f, S["fol"], window(t, CUES["h3"], 9.4, 0.45))
    tt = ease((t - CUES["title"]) / 0.7)
    over(f, S["tt"], tt, 0.8)
    over(f, S["sub"], ease((t - CUES["title"] - 0.9) / 0.6))
    if CUES["title"] - 0.15 < t < CUES["title"] + 0.5:       # a warm flash as the title lands
        f += np.array([60, 36, 14], np.float32) * math.sin(math.pi * (t - (CUES["title"] - 0.15)) / 0.65)
    f *= (0.35 + 0.65 * S["vig"])
    f *= ease(t / 0.6)
    if t > DURATION - 0.4:
        f *= ease((DURATION - t) / 0.4)
    rng = np.random.default_rng(i)
    f += rng.normal(0, 1.6, (H // 2, W // 2, 1)).astype(np.float32).repeat(2, 0).repeat(2, 1)
    return np.clip(f, 0, 255).astype(np.uint8).tobytes()


END_DURATION = 7.0


def make_end_frame(i):
    """The end card: the title and the closing line over the candle (the narrator says them at 0.5 s and 1.7 s)."""
    t = i / FPS
    S = _S
    f = S["base"].copy()
    if S["bg"] is not None:
        f = f * 0.55 + S["bg"] * 0.12
    candle(f, t, strength=ease((t + 0.3) / 0.8))
    f += embers_layer(t + 20.0, 1.0)
    over(f, S["tt"], ease((t - 0.4) / 0.7), 0.8)
    over(f, S["sub2"], ease((t - 1.0) / 0.6) * 0.9)
    over(f, S["tag"], ease((t - 1.9) / 0.8))
    f *= (0.35 + 0.65 * S["vig"])
    f *= ease(t / 0.5)
    if t > END_DURATION - 0.9:
        f *= ease((END_DURATION - t) / 0.9)
    rng = np.random.default_rng(i + 7)
    f += rng.normal(0, 1.6, (H // 2, W // 2, 1)).astype(np.float32).repeat(2, 0).repeat(2, 1)
    return np.clip(f, 0, 255).astype(np.uint8).tobytes()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", default="hook", choices=["hook", "end"])
    ap.add_argument("--out", required=True)
    ap.add_argument("--bg", default="")
    ap.add_argument("--workers", type=int, default=11)
    ap.add_argument("--seconds", type=float, default=DURATION)
    a = ap.parse_args()
    fn, n = (make_end_frame, int(END_DURATION * FPS)) if a.mode == "end" else (make_frame, int(a.seconds * FPS))
    enc = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % (W, H),
                            "-r", str(FPS), "-i", "-", "-c:v", "libx264", "-preset", "veryfast", "-qp", "0", "-pix_fmt", "yuv444p", a.out],
                           stdin=subprocess.PIPE)
    with Pool(a.workers, initializer=init, initargs=(a.bg,)) as pool:
        for k, frame in enumerate(pool.imap(fn, range(n), chunksize=2)):
            enc.stdin.write(frame)
            if k % 60 == 0:
                print("hook frame %d/%d" % (k, n), flush=True)
    enc.stdin.close()
    enc.wait()
    print("wrote", a.out)


if __name__ == "__main__":
    main()
