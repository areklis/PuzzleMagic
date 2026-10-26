#!/usr/bin/env python3
"""Wyrd Hands demo: the main part (lessons, then a gameplay highlight) composited from the game's takes.

    python Tools/WyrdDemo/compose.py <builddir> [--overrides overrides.json] [--workers 11] [--only-plan] [--chunk 90]

<builddir> holds (Tools/WyrdDemo/README.md has the commands that make them):
    lessons.mkv  lessons.log  lessons.wav     the -lessons take (-capturevideo, -nocaption -cleanframe: the frames are clean)
    game.mkv     game.log     game.wav        the bot-played gameplay take (optional)
    vo/durations.json                         from narration.py
Writes <builddir>/plan.json (the timeline the audio step follows) and <builddir>/main.mkv (1920x1080, 30 fps, x264 CRF 8 4:4:4).

Each lesson is one segment: the footage between its first caption and the next lesson's, re-timed so that every narration
line (one per on-screen step) ends before the next step starts (never faster than --maxspeed; the tail is held), with a slow
push-in, a caption bar at the top (so the tray stays visible), bloom, grade, vignette and grain.

Speed: the output is cut into chunks of --chunk frames; each worker decodes its stretch of the take itself (ffmpeg, seeking to
the nearest keyframe), composites it with OpenCV 8-bit operations, and encodes its own chunk file; the chunks are then joined
without re-encoding. A chunk is kept between runs while its inputs are unchanged (file name = hash of its settings and of the
take it reads), so after a small change only the chunks it touches are rendered again.
"""
import argparse, hashlib, json, math, os, re, subprocess, time
from multiprocessing import Pool
import numpy as np
import cv2
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
W, H, FPS = 1920, 1080, 30
FONTS = os.path.join(ROOT, "Content", "UI", "Fonts")
TITLE_FONT = os.path.join(FONTS, "CinzelDecorative-Black.ttf")
BODY_FONT = os.path.join(FONTS, "LilitaOne-Regular.ttf")
LEAD = 6            # take frames kept before a lesson's first caption
LEAD_IN, TAIL = 0.55, 0.9     # seconds of picture before the narrator starts / after the narrator ends
DIP = 0.16          # seconds of dip-to-black each side of a cut
VERSION = "compose-3"         # part of every chunk's hash: bump it when the look changes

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
    caps, done, written = [], None, None
    for line in open(path, encoding="utf-8", errors="replace"):
        m = re.search(r"PuzzleCaption\|(\d+)\|(\d+)\|(\d+)\|([^|]*)\|(.*)$", line)
        if m:
            caps.append(dict(frame=int(m.group(1)), n=int(m.group(2)), title=m.group(4), body=m.group(5).strip()))
        m = re.search(r"PuzzleLessons: done frame=(\d+)", line)
        if m:
            done = int(m.group(1))
        m = re.search(r"PuzzleRecord: video .*: \d+ frames requested, \d+ received, (\d+) written", line)
        if m:
            written = int(m.group(1))
    return caps, done, written


def build_plan(build, maxspeed, minspeed, over):
    durs = json.load(open(os.path.join(build, "vo", "durations.json")))
    caps, done, nframes = parse_log(os.path.join(build, "lessons.log"))
    groups = {}
    for c in caps:
        groups.setdefault(c["n"], []).append(c)
    segs, t = [], 0.0
    for n in sorted(groups):
        g = groups[n]
        nxt = groups.get(n + 1)
        s0 = max(g[0]["frame"] - LEAD, 0)
        s1 = (nxt[0]["frame"] - LEAD) if nxt else min((done or nframes) + int(4.5 * FPS), nframes)
        s1 = min(s1, nframes)
        o = over.get(str(n), {})
        s0 += int(o.get("trim_start", 0) * FPS)
        s1 -= int(o.get("trim_end", 0) * FPS)
        src_len = (s1 - s0) / FPS
        ids = sorted(k for k in durs if re.fullmatch(r"l%d[a-z]?" % n, k))        # one line per on-screen step: l10a, l10b, ...
        ms = o.get("maxspeed", maxspeed)
        fr = [c["frame"] for c in g]
        off = [LEAD_IN] + [0.4] * (len(ids) - 1)                                   # the voice starts a moment after its caption
        voice_total = sum(durs[k] for k in ids) + sum(off) + 0.3 * (len(ids) - 1)
        speed = min(max(src_len / (voice_total + TAIL), minspeed), ms)
        for j in range(len(ids) - 1):                                               # a line must end before the next step starts
            span = (fr[j + 1] - (fr[j] if j else s0)) / FPS
            speed = min(speed, span / (durs[ids[j]] + off[j] + 0.3))
        speed = max(speed, 0.6)

        def timing(speed):
            caps_out, cues = [], []
            for k, c in enumerate(g):
                at = (c["frame"] - s0) / FPS / speed
                caps_out.append(dict(at=max(at, 0.0) if k else 0.0, key=[n, k], title=c["title"]))
            for j, lid in enumerate(ids):
                at = caps_out[min(j, len(caps_out) - 1)]["at"]
                cues.append(dict(id=lid, at=t + (max(at + off[j], LEAD_IN) if j == 0 else at + off[j])))
            need = max(cues[-1]["at"] - t + durs[ids[-1]] + TAIL, 0.0) if cues else 0.0
            return caps_out, cues, need

        caps_out, cues, need = timing(speed)
        length = max(src_len / speed, need)
        # If the narrator needs longer than the footage lasts, the footage after the last step plays slower to fill the time,
        # rather than holding its last frame (a held frame also stops the game's sound and music until the next lesson).
        # Every caption and narration line keeps its time.
        tail = None
        if need > src_len / speed + 0.5 / FPS:
            at = caps_out[-1]["at"]
            src = s0 + at * speed * FPS
            tail = dict(at=at, src=src, speed=max((s1 - src) / FPS / (length - at), 0.5))
        segs.append(dict(kind="lesson", src="lessons", n=n, src0=s0, src1=s1, speed=speed, start=t, length=length, vo_cues=cues,
                         caps=caps_out, zoom=o.get("zoom", [1.0, 1.035]), focus=o.get("focus", [960, 500])))
        if tail:
            segs[-1]["tail"] = tail
        t += length
    clips = over.get("game")
    if clips and os.path.exists(os.path.join(build, "game.mkv")):
        _, _, gframes = parse_log(os.path.join(build, "game.log"))
        for g in (clips if isinstance(clips, list) else [clips]):   # one or more clips of the gameplay take, in order
            s0 = int(g["from"] * FPS)
            s1 = min(s0 + int(g["len"] * FPS), gframes)
            caps = [dict(at=c["at"], text=[c["title"], c["sub"]]) for c in g.get("caps", [])]
            segs.append(dict(kind="game", src="game", n=0, src0=s0, src1=s1, speed=1.0, start=t, length=(s1 - s0) / FPS, caps=caps,
                             zoom=g.get("zoom", [1.0, 1.03]), focus=g.get("focus", [960, 540]),
                             vo_cues=[dict(id=c["id"], at=t + c["at"]) for c in g.get("vo", [])]))
            t += (s1 - s0) / FPS
    for s in segs:
        for c in s["caps"]:
            if "text" not in c:
                key = tuple(c["key"])
                c["text"] = list(SHORT.get(key) or SHORT.get((key[0], 0)) or (c.get("title", "").upper(), ""))
    # Where the take simply continues into the next segment, join them without a seam: no dip to black, the zoom goes
    # back the way it came (from where the last one stopped, so the picture does not jump), and the caption bar
    # crossfades from the last caption instead of fading out and in.
    for prev, s in zip(segs, segs[1:]):
        if prev["src"] == s["src"] and prev["src1"] == s["src0"]:
            prev["join_next"] = s["join_prev"] = True
            s["zoom"] = [prev["zoom"][1], prev["zoom"][0]]
            s["focus"] = prev["focus"]
            if prev["caps"]:
                s["prev_cap"] = dict(text=prev["caps"][-1]["text"], n=prev.get("n", 0), game=prev["kind"] == "game")
    return dict(segments=segs, total=t, fps=FPS)


# ------------------------------------------------------------------------------------------------ rendering (workers)
_S = {}


def bar_overlay(title, sub, n, count, game=False):
    """The caption bar as a cropped overlay: (x0, y0, BGR float, alpha float). A dark rounded plate, the lesson label,
    its title and one line, between the MENU button and the score panel; the text shrinks to fit."""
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
    arr = np.asarray(img)
    ys, xs = np.nonzero(arr[..., 3])
    bx0, bx1, by0, by1 = xs.min(), xs.max() + 1, ys.min(), ys.max() + 1
    crop = arr[by0:by1, bx0:bx1].astype(np.float32) / 255.0
    ov = (int(bx0), int(by0), crop[..., [2, 1, 0]] * 255.0, crop[..., 3:4])
    _S["bars"][key] = ov
    return ov


def init_worker():
    _S["bars"] = {}
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    d = np.sqrt(((xx - W / 2) / (W * 0.72)) ** 2 + ((yy - H * 0.52) / (H * 0.78)) ** 2)
    vig = 1.0 - np.clip(d - 0.55, 0, 1) ** 1.6 * 0.75
    _S["vig"] = cv2.merge([np.clip(vig * 255, 0, 255).astype(np.uint8)] * 3)
    v = np.arange(256, dtype=np.float32) / 255.0
    _S["lut"] = np.clip((255.0 * v ** 0.96 - 128.0) * 1.05 + 128.0, 0, 255).astype(np.uint8)
    rng = np.random.default_rng(7)
    bank = []
    for _ in range(8):   # film grain: 8 half-resolution noise frames, reused in turn
        nz = rng.normal(0, 1.4, (H // 2, W // 2)).astype(np.float32)
        nz = cv2.resize(nz, (W, H), interpolation=cv2.INTER_NEAREST)
        pos = cv2.merge([np.clip(np.rint(nz), 0, 255).astype(np.uint8)] * 3)
        neg = cv2.merge([np.clip(np.rint(-nz), 0, 255).astype(np.uint8)] * 3)
        bank.append((pos, neg))
    _S["grain"] = bank


def grade(img, k):
    """img: uint8 BGR. Bloom on the highlights, a gentle contrast curve, vignette, grain (all 8-bit, saturating)."""
    small = cv2.resize(img, (W // 4, H // 4), interpolation=cv2.INTER_AREA)
    hi = cv2.subtract(small, np.full_like(small, 150))
    hi = cv2.GaussianBlur(hi, (0, 0), 14)
    bloom = cv2.resize(hi, (W, H), interpolation=cv2.INTER_LINEAR)
    img = cv2.addWeighted(img, 1.0, bloom, 0.69, 0)
    img = cv2.LUT(img, _S["lut"])
    img = cv2.multiply(img, _S["vig"], scale=1.0 / 255.0)
    pos, neg = _S["grain"][k % len(_S["grain"])]
    return cv2.subtract(cv2.add(img, pos), neg)


def zoom(img, z, cx, cy):
    cx = min(max(cx, W / (2 * z)), W - W / (2 * z))          # keep the crop inside the picture
    cy = min(max(cy, H / (2 * z)), H - H / (2 * z))
    M = np.float32([[z, 0, W / 2 - z * cx], [0, z, H / 2 - z * cy]])
    return cv2.warpAffine(img, M, (W, H), flags=cv2.INTER_CUBIC, borderMode=cv2.BORDER_REPLICATE)


class TakeReader:
    """Reads a take's frames in increasing order from one ffmpeg decoder that starts near the first one needed."""

    def __init__(self, path, first, last):
        self.first = first
        self.pos = first - 1
        # -ss half a frame early: mkv time stamps are whole milliseconds, so frame n can sit a hair before n/30 s.
        ss = max(first - 0.5, 0) / FPS
        self.p = subprocess.Popen(["ffmpeg", "-loglevel", "error", "-threads", "2", "-ss", "%.4f" % ss, "-i", path,
                                   "-frames:v", str(last - first + 1), "-f", "rawvideo", "-pix_fmt", "bgr24", "-"],
                                  stdout=subprocess.PIPE, bufsize=W * H * 3 * 2)
        self.buf = {}             # frame number -> frame
        self.next_idx = first

    def _read(self):
        raw = self.p.stdout.read(W * H * 3)
        return np.frombuffer(raw, np.uint8).reshape(H, W, 3) if len(raw) == W * H * 3 else None

    def get(self, idx):
        """Frames idx and idx + 1 (either is None past the end of what was decoded)."""
        while self.next_idx <= idx + 1:
            f = self._read()
            if f is None:
                break
            self.buf[self.next_idx] = f
            self.next_idx += 1
        for k in [k for k in self.buf if k < idx]:
            del self.buf[k]
        return self.buf.get(idx), self.buf.get(idx + 1)

    def close(self):
        self.p.stdout.close()
        self.p.kill()


def render_chunk(task):
    build, seg, k0, k1, out = task
    if os.path.exists(out):
        return out, 0.0
    t0 = time.time()
    src = os.path.join(build, seg["src"] + ".mkv")
    def pos(k):
        """The take frame (fractional) shown at output frame k."""
        tau = k / FPS - seg["start"]
        tl = seg.get("tail")
        if tl and tau >= tl["at"]:
            p = tl["src"] + (tau - tl["at"]) * tl["speed"] * FPS
        else:
            p = seg["src0"] + tau * seg["speed"] * FPS
        return min(p, seg["src1"] - 1)
    a0 = int(math.floor(pos(k0)))
    a1 = min(int(math.floor(pos(k1 - 1))) + 1, seg["src1"] - 1)
    reader = TakeReader(src, a0, a1)
    tmp = out + ".part.mkv"
    enc = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "bgr24", "-s", "%dx%d" % (W, H), "-r", str(FPS),
                            "-i", "-", "-c:v", "libx264", "-preset", "veryfast", "-crf", "8", "-pix_fmt", "yuv444p", "-threads", "2", tmp],
                           stdin=subprocess.PIPE)
    L = seg["length"]
    last = None
    for k in range(k0, k1):
        tau = k / FPS - seg["start"]
        p = pos(k)
        a = int(math.floor(p))
        frac = p - a
        cur, nxt = reader.get(a)
        if cur is None:
            cur = last
        img = cv2.addWeighted(cur, 1 - frac, nxt, frac, 0) if (frac > 0.02 and nxt is not None and a + 1 < seg["src1"]) else cur
        last = cur
        z = seg["zoom"][0] + (seg["zoom"][1] - seg["zoom"][0]) * ease(tau / L)
        if z > 1.001:
            img = zoom(img, z, seg["focus"][0], seg["focus"][1])
        img = grade(img, k)
        cur_cap = None
        for ci, c in enumerate(seg["caps"]):
            if tau >= c["at"]:
                cur_cap = ci
        layers = []          # (text, n, game, alpha), drawn in order
        pc = seg.get("prev_cap")
        # Across a seamless join the last segment's caption stays up until this one's first caption is due, then hands
        # over quickly (out in 0.2 s, the new one in just after) so two lines of text never sit on top of each other.
        hand = pc is not None and cur_cap == 0
        if pc and (cur_cap is None or (hand and tau - seg["caps"][0]["at"] < 0.2)):
            layers.append((pc["text"], pc["n"], pc["game"], 1.0 - ease((tau - seg["caps"][0]["at"]) / 0.2) if hand else 1.0))
        if cur_cap is not None:
            c = seg["caps"][cur_cap]
            is_last = cur_cap + 1 >= len(seg["caps"])
            out_fade = ease((L - tau) / 0.35) if (is_last and not seg.get("join_next")) else 1.0
            in_fade = ease((tau - c["at"] - 0.15) / 0.3) if hand else ease((tau - c["at"]) / 0.35)
            layers.append((c["text"], seg.get("n", 0), seg["kind"] == "game", in_fade * out_fade))
        for text, n_, game_, al in layers:
            if al > 0.01:
                bx, by, rgb, alpha = bar_overlay(text[0], text[1], n_, 10, game_)
                h_, w_ = alpha.shape[:2]
                roi = img[by:by + h_, bx:bx + w_].astype(np.float32)
                m = alpha * al
                img = img.copy() if img is cur else img
                img[by:by + h_, bx:bx + w_] = np.clip(roi * (1 - m) + rgb * m, 0, 255).astype(np.uint8)
        fade_in = 1e9 if seg.get("join_prev") else tau
        fade_out = 1e9 if seg.get("join_next") else L - tau
        dip = ease(min(fade_in, fade_out) / DIP)
        if dip < 0.999:
            img = cv2.convertScaleAbs(img, alpha=dip)
        enc.stdin.write(np.ascontiguousarray(img).tobytes())
    enc.stdin.close()
    enc.wait()
    reader.close()
    os.replace(tmp, out)
    return out, time.time() - t0


# ------------------------------------------------------------------------------------------------ main
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build")
    ap.add_argument("--workers", type=int, default=11)
    ap.add_argument("--maxspeed", type=float, default=1.6)
    ap.add_argument("--minspeed", type=float, default=0.85)
    ap.add_argument("--overrides", default="", help='JSON: {"<lesson>": {trim_start, trim_end, maxspeed, zoom, focus}, "game": {from, len, caps, vo}}')
    ap.add_argument("--only-plan", action="store_true")
    ap.add_argument("--chunk", type=int, default=90)
    ap.add_argument("--out", default="main.mkv")
    a = ap.parse_args()
    build = os.path.abspath(a.build)
    over = json.load(open(os.path.join(build, a.overrides) if a.overrides and not os.path.isabs(a.overrides) else a.overrides)) if a.overrides else {}
    plan = build_plan(build, a.maxspeed, a.minspeed, over)
    json.dump(plan, open(os.path.join(build, "plan.json"), "w"), indent=1)
    for s in plan["segments"]:
        print("%-7s n=%-2s start %6.1f  len %5.1f s  speed %.2f  src %d-%d" % (s["kind"], s.get("n", ""), s["start"], s["length"], s["speed"], s["src0"], s["src1"]))
    total = int(round(plan["total"] * FPS))
    print("total %.1f s (%d frames)" % (plan["total"], total))
    if a.only_plan:
        return

    # chunks: never across a segment boundary; the name is a hash of everything that decides its pixels
    chunks_dir = os.path.join(build, "chunks")
    os.makedirs(chunks_dir, exist_ok=True)
    stamps = {name: os.path.getmtime(os.path.join(build, name + ".mkv")) for name in {s["src"] for s in plan["segments"]}}
    tasks = []
    for s in plan["segments"]:
        k_start = int(round(s["start"] * FPS))
        k_end = min(int(round((s["start"] + s["length"]) * FPS)), total)
        for k0 in range(k_start, k_end, a.chunk):
            k1 = min(k0 + a.chunk, k_end)
            h = hashlib.sha1(json.dumps([VERSION, s, k0, k1, stamps[s["src"]]], sort_keys=True).encode()).hexdigest()[:16]
            tasks.append((build, s, k0, k1, os.path.join(chunks_dir, "c%06d_%s.mkv" % (k0, h))))
    todo = [t for t in tasks if not os.path.exists(t[4])]
    print("%d chunks, %d to render (%d kept)" % (len(tasks), len(todo), len(tasks) - len(todo)), flush=True)
    t0 = time.time()
    # longest first, so the pool does not end waiting on one big chunk
    with Pool(a.workers, initializer=init_worker) as pool:
        done = 0
        for out, secs in pool.imap_unordered(render_chunk, sorted(todo, key=lambda t: -(t[3] - t[2]))):
            done += 1
            if done % 10 == 0 or done == len(todo):
                el = time.time() - t0
                frames = sum(t[3] - t[2] for t in todo[:done])
                print("  %d/%d chunks, %.0f s, about %.1f frames/s" % (done, len(todo), el, frames / max(el, 1e-6)), flush=True)
    lst = os.path.join(build, "chunks.txt")
    open(lst, "w").write("".join("file '%s'\n" % t[4].replace("\\", "/") for t in tasks))
    subprocess.check_call(["ffmpeg", "-y", "-loglevel", "error", "-f", "concat", "-safe", "0", "-i", lst, "-c", "copy", os.path.join(build, a.out)])
    keep = {os.path.basename(t[4]) for t in tasks}
    for f in os.listdir(chunks_dir):           # drop chunks no plan uses any more
        if f not in keep:
            os.remove(os.path.join(chunks_dir, f))
    print("wrote %s (%d frames) in %.0f s" % (os.path.join(build, a.out), total, time.time() - t0))


if __name__ == "__main__":
    main()
