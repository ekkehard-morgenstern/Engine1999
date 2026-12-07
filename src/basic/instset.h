#pragma once

/*
    Engine1999 - A 2D games engine written in C
    Copyright (C) 2026  Ekkehard Morgenstern

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.

    ADDITIONAL PERMISSION (GPLv3 section 7): the Engine1999 Runtime Exception
        applies. Programs written in the built-in programming language, and
        executables made from them with BUILD, do not fall under this license
        as the exception describes (see the file LICENSE-EXCEPTION).

    CONTACT INFO:
        E-Mail: ekkehard@ekkehardmorgenstern.de
        Mail: Ekkehard Morgenstern, Mozartstr. 1, D-76744 Woerth am Rhein,
              Germany, Europe
*/

#ifndef INSTSET_H
#define INSTSET_H   1

#ifndef STDTYPES_H
#include "stdtypes.h"
#endif

/*
The runtime system has two stacks:

    - a data stack for holding parameters and return values
      every item is a 64 bit floating-point number

    - a code stack for holding return addresses
      every item is a 32 bit unsigned address offset

An instruction removes its parameters from the stack.
We're using FORTH notation here to indicate stack usage.
For instance,
    ( n1 n2 -- n )  means "parameters are n1 and n2, in that order" and
                        "n" is the return value.
    R( a -- )       means an address offset is pulled from the return stack.

    n -- a 64-bit double (floating-point) value (data stack)
    a -- a 32-bit unsigned address offset (return stack only)
    i -- a 16-bit signed integer (not on stack)
    u -- a 16-bit unsigned integer (not on stack)
    s -- a 64-bit string pointer (data stack)

ATTN: String pointers point to heap memory and must be freed after use.
      Instructions with string arguments free their arguments automatically.

Instructions are encoded as follows:

    <ins> [ <exp> ] [ <hi> <lo> ]           or, with the W flag:      <ins> [ <exp> ] [ <b3> <b2> <b1> <b0> ]

First, an instruction byte.
Followed by an optional 8-bit instruction extension.
Followed by an optional parameter field in network byte order (big endian): 16 bits, or 32 bits if the W flag
(wide) is set. The generator uses the short form where a value fits (variable numbers, small data offsets, small
immediates) and the wide form for everything that can be above 65535: code addresses (always, because they are
patched after the instruction was generated), data offsets, line numbers and large immediates.

If the instruction extension is requested, an additional byte follows, expanding
the instruction field from 4 bit to 12 bits, with the 4 bits from the instruction byte
being the most significant, and the 8 bits from the extension byte being the least
significant bits.

if the parameter is given, it specifies an offset either into the data segment, or
the code segment, depending on a flag in the instruction code.

the instruction code is organized as follows:

    +---+---+---+---++---+---+---+---+
    | P | C | E | W || I | I | I | I |
    +---+---+---+---++---+---+---+---+

    P - parameter flag (parameter field is present)
    C - code flag (code, not data offset)
    E - extended instruction
    W - wide parameter (the parameter field has 32 bits; only together with P)
    I - an instruction field

The 16 basic instructions are as follows:

    0000 - BRK          a breakpoint (bits C and P are ignored, and should be 0)
    0001 - NOP          no operation (bits C and P are ignored, and should be 0)

    0010 - PHPA         push parameter address onto stack
                        the C bit decides which stack (code or data)
                        C=0 data stack, item is converted to floating-point
                        C=1 return stack, item is stored as an integer
                        the P bit must be set (and a parameter field supplied)

    0011 - PHIM         push 17 bit immediate value on stack (from parameter field)
                        the C bit becomes the uppermost (17th) bit.
                        With the W flag the 32-bit parameter is the (signed) value and the C bit is ignored.
                        the P bit must be set (and a parameter field supplied)
                        first, the value is sign-extended to 32 bits, and then
                        converted to a number before being pushed onto the stack.
                        this is to sacrifice code space over data space for small
                        integral numbers.

    0100 - BRIA         branch to immediate 17-bit address
                        the C bit becomes the uppermost (17th) bit.
                        With the W flag the 32-bit parameter is the address and the C bit is ignored (the code
                        generator always uses the wide form).
                        the P bit must be set (and a parameter field supplied)
                        first, the value is zero-extended to 32 bits, and then
                        used as an index into code memory (when in range).
                        When out of range, a runtime exception occurs.

    0101 - BRIR         branch immediate relative, using 17-bit offset
                        the C bit becomes the uppermost (17th) bit. With the W flag: a signed 32-bit offset.
                        the P bit must be set (and a parameter field supplied)
                        first, the value is sign-extended to 32 bits, and then
                        is added to the address of the following instruction.
                        if the result address is in range, a branch takes place.
                        When out of range, a runtime exception occurs.

    0110 - JPCC         quick conditional jump ( n -- ) R( a -- )
                        pulls one data item (numeric) and one return address item.
                        if the data item cast to an integer is nonzero, execution
                        continues at the specified code address.
                        the C bit must be set to 1, the P bit must be 0.
                        When out of range, a runtime exception occurs.

    0111 - JUMP         quick jump R( a -- )
                        pulls one return address and jumps to it.
                        the C bit must be set to 1, the P bit must be 0.
                        When out of range, a runtime exception occurs.

    1000 - DROP         drop stack item(s) ( n -- ) or R( a -- )
                        If C is 0, operates on the data stack.   (item size: 8 bytes)
                        If C is 1, operates on the return stack. (item size: 2 bytes)
                        if a parameter field is also given, it specifies the number of
                        items to drop.

    1001 - LINE         set line number immediate
                        sets the current line number (must be the first instruction of a line)
                        C field must be 0, P must be set and a line number specified as parameter.

    1010 - LAN          load as number ( n -- n )
                        loads value pointed to by code or data address on stack (flag C)
                        onto the stack
                        note that the address must be given as a floating-point number

    1011 - LIAN         load integer as number ( n -- n )
                        loads value pointed to by code or data address on stack (flag C)
                        onto the stack (after converting it to a number - signed)
                        note that the address must be given as a floating-point number

    1100 - LUAN         load unsigned as number ( n -- n )
                        loads value pointed to by code or data address on stack (flag C)
                        onto the stack (after converting it to a number - unsigned)
                        note that the address must be given as a floating-point number

    1101 - LAS          load as string ( n -- s )
                        loads value pointed to by code or data address on stack (flag C)
                        onto the stack (after converting it to a string pointer)
                        note that the address must be given as a floating-point number

    1110 - FRES         free string ( s -- )
                        frees string pointer from data stack (flag C must be 0)

    1111 - reserved

The 4096 extended instructions are as follows:

    0000 0000xxxx       same as basic instructions
    0000 00010000       NEG - numerical negation                    ( n -- n )      C=0 P=0
    0000 00010001       NOT - bitwise NOT                           ( n -- n )      C=0 P=0
    0000 00010010       LSH - left shift                            ( n1 n2 -- n )  C=0 P=0
    0000 00010011       RSH - right shift                           ( n1 n2 -- n )  C=0 P=0
    0000 00010100       ADD - numerical addition                    ( n1 n2 -- n )  C=0 P=0
    0000 00010101       SUB - numerical subtraction                 ( n1 n2 -- n )  C=0 P=0
    0000 00010110       MUL - numerical multiplication              ( n1 n2 -- n )  C=0 P=0
    0000 00010111       DIV - numerical division                    ( n1 n2 -- n )  C=0 P=0
    0000 00011000       AND - bitwise AND                           ( n1 n2 -- n )  C=0 P=0
    0000 00011001       NAND - bitwise NAND                         ( n1 n2 -- n )  C=0 P=0
    0000 00011010       OR  - bitwise OR                            ( n1 n2 -- n )  C=0 P=0
    0000 00011011       NOR - bitwise NOR                           ( n1 n2 -- n )  C=0 P=0
    0000 00011100       XOR - bitwise XOR                           ( n1 n2 -- n )  C=0 P=0
    0000 00011101       XNOR - bitwise XNOR                         ( n1 n2 -- n )  C=0 P=0
    0000 00011110       POW - power                                 ( n1 n2 -- n )  C=0 P=0
    0000 00011111       CON - concatenate strings                   ( s1 s2 -- s )  C=0 P=0
    0000 00100000       CNEQ - compare numerical equal              ( n1 n2 -- n )  C=0 P=0
    0000 00100001       CNNE - compare numerical not equal          ( n1 n2 -- n )  C=0 P=0
    0000 00100010       CNGE - compare numerical greater or equal   ( n1 n2 -- n )  C=0 P=0
    0000 00100011       CNLE - compare numerical less or equal      ( n1 n2 -- n )  C=0 P=0
    0000 00100100       CNGT - compare numerical greater than       ( n1 n2 -- n )  C=0 P=0
    0000 00100101       CNLT - compare numerical less than          ( n1 n2 -- n )  C=0 P=0
    0000 00100110       CSEQ - compare string equal                 ( s1 s2 -- n )  C=0 P=0
    0000 00100111       CSNE - compare string not equal             ( s1 s2 -- n )  C=0 P=0
    0000 00101000       CSGE - compare string greater or equal      ( s1 s2 -- n )  C=0 P=0
    0000 00101001       CSLE - compare string less or equal         ( s1 s2 -- n )  C=0 P=0
    0000 00101010       CSGT - compare string greater than          ( s1 s2 -- n )  C=0 P=0
    0000 00101011       CSLT - compare string less than             ( s1 s2 -- n )  C=0 P=0
        .
        .
        .

    0001 00000000       RRNV - read regular numeric variable (param=varoffs) ( -- n ) C=0 P=1
    0001 00000001       RRIV - read regular integer variable (param=varoffs) ( -- n ) C=0 P=1
    0001 00000010       RRSV - read regular string  variable (param=varoffs) ( -- s ) C=0 P=1
    0001 00000011       RRLV - read regular label   variable (param=varoffs) R( -- a ) C=1 P=1
    0001 00000100       RNAE - read numeric array element (param=varoffs) ( inx ... ndim -- n ) C=0 P=1
                            (RNAE, RIAE, RSAE, WNAE, WIAE, WSAE and SLFT / SRGT / SMID on an element:) ndim is the number of subscripts, or -1 and a string below it: the subscript of an associative
                            array (DIM a(ASSOC)), ( key -1 -- ). A string subscript of another array and a numeric one of an associative array are "Type mismatch"; reading a key that has
                            no entry is "Undefined index"; writing creates or overwrites the entry.
    0001 00000101       RIAE - read integer array element (param=varoffs) ( inx ... ndim -- n ) C=0 P=1
    0001 00000110       RSAE - read string  array element (param=varoffs) ( inx ... ndim -- s ) C=0 P=1
    0001 00000111       (reserved)

    0001 00001000       WRNV - write regular numeric variable (param=varoffs) ( n -- ) C=0 P=1
    0001 00001001       WRIV - write regular integer variable (param=varoffs) ( n -- ) C=0 P=1
    0001 00001010       WRSV - write regular string  variable (param=varoffs) ( s -- ) C=0 P=1
    0001 00001011       WRLV - write regular label   variable (param=varoffs) R( a -- ) C=1 P=1
    0001 00001100       WNAE - write numeric array element (param=varoffs) ( n inx ... ndim -- ) C=0 P=1
    0001 00001101       WIAE - write integer array element (param=varoffs) ( n inx ... ndim -- ) C=0 P=1
    0001 00001110       WSAE - write string  array element (param=varoffs) ( s inx ... ndim -- ) C=0 P=1
    0001 00001111       (reserved)

    0001 00010000       SHEX - shell execute ( s -- s ) C=0 P=0
    0001 00010001       (reserved)
    0001 00010010       CALF - call function (param=varoffs) ( ... args n -- ) R( -- retoffs context... ) C=0 P=1
                        Operation:
                            - the return address is put on the return stack
                            - the arguments are pulled from the stack and written into a temporary space
                            - the context for the call is created and pushed onto the return stack (pointer):
                                - contains the varoffs and content of each regular parameter variable before the call
                                  (saving array state isn't necessary)
                            - each regular parameter variable is set to one of the values from the temporary space
                            - code execution continues with the code of the function
    0001 00010011       RETF - return from function call ( result -- result ) R( retoffs context... -- ) C=0 P=0
                            - the context is pulled from the return stack, and variable contents are restored
                            - execution resumes with the instruction after the CALF instruction.
                            - the data stack is not affected (a result placed there will still exist afterwards)
    0001 00010100       GADC - get array    dimension count (param=varoffs) ( -- n ) C=0 P=1
    0001 00010101       GFAC - get function argument  count (param=varoffs) ( -- n ) C=0 P=1
    0001 00010110       ERAS - erase array (param=varoffs)   ( -- ) C=0 P=1
                            resets all elements of the array to their initial state (0 or the empty string)
    0001 00010111       RDNM - read next DATA item as a number ( -- n ) C=0 P=0
    0001 00011110       RDST - read next DATA item as a string ( -- s ) C=0 P=0
    0001 00011111       RSTR - restore the DATA pointer (param=data offset) C=0 P=0/1
                            P=0: the pointer goes back to the first item; P=1: to the item at the given data
                            offset (0xFFFFFFFF = behind the last item). With a parameter the instruction is wide
                            (the offset is patched in when all DATA items are known).
                            DATA items are records in the data segment, chained in program order:
                            <type.8> <next.32> <payload>, type 0 = number (8 bytes, big endian IEEE double),
                            type 1 = string (NUL-terminated text); <next> is the data offset of the next item or
                            0xFFFFFFFF. The first item is found through codegen_t.datafirst (0xFFFFFFFF = no DATA).
                            Reading behind the last item, or an item of the wrong type, is a run time error.
    0001 00010110       (reserved)
    0001 00010111       (reserved)
    0001 00011000       TI   - get system   timer ( -- n ) C=0 P=0
    0001 00011001       INKY - get keyboard input ( -- s ) C=0 P=0
    0001 00011010       ASC  - ASCII code of first character        ( s -- n ) C=0 P=0
    0001 00011011       VAL  - numeric value of string              ( s -- n ) C=0 P=0
    0001 00011100       FRE  - return amount of free memory         ( n -- n ) C=0 P=0
    0001 00011101       LEN  - return length of string              ( s -- n ) C=0 P=0
    0001 00011110       (reserved)
    0001 00011111       (reserved)
    0001 00100000       BINS - convert number to binary      string ( n n -- s ) C=0 P=0
    0001 00100001       QUAS - convert number to quaternary  string ( n n -- s ) C=0 P=0
    0001 00100010       OCTS - convert number to octal       string ( n n -- s ) C=0 P=0
    0001 00100011       HEXS - convert number to hexadecimal string ( n n -- s ) C=0 P=0
    0001 00100100       DECS - convert number to decimal     string ( n n -- s ) C=0 P=0
    0001 00100101       STRS - convert number to             string ( n   -- s ) C=0 P=0
    0001 00100110       CHRS - convert character code to string ( n -- s ) C=0 P=0
                            n must be 0..255, else a run time error (strings are binary-safe: they have a length)
    0001 00100111       (reserved)
    0001 00101000       LFTS - get left part of string ( s n -- s ) C=0 P=0
    0001 00101001       RGTS - get right part of string ( s n -- s ) C=0 P=0
    0001 00101010       MIDS - get mid part of string ( s n n -- s ) C=0 P=0
    0001 00101011       (reserved)
    0001 00101100       SLFT - set left part of string variable   (param=varoffs) ( s n inx ... ndim -- ) C=0 P=1
    0001 00101101       SRGT - set right part of string variable  (param=varoffs) ( s n inx ... ndim -- ) C=0 P=1
    0001 00101110       SMID - set mid part of string variable    (param=varoffs) ( s start len inx ... ndim -- ) C=0 P=1
                        The variable is a string variable (ndim = 0) or an element of a string array (the
                        subscripts, as for WSAE). The string s replaces characters of the variable's value:
                            SLFT: the first  min( n, LEN(s), LEN(var) ) characters
                            SRGT: the last   min( n, LEN(s), LEN(var) ) characters
                            SMID: min( len, LEN(s), LEN(var) - start + 1 ) characters beginning at <start> (counts
                                  from 1); a negative <len> stands for the rest of the string
                        The characters come from the beginning of s, the length of the variable doesn't change.
                        n < 0, start < 1 or start > LEN(var) are errors.
    0001 00101111       (reserved)
    0001 00110000       SAVE - save program ( s s -- ) or, with P=1 (no file name given), ( s -- ) C=0 P=0/1
    0001 00110001       PCHN - print channel ( n -- ) C=0 P=0
    0001 00110010       PNUM - print number (param=separator) ( n -- ) C=0 P=0/1
    0001 00110011       PSTR - print string (param=separator) ( n -- ) C=0 P=0/1
    0001 00110100       INPL - input line (param=data offset of the prompt text) ( -- ) C=0 P=1
                            Prints the prompt (NUL-terminated text in the data segment, to the current channel, see
                            PCHN) and reads a line from the current channel into the VM's input buffer. The
                            instruction is the restart point of the INPUT statement (see INPN).
    0001 00110101       INPN - take the next input field as a number ( -- n ) C=0 P=0
    0001 00110110       INPS - take the next input field as a string ( -- s ) C=0 P=0
                            Fields of the input line are separated by commas; a field starting with a double quote
                            extends to the closing quote (the quotes are removed). A numeric field is a decimal
                            number with optional sign, fraction and exponent, surrounded by blanks; an empty field
                            is 0. A string field that isn't quoted is trimmed of blanks at both ends.
                            If the field is missing, or isn't a number for INPN, the VM prints "?Redo from start"
                            and execution continues at the INPL instruction of the statement (fields already
                            stored stay stored).
    0001 00110111       INPE - end of INPUT ( -- ) C=0 P=0
                            If the line has more fields than the statement has variables, prints "?Extra ignored".
                            Releases the input buffer.
    0001 00111000       GETK - wait for a key and push it as a one character string ( -- s ) C=0 P=0
                            (GET stores it directly in a string variable, or converts it with ASC for a numeric one)
    0001 00111001       LOAD - load program ( s -- ) C=0 P=0
                            Asks the host to replace the program by the one in file <s> and to run it from the
                            beginning (all variables cleared). The VM stores the request (vm_t.request) and stops;
                            the host that called vm_run() carries it out. An empty name is an error.
    0001 00111010       RUNP - run program ( s n -- ) C=0 P=0
                            Asks the host to run the stored program from a line number (n >= 0) or a label (name s,
                            if not empty) after clearing all variables; ( "" -1 ) = from the beginning. Same
                            mechanism as LOAD.
    0001 00111011       LIST - list program ( s1 n1 s2 n2 -- ) C=0 P=0
                            Lists the stored program through the host (list callback) to the current output channel.
                            (s1,n1) is the first line, (s2,n2) the last one: a label name (empty = none) or a line
                            number (-1 = none). A side that is not given is unbounded; a label stands for the line it
                            is defined in. Both sides given = an inclusive range.
    0001 00111100       NEW  - new program ( -- ) C=0 P=0
                            Asks the host to delete the program and the variables; the VM stores the request and
                            stops (like LOAD), the program is not continued.
    0001 00111110       DELE - delete program lines ( s1 n1 s2 n2 -- ) C=0 P=0
                            Deletes the lines in the range (same operands as LIST) through the host (delete callback),
                            then ends the run: the stored program no longer matches the code that is running.
    0001 00111111       RENM - renumber program lines ( s1 n1 s2 n2 step -- ) C=0 P=0
                            Renumbers the lines of the range (operands as for LIST) with the new numbers starting at the
                            first line of the range (10 if the start is not given), through the host (renumber
                            callback); then ends the run like DELE. step is a number >= 1.
    0001 00111101       CLR  - clear variables ( -- ) C=0 P=1
                            Without the parameter: all variables (numbers 0, strings "", arrays emptied; labels, functions and hidden variables stay). With the parameter (CLEAR a, b$, c()):
                            only the variable with that number: a number 0, a string "", an array emptied (a dynamic array has no used elements then, an associative one no entries).
                            Numeric variables become 0, strings "", arrays are emptied (they keep their dimensions);
                            labels, functions and the compiler's hidden variables are kept.
    0001 01000000       EDIT - edit a program line ( s n -- ) C=0 P=0
                            Asks the host to let the user edit the line given by a line number (n >= 0) or a label
                            (name s, if not empty); ( "" -1 ) = no target. Stores a request like RUNP and ends the run.
    0001 01000001       MON  - open the machine monitor ( -- ) C=0 P=0
                            Stores a request for the host (like NEW) and ends the run.
    0001 01000010       SND  - sound statement ( args -- ) C=0 P=1; the parameter is the kind (SNDK_* in nodetype.h):
                            1 SOUND ( ch freq beats vol endfreq -- )   a tone: channel 1..8, 20..20000 Hz (0 = a rest),
                              beats >= 0 (the channel's next event follows after that; -1 = held until the next event), volume 0..1; endfreq != 0 (20..20000,
                              needs beats > 0): the pitch glides to it during the tone
                            2 PLAY ( s1 .. sn n -- )           n music strings (1..8): string i plays on channel i, all
                              voices start together (the strings are parsed first: a wrong one queues nothing, see mml.h)
                            3 WAVE ( ch wave -- )              wave type 0..3 (sine, square, triangle, noise) or the instrument 4..63
                            4 TEMPO ( bpm -- )                 beats per minute 1..1000 (the unit of the beats of SOUND)
                            5 OFF ( ch -- )                    silence the channel now and forget what is queued; 0 = all
                            6 SYNC ( ch1 .. chn n -- )         line up the channels' time (so that they start together)
                            7 PITCH ( ch freq -- )             at once: the pitch of the channel, 20..20000 Hz
                            8 VOLUME ( ch vol -- )             at once: the volume of the note, 0..1
                            9 ENVELOPE ( ch a d s r -- )       attack, decay (s), sustain level 0..1, release (s), each time
                              0..60; a < 0 = back to the default
                            10 VIBRATO ( ch rate depth -- )    rate 0..100 Hz, depth 0..24 semitones (0 = off)
                            11 TREMOLO ( ch rate depth -- )    rate 0..100 Hz, depth 0..1 (0 = off)
                            12 SFXDEF ( n s -- )               store the music string s as effect n (1..64)
                            13 SFXPLAY ( n ch -- )             play effect n on channel ch (0 = a free one)
                            14 INSTDEF ( n s -- )              define instrument n (4..63) from the definition string s (mml_parse_inst(), see mml.h);
                              the VM keeps it; the channels that use n get a snapshot queued at their own time (vm_sound_t.setinst)
                            15 INSTRESET ( n -- )              the factory instrument n (4..63) again
                            16 CUTOFF ( ch mult seconds -- )   the filter cutoff of an instrument channel glides to mult * note frequency (0.01..64; -1 =
                              back to the instrument's own) within seconds (0..60; 0 = at once); vm_sound_t.setcut
                            17 PAN ( ch pos -- )               the stereo position of the channel, -1 (left) .. 1 (right), 0 = centre; vm_sound_t.setpan
                            Everything but 7 and 8 is queued at the channel's time line; all return at once. Without sound
                            callbacks the arguments are only checked. A bad argument is "Illegal argument".
    0001 01000011       PLNG - is the channel busy? ( ch -- n ) C=0 P=0
                            -1 while channel 1..8 sounds or has events queued or a sequence still running, else 0 (also
                            without sound callbacks). Other channels are "Illegal argument".
    0001 01000100       WAIT - sleep ( n -- ) C=0 P=0
                            Sleeps for n/60 seconds (n >= 0, at most 216000 = one hour; the unit of TI) without using the
                            processor. The interrupt callback is asked every 10 ms, so Break ends the wait ("Break").
    0001 01000101       MRG  - merge a program file ( s -- ) C=0 P=1
                            Merges the program file <s> into the stored program through the host (merge callback); the
                            parameter is 1 for APPEND (the file's lines are numbered behind the last stored line). Then ends the
                            run: the stored program no longer matches the code that is running. An empty name is an error.
    0001 01000110       CHN  - chain to a program ( s1 s2 n -- ) C=0 P=1
                            Asks the host to load the file <s1> (parameter 1: merge it into the stored program) and to run the
                            result from the label s2 ("" = none) or the line n (-1 = none), or from the beginning; the values of
                            the variables that both programs have are kept. Request VMREQ_CHAIN, like LOAD.
    0001 01000111       FILS - list files ( s -- ) C=0 P=0
                            Lists the files named by <s> ("" = the current directory) through the host (files callback) to
                            the current output channel: size, time and name, oldest first. The run goes on.
    0001 01001000       TMR  - set a timer ( delay timer -- ) ( r: target -- ) C=0 P=1
                            AFTER / EVERY: arms timer 0..3 to run the handler at the code address on the return stack after
                            delay ticks (1/60 s; delay > 0). Parameter bit 0 = EVERY (repeats), bit 1 = GOTO (the handler is
                            jumped to; else it is called like GOSUB with the interrupted address as return address and
                            only timers with a higher number can interrupt it). A timer that is set again is replaced.
    0001 01001001       TMRO - clear timers ( timer -- ) C=0 P=1
                            AFTER OFF / EVERY OFF: clears timer 0..3 if it is of the kind in parameter bit 0 (1 = EVERY), or
                            all timers of that kind if the operand is -1.
    0001 01001010       RMN  - remaining time of a timer ( timer -- n ) C=0 P=0
                            REMAIN(): the ticks (1/60 s, rounded up) until timer 0..3 is due, 0 if it is not active. The
                            timer is cleared (AFTER and EVERY alike). Other numbers are "Illegal argument".
    0001 01001011       HLT  - end of the run ( -- ) C=0 P=0
                            Ends the run (pc = end of the code). The compiler puts one at the end of a program: END and the
                            end of the last line branch to it, so the code of a direct mode line, which is placed behind the
                            program, is not entered by running off the end of the program.
    0001 01001100       OPEN - open a channel ( name$ mode$ n reclen -- ) or, with parameter 1, ( mode$ n name$ reclen -- ) C=0 P=1
                            Opens file <name$> (with an optional "driver:" prefix, else the ADDRESS driver) as channel n
                            (1..255): mode "I" = input, "O" = output (truncates), "A" = append, "U" = update (read and write, no truncation), "R" = random
                            file with records of reclen bytes (0 = 128; reclen must be 0 for the other modes); case does not matter.
                            Errors: "File already open", "Bad file number", "Bad file mode", "Device not found", "File not
                            found", "Permission denied", ... (docs/io-subsystem.md).
    0001 01001101       CLOS - close channels ( n -- ) C=0 P=0
                            Closes channel n (1..255; closing one that is not open is not an error), or all channels (not
                            channel 0) for n = -1.
    0001 01001110       INPW - the whole input line as a string ( -- s ) C=0 P=0
                            LINE INPUT: after INPL, pushes the rest of the line that was read (commas are not separators).
    0001 01001111       EOFN - end of file? ( n -- n ) C=0 P=0
                            EOF(n): -1 at the end of the data of input channel n, else 0.
    0001 01010000       LOFN - length of a channel ( n -- n ) C=0 P=0
                            LOF(n): the length in bytes.
    0001 01010001       LOCN - position in a channel ( n -- n ) C=0 P=0
                            LOC(n): the number of bytes read or written so far.
    0001 01010010       INPD - read characters ( count n -- s ) C=0 P=0
                            INPUT$(count, #n): count characters from channel n (channel 0 = the keyboard, waits for keys);
                            fewer than count at the end of a file is "Input past end".
    0001 01010011       ADDR - set the default driver ( s -- ) C=0 P=1
                            ADDRESS name: the default driver for names without a prefix. Parameter 1 = no operand: swap the
                            current and the previous default (ADDRESS alone).
    0001 01010100       ADRS - the default driver ( -- s ) C=0 P=0
                            ADDRESS$.
    0001 01010101       FOP  - file system operation ( ... -- ) C=0 P=1
                            Parameter = kind: 1 KILL ( name$ -- ), 2 RENAME ( from$ to$ -- ), 3 MKDIR ( name$ -- ),
                            4 CHDIR ( name$ -- ), 5 SEEK ( n pos -- ): bytes from the start of channel n. Names may have a
                            "driver:" prefix. Errors: "File not found", "Permission denied", "File already exists",
                            "Not the same device", "Not supported by device", "Bad position", ...
    0001 01010110       FLD  - bind a string variable to a part of the record ( n len first -- ) C=0 P=1
                            FIELD: the parameter is the variable number of a plain string variable. Channel n must be a
                            random file. first = 1 starts a new FIELD statement: the old bindings of the channel are dropped and
                            the offset is 0; every binding takes the next len bytes ("Field overflow" behind the record).
    0001 01010111       LRS  - LSET / RSET ( s right -- ) C=0 P=1
                            The parameter is the variable number. Puts s into the variable's slice of the record buffer, padded
                            with spaces (right = 0: left justified, 1: right justified), cut to the width, and into the variable.
                            A variable that is not bound keeps its length: s is justified within it.
    0001 01011000       REC  - read / write a record ( n rec -- ) C=0 P=1
                            Parameter 0 = GETREC, 1 = PUTREC. rec = 0: the record behind the last one. GETREC then assigns the
                            slices to the bound variables (their whole width). Errors: "Input past end", "Bad record
                            number", "Bad file mode" (not a random file).
    0001 01011001       ERRT - set the error handler ( -- ) C=0 P=1
                            ON ERROR. Parameter 0 = OFF; 1 = GOSUB, 2 = GOTO: the handler's code address is on the return stack
                            (like TMR). A run time error then does not end the run: the data stack and open function calls are
                            dropped, ERR$ / ERL are set and the handler runs. GOTO: the handler is entered and the trap is off
                            until ON ERROR is executed again; GOSUB: the return address is the start of the next program line,
                            the trap is off while the handler runs and on again after its RETURN. Not caught: Break.
    0001 01011010       ERL  - line number of the last error ( -- n ) C=0 P=0
    0001 01011011       ERRS - text of the last error ( -- s ) C=0 P=0
                            ERR$: e.g. "Division by zero" (without "?" and the line).
    0001 01011100       PACK - number to a binary string ( n -- s ) C=0 P=1
                            MKI$ / MKL$ / MKS$ / MKD$, parameter 1 / 2 / 3 / 4: 2, 4, 4 or 8 bytes, big endian (network byte
                            order). 1 = 16 bit integer (n in -32768..65535, the low 16 bits), 2 = 32 bit integer (n in
                            -2147483648..4294967295), 3 = IEEE 754 single, 4 = IEEE 754 double. Else "Illegal argument" (Overflow).
    0001 01011101       UNPK - binary string to a number ( s -- n ) C=0 P=1
                            CVI / CVL / CVS / CVD (parameter 1..4): reads the first 2, 4, 4 or 8 bytes of the string (more are
                            ignored, fewer are "Illegal argument"). CVI and CVL are signed (use "AND 65535" for the unsigned value).
    0001 01011110       GFXC - graphics / sprite / tile / text screen statement ( args... -- [s] ) C=0 P=1
                            Parameter = the GFXOP_* number of gfxops.h. The arguments are on the stack in source order (numbers and
                            strings as the signature of the operation says; omitted optional ones are GFX_NONE = -1e9). The VM
                            checks the types and calls the host (vm_t.gfx); an operation with a result string (GRAB, TILE GET,
                            SPRITE GET, TXT SAVE) leaves it on the stack, the code that follows stores it in the variable.
    0001 01011111       GFXQ - value of the graphics system ( args... -- n ) C=0 P=1
                            Parameter = the GFXQ_* number: RGB (computed by the VM), POINT, TILE(x,y) and the selector functions of
                            GFX(), TXT(), SPRITE() (docs/graphics-subsystem.md). The host answers all but RGB.
    0001 01100000       DSGN - start a picture ( n [base] -- ) C=0 P=1
                            DESIGN SPRITE (1) / TILE (2) / CHAR (3): pops the number and, for the parameter 1 + 4, the color base;
                            the following DROW rows are collected until the picture is complete (24 rows of 16, or 12 of 8).
    0001 01100001       DROW - add a row ( s -- ) C=0 P=0
                            @ "row": 16 (8 for CHAR) characters of . 1-9 A-F o; when the last row has arrived the image is defined.
    0001 01100010       COLT - set the collision handler ( -- ) C=0 P=1
                            ON COLLISION: parameter 0 = OFF; 1 = GOSUB, 2 = GOTO with the handler's address on the return stack.
                            ON MOUSE: the same with the parameter bit 2 added (4 = OFF, 5 = GOSUB, 6 = GOTO). ON JOY 8, ON KEY 16, ON UI 32, ON SPRITE 64 (65 GOSUB, 66 GOTO).
    0001 01100011       IDIV - integer division ( a b -- n ) C=0 P=0
                            a \ b: both operands are truncated toward zero, the quotient too; b = 0 (after truncating) is "Division by zero".
    0001 01100100       MOD  - remainder ( a b -- n ) C=0 P=0
                            a MOD b: both truncated toward zero, the result has the sign of a; b = 0 is "Division by zero".
    0001 01100101       MATH - numeric function ( x -- y ) C=0 P=1
                            Parameter: 1 INT (floor), 2 FIX (toward zero), 3 ABS, 4 SGN, 5 SQR, 6 SIN, 7 COS, 8 TAN, 9 ATN (arc tangent),
                            10 EXP, 11 LOG (natural), 12 RND, 13 PI ( -- pi ). Angles in radians. SQR of a negative number, LOG of a number
                            <= 0 are "Illegal argument", a result that is not finite is "Overflow". RND(x): x > 0 the next random
                            number 0 <= r < 1; x = 0 the last one again; x < 0 starts the sequence over from the seed x.
    0001 01100110       RAND - RANDOMIZE ( [seed] -- ) C=0 P=1
                            Parameter 1: seed popped, the sequence is the same for the same seed; 0: seeded from the clock.
    0001 01100111       ANGM - angle unit ( -- ) C=0 P=1
                            DEG (1), RAD (2), GRAD (3): the unit of the angles of SIN, COS, TAN and ATN (a property of the runtime: RUN
                            and NEW return to RAD). In degrees and gradians the multiples of a quarter turn are exact (SIN(90) = 1,
                            COS(90) = 0); TAN of an odd multiple of a quarter turn is "Overflow".
    0001 01101000       ACNT - number of elements of an array (param=varoffs) ( -- n ) C=0 P=1
    0001 01101001       AFLT - read an array element by its flat (row-major) index (param=varoffs) ( inx -- n|s ) C=0 P=1
                            FOR EACH uses the two. An index outside 0 .. n-1 is "Subscript out of range".
    0001 01101010       URSH - logical shift right (zero fill)       ( n1 n2 -- n )  C=0 P=0
    0001 01101011       IMP - bitwise implication (NOT n1) OR n2     ( n1 n2 -- n )  C=0 P=0
    0001 01101100       NIMP - bitwise NOT implication n1 AND NOT n2 ( n1 n2 -- n )  C=0 P=0
    0001 01101101       DTIM - current local time as a string        ( -- s ) C=0 P=1
                            Parameter 1: "HH:MM:SS", 2: "YYYY-MM-DD", 3: "YYYY-MM-DD HH:MM:SS".
    0001 01101110       LOCL - declare a local variable of the running PROC / FUNC (param=varoffs) ( -- ) C=0 P=1
                            The value of the (numeric, integer or string) variable is saved in the context of the call and given back when
                            the call ends (RETF, or an error that unwinds the call); the variable starts as 0 or "". Outside a call it is
                            the error "LOCAL outside a procedure".
    0001 01101111       RSM - RESUME after an error (param 0 = retry the statement, 1 = NEXT, 2 = target) ( [addr R] -- ) C=0 P=1
                            Only in an error handler (ON ERROR) and only if the error happened outside a function call. 0 goes to the start
                            of the statement that failed (the innermost one: the code generator keeps a table of the statements), 1 to the
                            first instruction behind it, 2 to the code address on the return stack. Then the handler is over: a GOSUB handler
                            drops its return address, a GOTO handler is armed again. "RESUME without error" otherwise.
    0001 01110000       STOP - stop the program ( -- ) C=0 P=0
                            Like the Break key: the run ends with "Break in line n", but the state of the VM (data stack, return stack, calls in
                            progress, the next instruction) is kept for CONT. STOP inside the code of a direct mode line is a plain Break.
    0001 01110001       CONT - continue a stopped program ( -- ) C=0 P=0
                            Takes the state STOP (or the Break key) kept and goes on there; "Can't continue" if there is none. The state is lost when the
                            stored program changes and when a program starts (RUN, NEW, LOAD, CHAIN). Timers and the ON ERROR handler end with the run
                            and are not restored.
    0001 01110010       TRON - trace on / off (param 1 / 0) ( -- ) C=0 P=1
                            While on, every LINE instruction prints "[n]".
    0001 01110011       AUTO - AUTO request ( start step -- ) C=0 P=0
                            Leaves a request for the host (VMREQ_AUTO) and ends the run; -1 = default (10).
    0001 01110100       PEEK - read RAM ( addr size -- n ) C=0 P=0
    0001 01110101       PEKS - read RAM as a string ( addr len -- s ) C=0 P=0
    0001 01110110       POKE - write RAM ( addr value size -- ) C=0 P=0
                            The RAM is a block of VM_RAMSIZE bytes (1 MiB, zero, allocated at the first POKE, kept over direct mode lines, cleared by
                            RUN/NEW/LOAD), addressed from 0; multi-byte values are big endian. size 1, 2: unsigned byte / word, 4: signed
                            long, -4: single, -8: double precision float (an other size is "Illegal argument", a block that is not inside the RAM
                            "Illegal address"). POKE of a string value writes its bytes (size is ignored); POKE of a number accepts the range of
                            its size (signed or unsigned: the low bits are stored).
    0001 01110111       BLD - build an executable ( name -- ) C=0 P=1
                            BUILD: asks the host (build callback) to create the executable file <name> from the stored program (the run goes
                            on). "Illegal argument" for an empty name, "BUILD is not available" without the callback; the host reports why a build
                            failed ("Build failed"). The parameter is the kind of runtime: 0 = the host's own (default), 1 = WINDOW (SDL2), 2 = CONSOLE
                            (no SDL: the executable runs without a window).
    0001 01111000       BYE - quit ( code -- ) C=0 P=0
                            BYE [code] / QUIT [code]: leaves a request for the host (VMREQ_QUIT, the exit code in reqline) and ends the run. The host ends the
                            Engine (or the built program) with the code. "Illegal argument" unless the code is an integer 0..255.
    0001 01111001       ARGC - number of program arguments ( -- n ) C=0 P=0
                            The arguments the host gave the program (vm_t.argv without its first element, the program name); 0 if there are none.
    0001 01111010       ARGS - a program argument ( n -- s ) C=0 P=0
                            n = 0 is the program name, 1..ARGC the arguments; "" for a larger n; "Illegal argument" for a negative or fractional one.
    0001 01111011       ENVS - an environment variable ( name -- s ) C=0 P=0
                            The value of the variable of the process (getenv), "" if it is not set. A name with a zero byte is "Illegal argument".
    0001 01111100       BRKM - BREAK ON / OFF: ESC breaks / is a key (param 1 / 0) ( -- ) C=0 P=1
                            Tells the VM and the host (vm_t.breakesc) whether ESC is the break key (1) or an ordinary key (0).
    0001 01111101       KEYD - is a key held down? ( name -- n ) C=0 P=0
                            KEY(name$): -1 if the key of that name (keystate.h: "A", "SPACE", "LEFT", "F1", "SHIFT", "ANY" ...) is down now, else 0; a name that
                            is no key is "Illegal argument". The host answers (vm_t.keydown); without one it is the error "KEY is not available in this host" (the console host).
    0001 10000000       ERRN - the number of the last caught error ( -- n ) C=0 P=0
                            ERR: 0 if there was none. The numbers are in the table errtab[] of vm.c (5 Illegal argument, 6 Overflow, 7 Out of memory, 9 Subscript out of range,
                            11 Division by zero, 13 Type mismatch, ...); 255 for any other message; ERROR n gives n back.
    0001 10000001       ERRR - raise an error ( n -- ) C=0 P=0
                            ERROR n: an error with the text of number n (the table; "Error n" if the table has none), n = 1..255, else "Illegal argument". It is caught by ON ERROR like any other.
    0001 10000010       JOYQ - read a game controller value ( name player -- v ) C=0 P=0
                            JOY(name$, player): name is a button ("A" .. "RIGHT", "SHARE": -1 held / 0), an axis ("LX" "LY" "RX" "RY": -1 .. 1 with the dead zone, "LT" "RT": 0 .. 1) or one of
                            CONNECTED (-1 / 0), BUTTONS / PRESSED / RELEASED (the buttons added up as bits; PRESSED and RELEASED are latched since the last call), COUNT (the pads
                            plugged in) and EVENTS (a counter that ON JOY watches), DEADZONE (the setting). player is 1..4 ("Illegal argument" otherwise, except for COUNT and EVENTS);
                            a player without a pad reads 0. An unknown name is "Illegal argument". The state is joy.h (no host callback).
    0001 10000011       JOYD - set the dead zone ( d -- ) C=0 P=0
                            JOY DEADZONE d: 0 .. 0.9 for all pads, else "Illegal argument".
    0001 10000100       FRAM - wait for the screen refresh ( n -- ) C=0 P=0
                            FRAME n: waits until n more frames have begun (the host's frame counter, GFX("FRAME"); the console host counts 60 a second); n = 0 returns at once, 1 is the next refresh.
                            Like WAIT it gives way to timer handlers and stops with Break; n is 0 .. 3600, else "Illegal argument".
    0001 10000101       JOYS - a game controller text ( name player -- s ) C=0 P=0
                            JOY$(name$, player): "NAME" is the pad's name ("" for a player without a pad); other names are "Illegal argument"; player as for JOYQ.
    0001 10000110       KEYS - a key event text ( name -- s ) C=0 P=0
                            KEY$("EVENT"): the oldest key event that has not been read: "+A" (the key went down) or "-A" (it was let go), the name as KEY("name") knows it ("A", "SPACE", "LEFT", "F5",
                            "LSHIFT" ...); "" if there is none. The window queues the events (64 at most, a key repeat is none) while a program runs; other names are "Illegal argument";
                            without a host that has key events (the console host) it is the error "KEY is not available in this host".
    0001 10000111       LIBS - list libraries ( name -- ) C=0 P=0
                            LIBRARIES [name$]: the empty string lists the libraries of the last compile (name, prefix, file); a name lists the PROCs, FUNCs and LABELs that library defines.
                            The host does it through vm_t.libraries; without one it is the error "LIBRARIES is not available".
    0001 10001011       CLPG - CLIPBOARD$ ( -- text ) C=0 P=0
                            The text on the clipboard (the system's through the host's clipget callback, else the internal clipboard of clipboard.h; ISO-8859-15,
                            LF line ends; empty if there is none; "String too long" over 65535 bytes).
    0001 10001100       CLPS - CLIPBOARD a$ ( text -- ) C=0 P=0
                            Puts the text on the clipboard (the host's clipset callback, else the internal clipboard).
    0001 10001110       RTRP - plain RETURN inside a PROC / FUNC ( -- ) C=0 P=0
                            A GOSUB made in the body of the procedure that has not returned yet (the return stack holds more than the call's own two entries: the return
                            address and the context) is returned from like JUMP: the address is pulled and execution goes on there. Otherwise the instruction does nothing
                            and the next instruction (a BRIA to the end of the procedure, as for EXIT PROC) leaves the procedure. The compiler emits RTRP + BRIA for every
                            plain RETURN in a PROC / FUNC / multi-line DEF FN; in the main program a plain RETURN stays a JUMP.
    0001 10001101       TOOL - run a tool ( name [arg] -- ) C=0 P=1
                            TOOL name$ [, arg$]: runs the tool (a BASIC program of the tools folder) in a fresh state and comes back when it ends: the stored program, its
                            variables and the CONT state stay as they were. Parameter 0: the name only, 1: the argument is on the stack, too (the tool reads it as ARG$(1)).
                            The host does it through vm_t.tool, which returns 0 or an error text; without such a callback (the console host) it is the error
                            "TOOL is not available in the console host".
    0001 10001010       FMTS - FORMAT$ ( value format -- text ) C=0 P=1
                            FORMAT$(value, format$): the value in the first field of a PRINT USING format, with the literal text around it (in front of the field and
                            up to the next one behind it). Parameter 0: the value is a number, 1: a string. Same errors as PRINT USING.
    0001 10001001       PUSG - PRINT USING ( format -- ) C=0 P=1
                            Parameter 0: begins a formatted PRINT (the format string is taken from the stack; at most 255 bytes, else "Illegal argument");
                            the PNUM / PSTR that follow with the parameter bit PRTARG_USING put each value into the next field of the format (the format
                            starts again when it is used up) and the literal text around the fields; "Type mismatch" if a value does not fit the kind of
                            field, "Illegal argument" if the format has no field. Parameter 1: ends it (prints the literal text behind the last field that was used).
    0001 10011000       ABAS - set the lower bound of an array (param=varoffs) ( l -- ) C=0 P=1
                            OPTION BASE a(), l: the lowest subscript of every dimension of the array becomes l (the elements stay where they are, only their subscripts change).
    0001 10010111       RDIM - resize an array (param=varoffs) ( d1 .. dn n -- ) C=0 P=1
                            REDIM a(d1, ..) (roadmap item 26): a dynamic array (DIM a(DYNAMIC)) gets exactly d1 used elements (new ones 0 / "", the storage grows to d1 at least; fewer
                            elements free the rest); a static array gets the new sizes (one per dimension, the same number as before), the elements that exist in both shapes keep their
                            values, the others are 0 / "". "Illegal argument" for a size of 0 (static), "Array too large", "Wrong number of subscripts",
                            "Cannot resize an array that is a parameter now" while a PROC / FUNC has the array as its parameter.
    0001 10010110       ALBD - lower bound of an array dimension (param=varoffs) ( d -- n ) C=0 P=1
                            LBOUND(a(), d): the lowest subscript of dimension d (OPTION BASE, 0 by default). ABND gives the highest one (lower bound + elements - 1).
    0001 10010101       FILX - whole files ( name [a append] -- s | ) C=0 P=1
                            Parameter 3: SHELLSTATUS ( -- n ) (roadmap item 114): the exit status (0 .. 255; 128 + n when a signal ended it) of the last shell command run by a backtick literal
                            (SHEX) or by OPEN "sh:...", known when the channel is closed; -1 before the first.
                            Roadmap item 111. Parameter 0: READFILE$(name) ( name -- s ): the whole file (through the I/O drivers and the security policy, like LOAD), at most 65535 bytes else
                            "String too long". Parameter 1: WRITEFILE name, a ( name a -- ) writes the string as the whole file (it is truncated); parameter 2: WRITEFILE name, a, append
                            ( name a append -- ): append <> 0 writes behind the end of the file. Errors are the I/O errors of OPEN ("File not found", "Permission denied", ...).
    0001 10010100       SORT - sort an array in place (param=varoffs) ( desc first last -- ) C=0 P=1
                            Roadmap item 109. Sorts the elements with the flat (row-major) indices first .. last (last -1: to the end; both clipped to the array) in ascending order, or
                            descending when desc is not 0: numbers by value, strings by bytes. Not stable. "Not an array" for a plain variable.
    0001 10010011       ABND - upper bound of an array dimension (param=varoffs) ( d -- n ) C=0 P=1
                            The highest index of dimension d (1 = the first); d = 0 gives the number of dimensions. "Subscript out of range" for d above the number of dimensions.
    0001 10010010       STRX - string helpers ( args -- s | n ) C=0 P=1
                            Roadmap item 108. The parameter is op * 16 + the number of arguments. Op 0 UPPER$(s), 1 LOWER$(s) ( s -- s ): case of ASCII and the Latin-9 letters; 2 TRIM$(s), 3 LTRIM$(s),
                            4 RTRIM$(s) ( s -- s ): blanks, tabs, CR and LF removed at both / the left / the right end; 5 REPLACE$(s, old, new [, count]) ( s old new [count] -- s ): every old (the first count
                            when count > 0) replaced by new, an empty old is "Illegal argument", a result above 65535 bytes "String too long"; 6 SEGMENT$(s, n, sep) ( s n sep -- s ): the n-th (from 1) piece of s
                            between the separator sep (a string, not empty), "" beyond the last; 7 SEGMENTS(s, sep) ( s sep -- n ): the number of pieces, separators + 1;
                            8 UNESCAPE$(s) ( s -- s ): \n \r \t \a \b \f \v \e \0 \\ \" \' and \xHH (two hex digits) become the characters, any other escape is "Illegal argument".
                            Op 9 EVAL (roadmap item 118; the parameter is 9 * 16 + the kind: 0 EVAL(e$) ( s -- n ), 1 EVAL%(e$) ( s -- n ) rounded to an integer within 32 bits (halves away from zero,
                            "Overflow"), 2 EVAL$(e$) ( s -- s )): the string (no zero byte) is compiled by the host (vm_t.eval) to the end of the code segment, as one number / string expression of the
                            running program (its variables, arrays, DEF FN and FUNC; names are global, a library's prefix is not added), followed by a NOP, and run nested up to that NOP; then the code and
                            data segments are cut back to what they were. A text that is no expression is an error of the EVAL instruction with the compiler's message ("Add expression expected" ...), a
                            run time error in the expression is one of the EVAL, too (ON ERROR catches it, RESUME goes back to the statement of the EVAL); "EVAL nested too deeply" at 16 levels,
                            "EVAL is not available" without a host callback. END / a request in a function the text calls ends the run.
    0001 10010001       REX - regular expressions ( args -- n | s ) C=0 P=1
                            Roadmap item 115 (rex.[ch], POSIX regcomp / regexec). The parameter is op * 16 + the number of arguments. Op 0: REMATCH(s, re [, start [, flags]]) ( s re [start [flags]] -- n ):
                            the position (1 = first byte) of the first match at or after start (1 by default), 0 if none; the groups are kept. Op 1: REGROUP$(n) ( n -- s ): group n (0 .. 9) of the last
                            match, empty if it did not take part. Op 2: REREPLACE$(s, re, new [, flags]) ( s re new [flags] -- s ): the first (flag g: every) match replaced; \1 .. \9 and & in new.
                            Op 3: REGROUPS ( -- n ): the number of groups of the last successful REMATCH, -1 after a failed one. Flags: i n b g. A bad pattern or flag is "Illegal argument" or
                            "Bad regular expression: ...", a result above 65535 bytes "String too long". Binary safe subject; the pattern may not hold a zero byte.
    0001 10010000       INSS - the definition of an instrument ( n -- s ) C=0 P=0
                            INSTRUMENT$(n): the definition string of instrument n (0..63) as it is now (the program's own or the factory one), in the form
                            mml_inst_string() writes and INSTRUMENT n, a$ reads back; 0..3 give only "NAME SINE" etc. (the basic waves are not definable). Else "Illegal argument".
    0001 10001111       INSR - search in a string ( [start] hay needle -- n ) C=0 P=1
                            INSTR([start,] hay$, needle$): the position (1 = first byte) of the first needle in hay at or after start, 0 if it is not there. Parameter 0: no start (it is 1);
                            parameter 1: start is the first of the three values. start < 1 is "Illegal argument", start beyond the end of hay gives 0; an empty needle is found at start
                            (if start is within hay). Binary safe (zero bytes are ordinary bytes), case sensitive.
    0001 10001000       EXST - does a file exist ( name -- n ) C=0 P=0
                            EXISTS(name$): -1 if the name can be opened for reading through the I/O drivers (a "driver:" prefix works, ADDRESS names the default driver; no extension search: the name is taken as it is), else 0. An empty name is 0, not an error;
                            it never raises a file error (that is what it is for: ON ERROR + RESUME does not work inside a PROC or FUNC).
    COLT with the parameter bit 32: ON UI OFF (32) / GOSUB (33) / GOTO (34): a handler for the events of the UI widgets.
    COLT with the parameter bit 16: ON KEY OFF (16) / GOSUB (17) / GOTO (18): a handler for the key events (the bit 8 is ON JOY, 4 is ON MOUSE).
    COLT with the parameter bit 8: ON JOY OFF (8) / GOSUB (9) / GOTO (10) (the bit 4 is ON MOUSE).
    MATH kinds 14..16: CEIL, LOG2, LOG10 (kind 1, INT, is FLOOR as well); 17..24: ASN, ACS (angle in the unit of DEG / RAD / GRAD), SINH, COSH, TANH, ASINH, ACOSH, ATANH;
    25: CINT (round half away from zero, "Overflow" outside 32 bits), 26: CDBL (the number itself), 27: TIMER (no argument: seconds since the VM was created, with fractions, like PI it pushes a value).

    0001 01111110       MTH2 - numeric function of two numbers ( x y -- z ) C=0 P=1
                            Parameter 1 = MIN, 2 = MAX, 3 = ATAN2 (y = the first argument, x = the second; the angle is in the unit of DEG / RAD / GRAD), 4 = ROUND (x rounded to y decimals, halves away from zero; y < 0 rounds to tens, hundreds ...).
    0001 01111111       STRN - repeat a character ( n c -- s ) C=0 P=1
                            STRING$(n, c) and SPACE$(n). Parameter 0: c is a character code 0..255; 1: c is a string, its first byte is repeated
                            (an empty string is "Illegal argument"); 2: SPACE$, the stack holds n only. n is 0..65535, else "Illegal argument".

*/

#define INS_NODATA      UINT32_C(0XFFFFFFFF)
#define INSF_P          UINT8_C(0X80)
#define INSF_C          UINT8_C(0X40)
#define MKINS_C(x)      ( ((x) & UINT8_C(1)) << UINT8_C(6) )
#define INSF_E          UINT8_C(0X20)
#define INSF_W          UINT8_C(0X10)
#define INSM_I          UINT8_C(0X0F)
#define MKINS_I(x)      ((x) & INSM_I)
#define INS_BRK         MKINS_I(0)
#define INS_NOP         MKINS_I(1)
#define INS_PHPA        MKINS_I(2)
#define INS_PHPA_C      ( INS_PHPA | INSF_C )
#define INS_PHPA_D      INS_PHPA
#define INS_PHIM        MKINS_I(3)
#define INS_BRIA        MKINS_I(4)
#define INS_BRIR        MKINS_I(5)
#define INS_JPCC        MKINS_I(6)
#define INS_JUMP        MKINS_I(7)
#define INS_DROP        MKINS_I(8)
#define INS_LINE        MKINS_I(9)
#define INS_LAN         MKINS_I(10)
#define INS_LIAN        MKINS_I(11)
#define INS_LUAN        MKINS_I(12)
#define INS_LAS         MKINS_I(13)
#define INS_FRES        MKINS_I(14)

#define INS_NEG         UINT16_C(0X010)
#define INS_NOT         UINT16_C(0X011)
#define INS_LSH         UINT16_C(0X012)
#define INS_RSH         UINT16_C(0X013)
#define INS_ADD         UINT16_C(0X014)
#define INS_SUB         UINT16_C(0X015)
#define INS_MUL         UINT16_C(0X016)
#define INS_DIV         UINT16_C(0X017)
#define INS_AND         UINT16_C(0X018)
#define INS_NAND        UINT16_C(0X019)
#define INS_OR          UINT16_C(0X01A)
#define INS_NOR         UINT16_C(0X01B)
#define INS_XOR         UINT16_C(0X01C)
#define INS_XNOR        UINT16_C(0X01D)
#define INS_POW         UINT16_C(0X01E)
#define INS_CON         UINT16_C(0X01F)
#define INS_CNEQ        UINT16_C(0X020)
#define INS_CNNE        UINT16_C(0X021)
#define INS_CNGE        UINT16_C(0X022)
#define INS_CNLE        UINT16_C(0X023)
#define INS_CNGT        UINT16_C(0X024)
#define INS_CNLT        UINT16_C(0X025)
#define INS_CSEQ        UINT16_C(0X026)
#define INS_CSNE        UINT16_C(0X027)
#define INS_CSGE        UINT16_C(0X028)
#define INS_CSLE        UINT16_C(0X029)
#define INS_CSGT        UINT16_C(0X02A)
#define INS_CSLT        UINT16_C(0X02B)
#define INS_RRNV        UINT16_C(0X100)
#define INS_RRIV        UINT16_C(0X101)
#define INS_RRSV        UINT16_C(0X102)
#define INS_RRLV        UINT16_C(0X103)
#define INS_RNAE        UINT16_C(0X104)
#define INS_RIAE        UINT16_C(0X105)
#define INS_RSAE        UINT16_C(0X106)
#define INS_WRNV        UINT16_C(0X108)
#define INS_WRIV        UINT16_C(0X109)
#define INS_WRSV        UINT16_C(0X10A)
#define INS_WRLV        UINT16_C(0X10B)
#define INS_WNAE        UINT16_C(0X10C)
#define INS_WIAE        UINT16_C(0X10D)
#define INS_WSAE        UINT16_C(0X10E)
#define INS_SHEX        UINT16_C(0X110)
#define INS_CALF        UINT16_C(0X112)
#define INS_RETF        UINT16_C(0X113)
#define INS_GADC        UINT16_C(0X114)
#define INS_GFAC        UINT16_C(0X115)
#define INS_ERAS        UINT16_C(0X116)
#define INS_RDNM        UINT16_C(0X117)
#define INS_TI          UINT16_C(0X118)
#define INS_INKY        UINT16_C(0X119)
#define INS_ASC         UINT16_C(0X11A)
#define INS_VAL         UINT16_C(0X11B)
#define INS_FRE         UINT16_C(0X11C)
#define INS_LEN         UINT16_C(0X11D)
#define INS_RDST        UINT16_C(0X11E)
#define INS_RSTR        UINT16_C(0X11F)
#define INS_BINS        UINT16_C(0X120)
#define INS_QUAS        UINT16_C(0X121)
#define INS_OCTS        UINT16_C(0X122)
#define INS_HEXS        UINT16_C(0X123)
#define INS_DECS        UINT16_C(0X124)
#define INS_STRS        UINT16_C(0X125)
#define INS_CHRS        UINT16_C(0X126)
#define INS_LFTS        UINT16_C(0X128)
#define INS_RGTS        UINT16_C(0X129)
#define INS_MIDS        UINT16_C(0X12A)
#define INS_SLFT        UINT16_C(0X12C)
#define INS_SRGT        UINT16_C(0X12D)
#define INS_SMID        UINT16_C(0X12E)
#define INS_SAVE        UINT16_C(0X130)
#define INS_PCHN        UINT16_C(0X131)
#define INS_PNUM        UINT16_C(0X132)
#define INS_PSTR        UINT16_C(0X133)
#define INS_INPL        UINT16_C(0X134)
#define INS_INPN        UINT16_C(0X135)
#define INS_INPS        UINT16_C(0X136)
#define INS_INPE        UINT16_C(0X137)
#define INS_GETK        UINT16_C(0X138)
#define INS_LOAD        UINT16_C(0X139)
#define INS_RUNP        UINT16_C(0X13A)
#define INS_LIST        UINT16_C(0X13B)
#define INS_NEW         UINT16_C(0X13C)
#define INS_CLR         UINT16_C(0X13D)
#define INS_DELE        UINT16_C(0X13E)
#define INS_RENM        UINT16_C(0X13F)
#define INS_EDIT        UINT16_C(0X140)
#define INS_MON         UINT16_C(0X141)
#define INS_SND         UINT16_C(0X142)
#define INS_PLNG        UINT16_C(0X143)
#define INS_WAIT        UINT16_C(0X144)
#define INS_MRG         UINT16_C(0X145)
#define INS_CHN         UINT16_C(0X146)
#define INS_FILS        UINT16_C(0X147)
#define INS_TMR         UINT16_C(0X148)
#define INS_TMRO        UINT16_C(0X149)
#define INS_RMN         UINT16_C(0X14A)
#define INS_HLT         UINT16_C(0X14B)
#define PRTARG_USING    UINT16_C(0X0020)    // parameter bit of PNUM / PSTR: the value goes into the next field of the PRINT USING format
#define PRTARG_WRITE    UINT16_C(0X0010)    // parameter bit of PNUM / PSTR: WRITE format (quoted strings, "," for a separator)
#define INS_OPEN        UINT16_C(0X14C)
#define INS_CLOS        UINT16_C(0X14D)
#define INS_INPW        UINT16_C(0X14E)
#define INS_EOFN        UINT16_C(0X14F)
#define INS_LOFN        UINT16_C(0X150)
#define INS_LOCN        UINT16_C(0X151)
#define INS_INPD        UINT16_C(0X152)
#define INS_ADDR        UINT16_C(0X153)
#define INS_ADRS        UINT16_C(0X154)
#define INS_FOP         UINT16_C(0X155)
#define INS_FLD         UINT16_C(0X156)
#define INS_LRS         UINT16_C(0X157)
#define INS_REC         UINT16_C(0X158)
#define INS_ERRT        UINT16_C(0X159)
#define INS_ERL         UINT16_C(0X15A)
#define INS_ERRS        UINT16_C(0X15B)
#define INS_PACK        UINT16_C(0X15C)
#define INS_UNPK        UINT16_C(0X15D)
#define INS_GFXC        UINT16_C(0X15E)
#define INS_GFXQ        UINT16_C(0X15F)
#define INS_DSGN        UINT16_C(0X160)
#define INS_DROW        UINT16_C(0X161)
#define INS_COLT        UINT16_C(0X162)
#define INS_IDIV        UINT16_C(0X163)
#define INS_MOD         UINT16_C(0X164)
#define INS_MATH        UINT16_C(0X165)
#define INS_RAND        UINT16_C(0X166)
#define INS_ANGM        UINT16_C(0X167)
#define INS_ACNT        UINT16_C(0X168)
#define INS_AFLT        UINT16_C(0X169)
#define INS_URSH        UINT16_C(0X16A)
#define INS_IMP         UINT16_C(0X16B)
#define INS_NIMP        UINT16_C(0X16C)
#define INS_DTIM        UINT16_C(0X16D)
#define INS_LOCL        UINT16_C(0X16E)
#define INS_RSM         UINT16_C(0X16F)
#define INS_STOP        UINT16_C(0X170)
#define INS_CONT        UINT16_C(0X171)
#define INS_TRON        UINT16_C(0X172)
#define INS_AUTO        UINT16_C(0X173)
#define INS_PEEK        UINT16_C(0X174)
#define INS_PEKS        UINT16_C(0X175)
#define INS_POKE        UINT16_C(0X176)
#define INS_BLD         UINT16_C(0X177)
#define INS_BYE         UINT16_C(0X178)
#define INS_ARGC        UINT16_C(0X179)
#define INS_ARGS        UINT16_C(0X17A)
#define INS_ENVS        UINT16_C(0X17B)
#define INS_BRKM        UINT16_C(0X17C)
#define INS_KEYD        UINT16_C(0X17D)
#define INS_MTH2        UINT16_C(0X17E)
#define INS_STRN        UINT16_C(0X17F)
#define INS_ERRN        UINT16_C(0X180)
#define INS_ERRR        UINT16_C(0X181)
#define INS_JOYQ        UINT16_C(0X182)
#define INS_JOYD        UINT16_C(0X183)
#define INS_FRAM        UINT16_C(0X184)
#define INS_JOYS        UINT16_C(0X185)
#define INS_KEYS        UINT16_C(0X186)
#define INS_LIBS        UINT16_C(0X187)
#define INS_EXST        UINT16_C(0X188)
#define INS_PUSG        UINT16_C(0X189)
#define INS_FMTS        UINT16_C(0X18A)
#define INS_CLPG        UINT16_C(0X18B)
#define INS_CLPS        UINT16_C(0X18C)
#define INS_TOOL        UINT16_C(0X18D)
#define INS_RTRP        UINT16_C(0X18E)
#define INS_INSR        UINT16_C(0X18F)
#define INS_INSS        UINT16_C(0X190)
#define INS_REX         UINT16_C(0X191)
#define INS_STRX        UINT16_C(0X192)
#define INS_ABND        UINT16_C(0X193)
#define INS_SORT        UINT16_C(0X194)
#define INS_FILX        UINT16_C(0X195)
#define INS_ALBD        UINT16_C(0X196)
#define INS_RDIM        UINT16_C(0X197)
#define INS_ABAS        UINT16_C(0X198)

#endif
