#!/usr/bin/env python3
"""Puzzle Magic Halloween demo from offline renders: title card, the How-to-play lessons, slow bot gameplay and an
end card, encoded with SVT-AV1 (10-bit) and Opus in an .mp4, at the best quality that stays under a size limit.

    python Tools/make_offline_video.py <capturedir> [--out Demo/PuzzleMagic_Halloween_Demo_AV1.mp4] [--max-mb 24.5]

<capturedir> holds two takes rendered with -UseFixedTimeStep -FPS=30 -DeterministicAudio -captureframes=<dir> -recordaudio=N
(game time then advances exactly 1/30 s per saved frame, so frame k is at k/30 s in the take's audio):
    lessons/f_000000.png ... + lessons.wav    (-lessons -lessonstart=2)
    game/f_000000.png ...    + game.wav       (-demo -botinterval=3.2 ...)
"""
import argparse, os, subprocess
from make_halloween_video import card, run, ROOT, W, H, FPS

TITLE_S, END_S, XFADE = 4.0, 4.0, 0.6
LESSON_FROM, GAME_FROM = 1.0, 3.0      # seconds skipped at the start of each take


def frames(path):
    return len([f for f in os.listdir(path) if f.endswith(".png")])


def seq_clip(dir_, start, dur, out):
    run(["-framerate", str(FPS), "-start_number", str(int(start * FPS)), "-i", os.path.join(dir_, "f_%06d.png"),
         "-frames:v", str(int(dur * FPS)), "-vf", "scale=%d:%d,format=yuv444p" % (W, H), "-c:v", "libx264", "-preset", "veryfast", "-qp", "0", out])


def still(png, secs, out):
    run(["-loop", "1", "-framerate", str(FPS), "-t", "%.3f" % secs, "-i", png, "-vf", "scale=%d:%d,format=yuv444p" % (W, H),
         "-c:v", "libx264", "-preset", "veryfast", "-qp", "0", out])


def main(cap, out, max_mb):
    tmp = os.path.join(cap, "work")
    os.makedirs(tmp, exist_ok=True)
    j = lambda name: os.path.join(tmp, name)
    l_dur = frames(os.path.join(cap, "lessons")) / FPS - LESSON_FROM
    g_dur = frames(os.path.join(cap, "game")) / FPS - GAME_FROM
    print("lessons %.1f s, gameplay %.1f s" % (l_dur, g_dur))

    run(["-i", os.path.join(cap, "game", "f_%06d.png" % int(40 * FPS)), j("bgframe.png")])
    title = card(tmp, "title.png", "PUZZLE MAGIC", "How to play - a Halloween puzzle of skeleton hands", j("bgframe.png"))
    end = card(tmp, "end.png", "TRICK OR TREAT", "Puzzle Magic - every night", j("bgframe.png"))

    parts = [(j("c_title.mkv"), TITLE_S), (j("c_lessons.mkv"), l_dur), (j("c_game.mkv"), g_dur), (j("c_end.mkv"), END_S)]
    still(title, TITLE_S, parts[0][0])
    seq_clip(os.path.join(cap, "lessons"), LESSON_FROM, l_dur, parts[1][0])
    seq_clip(os.path.join(cap, "game"), GAME_FROM, g_dur, parts[2][0])
    still(end, END_S, parts[3][0])

    inputs, filt, last, t, starts = [], [], "[0:v]", 0.0, [0.0]
    for path, _ in parts:
        inputs += ["-i", path]
    for i in range(1, len(parts)):
        t += parts[i - 1][1] - XFADE
        starts.append(t)
        filt.append("%s[%d:v]xfade=transition=fade:duration=%.2f:offset=%.3f[v%d]" % (last, i, XFADE, t, i))
        last = "[v%d]" % i
    total = t + parts[-1][1]
    master = j("master.mkv")
    run(inputs + ["-filter_complex", ";".join(filt), "-map", last, "-c:v", "libx264", "-preset", "veryfast", "-qp", "0", "-r", str(FPS), master])

    mus = os.path.join(ROOT, "RawAudio", "MUS_Chant.wav")
    fc = ("[0:a]atrim=start=4:duration=%.2f,asetpts=PTS-STARTPTS,aformat=sample_rates=48000:channel_layouts=stereo,afade=t=in:d=1.5,afade=t=out:st=%.2f:d=1.0[m];"
          "[1:a]atrim=start=%.3f:duration=%.3f,asetpts=PTS-STARTPTS,aformat=sample_rates=48000:channel_layouts=stereo,afade=t=in:d=0.6,afade=t=out:st=%.3f:d=1.0,adelay=%d|%d[l];"
          "[2:a]atrim=start=%.3f:duration=%.3f,asetpts=PTS-STARTPTS,aformat=sample_rates=48000:channel_layouts=stereo,afade=t=in:d=0.6,afade=t=out:st=%.3f:d=2.0,adelay=%d|%d[g];"
          "[m][l][g]amix=inputs=3:duration=longest:normalize=0,alimiter=limit=0.89:level=false,apad=whole_dur=%.2f,atrim=0:%.2f[a]") % (
        TITLE_S + 0.5, TITLE_S - 0.5,
        LESSON_FROM, l_dur, l_dur - 1.0, int(starts[1] * 1000), int(starts[1] * 1000),
        GAME_FROM, g_dur, g_dur - 2.0, int(starts[2] * 1000), int(starts[2] * 1000),
        total, total)
    aud = j("audio.wav")
    run(["-i", mus, "-i", os.path.join(cap, "lessons.wav"), "-i", os.path.join(cap, "game.wav"), "-filter_complex", fc, "-map", "[a]", "-ar", "48000", aud])
    opus = j("audio.opus.mka")
    run(["-i", aud, "-c:a", "libopus", "-b:a", "96k", opus])

    # SVT-AV1, 10-bit, tuned for how it looks rather than for PSNR. Find the lowest CRF (best quality) that fits:
    # search with a quick preset, then the final encode with the slow one at the same CRF (which only gets smaller).
    def encode(crf, preset, dst):
        run(["-i", master, "-i", opus, "-map", "0:v", "-map", "1:a", "-c:v", "libsvtav1", "-preset", str(preset), "-crf", str(crf),
             "-pix_fmt", "yuv420p10le", "-g", "300", "-svtav1-params", "tune=0:enable-overlays=1", "-c:a", "copy",
             "-movflags", "+faststart", dst])
        return os.path.getsize(dst) / 1e6
    lo, hi, best = 18, 50, None
    while lo <= hi:
        crf = (lo + hi) // 2
        mb = encode(crf, 8, j("probe.mp4"))
        print("  crf %d (preset 8): %.1f MB" % (crf, mb))
        if mb <= max_mb * 0.97:
            best, hi = crf, crf - 1
        else:
            lo = crf + 1
    crf = best if best is not None else 50
    mb = encode(crf, 4, out)
    while mb > max_mb and crf < 63:
        crf += 1
        mb = encode(crf, 4, out)
    print("total %.1f s; wrote %s at crf %d: %.1f MB" % (total, out, crf, mb))


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("capturedir")
    ap.add_argument("--out", default=os.path.join(ROOT, "Demo", "PuzzleMagic_Halloween_Demo_AV1.mp4"))
    ap.add_argument("--max-mb", type=float, default=24.5)
    a = ap.parse_args()
    main(os.path.abspath(a.capturedir), os.path.abspath(a.out), a.max_mb)
