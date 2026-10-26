#!/usr/bin/env python3
"""Puzzle Magic Halloween demo: title card, the in-game How-to-play lessons (-lessons), slow bot gameplay and an
end card, each with the game's own audio mix. 1280x720, 30 fps, H.264 + AAC, sized under 25 MB.

    python Tools/make_lessons_video.py <workdir> [--out Demo/PuzzleMagic_Halloween_Lessons.mp4]

<workdir> holds two takes made with Tools/record_video.ps1 and -recordaudio=N:
    lessons.mp4, stamp_lessons.txt, lessons_audio.wav, lessons_log.txt   (-lessons -lessonstart=S)
    game.mp4, stamp_game.txt, game_audio.wav, game_log.txt                (-demo -botinterval=S ...)
stamp_*.txt is the UTC time of the video's frame 0; *_log.txt holds the UTC times (one per line, "YYYY-MM-DD HH:MM:SS.fff")
of "audio recording started" and, for the lessons, of "first lesson" and "PuzzleLessons: done".
"""
import argparse, datetime, os, subprocess
from make_halloween_video import card, run, ROOT, W, H, FPS

TARGET_BYTES = 23_500_000
TITLE_S, END_S, XFADE = 4.0, 4.0, 0.6
LEAD_IN, LESSON_TAIL = 1.0, 7.0      # seconds kept before the first lesson and after the last one starts


def utc_lines(path):
    return [datetime.datetime.strptime(l.strip(), "%Y-%m-%d %H:%M:%S.%f") for l in open(path) if l.strip()]


def clip(src, start, dur, out):
    run(["-ss", "%.3f" % start, "-i", src, "-t", "%.3f" % dur, "-vf", "scale=%d:%d,format=yuv420p" % (W, H),
         "-c:v", "libx264", "-preset", "veryfast", "-crf", "10", "-r", str(FPS), "-an", out])


def still(png, secs, out):
    run(["-loop", "1", "-framerate", str(FPS), "-t", "%.3f" % secs, "-i", png, "-vf", "scale=%d:%d,format=yuv420p" % (W, H),
         "-c:v", "libx264", "-preset", "veryfast", "-crf", "10", "-r", str(FPS), out])


def main(work, out, game_seconds):
    j = lambda name: os.path.join(work, name)

    # Lessons: from just before the first caption to a little after the last step.
    stamp = utc_lines(j("stamp_lessons.txt"))[0]
    rec_start, first, done = utc_lines(j("lessons_log.txt"))
    l_start = (first - stamp).total_seconds() - LEAD_IN
    l_dur = (done - first).total_seconds() + LEAD_IN + LESSON_TAIL
    l_audio = (stamp - rec_start).total_seconds() + l_start
    # Gameplay: from the start of the take.
    g_stamp = utc_lines(j("stamp_game.txt"))[0]
    g_rec = utc_lines(j("game_log.txt"))[0]
    g_audio = (g_stamp - g_rec).total_seconds()
    print("lessons %.1f s from %.1f s (audio %.1f s); gameplay %.1f s (audio %.1f s)" % (l_dur, l_start, l_audio, game_seconds, g_audio))

    run(["-ss", "40", "-i", j("game.mp4"), "-frames:v", "1", j("bgframe.png")])
    title = card(work, "title.png", "PUZZLE MAGIC", "How to play - a Halloween puzzle of skeleton hands", j("bgframe.png"))
    end = card(work, "end.png", "TRICK OR TREAT", "Puzzle Magic - every night", j("bgframe.png"))

    parts = [(j("c_title.mp4"), TITLE_S), (j("c_lessons.mp4"), l_dur), (j("c_game.mp4"), game_seconds), (j("c_end.mp4"), END_S)]
    still(title, TITLE_S, parts[0][0])
    clip(j("lessons.mp4"), l_start, l_dur, parts[1][0])
    clip(j("game.mp4"), 0.0, game_seconds, parts[2][0])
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
    vid = j("video_nocomp.mp4")
    run(inputs + ["-filter_complex", ";".join(filt), "-map", last, "-c:v", "libx264", "-preset", "veryfast", "-crf", "10", "-r", str(FPS), vid])

    # Audio: chant under the title, then each take's own mix at its place on the timeline.
    mus = os.path.join(ROOT, "RawAudio", "MUS_Chant.wav")
    fc = ("[0:a]atrim=start=4:duration=%.2f,asetpts=PTS-STARTPTS,afade=t=in:d=1.5,afade=t=out:st=%.2f:d=1.0,aformat=channel_layouts=stereo[m];"
          "[1:a]atrim=start=%.3f:duration=%.3f,asetpts=PTS-STARTPTS,aformat=sample_rates=48000:channel_layouts=stereo,afade=t=in:d=0.6,afade=t=out:st=%.3f:d=1.0,adelay=%d|%d[l];"
          "[2:a]atrim=start=%.3f:duration=%.3f,asetpts=PTS-STARTPTS,aformat=sample_rates=48000:channel_layouts=stereo,afade=t=in:d=0.6,afade=t=out:st=%.3f:d=2.0,adelay=%d|%d[g];"
          "[m]aresample=48000[m2];[m2][l][g]amix=inputs=3:duration=longest:normalize=0,alimiter=limit=0.89:level=false,apad=whole_dur=%.2f,atrim=0:%.2f[a]") % (
        TITLE_S + 0.5, TITLE_S - 0.5,
        l_audio, l_dur, l_dur - 1.0, int(starts[1] * 1000), int(starts[1] * 1000),
        g_audio, game_seconds, game_seconds - 2.0, int(starts[2] * 1000), int(starts[2] * 1000),
        total, total)
    aud = j("audio.wav")
    run(["-i", mus, "-i", j("lessons_audio.wav"), "-i", j("game_audio.wav"), "-filter_complex", fc, "-map", "[a]", "-ar", "48000", aud])

    abits = 96_000
    vbits = int(TARGET_BYTES * 8 / total) - abits
    print("total %.1f s, video bitrate %d kbps" % (total, vbits // 1000))
    venc = ["-c:v", "libx264", "-preset", "slower", "-tune", "animation", "-b:v", str(vbits), "-maxrate", str(int(vbits * 2.5)),
            "-bufsize", str(int(vbits * 4)), "-pix_fmt", "yuv420p", "-r", str(FPS), "-profile:v", "high", "-passlogfile", j("x264pass")]
    run(["-i", vid] + venc + ["-pass", "1", "-an", "-f", "mp4", os.devnull])
    run(["-i", vid, "-i", aud] + venc + ["-pass", "2", "-map", "0:v", "-map", "1:a", "-c:a", "aac", "-b:a", str(abits),
                                        "-movflags", "+faststart", "-shortest", out])
    print("wrote %s (%.1f MB)" % (out, os.path.getsize(out) / 1e6))


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("workdir")
    ap.add_argument("--out", default=os.path.join(ROOT, "Demo", "PuzzleMagic_Halloween_Lessons.mp4"))
    ap.add_argument("--game-seconds", type=float, default=60.0)
    a = ap.parse_args()
    main(os.path.abspath(a.workdir), os.path.abspath(a.out), a.game_seconds)
