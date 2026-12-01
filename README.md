# CITIZEN (apps/citizen)

> **Just want to use it? You don't need anything on this page.**
> Go to **[https://type-two.github.io/citizen-fm/](https://type-two.github.io/citizen-fm/)**: play it in your browser, or plug in your FM-1 and press Install (Chrome or Edge).
> We recommend having M-VAVE's firmware 016 on the FM-1 first: that is what this was tested over.
> The same page puts M-VAVE's own firmware back whenever you like. Everything below is for people who want the code.

A firmware for the M-VAVE FM-1: a wavetable synth and modulation source made from a design file.
`docs/guide.html` is the illustrated guide; `PROTOCOL.md` is how the artwork reaches the FM-1.

![A chord held over a piece of artwork](docs/img/screen.png)

- The picture becomes 64 waves, one for each band from top to bottom. SCAN picks the band.
- Layers named `curve 1` to `curve 4` become tempo-synced shapes: inside (scan, cutoff, pitch, level) and out as
  MIDI controllers.
- The colours become a scale for the keys and the two colours of the screen's text.
- A video file becomes artwork too: 64 moments of it are the waves, so SCAN moves through its time, and its
  brightness, motion, warmth and centre of light over its length are the four curves.
- LIVE: a moving picture (a video file, or any Syphon source such as VDMX or ProjectMilkSyphon) plays it frame
  by frame. The row the FM-1's scan points at is the wave; the frame's four measures stand in for the curves.
- A curve goes out as a controller, a 14-bit parameter (NRPN), pitch bend, channel pressure or notes; and inside
  it can play CITIZEN's own notes, kept to the artwork's scale.
- `citizen device NAME` sends one machine's controls by name (from the Pencil Research MIDI CC & NRPN database,
  CC BY-SA 4.0, fetched when asked for and not part of this repository), and a curve's OUT steps through them.
- ATTITUDE (SEQ, on as it comes): the same controls under other names, OPINION for SCAN, GATEKEEP for CUTOFF,
  SNOB for a curve's DEPTH and so on (`ATT` in `app.c`). Only the words change.
- Two links: MAC (a computer on the USB port; artwork is sent this way) and ALONE (the FM-1 hosts one USB MIDI
  machine, no computer).

## Checks

```sh
./build.sh citizen            # the package for the FM-1: apps/citizen/build/citizen-usb.fwsc
./build.sh citizen host       # the Mac simulator and its checks (tests/*.txt)
tools/emu.sh citizen          # the package in the chip emulator, both flash chips
uv run apps/citizen/tools/check_audio.py    # measures what the checks recorded
```

Its identity is `FM-1_40`.

## The Mac tool

`apps/citizen/tools/citizen.py` (run by `uv`, which fetches what it needs), from the folder it is in:

```sh
tools/citizen.py send poster.psd                 # read it, send it to the FM-1
tools/citizen.py send poster.psd --as spectrum   # bands as harmonics, not wave shapes
tools/citizen.py send poster.af                  # an Affinity file: its picture, from the preview inside it
tools/citizen.py make poster.psd --preview p.png # only make the .czn, and a picture of what the screen will show
tools/citizen.py send clip.mp4 --slit 0.3        # a video: the line three tenths down each frame, through time
tools/citizen.py live clip.mp4                   # a looped video plays it live
tools/citizen.py live syphon:VDMX --fps 20       # a Syphon source plays it live
tools/citizen.py live screen:pick --pen          # a canvas on the screen plays as it is painted; the pen is the playhead
tools/citizen.py live pen                        # the pen or mouse alone moves the four curves (firmware 0.2)
tools/citizen.py device digitone                 # that machine's controls by name, onto the FM-1 (firmware 0.3)
tools/citizen.py devices korg                    # which machines it knows
tools/citizen.py bridge --to Digitone            # MAC link: pass the FM-1's MIDI on, and the clock back
tools/citizen.py ports
tools/citizen.py demo tests/art/demo.psd         # a small Photoshop file to try
tools/citizen.py demo build/clip.mp4             # a three-second video to try
tools/citizen.py frames art.czn                  # the SysEx as hex lines, for the simulator's "frames"
tools/citizen.py liveframes clip.mp4 24          # 24 live frames as hex lines
tools/fake_fm1.py 20                             # a stand-in FM-1 on a virtual MIDI port, to try the sender with no synth
```

## Files

| File | What |
|---|---|
| `citizen.c`, `citizen.h` | The engine: eight voices of two oscillators over the table, the curves, the filter. Its own `-O2` unit, all in the audio interrupt. |
| `app.c`, `app.h` | The panel, the screen, the SysEx receiver, SAVE, the two links. |
| `tools/citizen.py` | Photoshop file or video to artwork, sender, live sender (file or Syphon), bridge. |
| `tools/fake_fm1.py` | A stand-in for the firmware's side of the SysEx, for trying the sender. |
| `tests/` | Simulator scripts: `basic`, `art` (arrival, theme, scale, SAVE), `curves`, `alone` (USB host), `live`, `pen`, `devices` (the device list, the kinds of OUT, curves as notes), `attitude` (the other names). `tests/art/demo.frames` is the demo Photoshop file as SysEx, `tests/art/live.frames` 24 live frames of the demo video. |

## Tried, and not

On an FM-1 since 2026-12-01 (installed over PARROT with `base/tools/fm1_install.py`). From the Mac: artwork
arrives whole in 1.1 s; notes play in tune with no clipping (its USB audio recorded); the mod wheel scans; live
video runs at 25 frames a second, every frame answered, with no clicks on a held note; controllers go out after a
MIDI Start; with 0.2, live from the screen with the pen as playhead and the pen alone both run, every frame
answered; with 0.3, a Digitone's list from the database arrives and is accepted. In fm1-emu an eight-note chord
used 15 % of the processor.

A PSD exported from Affinity 3.2 (PSD, preserve accuracy) reads back with its curve layers and waves identical
to the file it was made from.

Not tried: a file saved by Photoshop itself (pen-path curves especially), ALONE with a
real machine, live from a real Syphon program, SAVE and a power cycle on the real unit.

## Build it

```sh
git submodule update --init --recursive
brew install fribidi
base/tools/setup_toolchain.sh --only jieli,ac79-sdk,python     # Docker must be running
./build.sh citizen          # the package for the FM-1: apps/citizen/build/*.fwsc
./build.sh citizen host     # the same firmware as a Mac program, and its checks
```

Install a package with `base/tools/fm1_install.py apps/citizen/build/NAME.fwsc` (needs `mido` and `python-rtmidi`).
The guide with pictures is `apps/citizen/docs/guide.html`.

## Credit and licence

Made by Monster Robot Soft. Apache-2.0 (`LICENSE`): use it, change it, share it, and keep `NOTICE` with it, which
says who made it first. It is built on [fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal and
felucca-bsp by Leo Kuroshita (`base/`, MPL-2.0). This repository is made from FM-3000 (`9985c01`), where the work is done.
