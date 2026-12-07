1 ' License: free for everybody to use, copy, change and build into executables (BUILD).
2 ' An executable made with BUILD contains the Engine1999 runtime: the Engine1999 Runtime Exception
3 ' (file LICENSE-EXCEPTION of Engine1999) applies if the runtime is unmodified and its notice stays
4 ' in the executable (it shows with the command line option --engine1999-about).
10 ' JSONCHECK - checks the file ARG$(1), written by GFX DUMP, for the shape tests/scripts/scripttest.sh expects: valid JSON (the Engine's own
20 ' reader parses it), 5 layers, and 256 palette entries in the first one. Run: engine1999c --allow=all jsoncheck.bas dump.json
30 ' Exit status 0 = fine, 1 = the file is not that, 2 = no file name. (This replaces a python3 one-liner: the project needs no Python.)
40 IF ARGC < 1 THEN PRINT "usage: jsoncheck.bas FILE.json": BYE 2
50 JSON LOAD ARG$(1)
60 JSON COUNT "layers", L$
70 JSON COUNT "layers.0.palette", P$
80 IF VAL(L$) <> 5 THEN PRINT "jsoncheck: "; VAL(L$); " layers instead of 5": BYE 1
90 IF VAL(P$) <> 256 THEN PRINT "jsoncheck: "; VAL(P$); " palette entries in layer 0 instead of 256": BYE 1
100 BYE 0
