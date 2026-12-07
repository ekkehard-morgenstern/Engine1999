#   Engine1999 - A 2D games engine written in C
#   Copyright (C) 2026  Ekkehard Morgenstern
#
#   This program is free software: you can redistribute it and/or modify
#   it under the terms of the GNU General Public License as published by
#   the Free Software Foundation, either version 3 of the License, or
#   (at your option) any later version.
#
#   This program is distributed in the hope that it will be useful,
#   but WITHOUT ANY WARRANTY; without even the implied warranty of
#   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#   GNU General Public License for more details.
#
#   You should have received a copy of the GNU General Public License
#   along with this program.  If not, see <https://www.gnu.org/licenses/>.
#
#   ADDITIONAL PERMISSION (GPLv3 section 7): the Engine1999 Runtime Exception
#       applies. Programs written in the built-in programming language, and
#       executables made from them with BUILD, do not fall under this license
#       as the exception describes (see the file LICENSE-EXCEPTION).
#
#   CONTACT INFO:
#       E-Mail: ekkehard@ekkehardmorgenstern.de
#       Mail: Ekkehard Morgenstern, Mozartstr. 1, D-76744 Woerth am Rhein,
#             Germany, Europe

# Optional: the settings that ./configure found (prefix, compiler, SDL2 flags); everything works without it, too
-include config.mk

SDL_CFLAGS?=
SDL_LIBS?=-lSDL2

# The compiler: gcc, unless the caller says CC=... (the internal compile command is $(CCO), not CC)
ifeq ($(origin CC),default)
CCOMP=gcc
else
CCOMP=$(CC)
endif

ifdef DEBUG
DBGFLG=-g
else
DBGFLG=-O3
endif

# PROFILE=1 adds -p (every run writes gmon.out); off by default.
ifdef PROFILE
PRFFLG=-p
endif

# Flags: CFLAGS, CPPFLAGS and LDFLAGS from the environment or the command line (as a package build passes them, e.g. from dpkg-buildflags)
# replace the development defaults, and the installed kit (make kit) then uses them too. Without them: the development build (-Werror, -march=native)
# and a portable -O2 kit.
ifeq ($(filter environment command line file,$(firstword $(origin CFLAGS))),)
CFLAGS=-Wall -Werror $(PRFFLG) $(DBGFLG) -march=native -mtune=native
KITFLAGS=-Wall -Werror -O2
else
KITFLAGS=$(CFLAGS)
endif

# -- where things are ---------------------------------------------------------------------------
#
# The sources are in src/<area>/ (common basic io sound av gfx 3d input editor sdl hosts), the tests in tests/unit/ (automated, make check)
# and tests/manual/ (interactive); every object, the library, the test programs and the generated version.h go to build/ (git-ignored).
# The two hosts engine1999 and engine1999c are linked into the top folder. Headers are included by their bare name ("bastok.h"): every
# source folder is on the include path, and the compiler writes the header dependencies of each object (build/*.d, -MMD).

B=build
.DEFAULT_GOAL=all
SRCDIRS=src/common src/basic src/io src/sound src/av src/gfx src/3d src/input src/editor src/sdl src/hosts
TESTDIRS=tests/unit tests/manual
vpath %.c $(SRCDIRS) $(TESTDIRS)
vpath %.h $(SRCDIRS)
INCFLAGS=$(addprefix -I,$(SRCDIRS)) -I$(B)

CCO=$(CCOMP) -c $(SDL_CFLAGS) $(INCFLAGS) $(CPPFLAGS) $(CFLAGS) -MMD -MP
CL=$(CCOMP) $(CFLAGS) $(LDFLAGS)

$(B)/%.o: %.c | $(B)
	$(CCO) -o $@ $<

$(B):
	@mkdir -p $(B)

-include $(wildcard $(B)/*.d)

# the automated tests (make check runs them from the top folder: build/vmtest1 ...), the interactive test programs, those of them that need SDL2
CHECKTESTS=poltest1 vmtest1 repltest1 ansitest1 txttest1 asmtest1 synthtest1 iotest1 gfxtest1 buildtest1 contest1 keytest1 scrtest1 libtest1 uitest1 synhltest1 fonttest1 joytest1 w3dtest1 shottest1 fixtest1 avtest1 jsontest1 noisetest1 housetest1 worldtest1 m3dtest1 gltest1 m3dgltest1
MANUALTESTS=sdltest1 sdltest2 sdltest3 sdltest4 basictest1 basictest2 testcomp1 gl3dtest1
SDLTESTS=sdltest1 sdltest2 sdltest3 sdltest4 gltest1 m3dgltest1 gl3dtest1
TESTPROGS=$(CHECKTESTS) $(MANUALTESTS)
# the tests linked the usual way (buildtest1 and contest1 have rules of their own)
PLAINTESTS=$(filter-out $(SDLTESTS) buildtest1 contest1,$(TESTPROGS))

PROGS=engine1999 engine1999c $(addprefix $(B)/,$(TESTPROGS))

all: $(PROGS)

# "make vmtest1" is short for "make build/vmtest1"
$(TESTPROGS): %: $(B)/%

.PHONY: all $(TESTPROGS) grammar grammar-check vmref vmref-check kit games install uninstall man-check check hosttest scripttest flicktest cap3dtest dist orig clean distclean

# the quick reference of the language (docs/grammar.md and docs/grammar.html) from data/bascomp.ebnf; needs perl
grammar:
	perl tools/grammar.pl

# fails if a rule is used but not defined, or if the quick reference is out of date
grammar-check:
	perl tools/grammar.pl --check

# the VM instruction reference (docs/vm-instructions.md) from the specification in src/basic/instset.h; needs perl
vmref:
	perl tools/instref.pl

# fails if the reference is out of date, or if a code in the specification comment of instset.h differs from its #define
vmref-check:
	perl tools/instref.pl --check

BASEMOD=glload.o m3dgl.o sdlevent.o sdllayer.o sdlmain.o sdlscreen.o textscreen.o tilescreen.o sprscreen.o sprpath.o policy.o 8x12font1.o sdlaudio.o synth.o mml.o printusing.o clipboard.o sdlutil.o avq.o fixclock.o av.o avcap.o avcomp.o avstmt.o sdlscript.o sdldump.o assertlog.o picdiff.o rex.o wav.o \
		basic.o baspgm.o baslin.o bastok.o bascomp.o nodetype.o codegen.o cgenctl.o cgendecl.o cgenprog.o vars.o runtime.o vm.o basfiles.o iodev.o gfxcore.o gfxops.o w3d.o w3dworld.o m3d.o m3dsoft.o m3dworld.o json.o jsonops.o noise.o roadnet.o house.o randseed.o world.o bmp.o shot.o gfxfile.o basbuild.o baslib.o cgenlib.o basrepl.o basdebug.o ansi.o palette.o keyseq.o keystate.o cursors.o mouse.o joy.o sdljoy.o sdlkeys.o scredit.o conscr.o conrender.o fulledit.o vmasm.o monitor.o font.o ui.o synhl.o

LIBMOD=$(addprefix $(B)/,$(BASEMOD))
LIBNAME=$(B)/engine.lib

$(LIBNAME): $(LIBMOD)
	-rm -f $(LIBNAME)
	ar q $(LIBNAME) $(LIBMOD)

# the window host (SDL2) and the console host (the same BASIC system without a window, no SDL; docs/console-host.md)
engine1999: $(B)/engine1999.o $(LIBNAME)
	$(CL) -o $@ $(B)/engine1999.o $(LIBNAME) $(SDL_LIBS) -lrt -lm

engine1999c: $(B)/engine1999c.o $(LIBNAME)
	$(CL) -o $@ $(B)/engine1999c.o $(LIBNAME) -lrt -lm

# the version string comes from the newest version tag of git (scripts/bump_version.sh makes the tags); the header is regenerated when HEAD,
# the log of commits or the tags change (and only rewritten if the string differs). Only the two hosts include it.
$(B)/version.h: scripts/tagtoverstr.sh $(wildcard .git/HEAD .git/logs/HEAD .git/refs/tags .git/packed-refs) | $(B)
	sh scripts/tagtoverstr.sh $(B)/version.h

$(B)/engine1999.o $(B)/engine1999c.o: $(B)/version.h

$(addprefix $(B)/,$(PLAINTESTS)): $(B)/%: $(B)/%.o $(LIBNAME)
	$(CL) -o $@ $< $(LIBNAME) -lrt -lm -lpthread

$(addprefix $(B)/,$(SDLTESTS)): $(B)/%: $(B)/%.o $(LIBNAME)
	$(CL) -o $@ $< $(LIBNAME) $(SDL_LIBS) -lrt -lm

# buildtest1 runs in build/ (it changes there itself) with the real runtime kit next to it (engine1999.o + engine.lib) and its stand-in
# runtime buildstub.o (a main() that writes out the embedded program; not part of the library)
$(B)/buildtest1: $(B)/buildtest1.o $(B)/buildstub.o $(B)/engine1999.o $(B)/engine1999c.o $(LIBNAME)
	$(CL) -o $@ $(B)/buildtest1.o $(LIBNAME) -lm

# the test of the console host runs ./engine1999c of the current folder (make check runs it in the top folder)
$(B)/contest1: $(B)/contest1.o engine1999c $(B)/engine1999.o
	$(CL) -o $@ $(B)/contest1.o

# -- the installed kit (make install) ---------------------------------------------------------
#
# What BUILD needs (engine1999.o, engine1999c.o, engine.lib) and the two programs, compiled for installing: portable (no -march=native, which would make
# the executables run only on CPUs like this one) and without the profiling hooks (-p) of the development build. They go to kit/, the development
# objects stay as they are. Everything is made with "make kit"; "make install" copies it (PREFIX=/usr/local by default, DESTDIR for packagers).

PREFIX?=/usr/local
BINDIR?=$(PREFIX)/bin
# where the games go (a package build uses $(PREFIX)/games, the Debian place for games)
GAMESBINDIR?=$(BINDIR)
LIBDIR=$(PREFIX)/lib/engine1999
SHAREDIR=$(PREFIX)/share/engine1999
DOCDIR=$(PREFIX)/share/doc/engine1999
MANDIR?=$(PREFIX)/share/man
# desktop integration (desktop/): the menu entries and the icons (SVG, the freedesktop.org icon theme "hicolor")
APPDIR?=$(PREFIX)/share/applications
ICONDIR?=$(PREFIX)/share/icons/hicolor/scalable/apps
KITOBJ=$(addprefix kit/,$(BASEMOD))

kit: kit/engine1999 kit/engine1999c kit/engine1999.o kit/engine1999c.o kit/engine.lib

# The demo games as programs of their own (roadmap item 60): each demo is turned into an executable with BUILD (window kind, its libraries
# inside), named engine1999-<game> so that nothing on the user's system clashes. Needs only the system linker, like BUILD itself.
GAMES=orchard orchard2 orchard3 climb climb2 madrun madrun2 river river2 rustinpeace glyphminer y2k y2k38 deqq bughunt deqq2 1987
GAMEEXE=$(addprefix kit/games/engine1999-,$(GAMES))
# text games: console executables (BUILD ..., CONSOLE: no window, no SDL2 needed to run them)
CONGAMES=wumpus
CONEXE=$(addprefix kit/games/engine1999-,$(CONGAMES))

games: $(GAMEEXE) $(CONEXE)

$(GAMEEXE): kit/games/engine1999-%: demos/%.bas $(wildcard demos/lib/*.lib) kit/engine1999c kit/engine1999.o kit/engine.lib
	@mkdir -p kit/games
	printf 'LOAD "demos/$*"\nBUILD "$@", WINDOW\nBYE\n' | ENGINE1999_HOME=$(CURDIR)/kit ./kit/engine1999c
	@test -x $@

$(CONEXE): kit/games/engine1999-%: demos/%.bas $(wildcard demos/lib/*.lib) kit/engine1999c kit/engine1999c.o kit/engine.lib
	@mkdir -p kit/games
	printf 'LOAD "demos/$*"\nBUILD "$@", CONSOLE\nBYE\n' | ENGINE1999_HOME=$(CURDIR)/kit ./kit/engine1999c
	@test -x $@

$(KITOBJ) kit/engine1999.o kit/engine1999c.o: kit/%.o: %.c
	@mkdir -p kit
	$(CCOMP) -c $(SDL_CFLAGS) $(INCFLAGS) $(CPPFLAGS) $(KITFLAGS) -MMD -MP -o $@ $<

-include $(wildcard kit/*.d)

kit/engine1999.o kit/engine1999c.o: $(B)/version.h

kit/engine.lib: $(KITOBJ)
	-rm -f kit/engine.lib
	ar q kit/engine.lib $(KITOBJ)

kit/engine1999: kit/engine1999.o kit/engine.lib
	$(CCOMP) $(KITFLAGS) $(LDFLAGS) -o $@ kit/engine1999.o kit/engine.lib $(SDL_LIBS) -lrt -lm

kit/engine1999c: kit/engine1999c.o kit/engine.lib
	$(CCOMP) $(KITFLAGS) $(LDFLAGS) -o $@ kit/engine1999c.o kit/engine.lib -lrt -lm

install: kit games $(B)/version.h
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(GAMESBINDIR) $(DESTDIR)$(LIBDIR)/lib $(DESTDIR)$(LIBDIR)/tools $(DESTDIR)$(LIBDIR)/worlds $(DESTDIR)$(SHAREDIR)/demos/lib $(DESTDIR)$(DOCDIR)/docs/images $(DESTDIR)$(DOCDIR)/docs/roadmap \
		$(DESTDIR)$(MANDIR)/man1 $(DESTDIR)$(MANDIR)/man6 $(DESTDIR)$(MANDIR)/man7 $(DESTDIR)$(APPDIR) $(DESTDIR)$(ICONDIR)
	install -m 755 kit/engine1999 kit/engine1999c $(DESTDIR)$(BINDIR)
	install -m 755 $(GAMEEXE) $(CONEXE) $(DESTDIR)$(GAMESBINDIR)
	install -m 644 kit/engine1999.o kit/engine1999c.o kit/engine.lib $(DESTDIR)$(LIBDIR)
	install -m 644 demos/*.bas demos/*.trk demos/*.json demos/README.md $(DESTDIR)$(SHAREDIR)/demos
	install -m 644 demos/*.world.json demos/*.mesh.json $(DESTDIR)$(LIBDIR)/worlds
	install -m 644 demos/lib/*.lib $(DESTDIR)$(SHAREDIR)/demos/lib
	install -m 644 demos/lib/*.lib $(DESTDIR)$(LIBDIR)/lib
	install -m 644 tools/*.bas $(DESTDIR)$(LIBDIR)/tools
	install -m 644 README.md LICENSE LICENSE-EXCEPTION $(DESTDIR)$(DOCDIR)
	install -m 644 docs/*.md docs/grammar.html $(DESTDIR)$(DOCDIR)/docs
	install -m 644 docs/roadmap/*.md $(DESTDIR)$(DOCDIR)/docs/roadmap
	install -m 644 docs/images/*.png $(DESTDIR)$(DOCDIR)/docs/images
	install -m 644 desktop/icons/*.svg $(DESTDIR)$(ICONDIR)
	for d in desktop/*.desktop; do sed -e 's|@BINDIR@|$(BINDIR)|' -e 's|@GAMESBINDIR@|$(GAMESBINDIR)|' $$d > $(DESTDIR)$(APPDIR)/$$(basename $$d); chmod 644 $(DESTDIR)$(APPDIR)/$$(basename $$d); done
	@v=$$(sed -n 's/.*ENGINE_VERSION *"\(.*\)".*/\1/p' $(B)/version.h); \
	for p in man/*.1; do sed "s/@VERSION@/$$v/" $$p > $(DESTDIR)$(MANDIR)/man1/$$(basename $$p); chmod 644 $(DESTDIR)$(MANDIR)/man1/$$(basename $$p); done; \
	for p in man/*.6; do sed "s/@VERSION@/$$v/" $$p > $(DESTDIR)$(MANDIR)/man6/$$(basename $$p); chmod 644 $(DESTDIR)$(MANDIR)/man6/$$(basename $$p); done; \
	for p in man/*.7; do sed "s/@VERSION@/$$v/" $$p > $(DESTDIR)$(MANDIR)/man7/$$(basename $$p); chmod 644 $(DESTDIR)$(MANDIR)/man7/$$(basename $$p); done
	@echo "installed in $(DESTDIR)$(PREFIX): engine1999, engine1999c, the games ($(addprefix engine1999-,$(GAMES) $(CONGAMES))), the BUILD kit in $(DESTDIR)$(LIBDIR), man pages (man engine1999), menu entries and icons"
	@if [ -z "$(DESTDIR)" ]; then \
		(update-desktop-database -q $(APPDIR) || true) 2>/dev/null; \
		(gtk-update-icon-cache -q -t -f $(PREFIX)/share/icons/hicolor || true) 2>/dev/null; \
	fi

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/engine1999 $(DESTDIR)$(BINDIR)/engine1999c $(addprefix $(DESTDIR)$(GAMESBINDIR)/engine1999-,$(GAMES) $(CONGAMES))
	rm -rf $(DESTDIR)$(LIBDIR) $(DESTDIR)$(SHAREDIR) $(DESTDIR)$(DOCDIR)
	for p in man/*.1; do rm -f $(DESTDIR)$(MANDIR)/man1/$$(basename $$p); done
	for p in man/*.6; do rm -f $(DESTDIR)$(MANDIR)/man6/$$(basename $$p); done
	for p in man/*.7; do rm -f $(DESTDIR)$(MANDIR)/man7/$$(basename $$p); done
	for p in desktop/*.desktop; do rm -f $(DESTDIR)$(APPDIR)/$$(basename $$p); done
	for p in desktop/icons/*.svg; do rm -f $(DESTDIR)$(ICONDIR)/$$(basename $$p); done

# the man pages (man/) must say what the programs do: options, reserved words (needs ./engine1999 and ./engine1999c)
man-check: engine1999 engine1999c
	sh scripts/mancheck.sh

# -- check and dist (packaging, roadmap item 66) ---------------------------------------------------------
# make check: all automated tests (the programs of CHECKTESTS, no display needed) and the man pages check; prints one line per test, the output of
# a failing one, and fails if any failed. Run it in the build directory.
CHECKTESTS=poltest1 vmtest1 repltest1 ansitest1 txttest1 asmtest1 synthtest1 iotest1 gfxtest1 buildtest1 contest1 keytest1 scrtest1 libtest1 uitest1 synhltest1 fonttest1 joytest1 w3dtest1 shottest1 fixtest1 avtest1 jsontest1 noisetest1 housetest1 worldtest1 m3dtest1 gltest1 m3dgltest1

# the scratch folder of the checks and the tarball targets (never /tmp, CLAUDE.md); normally a symlink to the owner's temp disk, made here if it is missing
$(shell [ -e tmp ] || mkdir -p tmp)

check: $(addprefix $(B)/,$(CHECKTESTS)) engine1999 engine1999c
	@export TMPDIR="$(CURDIR)/tmp"; fail=0; log=$$(mktemp -p tmp); trap 'rm "$$log"' EXIT INT TERM; \
	for t in $(CHECKTESTS); do \
		if $(B)/$$t > $$log 2>&1; then printf '%-12s ok\n' $$t; else printf '%-12s FAILED\n' $$t; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	done; \
	if sh scripts/mancheck.sh > $$log 2>&1; then printf '%-12s ok\n' man-check; else printf '%-12s FAILED\n' man-check; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh scripts/desktopcheck.sh > $$log 2>&1; then printf '%-12s ok\n' desktopcheck; else printf '%-12s FAILED\n' desktopcheck; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/deqqtest.sh > $$log 2>&1; then printf '%-12s ok\n' deqqtest; else printf '%-12s FAILED\n' deqqtest; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/deqq2test.sh > $$log 2>&1; then printf '%-12s ok\n' deqq2test; else printf '%-12s FAILED\n' deqq2test; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/game1987test.sh > $$log 2>&1; then printf '%-12s ok\n' game1987test; else printf '%-12s FAILED\n' game1987test; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/chunkstest.sh > $$log 2>&1; then printf '%-12s ok\n' chunkstest; else printf '%-12s FAILED\n' chunkstest; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/fusetest.sh > $$log 2>&1; then printf '%-12s ok\n' fusetest; else printf '%-12s FAILED\n' fusetest; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if perl tools/instref.pl --check > $$log 2>&1; then printf '%-12s ok\n' vmref-check; else printf '%-12s FAILED\n' vmref-check; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/levelstest.sh > $$log 2>&1; then printf '%-12s ok\n' levelstest; else printf '%-12s FAILED\n' levelstest; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/housegentest.sh > $$log 2>&1; then printf '%-12s ok\n' housegentest; else printf '%-12s FAILED\n' housegentest; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/house3dtest.sh > $$log 2>&1; then printf '%-12s ok\n' house3dtest; else printf '%-12s FAILED\n' house3dtest; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/worldtest.sh > $$log 2>&1; then printf '%-12s ok\n' worldtest; else printf '%-12s FAILED\n' worldtest; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/instedtest.sh > $$log 2>&1; then printf '%-12s ok\n' instedtest; else printf '%-12s FAILED\n' instedtest; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/w3dmaptest.sh > $$log 2>&1; then printf '%-12s ok\n' w3dmaptest; else printf '%-12s FAILED\n' w3dmaptest; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/showroomtest.sh > $$log 2>&1; then printf '%-12s ok\n' showroomtest; else printf '%-12s FAILED\n' showroomtest; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/mapedittest.sh > $$log 2>&1; then printf '%-12s ok\n' mapedittest; else printf '%-12s FAILED\n' mapedittest; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if sh tests/scripts/trackertest.sh > $$log 2>&1; then printf '%-12s ok\n' trackertest; else printf '%-12s FAILED\n' trackertest; tail -n 20 $$log; fail=$$((fail+1)); fi; \
	if [ $$fail -ne 0 ]; then echo "$$fail check(s) failed"; exit 1; fi; echo "all checks passed"

# make hosttest: the window host's sound path with Xvfb, XTest typing (tests/manual/xtype.c) and SDL's disk audio driver (hosttest.sh); skipped if the X tools are missing.
# Not part of "make check" (needs an X server program).
# make flicktest: the window host's layer flip (stale pictures of a double buffer) with Xvfb, ffmpeg and XTest typing (flicktest.sh); skipped if the tools are missing.
flicktest: engine1999
	sh tests/scripts/flicktest.sh

# make cap3dtest: the capture of a program that flips two layers under a 3D picture (cap3dtest.sh); skipped if the tools are missing.
cap3dtest: engine1999
	sh tests/scripts/cap3dtest.sh

# make scripttest: the window host's scripted input (--script=FILE) and the PNG output of SCREENSHOT with Xvfb (scripttest.sh); skipped if Xvfb is missing.
scripttest: engine1999
	sh tests/scripts/scripttest.sh

hosttest: engine1999 $(B)/gl3dtest1
	sh tests/scripts/hosttest.sh
	sh tests/scripts/gl3dtest.sh
	sh tests/scripts/m3dglhost.sh
	sh tests/scripts/m3dtexhost.sh
	sh tests/scripts/fps30host.sh

# make dist: engine1999-<version>.tar.gz with the files git tracks (but not the owner's backup and scratch folders) and the generated version.h,
# so that the archive builds without git (tagtoverstr.sh keeps an existing version.h). Needs a git checkout; read-only git only.
dist: $(B)/version.h
	@v=$$(sed -n 's/.*ENGINE_VERSION *"v\{0,1\}\([^"]*\)".*/\1/p' $(B)/version.h); d=engine1999-$$v; \
	list=$$(mktemp -p tmp); trap 'rm "$$list"' EXIT INT TERM; (git ls-files | grep -v '^backups/\|^residue/'; echo $(B)/version.h) > $$list; \
	tar --transform "s,^,$$d/," -czf $$d.tar.gz -T $$list && echo "made $$d.tar.gz"

# make orig: engine1999_<version>.orig.tar.gz, the upstream tarball of a Debian source package in the quilt format (debian/source/format): the
# same files as "make dist" but without debian/, in the directory engine1999-<version>/; put it next to the source directory and build with
# dpkg-buildpackage. The version is the one of the newest git tag (a version after a tag, like 0.6.19-3-g1a2b3c4, becomes 0.6.19+3.g1a2b3c4);
# ORIGVER=x.y.z overrides it (it must match debian/changelog). Release: tag the commit, make orig, dpkg-buildpackage -S.
orig: $(B)/version.h
	@v=$(ORIGVER); [ -n "$$v" ] || v=$$(sed -n 's/.*ENGINE_VERSION *"v\{0,1\}\([^"]*\)".*/\1/p' $(B)/version.h | sed 's/-\([0-9][0-9]*\)-g\([0-9a-f][0-9a-f]*\)$$/+\1.g\2/'); \
	d=engine1999-$$v; list=$$(mktemp -p tmp); trap 'rm "$$list"' EXIT INT TERM; (git ls-files | grep -v '^backups/\|^residue/\|^debian/'; echo $(B)/version.h) > $$list; \
	tar --transform "s,^,$$d/," -czf engine1999_$$v.orig.tar.gz -T $$list && echo "made engine1999_$$v.orig.tar.gz"

# make clean: everything the build made (objects, programs, the library, the kit/ folder); keeps build/version.h (it cannot be made without git)
clean:
	rm -f $(B)/*.o $(B)/*.d $(LIBNAME) $(PROGS) $(B)/buildtest1.* gmon.out
	rm -rf kit

# make distclean: clean, and the settings of ./configure
distclean: clean
	rm -f config.mk
