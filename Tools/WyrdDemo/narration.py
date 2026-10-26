#!/usr/bin/env python3
"""Wyrd Hands demo: the narration script and its voice. Renders every line with Kokoro (offline TTS) into
<out>/vo/<id>.wav (44.1 kHz stereo, with the same presence/room chain as the Halloween ad) and writes
<out>/vo/durations.json, which the compositor uses to pace the lessons.

    KOKORO_DIR=<dir with kokoro-v1.0.onnx and voices-v1.0.bin> python Tools/WyrdDemo/narration.py <outdir>
"""
import json, os, subprocess, sys
import numpy as np
import soundfile as sf

SR = 44100
NARRATOR = ("bm_george", 0.84, 0.97)          # voice, speed, pitch factor (a touch below natural)

# id -> line. Order is the order they are heard. Lessons L1..L10 match the in-game lessons (PuzzleLessons.cpp).
LINES = [
    ("h1", "Wyrd. The old word for fate."),
    ("h2", "Every tile points somewhere."),
    ("h3", "Follow them, and the dark gives way."),
    ("title", "Wyrd Hands."),
    ("l1a", "Drag a piece onto the board."),
    ("l1b", "It stays where you drop it."),
    ("l2", "Every tile carries a skeleton hand: up, right, down, or left. Pieces can never be turned."),
    ("l3", "A hand on the edge, pointing away, starts a route. A hand pointing out of the board ends it."),
    ("l4a", "Join them, hand to hand, and the whole chain breaks apart."),
    ("l4b", "Ten points a route, two for every tile."),
    ("l5", "A route may turn a corner."),
    ("l6a", "But a chain that comes back to where it began is a circuit."),
    ("l6b", "It breaks, and scores nothing."),
    ("l7", "Not the right piece yet? Keep it in hold."),
    ("l8a", "Pumpkins and potions appear as your score grows."),
    ("l8b", "Link them to an edge for bonus points."),
    ("l9a", "Clear routes back to back to build a combo, and gather luck."),
    ("l9b", "Every third step earns a relic."),
    ("l9c", "Holy Light purges the board. Reroll deals a fresh tray."),
    ("l10a", "Every three hundred points, someone knocks."),
    ("l10b", "Treat yourself to luck, or a relic."),
    ("l10c", "Answer a riddle of dark folklore."),
    ("l10d", "Or dare the trick, and spin the wheel of fortunes."),
    ("l10e", "Now you know the rite."),
    ("g1", "Chain after chain, the luck builds."),
    ("g2", "Keep your luck. Let it run out, and the dark wakes."),
    ("end", "Wyrd Hands. Some nights, fate is yours to point."),
]


def render(outdir):
    from kokoro_onnx import Kokoro
    kdir = os.environ.get("KOKORO_DIR", ".")
    k = Kokoro(os.path.join(kdir, "kokoro-v1.0.onnx"), os.path.join(kdir, "voices-v1.0.bin"))
    vo = os.path.join(outdir, "vo")
    os.makedirs(vo, exist_ok=True)
    voice, speed, pitch = NARRATOR
    durs = {}
    for lid, text in LINES:
        samples, sr = k.create(text, voice=voice, speed=speed, lang="en-gb")
        raw = os.path.join(vo, lid + ".raw.wav")
        sf.write(raw, samples, sr)
        dst = os.path.join(vo, lid + ".wav")
        fx = ("asetrate=%d,aresample=%d,atempo=%.4f,highpass=f=70,equalizer=f=320:t=q:w=1.2:g=-2,"
              "equalizer=f=4200:t=q:w=1.4:g=3,acompressor=threshold=-22dB:ratio=3:attack=8:release=150:makeup=3,"
              "aecho=0.9:0.9:30|50:0.08|0.04" % (int(sr * pitch), SR, 1 / pitch))
        subprocess.check_call(["ffmpeg", "-y", "-loglevel", "error", "-i", raw, "-af", fx, "-ac", "2", "-ar", str(SR), dst])
        os.remove(raw)
        data, _ = sf.read(dst, dtype="float32")
        durs[lid] = len(data) / SR
        print("%-6s %5.2f s  %s" % (lid, durs[lid], text))
    json.dump(durs, open(os.path.join(vo, "durations.json"), "w"), indent=1)
    print("total %.1f s" % sum(durs.values()))


if __name__ == "__main__":
    render(os.path.abspath(sys.argv[1]))
