# CITIZEN user guide

CITIZEN turns the M-VAVE FM-1 into a synth made from a design file. A small program on the Mac reads a
Photoshop file and sends the FM-1 three things: the picture becomes the sound, lines you draw become slow
movements, and the colours become a scale and the colours of the screen.

It does the same with video. A video file becomes artwork whose picture runs through the clip's time, and a
moving picture from another program on the Mac can play the FM-1 live, frame by frame.

![The screen with a chord held over a piece of artwork](img/screen.png "A chord held over the artwork")

Every picture in this guide was drawn by the firmware running in a simulator on a Mac. The pictures show the
screen only. The lights on the keys and buttons are described in words.

## What a file becomes

| In the file | On the FM-1 |
|---|---|
| The picture | 64 sounds, one for each band of the picture from top to bottom. SCAN chooses the band. |
| A layer named `curve 1` to `curve 4` | A shape that plays in time with the tempo. It can move the sound, and it can go out as a MIDI controller to another machine. |
| The colours | A scale (each colour's hue is a note), and the two colours the screen's text is drawn in. |

## Play it straight away

Before any file is sent, CITIZEN has artwork of its own, so it plays out of the box.

![The built-in artwork](img/built-in.png "The built-in artwork")

1. Hold a key.
2. Turn PRESET. The white line moves down the picture and the sound changes with it.
3. Press PLAY. The first curve starts moving the line by itself.

## ATTITUDE

As it comes, CITIZEN calls some of its controls by other names. Nothing but the words changes. **SEQ** switches
ATTITUDE off and on (lit means on), and SAVE keeps the choice.

![The screen with ATTITUDE on](img/attitude.png "ATTITUDE on: the same screen, other names")

| Plain name | With ATTITUDE on |
|---|---|
| SCAN | OPINION |
| TEMPO | DEADLINE |
| DETUNE | DISDAIN |
| CUTOFF | GATEKEEP |
| RESONANCE | ECHOCHAMBER |
| LEVEL | SWAGGER |
| ATTACK | HATE |
| RELEASE | GRUDGE |
| A curve's TO | JUDGE |
| A curve's DEPTH | SNOB |
| SCALE | TASTE |
| HOLD | DWELL ON IT |

So a curve JUDGES something (your OPINION, the GATEKEEP, your SWAGGER) and SNOB is how much.

![A curve's page with ATTITUDE on](img/attitude-curve.png "A curve judging OPINION, with SNOB at 60")

The rest of this guide uses the plain names, and its pictures were taken with ATTITUDE off.

## Sending your own file

On the Mac, in Terminal:

```
citizen send poster.psd
```

The FM-1 must be plugged into the Mac by USB with LINK on MAC (the FX button, unlit). The screen shows the
artwork arriving. It takes about a second.

The Mac may list the FM-1's MIDI port under the name of a firmware it ran before. That does not matter:
`citizen` finds the FM-1 by asking each port who is there.

![The artwork arriving](img/arriving.png "Artwork arriving")

![The artwork has arrived](img/arrived.png "The artwork has arrived: the screen takes its colours")

Press **SAVE** to keep it. Without SAVE it is gone when the power goes off.

![Saving](img/saving.png "SAVE")

### Preparing the file

- **Shape.** The screen shows a strip three times as wide as it is tall. A canvas of that shape, such as
  2400 x 800, is shown whole. Any other shape is cropped from the middle. `citizen send poster.psd --fit contain`
  shows all of it instead, with black bars.
- **The sound.** Each band of the picture, read from left to right, is the shape of one wave: bright is up, dark
  is down. Smooth gradients sound soft, hard edges and fine detail sound bright and buzzy. A flat band of one
  colour has no shape, so it plays a quiet plain tone.
- **A different reading.** `citizen send poster.psd --as spectrum` treats each band as a set of 32 harmonics, low
  ones at the left, and brightness as how loud each one is. It is smoother and always in tune.
- **Curves.** Add a layer and name it `curve 1`. Draw one line across it from the left edge to the right edge,
  with a brush or the pen tool. High on the canvas is high. Up to four, `curve 1` to `curve 4`. Curve layers do
  not appear in the picture.
- **Colours.** Red is C, and each step round the colour wheel is the next note: orange C#, yellow D, and so on.
  Greys and near-blacks add nothing. With fewer than three colours, every note is allowed.

Any picture file works too (`.png`, `.jpg`, `.tif`); it just has no curves of its own.

### Affinity

```
citizen send poster.af
```

An Affinity file (`.af`, `.afphoto`, `.afdesign`) can be sent as it is. CITIZEN reads the preview Affinity keeps
inside the file, which is 512 pixels on its long side: plenty for the picture, the colours and the scale.

It cannot see the layers inside an Affinity file, so curve layers do not come across this way. For curves, name
the layers `curve 1` to `curve 4` as above, choose **File > Export** in Affinity, pick **PSD**, and send the PSD.
The preset called **PSD (preserve accuracy)** keeps the layer names, and the curves come across exactly.

## Sending a video file

```
citizen send clip.mp4
```

Any common video works (`.mp4`, `.mov`, `.gif` and others). It becomes artwork like any other, kept by SAVE, and
plays with no computer attached.

![A video as artwork](img/video-art.png "A video as artwork: the top of the picture is the start of the clip")

- **The picture is time.** One line is taken across the middle of the frame at 64 moments from the start of the
  clip to the end, and the lines are stacked. The top of the picture is the start of the clip and the foot is the
  end, so SCAN moves through the clip. Something that crosses the frame shows up as a diagonal; a cut shows up as
  a hard edge.
- **Which line.** `--slit 0.2` takes the line a fifth of the way down the frame, `--slit 0.8` four fifths.
  `--slit all` averages the whole height of the frame.
- **The curves are the clip's own movement**, from its start to its end:

| Curve | What it follows |
|---|---|
| 1 | Brightness |
| 2 | Motion: how much the picture changes from one moment to the next |
| 3 | Warmth: red against blue |
| 4 | Where the light is, from the left of the frame to the right |

![The motion curve of a video](img/video-curve.png "Curve 2 of a video: its motion, with a flash half way")

`citizen send` prints how long the clip is in beats. Set a curve's LENGTH and the TEMPO to match if you want the
curves to run at the clip's own speed.

## Live: a moving picture plays it

```
citizen live clip.mp4
citizen live syphon
```

With LINK on MAC, this plays the FM-1 from a moving picture as it runs. The first form loops a video file. The
second reads the picture another program is sharing over Syphon, which is how visual programs on a Mac pass
pictures to each other (VDMX, ProjectMilkSyphon, Resolume, MadMapper, TouchDesigner and others). `citizen live
syphon:VDMX` picks a program by name when more than one is sharing. Ctrl-C stops it.

![Live](img/live.png "LIVE: the lines that have played scroll down the picture, the newest at the top")

- **The sound.** About fifteen times a second, one line across the picture becomes the wave that is playing. The
  FM-1 glides from each wave to the next, so held notes change smoothly with the picture.
- **SCAN chooses the line.** The FM-1 tells the Mac where its scan is, so turning PRESET, pressing harder on a
  key, or a curve set to SCAN all move the line that is read up and down the moving picture. The marks at the
  sides of the screen show where it is.
- **The four curves follow the picture.** While live, curve 1 is the picture's brightness, curve 2 its motion,
  curve 3 its warmth and curve 4 where the light is. Each still goes wherever its page sends it: inside, and
  out as a controller once PLAY is pressed. So a cut in the video can open a filter on another machine.
- **The screen** shows the lines that have played, newest at the top.
- **When the picture stops coming**, the FM-1 goes back to its artwork after a second and a half.

![Live ended](img/live-ended.png "The moving picture stopped: the artwork again")

`--fps 25` sends more often (up to 30), `--as spectrum` reads each line as harmonics, and `--flip` turns over a
picture that arrives upside down.

### Live from the screen: paint and it plays

```
citizen live screen:pick
```

This reads part of the Mac's screen as the moving picture, so a canvas in Photoshop, Affinity or any other program
plays while you paint on it. `screen:pick` asks you to click the top left corner of the area and then the bottom
right. The other ways to say which area:

| Command | The area |
|---|---|
| `citizen live screen` | The whole main screen |
| `citizen live screen:pick` | Two clicks: top left, then bottom right |
| `citizen live screen:Affinity` | That program's biggest window, panels and all |
| `citizen live screen:300,200,900,400` | 900 by 400 points, starting 300 across and 200 down |

The area has to be visible on the screen: it reads what you see. macOS asks once for permission to record the
screen.

### The pen as the playhead

```
citizen live screen:pick --pen
```

With `--pen`, the pen (or the mouse) takes over two jobs while it is over the area:

- **The wave is the row under the pen.** Move up and down the canvas and you move through its sound. Paint a
  stroke and you hear that row change as the paint lands.
- **The four curves are the pen itself:**

| Curve | What it follows |
|---|---|
| 1 | How far across the area the pen is |
| 2 | How high it is |
| 3 | How hard it presses. A mouse counts as full pressure while its button is down. |
| 4 | How fast it is moving |

Each still goes wherever its page sends it, inside and out as a controller. So pressing harder can open the
filter, and a fast stroke can turn something up on another machine.

### The pen alone

```
citizen live pen
```

No picture is sent. The FM-1 keeps playing its own artwork, and the pen's four values take the place of the
drawn curves, measured across the whole screen. It works over any program, whatever is in front.

![The pen alone](img/pen.png "PEN: the marker on a curve's page follows the pen")

This needs CITIZEN 0.2 or later on the FM-1. An older one does not answer, and `citizen` says so.

### The loop: it plays what it looks like

ProjectMilkSyphon is a free Mac program from VIDVOX that draws MilkDrop visuals from sound and shares them over
Syphon. Put the two together and CITIZEN plays its own visualisation:

1. Plug the FM-1 into the Mac. It appears as a sound input called **FM-3000 Citizen**.
2. Make that the sound ProjectMilkSyphon listens to.
3. Run `citizen live syphon`.
4. Hold a chord. The sound draws the picture, and the picture becomes the sound.

## Reading the screen

![The screen at rest](img/at-rest.png "The screen at rest")

- **Top line.** The name of the artwork, how much of the processor is in use, and the knob page.
- **The picture.** The white line is the band that is playing.
- **The wave.** The shape of the sound at that band. On a curve's page this shows the curve instead.
- **TEMPO, SCAN, PAGE.** The three knobs that always do the same thing.
- **Four values.** What K1 to K4 do on this page.
- **Bottom row.** The switches. A lit one is on.

## The controls

| Control | What it does |
|---|---|
| The 27 keys | Play notes, up to eight at once. Pressing harder on a held key pushes the scan further down the picture. |
| PRESET | SCAN: which band of the picture plays, top to bottom. |
| ALGO | TEMPO: how fast the curves go, 40 to 240 beats a minute. |
| SELECT | The page for K1 to K4. EDIT steps through them too. |
| PLAY | Starts and stops the curves. Stopped, they stay where they are. |
| FX | LINK: MAC or ALONE. See below. |
| SEL | SCALE: the keys keep to the artwork's scale. A key that is not in it plays the nearest note that is. |
| ARP | RETRIG: the curves start again from the left each time you start a new phrase. |
| GLO | HOLD: keys stay down after you let go. Press a key again to release it. |
| ENV | Where the keys go: SELF (CITIZEN's own sound), OUT (the other machine), or BOTH. |
| OCT- and OCT+ | Move the keys down or up an octave, two each way. |
| SEQ | ATTITUDE: the other names for the controls, on or off. |
| SAVE | Keeps the artwork and every setting. Lit when something has changed since the last SAVE. |
| HOME | Held for a second: brings the built-in artwork back. |

![The scan near the foot of the picture](img/scan-low.png "SCAN at 85 %: a different band, a different wave")

## The knob pages

### SOUND

| Knob | What it does |
|---|---|
| K1 DETUNE | Each note is two copies, one to each side. This tunes them apart. |
| K2 CUTOFF | A low-pass filter. At 100 it is out of the way. |
| K3 RESONANCE | A peak at the filter's cutoff. |
| K4 LEVEL | The overall loudness. |

### PLAY

| Knob | What it does |
|---|---|
| K1 ATTACK | How quickly a note fades in. |
| K2 RELEASE | How long it takes to fade out. |
| K3 CHANNEL | The MIDI channel for everything CITIZEN sends, 1 to 16. |
| K4 KEYS TO | SELF, OUT or BOTH (the ENV button does the same). |

![The PLAY page](img/page-play.png "The PLAY page")

### CURVE 1 to CURVE 4

One page for each curve. The strip under the picture shows the curve, with a marker where it is now.

| Knob | What it does |
|---|---|
| K1 TO | What the curve does inside CITIZEN: OFF, SCAN, CUTOFF, PITCH, LEVEL or NOTES. |
| K2 OUT | What the curve is sent out as. See below. |
| K3 DEPTH | How much of it is used. For NOTES, how wide: 100 is three octaves. |
| K4 LENGTH | How long one pass takes: 1 or 2 beats, or 1, 2, 4 or 8 bars. |

![Curve 1, as drawn in the file](img/curve-1.png "Curve 1 from the file")

As CITIZEN starts, curve 1 moves the SCAN over four bars, and curve 2 goes out as controller 74 over one bar.
Controller 74 is the filter on many machines.

### What a curve can go out as

Turning OUT steps through one long list:

| OUT | What is sent |
|---|---|
| OFF | Nothing |
| A named control | A control of the other machine, by its own name, once you have sent its list (next section) |
| CC 1 to CC 127 | A MIDI controller by number |
| BEND | Pitch bend. The middle of the curve is no bend. |
| PRESS | Channel pressure (aftertouch) |
| NOTES | Notes. The curve's height is the pitch, kept to the artwork's scale, from the C below middle C upward. A new note sounds each time the height reaches one. |

Everything goes out on the CHANNEL set on the PLAY page, while the curves are going.

### Curves that play notes

NOTES is in both lists. As **TO** it plays CITIZEN's own sound; as **OUT** it plays the other machine. A stepped
curve gives a sequence, a smooth one gives runs, and DEPTH sets how wide they range. With a video or the pen live,
the picture or your hand plays the notes.

## The other machine's controls, by name

Numbers are hard to remember. If you tell CITIZEN which machine it is talking to, OUT shows that machine's own
names for its controls.

```
citizen device digitone
```

That looks the machine up in a public list of about 480, shows what it found, and sends it to the FM-1.

![A device list arriving](img/device-arrived.png "The list for a machine has arrived")

Now OUT, just after OFF, steps through that machine's controls. The name shows on the curve's page, and the
number is filled in for you.

![OUT showing a control by name](img/device-out.png "Turning OUT: the control's name")

![A curve's page with a named control](img/device-page.png "The name stays on the curve's page, bottom right")

- `citizen devices` lists every machine it knows. `citizen devices korg` narrows it.
- `citizen device nord lead a1 --pick filter,lfo` sends only the controls with those words in their names. A list
  holds 96 controls at most; the ones that look most useful come first.
- `citizen device digitone --dry` shows the list and sends nothing.
- `citizen device none` takes the list away. A curve keeps the control it already chose.
- SAVE keeps the list. The FM-1 holds one list at a time.
- Some controls can be set more finely than a controller allows. Those are sent as a 14-bit parameter number
  (NRPN) and show on the page as `N` and two numbers.
- If your machine is not in the list, `citizen device --csv mine.csv` reads one of your own in the same format,
  and plain controller numbers always work.

The names and numbers come from the MIDI CC & NRPN database kept by Pencil Research and its contributors, under
the Creative Commons BY-SA 4.0 licence (github.com/pencilresearch/midi). It is made by volunteers: if a control
does the wrong thing, the number in the list may be wrong, and the plain number from your machine's manual is the
one to trust. CITIZEN fetches a machine's file when you ask for it; none of that list is part of CITIZEN.

If the file had fewer than four curve layers, the others are plain stand-ins (a ramp, a triangle, a sine, steps)
and the page says so.

![A curve the file did not have](img/curve-stand-in.png "Curve 3 was not in the file: a stand-in")

![The curves going](img/going.png "PLAY pressed: the marker moves along the curve, and the scan line with it")

## Every page at a glance

SELECT (or EDIT) steps through six pages. These are all of them, first under the plain names and then with
ATTITUDE on. The artwork here is the demo file, which has two curve layers, so curves 3 and 4 are stand-ins.

SOUND, PLAY, CURVE 1, CURVE 2, CURVE 3, CURVE 4:

<div class="shots">
<img src="img/p-sound.png" alt="The SOUND page" title="The SOUND page">
<img src="img/p-play.png" alt="The PLAY page" title="The PLAY page">
<img src="img/p-curve1.png" alt="The CURVE 1 page: a curve drawn in the file" title="The CURVE 1 page: a curve drawn in the file">
<img src="img/p-curve2.png" alt="The CURVE 2 page: a curve drawn in the file" title="The CURVE 2 page: a curve drawn in the file">
<img src="img/p-curve3.png" alt="The CURVE 3 page: a stand-in" title="The CURVE 3 page: a stand-in">
<img src="img/p-curve4.png" alt="The CURVE 4 page: a stand-in" title="The CURVE 4 page: a stand-in">
</div>

The same six with ATTITUDE on:

<div class="shots">
<img src="img/a-sound.png" alt="The SOUND page, with ATTITUDE on" title="The SOUND page, with ATTITUDE on">
<img src="img/a-play.png" alt="The PLAY page, with ATTITUDE on" title="The PLAY page, with ATTITUDE on">
<img src="img/a-curve1.png" alt="The CURVE 1 page: a curve drawn in the file, with ATTITUDE on" title="The CURVE 1 page: a curve drawn in the file, with ATTITUDE on">
<img src="img/a-curve2.png" alt="The CURVE 2 page: a curve drawn in the file, with ATTITUDE on" title="The CURVE 2 page: a curve drawn in the file, with ATTITUDE on">
<img src="img/a-curve3.png" alt="The CURVE 3 page: a stand-in, with ATTITUDE on" title="The CURVE 3 page: a stand-in, with ATTITUDE on">
<img src="img/a-curve4.png" alt="The CURVE 4 page: a stand-in, with ATTITUDE on" title="The CURVE 4 page: a stand-in, with ATTITUDE on">
</div>

On every page the top row is the same three: TEMPO on ALGO, SCAN on PRESET, and the page's name on SELECT. The
bottom row is what K1 to K4 do on that page. The strip above them shows the wave that is playing on the SOUND and
PLAY pages, and the page's curve on a curve page.

## The scale

![SCALE LOCK ON](img/scale-lock.png "SCALE on")

`citizen send` prints the scale it found, for example `scale: C C# E G G# B`.

## Two ways to connect: MAC and ALONE

FX switches between them. It is kept by SAVE.

### MAC

The FM-1 is plugged into the Mac. This is how artwork is sent. CITIZEN's notes and controllers arrive on the Mac
as a MIDI port called **FM-3000 Citizen**. To pass them straight on to another machine that is also plugged into
the Mac:

```
citizen bridge --to Digitone
```

That also sends the other machine's clock back, so the curves follow its tempo and its start and stop.
`citizen ports` lists the names the Mac knows.

### ALONE

No computer. One USB cable goes from the FM-1 straight to the other machine, and the FM-1 runs the cable.

![Looking for a machine](img/alone-looking.png "ALONE: looking for a machine on the cable")

![A machine found](img/alone-found.png "ALONE: a machine found")

- CITIZEN's controllers and notes go to that machine.
- The machine's notes play CITIZEN, and its clock leads the curves.
- The artwork is whatever was last saved. To send a new file, go back to MAC.
- The FM-1 gives no power down the cable, so the other machine must have its own power.
- If ALONE was saved and the FM-1 is switched on while plugged into a computer, it stays on MAC for that session,
  so a computer can always reach it.

## What has been tried, and what has not

CITIZEN was installed on an FM-1 on 1 December 2026 (0.1, 0.2, then 0.3) and tested from the Mac it was plugged into:

| Tried on the FM-1 | What happened |
|---|---|
| Sending a Photoshop file, a PSD exported from Affinity, and artwork from an Affinity file | Arrived whole in 1.1 seconds |
| Notes over MIDI, with the FM-1's sound recorded over USB | In tune (C4 at 260.0 Hz), no clipping |
| The modulation wheel | Moves the scan; the tone changes with it |
| Live from a video file | 25 frames a second, every one answered |
| A held note through a live run | The tone follows the video, returns to the artwork's after, no clicks |
| Curves out as controllers | Sent on controller 74 after a MIDI Start |
| Live from the screen, with the pen as the playhead (0.2) | About 19 waves a second from an Affinity window, every one answered |
| The pen alone (0.2) | Every set of values answered, following the pointer |
| A device list from the online database (0.3): a Digitone's 96 controls | Arrived and was accepted |

Not yet tried:

- A file saved by Photoshop itself. The layered test file was written by a program, then opened in Affinity 3.2
  and exported as a PSD: that export reads back with both curves and every wave identical. Brush-drawn curve
  layers are tested this way; pen paths are read by code that has not seen a real path.
- ALONE with a real machine. It needs one that is a standard USB MIDI device.
- Live from a real Syphon program. It has been run against a test program that shares a picture over Syphon, not
  against VDMX or ProjectMilkSyphon. Whether their pictures arrive the right way up is not known (`--flip`), and
  the steps for the loop above have not been tried.
- SAVE, and switching off and on again, on the real FM-1.
- Choosing a named control, bend, pressure, 14-bit parameters or NOTES on the real FM-1, and any of them into a
  real machine. Those are chosen with the knob, so they have only run in the simulator and the emulator. Whether a
  given machine answers as the list says is not known.
- Pressure from a real drawing tablet. The pen's place, its button and its speed were tried with a mouse.
