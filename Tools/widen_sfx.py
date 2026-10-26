"""Gives the one-shot SFX real stereo width. Most were nearly mono (left/right correlation 0.9 and up): the side
signal is raised and a 9 ms delayed copy of the middle is added to it, so each sound opens out without moving
off centre (the game pans them by board position). Each file keeps its peak level. The unwidened versions are kept
in RawAudio/_orig_before_widen, and the script always reads from there, so it can be re-run."""
import os, shutil
import numpy as np
import scipy.io.wavfile as wav

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
RAW = os.path.join(ROOT, "RawAudio")
ORIG = os.path.join(RAW, "_orig_before_widen")
NAMES = ["SFXG_Place", "SFXG_Clear", "SFXG_Blessed", "SFXG_Holy", "SFXG_Relic", "SFXG_ComboLost", "SFXG_GameOver",
         "SFXG_Ward", "SFXG_Hex", "SFXG_Strike", "SFXG_Gargoyle"]
SIDE_GAIN, HAAS_MS, HAAS_GAIN = 1.8, 9.0, 0.3

os.makedirs(ORIG, exist_ok=True)
for name in NAMES:
    src = os.path.join(ORIG, name + ".wav")
    if not os.path.exists(src):
        shutil.copy2(os.path.join(RAW, name + ".wav"), src)
    sr, d = wav.read(src)
    x = d.astype(np.float64) / (32768.0 if d.dtype == np.int16 else 1.0)
    if x.ndim == 1:
        x = np.stack([x, x], 1)
    mid, side = (x[:, 0] + x[:, 1]) * 0.5, (x[:, 0] - x[:, 1]) * 0.5
    lag = int(sr * HAAS_MS / 1000)
    delayed = np.concatenate([np.zeros(lag), mid[:-lag]])
    side = side * SIDE_GAIN + delayed * HAAS_GAIN
    y = np.stack([mid + side, mid - side], 1)
    y *= np.abs(x).max() / max(np.abs(y).max(), 1e-9)
    wav.write(os.path.join(RAW, name + ".wav"), sr, (np.clip(y, -1, 1) * 32767).astype(np.int16))
    print("%s: L/R correlation %.2f -> %.2f" % (name, np.corrcoef(x[:, 0], x[:, 1])[0, 1], np.corrcoef(y[:, 0], y[:, 1])[0, 1]))
