# SimTunes — Static Recompilation

Static recompilation of Maxis' **SimTunes** (1996), Toshio Iwai's music and
painting toy, from its shipping `SIMTUNES.EXE` to C, linked into one 32-bit
host on [pcrecomp](https://github.com/sp00nznet/pcrecomp)'s `native32`
runtime. You paint with coloured dots, four Bugz walk over them, and each dot
is a note. The Miles Sound System and the Smacker player that ship with the
game run natively; DirectDraw is softdd, a software DirectDraw. No emulator,
and the binary is not patched.

![The title tune](docs/img/title-tune.png)

## Status

**It plays**, by script so far: nobody has played it by hand or listened to it
yet. The intro, the main menu, the tutorial, all five tabs of the
painting screen, Gallery, Watch, loading, saving and quitting work, and the
notes keep the game's tempo: 95% are within 0.7 ms of their tick. See **[docs/STATUS.md](docs/STATUS.md)** for what was measured
and what was not tried.

| Module | Base | Functions | What it is |
|---|---|---|---|
| `SIMTUNES.EXE` | `0x00400000` | 3,846 | the whole game (MSVC 4.x, static CRT) |

0 lift errors, 0 unresolved imports.

## Getting started

You need **your own SimTunes disc**: the CD, its `.cue` and `.bin`, an `.iso`, or
a folder with its files. This repository contains no game files and no generated source.

1. Download this repository and unzip it somewhere with 1 GB free.
2. Double-click **`Setup.cmd`**. It checks the tools (Python, Visual Studio
   2022 C++) and asks before it installs any, finds the disc or asks for it,
   copies its `SIMTUNES` folder to `game\`, lifts, builds, and makes a shortcut.
3. Double-click `SimTunes` in that folder.

By hand:

```
robocopy E:\SIMTUNES game /E          # or, from an image:
py -3 tools\unpack.py "E:\images\SimTunes.cue" game
py -3 tools\rebase.py        # game\ -> work\rebased\
py -3 tools\catalog.py       # finds the functions
py -3 run_lift.py            # src\recomp\gen\, 0 errors expected
build.cmd                    # build\simtunes.exe
build\simtunes.exe --run
```

This needs an up-to-date pcrecomp `main` (23 December 2026 or later); Setup
checks, and says so if yours is older.

## Playing

Paint with the mouse. The game explains itself: **F1** is its help, and the
first run starts its tutorial.

| Key | |
|---|---|
| Space | Every Bug stops, or goes on |
| Ctrl+R | The Bugz go back to their flags |
| Ctrl+= and Ctrl+- | Every Bug faster, slower |
| `[` and `]` | The colour before, the colour after |
| Z, held | The magnifier |
| Arrows, Page Up/Down, Home, End | The pointer by one pixel, by ten |
| Ctrl+S, Ctrl+L, Ctrl+W, Ctrl+Z | Save, load, Watch, undo |
| Ctrl+Q, Escape | Quit |
| **F9, F10, F11, F12** | The window's: colour, settings, fullscreen, scaling |

**The window** opens at the largest whole multiple of 640x480 that fits and can
be resized; F10 has the scaling, the sound's Mute and the controller, and keeps
them in `simtunes.ini` beside the program. `--classic` is the game's own
640x480, with settings of its own and no controller.

**An Xbox controller** is a second mouse: the left stick moves the pointer, A
is the button, X or Start is Space, Y the magnifier, LB and RB change the
colour, the d-pad moves by a pixel and Back asks to quit. Change them under F10
or in `controller.ini`.

- Tunes are saved in `game\TUNES`, the game's settings in
  `SimTunes-settings.ini`. The Windows folder and the registry are not touched.
- `--tune FILE.TUN` opens a tune.
- `PCRECOMP_MUTE=1` in the environment silences it.

For testing, `--headless` runs on a desktop of its own, `--shot S FILE.bmp`
saves the game's own frame, `--play`, `--click X,Y@S`, `--drag X,Y,X2,Y2@S`
and `--key VK@S` script input, and `--notes FILE.csv` logs every note
([docs/STATUS.md](docs/STATUS.md#the-timing)). `--help` lists the rest.

## Contributors

See [CONTRIBUTORS.md](CONTRIBUTORS.md) for who did what, and
[CONTRIBUTING.md](CONTRIBUTING.md) before you send something.

## License

This repository's own code is MIT ([LICENSE](LICENSE)). SimTunes is © 1996
Maxis and Toshio Iwai. None of its files, and nothing generated from them, is
in this repository ([NOTICE.md](NOTICE.md)).
