#!/usr/bin/env python3
"""Wyrd Hands demo: the main part (lessons, then a gameplay highlight) composited from the offline game renders.

    python Tools/WyrdDemo/compose.py <builddir> [--workers 11] [--only-plan] [--preview 0.5]

<builddir> holds (see Tools/WyrdDemo/README.md for the commands that make them):
    lessons/f_000000.png ...  lessons.log  lessons.wav     the -lessons take (-nocaption -cleanframe, so the frames are clean)
    game/f_000000.png ...     game.log     game.wav        the bot-played gameplay take (optional)
    vo/durations.json                                      from narration.py
Writes <builddir>/plan.json (the timeline the audio step follows) and <builddir>/main.mkv (lossless, 1920x1080, 30 fps).

Each lesson is one segment: the footage between its first caption and the next lesson's, re-timed to the narration
(never faster than --maxspeed, never slower than --minspeed; the tail is held), with a slow push-in, a lower-third style
caption bar at the top (so the tray stays visible), bloom, grade, vignette and grain. 12 threads: frames are independent,
so a process pool renders them in parallel.
"""
import argparse, bisect, json, math, os, re, subprocess
from multiprocessing import Pool
import numpy as np
import cv2
from PIL import Image, ImageDraw, ImageFont, ImageFilter

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
W, H, FPS = 1920, 1080, 30
FONTS = os.path.join(ROOT, "Content", "UI", "Fonts")
TITLE_FONT = os.path.join(FONTS, "CinzelDecorative-Black.ttf")
BODY_FONT = os.path.join(FONTS, "LilitaOne-Regular.ttf")
LEAD = 6            # source frames kept before a lesson's first caption
LEAD_IN, TAIL = 0.55, 0.9     # seconds of picture before the narrator starts / after the narrator ends
DIP = 0.16          # seconds of dip-to-black each side of a cut

# (lesson, index of the caption inside the lesson) -> (title, one line). The in-game caption text is longer; this is
# what is drawn over the picture, since the narrator already says the rest.
SHORT = {
    (1, 0): ("PLACE A PIECE", "Drag it from the tray onto the board."),
    (1, 1): ("PLACE A PIECE", "It stays where you drop it."),
    (2, 0): ("SKELETON HANDS", "Every tile points up, right, down or left."),
    (3, 0): ("START AND END", "An edge tile pointing away starts a route. Pointing out, it ends one."),
    (4, 0): ("BUILD A ROUTE", "Every hand must point into the next tile."),
    (4, 1): ("BUILD A ROUTE", "10 points a route, plus 2 for every tile."),
    (5, 0): ("TURN A CORNER", "A route may leave through a neighbouring side."),
    (6, 0): ("CIRCUITS", "A chain that comes back where it began."),
    (6, 1): ("CIRCUITS", "It breaks, scores nothing, and costs a combo step."),
    (7, 0): ("HOLD", "Keep one piece for later."),
    (8, 0): ("BONUS TILES", "Join a pumpkin to an edge: 25 points."),
    (8, 1): ("BONUS TILES", "Link a full potion to an empty one: 100 points."),
    (9, 0): ("COMBOS", "Clear routes in a row: bigger scores, more luck."),
    (9, 1): ("RELICS", "Every third step earns one. Holy Light purges a 3x3 area."),
    (9, 2): ("RELICS", "Reroll deals a fresh tray. Luck lights the candles."),
    (10, 0): ("TRICK OR TREAT", "Every 300 points, someone knocks."),
    (10, 1): ("TREAT", "Buy a single sweet or a Halloween bundle."),
    (10, 2): ("RIDDLE", "A question of dark folklore: +20 luck."),
    (10, 3): ("TRICK", "Spin the wheel of fortunes."),
    (10, 4): ("YOUR TURN", "The rite ends when no piece fits."),
}


def ease(x):
    x = min(max(x, 0.0), 1.0)
    return x * x * (3 - 2 * x)


# ------------------------------------------------------------------------------------------------ planning
def parse_log(path):
    caps, first, done = [], None, None
    for line in open(path, encoding="utf-8", errors="replace"):
        m = re.search(r"PuzzleCaption\|(\d+)\|(\d+)\|(\d+)\|([^|]*)\|(.*)$", line)
        if m:
            caps.append(dict(frame=int(m.group(1)), n=int(m.group(2)), title=m.group(4), body=m.group(5).strip()))
        m = re.search(r"PuzzleLessons: first lesson frame=(\d+)", line)
        if m:
            first = int(m.group(1))
        m = re.search(r"PuzzleLessons: done frame=(\d+)", line)
        if m:
            done = int(m.group(1))
    return caps, first, done


def build_plan(build, maxspeed, minspeed, over):
    durs = json.load(open(os.path.join(build, "vo", "durations.json")))
    caps, first, done = parse_log(os.path.join(build, "lessons.log"))
    nframes = len([f for f in os.listdir(os.path.join(build, "lessons")) if f.endswith(".png")])
    groups = {}
    for c in caps:
        groups.setdefault(c["n"], []).append(c)
    segs, t = [], 0.0
    nums = sorted(groups)
    for n in nums:
        g = groups[n]
        s0 = max(g[0]["frame"] - LEAD, 0)
        nxt = groups.get(n + 1)
        s1 = (nxt[0]["frame"] - LEAD) if nxt else min((done or nframes) + int(4.5 * FPS), nframes)
        s1 = min(s1, nframes)
        o = over.get(str(n), {})
        s0 += int(o.get("trim_start", 0) * FPS)
        s1 -= int(o.get("trim_end", 0) * FPS)
        src_len = (s1 - s0) / FPS
        narr = durs["l%d" % n]
        want = narr + LEAD_IN + TAIL
        ms = o.get("maxspeed", maxspeed)
        length = max(want, src_len / ms)
        speed = src_len / length
        if speed < minspeed:                       # footage too short for the narration: slow a little, hold the tail
            speed = minspeed
        caps_out = []
        for k, c in enumerate(g):
            at = (c["frame"] - s0) / FPS / speed
            caps_out.append(dict(at=max(at, 0.0) if k else 0.0, key=[n, k], title=c["title"]))
        segs.append(dict(kind="lesson", n=n, src0=s0, src1=s1, speed=speed, start=t, length=length, vo="l%d" % n,
                         vo_at=t + LEAD_IN, caps=caps_out, zoom=o.get("zoom", [1.0, 1.035]), focus=o.get("focus", [960, 500])))
        t += length
    plan = dict(lessons=segs, lessons_len=t)
    return plan


# ------------------------------------------------------------------------------------------------ rendering
_S = {}


def init(build, plan_path):
    _S["build"] = build
    _S["plan"] = json.load(open(plan_path))
    segs = _S["plan"]["segments"]
    _S["starts"] = [s["start"] for s in segs]
    _S["cache"] = {}
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    d = np.sqrt(((xx - W / 2) / (W * 0.72)) ** 2 + ((yy - H * 0.52) / (H * 0.78)) ** 2)
    _S["vig"] = (1.0 - np.clip(d - 0.55, 0, 1) ** 1.6 * 0.75)[..., None].astype(np.float32)
    _S["bars"] = {}
    _S["fonts"] = (ImageFont.truetype(TITLE_FONT, 50), ImageFont.truetype(BODY_FONT, 40), ImageFont.truetype(BODY_FONT, 26))


def read(kind, idx):
    key = (kind, idx)
    c = _S["cache"]
    if key in c:
        return c[key]
    path = os.path.join(_S["build"], kind, "f_%06d.png" % idx)
    if not os.path.exists(path):
        idx = max(i for k, i in c if k == kind) if any(k == kind for k, _ in c) else idx
        path = os.path.join(_S["build"], kind, "f_%06d.png" % idx)
    img = cv2.imread(path, cv2.IMREAD_COLOR)
    if len(c) > 6:
        c.pop(next(iter(c)))
    c[key] = img
    return img


def bar_overlay(title, sub, n, count, game=False):
    """RGBA float overlay for the caption bar (cached): a dark rounded plate, the lesson label, its title and one line.
    It sits between the MENU button and the score panel (x 230-1330), and its text shrinks to fit that gap."""
    key = (title, sub, n, game)
    if key in _S["bars"]:
        return _S["bars"][key]
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    def fit(path, size, text, maxw):
        while size > 26:
            f = ImageFont.truetype(path, size)
            if d.textlength(text, font=f) <= maxw:
                return f
            size -= 2
        return ImageFont.truetype(path, 26)

    maxw = 700 if game else 1010          # gameplay: clear of the game's own hint text at the top left
    ft, fb, fs = fit(TITLE_FONT, 50, title, maxw), fit(BODY_FONT, 40, sub, maxw), ImageFont.truetype(BODY_FONT, 24)
    bw = max(d.textlength(title, font=ft), d.textlength(sub, font=fb)) + 100
    cx, y0 = (900 if game else 780), 26
    x0 = cx - bw / 2
    d.rounded_rectangle((x0, y0, x0 + bw, y0 + 158), 26, fill=(12, 6, 24, 220), outline=(214, 160, 74, 255), width=3)
    if n:
        d.text((cx, y0 + 24), "HOW TO PLAY  %d / %d" % (n, count), font=fs, fill=(190, 160, 255, 255), anchor="mm")
    d.text((cx + 3, y0 + 66 + 3), title, font=ft, fill=(0, 0, 0, 200), anchor="mm")
    d.text((cx, y0 + 66), title, font=ft, fill=(255, 202, 96, 255), anchor="mm")
    d.text((cx, y0 + 122), sub, font=fb, fill=(238, 226, 206, 255), anchor="mm")
    arr = np.asarray(img, np.float32) / 255.0
    _S["bars"][key] = arr
    if len(_S["bars"]) > 24:
        _S["bars"].pop(next(iter(_S["bars"])))
    return arr


def grade(f, k, t):
    """f: float32 BGR 0-255. Bloom on the highlights, a gentle contrast curve, vignette, grain."""
    small = cv2.resize(f, (W // 4, H // 4), interpolation=cv2.INTER_AREA)
    hi = np.clip(small - 150.0, 0, None) * 1.25
    bloom = cv2.GaussianBlur(hi, (0, 0), 14)
    bloom = cv2.resize(bloom, (W, H), interpolation=cv2.INTER_LINEAR)
    f = f + bloom * 0.55
    f = 255.0 * np.power(np.clip(f / 255.0, 0, 1), 0.96)
    f = (f - 128.0) * 1.05 + 128.0
    f *= _S["vig"]
    rng = np.random.default_rng(k)
    f += rng.normal(0, 1.4, (H // 2, W // 2, 1)).astype(np.float32).repeat(2, 0).repeat(2, 1)
    return f


def zoom_frame(img, z, cx, cy):
    # keep the crop inside the picture (outside it the edge row would be smeared into stripes)
    cx = min(max(cx, W / (2 * z)), W - W / (2 * z))
    cy = min(max(cy, H / (2 * z)), H - H / (2 * z))
    M = np.float32([[z, 0, W / 2 - z * cx], [0, z, H / 2 - z * cy]])
    return cv2.warpAffine(img, M, (W, H), flags=cv2.INTER_LANCZOS4, borderMode=cv2.BORDER_REPLICATE)


def make_frame(k):
    T = k / FPS
    segs = _S["plan"]["segments"]
    i = max(bisect.bisect_right(_S["starts"], T) - 1, 0)
    s = segs[i]
    tau = T - s["start"]
    L = s["length"]
    pos = min(s["src0"] + tau * s["speed"] * FPS, s["src1"] - 1)
    a = int(math.floor(pos))
    frac = pos - a
    img = read(s["src"], a).astype(np.float32)
    if frac > 0.02 and a + 1 < s["src1"]:
        img = img * (1 - frac) + read(s["src"], a + 1).astype(np.float32) * frac
    z = s["zoom"][0] + (s["zoom"][1] - s["zoom"][0]) * ease(tau / L)
    f = zoom_frame(img, z, s["focus"][0], s["focus"][1]) if z > 1.001 else img
    f = grade(f.astype(np.float32), k, T)
    cur = None
    for ci, c in enumerate(s["caps"]):
        if tau >= c["at"]:
            cur = ci
    if cur is not None:
        c = s["caps"][cur]
        last = cur + 1 >= len(s["caps"])
        nxt = L if last else s["caps"][cur + 1]["at"]
        title, sub = c["text"]
        al = ease((tau - c["at"]) / 0.35) * (ease((L - tau) / 0.35) if last else 1.0)
        if al > 0.01:
            ov = bar_overlay(title, sub, s.get("n", 0), 10, s["kind"] == "game")
            m = ov[..., 3:4] * al
            f = f * (1 - m) + ov[..., [2, 1, 0]] * 255.0 * m          # overlay is RGB, the frame BGR
    f *= ease(min(tau, L - tau) / DIP) if s.get("dip", True) else 1.0
    return np.clip(f, 0, 255).astype(np.uint8).tobytes()


def fill_text(plan):
    for s in plan["segments"]:
        for c in s["caps"]:
            if "text" not in c:
                key = tuple(c.get("key", []))
                c["text"] = list(SHORT.get(key) or SHORT.get((key[0], 0), (c.get("title", "").upper(), "")) if key else ("", ""))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build")
    ap.add_argument("--workers", type=int, default=11)
    ap.add_argument("--maxspeed", type=float, default=1.6)
    ap.add_argument("--minspeed", type=float, default=0.85)
    ap.add_argument("--overrides", default="", help="JSON: {\"<lesson>\": {trim_start, trim_end, maxspeed, zoom, focus}, \"game\": {from, len, caps}}")
    ap.add_argument("--only-plan", action="store_true")
    ap.add_argument("--frames", default="", help="render only this range 'a-b' of output frames (for tests)")
    ap.add_argument("--out", default="main.mkv")
    a = ap.parse_args()
    build = os.path.abspath(a.build)
    over = json.load(open(a.overrides)) if a.overrides else {}
    plan = build_plan(build, a.maxspeed, a.minspeed, over)
    segs = []
    for s in plan["lessons"]:
        s["src"] = "lessons"
        segs.append(s)
    t = plan["lessons_len"]
    g = over.get("game")
    if g and os.path.isdir(os.path.join(build, "game")):
        dur = json.load(open(os.path.join(build, "vo", "durations.json")))
        n = len([f for f in os.listdir(os.path.join(build, "game")) if f.endswith(".png")])
        s0 = int(g["from"] * FPS)
        s1 = min(s0 + int(g["len"] * FPS), n)
        caps = [dict(at=c["at"], text=[c["title"], c["sub"]]) for c in g.get("caps", [])]
        segs.append(dict(kind="game", src="game", n=0, src0=s0, src1=s1, speed=1.0, start=t, length=(s1 - s0) / FPS, caps=caps,
                         zoom=g.get("zoom", [1.0, 1.03]), focus=g.get("focus", [960, 540]), dip=True,
                         vo_cues=[dict(id=c["id"], at=t + c["at"]) for c in g.get("vo", [])]))
        t += (s1 - s0) / FPS
    plan = dict(segments=segs, total=t, fps=FPS)
    fill_text(plan)
    pp = os.path.join(build, "plan.json")
    json.dump(plan, open(pp, "w"), indent=1)
    for s in segs:
        print("%-7s n=%-2s start %6.1f  len %5.1f s  speed %.2f  src %d-%d" % (s["kind"], s.get("n", ""), s["start"], s["length"], s["speed"], s["src0"], s["src1"]))
    print("total %.1f s (%d frames)" % (t, int(t * FPS)))
    if a.only_plan:
        return
    lo, hi = 0, int(t * FPS)
    if a.frames:
        lo, hi = [int(x) for x in a.frames.split("-")]
    enc = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "bgr24", "-s", "%dx%d" % (W, H), "-r", str(FPS),
                            "-i", "-", "-c:v", "libx264", "-preset", "veryfast", "-qp", "0", "-pix_fmt", "yuv444p", os.path.join(build, a.out)],
                           stdin=subprocess.PIPE)
    with Pool(a.workers, initializer=init, initargs=(build, pp)) as pool:
        for n, frame in enumerate(pool.imap(make_frame, range(lo, hi), chunksize=4)):
            enc.stdin.write(frame)
            if n % 150 == 0:
                print("frame %d/%d" % (n, hi - lo), flush=True)
    enc.stdin.close()
    enc.wait()
    print("wrote", os.path.join(build, a.out))


if __name__ == "__main__":
    main()
