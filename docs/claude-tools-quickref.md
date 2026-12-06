# Test tools quick reference (for Claude Code)

What the Engine offers for checking window and 3D work without the owner playtesting. Details: `docs/build-and-test.md` ("make scripttest"), roadmap part `docs/roadmap/claude-tools.md`. Everything below is for the window host `./engine1999`; **none of it works in `BUILD` executables**.

## Recipe: run, look, check (no X server, no Xvfb)

```sh
S=/tmp/claude-1000/s/<session>/scratchpad          # the scratchpad; absolute paths in scripts
cat > $S/t.scr <<EOF2
waitprompt
typeln "PRINT \"HELLO\" : GFX DUMP \"$S/state.json\""
waittext "HELLO"
shot "$S/s.png"                 # then Read the PNG (needs ImageMagick's convert)
dumptext "$S/text.txt"          # the text screen as UTF-8, grep it
quit 0
EOF2
env -u DISPLAY timeout 60 ./engine1999 --headless --fixedstep --allow=write --script=$S/t.scr </dev/null
```

- `--headless` = SDL offscreen driver, no X server. `--allow=write` is needed for files outside the program's folder (a program's own `SCREENSHOT` / `DUMP`; the script's `shot` / `dumptext` are not asked).
- `--fixedstep[=HZ]`: time is the frame count, advanced only when the program waits (`WAIT`, `FRAME`) or the prompt is idle: identical numbers and pictures every run. A program that never waits for 1 s runs free (warning on stderr).
- Exit status: 0 ok, 2 script syntax error (before the window opens), 3 a script command failed (time-out, `pixel` / `compare` mismatch), 4 an `ASSERT` failed, `quit N` / `BYE N` as given.
- Kill leftovers afterwards (`CLAUDE.md`: test processes); always use `timeout`.

## Script commands (`--script=FILE`, one per line, `#` comments, `"strings"` with `\n \e \xHH`)

`wait MS` · `waitframes N` · `atframe N` · `waitprompt [MS]` · `waittext "text" [MS]` · `type "..."` / `typeln "..."` · `typedelay MS` · `key NAME[+mod] [HOLD]` (`RETURN F5 ctrl+c`) · `keydown` / `keyup` · `mouse X Y` · `click [left|right|middle] [X Y]` · `mousedown` / `mouseup` · `wheel N` · `shot FILE` (.bmp, or .png / .jpg ... through `convert`) · `dumptext FILE` · `pixel X Y RRGGBB [TOL]` · `compare "ref" [TOL [MAXBAD [DIFFFILE]]]` (ref: BMP / PNG; a blinking cursor needs MAXBAD of a few hundred) · `echo TEXT` · `quit [STATUS]`. Without `quit` the engine keeps running. Full list: `src/sdl/sdlscript.h`.

## In BASIC programs

| | |
|---|---|
| `SCREENSHOT "x.png"` | composed screen as BMP / PNG / JPEG ... (both hosts) |
| `TXT DUMP f$` | text screen as UTF-8 (both hosts; console only in screen mode) |
| `GFX DUMP f$` | layers (on / off / place / palette), active sprites, text state as JSON (window host) |
| `GFX("PIXEL",x,y)` | colour 0xRRGGBB of the composed screen, -1 outside (window host) |
| `ASSERT expr [, msg$]` | zero: `ASSERT FAILED in <line>: <msg>` on stderr, run goes on, exit status 0 becomes 4; both hosts |
| `M3D("DRAWN")`, `M3D("CULL",k)` | 3D counters of the last frame |

## Recording a session (bug reports)

`engine1999 --fixedstep --record=bug.scr` writes the window's input events as a script (`atframe`, `rawkey`, `rawtext`, `rawmouse`, `rawbutton`, `rawwheel`); `--script=bug.scr` replays it (same flags). Append `waitprompt` / `shot` / `dumptext` / `quit 0` to check the result.

## Gotchas

- Type slowly enough: the line input's queue holds 16 keys (`typedelay` default 5 ms, throttled).
- Under Xvfb a software-rendered frame is slow; `--headless` has no such cost for scripts that don't need X.
- The test script `tests/scripts/scripttest.sh` (`make scripttest`) shows every tool in use; copy from it.
