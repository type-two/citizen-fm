#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy", "pillow", "psd-tools>=1.10", "mido", "python-rtmidi", "imageio-ffmpeg",
#                 "syphon-python; sys_platform == 'darwin'", "mss",
#                 "pyobjc-framework-Quartz; sys_platform == 'darwin'", "pyobjc-framework-Cocoa; sys_platform == 'darwin'"]
# ///
"""CITIZEN's Mac side: turn a design file into artwork the FM-1 plays, send it, and pass its MIDI on.

    citizen.py make FILE [-o OUT.czn] [--as wave|spectrum] [--fit cover|contain] [--slit Y|all] [--preview OUT.png]
    citizen.py send FILE            make it if it is not a .czn, then send it to the FM-1 over USB
    citizen.py live SOURCE          a moving picture plays the FM-1 as it runs: SOURCE is a video file (looped),
                                    "syphon" (the first Syphon server on this Mac) or "syphon:NAME",
                                    "screen" (the whole main screen), "screen:pick" (click two corners),
                                    "screen:X,Y,W,H" or "screen:APP" (that program's biggest window),
                                    or "pen" (no picture: the pen or mouse alone moves the curves)
                                    [--fps N] [--as wave|spectrum] [--flip] [--for SECONDS] [--pen]
    citizen.py bridge --to NAME     pass the FM-1's notes and controllers on to another MIDI port, and that
                                    port's clock and notes back (MAC mode: the Mac is the cable)
    citizen.py devices [WORDS]      the machines whose controls it knows by name (an online list of about 480)
    citizen.py device WORDS         send one machine's controls to the FM-1: a curve's OUT then steps through them
                                    by name. [--pick filter,lfo] keeps only those; [--dry] shows them, sends nothing;
                                    "device none" takes the list away; [--csv FILE] reads a list of your own
    citizen.py ports                the MIDI ports this Mac has
    citizen.py frames FILE.czn      the SysEx frames as hex lines (the simulator's "frames" command reads them)
    citizen.py liveframes VIDEO N   the first N live frames of a video as hex lines, two lines each
    citizen.py demo OUT.psd         a small Photoshop file with a picture and two curve layers, to try it with
    citizen.py demo OUT.mp4         a three-second video, to try it with

FILE is a Photoshop file (.psd, .psb), an Affinity file (.af, .afphoto, .afdesign: its picture only; export a PSD
from Affinity to bring curve layers too), any picture (.png, .jpg, .tif) or a video (.mp4, .mov, .gif ...).

What becomes what:
  the picture    64 waves, one for each band from top to bottom ("wave": a band's brightness from left to right
                 is the wave's shape; "spectrum": it is the loudness of 32 harmonics, low ones on the left)
  the colours    the screen's two colours, and a scale: a colour's hue is a pitch class (red C, round the wheel)
  curve layers   a layer whose name starts with "curve" (curve 1 .. curve 4) is a modulation shape: its top edge
                 from the left of the canvas to the right, high on the canvas is high. A pixel layer or a pen path.
                 Curve layers are left out of the picture.

A video (make, send): 64 moments of it, first to last, are the 64 waves, so SCAN moves through its time. Each moment is
one line across the frame (--slit: how far down, 0 top .. 1 foot, or "all" for the whole frame's columns averaged), and
the picture on the FM-1 is those lines stacked: time runs down it. Its four curves are the video's own movement over
its length: 1 brightness, 2 motion, 3 warmth (red against blue), 4 where the light is, left to right.

The screen live (live screen...): the same as a moving picture, read from part of the Mac's screen, so a canvas in
Photoshop, Affinity or anything else plays as it is painted. With --pen the pen (or mouse) is the playhead: while
it is over the area the wave is the row under it, and the four curves are the pen itself: 1 how far across, 2 how
high, 3 pressure (a mouse: 1 while its button is down), 4 speed. "live pen" sends those four alone, with the
FM-1's artwork still the sound.

A moving picture live (live): every frame, the row the FM-1's SCAN points at becomes the wave that plays, and the
same four measures take the place of the curves while it lasts. The FM-1 answers each wave with its scan, so its
knob, its curves and the pressure on its keys move the row that is read.
"""
import argparse
import colorsys
import pathlib
import struct
import sys
import time

import numpy as np
from PIL import Image

ROWS, WLEN, IMG_W, IMG_H, NCURVE, CLEN, NCOL = 64, 256, 240, 80, 4, 256, 8
ART_BYTES = 72244
MAGIC = 0x315A5443
PIECE = 448
SX = [0x7D, 0x43, 0x5A]
AFFINITY = (".af", ".afphoto", ".afdesign", ".afpub")
VIDEO = (".mp4", ".mov", ".m4v", ".mkv", ".webm", ".avi", ".gif", ".mpg", ".mpeg")
LUMA = np.array([0.299, 0.587, 0.114])
NOTE = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
STATUS = ["done", "wrong size", "out of order", "bad checksum", "not artwork", "busy saving"]


def fnv(b):
    h = 2166136261
    for x in b:
        h = ((h ^ x) * 16777619) & 0xFFFFFFFF
    return h


# ------------------------------------------------------------------ reading ---
def is_curve(layer):
    return layer.name.strip().lower().startswith("curve")


def curve_number(name, used):
    digits = "".join(c for c in name if c.isdigit())
    n = int(digits) - 1 if digits else -1
    if not 0 <= n < NCURVE or n in used:
        n = next((i for i in range(NCURVE) if i not in used), -1)
    return n


def bezier(p0, c0, c1, p1, steps=24):
    t = np.linspace(0, 1, steps)[:, None]
    return (1 - t) ** 3 * p0 + 3 * (1 - t) ** 2 * t * c0 + 3 * (1 - t) * t ** 2 * c1 + t ** 3 * p1


def curve_from_path(layer, w, h):
    """a pen path: its knots are fractions of the canvas, (y, x)"""
    pts = []
    for sub in layer.vector_mask.paths:
        knots = list(sub)
        for a, b in zip(knots, knots[1:] + ([knots[0]] if sub.is_closed() else [])):
            seg = bezier(np.array(a.anchor), np.array(a.leaving), np.array(b.preceding), np.array(b.anchor))
            pts.append(seg)
    if not pts:
        return None
    pts = np.concatenate(pts)
    top = np.full(w, np.nan)
    xs = np.clip((pts[:, 1] * (w - 1)).round().astype(int), 0, w - 1)
    ys = np.clip(pts[:, 0] * (h - 1), 0, h - 1)
    for x, y in zip(xs, ys):
        if np.isnan(top[x]) or y < top[x]:
            top[x] = y
    return top


def curve_from_pixels(layer, w, h):
    im = layer.composite() if hasattr(layer, "composite") else layer.topil()
    if im is None:
        return None
    a = np.zeros((h, w), dtype=np.uint8)
    src = np.asarray(im.convert("RGBA"))[:, :, 3]
    x0, y0 = max(layer.left, 0), max(layer.top, 0)
    sx, sy = x0 - layer.left, y0 - layer.top
    hh, ww = min(src.shape[0] - sy, h - y0), min(src.shape[1] - sx, w - x0)
    if hh <= 0 or ww <= 0:
        return None
    a[y0:y0 + hh, x0:x0 + ww] = src[sy:sy + hh, sx:sx + ww]
    ink = a > 32
    top = np.where(ink.any(axis=0), ink.argmax(axis=0).astype(float), np.nan)
    return top


def curve_points(top, h):
    """the top edge at every canvas column -> 256 heights, gaps joined up"""
    ok = ~np.isnan(top)
    if ok.sum() < 2:
        return None
    x = np.arange(len(top))
    full = np.interp(x, x[ok], top[ok])
    pts = np.interp(np.linspace(0, len(top) - 1, CLEN), x, full)
    return np.clip(np.round(127 * (1 - pts / max(h - 1, 1))), 0, 127).astype(np.uint8)


def affinity_preview(path):
    """an Affinity file's own preview: the biggest PNG inside it (512 pixels on its long side). Its layers are in a
    form of Affinity's own that nothing else reads, so there are no curves this way: export a PSD for those"""
    import io
    data, best, at = pathlib.Path(path).read_bytes(), None, 0
    while (at := data.find(b"\x89PNG\r\n\x1a\n", at)) >= 0:
        end = data.find(b"IEND", at)
        if end > 0:
            try:
                im = Image.open(io.BytesIO(data[at:end + 8]))
                im.load()
                if best is None or im.width * im.height > best.width * best.height:
                    best = im
            except Exception:
                pass
        at += 8
    if best is None:
        sys.exit(f"{path}: no preview found in it. In Affinity, File > Export > PSD and send that instead")
    print(f"  an Affinity file: read from its own preview ({best.width} x {best.height}). For curve layers, "
          f"File > Export > PSD in Affinity and send the PSD")
    return best


def read(path):
    """-> (the picture as RGB, {curve number: 256 heights})"""
    path = pathlib.Path(path)
    curves = {}
    if path.suffix.lower() in AFFINITY:
        pic = affinity_preview(path)
        rgba = pic.convert("RGBA")
        flat = Image.new("RGB", rgba.size)
        flat.paste(rgba, mask=rgba.split()[3])
        return flat, curves
    if path.suffix.lower() in (".psd", ".psb"):
        from psd_tools import PSDImage
        psd = PSDImage.open(path)
        w, h = psd.width, psd.height
        layers = [l for l in psd.descendants() if is_curve(l)]
        if layers:
            pic = psd.composite(layer_filter=lambda l: l.is_visible() and not is_curve(l), force=True)
        else:
            pic = psd.composite()
        for layer in sorted(layers, key=lambda l: l.name.lower()):
            n = curve_number(layer.name, curves)
            if n < 0:
                print(f"  {layer.name!r}: more than {NCURVE} curve layers, left out")
                continue
            top = None
            if getattr(layer, "has_vector_mask", lambda: False)() and layer.vector_mask is not None:
                top = curve_from_path(layer, w, h)
            if top is None:
                top = curve_from_pixels(layer, w, h)
            pts = curve_points(top, h) if top is not None else None
            if pts is None:
                print(f"  {layer.name!r}: nothing drawn on it, left out")
                continue
            curves[n] = pts
            print(f"  {layer.name!r} -> curve {n + 1}: from {pts[0]} to {pts[-1]}, {pts.min()} .. {pts.max()}")
        if pic is None:
            pic = Image.new("RGB", (w, h))
    else:
        pic = Image.open(path)
    if pic.mode in ("RGBA", "LA", "P"):                     # see-through is black, as on the FM-1's screen
        rgba = pic.convert("RGBA")
        pic = Image.new("RGB", rgba.size)
        pic.paste(rgba, mask=rgba.split()[3])
    return pic.convert("RGB"), curves


# ------------------------------------------------------------------- making ---
def stand_in(n):
    i = np.arange(CLEN)
    return [i // 2, np.where(i < 128, i, 255 - i), np.round(63.5 - 63.5 * np.sin(2 * np.pi * i / CLEN)),
            np.array([20, 96, 48, 127, 0, 72, 110, 36])[i // 32]][n].astype(np.uint8)


def waves(lum, how):
    """lum: rows x 256, 0 .. 1 -> as many waves of 256 samples, int16"""
    out = np.zeros((len(lum), WLEN))
    sine = np.sin(2 * np.pi * np.arange(WLEN) / WLEN)
    for r in range(len(lum)):
        row = lum[r]
        if how == "spectrum":
            n = 32
            amp = row.reshape(n, WLEN // n).mean(axis=1) ** 2
            k = np.arange(1, n + 1)
            ph = np.pi * k * k / n                           # phases that keep the peaks down
            w = (amp[:, None] / np.sqrt(k)[:, None] * np.sin(2 * np.pi * k[:, None] * np.arange(WLEN) / WLEN + ph[:, None])).sum(axis=0)
        else:
            w = row - np.linspace(row[0], row[-1], WLEN)     # its ends meet, so it loops without a click
            w = w - w.mean()
        peak = np.abs(w).max()
        out[r] = w / peak if peak > 0.02 else sine * 0.5     # a flat band is a quiet sine
    return np.round(out * 29000).astype("<i2")


def palette(pic):
    """-> (up to 8 colours as RGB, strongest first; the scale's 12 bits; its root)"""
    small = pic.resize((64, 64), Image.BILINEAR).quantize(NCOL, method=Image.MEDIANCUT)
    counts = sorted(small.getcolors(), reverse=True)
    pal = small.getpalette()
    cols = []
    for count, i in counts:
        r, g, b = pal[3 * i:3 * i + 3]
        h, s, v = colorsys.rgb_to_hsv(r / 255, g / 255, b / 255)
        cols.append((s * v * (count / 4096) ** 0.5, count / 4096, h, s, v, (r, g, b)))
    cols.sort(reverse=True)
    scale, root = 0, None
    for _, share, h, s, v, _ in cols:
        if s > 0.15 and v > 0.15 and share > 0.02:
            pc = int(round(h * 12)) % 12
            scale |= 1 << pc
            root = pc if root is None else root
    if bin(scale).count("1") < 3:                            # too few colours for a scale: every note
        scale, root = 0xFFF, root or 0
    rgb = []
    for n, (_, _, h, s, v, c) in enumerate(cols):            # the first two are drawn as text: bright enough to read
        if n < 2:
            c = tuple(int(round(x * 255)) for x in colorsys.hsv_to_rgb(h, s, max(v, 0.8 if n == 0 else 0.65)))
        rgb.append(c)
    return rgb, scale, root


def rgb565(c):
    return (c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3


def make(path, how="wave", fit="cover", preview=None, slit=0.5):
    if pathlib.Path(path).suffix.lower() in VIDEO:
        return make_video(path, how, slit, preview)
    pic, curves = read(path)
    w, h = pic.size
    if fit == "cover":                                       # fill the screen's 3 : 1 strip from the middle
        if w * IMG_H > h * IMG_W:
            cw = h * IMG_W // IMG_H
            crop = pic.crop(((w - cw) // 2, 0, (w - cw) // 2 + cw, h))
        else:
            ch = w * IMG_H // IMG_W
            crop = pic.crop((0, (h - ch) // 2, w, (h - ch) // 2 + ch))
        shown = crop.resize((IMG_W, IMG_H), Image.LANCZOS)
        y0, ih = 0, IMG_H
    else:                                                    # all of it, with black at the sides or top and bottom
        crop = pic
        k = min(IMG_W / w, IMG_H / h)
        sw, ih = max(1, round(w * k)), max(1, round(h * k))
        shown = Image.new("RGB", (IMG_W, IMG_H))
        y0 = (IMG_H - ih) // 2
        shown.paste(crop.resize((sw, ih), Image.LANCZOS), ((IMG_W - sw) // 2, y0))
    lum = np.asarray(crop.convert("L").resize((WLEN, ROWS), Image.LANCZOS), dtype=float) / 255
    print(f"{art_name(path)}: {w} x {h}, waves as {how}, {len(curves)} curve layer(s)")
    return pack(path, waves(lum, how), crop, shown, y0, ih, curves, preview)


def art_name(path):
    return "".join(c for c in pathlib.Path(path).stem.upper() if c.isalnum() or c in " -_")[:23] or "ARTWORK"


def pixels565(im):
    """a picture -> its pixels as the FM-1's screen takes them: RGB565, the high byte first"""
    px = np.asarray(im.convert("RGB"), dtype=np.uint16)
    return ((px[:, :, 0] >> 3) << 11 | (px[:, :, 1] >> 2) << 5 | px[:, :, 2] >> 3).astype(">u2").tobytes()


def pack(path, tab, colours_from, shown, y0, ih, curves, preview=None):
    """everything an artwork is -> its 72,244 bytes (PROTOCOL.md)"""
    cols, scale, root = palette(colours_from)
    name = art_name(path)
    cv = np.stack([curves.get(n, stand_in(n)) for n in range(NCURVE)])
    pal = [rgb565(c) for c in cols] + [0] * (NCOL - len(cols))
    blob = struct.pack("<IHBBBBBB8H24s", MAGIC, scale, root, len(cols), y0, ih, len(curves), 0, *pal, name.encode())
    blob += cv.tobytes() + tab.tobytes() + pixels565(shown)
    assert len(blob) == ART_BYTES, len(blob)
    print(f"  {len(cols)} colours; scale: " + " ".join(NOTE[i] for i in range(12) if scale >> i & 1) + f"  (root {NOTE[root]})")
    if preview:
        shown.resize((IMG_W * 2, IMG_H * 2), Image.NEAREST).save(preview)
    return blob


# -------------------------------------------------------------------- video ---
def video_info(path):
    import logging
    import imageio_ffmpeg
    logging.getLogger("imageio_ffmpeg").setLevel(logging.ERROR)   # (it remarks on every resize)
    gen = imageio_ffmpeg.read_frames(str(path))
    meta = next(gen)
    gen.close()
    return meta


def video_frames(path, size=(256, 144), fps=None, loop=False, realtime=False):
    """the frames of a video, small, as arrays of height x width x 3"""
    import logging
    import imageio_ffmpeg
    logging.getLogger("imageio_ffmpeg").setLevel(logging.ERROR)
    w, h = size
    inp = (["-stream_loop", "-1"] if loop else []) + (["-re"] if realtime else [])
    vf = (f"fps={fps:.6f}," if fps else "") + f"scale={w}:{h}"
    gen = imageio_ffmpeg.read_frames(str(path), pix_fmt="rgb24", input_params=inp, output_params=["-vf", vf])
    next(gen)
    for b in gen:
        yield np.frombuffer(b, dtype=np.uint8).reshape(h, w, 3)


def band_of(frame, y, wide=0.025):
    """one line across a frame: the rows about y (0 top .. 1 foot) averaged; y None: every row"""
    f = frame.astype(float)
    if y is None:
        return f.mean(axis=0)
    h = len(f)
    mid, half = int(round(y * (h - 1))), max(1, int(h * wide))
    return f[max(0, mid - half):mid + half + 1].mean(axis=0)


def measures(frame, before):
    """a frame's four numbers, each 0 .. 1: brightness, motion since the frame before, warmth, where the light is"""
    lum = frame.astype(float) @ LUMA / 255
    cols = lum.sum(axis=0)
    motion = 0.0 if before is None else float(np.abs(lum - before).mean())
    warmth = 0.5 + (float(frame[:, :, 0].mean()) - float(frame[:, :, 2].mean())) / 510
    centre = float((cols * np.linspace(0, 1, len(cols))).sum() / cols.sum()) if cols.sum() > 0 else 0.5
    return [float(lum.mean()), motion, warmth, centre], lum


def spread(v):
    """a measure over a whole video -> a curve of 256 heights using all of 0 .. 127. The range is what it mostly
    does (all but its most extreme fiftieth at each end), so one flash does not flatten everything else"""
    v = np.interp(np.linspace(0, len(v) - 1, CLEN), np.arange(len(v)), np.asarray(v, dtype=float))
    v = np.convolve(np.pad(v, 1, mode="edge"), [0.25, 0.5, 0.25], mode="valid")
    lo, hi = np.percentile(v, 2), np.percentile(v, 98)
    if hi - lo < 1e-6:
        return np.full(CLEN, 64, dtype=np.uint8)
    return np.round(127 * np.clip((v - lo) / (hi - lo), 0, 1)).astype(np.uint8)


def make_video(path, how="wave", slit=0.5, preview=None):
    meta = video_info(path)
    dur = float(meta.get("duration") or 0)
    want = 256
    fps = want / dur if dur > 0.2 else None
    lines, ms, before = [], [], None
    for n, frame in enumerate(video_frames(path, fps=fps)):
        if n >= want * 2:
            break
        lines.append(band_of(frame, slit))
        m, before = measures(frame, before)
        ms.append(m)
    if len(lines) < 2:
        sys.exit(f"{path}: no frames could be read from it")
    if len(ms) > 2:
        ms[0][1] = ms[1][1]                                  # (the first frame has nothing before it to have moved from)
    lines = np.clip(np.stack(lines), 0, 255).astype(np.uint8)   # time down, the frame's width across
    strip = Image.fromarray(lines, "RGB")
    lum = np.asarray(strip.convert("L").resize((WLEN, ROWS), Image.LANCZOS), dtype=float) / 255
    shown = strip.resize((IMG_W, IMG_H), Image.LANCZOS)
    ms = np.array(ms)
    curves = {k: spread(ms[:, k]) for k in range(NCURVE)}
    sw, sh = meta.get("source_size", meta.get("size", (0, 0)))
    print(f"{art_name(path)}: video {sw} x {sh}, {dur:.1f} s, {len(lines)} moments read, waves as {how}, "
          f"slit {'all' if slit is None else slit}")
    print("  curves: 1 brightness, 2 motion, 3 warmth, 4 where the light is")
    if dur > 0:
        print(f"  its length is {dur * 2:.1f} beats at 120 a minute: set a curve's LENGTH and the TEMPO to match if you want them in step")
    return pack(path, waves(lum, how), strip, shown, 0, IMG_H, curves, preview)


# ------------------------------------------------------------------ sending ---
def pack7(data):
    """bytes -> 7-bit bytes: every 7 as 8, first a byte of their top bits (bit 0 the first's)"""
    body = []
    for g in range(0, len(data), 7):
        grp = data[g:g + 7]
        body.append(sum((b >> 7) << j for j, b in enumerate(grp)))
        body += [b & 0x7F for b in grp]
    return body


def frames(blob):
    """the SysEx frames (PROTOCOL.md), each a list of bytes from F0 to F7"""
    n = len(blob)
    out = [[0xF0, *SX, 0x01, n >> 14 & 0x7F, n >> 7 & 0x7F, n & 0x7F, 0xF7]]
    for i in range(0, n, PIECE):
        k = i // PIECE
        out.append([0xF0, *SX, 0x02, k >> 7 & 0x7F, k & 0x7F, *pack7(blob[i:i + PIECE]), 0xF7])
    s = fnv(blob)
    out.append([0xF0, *SX, 0x03, s >> 28 & 0x7F, s >> 21 & 0x7F, s >> 14 & 0x7F, s >> 7 & 0x7F, s & 0x7F, 0xF7])
    return out


def find(names, want):
    hit = [n for n in names if want.lower() in n.lower()]
    return hit[0] if hit else None


def find_fm1(port="Citizen"):
    """the FM-1's MIDI input and output on this Mac. By name if a port has it; else every port is asked who is
    there and the one that answers as CITIZEN is it (macOS keeps the name of whatever firmware it first saw)"""
    import mido
    ins, outs = mido.get_input_names(), mido.get_output_names()
    i, o = find(ins, port), find(outs, port)
    if i and o:
        return i, o
    for name in outs:
        if name not in ins:
            continue
        try:
            with mido.open_input(name) as pin, mido.open_output(name) as pout:
                pout.send(mido.Message("sysex", data=[*SX, 0x04]))
                end = time.time() + 0.4
                while time.time() < end:
                    for m in pin.iter_pending():
                        if m.type == "sysex" and list(m.data[:5]) == [*SX, 0x7F, 0x04]:
                            return name, name
                    time.sleep(0.001)
        except OSError:
            continue
    sys.exit(f"no FM-1 running CITIZEN answered. Is it plugged in, with LINK on MAC?\n"
             f"ports: {', '.join(outs) or 'none'}")


def send(blob, port="Citizen"):
    import mido
    i, o = find_fm1(port)
    with mido.open_input(i) as pin, mido.open_output(o) as pout:
        def ask(frame, tries=4):
            for _ in range(tries):
                for _ in pin.iter_pending():
                    pass
                pout.send(mido.Message("sysex", data=frame[1:-1]))
                end = time.time() + 1.0
                while time.time() < end:
                    for m in pin.iter_pending():
                        if m.type == "sysex" and list(m.data[:4]) == [*SX, 0x7F] and m.data[4] == frame[4]:
                            return m.data[5], m.data[6] << 7 | m.data[7]
                    time.sleep(0.0005)
            sys.exit("the FM-1 did not answer")
        fr = frames(blob)
        print(f"  to {o}")
        t0 = time.time()
        for n, f in enumerate(fr):
            status, _ = ask(f)
            if status:
                sys.exit(f"the FM-1 said: {STATUS[status] if status < len(STATUS) else status}")
            if 100 * (n + 1) // len(fr) != 100 * n // len(fr):
                print(f"\r  sending {100 * (n + 1) // len(fr)} %", end="", flush=True)
        print(f"\r  sent in {time.time() - t0:.1f} s. Press SAVE on the FM-1 to keep it.")


# -------------------------------------------------------------- device lists ---
# The names and numbers of other machines' controls come from the MIDI CC & NRPN database kept by Pencil Research
# (github.com/pencilresearch/midi, CC BY-SA 4.0). Nothing of it is in this repository: a machine's file is fetched
# when it is asked for and kept in ~/.cache/citizen.
DB_REPO, DB_BRANCH = "pencilresearch/midi", "main"
DB_CREDIT = "names and numbers: MIDI CC & NRPN database, Pencil Research and contributors, CC BY-SA 4.0 (github.com/pencilresearch/midi)"
DEV_MAX, DEV_PART = 96, 28
OUT_CC, OUT_NRPN = 1, 2
SHORT = {"FREQUENCY": "FREQ", "RESONANCE": "RESO", "FILTER": "FLT", "OSCILLATOR": "OSC", "ENVELOPE": "ENV", "LEVEL": "LVL",
         "VOLUME": "VOL", "FEEDBACK": "FDBK", "AMOUNT": "AMT", "DEPTH": "DPTH", "SPEED": "SPD", "DESTINATION": "DEST",
         "MODULATION": "MOD", "REVERB": "REV", "DELAY": "DLY", "OVERDRIVE": "DRIVE", "PARAMETER": "PARAM",
         "ALGORITHM": "ALGO", "HARMONICS": "HARM", "MULTIPLIER": "MULT", "WAVEFORM": "WAVE", "PORTAMENTO": "PORTA",
         "SUSTAIN": "SUS", "RELEASE": "REL", "ATTACK": "ATK", "DECAY": "DCY", "TRACK": "TRK", "SAMPLE": "SMP",
         "CUTOFF": "CUT", "INTENSITY": "INT", "BALANCE": "BAL", "PARAMETERS": "", "AMPLIFIER": "AMP", "AMPLITUDE": "AMP",
         "POSITION": "POS", "DISTORTION": "DIST", "COMPRESSOR": "COMP", "SEQUENCER": "SEQ", "MASTER": "MST",
         "EFFECT": "FX", "EFFECTS": "FX", "CHORUS": "CHO", "OFFSET": "OFS", "LENGTH": "LEN", "TIME": "TIME", "MIX": "MIX",
         "AND": "", "THE": "", "OF": ""}
WANTED = ["cutoff", "filter", "freq", "reso", "level", "volume", "pan", "lfo", "delay", "reverb", "drive", "attack",
          "decay", "release", "pitch", "tune", "mix", "depth", "rate", "speed", "feedback", "chorus", "harm", "ratio"]


def fetch(url):
    import urllib.request
    with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "citizen-fm"}), timeout=20) as r:
        return r.read()


def db_index():
    """every machine's file in the database -> [(manufacturer, device, path)]"""
    import json
    cache = pathlib.Path.home() / ".cache" / "citizen" / "index.json"
    if not cache.exists() or time.time() - cache.stat().st_mtime > 7 * 86400:
        try:
            tree = json.loads(fetch(f"https://api.github.com/repos/{DB_REPO}/git/trees/{DB_BRANCH}?recursive=1"))
            paths = [t["path"] for t in tree.get("tree", []) if t["path"].endswith(".csv") and "/" in t["path"]
                     and not t["path"].endswith(".triggers.csv")]
            cache.parent.mkdir(parents=True, exist_ok=True)
            cache.write_text(json.dumps(paths))
        except Exception as e:
            if not cache.exists():
                sys.exit(f"could not reach the list of machines ({e}). It needs the internet the first time.")
    import json as j
    return [(p.split("/")[0], pathlib.Path(p).stem, p) for p in j.loads(cache.read_text())]


def db_find(words):
    idx, want = db_index(), words.lower().split()
    hits = [d for d in idx if all(w in f"{d[0]} {d[1]}".lower() for w in want)]
    exact = [d for d in hits if d[1].lower() == words.lower() or f"{d[0]} {d[1]}".lower() == words.lower()]
    return exact or hits


def db_csv(path):
    import urllib.parse
    cache = pathlib.Path.home() / ".cache" / "citizen" / "midi" / path
    if not cache.exists():
        cache.parent.mkdir(parents=True, exist_ok=True)
        cache.write_bytes(fetch(f"https://raw.githubusercontent.com/{DB_REPO}/{DB_BRANCH}/{urllib.parse.quote(path)}"))
    return cache.read_text(encoding="utf-8", errors="replace")


def short_name(text, room=12):
    """a control's name in the capitals the FM-1 has room for: whole words if they fit, then the usual short forms,
    then the longest word without its vowels"""
    words = ["".join(c for c in w if c.isalnum()) for w in text.upper().replace("/", " ").replace("-", " ").split()]
    words = [w for w in words if w and w not in ("AND", "THE", "OF", "PARAMETERS")]
    if len(" ".join(words)) > room:
        words = [w for w in (SHORT.get(w, w) for w in words) if w]
    out = " ".join(words)
    while len(out) > room and any(len(w) > 4 for w in words):
        k = max(range(len(words)), key=lambda n: len(words[n]))
        w = words[k]
        words[k] = (w[0] + "".join(c for c in w[1:] if c not in "AEIOU"))[:max(4, len(w) - 1)]
        if words[k] == w:
            words[k] = w[:-1]
        out = " ".join(words)
    return out[:room].strip()


def control_name(section, param, room=12):
    """the control's name with what it belongs to in front, when that fits and says something new"""
    label = short_name(param, room)
    sec = (SHORT.get(short_name(section, 20).split(" ")[0], short_name(section, 20).split(" ")[0]) if section.strip() else "")[:4]
    if sec and not label.startswith(sec[:3]) and len(sec) + 1 + len(label) <= room:
        return f"{sec} {label}"
    return label


def num(v, lo=0, hi=127):
    try:
        n = int(float(str(v).strip()))
    except ValueError:
        return None
    return n if lo <= n <= hi else None


def device_entries(text, pick=None):
    """a machine's file -> (its name, [(kind, msb, lsb, max, short name, full name)]), the most useful first"""
    import csv
    import io
    rows, name, seen = [], "", {}
    for order, r in enumerate(csv.DictReader(io.StringIO(text))):
        name = name or f"{r.get('manufacturer', '').strip()} {r.get('device', '').strip()}".strip()
        full = f"{r.get('section', '').strip()}: {r.get('parameter_name', '').strip()}".strip(": ")
        cc, nm, nl = num(r.get("cc_msb")), num(r.get("nrpn_msb")), num(r.get("nrpn_lsb"))
        cmax, nmax = num(r.get("cc_max_value")) or 127, num(r.get("nrpn_max_value"), 1, 16383) or 127
        if cc in (0, 6, 32, 38, 98, 99, 100, 101) or (cc is not None and cc >= 120):
            cc = None                                        # (bank, data entry and channel-mode numbers are not controls)
        if cc is not None and not (nm is not None and nl is not None and nmax > cmax):
            entry = (OUT_CC, cc, 0, 127)
        elif nm is not None and nl is not None:              # no controller, or the NRPN is finer: 14 bits
            entry = (OUT_NRPN, nm, nl, nmax)
        else:
            continue
        if pick and not any(p in full.lower() for p in pick):
            continue
        score = sum(w in full.lower() for w in WANTED)
        rows.append((-score, order, entry, r.get("section", "").strip(), r.get("parameter_name", "").strip(), full))
    rows.sort(key=lambda r: (r[0], r[1]))
    out = []
    for _, _, entry, section, param, full in rows[:DEV_MAX]:
        label = control_name(section, param)
        if label in seen or not label:                       # two controls of one name: squeeze the section in
            label = short_name(f"{short_name(section, 4)} {param}")
        n = 2
        while label in seen:
            label = f"{label[:10]} {n}"
            n += 1
        seen[label] = 1
        out.append((*entry, label, full))
    return name, out


def device_frames(name, entries):
    """the device list as SysEx frames (PROTOCOL.md 08): 28 controls a frame"""
    head = name.upper().encode("ascii", "replace")[:23].ljust(24, b"\0")
    out = []
    for part in range(max(1, -(-len(entries) // DEV_PART))):
        body = head
        for kind, msb, lsb, top, label, _ in entries[part * DEV_PART:(part + 1) * DEV_PART]:
            body += bytes([kind, msb, lsb, top >> 7 & 0x7F, top & 0x7F]) + label.encode("ascii", "replace")[:12].ljust(13, b"\0")
        out.append([0xF0, *SX, 0x08, part, len(entries), *pack7(body), 0xF7])
    return out


def device_show(name, entries):
    print(f"{name}: {len(entries)} controls")
    for n, (kind, msb, lsb, top, label, full) in enumerate(entries, 1):
        code = f"CC {msb}" if kind == OUT_CC else f"NRPN {msb}.{lsb}" + (f" (to {top})" if top > 127 else "")
        print(f"  {n:2d}  {label:12s}  {code:22s} {full}")


def device_send(name, entries, port="Citizen"):
    import mido
    i, o = find_fm1(port)
    with mido.open_input(i) as pin, mido.open_output(o) as pout:
        for f in device_frames(name, entries):
            for _ in pin.iter_pending():
                pass
            pout.send(mido.Message("sysex", data=f[1:-1]))
            end, status = time.time() + 1.0, None
            while time.time() < end and status is None:
                for m in pin.iter_pending():
                    if m.type == "sysex" and list(m.data[:5]) == [*SX, 0x7F, 0x08]:
                        status = m.data[5]
                time.sleep(0.0005)
            if status is None:
                sys.exit("the FM-1 did not answer: device lists need CITIZEN 0.3 or later")
            if status:
                sys.exit(f"the FM-1 said: {STATUS[status] if status < len(STATUS) else status}")
    print(f"  sent to {o}. On a curve's page, OUT now steps through these by name. SAVE keeps the list.")


# --------------------------------------------------------------------- live ---
def live_pair(frame, before, scan, how, heights=None):
    """a frame and the FM-1's scan -> (the wave frame, the picture-line frame, this frame's brightness for the next)"""
    band = band_of(frame, scan)
    lum = np.interp(np.linspace(0, len(band) - 1, WLEN), np.arange(len(band)), band @ LUMA / 255)
    wave = waves(lum[None, :], how)[0]
    m, lum_now = measures(frame, before)
    m[1] = min(1.0, m[1] * 8)                                # (motion is small numbers: a cut is about 0.1)
    if heights is None:
        heights = bytes(int(round(127 * min(1.0, max(0.0, x)))) for x in m)
    line = Image.fromarray(np.clip(band, 0, 255).astype(np.uint8)[None, :, :], "RGB").resize((IMG_W // 2, 1), Image.BILINEAR)
    return ([0xF0, *SX, 0x05, *pack7(wave.tobytes() + heights), 0xF7],
            [0xF0, *SX, 0x06, *pack7(pixels565(line)), 0xF7], lum_now)


def syphon_frames(name, flip):
    """frames from a Syphon server on this Mac, as fast as it publishes them"""
    import syphon
    from Foundation import NSDate, NSRunLoop
    from syphon.utils.numpy import copy_mtl_texture_to_image

    def pump(t):
        NSRunLoop.currentRunLoop().runUntilDate_(NSDate.dateWithTimeIntervalSinceNow_(t))

    directory, found, end = syphon.SyphonServerDirectory(), [], time.time() + 5
    while time.time() < end and not found:
        pump(0.1)
        found = [s for s in directory.servers if not name or name.lower() in f"{s.name} {s.app_name}".lower()]
    if not found:
        seen = ", ".join(f"{s.app_name}: {s.name or 'unnamed'}" for s in directory.servers) or "none"
        sys.exit(f"no Syphon server{' matching ' + repr(name) if name else ''} on this Mac. running now: {seen}")
    print(f"  Syphon: {found[0].app_name}: {found[0].name or 'unnamed'}")
    client = syphon.SyphonMetalClient(found[0])
    try:
        while True:
            pump(0.004)
            if client.has_new_frame:
                img = copy_mtl_texture_to_image(client.new_frame_image)[:, :, :3]
                yield img[::-1] if flip else img
    finally:
        client.stop()


# --------------------------------------------------------- the screen, the pen ---
def main_screen():
    """the main screen's size in points"""
    from AppKit import NSScreen
    f = NSScreen.mainScreen().frame()
    return int(f.size.width), int(f.size.height)


class Pen:
    """where the pen or the mouse is, how hard it presses and how fast it moves. The place and the button need no
    permission; pressure comes from a listener macOS may refuse (then a pressed button counts as full pressure)"""

    def __init__(self):
        import Quartz
        self.q, self.pressure, self.last, self.speed = Quartz, None, None, 0.0
        mask = sum(Quartz.CGEventMaskBit(e) for e in (Quartz.kCGEventMouseMoved, Quartz.kCGEventLeftMouseDragged,
                                                      Quartz.kCGEventLeftMouseDown, Quartz.kCGEventLeftMouseUp))

        def seen(proxy, kind, event, ref):
            self.pressure = Quartz.CGEventGetDoubleValueField(event, Quartz.kCGMouseEventPressure)
            return event

        self.tap = Quartz.CGEventTapCreate(Quartz.kCGSessionEventTap, Quartz.kCGHeadInsertEventTap,
                                           Quartz.kCGEventTapOptionListenOnly, mask, seen, None)
        if self.tap:
            src = Quartz.CFMachPortCreateRunLoopSource(None, self.tap, 0)
            Quartz.CFRunLoopAddSource(Quartz.CFRunLoopGetCurrent(), src, Quartz.kCFRunLoopDefaultMode)
            Quartz.CGEventTapEnable(self.tap, True)

    def read(self):
        """-> x, y in points from the main screen's top left; down; pressure 0 .. 1; speed 0 .. 1"""
        from AppKit import NSEvent
        self.q.CFRunLoopRunInMode(self.q.kCFRunLoopDefaultMode, 0, True)
        p, down, now = NSEvent.mouseLocation(), bool(NSEvent.pressedMouseButtons() & 1), time.time()
        x, y = p.x, main_screen()[1] - p.y
        if self.last:
            lx, ly, lt = self.last
            v = ((x - lx) ** 2 + (y - ly) ** 2) ** 0.5 / max(now - lt, 1e-3)      # points a second
            self.speed += (min(1.0, v / 1500) - self.speed) * 0.4
        self.last = (x, y, now)
        press = (self.pressure if self.pressure is not None and self.pressure > 0 else 1.0) if down else 0.0
        return x, y, down, min(1.0, press), self.speed


def pick_region():
    """two clicks: the top left corner of the area, then the bottom right"""
    from AppKit import NSEvent
    pts, was = [], bool(NSEvent.pressedMouseButtons() & 1)
    print("  click the top left corner of the area, then the bottom right corner", flush=True)
    while len(pts) < 2:
        down = bool(NSEvent.pressedMouseButtons() & 1)
        if down and not was:
            p = NSEvent.mouseLocation()
            pts.append((int(p.x), int(main_screen()[1] - p.y)))
            print(f"    corner {len(pts)}: {pts[-1][0]}, {pts[-1][1]}", flush=True)
        was = down
        time.sleep(0.01)
    (x0, y0), (x1, y1) = pts
    return min(x0, x1), min(y0, y1), max(abs(x1 - x0), 16), max(abs(y1 - y0), 16)


def app_window(name):
    """the biggest window on screen of the program called name -> x, y, w, h"""
    import Quartz
    wins = Quartz.CGWindowListCopyWindowInfo(Quartz.kCGWindowListOptionOnScreenOnly | Quartz.kCGWindowListExcludeDesktopElements,
                                             Quartz.kCGNullWindowID)
    best = None
    for w in wins:
        b = w.get("kCGWindowBounds", {})
        if w.get("kCGWindowLayer") == 0 and name.lower() in str(w.get("kCGWindowOwnerName", "")).lower():
            if best is None or b["Width"] * b["Height"] > best[2] * best[3]:
                best = (int(b["X"]), int(b["Y"]), int(b["Width"]), int(b["Height"]))
    if best is None:
        seen = sorted({str(w.get("kCGWindowOwnerName")) for w in wins if w.get("kCGWindowLayer") == 0})
        sys.exit(f"no window of a program called {name!r} is on screen. on screen now: {', '.join(seen)}")
    return best


def screen_region(spec):
    """what follows "screen" on the command line -> x, y, w, h in points"""
    spec = spec.strip()
    if not spec:
        return (0, 0, *main_screen())
    if spec.lower() == "pick":
        return pick_region()
    parts = spec.split(",")
    if len(parts) == 4 and all(p.strip().lstrip("-").isdigit() for p in parts):
        x, y, w, h = (int(p) for p in parts)
        return x, y, max(w, 16), max(h, 16)
    return app_window(spec)


def screen_frames(region, fps):
    """that part of the screen, again and again, small"""
    import mss
    x, y, w, h = region
    k = min(1.0, 320 / max(w, 1))
    size = (max(16, int(w * k)), max(16, int(h * k)))
    with mss.MSS() as shot:
        while True:
            t = time.time()
            raw = shot.grab({"left": x, "top": y, "width": w, "height": h})
            im = Image.frombytes("RGB", raw.size, raw.bgra, "raw", "BGRX").resize(size, Image.BILINEAR)
            yield np.asarray(im)
            time.sleep(max(0.0, 1 / fps - (time.time() - t)))


def pen_heights(pen, region):
    """-> (the four heights as bytes: across, height, pressure, speed; where down the area the pen is, or None)"""
    x, y, down, press, speed = pen.read()
    rx, ry, rw, rh = region
    fx, fy = (x - rx) / max(rw, 1), (y - ry) / max(rh, 1)
    inside = 0 <= fx <= 1 and 0 <= fy <= 1
    vals = [min(1.0, max(0.0, fx)), 1 - min(1.0, max(0.0, fy)), press, speed]
    return bytes(int(round(127 * v)) for v in vals), (fy if inside else None)


def live_pen(port="Citizen", fps=30.0, seconds=0.0):
    """no picture: the pen's four heights alone, the FM-1's artwork still the sound"""
    import mido
    i, o = find_fm1(port)
    pen, region = Pen(), (0, 0, *main_screen())
    sent = answered = refused = 0
    t_end = time.time() + seconds if seconds > 0 else float("inf")
    t_show = time.time()
    with mido.open_input(i) as pin, mido.open_output(o) as pout:
        print(f"  pen to {o}: 1 across, 2 height, 3 pressure{'' if pen.tap else ' (button only: macOS refused the listener)'}, "
              f"4 speed   (ctrl-C stops)")
        try:
            while time.time() < t_end:
                t = time.time()
                h, _ = pen_heights(pen, region)
                for _ in pin.iter_pending():
                    pass
                pout.send(mido.Message("sysex", data=[*SX, 0x07, *h]))
                sent += 1
                end = time.time() + 0.1
                got = False
                while time.time() < end and not got:
                    for m in pin.iter_pending():
                        if m.type == "sysex" and list(m.data[:5]) == [*SX, 0x7F, 0x07]:
                            got = True
                            refused += m.data[5] != 0
                    time.sleep(0.0005)
                answered += got
                if time.time() - t_show > 1:
                    print(f"\r  {sent} sent, {answered} answered: across {h[0]:3d} height {h[1]:3d} pressure {h[2]:3d} speed {h[3]:3d}   ",
                          end="", flush=True)
                    t_show = time.time()
                time.sleep(max(0.0, 1 / fps - (time.time() - t)))
        except KeyboardInterrupt:
            pass
    print(f"\n  {sent} sent, {answered} answered")
    if sent and not answered:
        print("  the FM-1 never answered: it needs CITIZEN 0.2 or later for the pen alone")
    elif refused:
        print(f"  {refused} were refused")


def live(source, how="wave", fps=15.0, flip=False, port="Citizen", seconds=0.0, with_pen=False):
    import mido
    if source.lower() == "pen":
        return live_pen(port, max(fps, 30.0), seconds)
    i, o = find_fm1(port)
    region = None
    if source.lower().startswith("screen"):
        region = screen_region(source.partition(":")[2])
        print(f"  the screen: {region[2]} x {region[3]} at {region[0]}, {region[1]}")
        src = screen_frames(region, fps)
    elif source.lower().startswith("syphon"):
        src = syphon_frames(source.partition(":")[2], flip)
    else:
        if not pathlib.Path(source).exists():
            sys.exit(f"{source}: no such file (or say syphon, or syphon:NAME)")
        src = (f[::-1] if flip else f for f in video_frames(source, fps=fps, loop=True, realtime=True))
    pen = Pen() if with_pen and region else None
    if with_pen and not region:
        print("  --pen goes with a screen source: left out")
    scan, before, sent, answered, t_show, t_next = 0.25, None, 0, 0, time.time(), time.time()
    t_end = time.time() + seconds if seconds > 0 else float("inf")
    with mido.open_input(i) as pin, mido.open_output(o) as pout:
        print(f"  live to {o} at up to {fps:g} a second   (ctrl-C stops)")
        try:
            for frame in src:
                now = time.time()
                if now > t_end:
                    break
                if now < t_next:                             # a faster source: the frames between are let go
                    continue
                t_next = max(t_next + 1 / fps, now)
                heights, row = pen_heights(pen, region) if pen else (None, None)
                wave, line, before = live_pair(frame, before, scan if row is None else row, how, heights)
                for _ in pin.iter_pending():
                    pass
                pout.send(mido.Message("sysex", data=wave[1:-1]))
                sent += 1
                end = time.time() + 0.15                     # its answer says where its scan is now
                got = False
                while time.time() < end and not got:
                    for m in pin.iter_pending():
                        if m.type == "sysex" and list(m.data[:5]) == [*SX, 0x7F, 0x05]:
                            got = True
                            if m.data[5] == 0:
                                scan = min(1.0, (m.data[6] << 7 | m.data[7]) / 1000)
                    time.sleep(0.0005)
                answered += got
                if got:
                    pout.send(mido.Message("sysex", data=line[1:-1]))
                if time.time() - t_show > 1:
                    print(f"\r  {sent} waves sent, {answered} answered, scan {100 * scan:.0f} %   ", end="", flush=True)
                    t_show = time.time()
        except KeyboardInterrupt:
            pass
    print(f"\n  {sent} waves sent, {answered} answered")
    if sent and not answered:
        print("  the FM-1 never answered: is it running CITIZEN, with LINK on MAC?")


def live_frames(path, n, how="wave", scan=0.25):
    """the first n live pairs of a video at 15 a second, for the simulator"""
    out, before = [], None
    for k, frame in enumerate(video_frames(path, fps=15)):
        if k >= n:
            break
        wave, line, before = live_pair(frame, before, scan, how)
        out += [wave, line]
    return out


def bridge(to, port="Citizen"):
    import mido
    fi, fo = find_fm1(port)
    ti, to_out = find(mido.get_input_names(), to), find(mido.get_output_names(), to)
    if not to_out:
        sys.exit(f"no MIDI output with {to!r} in its name. ports: {', '.join(mido.get_output_names()) or 'none'}")
    with mido.open_input(fi) as a_in, mido.open_output(fo) as a_out, mido.open_output(to_out) as b_out:
        b_in = mido.open_input(ti) if ti else None
        print(f"{fi} -> {to_out}" + (f", and {ti} -> {fo}" if ti else "") + "   (ctrl-C stops)")
        n = 0
        try:
            while True:
                for m in a_in.iter_pending():
                    if m.type != "sysex":
                        b_out.send(m)
                        n += 1
                for m in (b_in.iter_pending() if b_in else ()):
                    if m.type != "sysex":
                        a_out.send(m)
                time.sleep(0.001)
        except KeyboardInterrupt:
            print(f"\n{n} messages passed on")


# --------------------------------------------------------------------- demo ---
def demo_video(out):
    """three seconds, 320 x 180: colour bars sliding across, brightening from top to foot, a flash half way"""
    import imageio_ffmpeg
    w, h, fps, n = 320, 180, 25, 75
    wr = imageio_ffmpeg.write_frames(str(out), (w, h), fps=fps, quality=7, macro_block_size=4)
    wr.send(None)
    y, x = np.mgrid[0:h, 0:w]
    for k in range(n):
        t = k / (n - 1)
        r = 128 + 127 * np.sin((x + 200 * t) / (18 - 10 * t) + y / 40)
        g = 255 * (y / h) * (0.5 + 0.5 * np.sin(x / 30 - 6 * t))
        b = 255 * (1 - t) * (1 - y / h)
        f = np.stack([r, g, b], axis=2) * (0.35 + 0.65 * t)
        if 36 <= k < 39:
            f = f * 0.3 + 180
        wr.send(np.clip(f, 0, 255).astype(np.uint8).tobytes())
    wr.close()
    print(f"{out}: {w} x {h}, {n / fps:.0f} s")


def demo(out):
    """a Photoshop file to try it with: a picture, a pixel layer "curve 1" and another "curve 2" """
    if pathlib.Path(out).suffix.lower() in VIDEO:
        return demo_video(out)
    from psd_tools import PSDImage
    w, h = 600, 200
    y, x = np.mgrid[0:h, 0:w]
    r = 128 + 127 * np.sin(x / 45 + 3 * np.sin(y / 35))
    g = 90 + 80 * np.sin(x / 18 * (1 + y / h)) * (y / h)
    b = 200 * (1 - y / h) + 40 * np.sin(x / 5.5) * (y / h) ** 2
    pic = Image.fromarray(np.clip(np.stack([r, g, b], axis=2), 0, 255).astype(np.uint8), "RGB")
    psd = PSDImage.new("RGB", (w, h))

    def line(fn, colour):
        im = Image.new("RGBA", (w, h))
        px = im.load()
        for xx in range(w):
            yy = int(fn(xx / (w - 1)) * (h - 1))
            for d in range(-2, 3):
                if 0 <= yy + d < h:
                    px[xx, yy + d] = colour
        return im

    layers = [("picture", pic.convert("RGBA")),
              ("curve 1", line(lambda t: 0.5 - 0.42 * np.sin(2 * np.pi * t) * (1 - t), (255, 255, 255, 255))),
              ("curve 2", line(lambda t: 0.9 - 0.8 * abs((t * 4) % 1 - 0.5) * 2 * t, (255, 220, 0, 255)))]
    for name, im in layers:
        psd.create_pixel_layer(im, name=name)
    psd.save(out)
    print(f"{out}: {w} x {h}, layers: " + ", ".join(n for n, _ in layers))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("make", "send"):
        p = sub.add_parser(name)
        p.add_argument("file")
        p.add_argument("-o", "--out")
        p.add_argument("--as", dest="how", choices=["wave", "spectrum"], default="wave")
        p.add_argument("--fit", choices=["cover", "contain"], default="cover")
        p.add_argument("--slit", default="0.5", help="a video: how far down each frame the line is read, 0 .. 1, or all")
        p.add_argument("--preview")
        p.add_argument("--port", default="Citizen")
    p = sub.add_parser("live")
    p.add_argument("source")
    p.add_argument("--as", dest="how", choices=["wave", "spectrum"], default="wave")
    p.add_argument("--fps", type=float, default=15.0)
    p.add_argument("--flip", action="store_true", help="the picture arrives upside down: turn it over")
    p.add_argument("--for", dest="seconds", type=float, default=0.0, help="stop by itself after this many seconds")
    p.add_argument("--pen", action="store_true", help="with a screen source: the pen is the playhead and the four curves")
    p.add_argument("--port", default="Citizen")
    p = sub.add_parser("liveframes")
    p.add_argument("file")
    p.add_argument("n", type=int)
    p = sub.add_parser("bridge")
    p.add_argument("--to", required=True)
    p.add_argument("--port", default="Citizen")
    sub.add_parser("ports")
    p = sub.add_parser("devices")
    p.add_argument("words", nargs="*")
    p = sub.add_parser("device")
    p.add_argument("words", nargs="*")
    p.add_argument("--pick", help="keep only controls whose name has one of these, e.g. filter,lfo")
    p.add_argument("--dry", action="store_true", help="show the list, send nothing")
    p.add_argument("--csv", help="a list of your own, in the database's format")
    p.add_argument("--port", default="Citizen")
    p = sub.add_parser("deviceframes")
    p.add_argument("csv")
    p = sub.add_parser("frames")
    p.add_argument("file")
    p = sub.add_parser("demo")
    p.add_argument("out")
    a = ap.parse_args()
    if a.cmd in ("make", "send"):
        if a.file.endswith(".czn"):
            blob = pathlib.Path(a.file).read_bytes()
            if len(blob) != ART_BYTES or struct.unpack_from("<I", blob)[0] != MAGIC:
                sys.exit(f"{a.file} is not CITIZEN artwork")
        else:
            blob = make(a.file, a.how, a.fit, a.preview, None if a.slit == "all" else min(1.0, max(0.0, float(a.slit))))
        if a.cmd == "make" or a.out:
            out = a.out or str(pathlib.Path(a.file).with_suffix(".czn"))
            pathlib.Path(out).write_bytes(blob)
            print(f"  {out}  {len(blob)} bytes")
        if a.cmd == "send":
            send(blob, a.port)
    elif a.cmd == "live":
        live(a.source, a.how, min(30.0, max(1.0, a.fps)), a.flip, a.port, a.seconds, a.pen)
    elif a.cmd == "liveframes":
        for f in live_frames(a.file, a.n):
            print(" ".join(f"{b:02X}" for b in f))
    elif a.cmd == "bridge":
        bridge(a.to, a.port)
    elif a.cmd == "devices":
        hits = db_find(" ".join(a.words))
        for man, dev, _ in sorted(hits):
            print(f"  {man}: {dev}")
        print(f"{len(hits)} machines. {DB_CREDIT}")
    elif a.cmd == "device":
        words = " ".join(a.words)
        pick = [p.strip().lower() for p in a.pick.split(",") if p.strip()] if a.pick else None
        if a.csv:
            name, entries = device_entries(pathlib.Path(a.csv).read_text(), pick)
        elif words.lower() == "none":
            name, entries = "", []
        else:
            hits = db_find(words)
            if len(hits) != 1:
                for man, dev, _ in sorted(hits)[:40]:
                    print(f"  {man}: {dev}")
                sys.exit(f"{len(hits)} machines match {words!r}: say more of the name" if hits else
                         f"no machine matches {words!r}. citizen devices lists them all")
            name, entries = device_entries(db_csv(hits[0][2]), pick)
            print(f"  {DB_CREDIT}")
        if entries or words.lower() == "none":
            device_show(name or "no list", entries)
        if not entries and words.lower() != "none":
            sys.exit("no controls with a controller or NRPN number were found in it")
        if not a.dry:
            device_send(name, entries, a.port)
    elif a.cmd == "deviceframes":
        name, entries = device_entries(pathlib.Path(a.csv).read_text())
        for f in device_frames(name, entries):
            print(" ".join(f"{b:02X}" for b in f))
    elif a.cmd == "ports":
        import mido
        print("in:  " + "\n     ".join(mido.get_input_names() or ["none"]))
        print("out: " + "\n     ".join(mido.get_output_names() or ["none"]))
    elif a.cmd == "frames":
        for f in frames(pathlib.Path(a.file).read_bytes()):
            print(" ".join(f"{b:02X}" for b in f))
    elif a.cmd == "demo":
        demo(a.out)


if __name__ == "__main__":
    main()
