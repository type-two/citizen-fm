# CITIZEN

CITIZEN turns the M-VAVE FM-1 into a synth made from a design file. A Photoshop or Affinity file's picture becomes
64 waves, the lines drawn on its curve layers become tempo-synced modulation that also goes out as MIDI controllers,
and its colours become a scale and the screen's theme. A video does the same, and a moving picture can play it live.

![CITIZEN with a chord held over a piece of artwork](manual/img/screen.png "CITIZEN on the FM-1's screen")

This is version {{VERSION}}. You install it at your own risk, and the installer can put M-VAVE's own firmware back.

- [Try it in the browser](emu/). Play it right here, with sound, on the artwork it comes with. It runs the same
  code as the FM-1, so you don't need one.
- [Install](install/) it from Chrome or Edge, with the FM-1 connected by USB.
- The [Manual](manual/) explains the screen, the controls, and how to prepare a file.
- To send your own artwork you need the Mac program in the [source](https://github.com/type-two/citizen-fm):
  `apps/citizen/tools/citizen.py send poster.psd`. It needs [uv](https://docs.astral.sh/uv/), which fetches the rest.
- [Download {{PKG}}](firmware/{{PKG}}) to use the command-line installer: `python3 tools/fm1_install.py {{PKG}}`.
- Made by Monster Robot Soft. The [source](https://github.com/type-two/citizen-fm) is under Apache-2.0: use it and change it as you like, and keep the credit. It is built on [fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal and felucca-bsp by Leo Kuroshita (MPL-2.0).

M-VAVE and FM-1 are trademarks of their owners, Photoshop of Adobe, Affinity of Canva. CITIZEN is not affiliated
with any of them.
