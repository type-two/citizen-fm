# How the artwork reaches the FM-1

`tools/citizen.py` turns a design file into one block of 72,244 bytes and sends it over USB MIDI as SysEx. The
firmware stages it, checks it, and only then plays it, so a transfer that stops half way changes nothing.

## The artwork (`cz_art_t` in `citizen.h`, little-endian)

| Offset | Size | What |
|---|---|---|
| 0 | 4 | `CTZ1` |
| 4 | 2 | The scale: bit n set means pitch class n is in it (bit 0 is C) |
| 6 | 1 | The root, 0 to 11 |
| 7 | 1 | How many colours follow, 0 to 8 (0: the screen keeps its own) |
| 8 | 1 | The first row of the picture the artwork fills |
| 9 | 1 | How many rows it fills (the scan line travels these) |
| 10 | 1 | How many curves the file really had, 0 to 4 |
| 11 | 1 | 0 |
| 12 | 16 | Eight colours, RGB565, strongest first. The first two colour the screen's text |
| 28 | 24 | The name, ASCII, ending in 0 |
| 52 | 1024 | Four curves of 256 points, each 0 to 127 |
| 1076 | 32768 | 64 waves of 256 samples, signed 16-bit, top of the picture first |
| 33844 | 38400 | The picture, 240 x 80, RGB565 with the high byte first |

## The frames

Every frame is `F0 7D 43 5A cmd ... F7`. Numbers are sent seven bits to a byte, the high bits first.

| cmd | Body | What |
|---|---|---|
| `01` | length, 3 bytes | Begin. The length must be 72,244. |
| `02` | piece number, 2 bytes; then the piece | 448 bytes of the artwork (the last piece is shorter). Every 7 bytes are sent as 8: first a byte holding their top bits (bit 0 for the first), then the 7 bytes without them. |
| `03` | checksum, 5 bytes | End. The checksum is 32-bit FNV-1a over all 72,244 bytes. |
| `04` | | Who is there. |
| `05` | a wave and four heights, packed as a piece is | LIVE: 256 samples, signed 16-bit, low byte first, then four heights of 0 to 127 (brightness, motion, warmth, where the light is). 516 bytes before packing. |
| `06` | a picture line, packed | LIVE: 120 pixels, RGB565 with the high byte first. Not answered. Ignored unless a `05` has started LIVE. |
| `07` | four heights, one byte each | PEN: heights of 0 to 127 that take the place of the drawn curves' heights, with no wave: the artwork is still the sound. From 0.2. |
| `08` | part, total, then the list packed | The device list: the name (24 bytes) and up to 28 controls, 18 bytes each: kind (1 controller, 2 NRPN), number or NRPN high half, NRPN low half, highest value in two 7-bit halves, a name of 12 characters ending in 0. Part 0 first; `total` controls in all, 96 at most; total 0 takes the list away. From 0.3. |

The FM-1 answers every frame with `F0 7D 43 5A 7F cmd status value value F7`. The sender waits for each answer
before sending the next frame.

| status | Meaning | value |
|---|---|---|
| 0 | Done | After `02`: the next piece wanted. After `04`: how many pieces an artwork is. After `05` and `07`: the FM-1's scan, 0 to 1000. After `08`: the part. |
| 1 | Wrong size | |
| 2 | Out of order | The piece wanted |
| 3 | Bad checksum | |
| 4 | Not artwork | |
| 5 | Busy saving | |

A transfer with no frame for three seconds is given up.

## LIVE

A sender reads a moving picture and, for each frame, sends one `05` and, once that is answered, one `06`. The
answer to `05` says where the FM-1's scan is (its knob, its curves and the pressure on its keys together), and
the sender reads the next frame's wave from that far down the picture. Waiting for the answer also keeps the
sender to the pace the FM-1 can take.

The FM-1 moves from each wave to the next over the time between them, so the steps are not heard. The four
heights take the place of the drawn curves' heights, inside and as controllers out. When no `05` has come for a
second and a half, it returns to the artwork. `05` is refused with status 5 while a SAVE is going or an artwork
is arriving, and with status 1 if it is not 516 bytes.

## PEN

`07` alone, about thirty times a second, is a pen or a mouse on the Mac: how far across the screen it is, how
high, how hard it presses and how fast it moves. The heights are used exactly as a live picture's are. With none
for a second and a half the drawn curves come back. A firmware older than 0.2 does not answer `07`.
