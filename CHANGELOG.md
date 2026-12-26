# Changelog

## [0.1.0] - 2026-12-25

- 2026-12-22: first lift and boot. `SIMTUNES.EXE` (MSVC 4.x, link 3.10): 3,846
  functions, 0 lift errors, 0 unresolved imports, built at /O1.
- The intro movie, main menu, painting, loading and saving tunes, and quitting.
- The movie is drawn into the game's screen: Smacker's own blit goes to the
  window with GDI.
- The main loop no longer holds the music timer up: native32's lock takes turns
  (pcrecomp#306). Without
  that, a note could come up to 4.4 s late; now most are within 0.7 ms and the
  worst seen was 14 ms, once.
- A crash is fixed: the sweep of finished samples read a slot the timer had
  just emptied.
- `--notes` logs every note and `tools/timing.py` checks them against the tempo.
- 2026-12-23: the window. It resizes; F10 has the settings, F11 fullscreen, F12
  the scaling. The mouse is on the pixel drawn under it. `--classic` keeps the
  original 640x480.
- An Xbox controller moves the pointer (`controller.ini`).
- Text is drawn in the screen's palette of now (softdd's `GetDC`).
- The notes log marks the notes the game's clock started.
- The game's two fonts are loaded for its own process only. Before, a crash or a
  kill left them loaded for the whole Windows session, and `game\FONTS` could not
  be deleted.
- 2026-12-25: Setup takes an image of the disc (`.cue` or `.iso`), or a folder with
  one in it. `launcher/launcher.json` for the recomp launcher.
