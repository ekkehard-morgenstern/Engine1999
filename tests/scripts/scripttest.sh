#!/bin/sh
# Test of the window host's scripted input (engine1999 --script=FILE, src/sdl/sdlscript.[ch], roadmap item 99) and of the PNG output of SCREENSHOT
# (ImageMagick's convert): the engine runs in an X server without a display (Xvfb), no key injector is needed. The script types a program, runs it, waits for its
# output, breaks a loop with Ctrl+C, clicks, takes screenshots as BMP and PNG and a text dump of the screen, and ends the engine with exit status 7; a second
# run with a wait that times out must end with status 3, a script with a syntax error with status 2 (no window). A program's own SCREENSHOT "x.png" is
# checked too. Needs Xvfb and ./engine1999; the PNG parts are skipped without "convert". Not part of "make check".
LC_ALL=C; export LC_ALL
cd "$(dirname "$0")/../.." || exit 1
unset SESSION_MANAGER
skip() { echo "scripttest: skipped ($1)"; exit 0; }
[ -x ./engine1999 ] || skip "no ./engine1999: run make first"
T=$(mktemp -d -p tmp) || exit 1
ENGPID=""; XPID=""
cleanup() {
    [ -n "$ENGPID" ] && pkill -9 -P "$ENGPID" > /dev/null 2>&1
    for p in $ENGPID $XPID; do [ -n "$p" ] && kill -9 "$p" > /dev/null 2>&1; done
    rm -rf "$T"
}
trap cleanup EXIT INT TERM
ENG=$PWD/engine1999
fail() { echo "FAILED: scripttest ($1)"; exit 1; }

# a syntax error is found before a window opens
printf 'wait 10\nfrobnicate 1\n' > "$T/bad.scr"
"$ENG" --script="$T/bad.scr" > "$T/bad.out" 2>&1; st=$?
[ $st = 2 ] || fail "a script with a syntax error ended with status $st, expected 2"
grep -q 'bad.scr:2: unknown command' "$T/bad.out" || fail "the syntax error was not reported with its line: $(cat "$T/bad.out")"

# --headless (item 101): no X server at all (DISPLAY unset), SDL's offscreen video driver; typing, text dump and a BMP shot work
cat > "$T/head.scr" <<EOS
waitprompt
typeln "PRINT 6*7"
waittext "42"
dumptext "$T/head.txt"
shot "$T/head.bmp"
typeln "SPRITE 3,100,50,7 : SPRITE 3,ON : PRINT \"UML \xc3\xa4\xc3\xb6\" : TXT DUMP \"$T/dump.txt\" : GFX DUMP \"$T/dump.json\""
waitprompt
quit 0
EOS
env -u DISPLAY timeout 60 "$ENG" --headless --allow=write --script="$T/head.scr" > "$T/head.out" 2>&1 < /dev/null; st=$?
[ $st = 0 ] || fail "--headless without a display ended with status $st: $(cat "$T/head.out")"
grep -q '^42$' "$T/head.txt" || fail "--headless: the text dump has no 42"
[ -s "$T/head.bmp" ] || fail "--headless: no screenshot"
# the state dump (item 103): TXT DUMP is the text screen as UTF-8, GFX DUMP the layers / palettes / sprites as JSON
grep -q '^UML äö$' "$T/dump.txt" || fail "TXT DUMP: the UTF-8 line is missing: $(tail -3 "$T/dump.txt")"
grep -q '"n": 3, "x": 100, "y": 50, "image": 7' "$T/dump.json" || fail "GFX DUMP: sprite 3 is missing"
grep -q '"name": "graphics", "enabled": ' "$T/dump.json" || fail "GFX DUMP: no layer list"
if command -v python3 > /dev/null 2>&1; then
    python3 -I -c 'import json,sys; d=json.load(open(sys.argv[1])); assert len(d["layers"])==5 and len(d["layers"][0]["palette"])==256' "$T/dump.json" || fail "GFX DUMP: not valid JSON of the expected shape"
fi

# the pixel probe and the picture comparison (item 105), headless: GFX("PIXEL") and the script commands "pixel" / "compare"; ASSERT (item 104) inside the program
probe() {    # probe COLOR-INDEX "script lines..." -> runs the engine, returns its status
    printf 'waitprompt\ntypeln "GFX TARGET 3 : GFX LAYER 3,ON : GFX CLEAR %s : CLS : ASSERT GFX(\\"PIXEL\\",600,100)=%s, \\"probe\\" : ASSERT GFX(\\"PIXEL\\",-1,0)=-1, \\"outside\\""\nwaitprompt\n%s\nquit 0\n' "$1" "$3" "$2" > "$T/probe.scr"
    env -u DISPLAY timeout 60 "$ENG" --headless --script="$T/probe.scr" > "$T/probe.out" 2>&1 < /dev/null
}
probe 5 "pixel 600 100 0000FF
pixel 600 100 0000F0 15
shot \"$T/ref5.bmp\"
compare \"$T/ref5.bmp\" 0 3000" 255; st=$?
[ $st = 0 ] || fail "pixel probe / compare of the same picture ended with status $st: $(cat "$T/probe.out")"
probe 5 "pixel 600 100 FF0000" 255; st=$?
[ $st = 3 ] || fail "a wrong pixel ended with status $st, expected 3"
grep -q 'pixel 600,100 is 0000FF, expected FF0000' "$T/probe.out" || fail "the pixel message: $(cat "$T/probe.out")"
probe 6 "compare \"$T/ref5.bmp\" 10 100 \"$T/diff.bmp\"" 25600; st=$?
[ $st = 3 ] || fail "a different picture ended with status $st, expected 3: $(cat "$T/probe.out")"
grep -q 'pixels differ' "$T/probe.out" && [ -s "$T/diff.bmp" ] || fail "compare: no message or no difference picture: $(cat "$T/probe.out")"
probe 6 "compare \"$T/ref5.bmp\" 255 0" 25600; st=$?
[ $st = 0 ] || fail "a tolerance of 255 must accept any picture of the same size (status $st): $(cat "$T/probe.out")"
if command -v convert > /dev/null 2>&1; then
    convert "bmp:$T/ref5.bmp" "png:$T/ref5.png" 2> /dev/null
    probe 5 "compare \"$T/ref5.png\" 0 3000" 255; st=$?
    [ $st = 0 ] || fail "compare against a PNG reference ended with status $st: $(cat "$T/probe.out")"
fi
# recording (item 106): a driven session is recorded with --record, and the recording replayed as a script gives the same screen
cat > "$T/drive.scr" <<EOS
waitprompt
typeln "10 FOR I=1 TO 3 : PRINT \\"Row \\";I;\\" \xc3\xa4\xc3\xb6\\" : NEXT"
typeln "RUN"
waitprompt
mouse 100 80
click left
key F5
typeln "PRINT 6*7"
waitprompt
dumptext "$T/rec1.txt"
quit 0
EOS
env -u DISPLAY timeout 60 "$ENG" --headless --fixedstep --record="$T/rec.scr" --script="$T/drive.scr" > "$T/rec.out" 2>&1 < /dev/null; st=$?
[ $st = 0 ] || fail "the recorded run ended with status $st: $(cat "$T/rec.out")"
grep -q '^rawtext "R"' "$T/rec.scr" && grep -q '^rawbutton down 1 100 80' "$T/rec.scr" && grep -q '^rawkey down 1073741886 ' "$T/rec.scr" || fail "the recording lacks events: $(head -30 "$T/rec.scr")"
{ cat "$T/rec.scr"; printf 'waitprompt\ndumptext "%s/rec2.txt"\nquit 0\n' "$T"; } > "$T/replay.scr"
env -u DISPLAY timeout 60 "$ENG" --headless --fixedstep --script="$T/replay.scr" > "$T/rep.out" 2>&1 < /dev/null; st=$?
[ $st = 0 ] || fail "the replay ended with status $st: $(cat "$T/rep.out")"
grep -q 'Row 3 äö' "$T/rec1.txt" || fail "the recorded run did not print its rows: $(cat "$T/rec1.txt")"
cmp -s "$T/rec1.txt" "$T/rec2.txt" || fail "the replay's screen differs from the recorded run's: $(diff "$T/rec1.txt" "$T/rec2.txt" | head -5)"
printf 'rawkey sideways 1 0\n' > "$T/badraw.scr"
"$ENG" --script="$T/badraw.scr" > "$T/bad.out" 2>&1; [ $? = 2 ] || fail "a bad rawkey line must be a syntax error (status 2)"

# ASSERT: a failing assertion in a script run ends the engine with status 4 (the script's quit 0 is not a status of its own choice)
probe 5 "echo checked" 7; st=$?
[ $st = 4 ] || fail "a failed ASSERT ended with status $st, expected 4: $(cat "$T/probe.out")"
grep -q 'ASSERT FAILED.*probe' "$T/probe.out" || fail "ASSERT message: $(cat "$T/probe.out")"

command -v Xvfb > /dev/null 2>&1 || skip "no Xvfb"
N=90
while [ -e "/tmp/.X11-unix/X$N" ] && [ $N -lt 120 ]; do N=$((N+1)); done
Xvfb ":$N" -screen 0 800x600x24 > /dev/null 2>&1 &
XPID=$!
i=0
while [ ! -e "/tmp/.X11-unix/X$N" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
[ -e "/tmp/.X11-unix/X$N" ] || skip "Xvfb did not start"
HAVECONV=0
command -v convert > /dev/null 2>&1 && HAVECONV=1

cat > "$T/main.scr" <<EOS
# the main script
waittext "Ready." 20000
typedelay 2
typeln "10 PRINT \"HELLO SCRIPT\""
typeln "RUN"
waitprompt 20000
waittext "HELLO SCRIPT" 2000
typeln "20 GOTO 20"
typeln "RUN"
wait 600
key ctrl+c
waitprompt 10000
mouse 100 100
click left 120 130
wheel 1
key F5
shot $T/a.bmp
dumptext $T/a.txt
EOS
[ $HAVECONV = 1 ] && echo "shot $T/b.png" >> "$T/main.scr"
cat >> "$T/main.scr" <<EOS
typeln "NEW"
typeln "10 SCREENSHOT \"$T/c.png\""
typeln "RUN"
waitprompt 20000
quit 7
EOS
DISPLAY=":$N" timeout 120 "$ENG" --allow=write --script="$T/main.scr" > "$T/win.out" 2>&1 &
ENGPID=$!
wait $ENGPID; st=$?
ENGPID=""
[ $st = 7 ] || fail "the engine ended with status $st, expected 7 (script's quit 7); output: $(head -c 400 "$T/win.out")"
[ -s "$T/a.bmp" ] && [ "$(head -c 2 "$T/a.bmp")" = BM ] || fail "no BMP from 'shot'"
sz=$(wc -c < "$T/a.bmp"); [ "$sz" = 576054 ] || fail "the BMP has $sz bytes, expected 576054"
grep -q 'HELLO SCRIPT' "$T/a.txt" || fail "the text dump has no program output: $(head -c 300 "$T/a.txt")"
if [ $HAVECONV = 1 ]; then
    for f in b.png c.png; do
        [ -s "$T/$f" ] || fail "no $f"
        [ "$(head -c 4 "$T/$f" | od -An -tx1 | tr -d ' ')" = 89504e47 ] || fail "$f is no PNG"
    done
    ls "$T"/*.e99tmp.bmp > /dev/null 2>&1 && fail "a temporary BMP was left behind"
    echo "$(identify "$T/b.png" 2>/dev/null)" | grep -q '640x300' || fail "b.png is not 640 x 300"
fi

# a wait that times out: exit status 3 and the line number
printf 'waittext "NO SUCH TEXT" 500\nquit 0\n' > "$T/timeout.scr"
DISPLAY=":$N" timeout 60 "$ENG" --script="$T/timeout.scr" > "$T/to.out" 2>&1 &
ENGPID=$!
wait $ENGPID; st=$?
ENGPID=""
[ $st = 3 ] || fail "a time-out ended with status $st, expected 3"
grep -q 'timeout.scr:1: waittext: time-out' "$T/to.out" || fail "the time-out was not reported: $(head -c 300 "$T/to.out")"
# the fixed step clock (--fixedstep, item 100): WAIT, FRAME, AFTER and TIMER count screen frames, so two runs give exactly the same numbers
for n in 1 2; do
cat > "$T/fix$n.scr" <<EOS
waittext "Ready." 20000
typedelay 2
typeln "10 T0=TIMER"
typeln "20 FOR I=1 TO 5 : WAIT 6 : PRINT I; INT((TIMER-T0)*1000+0.5) : NEXT"
typeln "30 FRAME 3 : PRINT \\"F\\"; INT((TIMER-T0)*1000+0.5)"
typeln "40 AFTER 30 GOSUB 100"
typeln "50 WAIT 60"
typeln "60 PRINT \\"END\\"; INT((TIMER-T0)*1000+0.5) : END"
typeln "100 PRINT \\"FIRED\\"; INT((TIMER-T0)*1000+0.5) : RETURN"
typeln "RUN"
waittext "END1" 20000
waitprompt
dumptext $T/fix$n.txt
quit 0
EOS
DISPLAY=":$N" timeout 100 "$ENG" --fixedstep --script="$T/fix$n.scr" > "$T/fix$n.out" 2>&1 &
ENGPID=$!
wait $ENGPID; st=$?
ENGPID=""
[ $st = 0 ] || fail "the fixed step run $n ended with status $st: $(head -c 300 "$T/fix$n.out")"
done
cmp -s "$T/fix1.txt" "$T/fix2.txt" || fail "two fixed step runs gave different screens"
for want in 5500 F550 FIRED1050 END1550; do
    grep -q "^$want\$" "$T/fix1.txt" || fail "the fixed step run lacks $want: $(sed -n 9,30p "$T/fix1.txt")"
done
echo "scripttest: ok"
