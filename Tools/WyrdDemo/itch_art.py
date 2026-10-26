#!/usr/bin/env python3
"""Store art for itch.io: the logo (transparent PNG), the cover image and the screenshots.

    python Tools/WyrdDemo/itch_art.py <builddir> [--out Demo/Itch]

The screenshots are frames of the raw game takes in <builddir> (game.mkv, lessons.mkv: no captions or zoom);
the cover uses one of them as its background. Needs ffmpeg on PATH and Pillow + numpy.
"""
import argparse
import os
import subprocess

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
FONTS = os.path.join(ROOT, "Content", "UI", "Fonts")
TITLE_FONT = os.path.join(FONTS, "CinzelDecorative-Black.ttf")
BODY_FONT = os.path.join(FONTS, "LilitaOne-Regular.ttf")
LAV = (196, 170, 255)

# (file name, take, second): picked by hand from the 2026-10-26 takes.
SHOTS = [
    ("1_combo", "game", 13.25),           # combo x5, "Nice! +100"
    ("2_bonus_chain", "game", 41.25),     # a bonus tile chains a row, "BONUS +43"
    ("3_trick_or_treat", "game", 58.3),   # the packet card: treat, trick or riddle
    ("4_trick_wheel", "game", 47.3),      # the wheel landed on x2 NEXT
    ("5_riddle", "lessons", 130.0),       # a folklore riddle, answered
]
COVER_BG = ("game", 57.5)                 # a busy board just before the packet card opens


def grab(build, take, t):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-ss", str(t), "-i", os.path.join(build, take + ".mkv"),
                          "-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], capture_output=True, check=True).stdout
    return Image.frombytes("RGB", (1920, 1080), raw)


def wordmark(text, size, spacing):
    """Gold title text with a dark rim and a warm glow, on a transparent canvas trimmed to fit."""
    font = ImageFont.truetype(TITLE_FONT, size)
    probe = ImageDraw.Draw(Image.new("L", (1, 1)))
    widths = [probe.textlength(c, font=font) for c in text]
    pad = int(size * 0.5)
    w = int(sum(widths) + spacing * (len(text) - 1)) + 2 * pad
    h = int(size * 1.4) + 2 * pad
    mask = Image.new("L", (w, h), 0)
    d = ImageDraw.Draw(mask)
    x = pad
    for c, cw in zip(text, widths):
        d.text((x, h / 2), c, font=font, fill=255, anchor="lm")
        x += cw + spacing
    m = np.asarray(mask, np.float32) / 255.0
    ys = np.where(m.max(1) > 0)[0]
    top, bot = ys[0], ys[-1]
    # Fill: pale gold at the top of the letters to deep amber at the bottom.
    k = np.clip((np.arange(h)[:, None] - top) / max(bot - top, 1), 0, 1)
    hi, lo = np.array([255, 236, 160]), np.array([226, 138, 34])
    fill = hi * (1 - k[..., None]) + lo * k[..., None]
    fill = np.broadcast_to(fill, (h, w, 3))
    rim = np.asarray(mask.filter(ImageFilter.MaxFilter(2 * max(3, size // 28) + 1)), np.float32) / 255.0
    glow = np.asarray(mask.filter(ImageFilter.GaussianBlur(size * 0.16)), np.float32) / 255.0
    shadow = np.asarray(mask.filter(ImageFilter.GaussianBlur(size * 0.05)), np.float32) / 255.0
    shadow = np.roll(shadow, (int(size * 0.05), int(size * 0.03)), (0, 1))
    # Layers from the back: amber glow, drop shadow, dark brown rim, gold letters.
    out = np.zeros((h, w, 4), np.float32)

    def over(rgb, a):
        a = a[..., None]
        oa = out[..., 3:4]
        na = a + oa * (1 - a)
        out[..., :3] = np.where(na > 0, (np.asarray(rgb, np.float32) * a + out[..., :3] * oa * (1 - a)) / np.maximum(na, 1e-6), 0)
        out[..., 3:4] = na

    over(np.broadcast_to([255, 150, 40], (h, w, 3)), np.clip(glow * 0.75, 0, 1))
    over(np.broadcast_to([0, 0, 0], (h, w, 3)), shadow * 0.8)
    over(np.broadcast_to([46, 22, 8], (h, w, 3)), rim)
    over(fill, m)
    rgba = np.dstack([np.clip(out[..., :3], 0, 255), np.clip(out[..., 3:] * 255, 0, 255)]).astype(np.uint8)
    img = Image.fromarray(rgba, "RGBA")
    return img.crop(img.getbbox())


def body_text(text, size, fill, spacing=2):
    font = ImageFont.truetype(BODY_FONT, size)
    probe = ImageDraw.Draw(Image.new("L", (1, 1)))
    widths = [probe.textlength(c, font=font) for c in text]
    pad = size
    w = int(sum(widths) + spacing * (len(text) - 1)) + 2 * pad
    h = int(size * 1.6) + 2 * pad
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    sh = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d, ds = ImageDraw.Draw(img), ImageDraw.Draw(sh)
    x = pad
    for c, cw in zip(text, widths):
        ds.text((x, h / 2), c, font=font, fill=(0, 0, 0, 230), anchor="lm")
        d.text((x, h / 2), c, font=font, fill=fill + (255,), anchor="lm")
        x += cw + spacing
    sh = sh.filter(ImageFilter.GaussianBlur(size * 0.12))
    base = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    base.alpha_composite(sh, (2, 3))
    base.alpha_composite(img)
    return base.crop(base.getbbox())


def logo(width):
    """The wordmark with its subtitle, centred, transparent."""
    title = wordmark("WYRD HANDS", 240, 18)
    sub = body_text("a dark folklore tile game", 74, LAV, spacing=5)
    gap = -6
    w = max(title.width, sub.width)
    img = Image.new("RGBA", (w, title.height + gap + sub.height), (0, 0, 0, 0))
    img.alpha_composite(title, ((w - title.width) // 2, 0))
    img.alpha_composite(sub, ((w - sub.width) // 2, title.height + gap))
    return img.resize((width, round(img.height * width / img.width)), Image.LANCZOS)


def cover(bg, W=1260, H=1000):
    tint = np.array([18, 8, 32], np.float32)   # deep violet night
    yy, xx = np.mgrid[0:H, 0:W]
    # Back: the whole scene, blurred and dark.
    back = bg.resize((round(1920 * H / 1080), H), Image.LANCZOS)
    back = back.crop(((back.width - W) // 2, 0, (back.width - W) // 2 + W, H)).filter(ImageFilter.GaussianBlur(14))
    back = np.asarray(back, np.float32) * 0.35 + tint * 0.65
    # Front: the board and the tile tray (no HUD), in the lower part, feathered into the back.
    src = bg.crop((500, 195, 1420, 1050))
    fh = round(H * 0.70)
    fw = round(src.width * fh / src.height)
    front = np.asarray(src.resize((fw, fh), Image.LANCZOS), np.float32)
    fx, fy = (W - fw) // 2, H - fh - round(H * 0.02)
    fy_, fx_ = np.mgrid[0:fh, 0:fw]
    edge = np.minimum.reduce([fx_, fw - 1 - fx_, fy_, fh - 1 - fy_]).astype(np.float32)
    feather = np.clip(edge / 60.0, 0, 1)[..., None]
    a = back.copy()
    a[fy:fy + fh, fx:fx + fw] = front * feather + back[fy:fy + fh, fx:fx + fw] * (1 - feather)
    # Vignette and a darker band behind the title.
    r = np.sqrt(((xx - W / 2) / (W * 0.6)) ** 2 + ((yy - H * 0.62) / (H * 0.62)) ** 2)
    dark = 1 - np.clip(np.clip(r - 0.6, 0, 1) * 0.8 + np.clip(1 - yy / (H * 0.36), 0, 1) * 0.5, 0, 0.92)
    a = a * dark[..., None] + tint * (1 - dark[..., None])
    img = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).convert("RGBA")
    title = wordmark("WYRD HANDS", 240, 18)
    title = title.resize((round(W * 0.88), round(title.height * W * 0.88 / title.width)), Image.LANCZOS)
    ty = round(H * 0.03)
    img.alpha_composite(title, ((W - title.width) // 2, ty))
    sub = body_text("a dark folklore tile game", 54, LAV, spacing=4)
    img.alpha_composite(sub, ((W - sub.width) // 2, ty + title.height - 14))
    return img.convert("RGB")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build")
    ap.add_argument("--out", default=os.path.join(ROOT, "Demo", "Itch"))
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)

    logo(1200).save(os.path.join(args.out, "logo_1200.png"), optimize=True)
    logo(600).save(os.path.join(args.out, "logo_600.png"), optimize=True)
    c = cover(grab(args.build, *COVER_BG))
    c.save(os.path.join(args.out, "cover_1260x1000.png"), optimize=True)
    c.resize((630, 500), Image.LANCZOS).save(os.path.join(args.out, "cover_630x500.png"), optimize=True)
    for name, take, t in SHOTS:
        grab(args.build, take, t).save(os.path.join(args.out, f"screenshot_{name}.png"), optimize=True)
    for f in sorted(os.listdir(args.out)):
        print(f"{f:40s} {os.path.getsize(os.path.join(args.out, f)) / 1e6:5.2f} MB")


if __name__ == "__main__":
    main()
