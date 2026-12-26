# Status

Updated 2026-12-23.

| | |
|---|---|
| Boots | Intro movie, main menu, the painting screen |
| Plays | Painting with the mouse, the four Bugz walking and playing, Choose Bugz, all five tabs, the tutorial, Gallery, Watch, loading and saving tunes, the quit dialog (exit code 0) |
| Window | pcrecomp's presenter: resizing, F9-F12, a controller as the mouse, `--classic` (below) |
| Sound | The game's own `mss32.dll` over DirectSound. Every sample start is counted (`--notes`), and the buffers' level is metered |
| Timing | The tempo is right to 0.002%. 95% of notes are within 0.2 to 0.7 ms of their tick, by run (below) |
| Lift | 3,846 functions, 0 errors, 1 unimplemented instruction (`into`, never reached), 48 with catch resumes, 39 files |
| Build | clang-cl /O1, about 46 s cold. `Setup.cmd` (MSVC) end to end on a clean clone, from the disc's own folder: 142 s, from a folder with its `.cue` and `.bin`: 135 s; both results play |

![Main menu](img/main-menu.png) ![Mary Had a Little Lamb](img/mary.png)

Four lines painted by a scripted mouse, before and after. The rings are the
game's own effect for a note that just sounded.

![Before](img/paint-before.png) ![After](img/paint-after.png)

All four Bugz play: in the painted run by Bug 209, 173, 188 and 199 samples.
The Bugz play samples by default. With `SoundDriver=MIDI` under `[SOUND]` in the
game's settings they send MIDI notes instead: 40 were logged in one run and
the furthest any Bug's note was from its tick was 0.44 ms.

![The tutorial](img/tutorial.png) ![Explore, Recolor](img/recolor.png)

Every image is the game's own surface (softdd's `--shot`), never a screen read.

## What was tried

By script, in the headless runs unless it says otherwise:

- **Tutorial**: a first run starts it by itself. Done page by page: dots,
  erasers, X, L and R, the rainbow pen, the spray can, the magnifier, the
  tweezers, the zapper and undo, as far as the page about the question mark.
  NEXT stays grey until a page's task is done. What follows was not reached.
- **Stamp**: stamps, Copy, Move, undo. **Explore**: two patterns and Recolor's
  preview. **Bugz**: the tempo bars, F1's help balloons.
- **Gallery** loads and plays CityTalk, **Watch** shows it on the whole screen.
- **Speeds** 2 to 7 of the Bugz, by Ctrl+= and Ctrl+-.
- **Save as Stand-Alone** writes `alone\<name>sa.exe`. That file is Maxis' own
  player with the tune in it, an original program: it was not run, and this
  port does not replace it.

## Not tried

A person's hand on the mouse, and a person's ear: every run was scripted, on a
muted test machine. A real controller (a stand-in `xinput1_4.dll` was used).
MIDI on a real device. The setup screen. The tutorial after its page about help.

## The window

The canvas is a fixed grid: 640x480 in 8 bits, dots of 8 pixels (4 when the
whole page shows), and sprites drawn for that size. The painting is the game's
data, dot by dot, so there is no wider or finer picture for the engine to draw,
and none is claimed. What can be done is to scale it cleanly: the window opens
at the largest whole multiple that fits, F12 has sharp (the default), integer,
smooth, CRT and nearest, and other shapes get black bars.

**The mouse** lands on the pixel drawn under it. On a test machine's desktop,
about 200 scripted moves and 6 drags went through the presenter's mapping in 5 scalings,
at six window sizes and in fullscreen; every one arrived on its exact game pixel, but
for 4 that were a pixel off. Those 4 were in a 500x380 window, smaller than the
picture, where one window pixel covers more than one of the game's. A real
click (the system's pointer) at 1x arrived exactly too.

**The controller** was tested with a stand-in `xinput1_4.dll`: the stick moves
the pointer, A paints and drags, X stops the Bugz. The other buttons were
pressed but not checked. With a
`controller.ini` that moved the button to B, B clicked and A did nothing.

F10's menu opens over the running game, the music keeps its tempo behind it, and
Mute is kept in `simtunes.ini`.

## The timing

The game has one clock, a 31 ms `timeSetEvent`. Each tick moves the Bugz: a
Bug at the default speed crosses a dot (8 pixels) in 8 ticks, so its notes are
whole multiples of 248 ms apart. The table of speeds is at `0x4689F0`.

`--notes` logs each `_AIL_start_sample` with the clock and the tick number.
`tools/timing.py` then checks two things: the ticks between a Bug's notes, and
how far each note's clock time is from tick x 31 ms.

| Run | Notes | ms a tick | Median off | 95% within | Worst off |
|---|---|---|---|---|---|
| **In the window**, with the presenter drawing | | | | | |
| Four painted lines, 81 s | 1,153 | 31.0000 | 0.27 ms | 0.65 ms | 2.47 ms |
| Mary, 74 s | 519 | 31.0001 | 0.27 ms | 0.58 ms | 1.23 ms |
| Switcheroo, 73 s | 583 | 31.0000 | 0.25 ms | 0.54 ms | 1.99 ms |
| **Headless** | | | | | |
| Four painted lines, five runs, the worst of each | | | 0.14 ms | 0.66 ms | 1.78 ms |
| Speeds 2 to 7, 97 s | 1,431 | 31.0000 | 0.15 ms | 0.61 ms | 2.59 ms |
| CityTalk in Watch, 70 s | 645 | 31.0000 | 0.07 ms | 0.23 ms | 3.03 ms |

Measured on 2026-12-23. The presenter costs the music nothing that shows.

An earlier run had one note 14 ms late, in the painted lines, once in three
runs. It did not come back in seven more. What it most likely was: painting a dot
sounds it at once, from the main loop, at any point between two ticks, so it is
up to 15.5 ms off by design. The log could take such a sound for a Bug's; a MIDI
run did just that, 13.9 ms off. The log now says which notes the clock started
(`in_tick`) and `timing.py` leaves the others out. The log of the old run is
gone, so this is not proven. `--fps` also prints a tick that came late or ran
long, and whether the whole machine had stopped: once a test machine froze for
a second.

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

The game loads two fonts from `game\FONTS` with `AddFontResourceA`, for the
whole session, and takes them out when it quits. The host loads them for the
process only (`AddFontResourceEx`, `FR_PRIVATE`), so nothing is left after a
crash. The game asks for them by name and never lists fonts, so it finds them.

## Running it

```
build\simtunes.exe --run --headless --watchdog 70 --play --notes notes.csv ^
  --click 122,434@2 --drag 40,322,600,322@3 --shot 1 a.bmp --shot 15 b.bmp
py -3 tools\timing.py notes.csv
```

`--play` clicks through the movie and the main menu; the times then count from
the painting screen. `--watchdog` prints where both threads were when it fires.
