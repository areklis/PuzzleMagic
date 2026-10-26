# Wyrd Hands demo video (about 2:50, 1080p30, narrated)

Everything is rendered offline: the game advances exactly 1/30 s per frame however long a frame takes, so the result does
not depend on the GPU's live speed, and the game's sound (`-DeterministicAudio`) stays in step with the frames.
Work folder: `C:\WyrdBuild` (SSD; about 4 GB). Keep it off the D: hard disk: heavy reads there stall the Local web sites.

Measured on the RX 6400 / Ryzen 5 3600 (2026-10-26): lessons take 6.5 min, gameplay take 2.5 min, compositing about
25 frames/s (a few seconds when only a few chunks changed), assembly about 15 min with the AV1 copy at preset 6 (the AV1 encoder is the slow part; `--no-av1` skips it).

1. **Game takes** (one game at a time; never while the editor is open or a build runs). Common flags:
   `-game -windowed -resx=1920 -resy=1080 -theme=halloween -nosplash -NoScreenMessages -UseFixedTimeStep -FPS=30
   -DeterministicAudio -cleanframe -log -ExecCmds="r.Streaming.PoolSize 900"`, plus
   `-capturevideo=C:\WyrdBuild\<take>.mkv -recordaudio=<seconds> -abslog=C:\WyrdBuild\<take>.log`.
   The sound lands in `Saved/Recording/demo_audio.wav`: copy it to `C:\WyrdBuild\<take>.wav` before the next take.
   - lessons: `-lessons -lessonstart=2 -lessonpace=0.8 -nocaption` with `-recordaudio=175` (`-lessonfrom=10` starts at lesson 10).
   - gameplay: `-demo -botinterval=1.4 -treatpacket -packetevery=13 -treatchoice=treat,riddle,trick -treatoffer=3 -tricksegment=4
     -bonustiles` with `-recordaudio=60` (a packet every 13 s; the bot takes treat, riddle and trick in turn; the wheel lands on x2 NEXT).
   - Never pass `-benchmark`: it makes Unreal skip the audio device, so the WAV is empty.
   - `-capturevideo` streams every frame (UI included) straight into ffmpeg (x264 CRF 6, 4:4:4). It replaced `-captureframes`
     (a PNG per frame), which was about 10x slower. It takes the engine's UI screenshot each frame through
     `UGameViewportClient::OnScreenshotCaptured`; reading the window's back buffer directly (FFrameGrabber) gave coloured
     specks on this AMD card under DirectX 12.
2. `narration.py C:\WyrdBuild`: the narrator's lines (Kokoro, `bm_george`) to `vo/*.wav` and `durations.json`; one line per
   on-screen lesson step (`l10a` ... `l10e`). Needs `KOKORO_DIR` (the venv and models live in `D:\WyrdCapture\tts`).
3. `hook.py --out hook.mkv --bg <board frame>` and `hook.py --mode end --out end.mkv --bg <board frame>`: the opening and the end card.
4. `compose.py C:\WyrdBuild --overrides overrides.json`: times each lesson so that every narration line ends before the next step
   appears, adds the caption bar, zoom, bloom, grade and grain, and writes `plan.json` and `main.mkv`. The output is cut into
   chunks rendered in parallel and cached in `chunks/` by content, so after a change only the affected chunks are rendered again.
   `overrides.json`: per-lesson `maxspeed` / `trim_end`; `game` is a list of clips (`from`, `len`, `caps`, `vo`) of the gameplay take.
   Where one segment's footage simply continues into the next (all the lessons; adjacent gameplay clips) they are joined
   seamlessly: no dip to black, the zoom carries on from where it stopped, and the caption hands over. Only a real jump in
   the footage (lessons to gameplay, a skipped stretch of gameplay) dips to black. The chunk cache keys on the plan, not
   the code: after changing how frames are drawn, bump `VERSION` (or delete the affected chunks).
5. `assemble.py C:\WyrdBuild`: mixes narration, the game's sound and music (ducked, -16 LUFS), crossfades hook / main / end once
   and feeds both encoders in the same pass: `Demo/WyrdHands_Demo.mp4` (H.264 CRF 14) and `Demo/WyrdHands_Demo_AV1.mp4` (`--no-av1` skips it).

Narration (locked): opening "Wyrd. The old word for fate. Every tile points somewhere. Follow them, and the dark gives way.
Wyrd Hands."; end "Wyrd Hands. Some nights, fate is yours to point." Name: Wyrd Hands, subtitle "a dark folklore tile game";
no release claim.
