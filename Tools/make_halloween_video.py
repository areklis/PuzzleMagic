#!/usr/bin/env python3
"""Puzzle Magic Halloween video: title card, the six How-to-play pages, real gameplay with the game's own audio mix,
and an end card. 1280x720, 30 fps, H.264 + AAC, sized to stay under 25 MB.

    python Tools/make_halloween_video.py <workdir> [--page-seconds 5] [--game-seconds 52] [--out Demo/<name>.mp4]

<workdir> holds what Tools/record_video.ps1 and the game produced:
    tut0.png .. tut5.png   a PrintWindow still of each tutorial page (-tutorial -tutorialpage=N -treatpacket -bonustiles)
    game.mp4               the recording (-demo -treatpacket -treatchoice=trick -treatoffer=3 -tricksegment=4 -bonustiles)
    stamp.txt              UTC time of game.mp4 frame 0
    demo_audio.wav, log_start.txt   the game's audio mix (-recordaudio=N) and the UTC time of its "PuzzleRecord: audio recording started" line
Needs Pillow, numpy and ffmpeg. Output: Demo/PuzzleMagic_Halloween_Tutorial.mp4
"""
import datetime, os, subprocess, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
W, H, FPS = 1280, 720, 30
FONTS = os.path.join(ROOT, "Content", "UI", "Fonts")
TITLE = os.path.join(FONTS, "CinzelDecorative-Black.ttf")
BODY = os.path.join(FONTS, "LilitaOne-Regular.ttf")
OUT = os.path.join(ROOT, "Demo", "PuzzleMagic_Halloween_Tutorial.mp4")
TARGET_BYTES = 23_500_000          # the limit is 25 MB; leave headroom

TITLE_S, PAGE_S, XFADE, GAME_S, END_S = 4.0, 5.0, 0.6, 52.0, 4.0
NPAGES = 6


def utc(path):
    return datetime.datetime.strptime(open(path).read().strip(), "%Y-%m-%d %H:%M:%S.%f")


def card(work, name, big, small, frame_src, dark=0.62):
    """A text card over a blurred, darkened game frame."""
    bg = Image.open(frame_src).convert("RGB").resize((W, H)).filter(ImageFilter.GaussianBlur(7))
    bg = Image.eval(bg, lambda v: int(v * (1 - dark)))
    d = ImageDraw.Draw(bg)
    f1, f2 = ImageFont.truetype(TITLE, 92), ImageFont.truetype(BODY, 44)
    for text, font, y, fill in ((big, f1, 270, (255, 196, 80)), (small, f2, 400, (200, 255, 120))):
        w = d.textlength(text, font=font)
        d.text(((W - w) / 2 + 3, y + 4), text, font=font, fill=(10, 4, 20))
        d.text(((W - w) / 2, y), text, font=font, fill=fill)
    path = os.path.join(work, name)
    bg.save(path)
    return path


def run(args):
    subprocess.check_call(["ffmpeg", "-y", "-hide_banner", "-loglevel", "error"] + args)


def main(work):
    # --- audio offset of the gameplay recording ---------------------------------------------------
    offset = (utc(os.path.join(work, "stamp.txt")) - utc(os.path.join(work, "log_start.txt"))).total_seconds()
    print("gameplay audio starts %.2f s into the game's recording" % offset)

    # --- still cards --------------------------------------------------------------------------------
    run(["-ss", "6", "-i", os.path.join(work, "game.mp4"), "-frames:v", "1", os.path.join(work, "bgframe.png")])
    title = card(work, "title.png", "PUZZLE MAGIC", "A Halloween puzzle of skeleton hands", os.path.join(work, "bgframe.png"))
    end = card(work, "end.png", "TRICK OR TREAT", "Puzzle Magic - every night", os.path.join(work, "bgframe.png"))

    # --- video: each segment to a clip, then crossfade the stills and cut to the gameplay ------------
    clips = []
    def still(png, secs, name):
        out = os.path.join(work, name)
        run(["-loop", "1", "-framerate", str(FPS), "-t", "%.3f" % secs, "-i", png, "-vf", "scale=%d:%d,format=yuv420p" % (W, H),
             "-c:v", "libx264", "-preset", "veryfast", "-crf", "10", "-r", str(FPS), out])
        return out
    seq = [still(title, TITLE_S, "c_title.mp4")]
    seq += [still(os.path.join(work, "tut%d.png" % i), PAGE_S, "c_tut%d.mp4" % i) for i in range(NPAGES)]
    game = os.path.join(work, "c_game.mp4")
    run(["-i", os.path.join(work, "game.mp4"), "-t", "%.3f" % GAME_S, "-vf", "scale=%d:%d,format=yuv420p" % (W, H),
         "-c:v", "libx264", "-preset", "veryfast", "-crf", "10", "-r", str(FPS), game])
    seq.append(game)
    seq.append(still(end, END_S, "c_end.mp4"))

    # xfade chain
    inputs, filt, last, t = [], [], "[0:v]", 0.0
    durs = [TITLE_S] + [PAGE_S] * NPAGES + [GAME_S, END_S]
    for i, s in enumerate(seq):
        inputs += ["-i", s]
    for i in range(1, len(seq)):
        t += durs[i - 1] - XFADE
        out = "[v%d]" % i
        filt.append("%s[%d:v]xfade=transition=fade:duration=%.2f:offset=%.3f%s" % (last, i, XFADE, t, out))
        last = out
    total = t + durs[-1]
    vid = os.path.join(work, "video_nocomp.mp4")
    run(inputs + ["-filter_complex", ";".join(filt), "-map", last, "-c:v", "libx264", "-preset", "veryfast", "-crf", "10", "-r", str(FPS), vid])
    print("video %.1f s" % total)

    # --- audio: chant under the title and tutorial, the game's own mix under the gameplay ---------------
    game_start = TITLE_S - XFADE + NPAGES * (PAGE_S - XFADE)      # where the gameplay clip begins on the timeline
    tut_len = game_start + 1.0
    mus = os.path.join(ROOT, "RawAudio", "MUS_Chant.wav")
    aud = os.path.join(work, "audio.wav")
    fc = (
        "[0:a]atrim=start=4:duration=%.2f,asetpts=PTS-STARTPTS,volume=0.9,afade=t=in:d=2,afade=t=out:st=%.2f:d=1.2,aformat=channel_layouts=stereo[m];"
        "[1:a]atrim=start=%.3f:duration=%.2f,asetpts=PTS-STARTPTS,aformat=channel_layouts=stereo,afade=t=in:d=0.4,afade=t=out:st=%.2f:d=2.0,adelay=%d|%d[g];"
        "[m][g]amix=inputs=2:duration=longest:normalize=0,alimiter=limit=0.89:level=false,apad=whole_dur=%.2f,atrim=0:%.2f[a]"
    ) % (tut_len, tut_len - 1.2, offset, GAME_S, GAME_S - 2.0, int(game_start * 1000), int(game_start * 1000), total, total)
    run(["-i", mus, "-i", os.path.join(work, "demo_audio.wav"), "-filter_complex", fc, "-map", "[a]", "-ar", "44100", aud])

    # --- final encode: two-pass H.264 to the byte budget ------------------------------------------------
    abits = 128_000
    vbits = int(TARGET_BYTES * 8 / total) - abits
    print("video bitrate %d kbps" % (vbits // 1000))
    log = os.path.join(work, "x264pass")
    venc = ["-c:v", "libx264", "-preset", "slow", "-b:v", str(vbits), "-maxrate", str(int(vbits * 1.6)),
            "-bufsize", str(int(vbits * 2)), "-pix_fmt", "yuv420p", "-r", str(FPS), "-profile:v", "high", "-passlogfile", log]
    run(["-i", vid] + venc + ["-pass", "1", "-an", "-f", "mp4", os.devnull])
    run(["-i", vid, "-i", aud] + venc + ["-pass", "2", "-map", "0:v", "-map", "1:a", "-c:a", "aac", "-b:a", str(abits),
                                        "-movflags", "+faststart", "-shortest", OUT])
    print("wrote %s (%.1f MB)" % (OUT, os.path.getsize(OUT) / 1e6))


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("workdir")
    ap.add_argument("--page-seconds", type=float, default=PAGE_S, help="how long each How-to-play page stays up")
    ap.add_argument("--game-seconds", type=float, default=GAME_S, help="how much of game.mp4 to use")
    ap.add_argument("--out", default=OUT)
    a = ap.parse_args()
    PAGE_S, GAME_S, OUT = a.page_seconds, a.game_seconds, os.path.abspath(a.out)
    main(os.path.abspath(a.workdir))
