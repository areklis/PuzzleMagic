# Wyrd Hands demo video (about 2:40, 1080p30, narrated)

Pipeline, in order. Everything is offline: the game renders frames at its own pace, so quality does not depend on the
GPU's live speed. Work folder: `D:\WyrdCapture` (about 40 GB of PNG frames; delete when done).

1. **Game takes** (one game instance at a time; never while the editor is open or a build runs). Common flags:
   `-game -windowed -resx=1920 -resy=1080 -theme=halloween -nosplash -NoScreenMessages -UseFixedTimeStep -FPS=30
   -DeterministicAudio -cleanframe -log -abslog=<file> -ExecCmds="r.Streaming.PoolSize 900"`
   - **Do not pass `-benchmark`**: it makes Unreal skip the audio device, so the WAV is empty (and "audio saved" is still logged).
   - frames + sound of a take: add `-captureframes=<dir> -recordaudio=<seconds>`; the sound lands in `Saved/Recording/demo_audio.wav`
     (copy it to `<build>/lessons.wav` or `game.wav` before the next take overwrites it).
   - lessons take: `-lessons -lessonstart=2 -lessonpace=0.8 -nocaption` (the video draws its own captions from the log lines
     `PuzzleCaption|frame|...`). Run it twice if you only want sound: without `-captureframes` it runs about real time, and its game
     times match the frame take to the millisecond (checked with the `PuzzleCapT|lesson|time` log lines).
   - gameplay take: `-demo -botinterval=1.4 -treatpacket -treatchoice=treat,riddle,trick -treatoffer=3 -tricksegment=4 -bonustiles`.
   - speed on the RX 6400 at 1080p: about 2.6 frames per second with PNG capture.
2. `narration.py <build>`: the narrator's lines (Kokoro, `bm_george`) to `<build>/vo/*.wav` and `durations.json`. Needs
   `KOKORO_DIR` (kokoro-v1.0.onnx + voices-v1.0.bin) and a venv with kokoro-onnx, soundfile, numpy, pillow, opencv-python-headless.
3. `hook.py --out hook.mkv --bg <board frame>` and `hook.py --mode end --out end.mkv --bg <board frame>`: the opening and the end card.
4. `compose.py <build> --overrides overrides.json`: re-times each lesson to its narration, adds captions, zoom, bloom, grade and grain
   (12-process pool), writes `plan.json` and `main.mkv`. `overrides.json` sets per-lesson `maxspeed` / `trim_end` and the gameplay
   `from` / `len` / captions / narration cues.
5. `assemble.py <build>`: crossfades hook, main and end, mixes narration + the game's sound + music (ducked, -16 LUFS), and encodes
   `Demo/WyrdHands_Demo.mp4` (H.264) and `Demo/WyrdHands_Demo_AV1.mp4`.

Narration (locked): the opening says "Wyrd. The old word for fate. Every tile points somewhere. Follow them, and the dark gives way.
Wyrd Hands."; the end says "Wyrd Hands. Some nights, fate is yours to point." Name: Wyrd Hands, subtitle "a dark folklore tile game"; no
release claim.
