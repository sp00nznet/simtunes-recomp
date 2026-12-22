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

**It plays.** The intro, the main menu, painting, loading a tune, saving one
and quitting all work, and the notes keep the game's tempo: 95% are
within 3.2 ms of their tick and the worst was 8 ms. See **[docs/STATUS.md](docs/STATUS.md)** for what was measured
and what was not tried.

| Module | Base | Functions | What it is |
|---|---|---|---|
| `SIMTUNES.EXE` | `0x00400000` | 3,846 | the whole game (MSVC 4.x, static CRT) |

0 lift errors, 0 unresolved imports.

## Getting started

You need **your own SimTunes disc**: the CD, a mounted ISO, or a folder with
its files. This repository contains no game files and no generated source.

1. Download this repository and unzip it somewhere with 1 GB free.
2. Double-click **`Setup.cmd`**. It checks the tools (Python, Visual Studio
   2022 C++) and asks before it installs any, finds the disc or asks for it,
   copies its `SIMTUNES` folder to `game\`, lifts, builds, and makes a shortcut.
3. Double-click `SimTunes` in that folder.

By hand:

```
robocopy E:\SIMTUNES game /E
py -3 tools\rebase.py        # game\ -> work\rebased\
py -3 tools\catalog.py       # finds the functions
py -3 run_lift.py            # src\recomp\gen\, 0 errors expected
build.cmd                    # build\simtunes.exe
build\simtunes.exe --run
```

Until its two changes reach main, this needs pcrecomp branch `simtunes`.

## Playing

The mouse does everything. **F1** is the game's own help, **Space** stops and
starts the Bugz, **Ctrl+R** sends them back to their flags and **Ctrl+Q** quits.

- Tunes are saved in `game\TUNES`, settings in `SimTunes-settings.ini`. The
  Windows folder and the registry are not touched.
- `--tune FILE.TUN` opens a tune.
- `PCRECOMP_MUTE=1` in the environment silences it.

For testing, `--headless` runs on a desktop of its own, `--shot S FILE.bmp`
saves the game's own frame, `--play`, `--click X,Y@S`, `--drag X,Y,X2,Y2@S`
and `--key VK@S` script input, and `--notes FILE.csv` logs every note
([docs/STATUS.md](docs/STATUS.md#the-timing)). `--help` lists the rest.

## License

This repository's own code is MIT ([LICENSE](LICENSE)). SimTunes is © 1996
Maxis and Toshio Iwai. None of its files, and nothing generated from them, is
in this repository ([NOTICE.md](NOTICE.md)).
