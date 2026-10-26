#!/usr/bin/env python3
"""Wyrd Hands demo: joins the opening, the main part and the end card, mixes the narration, the game's own sound and the
music, and encodes the finished video (H.264 master plus an AV1 copy).

    python Tools/WyrdDemo/assemble.py <builddir> [--out Demo/WyrdHands_Demo.mp4] [--no-av1] [--crf 14]

<builddir> holds hook.mkv, main.mkv, end.mkv (hook.py, compose.py), plan.json, vo/*.wav + durations.json (narration.py),
lessons.wav and game.wav (the game's own mix from the offline takes).
One ffmpeg pass crossfades the parts and runs both encoders together. Timeline: hook 0 -> 13.2 s; the main part starts 0.6 s before the hook ends (crossfade); the end card starts 0.6 s before the main part ends.
Audio: narration on top; the game's mix under it, ducked 7 dB while the narrator speaks; the drone under the opening, the organ under the end card;
the whole mix is normalised to -16 LUFS with a true-peak limiter.
"""
import argparse, json, os, subprocess
import numpy as np
import wave

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
RAW = os.path.join(ROOT, "RawAudio")
SR, FPS = 44100, 30
XF = 0.6
XJ = 0.03           # crossfade where the game sound carries on across a join
HOOK_S, END_S = 13.2, 7.0
HOOK_CUES = [("h1", 0.8), ("h2", 3.8), ("h3", 6.4), ("title", 10.0)]
END_CUES = [("end", 0.5)]


def ff(args, out=None):
    cmd = ["ffmpeg", "-y", "-hide_banner", "-loglevel", "error"] + args
    if out:
        return np.frombuffer(subprocess.check_output(cmd + ["-f", "f32le", "-ac", "2", "-ar", str(SR), "-"]), np.float32).reshape(-1, 2).copy()
    subprocess.check_call(cmd)


def load(path, ss=0.0, dur=None, tempo=1.0):
    args = ["-ss", "%.3f" % ss]
    if dur:
        args += ["-t", "%.3f" % dur]
    args += ["-i", path]
    if abs(tempo - 1.0) > 0.005:
        # atempo takes 0.5-2.0 per stage
        chain, t = [], tempo
        while t > 2.0:
            chain.append("atempo=2.0"); t /= 2.0
        while t < 0.5:
            chain.append("atempo=0.5"); t /= 0.5
        chain.append("atempo=%.5f" % t)
        args += ["-af", ",".join(chain)]
    return ff(args, out=True)


def place(bus, clip, at, gain=1.0, fade=0.0, fade_out=None):
    """Adds clip to bus at `at` seconds, fading in over `fade` s and out over `fade_out` s (default: the same)."""
    i = int(max(at, 0) * SR)
    if i >= len(bus):
        return
    clip = clip[: len(bus) - i].copy()
    for f, head in ((fade, True), (fade if fade_out is None else fade_out, False)):
        n = min(int(f * SR), len(clip))
        if n > 0:
            if head:
                clip[:n] *= np.linspace(0, 1, n)[:, None]
            else:
                clip[-n:] *= np.linspace(1, 0, n)[:, None]
    bus[i:i + len(clip)] += clip * gain


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("build")
    ap.add_argument("--out", default=os.path.join(ROOT, "Demo", "WyrdHands_Demo.mp4"))
    ap.add_argument("--no-av1", action="store_true")
    ap.add_argument("--crf", type=int, default=14)
    ap.add_argument("--av1-crf", type=int, default=22)
    ap.add_argument("--av1-preset", type=int, default=6, help="SVT-AV1 speed: 6 is about 3x faster than 4 for a slightly larger file")
    a = ap.parse_args()
    b = os.path.abspath(a.build)
    j = lambda *p: os.path.join(b, *p)
    plan = json.load(open(j("plan.json")))
    main_len = plan["total"]
    main_at = HOOK_S - XF
    end_at = main_at + main_len - XF
    total = end_at + END_S
    print("hook %.1f | main %.1f at %.1f | end at %.1f | total %.1f s" % (HOOK_S, main_len, main_at, end_at, total))

    # ---------------- audio
    n = int((total + 1.0) * SR)
    vo = np.zeros((n, 2), np.float32)
    game = np.zeros((n, 2), np.float32)
    mus = np.zeros((n, 2), np.float32)
    voice = lambda lid: ff(["-i", j("vo", lid + ".wav")], out=True)
    for lid, at in HOOK_CUES:
        place(vo, voice(lid), at)
    for s in plan["segments"]:
        t0 = main_at + s["start"]
        for c in s.get("vo_cues", []):
            place(vo, voice(c["id"]), main_at + c["at"])
        wav = j(s["src"] + ".wav")
        if os.path.exists(wav):
            # The game's sound follows the picture: one piece per speed (a lesson's slower tail is a second piece).
            # Where the footage continues (inside a segment, or a seamless join) the pieces overlap by XJ and crossfade,
            # so the sound and music carry on; only a real cut fades out and in.
            tl = s.get("tail")
            pieces = [(0.0, s["src0"], tl["src"] if tl else s["src1"], s["speed"], tl["at"] if tl else s["length"])]
            if tl:
                pieces.append((tl["at"], tl["src"], s["src1"], tl["speed"], s["length"] - tl["at"]))
            for k, (at, f0, f1, sp, dur) in enumerate(pieces):
                first, last = k == 0, k == len(pieces) - 1
                clip = load(wav, f0 / FPS, (f1 - f0) / FPS + 0.3, tempo=sp)
                carry_on = not last or s.get("join_next")
                clip = clip[: int((dur + (XJ if carry_on else 0.0)) * SR)]
                fin = 0.12 if (first and not s.get("join_prev")) else XJ
                place(game, clip, t0 + at, 1.0, fade=fin, fade_out=XJ if carry_on else 0.12)
    for lid, at in END_CUES:
        place(vo, voice(lid), end_at + at)
    drone = load(os.path.join(RAW, "AMB_Drone.wav"), 0, HOOK_S + 2)
    drone *= np.minimum(1, np.arange(len(drone)) / (2.5 * SR))[:, None]
    drone *= np.clip((HOOK_S + 1.2 - np.arange(len(drone)) / SR) / 1.8, 0, 1)[:, None]
    place(mus, drone, 0, 0.9)
    organ = load(os.path.join(RAW, "MUS_Gothic.wav"), 0, END_S + 3)
    place(mus, organ, end_at - 0.3, 0.9, fade=1.0)

    rms = lambda x: float(np.sqrt(np.mean(x[np.abs(x).max(1) > 1e-4] ** 2))) if np.any(np.abs(x).max(1) > 1e-4) else 1.0
    vo *= 0.17 / rms(vo)
    game *= (0.11 / rms(game)) if rms(game) > 1e-6 else 1.0
    mus *= (0.17 / rms(mus)) * 10 ** (-12 / 20) if rms(mus) > 1e-6 else 1.0
    lvl = np.convolve(np.abs(vo).max(1), np.ones(2205) / 2205, "same")
    duck = np.convolve((lvl > 0.01).astype(np.float32), np.ones(int(0.35 * SR)) / int(0.35 * SR), "same")
    duck = (1 - np.clip(duck, 0, 1) * (1 - 10 ** (-7 / 20)))[:, None]
    mix = vo + (game + mus) * duck
    mix = np.tanh(mix * 1.1) / np.tanh(1.1)
    mix *= 0.89 / np.abs(mix).max()
    wavp = j("audio_mix.wav")
    with wave.open(wavp, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((mix * 32767).astype(np.int16).tobytes())
    norm = j("audio_norm.wav")
    ff(["-i", wavp, "-af", "loudnorm=I=-16:TP=-1.5:LRA=9", "-ar", "48000", "-t", "%.2f" % total, norm])

    # ---------------- picture + encode, in one pass: the parts are crossfaded once and the same frames feed both encoders
    # at the same time (no lossless master file in between).
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    xf = ("[0:v][1:v]xfade=transition=fade:duration=%.2f:offset=%.3f[a];[a][2:v]xfade=transition=fade:duration=%.2f:offset=%.3f,fps=%d"
          % (XF, main_at, XF, end_at, FPS))
    av1 = os.path.splitext(a.out)[0] + "_AV1.mp4"
    graph = xf + ("[v]" if a.no_av1 else ",split=2[v][v2]")
    h264 = ["-map", "[v]", "-map", "3:a", "-c:v", "libx264", "-preset", "slow", "-crf", str(a.crf), "-tune", "film", "-pix_fmt", "yuv420p",
            "-profile:v", "high", "-c:a", "aac", "-b:a", "192k", "-movflags", "+faststart", "-t", "%.2f" % total, a.out]
    svt = ["-map", "[v2]", "-map", "3:a", "-c:v", "libsvtav1", "-preset", str(a.av1_preset), "-crf", str(a.av1_crf), "-pix_fmt", "yuv420p10le", "-g", "240",
           "-svtav1-params", "tune=0:enable-overlays=1", "-c:a", "libopus", "-b:a", "160k", "-movflags", "+faststart", "-t", "%.2f" % total, av1]
    ff(["-i", j("hook.mkv"), "-i", j("main.mkv"), "-i", j("end.mkv"), "-i", norm, "-filter_complex", graph] + h264 + ([] if a.no_av1 else svt))
    print("wrote %s (%.1f MB)" % (a.out, os.path.getsize(a.out) / 1e6))
    if not a.no_av1:
        print("wrote %s (%.1f MB)" % (av1, os.path.getsize(av1) / 1e6))


if __name__ == "__main__":
    main()
