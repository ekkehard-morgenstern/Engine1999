#!/bin/sh
# Test of the capture of a program that flips two graphics layers under a 3D picture, as demos/lib/w3dkit.lib does (window host, Xvfb, XTest typing).
# M3D RENDER puts the 3D picture for the hidden page, a box is drawn on that page inside the 3D region, the pages are flipped (the new one on, the old one
# off). The 3D picture moves to the new page only when the screen thread settles it, a frame later; the capture thread used to take that place together with the
# NEW flags of the layers, so for part of a frame the picture lay over the box. This was the flicker of the compass, the coordinates, REC and the axes in the
# capture of the owner's second movie of 1987 (2026-12-06, 3 % of the frames). A BMP video capture records the program; the pixel inside the box must be
# the box's color in every frame. The race is rare under Xvfb, so E1999_SCREENDELAY=25 (CAP3D_DELAY changes it) (the screen thread waits 25 ms between converting and drawing) makes it frequent
# (the engine before the fix: a third of the frames show the picture over the box). The software renderer draws into the layer itself, so the program
# selects the hardware renderer (OpenGL, Mesa software under Xvfb); without it the test is skipped.
# Needs: Xvfb, a C compiler with the X11 and Xtst headers, ./engine1999 (make). If one is missing the test is SKIPPED (exit status 0); a failure is exit status 1.
# Not part of "make check": run it with "make cap3dtest" or "sh tests/scripts/cap3dtest.sh" (about 30 s).
LC_ALL=C; export LC_ALL
cd "$(dirname "$0")/../.." || exit 1
unset SESSION_MANAGER
skip() { echo "cap3dtest: skipped ($1)"; exit 0; }
command -v Xvfb > /dev/null 2>&1 || skip "no Xvfb"
[ -x ./engine1999 ] || skip "no ./engine1999: run make first"
T=$(mktemp -d -p tmp) || exit 1
ENGPID=""; XPID=""; WMPID=""
cleanup() {
    [ -n "$ENGPID" ] && pkill -9 -P "$ENGPID" > /dev/null 2>&1
    for p in $ENGPID $WMPID $XPID; do [ -n "$p" ] && kill -9 "$p" > /dev/null 2>&1; done
    rm -rf "$T"
}
trap cleanup EXIT INT TERM
cc -Wall -o "$T/xtype" tests/manual/xtype.c -lX11 -lXtst > /dev/null 2>&1 || skip "no X11 / Xtst development files"
ENG=${CAP3D_ENGINE:-$PWD/engine1999}
cat > "$T/flip3d.bas" <<'EOP'
10 VIDEO FORMAT "bmp"
20 R$=STRING$(4,"x")+STRING$(4,"P")
30 A$=MKI$(8)+MKI$(8):FOR I=1 TO 8:A$=A$+R$:NEXT I
40 M3D TEXTURE 2,A$
50 M3D OBJECT 1:M3D BOX 1,-500,-500,-10,500,500,0,2
60 M3D OBJECT 2:M3D BOX 2,-100,200,0,100,220,120,2
70 M3D SKY 60:M3D CAMERA 0,0,0,90,0
75 IF M3D("HWAVAIL")=0 THEN OPEN "nohw" FOR OUTPUT AS #1:CLOSE #1:BYE
76 M3D HARDWARE
80 GFX LAYER 0,OFF:GFX LAYER 3,OFF:GFX LAYER 1,OFF:GFX LAYER 2,OFF:GFX BACKDROP RGB(0,0,0):B=0:GFX TARGET 3
90 FOR I=1 TO 170
100   IF I=5 THEN BEGIN VIDEO CAPTURE "flip3"
110   GFX CLEAR 0:M3D RENDER
120   FOR J=1 TO 200:NEXT J
130   GFX LINE 100,100,199,149,15,BF
140   GFX LAYER 3-B,ON:GFX LAYER B,OFF:B=3-B
150   FRAME
160   GFX TARGET 3-B
170 NEXT I
180 END CAPTURE
190 GFX RESET
EOP
N=90
while [ -e "/tmp/.X11-unix/X$N" ] && [ $N -lt 120 ]; do N=$((N+1)); done
Xvfb ":$N" -screen 0 800x600x24 > /dev/null 2>&1 &
XPID=$!
i=0
while [ ! -e "/tmp/.X11-unix/X$N" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
[ -e "/tmp/.X11-unix/X$N" ] || skip "Xvfb did not start"
if command -v metacity > /dev/null 2>&1; then DISPLAY=":$N" metacity > /dev/null 2>&1 & WMPID=$!; sleep 1; fi
( cd "$T" && E1999_SCREENDELAY=${CAP3D_DELAY:-25} HOME="$T" DISPLAY=":$N" SDL_AUDIODRIVER=dummy ENGINE1999_AVLOG="$T/av.log" exec "$ENG" --allow=all > "$T/win.out" 2>&1 ) &
ENGPID=$!
sleep 4
DISPLAY=":$N" "$T/xtype" 'LOAD "'"$T"'/flip3d"
RUN
' || { echo "FAILED: cap3dtest (typing failed)"; exit 1; }
i=0
while ! grep -q 'capture saved: .*flip3-000001.bmp' "$T/win.out" 2> /dev/null && [ ! -e "$T/nohw" ] && [ $i -lt 600 ]; do sleep 0.1; i=$((i+1)); done
[ -e "$T/nohw" ] && skip "no hardware (OpenGL) renderer here: the 3D picture is not a layer of its own"
sleep 1
nf=$(ls "$T"/flip3-*.bmp 2> /dev/null | wc -l)
[ "$nf" -ge 20 ] || { echo "FAILED: cap3dtest (the capture has $nf frames, expected 20 or more; host output: $(tail -c 300 "$T/win.out"))"; exit 1; }
# the pixel at (150, 125) of each frame (24 bit BMP, bottom-up rows) lies in the box
cols=$(for f in "$T"/flip3-*.bmp; do od -An -v -tx1 -j $((54 + (174 * 640 + 150) * 3)) -N3 "$f" | tr -d ' \n'; echo; done | sort | uniq -c | sort -rn)
nc=$(echo "$cols" | wc -l)
[ "$nc" -le 1 ] || { echo "FAILED: cap3dtest (the 3D picture covered the box in some of $nf frames; pixel colors with counts: $(echo $cols))"; exit 1; }
echo "cap3dtest: $nf frames, the box is on top of the 3D picture in every one ($(echo $cols)) ok"
