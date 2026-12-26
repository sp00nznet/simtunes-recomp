# Contributing

Issues and pull requests are welcome.

- Never commit game files: nothing from `game\` or `work\`, and no lifted C
  (`src/recomp/gen/`). `.gitignore` covers them; check `git status` anyway.
- No IDA or other commercial tools; pcrecomp's own pipeline only.
- Fixes that help other recomps go to pcrecomp, not here.
- Contributions must be your own work or MIT-compatible.

Before a pull request:

1. `py -3 run_lift.py` reports 0 lift errors.
2. `build\simtunes.exe` (dry run) prints 0 unresolved imports.
3. `build\simtunes.exe --run --headless --watchdog 60 --play --shot 1 paint.bmp`
   shows the painting screen.
4. If you touched the timer or the sound, `--notes n.csv` and
   `py -3 tools\timing.py n.csv` still say a few milliseconds at worst.
