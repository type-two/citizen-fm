# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy"]
# ///
"""Measure what CITIZEN's simulator checks recorded (apps/citizen/build/host/*.wav, made by ./build.sh citizen host).
Prints every measurement; exits 1 if one is out.

    uv run apps/citizen/tools/check_audio.py
"""
import pathlib
import sys
import wave

import numpy as np

FS = 44100
REC = pathlib.Path(__file__).resolve().parent.parent / "build" / "host"
fails = 0


def load(name):
    with wave.open(str(REC / name), "rb") as w:
        n, ch, sw = w.getnframes(), w.getnchannels(), w.getsampwidth()
        raw = np.frombuffer(w.readframes(n), dtype=np.uint8).reshape(-1, sw)
    if sw == 2:
        v = raw.view("<i2").astype(float).reshape(-1) / 32768
    else:
        b = raw.astype(np.int32)
        v = (b[:, 0] | b[:, 1] << 8 | (b[:, 2].astype(np.int8).astype(np.int32) << 16)) / 8388608
    return v.reshape(-1, ch)


def spectrum(name):
    x = load(name).sum(axis=1)
    x = x[np.abs(x) > 0.0005]
    return np.fft.rfftfreq(len(x), 1 / FS), np.abs(np.fft.rfft(x * np.hanning(len(x))))


def lowest(name):
    """the lowest strong partial: the note"""
    f, sp = spectrum(name)
    return f[np.argmax(sp > sp.max() * 0.2)]


def centre(name):
    """where the weight of the spectrum is, Hz: how bright"""
    f, sp = spectrum(name)
    return (f * sp ** 2).sum() / (sp ** 2).sum()


def check(what, got, lo, hi):
    global fails
    ok = lo <= got <= hi
    fails += not ok
    print(f"{'ok  ' if ok else 'FAIL'} {what}: {got:.2f} (want {lo} .. {hi})")


check("root.wav note, Hz (C4 is 261.6)", lowest("root.wav"), 255, 268)
check("octave.wav note, Hz (C5 is 523.3)", lowest("octave.wav"), 512, 535)
check("the built-in picture's foot is brighter than its top, times", centre("scan100.wav") / centre("scan000.wav"), 1.5, 50)
a, b = centre("art000.wav"), centre("art100.wav")
check("the artwork's top and foot sound different, times", max(a, b) / min(a, b), 1.15, 50)
check("the artwork does not sound like the built-in, times", max(a, centre("scan000.wav")) / min(a, centre("scan000.wav")), 1.15, 50)
check("live_before.wav note, Hz (the artwork, C4)", lowest("live_before.wav"), 255, 268)
check("live_during.wav note, Hz (the live wave, still C4)", lowest("live_during.wav"), 255, 268)
def alike(a, b, f0=261.63):
    """how alike two recordings of one note are in tone: 1 the same, 0 nothing in common (their first 24 harmonics)"""
    def harmonics(name):
        f, sp = spectrum(name)
        return np.array([sp[(f > f0 * k * 0.97) & (f < f0 * k * 1.03)].max() for k in range(1, 25)])
    x, y = harmonics(a), harmonics(b)
    return float(x @ y / np.sqrt((x @ x) * (y @ y)))


check("the live picture does not sound like the artwork, alike", alike("live_during.wav", "live_before.wav"), 0.0, 0.9)
check("after it the artwork sounds as before, alike", alike("live_after.wav", "live_before.wav"), 0.97, 1.0)
x = load("curve_notes.wav").sum(axis=1)                  # a curve TO NOTES, a ramp looping twice a second: a run of notes
step, notes = FS // 20, set()
for i in range(0, len(x) - step, step):
    seg = x[i:i + step]
    if np.abs(seg).max() < 0.02:
        continue
    sp = np.abs(np.fft.rfft(seg * np.hanning(step), 8 * step))
    f = np.fft.rfftfreq(8 * step, 1 / FS)
    notes.add(int(round(69 + 12 * np.log2(f[np.argmax(sp > sp.max() * 0.3)] / 440))))
check("curve_notes.wav different notes heard", len(notes), 4, 40)
check("curve_notes.wav lowest note (C3 is 48; a twentieth of a second is a coarse ruler down there)", min(notes), 42, 52)
for name in ("root.wav", "art000.wav", "art100.wav", "chord.wav"):
    check(f"{name} peak (no clipping)", np.abs(load(name)).max(), 0.02, 0.98)
sys.exit(1 if fails else 0)
