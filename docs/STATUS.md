# Status

Updated 2026-12-22.

| | |
|---|---|
| Boots | Intro movie, main menu, the painting screen |
| Plays | Painting with the mouse, the four Bugz walking and playing, Choose Bugz, loading and saving tunes, the quit dialog (exit code 0) |
| Sound | The game's own `mss32.dll` over DirectSound. Every sample start is counted (`--notes`), and the buffers' level is metered |
| Timing | The tempo is right to 0.002%. 95% of notes are within 0.4 to 3.2 ms of their tick, by run; the worst was 8 ms (below) |
| Lift | 3,846 functions, 0 errors, 1 unimplemented instruction (`into`, never reached), 48 with catch resumes, 39 files |
| Build | netlab farm, clang-cl /O1, about 46 s cold. `build.cmd` (MSVC) and `Setup.cmd` have not been run end to end |

![Main menu](img/main-menu.png) ![Mary Had a Little Lamb](img/mary.png)

Four lines painted by a scripted mouse, before and after. The rings are the
game's own effect for a note that just sounded.

![Before](img/paint-before.png) ![After](img/paint-after.png)

All four Bugz play: in the painted run by Bug 209, 173, 188 and 199 samples.
No MIDI note was sent in any run. Whether some Bugz use MIDI was not looked into.

Every image is the game's own surface (softdd's `--shot`), never a screen read.

## Not tried

The window with a real mouse: the presenter was run on a test machine's desktop
(Direct3D 11 in software). It drew, and a scripted drag in window pixels came out
scaled to the game's, but no hand has used it. The tutorial, Gallery, Watch, Stamp, Explore and standalone tunes. Bugz at
other speeds than the default. MIDI on a real device. Anything by hand: every
run so far was scripted, on a muted test machine, so nobody has listened to it.

## The timing

The game has one clock, a 31 ms `timeSetEvent`. Each tick moves the Bugz: a
Bug at the default speed crosses a dot (8 pixels) in 8 ticks, so its notes are
whole multiples of 248 ms apart. The table of speeds is at `0x4689F0`.

`--notes` logs each `_AIL_start_sample` with the clock and the tick number.
`tools/timing.py` then checks two things: the ticks between a Bug's notes, and
how far each note's clock time is from tick x 31 ms.

| Run | Notes | ms a tick | Median off | 95% within | Worst off |
|---|---|---|---|---|---|
| Title Track, 73 s | 165 | 31.0000 | 0.05 ms | 0.17 ms | 0.33 ms |
| Mary, loaded in the game, 35 s | 250 | 31.0009 | 0.34 ms | 0.53 ms | 2.09 ms |
| Four painted lines, 57 s | 776 | 31.0001 | 0.13 ms | 0.66 ms | 2.21 ms |
| Switcheroo, 218 s | 1,764 | 31.0001 | 0.22 ms | 0.51 ms | 2.27 ms |

Measured on 2026-12-23 with pcrecomp main. In ten such runs one note was 14 ms
late (the painted lines, once in three runs; the cause was not found).

This is when the game asks Miles for the note. Miles mixes into its own
DirectSound buffer after that, which adds a delay that was not measured.

Two things in the host make it hold:

- **The lock takes turns.** native32 runs lifted code under one lock, given up
  around each native call. The main loop makes native calls in a row, so with an
  unfair lock a tick could wait 4.4 s for it. In 1996 there was one CPU and the
  timer thread had the top priority. Since pcrecomp#306 a thread that has had the
  lock for 0.2 ms stands back for one that waits. An earlier version of this port
  gave the tick priority instead (`native32_urgent`); the timing is the same.
- **The log is written by a thread of its own.** The tick never waits for a file.

## A race of the game's own

The main loop sweeps finished samples (`0x405330`), and a tick can empty the
slot it is reading. The game takes no lock. On one CPU a tick had to land in a
few microseconds, but native32 lets it in at every native call the sweep
makes, and one run crashed that way. The host makes the two wait for each
other, through the sound object's vtable slot (`0x45D074`). No code is changed.

## Drawing

The game picks DirectDraw when `ddraw.dll` loads (its other modes are WinG and
a DIB section). It asks for 640x480x8 fullscreen with a back buffer; softdd
gives it that in memory. The desktop is not touched. It reads the first and
last ten colours from the system palette, so pcrecomp's 256-colour device
answers for the display.

The intro is a Smacker movie that the game draws with `_SmackBufferBlit`, by
GDI into its window over DirectDraw. The host puts those frames into the
game's screen instead.

## The disc

No CD check was met: the game ran from a plain folder, and `GetDriveTypeA`,
which it imports, was never called in any run (the host logs it).

## Settings and files

`Simtunes.ini`, which the game keeps in the Windows folder, is
`SimTunes-settings.ini` in the current folder (`--ini`). Tunes are saved in
`game\TUNES`. The game does not use the registry.

## Running it

```
build\simtunes.exe --run --headless --watchdog 70 --play --notes notes.csv ^
  --click 122,434@2 --drag 40,322,600,322@3 --shot 1 a.bmp --shot 15 b.bmp
py -3 tools\timing.py notes.csv
```

`--play` clicks through the movie and the main menu; the times then count from
the painting screen. `--watchdog` prints where both threads were when it fires.
