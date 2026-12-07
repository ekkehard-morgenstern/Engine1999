1 ' License: free for everybody to use, copy, change and build into executables (BUILD).
2 ' An executable made with BUILD contains the Engine1999 runtime: the Engine1999 Runtime Exception
3 ' (file LICENSE-EXCEPTION of Engine1999) applies if the runtime is unmodified and its notice stays
4 ' in the executable (it shows with the command line option --engine1999-about).
5 DIM PR(240), PG(240), PB(240), HR(15), HG(15), HB(15), PKIND$(18), PSIZE(18), PKEEP$(18), PPIX$(18), IDX(2304), CNT(240), FIRST(240), SEL(240), KEEP(32), MP(240)
6 GOTO 9000
10 ' INDOORPICS - makes the DATA lines of the indoor pictures of demos/1987.bas (section 70000: wallpapers and paintings) from the owner's generated
20 ' designs (residue/indoor-designs.zip, unpacked into the current folder): crops the tiles of the sheets, scales them to 32 x 32 (wallpaper) / 48 x 48
30 ' (paintings), matches every pixel to the palette of demos/lib/w3dkit.lib (15 hues x 16 shades) and keeps the 32 most used entries of each picture.
40 ' Needs ImageMagick (convert). Writes data.txt (the lines without line numbers) and prev.ppm (a preview) into the current folder.
50 ' Run it in the folder of the unpacked PNG files:   engine1999c --allow=all /path/to/tools/indoorpics.bas /path/to/demos/lib/w3dkit.lib
60 ' (It replaces tools/indoorpics.py: the project needs no Python. A one-off tool: nothing else runs it.)
1000 ' ---- the nearest colour: weighted squared distance, the first of equally near ones wins
1100 FUNC NEAR240(R,G,B)
1110 LOCAL I, D, BD, BEST
1120 BD=1E18: BEST=0
1130 FOR I=0 TO 239
1140 D=(PR(I)-R)*(PR(I)-R)*0.9+(PG(I)-G)*(PG(I)-G)*1.2+(PB(I)-B)*(PB(I)-B)*0.6
1150 IF D < BD THEN BD=D: BEST=I
1160 NEXT I
1170 RETURN BEST
1180 END FUNC
1200 ' the same among the NK palette entries KEEP(0 .. NK-1): the position in KEEP
1210 FUNC NEARKEEP(R,G,B,NK)
1220 LOCAL J, I, D, BD, BEST
1230 BD=1E18: BEST=0
1240 FOR J=0 TO NK-1
1250 I=KEEP(J)
1260 D=(PR(I)-R)*(PR(I)-R)*0.9+(PG(I)-G)*(PG(I)-G)*1.2+(PB(I)-B)*(PB(I)-B)*0.6
1270 IF D < BD THEN BD=D: BEST=J
1280 NEXT J
1290 RETURN BEST
1300 END FUNC
2000 ' ---- the palette: the 15 hues are the first 45 numbers of the DATA lines of the library, 16 shades each
2010 T$=READFILE$(ARG$(1)): N=0
2020 FOR I=1 TO SEGMENTS(T$,CHR$(10))
2030 L$=SEGMENT$(T$,I,CHR$(10))
2040 IF N < 45 THEN IF REMATCH(L$,"^[0-9]+ DATA [0-9, ]+$") THEN GOSUB 2100
2050 NEXT I
2060 IF N <> 45 THEN PRINT "indoorpics: no 15 hues in "; ARG$(1): BYE 1
2070 FOR H=0 TO 14
2080 FOR S=0 TO 15
2090 F=0.06+0.94*S/15
2092 PR(H*16+S)=INT(HR(H)*F): PG(H*16+S)=INT(HG(H)*F): PB(H*16+S)=INT(HB(H)*F)
2094 NEXT S
2096 NEXT H
2098 GOTO 3000
2100 ' the numbers of one "NNN DATA a,b,c,..." line
2110 L$=MID$(L$,INSTR(L$," DATA ")+6)
2120 FOR K=1 TO SEGMENTS(L$,",")
2130 V$=TRIM$(SEGMENT$(L$,K,","))
2140 IF V$ <> "" THEN IF N < 45 THEN HK=N\3: CC=N MOD 3: V=VAL(V$): GOSUB 2200
2150 NEXT K
2160 RETURN
2200 IF CC=0 THEN HR(HK)=V
2210 IF CC=1 THEN HG(HK)=V
2220 IF CC=2 THEN HB(HK)=V
2230 N=N+1
2240 RETURN
3000 ' ---- the pictures (kind, sheet name, column, row, size): column / row count the tiles of the 3 x 2 sheets
3010 DATA "wall","Mid-Century_Wallpaper_Sample_Board",1,0,32,"wall","Mid-Century_Wallpaper_Sample_Board",2,0,32
3020 DATA "wall","Mid-Century_Wallpaper_Sample_Board",0,1,32,"wall","Mid-Century_Wallpaper_Sample_Board",1,1,32
3030 DATA "wall","Mid-Century_Wallpaper_Sample_Board",2,1,32
3040 DATA "wall","Luxurious_Gold-Accented_Wallpaper_Moodboard",1,0,32,"wall","Luxurious_Gold-Accented_Wallpaper_Moodboard",0,1,32
3050 DATA "wall","Luxurious_Gold-Accented_Wallpaper_Moodboard",2,1,32
3060 DATA "art","Six_Impressionist_Scenes_in_Gold_Frames",0,0,48,"art","Six_Impressionist_Scenes_in_Gold_Frames",1,0,48
3070 DATA "art","Six_Impressionist_Scenes_in_Gold_Frames",2,0,48,"art","Six_Impressionist_Scenes_in_Gold_Frames",0,1,48
3080 DATA "art","Six_Impressionist_Scenes_in_Gold_Frames",1,1,48,"art","Six_Impressionist_Scenes_in_Gold_Frames",2,1,48
3090 DATA "art","Gallery_Wall_of_Timeless_Paintings",0,0,48,"art","Gallery_Wall_of_Timeless_Paintings",1,0,48
3100 DATA "art","Gallery_Wall_of_Timeless_Paintings",0,1,48,"art","Gallery_Wall_of_Timeless_Paintings",1,1,48
3200 LS$=READFILE$("sh:ls"): NP=18
3220 FOR K=0 TO NP-1
3230 READ KIND$, NAME$, C, R, SZ
3240 GOSUB 4000
3250 GOSUB 5000
3260 NEXT K
3270 GOTO 6000
4000 ' the sheet file of NAME$: a .png that is not a small_ copy and whose name, blanks as underscores, starts with NAME$
4010 F$=""
4020 FOR I=1 TO SEGMENTS(LS$,CHR$(10))
4030 G$=SEGMENT$(LS$,I,CHR$(10))
4040 IF RIGHT$(G$,4)=".png" THEN IF LEFT$(G$,6) <> "small_" THEN IF LEFT$(REPLACE$(G$," ","_"),LEN(NAME$))=NAME$ THEN IF F$="" THEN F$=G$
4050 NEXT I
4060 IF F$="" THEN PRINT "indoorpics: no sheet "; NAME$: BYE 1
4070 ' the tile: cropped, scaled with Lanczos, a little more colour, as a binary PPM on standard output
4080 X0=4+C*515+14: Y0=4+R*516+14
4090 CMD$="sh:convert '"+F$+"' -crop 472x472+"+STR$(X0)+"+"+STR$(Y0)+" +repage -filter Lanczos -resize "+STR$(SZ)+"x"+STR$(SZ)+"! -modulate 100,115 -depth 8 ppm:-"
4100 D$=READFILE$(CMD$)
4110 P=INSTR(D$,CHR$(10)): P=INSTR(P+1,D$,CHR$(10)): P=INSTR(P+1,D$,CHR$(10))
4120 IF LEFT$(D$,2) <> "P6" OR P=0 THEN PRINT "indoorpics: convert gave no PPM for "; F$: BYE 1
4130 RETURN
5000 ' the pixels to palette indices, the 32 most used, every pixel to the nearest of those
5010 NPIX=SZ*SZ
5020 FOR I=0 TO 239: CNT(I)=0: FIRST(I)=0: SEL(I)=0: NEXT I
5030 NSEEN=0
5040 FOR I=0 TO NPIX-1
5050 Q=P+1+3*I
5060 IDX(I)=FN NEAR240(ASC(MID$(D$,Q,1)),ASC(MID$(D$,Q+1,1)),ASC(MID$(D$,Q+2,1)))
5070 J=IDX(I)
5080 IF CNT(J)=0 THEN NSEEN=NSEEN+1: FIRST(J)=NSEEN
5090 CNT(J)=CNT(J)+1
5100 NEXT I
5110 ' the most common first, equal counts in the order they were first seen (stable, like Python's Counter.most_common); then in palette order
5120 NK=0
5130 FOR PICK=1 TO 32
5140 BJ=-1
5150 FOR J=0 TO 239
5160 IF CNT(J) > 0 AND SEL(J)=0 THEN GOSUB 5300
5170 NEXT J
5180 IF BJ >= 0 THEN SEL(BJ)=1
5190 NEXT PICK
5200 FOR J=0 TO 239
5210 IF SEL(J) THEN KEEP(NK)=J: NK=NK+1
5220 NEXT J
5230 FOR J=0 TO 239
5240 IF CNT(J) > 0 THEN MP(J)=FN NEARKEEP(PR(J),PG(J),PB(J),NK)
5250 NEXT J
5260 PKIND$(K)=KIND$: PSIZE(K)=SZ: PKEEP$(K)="": PPIX$(K)=""
5270 FOR J=0 TO NK-1: PKEEP$(K)=PKEEP$(K)+CHR$(KEEP(J)): NEXT J
5280 FOR I=0 TO NPIX-1: PPIX$(K)=PPIX$(K)+CHR$(MP(IDX(I))): NEXT I
5290 RETURN
5300 IF BJ < 0 THEN BJ=J: RETURN
5310 IF CNT(J) > CNT(BJ) THEN BJ=J: RETURN
5320 IF CNT(J)=CNT(BJ) THEN IF FIRST(J) < FIRST(BJ) THEN BJ=J
5330 RETURN
6000 ' ---- the DATA lines: DATA n, then per picture a header line and one line per row
6010 WRITEFILE "data.txt", "DATA "+STR$(NP)+CHR$(10)
6020 TOTAL=LEN("DATA "+STR$(NP)): NL=1
6030 FOR K=0 TO NP-1
6040 HD$=""
6050 FOR J=1 TO LEN(PKEEP$(K))
6060 V=ASC(MID$(PKEEP$(K),J,1))
6070 HD$=HD$+CHR$(65+V\16)+CHR$(65+V MOD 16)
6080 NEXT J
6090 LN$="DATA "+CHR$(34)+PKIND$(K)+CHR$(34)+","+STR$(PSIZE(K))+","+STR$(LEN(PKEEP$(K)))+","+CHR$(34)+HD$+CHR$(34)
6100 WRITEFILE "data.txt", LN$+CHR$(10), 1: NL=NL+1: TOTAL=TOTAL+LEN(LN$)
6110 FOR Y=0 TO PSIZE(K)-1
6120 RW$=""
6130 FOR X=0 TO PSIZE(K)-1
6140 RW$=RW$+CHR$(48+ASC(MID$(PPIX$(K),Y*PSIZE(K)+X+1,1)))
6150 NEXT X
6160 LN$="DATA "+CHR$(34)+RW$+CHR$(34)
6170 WRITEFILE "data.txt", LN$+CHR$(10), 1: NL=NL+1: TOTAL=TOTAL+LEN(LN$)
6180 NEXT Y
6190 NEXT K
6200 PRINT NL;" ";TOTAL
6300 ' ---- the preview: the pictures side by side on white, 6 per row, 100 x 100 each, as a binary PPM
6310 WRITEFILE "prev.ppm", "P6 600 300 255"+CHR$(10)
6320 FOR Y=0 TO 299
6330 RW$=""
6340 FOR X=0 TO 599
6350 R=255: G=255: B=255
6360 K=(Y\100)*6+X\100
6370 IF K < NP THEN GOSUB 6500
6380 RW$=RW$+CHR$(R)+CHR$(G)+CHR$(B)
6390 NEXT X
6400 WRITEFILE "prev.ppm", RW$, 1
6410 NEXT Y
6420 BYE 0
6500 LX=X MOD 100: LY=Y MOD 100
6510 IF LX < PSIZE(K) THEN IF LY < PSIZE(K) THEN GOSUB 6600
6520 RETURN
6600 V=ASC(MID$(PKEEP$(K),ASC(MID$(PPIX$(K),LY*PSIZE(K)+LX+1,1))+1,1))
6610 R=PR(V): G=PG(V): B=PB(V)
6620 RETURN
9000 IF ARGC < 1 THEN PRINT "usage: engine1999c --allow=all indoorpics.bas W3DKIT.LIB   (in the folder of the unpacked PNG sheets)": BYE 2
9010 GOTO 2000
