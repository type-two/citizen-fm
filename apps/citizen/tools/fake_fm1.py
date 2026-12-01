#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["mido", "python-rtmidi"]
# ///
"""A stand-in for an FM-1 running CITIZEN, for trying tools/citizen.py with no synth: a MIDI port called
"FM-3000 Citizen (stand-in)" that takes the same frames and gives the same answers as the firmware (PROTOCOL.md).

    tools/fake_fm1.py [SECONDS] [--scan N]      runs for SECONDS (20), answers live waves with scan N of 1000 (250)

At the end it prints what arrived: whole artworks (name, checksum good or not), live waves and picture lines.
"""
import struct
import sys
import time

import mido

SX, ART = [0x7D, 0x43, 0x5A], 72244


def unpack7(body):
    out = bytearray()
    for i in range(0, len(body), 8):
        top = body[i]
        out += bytes(b | (top >> j & 1) << 7 for j, b in enumerate(body[i + 1:i + 8]))
    return bytes(out)


def fnv(b):
    h = 2166136261
    for x in b:
        h = ((h ^ x) * 16777619) & 0xFFFFFFFF
    return h


secs = float(sys.argv[1]) if len(sys.argv) > 1 and not sys.argv[1].startswith("-") else 20
scan = int(sys.argv[sys.argv.index("--scan") + 1]) if "--scan" in sys.argv else 250
name = "FM-3000 Citizen (stand-in)"
stage, on, nxt, arts, waves, lines, bad, t_first, t_last = bytearray(), False, 0, [], 0, 0, 0, None, None
pens, last_pen = 0, []
devname, devn, devtotal = None, 0, 0
with mido.open_input(name, virtual=True) as pin, mido.open_output(name, virtual=True) as pout:
    def answer(cmd, status, v=0):
        pout.send(mido.Message("sysex", data=[*SX, 0x7F, cmd, status, v >> 7 & 0x7F, v & 0x7F]))

    print(f"{name}: listening for {secs:g} s", flush=True)
    end = time.time() + secs
    while time.time() < end:
        for m in pin.iter_pending():
            d = list(m.data) if m.type == "sysex" else []
            if d[:3] != SX or len(d) < 4:
                continue
            cmd, body = d[3], d[4:]
            if cmd == 1:
                n = body[0] << 14 | body[1] << 7 | body[2]
                on, nxt, stage = n == ART, 0, bytearray()
                answer(1, 0 if on else 1)
            elif cmd == 2:
                k = body[0] << 7 | body[1]
                if not on or k != nxt:
                    answer(2, 2, nxt)
                    continue
                stage += unpack7(body[2:])
                nxt += 1
                answer(2, 0, nxt)
            elif cmd == 3:
                s = body[0] << 28 | body[1] << 21 | body[2] << 14 | body[3] << 7 | body[4]
                ok = on and len(stage) == ART and s == fnv(stage) and struct.unpack_from("<I", stage)[0] == 0x315A5443
                arts.append((stage[28:52].split(b"\0")[0].decode(), ok))
                answer(3, 0 if ok else 3)
                on = False
            elif cmd == 4:
                answer(4, 0, ART // 448 + 1)
            elif cmd == 5:
                raw = unpack7(body)
                if len(raw) != 516:
                    bad += 1
                    answer(5, 1)
                    continue
                waves += 1
                t_first, t_last = t_first or time.time(), time.time()
                answer(5, 0, scan)
            elif cmd == 6:
                lines += len(unpack7(body)) == 240
            elif cmd == 8:
                raw = unpack7(body[2:])
                ok = len(raw) >= 24 and (len(raw) - 24) % 18 == 0
                if ok:
                    if body[0] == 0:
                        devname, devn = raw[:24].split(b"\0")[0].decode(), 0
                    devn += (len(raw) - 24) // 18
                    devtotal = body[1]
                answer(8, 0 if ok else 1, body[0])
            elif cmd == 7:
                pens += 1
                last_pen = body[:4]
                answer(7, 0 if len(body) >= 4 else 1, scan)
        time.sleep(0.0005)
for n, ok in arts:
    print(f"artwork {n!r}: {'whole, checksum good' if ok else 'BAD'}")
rate = (waves - 1) / (t_last - t_first) if waves > 1 else 0
print(f"live: {waves} waves ({rate:.1f} a second), {lines} picture lines, {bad} of the wrong size")
print(f"pen: {pens} sets of heights, the last {list(last_pen)}")
if devname is not None:
    print(f"device list {devname!r}: {devn} controls of {devtotal}")
