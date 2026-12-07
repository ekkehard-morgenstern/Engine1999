#!./engine1999c --allow=read,write
1 ' License: free for everybody to use, copy, change and build into executables (BUILD).
2 ' An executable made with BUILD contains the Engine1999 runtime: the Engine1999 Runtime Exception
3 ' (file LICENSE-EXCEPTION of Engine1999) applies if the runtime is unmodified and its notice stays
4 ' in the executable (it shows with the command line option --engine1999-about).
5 DIM NTB(DYNAMIC), ERB(DYNAMIC), EDV(DYNAMIC), SN(7000), SF(7000), ST$(7000), SC$(7000), FS(3), FE(3), CLX(7000)
6 DIM PN$(1500), PP$(1500), PI0(1500), PI1(1500), PFI(1500), VN$(300), VS$(300), AV$(100), CS$(100), TAG$(3), FPATH$(3)
7 DIM EM$(300), ED$(300), ERA$(100), ERD$(100), EPS$(1000), EPT(1000), EDO(300), EDL(300), ECI(300)
8 DIM USE$(256), MT$(20), ML(20), MA$(20), MH$(20), MLO(20), MHI(20), HMH(40), HMS(40), HMW$(40), HUR(15), HUG(15), HUB(15), HUN$(15)
9 DIM PAA(256), PAR(256), PAG(256), PAB(256), FKEY(256), FUSED$(256), OL$(700), DL$(3000), NL2$(3000), PB$(500), FLL$(300), FLN$(300), FSORT$(300)
11 GOTO 9000
10 ' PALETTE1987 - the tables of the 3D palette of demos/1987.bas (layers 0 and 3) in docs/1987.md, between the lines <!-- PALETTE-BEGIN -->
20 ' and <!-- PALETTE-END -->: every entry with its ARGB value and what uses it (owner, 2026-12-03: "keep them current while working on the game").
30 '
40 '   tools/palette1987.bas            rewrites the tables in docs/1987.md          (run it from the top folder: the shebang names ./engine1999c)
50 '   tools/palette1987.bas --check    exit status 1 when the tables are not current
60 '   tools/palette1987.bas [--check] OTHER.md    the same for another copy of the document
70 '
80 ' How the usage is found: every FN CC(h,s) of the game and FN W3K_C(h,s) of the libraries it runs (w3dkit: only the procedures the game calls,
90 ' banner3d) is evaluated over all values its arguments can take: FN RN(m) / FN W3K_R(m) are 0 .. m-1, the loop variables of FOR loops with
100 ' known bounds, simple assignments (V=expression) in the same procedure, and the parameters of a procedure from the calls with plain numbers.
110 ' What cannot be evaluated is listed in the MANUAL data (line 7100 ff.); the tool fails loudly when a new call cannot be resolved. Added to
120 ' that: the palettes of the indoor pictures (DATA at INDOORDATA), the engine's house colours (house_mats() in m3d.c, copied into the HOUSEMATS
130 ' data at line 7200 ff.), the veil, the pane tint. (Ported from tools/palette1987.py, 2026-12-07: the project needs no Python. The expressions
140 ' are evaluated with EVAL; the sets of values are strings "a,b,c". RESUME cannot go back into a FUNC / PROC, so everything that calls EVAL
150 ' is a GOSUB subroutine with global variables, named by prefix: E = the evaluator, PE = environment of a procedure, CS = call sites, CO = collect.)
1000 ' ---- helpers (FUNC / PROC: nothing in here calls EVAL)
1100 FUNC WORDCH(C$)
1110 LOCAL A
1120 IF C$="" THEN RETURN 0
1130 A=ASC(C$)
1140 RETURN (A>=48 AND A<=57) OR (A>=65 AND A<=90) OR (A>=97 AND A<=122) OR A=95
1150 END FUNC
1200 ' a list of integers "3,1,2,3" -> sorted without duplicates "1,2,3"
1210 FUNC SETNORM$(S$)
1220 LOCAL N, I, R$
1230 IF S$="" THEN RETURN ""
1240 N=SEGMENTS(S$,",")
1250 IF N=1 THEN RETURN S$
1260 FOR I=1 TO N: NTB(I-1)=VAL(SEGMENT$(S$,I,",")): NEXT I
1270 SORT NTB(),0,0,N-1
1280 R$=STR$(NTB(0))
1290 FOR I=1 TO N-1
1300 IF NTB(I)<>NTB(I-1) THEN R$=R$+","+STR$(NTB(I))
1310 NEXT I
1320 RETURN R$
1330 END FUNC
1340 FUNC SETUNION$(A$,B$)
1350 IF A$="" THEN RETURN B$
1360 IF B$="" THEN RETURN A$
1370 RETURN FN SETNORM$(A$+","+B$)
1380 END FUNC
1390 FUNC SETCNT(S$)
1400 IF S$="" THEN RETURN 0
1410 RETURN SEGMENTS(S$,",")
1420 END FUNC
1430 FUNC SETMIN(S$)
1440 RETURN VAL(SEGMENT$(S$,1,","))
1450 END FUNC
1460 FUNC SETMAX(S$)
1470 RETURN VAL(SEGMENT$(S$,SEGMENTS(S$,","),","))
1480 END FUNC
1490 ' LO, LO+ST, ... up to HI (inclusive); "" when LO > HI
1500 FUNC SETRANGE$(LO,HI,ST)
1510 LOCAL V, R$
1520 IF LO>HI THEN RETURN ""
1530 IF (HI-LO)/ST > 20000 THEN PRINT #9,"palette1987: a loop range of more than 20000 values": BYE 3
1540 R$=STR$(LO): V=LO+ST
1550 WHILE V<=HI: R$=R$+","+STR$(V): V=V+ST: WEND
1560 RETURN R$
1570 END FUNC
1575 FUNC SETFIRST$(S$,N)
1576 LOCAL I, R$
1577 R$=""
1578 FOR I=1 TO N
1579 IF I<=SEGMENTS(S$,",") THEN IF I>1 THEN R$=R$+","
1580 IF I<=SEGMENTS(S$,",") THEN R$=R$+SEGMENT$(S$,I,",")
1581 NEXT I
1582 RETURN R$
1583 END FUNC
1600 ' the environment of a procedure: names VN$(i) with their sets VS$(i), NVN of them
1610 FUNC ENVFIND(N$)
1620 LOCAL I
1630 FOR I=0 TO NVN-1
1640 IF VN$(I)=N$ THEN RETURN I
1650 NEXT I
1660 RETURN -1
1670 END FUNC
1680 PROC ENVUNION(N$,S$)
1690 LOCAL I
1700 I=FN ENVFIND(N$)
1710 IF I<0 THEN I=NVN: NVN=NVN+1: VN$(I)=N$: VS$(I)=S$: RETURN
1720 VS$(I)=FN SETUNION$(VS$(I),S$)
1730 END PROC
1800 ' the statement part of a line, without a comment; the contents of strings become "_"
1810 FUNC CODEOF$(T$)
1820 LOCAL C$, I, Q, CH$
1830 IF REMATCH(T$,"^[[:space:]]*'") THEN RETURN ""
1840 IF REMATCH(T$,"^[[:space:]]*REM\b") THEN RETURN ""
1850 IF INSTR(T$,CHR$(34))=0 AND INSTR(T$,"'")=0 THEN RETURN T$
1860 Q=0: C$=""
1870 FOR I=1 TO LEN(T$)
1880 CH$=MID$(T$,I,1)
1890 IF CH$=CHR$(34) THEN Q=NOT Q: C$=C$+CH$: ITERATE
1900 IF Q THEN C$=C$+"_": ITERATE
1910 IF CH$="'" THEN EXIT
1920 C$=C$+CH$
1930 NEXT I
1940 RETURN C$
1950 END FUNC
2000 ' the arguments in A$ (up to the commas outside of parentheses, blanks around them removed) into AV$(0 .. NAV-1)
2010 PROC SPLITARGS(A$)
2020 LOCAL D, I, CUR$, CH$
2030 NAV=0: D=0: CUR$=""
2040 FOR I=1 TO LEN(A$)
2050 CH$=MID$(A$,I,1)
2060 IF CH$="," AND D=0 THEN AV$(NAV)=TRIM$(CUR$): NAV=NAV+1: CUR$="": ITERATE
2070 IF CH$="(" THEN D=D+1
2080 IF CH$=")" THEN D=D-1
2090 CUR$=CUR$+CH$
2100 NEXT I
2110 AV$(NAV)=TRIM$(CUR$): NAV=NAV+1
2120 END PROC
2200 ' the text of the arguments of a call: from I (the character behind the "(") up to the matching ")" (that one not included)
2210 FUNC ARGTEXT$(T$,I)
2220 LOCAL D, J, CH$
2230 D=1: J=I
2240 WHILE D<>0 AND J<=LEN(T$)
2250 CH$=MID$(T$,J,1)
2260 IF CH$="(" THEN D=D+1
2270 IF CH$=")" THEN D=D-1
2280 J=J+1
2290 WEND
2300 RETURN MID$(T$,I,J-1-I)
2310 END FUNC
2400 FUNC HX2$(V)
2410 LOCAL H$
2420 H$=HEX$(V)
2430 IF LEN(H$)<2 THEN H$="0"+H$
2440 RETURN H$
2450 END FUNC
3000 ' ---- EVALSET: the set of values of the expression XE$ in the environment VN$ / VS$ (evaluate() of the Python version).
3010 ' Result XR$: "a,b,c" (sorted), "" for the empty set, "?" when it cannot be evaluated (an unknown name, a function, a string, a lone "=", an error).
3020 ' LV = 0; the RN arguments call this routine again with LV = 1 (they hold no RN themselves: innermost first).
3030 XR$="?": EX$=XE$
3040 EX$=REPLACE$(REPLACE$(EX$,"FN W3K_R(","RN("),"FN RN(","RN(")
3050 IF INSTR(EX$,"FN ")>0 OR INSTR(EX$,CHR$(34))>0 OR INSTR(EX$,"^")>0 THEN RETURN
3060 IF TRIM$(EX$)="" THEN RETURN
3070 ' a lone "=" was a syntax error in the Python version's eval (only <=, >= and <> are comparisons there): refuse it too
3080 EP=INSTR(EX$,"=")
3090 WHILE EP>0
3100 IF EP=1 THEN RETURN
3110 IF MID$(EX$,EP-1,1)<>"<" AND MID$(EX$,EP-1,1)<>">" THEN RETURN
3120 EP=INSTR(EP+1,EX$,"=")
3130 WEND
3140 IF LV>0 THEN GOTO 3400
3200 ' level 0: RN(m) with plain contents (innermost first) becomes the placeholder ZZRNk; the names of the arguments count as names of the expression
3210 EF0$=EX$: EX0$=EX$: ENR=0: ES=1
3220 WHILE ES>0
3230 EP=INSTR(ES,EX0$,"RN(")
3240 IF EP=0 THEN EXIT
3250 IF EP>1 THEN IF FN WORDCH(MID$(EX0$,EP-1,1)) THEN ES=EP+1: ITERATE
3260 EQ=INSTR(EP+3,EX0$,")")
3270 IF EQ=0 THEN EXIT
3280 ES$=MID$(EX0$,EP+3,EQ-EP-3)
3290 IF INSTR(ES$,"(")>0 THEN ES=EP+1: ITERATE
3300 ERA$(ENR)=ES$
3310 EX0$=LEFT$(EX0$,EP-1)+"ZZRN"+STR$(ENR)+MID$(EX0$,EQ+1)
3320 ENR=ENR+1: ES=1
3330 WEND
3340 IF INSTR(EX0$,"RN(")>0 THEN RETURN
3350 FOR ERQ=0 TO ENR-1
3360 XE$=ERA$(ERQ): LV=1: GOSUB 3000: LV=0
3370 IF XR$="?" THEN RETURN
3380 ' the values of RN(m) are 0 .. max(1,m)-1 for every m of the set
3390 ERD$(ERQ)=""
3392 IF XR$<>"" THEN EV=FN SETMAX(XR$): IF EV<1 THEN EV=1
3394 IF XR$<>"" THEN IF EV>65536 THEN XR$="?": RETURN
3396 IF XR$<>"" THEN ERD$(ERQ)=FN SETRANGE$(0,EV-1,1)
3398 NEXT ERQ
3399 EX$=EX0$: EF$=EF0$: EPS=ENR: GOTO 3410
3400 EF$=EX$: EPS=0
3410 IF INSTR(EX$,"RN(")>0 AND LV>0 THEN RETURN
3420 ' the names: identifiers of EF$ that are not functions or operators
3430 EN=0: EI=1: EL=LEN(EF$)
3440 WHILE EI<=EL
3450 IF FN WORDCH(MID$(EF$,EI,1))=0 THEN EI=EI+1: ITERATE
3460 EJ=EI
3470 WHILE EJ<=EL AND FN WORDCH(MID$(EF$,EJ,1)): EJ=EJ+1: WEND
3480 ET$=MID$(EF$,EI,EJ-EI): EI=EJ
3490 IF REMATCH(ET$,"^[A-Z][A-Z0-9_]*$")=0 THEN ITERATE
3500 IF ET$="RN" OR ET$="INT" OR ET$="MIN" OR ET$="MAX" OR ET$="ABS" OR ET$="MOD" OR ET$="AND" THEN ITERATE
3510 EK=0: WHILE EK<EN AND EM$(EK)<>ET$: EK=EK+1: WEND
3520 IF EK=EN THEN EM$(EN)=ET$: EN=EN+1
3530 WEND
3540 ' the domains: the sets of the environment; the placeholders get those of the RN arguments
3550 FOR EK=0 TO EN-1
3560 EJ=FN ENVFIND(EM$(EK))
3570 IF EJ<0 THEN RETURN
3580 ED$(EK)=VS$(EJ)
3590 NEXT EK
3600 FOR EK=0 TO EPS-1: EM$(EN+EK)="ZZRN"+STR$(EK): ED$(EN+EK)=ERD$(EK): NEXT EK
3610 ETOT=EN+EPS
3620 ESP=1
3630 FOR EK=0 TO ETOT-1
3640 EJ=FN SETCNT(ED$(EK)): IF EJ<1 THEN EJ=1
3650 ESP=ESP*EJ
3660 NEXT EK
3670 IF ESP>65536 THEN RETURN
3680 ' one empty domain: no combination, the empty set
3690 FOR EK=0 TO ETOT-1
3700 IF ED$(EK)="" THEN XR$="": RETURN
3710 NEXT EK
3720 ETO=0
3730 FOR EK=0 TO ETOT-1
3740 EDO(EK)=ETO: EDL(EK)=FN SETCNT(ED$(EK))
3750 IF ETO+EDL(EK)>70000 THEN RETURN
3760 FOR EQ=1 TO EDL(EK): EDV(ETO)=VAL(SEGMENT$(ED$(EK),EQ,",")): ETO=ETO+1: NEXT EQ
3770 NEXT EK
3780 ' the text in pieces: plain text and then the index of the name that follows it
3790 ENP=0: EI=1: EL=LEN(EX$): ECUR$=""
3800 WHILE EI<=EL
3810 IF FN WORDCH(MID$(EX$,EI,1))=0 THEN ECUR$=ECUR$+MID$(EX$,EI,1): EI=EI+1: ITERATE
3820 EJ=EI
3830 WHILE EJ<=EL AND FN WORDCH(MID$(EX$,EJ,1)): EJ=EJ+1: WEND
3840 ET$=MID$(EX$,EI,EJ-EI): EI=EJ
3850 EQ=-1
3860 FOR EK=0 TO ETOT-1
3870 IF EM$(EK)=ET$ THEN EQ=EK
3880 NEXT EK
3890 IF EQ<0 THEN ECUR$=ECUR$+ET$: ITERATE
3900 EPS$(ENP)=ECUR$: EPT(ENP)=EQ: ENP=ENP+1: ECUR$=""
3910 WEND
3920 EPS$(ENP)=ECUR$: EPT(ENP)=-1: ENP=ENP+1
3930 ' all combinations (an odometer over the domains), every one evaluated by EVAL
3940 FOR EK=0 TO ETOT-1: ECI(EK)=0: NEXT EK
3950 ENR2=0: EDONE=0
3960 WHILE EDONE=0
3970 ES$=""
3980 FOR EK=0 TO ENP-1
3990 ES$=ES$+EPS$(EK)
4000 IF EPT(EK)>=0 THEN ES$=ES$+"("+STR$(EDV(EDO(EPT(EK))+ECI(EPT(EK))))+")"
4010 NEXT EK
4020 EVF=0: EVARM=-1: EV=EVAL(ES$): EVARM=0
4030 IF EVF THEN XR$="?": RETURN
4040 ERB(ENR2)=INT(EV): ENR2=ENR2+1
4050 EK=ETOT-1: ECARRY=-1
4060 WHILE ECARRY AND EK>=0
4070 ECI(EK)=ECI(EK)+1
4080 IF ECI(EK)<EDL(EK) THEN ECARRY=0 ELSE ECI(EK)=0: EK=EK-1
4090 WEND
4100 IF ECARRY THEN EDONE=-1
4110 WEND
4120 SORT ERB(),0,0,ENR2-1
4130 XR$=STR$(ERB(0))
4140 FOR EK=1 TO ENR2-1
4150 IF ERB(EK)<>ERB(EK-1) THEN XR$=XR$+","+STR$(ERB(EK))
4160 NEXT EK
4170 RETURN
4500 ' ---- the call sites of a procedure: CSN = the number of arguments of the first call found (-1: no call), CS$(k) = the set of the k-th argument
4510 ' over all calls (or "?"). In: CSNAME$. The environment must be empty (NVN=0): the arguments are evaluated with no variables.
4520 CSN=-1
4530 CSPAT$="CALL "+CSNAME$+"("
4540 FOR CSJ=0 TO NCL-1
4550 CSI=CLX(CSJ): CSC$=SC$(CSI): CSP=1
4560 WHILE CSP>0
4570 CSP=INSTR(CSP,CSC$,CSPAT$)
4580 IF CSP=0 THEN EXIT
4590 CSP=CSP+LEN(CSPAT$)
4600 CSA$=FN ARGTEXT$(CSC$,CSP)
4610 CALL SPLITARGS(CSA$)
4620 IF CSN<0 THEN CSN=NAV: FOR CSK=0 TO NAV-1: CS$(CSK)="": NEXT CSK
4630 CSNA=NAV
4640 FOR CSK=0 TO CSNA-1
4650 XE$=AV$(CSK): LV=0: GOSUB 3000
4660 IF CSK<CSN THEN IF XR$="?" OR CS$(CSK)="?" THEN CS$(CSK)="?" ELSE CS$(CSK)=FN SETUNION$(CS$(CSK),XR$)
4670 NEXT CSK
4680 WEND
4690 NEXT CSJ
4700 RETURN
4800 ' ---- the environment of the procedure PEI (Python: proc_env): the parameters from the call sites, then 4 rounds of FOR loops and assignments
4810 NVN=0
4820 CSNAME$=PN$(PEI)
4830 GOSUB 4500
4840 PEPAR$=PP$(PEI)
4850 PEKN=0: IF CSN>0 AND PEPAR$<>"" THEN PEKN=SEGMENTS(PEPAR$,",")
4852 FOR PEK=0 TO PEKN-1
4854 IF PEK<CSN THEN IF CS$(PEK)<>"" AND CS$(PEK)<>"?" THEN VN$(NVN)=SEGMENT$(PEPAR$,PEK+1,","): VS$(NVN)=CS$(PEK): NVN=NVN+1
4856 NEXT PEK
4860 FOR PER=1 TO 4
4870 FOR PEL=PI0(PEI) TO PI1(PEI)
4880 PEC$=SC$(PEL)
4890 GOSUB 4900
4892 GOSUB 5200
4894 NEXT PEL
4896 NEXT PER
4898 RETURN
4900 ' FOR var = a TO|DOWNTO b [STEP s] in the code PEC$ (finditer of the Python version; the lazy groups worked out by hand)
4910 PES=1
4920 WHILE PES<=LEN(PEC$)
4930 PEM=REMATCH(PEC$,"\bFOR[[:space:]]+([A-Z][A-Z0-9_]*)[[:space:]]*=[[:space:]]*",PES)
4940 IF PEM=0 THEN RETURN
4950 PEV$=REGROUP$(1): PEE=PEM+LEN(REGROUP$(0))
4960 PET=REMATCH(PEC$,"[[:space:]]+(TO|DOWNTO)[[:space:]]+",PEE+1)
4970 IF PET=0 THEN PES=PEM+1: ITERATE
4980 PEA$=MID$(PEC$,PEE,PET-PEE)
4990 PER0=PET+LEN(REGROUP$(0))
5000 PEREST$=MID$(PEC$,PER0)
5010 PEFC=INSTR(PEREST$,":"): IF PEFC=0 THEN PEFC=LEN(PEREST$)+1
5020 PEFK=PEFC: WHILE PEFK>2 AND MID$(PEREST$,PEFK-1,1)=" ": PEFK=PEFK-1: WEND
5030 PEB$=MID$(PEREST$,1,PEFK-1): PEG$="": PENEXT=PER0+PEFC
5040 PEQ=REMATCH(PEREST$,"[[:space:]]+STEP[[:space:]]+([^[:space:]]+)[[:space:]]*(:|$)",2)
5050 IF PEQ>0 THEN IF PEQ<PEFK THEN PEG$=REGROUP$(1): PEB$=MID$(PEREST$,1,PEQ-1): PENEXT=PER0+PEQ+LEN(REGROUP$(0))-1
5060 PES=PENEXT
5070 XE$=PEA$: LV=0: GOSUB 3000: PEAS$=XR$
5080 XE$=PEB$: LV=0: GOSUB 3000: PEBS$=XR$
5090 PESS$="1"
5100 IF PEG$<>"" THEN XE$=PEG$: LV=0: GOSUB 3000: PESS$=XR$
5110 IF PEAS$="" OR PEAS$="?" OR PEBS$="" OR PEBS$="?" OR PESS$="" OR PESS$="?" THEN ITERATE
5120 IF INSTR(PESS$,",")>0 THEN ITERATE
5130 PEST=ABS(VAL(PESS$)): IF PEST=0 THEN PEST=1
5140 CALL ENVUNION(PEV$,FN SETRANGE$(FN SETMIN(PEAS$),FN SETMAX(PEBS$),PEST))
5150 WEND
5160 RETURN
5200 ' assignments V=expression in the statements of PEC$ (split at ":", THEN and ELSE)
5210 PEX$=REREPLACE$(PEC$,"\b(THEN|ELSE)\b",":","g")
5220 FOR PEK=1 TO SEGMENTS(PEX$,":")
5230 PET$=SEGMENT$(PEX$,PEK,":")
5240 IF REMATCH(PET$,"^[[:space:]]*(LET[[:space:]]+)?([A-Z][A-Z0-9_]*)[[:space:]]*=[[:space:]]*(.+)$")=0 THEN ITERATE
5250 PEN$=REGROUP$(2): XE$=REGROUP$(3)
5260 IF INSTR(","+PP$(PEI)+",",","+PEN$+",")>0 THEN ITERATE
5270 IF REMATCH(PET$,"^[[:space:]]*FOR\b") THEN ITERATE
5280 LV=0: GOSUB 3000
5290 IF XR$="?" THEN ITERATE
5300 IF FN SETCNT(XR$)>64 THEN ITERATE
5310 CALL ENVUNION(PEN$,XR$)
5320 NEXT PEK
5330 RETURN
5400 ' ---- add one use: palette index AI, label AL$, BASIC line AN (0 = none)
5410 IF AI<0 OR AI>255 THEN RETURN
5420 AE$=AL$+CHR$(9)+STR$(AN)+CHR$(10)
5430 IF INSTR(USE$(AI),CHR$(10)+AE$)=0 THEN USE$(AI)=USE$(AI)+AE$
5440 RETURN
5500 ' the MANUAL entry COMAN: its hues x shades MLO .. MHI
5510 FOR COI=1 TO FN SETCNT(MH$(COMAN))
5520 FOR COJ=MLO(COMAN) TO MHI(COMAN)
5530 AI=16+VAL(SEGMENT$(MH$(COMAN),COI,","))*16+COJ: AL$=COLAB$: AN=CLN: GOSUB 5400
5540 NEXT COJ
5550 NEXT COI
5560 RETURN
5600 ' every hue of COHS$ with every shade of COSS$
5610 FOR COI=1 TO FN SETCNT(COHS$)
5620 COH=VAL(SEGMENT$(COHS$,COI,","))
5630 FOR COJ=1 TO FN SETCNT(COSS$)
5640 CSHV=VAL(SEGMENT$(COSS$,COJ,","))
5650 IF COH>=0 AND COH<=14 AND CSHV>=0 AND CSHV<=15 THEN AI=16+COH*16+CSHV: AL$=COLAB$: AN=CLN: GOSUB 5400 ELSE PB$(NPB)=TAG$(COF)+" line "+STR$(CLN)+": "+COFN$+COA$+") gives hue "+STR$(COH)+" shade "+STR$(CSHV)+", outside the palette": NPB=NPB+1
5660 NEXT COJ
5670 NEXT COI
5680 RETURN
5700 ' ---- collect: the uses of all palette entries (Python: collect)
5710 FOR COP=0 TO NPR-1
5720 COF=PFI(COP)
5730 IF COF=1 THEN IF INSTR(KITC$,","+PN$(COP)+",")=0 AND PN$(COP)<>"W3K_SETUP" AND PN$(COP)<>"W3K_MESH" AND PN$(COP)<>"W3K_HUDBAR" THEN GOTO 5990
5740 COFN$="FN CC(": IF COF>0 THEN COFN$="FN W3K_C("
5750 COLAB$=PN$(COP): IF COF>0 THEN COLAB$=TAG$(COF)+" "+PN$(COP)
5760 COENV=0
5770 FOR COL=PI0(COP) TO PI1(COP)
5780 COC$=SC$(COL): CLN=SN(COL): COP1=1
5790 WHILE COP1>0
5800 COP1=INSTR(COP1,COC$,COFN$)
5810 IF COP1=0 THEN EXIT
5820 COP1=COP1+LEN(COFN$)
5830 COA$=FN ARGTEXT$(COC$,COP1)
5840 COK$=REPLACE$(COA$," ","")
5850 COMAN=-1
5860 FOR COM=0 TO NMAN-1
5870 IF MT$(COM)=TAG$(COF) AND ML(COM)=CLN AND REPLACE$(MA$(COM)," ","")=COK$ THEN COMAN=COM: EXIT
5880 NEXT COM
5890 IF COMAN>=0 THEN GOSUB 5500: ITERATE
5900 IF COENV=0 THEN PEI=COP: GOSUB 4800: COENV=-1
5910 CALL SPLITARGS(COA$)
5920 COHS$="?": COSS$="?"
5930 IF NAV=2 THEN XE$=AV$(0): LV=0: GOSUB 3000: COHS$=XR$: XE$=AV$(1): LV=0: GOSUB 3000: COSS$=XR$
5940 IF COHS$="?" OR COSS$="?" THEN PB$(NPB)=TAG$(COF)+" line "+STR$(CLN)+": "+COFN$+COA$+") cannot be evaluated: add it to MANUAL": NPB=NPB+1: ITERATE
5950 GOSUB 5600
5960 WEND
5970 NEXT COL
5990 NEXT COP
5995 RETURN
6000 ' ---- the rest of the uses: indoor pictures, the engine's house colours, the veil
6010 COWALL=0: COART=0: COQ$=CHR$(34)
6020 FOR COL=FS(0) TO FE(0)
6030 IF REMATCH(ST$(COL),"^[[:space:]]*DATA[[:space:]]+"+COQ$+"(wall|art)"+COQ$+",([0-9]+),([0-9]+),"+COQ$+"([A-Z]+)"+COQ$)=0 THEN GOTO 6090
6040 COKIND$=REGROUP$(1): COPR$=REGROUP$(4)
6050 IF COKIND$="wall" THEN COLAB$="wallpaper "+STR$(COWALL): COWALL=COWALL+1 ELSE COLAB$="painting "+STR$(COART): COART=COART+1
6060 FOR COK=1 TO LEN(COPR$) STEP 2
6070 AI=16+(ASC(MID$(COPR$,COK,1))-65)*16+ASC(MID$(COPR$,COK+1,1))-65: AL$="INDOORTEX "+COLAB$: AN=0: GOSUB 5400
6080 NEXT COK
6090 NEXT COL
6100 FOR COK=0 TO NHM-1
6110 AI=16+HMH(COK)*16+HMS(COK): AL$="engine: "+HMW$(COK): AN=0: GOSUB 5400
6120 NEXT COK
6130 AI=0: AL$="see-through: the edges of the road / leaf / window pictures, collision boxes, the missing panes": AN=0: GOSUB 5400
6140 AI=1: AL$="VEIL: the opaque level of the blackout veil": AN=0: GOSUB 5400
6150 FOR COK=2 TO 15: AI=COK: AL$="VEILPAL / VEIL: the blackout veil, level "+STR$(COK-1): AN=0: GOSUB 5400: NEXT COK
6160 AI=5: AL$="M3D HOUSEPIC 36,5: the tint of the see-through window panes": AN=0: GOSUB 5400
6170 RETURN
6200 ' --- one row of the table for the entry FI
6210 FHEX$=FN HX2$(PAA(FI))+FN HX2$(PAR(FI))+FN HX2$(PAG(FI))+FN HX2$(PAB(FI))
6220 HNAME$="special": IF FI>=16 THEN HNAME$=HUN$((FI-16)\16)+" "+STR$((FI-16) MOD 16)
6230 OL$(NOL)="| "+STR$(FI)+" | `"+FHEX$+"` | "+HNAME$+" | "+FUSED$(FI)+" |": NOL=NOL+1
6240 RETURN
6300 ' --- an INDOORTEX label of the entry (the groups of the REMATCH just made): the picture numbers are collected
6310 IF REGROUP$(1)="wallpaper" THEN FWA$=FN SETUNION$(FWA$,REGROUP$(2)) ELSE FPA$=FN SETUNION$(FPA$,REGROUP$(2))
6320 RETURN
6350 ' --- the label of the merged indoor pictures: "INDOORTEX wallpapers 0, 6, paintings 1, 5"
6360 FP$=""
6365 IF FWA$<>"" THEN FP$="wallpapers "+REPLACE$(FWA$,",",", ")
6370 IF FPA$<>"" THEN IF FP$<>"" THEN FP$=FP$+", "
6375 IF FPA$<>"" THEN FP$=FP$+"paintings "+REPLACE$(FPA$,",",", ")
6380 FLL$(FLC)="INDOORTEX "+FP$: FLN$(FLC)="": FLC=FLC+1
6390 RETURN
6400 ' --- one sorted label of the entry: the label and up to 4 of its lines
6410 FLAB$=SEGMENT$(FSORT$(FK),1,CHR$(1)): FLS$=SEGMENT$(FSORT$(FK),2,CHR$(1))
6420 FPT$=FLAB$
6430 IF FLS$<>"" THEN FPT$=FLAB$+" "+REPLACE$(FN SETFIRST$(FLS$,4),",",", ")
6440 IF FN SETCNT(FLS$)>4 THEN FPT$=FPT$+" ..."
6450 IF FRES$<>"" THEN FRES$=FRES$+"; "
6460 FRES$=FRES$+FPT$
6470 RETURN
6500 ' ---- the tables (Python: tables): the lines of the block from <!-- PALETTE-BEGIN --> to <!-- PALETTE-END --> into OL$(0 .. NOL-1)
6510 FOR FI=0 TO 255: PAA(FI)=0: PAR(FI)=0: PAG(FI)=0: PAB(FI)=0: NEXT FI
6520 PAA(1)=255
6530 FOR FI=2 TO 15: PAA(FI)=(FI-1)*17: NEXT FI
6540 FOR FH=0 TO 14
6550 FOR FSH=0 TO 15
6560 FF=0.06+0.94*FSH/15
6570 FI=16+FH*16+FSH
6580 PAA(FI)=255: PAR(FI)=INT(HUR(FH)*FF): PAG(FI)=INT(HUG(FH)*FF): PAB(FI)=INT(HUB(FH)*FF)
6590 NEXT FSH
6600 NEXT FH
6610 FOR FI=0 TO 255: GOSUB 6800: NEXT FI
6620 NUNU=0: UNU$=""
6630 FOR FI=0 TO 255
6640 IF USE$(FI)=CHR$(10) THEN NUNU=NUNU+1: IF UNU$<>"" THEN UNU$=UNU$+", "
6650 IF USE$(FI)=CHR$(10) THEN UNU$=UNU$+STR$(FI)
6660 NEXT FI
6670 NOL=0
6680 OL$(NOL)="<!-- PALETTE-BEGIN (made by tools/palette1987.bas; do not edit by hand) -->": NOL=NOL+1
6690 OL$(NOL)="": NOL=NOL+1
6700 FU$="Entries with no use found: "+STR$(NUNU)+" of 256"
6710 IF NUNU>0 THEN FU$=FU$+" ("+UNU$+")"
6720 OL$(NOL)=FU$+".": NOL=NOL+1
6730 OL$(NOL)="": NOL=NOL+1
6740 OL$(NOL)="#### Sorted by color index": NOL=NOL+1
6750 OL$(NOL)="": NOL=NOL+1
6760 OL$(NOL)="| Index | ARGB | Hue, shade | Used by |": NOL=NOL+1
6765 OL$(NOL)="|---:|---|---|---|": NOL=NOL+1
6770 FOR FI=0 TO 255: GOSUB 6200: NEXT FI
6772 OL$(NOL)="": NOL=NOL+1: OL$(NOL)="#### Sorted by ARGB value": NOL=NOL+1: OL$(NOL)="": NOL=NOL+1
6774 OL$(NOL)="| Index | ARGB | Hue, shade | Used by |": NOL=NOL+1
6776 OL$(NOL)="|---:|---|---|---|": NOL=NOL+1
6778 ' sorted by (ARGB, index): the key is argb * 256 + index (exact in a double)
6780 FOR FI=0 TO 255: FKEY(FI)=(((PAA(FI)*256+PAR(FI))*256+PAG(FI))*256+PAB(FI))*256+FI: NEXT FI
6785 SORT FKEY(),0,0,255
6790 FOR FJ=0 TO 255: FI=FKEY(FJ)-INT(FKEY(FJ)/256)*256: GOSUB 6200: NEXT FJ
6795 OL$(NOL)="": NOL=NOL+1: OL$(NOL)="<!-- PALETTE-END -->": NOL=NOL+1
6798 RETURN
6800 ' ---- fmt_use of the entry FI -> FUSED$(FI)
6810 FLC=0: FWA$="": FPA$=""
6820 IF USE$(FI)=CHR$(10) THEN FUSED$(FI)="(nothing found)": RETURN
6830 FOR FE1=1 TO SEGMENTS(USE$(FI),CHR$(10))
6840 FE$=SEGMENT$(USE$(FI),FE1,CHR$(10))
6850 IF FE$="" THEN ITERATE
6860 FLAB$=SEGMENT$(FE$,1,CHR$(9)): FLV=VAL(SEGMENT$(FE$,2,CHR$(9)))
6870 IF REMATCH(FLAB$,"^INDOORTEX (wallpaper|painting) ([0-9]+)$") THEN GOSUB 6300: ITERATE
6880 FK=0: WHILE FK<FLC AND FLL$(FK)<>FLAB$: FK=FK+1: WEND
6890 IF FK=FLC THEN FLL$(FLC)=FLAB$: FLN$(FLC)="": FLC=FLC+1
6900 IF FLV<>0 THEN FLN$(FK)=FN SETUNION$(FLN$(FK),STR$(FLV))
6910 NEXT FE1
6920 IF FWA$<>"" OR FPA$<>"" THEN GOSUB 6350
6930 FOR FK=0 TO FLC-1: FSORT$(FK)=FLL$(FK)+CHR$(1)+FLN$(FK): NEXT FK
6940 SORT FSORT$(),0,0,FLC-1
6950 FRES$=""
6960 FOR FK=0 TO FLC-1: GOSUB 6400: NEXT FK
6970 FUSED$(FI)=REPLACE$(FRES$,"|","/")
6980 RETURN
7000 ' ---- data: the 15 hues of the palette (r, g, b), their names
7010 DATA 255,255,255, 255,70,60, 255,150,40, 255,230,70, 160,230,60
7020 DATA 60,200,80, 50,200,170, 80,220,255, 90,160,255, 70,80,240
7030 DATA 150,80,220, 230,80,200, 170,110,60, 225,200,150, 255,175,150
7040 DATA "gray","red","orange","yellow","lime","green","teal","sky","blue","indigo","violet","pink","brown","sand","salmon"
7100 ' the calls the evaluator cannot resolve (file tag, BASIC line, the arguments without blanks, the hues, the shades from .. to)
7110 DATA 10
7120 DATA "1987",60360,"SKHU,LV","8,14",2,14
7130 DATA "1987",69364,"13,C","13",6,15
7140 DATA "1987",69366,"2,C","2",6,15
7150 DATA "1987",69366,"14,C","14",6,15
7160 DATA "1987",69368,"10,C","10",6,15
7170 DATA "1987",15610,"H,7+FN RN(3)","1,2,3,4,5,6,7,8",7,9
7180 DATA "1987",35060,"H,2+K","1,2,3,4,5,6,7,8,9,10,11,12,13,14",2,15
7190 ' (W3K_TILES: I is the hue H1 / H2 there, and a loop counter further down)
7192 DATA "w3dkit",1670,"I,10","12",10,10
7194 DATA "w3dkit",1680,"I,13","12",13,13
7196 DATA "banner3d",140,"H,INT(S*Q)","",0,-1
7200 ' the engine's colours of a house (m3d.c, house_mats(): keep in step): hue, shade, what
7210 DATA 21
7220 DATA 13,12,"house plaster 0, room paint 0"
7230 DATA 3,13,"house plaster 1, room paint 1, wallpaper fallback"
7240 DATA 8,12,"house plaster 2, room paint 2, wallpaper fallback"
7250 DATA 14,12,"house plaster 3, room paint 3, wallpaper fallback"
7260 DATA 5,12,"house plaster 4, room paint 4, wallpaper fallback"
7270 DATA 0,13,"house plaster 5, room paint 5, wallpaper fallback"
7280 DATA 1,10,"roof 0"
7290 DATA 12,10,"roof 1, window frame"
7300 DATA 0,10,"roof 2"
7310 DATA 0,2,"charred wood"
7320 DATA 0,8,"brick, garage door"
7330 DATA 9,3,"window glass, see-through pane, dark glass"
7340 DATA 12,6,"door"
7350 DATA 12,8,"wood"
7360 DATA 0,9,"concrete"
7370 DATA 7,12,"rim"
7380 DATA 12,4,"painting fallback"
7390 DATA 12,5,"painting fallback"
7400 DATA 12,6,"painting fallback"
7410 DATA 12,7,"painting fallback"
7420 DATA 0,4,"inside of a house whose rooms are not built"
8000 ' ---- load the sources: the numbered lines only (number, text, the text without comment and string contents)
8010 NSL=0: KITC$=","
8020 FOR LF=0 TO 2
8030 FS(LF)=NSL
8040 OPEN FPATH$(LF) FOR INPUT AS #1
8050 WHILE NOT EOF(1)
8060 LINE INPUT #1,LL$
8070 IF LF=0 THEN IF INSTR(LL$,"CALL W3K_")>0 THEN GOSUB 8300
8080 IF REMATCH(LL$,"^[[:space:]]*([0-9]+)[[:space:]]?(.*)$")=0 THEN ITERATE
8090 SN(NSL)=VAL(REGROUP$(1)): ST$(NSL)=REGROUP$(2): SF(NSL)=LF
8100 SC$(NSL)=FN CODEOF$(ST$(NSL)): NSL=NSL+1
8110 WEND
8120 CLOSE #1
8130 FE(LF)=NSL-1
8140 NEXT LF
8150 RETURN
8300 ' the procedures the game calls from the kit (raw text, comments included, like the Python version)
8310 KP=1
8320 WHILE KP>0
8330 KM=REMATCH(LL$,"CALL (W3K_[A-Z0-9_]+)",KP)
8340 IF KM=0 THEN EXIT
8350 KN$=REGROUP$(1): KP=KM+LEN(REGROUP$(0))
8360 IF INSTR(KITC$,","+KN$+",")=0 THEN KITC$=KITC$+KN$+","
8370 WEND
8380 RETURN
8400 ' ---- procs(): PROC / FUNC with their parameters and the line range, per file; and the list of the lines that hold a CALL
8410 NPR=0
8420 FOR LF=0 TO 2
8430 PCUR=-1
8440 FOR LI=FS(LF) TO FE(LF)
8450 LC$=SC$(LI)
8460 IF REMATCH(LC$,"^[[:space:]]*(PROC|FUNC)[[:space:]]+([A-Z0-9_]+)[[:space:]]*(\((.*)\))?") THEN GOSUB 8600: ITERATE
8470 IF PCUR>=0 THEN PI1(PCUR)=LI: IF REMATCH(LC$,"^[[:space:]]*END[[:space:]]+(PROC|FUNC)") THEN PCUR=-1
8480 NEXT LI
8490 NEXT LF
8500 NCL=0
8510 FOR LI=0 TO NSL-1: IF INSTR(SC$(LI),"CALL ")>0 THEN CLX(NCL)=LI: NCL=NCL+1
8520 NEXT LI
8530 RETURN
8600 PN$(NPR)=REGROUP$(2): LPIN$=REGROUP$(4): PP$(NPR)=""
8610 FOR LK=1 TO SEGMENTS(LPIN$,",")
8620 LPA$=TRIM$(SEGMENT$(LPIN$,LK,","))
8630 IF LPA$<>"" THEN IF PP$(NPR)<>"" THEN PP$(NPR)=PP$(NPR)+","
8640 IF LPA$<>"" THEN PP$(NPR)=PP$(NPR)+LPA$
8650 NEXT LK
8660 PI0(NPR)=LI: PI1(NPR)=LI: PFI(NPR)=LF: PCUR=NPR: NPR=NPR+1
8670 RETURN
9000 ' ---- main
9010 ON ERROR GOTO 9900
9020 OPEN "stderr:" FOR OUTPUT AS #9
9030 CHK=0: DOCF$="docs/1987.md"
9040 FOR AI=1 TO ARGC: IF ARG$(AI)="--check" THEN CHK=-1 ELSE DOCF$=ARG$(AI)
9050 NEXT AI
9060 FOR AI=0 TO 255: USE$(AI)=CHR$(10): NEXT AI
9070 FPATH$(0)="demos/1987.bas": TAG$(0)="1987"
9080 FPATH$(1)="demos/lib/w3dkit.lib": TAG$(1)="w3dkit"
9090 FPATH$(2)="demos/lib/banner3d.lib": TAG$(2)="banner3d"
9100 RESTORE 7000
9110 FOR AI=0 TO 14: READ HUR(AI),HUG(AI),HUB(AI): NEXT AI
9120 FOR AI=0 TO 14: READ HUN$(AI): NEXT AI
9130 READ NMAN
9140 FOR AI=0 TO NMAN-1: READ MT$(AI),ML(AI),MA$(AI),MH$(AI),MLO(AI),MHI(AI): NEXT AI
9150 READ NHM
9160 FOR AI=0 TO NHM-1: READ HMH(AI),HMS(AI),HMW$(AI): NEXT AI
9170 NVN=0: NPB=0
9180 GOSUB 8000
9190 GOSUB 8400
9200 GOSUB 5700
9210 GOSUB 6000
9220 GOSUB 6500
9230 FOR AI=0 TO NPB-1: PRINT #9,"palette1987: "+PB$(AI): NEXT AI
9300 ' the document: the lines before the block, the new block, the lines behind it
9310 NDL=0
9320 OPEN DOCF$ FOR INPUT AS #1
9330 WHILE NOT EOF(1): LINE INPUT #1,LL$: DL$(NDL)=LL$: NDL=NDL+1: WEND
9340 CLOSE #1
9350 DB=-1: DE=-1
9360 FOR AI=0 TO NDL-1
9370 IF DB<0 THEN IF INSTR(DL$(AI),"<!-- PALETTE-BEGIN")>0 THEN DB=AI
9380 IF DB>=0 AND DE<0 THEN IF INSTR(DL$(AI),"<!-- PALETTE-END -->")>0 THEN DE=AI
9390 NEXT AI
9400 IF DB<0 OR DE<0 THEN PRINT #9,"palette1987: no <!-- PALETTE-BEGIN --> ... <!-- PALETTE-END --> in "+DOCF$: BYE 2
9410 DPRE$=LEFT$(DL$(DB),INSTR(DL$(DB),"<!-- PALETTE-BEGIN")-1)
9420 DSUF$=MID$(DL$(DE),INSTR(DL$(DE),"<!-- PALETTE-END -->")+20)
9430 NN2=0
9440 FOR AI=0 TO DB-1: NL2$(NN2)=DL$(AI): NN2=NN2+1: NEXT AI
9450 FOR AI=0 TO NOL-1
9460 NL2$(NN2)=OL$(AI)
9470 IF AI=0 THEN NL2$(NN2)=DPRE$+OL$(AI)
9480 IF AI=NOL-1 THEN NL2$(NN2)=OL$(AI)+DSUF$
9490 NN2=NN2+1
9500 NEXT AI
9510 FOR AI=DE+1 TO NDL-1: NL2$(NN2)=DL$(AI): NN2=NN2+1: NEXT AI
9520 CHANGED=0
9530 IF NN2<>NDL THEN CHANGED=-1
9540 FOR AI=0 TO NDL-1: IF CHANGED=0 THEN IF NL2$(AI)<>DL$(AI) THEN CHANGED=-1
9545 NEXT AI
9550 IF CHK THEN IF CHANGED OR NPB>0 THEN PRINT #9,"palette1987: the palette tables in "+DOCF$+" are not current (tools/palette1987.bas)": BYE 1
9560 IF CHK THEN BYE 0
9570 IF CHANGED THEN OPEN DOCF$ FOR OUTPUT AS #1
9580 IF CHANGED THEN FOR AI=0 TO NN2-1: PRINT #1,NL2$(AI): NEXT AI
9590 IF CHANGED THEN CLOSE #1
9600 IF NPB>0 THEN BYE 1
9610 BYE 0
9900 IF EVARM THEN EVF=-1: RESUME NEXT
9910 PRINT #9,"palette1987: internal error: ";ERR$;" in line ";ERL
9920 BYE 3
