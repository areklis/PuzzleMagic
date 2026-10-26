"""Softens the bright one-shot SFX: transposes the bell-like ones down, low-passes everything above the
mid range and rounds the attacks, keeping each file's original peak level. Originals are kept in
RawAudio/_orig_before_soften (the script always reads from there, so it can be re-run)."""
import os, shutil
import numpy as np
import scipy.io.wavfile as wav
from scipy.signal import butter, sosfilt, resample_poly

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
RAW = os.path.join(ROOT, "RawAudio")
ORIG = os.path.join(RAW, "_orig_before_soften")
# name: (playback-speed factor applied by resampling, low-pass cutoff Hz)
PLAN = {
    "SFXG_Relic":   (0.75, 2400),   # was the shrillest: bell fundamental ~1.3 kHz, played up to 1.5x
    "SFXG_Ward":    (0.84, 2600),
    "SFXG_Blessed": (0.84, 2600),
    "SFXG_Clear":   (0.84, 2600),
    "SFXG_Holy":    (0.89, 2600),
    "SFXG_Flicker": (0.80, 1800),   # 11% of its energy sat above 3 kHz
}

def to_float(d):
    if d.dtype == np.int16: return d / 32768.0
    if d.dtype == np.int32: return d / 2147483648.0
    return d.astype(np.float64)

for name, (speed, cutoff) in PLAN.items():
    src = os.path.join(ORIG, name + ".wav")
    if not os.path.exists(src):
        shutil.copy2(os.path.join(RAW, name + ".wav"), src)
    sr, d = wav.read(src)
    x = to_float(d)
    peak0 = np.abs(x).max()
    num, den = int(round(speed * 1000)), 1000
    x = resample_poly(x, den, num, axis=0)      # slower playback = lower pitch, longer tail
    sos = butter(4, cutoff, btype="low", fs=sr, output="sos")
    x = sosfilt(sos, x, axis=0)
    ramp = int(0.004 * sr)                      # 4 ms fade-in so the attack is not clicky
    env = np.ones(len(x)); env[:ramp] = np.linspace(0, 1, ramp)
    x = x * (env[:, None] if x.ndim > 1 else env)
    x *= peak0 / max(np.abs(x).max(), 1e-9)
    wav.write(os.path.join(RAW, name + ".wav"), sr, (np.clip(x, -1, 1) * 32767).astype(np.int16))
    print(f"{name}: speed {speed}, low-pass {cutoff} Hz, {len(x)/sr:.1f}s")
