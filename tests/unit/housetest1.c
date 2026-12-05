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

#include "house.h"
#include "noise.h"

/*
Automated test of the house generator (house.[ch], no SDL): the 200 houses (types 1 .. 5, seeds 1 .. 40) that tools/house3d.bas makes are made again and compared field by
field (a table printed by the BASIC program: the sizes, the counts of rooms, doors, windows and furniture, a checksum over all of them, the stairs, the roof); the invariants
of 500 more houses (sizes, pitch, rooms inside the footprint, doors, windows on their walls, furniture inside its room, the annex, the bay window and the extension); and the
meshes (house_mesh): every triangle uses vertices of the mesh, nothing is NaN or outside the house's box, the counts of triangles by type, stage and level, the same house
twice gives the same mesh. Prints one line per failure; the exit status is the number of failures.
*/

static int failures = 0, cases = 0;

#define CHECK(cond) do { ++cases; if ( !(cond) ) { ++failures; printf( "FAIL line %d: %s\n", __LINE__, #cond ); } } while (0)

// type, seed, lx, dy, zr, ez, ss, nwin, nrm0, nrm1, ndor0, ndor1, nfu0, nfu1, checksum, int sx1, int sy1, plc, rfc, att, chx  (from tools/house3d.bas)
static const double ref[200][21] = {
    { 1, 1, 119, 100, 99, 66, 0, 20, 6, 5, 5, 4, 26, 18, 574796.5, 46, 40, 13, 28, 0, 37 },
    { 1, 2, 103, 94, 97, 66, 1, 20, 6, 5, 5, 4, 24, 17, 493625, 58, 38, 12, 27, 1, 49 },
    { 1, 3, 109, 90, 100, 61, 0, 20, 6, 5, 5, 4, 26, 17, 512022, 37, 33, 9, 27, 1, 56 },
    { 1, 4, 120, 99, 98, 64, 1, 20, 6, 5, 5, 4, 25, 18, 552973, 65, 43, 11, 28, 0, 59 },
    { 1, 5, 110, 100, 94, 65, 1, 20, 6, 5, 5, 4, 27, 18, 536253.5, 58, 40, 9, 27, 1, 67 },
    { 1, 6, 110, 95, 99, 61, 0, 20, 6, 5, 5, 4, 26, 18, 543637, 41, 33, 13, 28, 1, 68 },
    { 1, 7, 113, 86, 97, 63, 0, 20, 6, 5, 5, 4, 26, 18, 530390.5, 42, 26, 10, 27, 0, 44 },
    { 1, 8, 113, 89, 91, 62, 0, 20, 6, 5, 5, 4, 26, 16, 506758, 45, 33, 9, 26, 0, 64 },
    { 1, 9, 110, 80, 92, 66, 1, 20, 6, 5, 5, 4, 26, 16, 476563, 61, 24, 8, 28, 0, 57 },
    { 1, 10, 110, 85, 100, 60, 0, 20, 6, 5, 5, 4, 25, 18, 498136.5, 40, 23, 8, 28, 1, 44 },
    { 1, 11, 111, 83, 90, 63, 0, 20, 6, 5, 5, 4, 25, 18, 512434, 45, 25, 9, 27, 1, 43 },
    { 1, 12, 103, 82, 99, 65, 0, 20, 6, 5, 5, 4, 19, 18, 460725.5, 34, 22, 11, 26, 1, 33 },
    { 1, 13, 117, 81, 91, 66, 1, 20, 6, 5, 5, 4, 24, 18, 506285, 62, 22, 13, 27, 0, 66 },
    { 1, 14, 118, 85, 99, 66, 1, 20, 6, 5, 5, 4, 25, 18, 521759, 59, 25, 11, 28, 0, 34 },
    { 1, 15, 117, 86, 89, 64, 0, 20, 6, 5, 5, 4, 24, 18, 509552.5, 44, 29, 11, 26, 0, 58 },
    { 1, 16, 117, 93, 92, 65, 0, 20, 6, 5, 5, 4, 25, 18, 523970.5, 42, 34, 13, 28, 1, 57 },
    { 1, 17, 112, 98, 98, 60, 0, 20, 6, 5, 5, 4, 25, 18, 539005.5, 40, 37, 8, 27, 0, 62 },
    { 1, 18, 103, 88, 93, 61, 1, 20, 6, 5, 5, 4, 27, 15, 494315, 56, 31, 8, 27, 1, 26 },
    { 1, 19, 112, 93, 100, 65, 1, 20, 6, 5, 5, 4, 26, 18, 513278.5, 60, 34, 10, 26, 1, 50 },
    { 1, 20, 106, 91, 92, 66, 0, 20, 6, 5, 5, 4, 19, 18, 468064, 35, 33, 9, 28, 1, 34 },
    { 1, 21, 100, 80, 87, 60, 0, 20, 6, 5, 5, 4, 24, 17, 463195.5, 40, 22, 9, 28, 1, 47 },
    { 1, 22, 114, 100, 92, 60, 1, 20, 6, 5, 5, 4, 25, 18, 557231.5, 62, 44, 9, 28, 1, 53 },
    { 1, 23, 107, 88, 91, 64, 1, 20, 6, 5, 5, 4, 26, 17, 507248, 58, 28, 13, 27, 0, 45 },
    { 1, 24, 103, 88, 89, 62, 1, 20, 6, 5, 5, 4, 25, 17, 497831, 54, 28, 13, 28, 1, 40 },
    { 1, 25, 107, 95, 90, 61, 1, 20, 6, 5, 5, 4, 25, 18, 510605, 58, 37, 10, 26, 1, 69 },
    { 1, 26, 106, 88, 87, 63, 1, 20, 6, 5, 5, 4, 27, 18, 525171, 59, 31, 9, 28, 0, 53 },
    { 1, 27, 112, 96, 91, 62, 1, 20, 6, 5, 5, 4, 27, 17, 543555.5, 58, 38, 13, 27, 0, 64 },
    { 1, 28, 105, 81, 89, 60, 1, 20, 6, 5, 5, 4, 18, 17, 424055, 58, 20, 8, 26, 1, 26 },
    { 1, 29, 107, 84, 94, 64, 1, 20, 6, 5, 5, 4, 27, 16, 484950.5, 57, 28, 13, 28, 1, 51 },
    { 1, 30, 109, 83, 98, 60, 1, 20, 6, 5, 5, 4, 26, 17, 487093, 58, 25, 11, 28, 0, 70 },
    { 1, 31, 107, 85, 91, 66, 1, 20, 6, 5, 5, 4, 25, 17, 482145.5, 59, 26, 10, 28, 1, 39 },
    { 1, 32, 103, 94, 91, 62, 0, 20, 6, 5, 5, 4, 25, 18, 511820.5, 38, 32, 11, 26, 0, 25 },
    { 1, 33, 104, 81, 96, 61, 0, 20, 6, 5, 5, 4, 25, 17, 468553.5, 38, 22, 8, 27, 1, 67 },
    { 1, 34, 119, 97, 100, 62, 1, 20, 6, 5, 5, 4, 26, 18, 549114.5, 67, 41, 12, 26, 0, 77 },
    { 1, 35, 113, 94, 99, 63, 1, 20, 6, 5, 5, 4, 27, 18, 548218, 64, 36, 13, 28, 0, 62 },
    { 1, 36, 104, 87, 92, 64, 1, 20, 6, 5, 5, 4, 25, 18, 491134, 53, 30, 12, 26, 0, 29 },
    { 1, 37, 111, 98, 98, 66, 1, 20, 6, 5, 5, 4, 26, 18, 533855, 58, 36, 9, 28, 0, 51 },
    { 1, 38, 118, 86, 85, 60, 1, 20, 6, 5, 5, 4, 25, 18, 513505.5, 58, 28, 11, 26, 1, 65 },
    { 1, 39, 112, 94, 95, 65, 1, 20, 6, 5, 5, 4, 27, 17, 542011.5, 62, 32, 9, 26, 1, 44 },
    { 1, 40, 108, 97, 93, 60, 0, 20, 6, 5, 5, 4, 24, 18, 542858, 43, 41, 12, 26, 1, 30 },
    { 2, 1, 119, 100, 99, 66, 0, 21, 7, 5, 5, 4, 30, 18, 624555.5, 46, 40, 13, 27, 0, 33 },
    { 2, 2, 103, 94, 93, 65, 1, 21, 7, 5, 5, 4, 30, 18, 574302, 58, 38, 9, 26, 1, 57 },
    { 2, 3, 109, 90, 93, 61, 0, 21, 7, 5, 5, 4, 28, 17, 555473, 37, 33, 11, 27, 0, 59 },
    { 2, 4, 120, 99, 97, 64, 1, 21, 7, 5, 5, 4, 30, 18, 633280, 65, 43, 9, 26, 0, 30 },
    { 2, 5, 110, 100, 92, 61, 1, 22, 7, 5, 5, 4, 30, 18, 606177.5, 58, 40, 13, 27, 1, 71 },
    { 2, 6, 110, 95, 99, 66, 0, 21, 7, 5, 5, 4, 30, 18, 600888, 41, 33, 13, 27, 1, 62 },
    { 2, 7, 113, 86, 90, 62, 0, 21, 7, 5, 5, 4, 30, 18, 584230.5, 42, 26, 10, 28, 0, 48 },
    { 2, 8, 113, 89, 88, 62, 0, 21, 7, 5, 5, 4, 31, 18, 604903, 45, 33, 9, 27, 0, 36 },
    { 2, 9, 110, 80, 94, 60, 1, 21, 7, 5, 5, 4, 30, 16, 536907, 61, 24, 13, 28, 1, 44 },
    { 2, 10, 110, 85, 98, 60, 0, 21, 7, 5, 5, 4, 29, 17, 562270.5, 40, 23, 10, 27, 0, 66 },
    { 2, 11, 111, 83, 93, 62, 0, 21, 7, 5, 5, 4, 30, 17, 567835, 45, 25, 13, 28, 1, 71 },
    { 2, 12, 103, 82, 86, 64, 0, 21, 7, 5, 5, 4, 23, 18, 506594.5, 34, 22, 10, 26, 0, 60 },
    { 2, 13, 117, 81, 95, 65, 1, 21, 7, 5, 5, 4, 28, 18, 553128, 62, 22, 8, 26, 1, 35 },
    { 2, 14, 118, 85, 98, 64, 1, 21, 7, 5, 5, 4, 29, 17, 569363, 59, 25, 9, 26, 0, 43 },
    { 2, 15, 117, 86, 88, 64, 0, 21, 7, 5, 5, 4, 31, 18, 582617.5, 44, 29, 10, 28, 0, 43 },
    { 2, 16, 117, 93, 97, 66, 0, 21, 7, 5, 5, 4, 29, 18, 602125.5, 42, 34, 8, 27, 1, 65 },
    { 2, 17, 112, 98, 92, 60, 0, 21, 7, 5, 5, 4, 29, 18, 607934.5, 40, 37, 13, 26, 0, 33 },
    { 2, 18, 103, 88, 91, 60, 1, 21, 7, 5, 5, 4, 29, 17, 560614, 56, 31, 11, 26, 1, 49 },
    { 2, 19, 112, 93, 89, 63, 1, 21, 7, 5, 5, 4, 31, 16, 593283.5, 60, 34, 11, 26, 1, 51 },
    { 2, 20, 106, 91, 98, 61, 0, 21, 7, 5, 5, 4, 22, 17, 507420, 35, 33, 12, 26, 1, 60 },
    { 2, 21, 100, 80, 98, 61, 0, 21, 7, 5, 5, 4, 29, 17, 527057.5, 40, 22, 9, 26, 1, 52 },
    { 2, 22, 114, 100, 98, 61, 1, 22, 7, 5, 5, 4, 30, 18, 612206.5, 62, 44, 10, 28, 0, 65 },
    { 2, 23, 107, 88, 94, 65, 1, 21, 7, 5, 5, 4, 30, 17, 569608, 58, 28, 8, 27, 0, 45 },
    { 2, 24, 103, 88, 100, 66, 1, 21, 7, 5, 5, 4, 30, 18, 547098, 54, 28, 12, 28, 1, 66 },
    { 2, 25, 107, 95, 90, 63, 1, 21, 7, 5, 5, 4, 29, 18, 560743, 58, 37, 8, 26, 0, 51 },
    { 2, 26, 106, 88, 96, 62, 1, 21, 7, 5, 5, 4, 29, 18, 554790, 59, 31, 8, 28, 0, 42 },
    { 2, 27, 112, 96, 95, 66, 1, 22, 7, 5, 5, 4, 30, 18, 589056.5, 58, 38, 13, 26, 0, 39 },
    { 2, 28, 105, 81, 87, 60, 1, 21, 7, 5, 5, 4, 31, 17, 536538, 58, 20, 9, 28, 1, 48 },
    { 2, 29, 107, 84, 96, 65, 1, 21, 7, 5, 5, 4, 29, 18, 556829.5, 57, 28, 13, 26, 0, 56 },
    { 2, 30, 109, 83, 99, 64, 1, 21, 7, 5, 5, 4, 29, 18, 551580, 58, 25, 8, 26, 0, 47 },
    { 2, 31, 107, 85, 100, 62, 1, 21, 7, 5, 5, 4, 29, 17, 554927.5, 59, 26, 8, 27, 0, 57 },
    { 2, 32, 103, 94, 91, 64, 0, 21, 7, 5, 5, 4, 31, 18, 573713.5, 38, 32, 11, 26, 0, 26 },
    { 2, 33, 104, 81, 93, 60, 0, 21, 7, 5, 5, 4, 29, 17, 529997.5, 38, 22, 10, 26, 0, 55 },
    { 2, 34, 119, 97, 92, 65, 1, 21, 7, 5, 5, 4, 31, 18, 619098.5, 67, 41, 12, 28, 0, 36 },
    { 2, 35, 113, 94, 97, 66, 1, 21, 7, 5, 5, 4, 30, 18, 607797, 64, 36, 12, 28, 0, 37 },
    { 2, 36, 104, 87, 87, 65, 1, 21, 7, 5, 5, 4, 30, 18, 534535, 53, 30, 8, 26, 0, 42 },
    { 2, 37, 111, 98, 100, 61, 1, 21, 7, 5, 5, 4, 30, 18, 599940, 58, 36, 9, 26, 1, 36 },
    { 2, 38, 118, 86, 87, 64, 1, 22, 7, 5, 5, 4, 29, 18, 595629.5, 58, 28, 8, 26, 1, 74 },
    { 2, 39, 112, 94, 85, 61, 1, 21, 7, 5, 5, 4, 31, 18, 593209.5, 62, 32, 13, 28, 1, 61 },
    { 2, 40, 108, 97, 93, 65, 0, 21, 7, 5, 5, 4, 29, 17, 589936, 43, 41, 11, 27, 0, 49 },
    { 3, 1, 119, 100, 99, 66, 0, 20, 6, 5, 5, 4, 26, 18, 574796.5, 46, 40, 13, 28, 0, 37 },
    { 3, 2, 103, 94, 97, 66, 1, 20, 6, 5, 5, 4, 24, 17, 493625, 58, 38, 12, 27, 1, 49 },
    { 3, 3, 109, 90, 100, 61, 0, 20, 6, 5, 5, 4, 26, 17, 512022, 37, 33, 9, 27, 1, 56 },
    { 3, 4, 120, 99, 98, 64, 1, 20, 6, 5, 5, 4, 25, 18, 552973, 65, 43, 11, 28, 0, 59 },
    { 3, 5, 110, 100, 94, 65, 1, 20, 6, 5, 5, 4, 27, 18, 536253.5, 58, 40, 9, 27, 1, 67 },
    { 3, 6, 110, 95, 99, 61, 0, 20, 6, 5, 5, 4, 26, 18, 543637, 41, 33, 13, 28, 1, 68 },
    { 3, 7, 113, 86, 97, 63, 0, 20, 6, 5, 5, 4, 26, 18, 530390.5, 42, 26, 10, 27, 0, 44 },
    { 3, 8, 113, 89, 91, 62, 0, 20, 6, 5, 5, 4, 26, 16, 506758, 45, 33, 9, 26, 0, 64 },
    { 3, 9, 110, 80, 92, 66, 1, 20, 6, 5, 5, 4, 26, 16, 476563, 61, 24, 8, 28, 0, 57 },
    { 3, 10, 110, 85, 100, 60, 0, 20, 6, 5, 5, 4, 25, 18, 498136.5, 40, 23, 8, 28, 1, 44 },
    { 3, 11, 111, 83, 90, 63, 0, 20, 6, 5, 5, 4, 25, 18, 512434, 45, 25, 9, 27, 1, 43 },
    { 3, 12, 103, 82, 99, 65, 0, 20, 6, 5, 5, 4, 19, 18, 460725.5, 34, 22, 11, 26, 1, 33 },
    { 3, 13, 117, 81, 91, 66, 1, 20, 6, 5, 5, 4, 24, 18, 506285, 62, 22, 13, 27, 0, 66 },
    { 3, 14, 118, 85, 99, 66, 1, 20, 6, 5, 5, 4, 25, 18, 521759, 59, 25, 11, 28, 0, 34 },
    { 3, 15, 117, 86, 89, 64, 0, 20, 6, 5, 5, 4, 24, 18, 509552.5, 44, 29, 11, 26, 0, 58 },
    { 3, 16, 117, 93, 92, 65, 0, 20, 6, 5, 5, 4, 25, 18, 523970.5, 42, 34, 13, 28, 1, 57 },
    { 3, 17, 112, 98, 98, 60, 0, 20, 6, 5, 5, 4, 25, 18, 539005.5, 40, 37, 8, 27, 0, 62 },
    { 3, 18, 103, 88, 93, 61, 1, 20, 6, 5, 5, 4, 27, 15, 494315, 56, 31, 8, 27, 1, 26 },
    { 3, 19, 112, 93, 100, 65, 1, 20, 6, 5, 5, 4, 26, 18, 513278.5, 60, 34, 10, 26, 1, 50 },
    { 3, 20, 106, 91, 92, 66, 0, 20, 6, 5, 5, 4, 19, 18, 468064, 35, 33, 9, 28, 1, 34 },
    { 3, 21, 100, 80, 87, 60, 0, 20, 6, 5, 5, 4, 24, 17, 463195.5, 40, 22, 9, 28, 1, 47 },
    { 3, 22, 114, 100, 92, 60, 1, 20, 6, 5, 5, 4, 25, 18, 557231.5, 62, 44, 9, 28, 1, 53 },
    { 3, 23, 107, 88, 91, 64, 1, 20, 6, 5, 5, 4, 26, 17, 507248, 58, 28, 13, 27, 0, 45 },
    { 3, 24, 103, 88, 89, 62, 1, 20, 6, 5, 5, 4, 25, 17, 497831, 54, 28, 13, 28, 1, 40 },
    { 3, 25, 107, 95, 90, 61, 1, 20, 6, 5, 5, 4, 25, 18, 510605, 58, 37, 10, 26, 1, 69 },
    { 3, 26, 106, 88, 87, 63, 1, 20, 6, 5, 5, 4, 27, 18, 525171, 59, 31, 9, 28, 0, 53 },
    { 3, 27, 112, 96, 91, 62, 1, 20, 6, 5, 5, 4, 27, 17, 543555.5, 58, 38, 13, 27, 0, 64 },
    { 3, 28, 105, 81, 89, 60, 1, 20, 6, 5, 5, 4, 18, 17, 424055, 58, 20, 8, 26, 1, 26 },
    { 3, 29, 107, 84, 94, 64, 1, 20, 6, 5, 5, 4, 27, 16, 484950.5, 57, 28, 13, 28, 1, 51 },
    { 3, 30, 109, 83, 98, 60, 1, 20, 6, 5, 5, 4, 26, 17, 487093, 58, 25, 11, 28, 0, 70 },
    { 3, 31, 107, 85, 91, 66, 1, 20, 6, 5, 5, 4, 25, 17, 482145.5, 59, 26, 10, 28, 1, 39 },
    { 3, 32, 103, 94, 91, 62, 0, 20, 6, 5, 5, 4, 25, 18, 511820.5, 38, 32, 11, 26, 0, 25 },
    { 3, 33, 104, 81, 96, 61, 0, 20, 6, 5, 5, 4, 25, 17, 468553.5, 38, 22, 8, 27, 1, 67 },
    { 3, 34, 119, 97, 100, 62, 1, 20, 6, 5, 5, 4, 26, 18, 549114.5, 67, 41, 12, 26, 0, 77 },
    { 3, 35, 113, 94, 99, 63, 1, 20, 6, 5, 5, 4, 27, 18, 548218, 64, 36, 13, 28, 0, 62 },
    { 3, 36, 104, 87, 92, 64, 1, 20, 6, 5, 5, 4, 25, 18, 491134, 53, 30, 12, 26, 0, 29 },
    { 3, 37, 111, 98, 98, 66, 1, 20, 6, 5, 5, 4, 26, 18, 533855, 58, 36, 9, 28, 0, 51 },
    { 3, 38, 118, 86, 85, 60, 1, 20, 6, 5, 5, 4, 25, 18, 513505.5, 58, 28, 11, 26, 1, 65 },
    { 3, 39, 112, 94, 95, 65, 1, 20, 6, 5, 5, 4, 27, 17, 542011.5, 62, 32, 9, 26, 1, 44 },
    { 3, 40, 108, 97, 93, 60, 0, 20, 6, 5, 5, 4, 24, 18, 542858, 43, 41, 12, 26, 1, 30 },
    { 4, 1, 119, 100, 99, 66, 0, 20, 6, 5, 5, 4, 26, 18, 574796.5, 46, 40, 13, 28, 0, 37 },
    { 4, 2, 103, 94, 97, 66, 1, 20, 6, 5, 5, 4, 24, 17, 493625, 58, 38, 12, 27, 1, 49 },
    { 4, 3, 109, 90, 100, 61, 0, 20, 6, 5, 5, 4, 26, 17, 512022, 37, 33, 9, 27, 1, 56 },
    { 4, 4, 120, 99, 98, 64, 1, 20, 6, 5, 5, 4, 25, 18, 552973, 65, 43, 11, 28, 0, 59 },
    { 4, 5, 110, 100, 94, 65, 1, 20, 6, 5, 5, 4, 27, 18, 536253.5, 58, 40, 9, 27, 1, 67 },
    { 4, 6, 110, 95, 99, 61, 0, 20, 6, 5, 5, 4, 26, 18, 543637, 41, 33, 13, 28, 1, 68 },
    { 4, 7, 113, 86, 97, 63, 0, 20, 6, 5, 5, 4, 26, 18, 530390.5, 42, 26, 10, 27, 0, 44 },
    { 4, 8, 113, 89, 91, 62, 0, 20, 6, 5, 5, 4, 26, 16, 506758, 45, 33, 9, 26, 0, 64 },
    { 4, 9, 110, 80, 92, 66, 1, 20, 6, 5, 5, 4, 26, 16, 476563, 61, 24, 8, 28, 0, 57 },
    { 4, 10, 110, 85, 100, 60, 0, 20, 6, 5, 5, 4, 25, 18, 498136.5, 40, 23, 8, 28, 1, 44 },
    { 4, 11, 111, 83, 90, 63, 0, 20, 6, 5, 5, 4, 25, 18, 512434, 45, 25, 9, 27, 1, 43 },
    { 4, 12, 103, 82, 99, 65, 0, 20, 6, 5, 5, 4, 19, 18, 460725.5, 34, 22, 11, 26, 1, 33 },
    { 4, 13, 117, 81, 91, 66, 1, 20, 6, 5, 5, 4, 24, 18, 506285, 62, 22, 13, 27, 0, 66 },
    { 4, 14, 118, 85, 99, 66, 1, 20, 6, 5, 5, 4, 25, 18, 521759, 59, 25, 11, 28, 0, 34 },
    { 4, 15, 117, 86, 89, 64, 0, 20, 6, 5, 5, 4, 24, 18, 509552.5, 44, 29, 11, 26, 0, 58 },
    { 4, 16, 117, 93, 92, 65, 0, 20, 6, 5, 5, 4, 25, 18, 523970.5, 42, 34, 13, 28, 1, 57 },
    { 4, 17, 112, 98, 98, 60, 0, 20, 6, 5, 5, 4, 25, 18, 539005.5, 40, 37, 8, 27, 0, 62 },
    { 4, 18, 103, 88, 93, 61, 1, 20, 6, 5, 5, 4, 27, 15, 494315, 56, 31, 8, 27, 1, 26 },
    { 4, 19, 112, 93, 100, 65, 1, 20, 6, 5, 5, 4, 26, 18, 513278.5, 60, 34, 10, 26, 1, 50 },
    { 4, 20, 106, 91, 92, 66, 0, 20, 6, 5, 5, 4, 19, 18, 468064, 35, 33, 9, 28, 1, 34 },
    { 4, 21, 100, 80, 87, 60, 0, 20, 6, 5, 5, 4, 24, 17, 463195.5, 40, 22, 9, 28, 1, 47 },
    { 4, 22, 114, 100, 92, 60, 1, 20, 6, 5, 5, 4, 25, 18, 557231.5, 62, 44, 9, 28, 1, 53 },
    { 4, 23, 107, 88, 91, 64, 1, 20, 6, 5, 5, 4, 26, 17, 507248, 58, 28, 13, 27, 0, 45 },
    { 4, 24, 103, 88, 89, 62, 1, 20, 6, 5, 5, 4, 25, 17, 497831, 54, 28, 13, 28, 1, 40 },
    { 4, 25, 107, 95, 90, 61, 1, 20, 6, 5, 5, 4, 25, 18, 510605, 58, 37, 10, 26, 1, 69 },
    { 4, 26, 106, 88, 87, 63, 1, 20, 6, 5, 5, 4, 27, 18, 525171, 59, 31, 9, 28, 0, 53 },
    { 4, 27, 112, 96, 91, 62, 1, 20, 6, 5, 5, 4, 27, 17, 543555.5, 58, 38, 13, 27, 0, 64 },
    { 4, 28, 105, 81, 89, 60, 1, 20, 6, 5, 5, 4, 18, 17, 424055, 58, 20, 8, 26, 1, 26 },
    { 4, 29, 107, 84, 94, 64, 1, 20, 6, 5, 5, 4, 27, 16, 484950.5, 57, 28, 13, 28, 1, 51 },
    { 4, 30, 109, 83, 98, 60, 1, 20, 6, 5, 5, 4, 26, 17, 487093, 58, 25, 11, 28, 0, 70 },
    { 4, 31, 107, 85, 91, 66, 1, 20, 6, 5, 5, 4, 25, 17, 482145.5, 59, 26, 10, 28, 1, 39 },
    { 4, 32, 103, 94, 91, 62, 0, 20, 6, 5, 5, 4, 25, 18, 511820.5, 38, 32, 11, 26, 0, 25 },
    { 4, 33, 104, 81, 96, 61, 0, 20, 6, 5, 5, 4, 25, 17, 468553.5, 38, 22, 8, 27, 1, 67 },
    { 4, 34, 119, 97, 100, 62, 1, 20, 6, 5, 5, 4, 26, 18, 549114.5, 67, 41, 12, 26, 0, 77 },
    { 4, 35, 113, 94, 99, 63, 1, 20, 6, 5, 5, 4, 27, 18, 548218, 64, 36, 13, 28, 0, 62 },
    { 4, 36, 104, 87, 92, 64, 1, 20, 6, 5, 5, 4, 25, 18, 491134, 53, 30, 12, 26, 0, 29 },
    { 4, 37, 111, 98, 98, 66, 1, 20, 6, 5, 5, 4, 26, 18, 533855, 58, 36, 9, 28, 0, 51 },
    { 4, 38, 118, 86, 85, 60, 1, 20, 6, 5, 5, 4, 25, 18, 513505.5, 58, 28, 11, 26, 1, 65 },
    { 4, 39, 112, 94, 95, 65, 1, 20, 6, 5, 5, 4, 27, 17, 542011.5, 62, 32, 9, 26, 1, 44 },
    { 4, 40, 108, 97, 93, 60, 0, 20, 6, 5, 5, 4, 24, 18, 542858, 43, 41, 12, 26, 1, 30 },
    { 5, 1, 119, 100, 99, 66, 0, 22, 7, 5, 5, 4, 31, 18, 658223.5, 46, 40, 13, 27, 0, 33 },
    { 5, 2, 103, 94, 93, 65, 1, 22, 7, 5, 5, 4, 31, 18, 609125, 58, 38, 9, 26, 1, 57 },
    { 5, 3, 109, 90, 93, 61, 0, 23, 7, 5, 5, 4, 29, 18, 615845, 37, 33, 11, 27, 0, 59 },
    { 5, 4, 120, 99, 97, 64, 1, 23, 7, 5, 5, 4, 31, 18, 668605, 65, 43, 9, 26, 0, 30 },
    { 5, 5, 110, 100, 92, 61, 1, 22, 7, 5, 5, 4, 31, 18, 636381.5, 58, 40, 13, 27, 1, 71 },
    { 5, 6, 110, 95, 99, 66, 0, 23, 7, 5, 5, 4, 31, 18, 650469, 41, 33, 13, 27, 1, 62 },
    { 5, 7, 113, 86, 90, 62, 0, 23, 7, 5, 5, 4, 31, 18, 648230.5, 42, 26, 10, 28, 0, 48 },
    { 5, 8, 113, 89, 88, 62, 0, 23, 7, 5, 5, 4, 32, 16, 610280, 45, 33, 9, 27, 0, 36 },
    { 5, 9, 110, 80, 94, 60, 1, 22, 7, 5, 5, 4, 31, 16, 559999, 61, 24, 13, 28, 1, 44 },
    { 5, 10, 110, 85, 98, 60, 0, 23, 7, 5, 5, 4, 30, 17, 611376.5, 40, 23, 10, 27, 0, 66 },
    { 5, 11, 111, 83, 93, 62, 0, 23, 7, 5, 5, 4, 31, 17, 593440, 45, 25, 13, 28, 1, 71 },
    { 5, 12, 103, 82, 86, 64, 0, 22, 7, 5, 5, 4, 24, 17, 538388.5, 34, 22, 10, 26, 0, 60 },
    { 5, 13, 117, 81, 95, 65, 1, 22, 7, 5, 5, 4, 29, 18, 592279, 62, 22, 8, 26, 1, 35 },
    { 5, 14, 118, 85, 98, 64, 1, 23, 7, 5, 5, 4, 30, 16, 611490, 59, 25, 9, 26, 0, 43 },
    { 5, 15, 117, 86, 88, 64, 0, 23, 7, 5, 5, 4, 32, 17, 615898.5, 44, 29, 10, 28, 0, 43 },
    { 5, 16, 117, 93, 97, 66, 0, 23, 7, 5, 5, 4, 30, 18, 660453.5, 42, 34, 8, 27, 1, 65 },
    { 5, 17, 112, 98, 92, 60, 0, 23, 7, 5, 5, 4, 30, 18, 666320.5, 40, 37, 13, 26, 0, 33 },
    { 5, 18, 103, 88, 91, 60, 1, 23, 7, 5, 5, 4, 30, 17, 578662, 56, 31, 11, 26, 1, 49 },
    { 5, 19, 112, 93, 89, 63, 1, 22, 7, 5, 5, 4, 32, 18, 639633.5, 60, 34, 11, 26, 1, 51 },
    { 5, 20, 106, 91, 98, 61, 0, 22, 7, 5, 5, 4, 23, 17, 554469, 35, 33, 12, 26, 1, 60 },
    { 5, 21, 100, 80, 98, 61, 0, 23, 7, 5, 5, 4, 30, 16, 539035.5, 40, 22, 9, 26, 1, 52 },
    { 5, 22, 114, 100, 98, 61, 1, 23, 7, 5, 5, 4, 31, 18, 646357.5, 62, 44, 10, 28, 0, 65 },
    { 5, 23, 107, 88, 94, 65, 1, 22, 7, 5, 5, 4, 31, 18, 591128, 58, 28, 8, 27, 0, 45 },
    { 5, 24, 103, 88, 100, 66, 1, 23, 7, 5, 5, 4, 31, 17, 590916, 54, 28, 12, 28, 1, 66 },
    { 5, 25, 107, 95, 90, 63, 1, 23, 7, 5, 5, 4, 30, 18, 595005, 58, 37, 8, 26, 0, 51 },
    { 5, 26, 106, 88, 96, 62, 1, 22, 7, 5, 5, 4, 30, 18, 585762, 59, 31, 8, 28, 0, 42 },
    { 5, 27, 112, 96, 95, 66, 1, 23, 7, 5, 5, 4, 31, 18, 649924.5, 58, 38, 13, 26, 0, 39 },
    { 5, 28, 105, 81, 87, 60, 1, 23, 7, 5, 5, 4, 32, 18, 580043, 58, 20, 9, 28, 1, 48 },
    { 5, 29, 107, 84, 96, 65, 1, 22, 7, 5, 5, 4, 30, 17, 592190.5, 57, 28, 13, 26, 0, 56 },
    { 5, 30, 109, 83, 99, 64, 1, 23, 7, 5, 5, 4, 30, 17, 584798, 58, 25, 8, 26, 0, 47 },
    { 5, 31, 107, 85, 100, 62, 1, 22, 7, 5, 5, 4, 30, 18, 590240.5, 59, 26, 8, 27, 0, 57 },
    { 5, 32, 103, 94, 91, 64, 0, 23, 7, 5, 5, 4, 32, 18, 614934.5, 38, 32, 11, 26, 0, 26 },
    { 5, 33, 104, 81, 93, 60, 0, 23, 7, 5, 5, 4, 30, 18, 561967.5, 38, 22, 10, 26, 0, 55 },
    { 5, 34, 119, 97, 92, 65, 1, 23, 7, 5, 5, 4, 32, 18, 657640.5, 67, 41, 12, 28, 0, 36 },
    { 5, 35, 113, 94, 97, 66, 1, 23, 7, 5, 5, 4, 31, 18, 637604, 64, 36, 12, 28, 0, 37 },
    { 5, 36, 104, 87, 87, 65, 1, 22, 7, 5, 5, 4, 31, 18, 592783, 53, 30, 8, 26, 0, 42 },
    { 5, 37, 111, 98, 100, 61, 1, 22, 7, 5, 5, 4, 31, 18, 644806, 58, 36, 9, 26, 1, 36 },
    { 5, 38, 118, 86, 87, 64, 1, 23, 7, 5, 5, 4, 30, 17, 623784.5, 58, 28, 8, 26, 1, 74 },
    { 5, 39, 112, 94, 85, 61, 1, 23, 7, 5, 5, 4, 32, 18, 638449.5, 62, 32, 13, 28, 1, 61 },
    { 5, 40, 108, 97, 93, 65, 0, 23, 7, 5, 5, 4, 30, 18, 630191, 43, 41, 11, 27, 0, 49 },
};

static double checksum( const house_t* h ) {
    double ck = 0;
    for ( int i = 0; i < h->nwin; ++i ) {
        const hwin_t* w = &h->win[i];
        ck += floor( w->pos * 10 ) * 7 + floor( w->w * 10 ) * 3 + w->sill * 11 + w->head * 13 + w->kind * 17 + w->side * 101 + w->floor * 1009;
    }
    for ( int f = 0; f < 2; ++f ) {
        for ( int i = 0; i < h->nfu[f]; ++i ) {
            const hfurn_t* u = &h->fu[f][i];
            ck += floor( u->x1 * 10 ) + floor( u->y1 * 10 ) * 3 + floor( u->x2 * 10 ) * 5 + floor( u->y2 * 10 ) * 7 + u->color * 11;
        }
    }
    for ( int f = 0; f < 2; ++f ) {
        for ( int i = 0; i < h->nrm[f]; ++i ) {
            const hroom_t* r = &h->rm[f][i];
            ck += r->x1 * 3 + r->y1 * 5 + r->x2 * 7 + r->y2 * 11 + r->type * 13 + r->color * 17;
        }
    }
    for ( int f = 0; f < 2; ++f ) {
        for ( int i = 0; i < h->ndor[f]; ++i ) {
            const hdoor_t* d = &h->dor[f][i];
            ck += d->axis * 19 + d->x * 23 + d->y * 29 + d->w * 31;
        }
    }
    return ck;
}

static void test_gen( void ) {
    house_t h;
    for ( int n = 0; n < 200; ++n ) {
        const double* r = ref[n];
        house_gen_basic( &h, (int) r[0], (int64_t) r[1] );
        int bad = 0;
        if ( h.lx != r[2] || h.dy != r[3] || h.zr != r[4] || h.ez != r[5] || h.ss != (int) r[6] || h.nwin != (int) r[7] ) { bad = 1; }
        if ( h.nrm[0] != (int) r[8] || h.nrm[1] != (int) r[9] || h.ndor[0] != (int) r[10] || h.ndor[1] != (int) r[11] || h.nfu[0] != (int) r[12] || h.nfu[1] != (int) r[13] ) { bad = 2; }
        if ( fabs( checksum( &h ) - r[14] ) > 1e-6 ) { bad = 3; }
        if ( (int) floor( h.sx1 ) != (int) r[15] || (int) floor( h.sy1 ) != (int) r[16] || h.plc != (int) r[17] || h.rfc != (int) r[18] || h.att != (int) r[19] || h.chx != r[20] ) { bad = 4; }
        if ( bad ) { printf( "type %d seed %d differs from the BASIC generator (%d)\n", (int) r[0], (int) r[1], bad ); }
        CHECK( bad == 0 );
    }
    // the invariants of 500 more houses
    int nf = 0;
    for ( int t = 1; t <= 5; ++t ) {
        for ( int s = 100; s < 200; ++s ) {
            house_gen( &h, t, s );
            int bad = 0;
            if ( h.zr > 100 || h.zr < h.ez + 8 || h.ez > h.flz[1] + 34 || h.zr < 85 ) { bad = 1; }
            if ( h.lx < 124 || h.lx > 148 || h.dy < 100 || h.dy > 124 ) { bad = 2; }
            int n0 = t == 2 || t == 5 ? 7 : 6;
            if ( h.nrm[0] != n0 || h.nrm[1] != 5 ) { bad = 3; }
            for ( int f = 0; f < 2; ++f ) {
                for ( int i = 0; i < h.nrm[f]; ++i ) {
                    const hroom_t* r = &h.rm[f][i];
                    if ( r->x2 <= r->x1 || r->y2 <= r->y1 ) { bad = 4; }
                    if ( r->type <= 9 && ( r->x1 < HOUSE_TW || r->y1 < HOUSE_TW || r->x2 > h.lx - HOUSE_TW || r->y2 > h.dy - HOUSE_TW ) ) { bad = 5; }
                }
                for ( int i = 0; i < h.nfu[f]; ++i ) {
                    bool in = false;
                    for ( int j = 0; j < h.nrm[f]; ++j ) {
                        const hroom_t* r = &h.rm[f][j];
                        if ( h.fu[f][i].x1 >= r->x1 - 0.01 && h.fu[f][i].x2 <= r->x2 + 0.01 && h.fu[f][i].y1 >= r->y1 - 0.01 && h.fu[f][i].y2 <= r->y2 + 0.01 ) { in = true; }
                    }
                    if ( !in ) { bad = 6; }
                }
            }
            for ( int i = 0; i < h.nwin; ++i ) {
                const hwin_t* w = &h.win[i];
                if ( w->w <= 0 || w->head <= w->sill || w->side < 0 || w->side > 9 ) { bad = 7; }
                if ( w->side < 2 && ( w->pos - w->w / 2 < 0 || w->pos + w->w / 2 > h.lx + h.ai + 4 ) ) { bad = 7; }
                if ( ( w->side == 4 || w->side == 5 || w->side == 6 ) != ( t == 2 && w->side >= 4 && w->side <= 6 ) ) { bad = 8; }
                if ( w->side >= 7 && t != 5 ) { bad = 8; }
                if ( w->side == 2 && fabs( w->pos - h.dy / 2 ) < 4 + w->w / 2 ) { bad = 11; }          // (no window behind the chimney on the west wall, owner 2026-12-04)
            }
            if ( t == 2 && ( h.ai < 45 || h.ai > 55 || h.ay < 50 || h.ay > 65 || h.rm[0][6].type != 10 ) ) { bad = 9; }
            if ( t == 5 && ( h.exx1 < HOUSE_TW + 4 || h.exx2 > h.lx - HOUSE_TW - 4 || h.rm[0][6].type != 11 || h.bw < 8 ) ) { bad = 9; }
            if ( h.wy - h.sy2 < 7.9 || h.sy1 < HOUSE_TW + 12 || h.sx2 - h.sx1 < 11.9 ) { bad = 10; }          // the stairs: a landing at the top, room for the doors at the foot, 1.2 m wide
            if ( bad ) { ++nf; printf( "house type %d seed %d fails check %d\n", t, s, bad ); }
        }
    }
    CHECK( nf == 0 );
    // the cheap size is the size of the house
    for ( int s = 1; s < 50; ++s ) { double a, b; house_gen( &h, 1 + s % 5, s ); house_size( 1 + s % 5, s, &a, &b ); CHECK( a == h.lx && b == h.dy ); }
    // the same seed, the same house
    house_t h2;
    house_gen( &h, 3, 77 ); house_gen( &h2, 3, 77 );
    CHECK( memcmp( &h, &h2, sizeof(h) ) == 0 );
    house_gen( &h2, 3, 78 );
    CHECK( memcmp( &h, &h2, sizeof(h) ) != 0 );
}

static void test_walk( void ) {
    house_t h;
    int nbad = 0, nh = 0, rooms = 0;
    for ( int t = 1; t <= 5; ++t ) {
        for ( int s = 1; s <= 400; ++s ) {
            house_gen( &h, t, s );
            int u = house_unreachable( &h );
            ++nh;
            if ( u != 0 ) { ++nbad; rooms += u; if ( nbad <= 10 ) { printf( "house type %d seed %d: %d room(s) cannot be reached\n", t, s, u ); } }
        }
    }
    printf( "walkable: %d of %d houses have a room one cannot reach (%d rooms)\n", nbad, nh, rooms );
    CHECK( nbad == 0 );
    // every house of the game has a cellar (owner, 2026-11-29): a hall with the stairs and four rooms, 25 dm high; the BASIC prototype's sizes have none
    int nc = 0;
    for ( int t = 1; t <= 5; ++t ) {
        for ( int s = 1; s <= 50; ++s ) {
            house_gen( &h, t, s );
            if ( h.nrm[2] == 5 && h.flz[2] == h.flz[0] - HOUSE_CELLAR && h.ndor[2] == 4 ) { ++nc; }
            house_gen_basic( &h, t, s );
            CHECK( h.nrm[2] == 0 );
        }
    }
    CHECK( nc == 250 );
}

// the inside in parts: the shell and the furniture add up to the whole, the rooms' simple furniture adds up to the collision boxes, every piece is something known, and the detailed models
// of every room are built, stay inside the house and have more triangles than the boxes they replace
static void test_parts( void ) {
    int nk[24];
    memset( nk, 0, sizeof(nk) );
    int lamps_total = 0, lamp_houses = 0, finds_total = 0, finds_cellar = 0;
    int pieces = 0, whole_bad = 0, detail_bad = 0, more = 0, rooms = 0;
    for ( int t = 1; t <= 5; ++t ) {
        for ( int s = 1; s <= 30; ++s ) {
            house_t* h = (house_t*) malloc( sizeof(house_t) );
            house_gen( h, t, s );
            for ( int f = 0; f < 3; ++f ) { for ( int i = 0; i < h->nfu[f]; ++i ) { int k = house_furn_kind( h, f, i ); if ( k >= 0 && k < 24 ) { ++nk[k]; } ++pieces; } }
            hmesh_t a, b, c;
            CHECK( house_mesh_inside( h, 0, &a ) && house_mesh_inside_part( h, 0, 1, 0, &b ) && house_mesh_inside_part( h, 0, 2, 0, &c ) );
            if ( a.nt != b.nt + c.nt ) { ++whole_bad; }
            {   // the lamps: inside the footprint, at a plausible height, none when the house is burnt down, fewer or as many at a later stage
                double lp[4 * 48];
                int n0 = house_lamps( h, 0, lp, 48 ), n4 = house_lamps( h, 4, lp, 48 ), n2 = house_lamps( h, 2, lp, 48 );
                CHECK( n0 >= 0 && n0 <= 48 && n4 <= n0 && n2 <= n0 );
                n0 = house_lamps( h, 0, lp, 48 );
                for ( int k = 0; k < n0; ++k ) {
                    int lf = (int) lp[4*k+3], inroom = 0;
                    for ( int q = 0; q < h->nrm[lf]; ++q ) { const hroom_t* r = &h->rm[lf][q]; if ( lp[4*k] > r->x1 && lp[4*k] < r->x2 && lp[4*k+1] > r->y1 && lp[4*k+1] < r->y2 ) { inroom = 1; } }
                    CHECK( inroom && lp[4*k+2] > h->flz[lf] && lp[4*k+2] < h->flz[lf] + 40 );
                }
                lamps_total += n0; if ( n0 > 0 ) { ++lamp_houses; }
            }
            {   // the finds and the doors: places on free floor of a room at the floor's level; the outer doors of the ground floor
                double fp[5 * 8], dp[4 * 8];
                int nf = house_finds( h, 0, fp, 8 ), nd = house_doors( h, dp, 8 );
                CHECK( nf >= 2 && nf <= 6 && nd >= 1 && nd <= 3 );
                finds_total += nf;
                for ( int k = 0; k < nf; ++k ) {
                    int ff = (int) fp[5*k+3], inroom = 0;
                    for ( int q = 0; q < h->nrm[ff]; ++q ) { const hroom_t* r = &h->rm[ff][q]; if ( fp[5*k] > r->x1 && fp[5*k] < r->x2 && fp[5*k+1] > r->y1 && fp[5*k+1] < r->y2 ) { inroom = 1; } }
                    int onfurn = 0;
                    for ( int q = 0; q < h->nfu[ff]; ++q ) { const hfurn_t* u = &h->fu[ff][q]; if ( fp[5*k] > u->x1 && fp[5*k] < u->x2 && fp[5*k+1] > u->y1 && fp[5*k+1] < u->y2 ) { onfurn = 1; } }
                    CHECK( inroom && !onfurn && fp[5*k+2] == h->flz[ff] );
                    if ( ff == 2 ) { ++finds_cellar; }
                }
                for ( int k = 0; k < nd; ++k ) { CHECK( ( dp[4*k] == 0 || dp[4*k] == 1 || dp[4*k] == 3 ) && dp[4*k+2] > 5 && ( dp[4*k+3] == 2 || dp[4*k+3] == 3 || ( dp[4*k+3] == 4 && dp[4*k] == 0 && h->type == 2 ) ) ); }
                CHECK( dp[3] == 2 );                                                // (the front door first)
                if ( h->type == 2 ) { CHECK( nd == 3 && dp[11] == 4 ); } else if ( h->type == 5 ) { CHECK( nd == 2 ); } else { CHECK( nd == 1 ); }
            }
            int nr = house_nrooms( h ), simple = 0;
            for ( int k = 0; k < nr; ++k ) {
                hmesh_t sm, dm;
                CHECK( house_mesh_inside_part( h, 0, 3, k, &sm ) && house_mesh_inside_part( h, 0, 4, k, &dm ) );
                simple += sm.nt;
                if ( sm.nt > 0 ) { ++rooms; if ( dm.nt > sm.nt ) { ++more; } }
                for ( int i = 0; i < dm.nv; ++i ) {
                    const hvert_t* v = &dm.v[i];
                    if ( !( isfinite( v->x ) && isfinite( v->y ) && isfinite( v->z ) ) || v->x < -2 || v->x > 260 * 3.125 || v->y < -2 || v->y > 240 * 3.125 || v->z < -80 || v->z > 70 * 3.125 ) { ++detail_bad; }
                }
                for ( int i = 0; i < dm.nt; ++i ) { if ( dm.t[i].a >= dm.nv || dm.t[i].b >= dm.nv || dm.t[i].c >= dm.nv || dm.t[i].mat < 0 || dm.t[i].mat >= HM_NMAT ) { ++detail_bad; } }
                house_mesh_free( &sm ); house_mesh_free( &dm );
            }
            if ( simple != c.nt ) { ++whole_bad; }
            CHECK( house_room_dist( h, 0, 1.0e6, 1.0e6 ) > 1.0e5 && house_room_dist( h, nr, 0, 0 ) > 1.0e8 && house_room_floor( h, nr ) == -1 && house_room_floor( h, 0 ) == 0 );
            house_mesh_free( &a ); house_mesh_free( &b ); house_mesh_free( &c );
            free( h );
        }
    }
    printf( "furniture: %d pieces, generic %d (%.1f %%), sofa %d bed %d table %d chair %d wardrobe %d shelf %d desk %d counter %d; detailed bigger than simple in %d of %d rooms\n", pieces, nk[0], 100.0 * nk[0] / pieces, nk[1], nk[3], nk[4], nk[6], nk[7], nk[8], nk[10], nk[13], more, rooms );
    CHECK( lamp_houses >= 100 );                                                                      // most houses have a lamp
    CHECK( finds_total >= 400 && finds_cellar >= 100 );
    printf( "lamps %d in %d houses, finds %d (%d in cellars)\n", lamps_total, lamp_houses, finds_total, finds_cellar );
    CHECK( whole_bad == 0 );
    CHECK( detail_bad == 0 );
    CHECK( nk[0] * 20 < pieces );                                                      // (at most 5 % of the pieces are plain boxes)
    CHECK( more * 100 >= rooms * 98 );
}

static void test_inside( void ) {
    house_t h;
    int bad = 0, degenerate = 0, minn = 1 << 30, maxn = 0;
    for ( int t = 1; t <= 5; ++t ) {
        for ( int s = 1; s <= 20; ++s ) {
            house_gen( &h, t, s );
            int prev = 1 << 30;
            for ( int stage = 0; stage < 5; ++stage ) {
                hmesh_t m;
                CHECK( house_mesh_inside( &h, stage, &m ) );
                if ( stage == 0 ) { if ( m.nt < minn ) { minn = m.nt; } if ( m.nt > maxn ) { maxn = m.nt; } }
                if ( m.nt > prev + 40 ) { ++bad; }                             // the damage only takes away (the colour of a piece may change, never its number grows much)
                prev = m.nt;
                for ( int i = 0; i < m.nv; ++i ) {
                    const hvert_t* v = &m.v[i];
                    if ( !( isfinite( v->x ) && isfinite( v->y ) && isfinite( v->z ) ) || v->x < -2 || v->x > 260 * 3.125 || v->y < -70 || v->y > 240 * 3.125 || v->z < -80 || v->z > 70 * 3.125 ) { ++bad; }
                }
                for ( int i = 0; i < m.nt; ++i ) {
                    const htri_t* tr = &m.t[i];
                    if ( tr->a < 0 || tr->b < 0 || tr->c < 0 || tr->a >= m.nv || tr->b >= m.nv || tr->c >= m.nv || tr->mat < 0 || tr->mat >= HM_NMAT ) { ++bad; continue; }
                    const hvert_t *a = &m.v[tr->a], *b = &m.v[tr->b], *c = &m.v[tr->c];
                    double e1[3] = { b->x - a->x, b->y - a->y, b->z - a->z }, e2[3] = { c->x - a->x, c->y - a->y, c->z - a->z };
                    double nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0];
                    if ( nx * nx + ny * ny + nz * nz < 1e-12 ) { ++degenerate; }
                }
                house_mesh_free( &m );
            }
        }
    }
    printf( "house insides (stage 0): %d .. %d triangles\n", minn, maxn );
    CHECK( bad == 0 );
    CHECK( degenerate == 0 );
    CHECK( minn >= 200 && maxn <= 6000 );
}

// -- windows one looks through (owner, 2026-12-03) ----------------------------------------------------------------------------------------------------------------------
// does the segment p0 .. p1 cross the triangle? (Moeller-Trumbore)
static bool seg_tri( const double p0[3], const double p1[3], const hvert_t* a, const hvert_t* b, const hvert_t* c ) {
    double d[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] }, e1[3] = { b->x - a->x, b->y - a->y, b->z - a->z }, e2[3] = { c->x - a->x, c->y - a->y, c->z - a->z };
    double pv[3] = { d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0] };
    double det = e1[0] * pv[0] + e1[1] * pv[1] + e1[2] * pv[2];
    if ( fabs( det ) < 1e-12 ) { return false; }
    double tv[3] = { p0[0] - a->x, p0[1] - a->y, p0[2] - a->z }, u = ( tv[0] * pv[0] + tv[1] * pv[1] + tv[2] * pv[2] ) / det;
    if ( u < 0 || u > 1 ) { return false; }
    double qv[3] = { tv[1] * e1[2] - tv[2] * e1[1], tv[2] * e1[0] - tv[0] * e1[2], tv[0] * e1[1] - tv[1] * e1[0] };
    double v = ( d[0] * qv[0] + d[1] * qv[1] + d[2] * qv[2] ) / det, s = ( e2[0] * qv[0] + e2[1] * qv[1] + e2[2] * qv[2] ) / det;
    return v >= 0 && u + v <= 1 && s >= 0 && s <= 1;
}

static bool see_win( const house_t* h, const hwin_t* w ) {           // the windows that are holes (win_hole of house.c)
    if ( w->kind == 5 ) { return w->side == 0; }
    if ( ( w->kind != 0 && w->kind != 1 ) || w->side == 4 || w->side == 6 ) { return false; }
    if ( w->side == 1 && h->type == 5 && w->pos + w->w / 2 > h->exx1 - 4 && w->pos - w->w / 2 < h->exx2 + 4 ) { return false; }
    if ( w->side == 2 && fabs( w->pos - h->dy / 2 ) < 4 + w->w / 2 ) { return false; }
    return true;
}

// the segment through the middle of window w, from a dm outside the wall's outer face to b dm inside it (units); the bay window's outer face is its glass front 9 dm before the wall
// when front is set
static void win_ray( const house_t* h, const hwin_t* w, double a, double b, bool front, double p0[3], double p1[3] ) {
    double z = ( h->flz[w->floor] + ( w->sill + w->head ) / 2 ) * 3.125, c = w->pos * 3.125, pl = 0;
    int ax = 1, dir = 1;                                                // ax: the axis across the wall (0 x, 1 y), dir: inward
    switch ( w->side ) {
        case 0: pl = w->kind == 5 && front ? -9 : 0; if ( w->kind == 5 && front ) { b += 9; } break;
        case 1: pl = h->dy; dir = -1; break;
        case 2: ax = 0; break;
        case 3: ax = 0; pl = h->lx; dir = -1; break;
        case 5: ax = 0; pl = h->lx + h->ai + 4; dir = -1; break;
        case 7: ax = 0; pl = h->exx1 - 4; break;
        case 8: ax = 0; pl = h->exx2 + 4; dir = -1; break;
        default: pl = h->dy + h->exy + 4; dir = -1; break;
    }
    p0[ax] = ( pl - dir * a ) * 3.125; p1[ax] = ( pl + dir * b ) * 3.125; p0[1 - ax] = p1[1 - ax] = c;
    p0[2] = p1[2] = z;
}

static void test_glass( void ) {
    house_t h;
    int holes = 0, blocked = 0, panes_ok = 0, far_panes = 0, far_backed = 0, ruin_panes = 0, in_blocked = 0, in_holes = 0, papered = 0, paper_blocked = 0, bays = 0, annex = 0, east = 0;
    int dormers = 0, dormer_blocked = 0, garages = 0, garage_blocked = 0;
    hmesh_t dec[2][HOUSE_MAXROOMS];
    for ( int t = 1; t <= 5; ++t ) {
        for ( int s = 1; s <= 30; ++s ) {
            house_gen( &h, t, s );
            hmesh_t m, f, in;
            CHECK( house_mesh( &h, 0, 1, &m ) && house_mesh( &h, 0, 0, &f ) && house_mesh_inside_part( &h, 0, 1, 0, &in ) );
            for ( int fl = 0; fl < 2; ++fl ) {                                 // the detailed rooms (part 4: wallpaper, curtains, pictures)
                for ( int r = 0; r < h.nrm[fl]; ++r ) {
                    CHECK( house_mesh_inside_part( &h, 0, 4, ( fl ? h.nrm[0] : 0 ) + r, &dec[fl][r] ) );
                    for ( int k = 0; k < dec[fl][r].nt; ++k ) { if ( dec[fl][r].t[k].mat >= HM_WALL0 && dec[fl][r].t[k].mat < HM_WALL0 + HM_NWALL ) { ++papered; break; } }
                }
            }
            for ( int i = 0; i < h.nwin; ++i ) {
                const hwin_t* w = &h.win[i];
                if ( !see_win( &h, w ) ) { continue; }
                double p0[3], p1[3];
                ++holes;
                if ( w->kind == 5 ) { ++bays; } else if ( w->side >= 4 ) { ++annex; } else if ( w->side == 3 ) { ++east; }
                win_ray( &h, w, 2.0, 4.6, true, p0, p1 );                    // through the outer wall: only the frame picture and the pane
                int npane = 0;
                for ( int k = 0; k < m.nt; ++k ) {
                    const htri_t* tr = &m.t[k];
                    if ( !seg_tri( p0, p1, &m.v[tr->a], &m.v[tr->b], &m.v[tr->c] ) ) { continue; }
                    if ( tr->mat == HM_PANE || tr->mat == HM_NONE ) { ++npane; } else if ( tr->mat != HM_GLASS ) { ++blocked; if ( getenv( "HT_DEBUG" ) ) { printf( "blocked: type %d seed %d window %d side %d floor %d kind %d pos %.1f mat %d\n", t, s, i, w->side, w->floor, w->kind, w->pos, tr->mat ); } }
                }
                if ( npane >= 1 ) { ++panes_ok; }
                win_ray( &h, w, -3.0, 6.0, false, p0, p1 );                   // through the room layer (4 dm inside): only the frame picture
                for ( int k = 0; k < in.nt; ++k ) {
                    const htri_t* tr = &in.t[k];
                    if ( seg_tri( p0, p1, &in.v[tr->a], &in.v[tr->b], &in.v[tr->c] ) && tr->mat != HM_GLASS ) { ++in_blocked; }
                }
                for ( int fl = 0; fl < 2; ++fl ) {                             // the wallpaper has the same holes
                    for ( int r = 0; r < h.nrm[fl]; ++r ) {
                        const hmesh_t* dm = &dec[fl][r];
                        for ( int k = 0; k < dm->nt; ++k ) {
                            const htri_t* tr = &dm->t[k];
                            if ( tr->mat >= HM_WALL0 && tr->mat < HM_WALL0 + HM_NWALL && seg_tri( p0, p1, &dm->v[tr->a], &dm->v[tr->b], &dm->v[tr->c] ) ) { ++paper_blocked; }
                        }
                    }
                }
                ++in_holes;
            }
            if ( t == 4 ) {                                                    // the dormer (owner, 2026-12-03): its frame picture found in the mesh, a ray through it into the attic
                double x1 = 1e9, x2 = -1e9, z1 = 1e9, z2 = -1e9;
                for ( int k = 0; k < m.nt; ++k ) {
                    const htri_t* tr = &m.t[k];
                    const hvert_t* q[3] = { &m.v[tr->a], &m.v[tr->b], &m.v[tr->c] };
                    if ( tr->mat != HM_GLASS || q[0]->z < h.ez * 3.125 ) { continue; }
                    for ( int e = 0; e < 3; ++e ) { x1 = fmin( x1, q[e]->x ); x2 = fmax( x2, q[e]->x ); z1 = fmin( z1, q[e]->z ); z2 = fmax( z2, q[e]->z ); }
                }
                if ( x2 > x1 ) {
                    ++dormers;
                    for ( int r = 0; r < 3; ++r ) {                             // (level, and up and down by a quarter of the glass)
                        double zc = ( z1 + z2 ) / 2 + ( r - 1 ) * ( z2 - z1 ) / 4, p0[3] = { ( x1 + x2 ) / 2, 7.0 * 3.125, zc }, p1[3] = { ( x1 + x2 ) / 2, h.dy * 3.125 / 2, zc };
                        for ( int k = 0; k < m.nt; ++k ) {
                            const htri_t* tr = &m.t[k];
                            if ( seg_tri( p0, p1, &m.v[tr->a], &m.v[tr->b], &m.v[tr->c] ) && tr->mat != HM_GLASS && tr->mat != HM_PANE && tr->mat != HM_NONE ) { ++dormer_blocked; }
                        }
                    }
                }
            }
            for ( int i = 0; i < h.nwin; ++i ) {                               // the garage door (owner, 2026-12-03): a hole in the middle level and in the rooms, the door is the game's
                const hwin_t* w = &h.win[i];
                if ( w->kind != 4 ) { continue; }
                ++garages;
                for ( int r = 0; r < 3; ++r ) {
                    double c = ( w->pos - w->w / 2 + 1 + r * ( w->w - 2 ) / 2 ) * 3.125, z = ( h.flz[0] + 1 + r * 9 ) * 3.125, p0[3] = { c, -3 * 3.125, z }, p1[3] = { c, 6 * 3.125, z };
                    for ( int k = 0; k < m.nt; ++k ) { if ( seg_tri( p0, p1, &m.v[m.t[k].a], &m.v[m.t[k].b], &m.v[m.t[k].c] ) ) { ++garage_blocked; } }
                    for ( int k = 0; k < in.nt; ++k ) { if ( seg_tri( p0, p1, &in.v[in.t[k].a], &in.v[in.t[k].b], &in.v[in.t[k].c] ) ) { ++garage_blocked; } }
                }
            }
            for ( int k = 0; k < f.nt; ++k ) {
                if ( f.t[k].mat == HM_PANE || f.t[k].mat == HM_NONE ) { ++far_panes; }
                if ( f.t[k].mat == HM_GLASSB ) { ++far_backed; }
            }
            house_mesh_free( &m ); house_mesh_free( &f ); house_mesh_free( &in );
            for ( int fl = 0; fl < 2; ++fl ) { for ( int r = 0; r < h.nrm[fl]; ++r ) { house_mesh_free( &dec[fl][r] ); } }
            for ( int stage = 3; stage <= 4; ++stage ) {
                CHECK( house_mesh( &h, stage, 1, &m ) );
                for ( int k = 0; k < m.nt; ++k ) { if ( m.t[k].mat == HM_PANE ) { ++ruin_panes; } }
                house_mesh_free( &m );
            }
        }
    }
    printf( "windows: %d bay windows, %d in the garage / extension walls, %d in the east walls; %d dormers (%d hits), %d garage doors (%d hits)\n", bays, annex, east, dormers, dormer_blocked,
            garages, garage_blocked );
    CHECK( bays > 20 && annex > 20 && east > 50 && dormers == 30 && dormer_blocked == 0 && garages == 30 && garage_blocked == 0 );
    printf( "windows: %d papered rooms, %d wallpaper hits in a window\n", papered, paper_blocked );
    CHECK( papered > 100 && paper_blocked == 0 );
    printf( "windows: %d holes, %d with a pane, %d blocked outside, %d blocked inside; far level: %d panes, %d dark glass triangles; ruins: %d panes\n", holes, panes_ok, blocked, in_blocked,
            far_panes, far_backed, ruin_panes );
    CHECK( holes > 500 && panes_ok == holes && blocked == 0 && in_holes == holes && in_blocked == 0 );
    CHECK( far_panes == 0 && far_backed > 0 && ruin_panes == 0 );
}

static void test_mesh( void ) {
    house_t h;
    int minl1 = 1 << 30, maxl1 = 0, minl0 = 1 << 30, maxl0 = 0, bad = 0, degenerate = 0, outward = 0, wallsn = 0;
    for ( int t = 1; t <= 5; ++t ) {
        for ( int s = 1; s <= 20; ++s ) {
            house_gen( &h, t, s );
            for ( int stage = 0; stage < 5; ++stage ) {
                int ntl[2] = { 0, 0 };
                for ( int level = 0; level < 2; ++level ) {
                    hmesh_t m;
                    CHECK( house_mesh( &h, stage, level, &m ) );
                    CHECK( m.nt > 0 && m.nv > 0 );
                    ntl[level] = m.nt;
                    for ( int i = 0; i < m.nv; ++i ) {
                        const hvert_t* v = &m.v[i];
                        if ( !( isfinite( v->x ) && isfinite( v->y ) && isfinite( v->z ) ) || v->x < -20 * 3.125 || v->x > 230 * 3.125 || v->y < -20 * 3.125 || v->y > 190 * 3.125 || v->z < -80 || v->z > 110 * 3.125 ) { ++bad; }
                    }
                    for ( int i = 0; i < m.nt; ++i ) {
                        const htri_t* tr = &m.t[i];
                        if ( tr->a < 0 || tr->b < 0 || tr->c < 0 || tr->a >= m.nv || tr->b >= m.nv || tr->c >= m.nv || tr->mat < 0 || tr->mat >= HM_NMAT ) { ++bad; continue; }
                        const hvert_t *a = &m.v[tr->a], *b = &m.v[tr->b], *c = &m.v[tr->c];
                        double e1[3] = { b->x - a->x, b->y - a->y, b->z - a->z }, e2[3] = { c->x - a->x, c->y - a->y, c->z - a->z };
                        double nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0];
                        double len = sqrt( nx * nx + ny * ny + nz * nz );
                        if ( len < 1e-9 ) { ++degenerate; continue; }
                        double gx = ( a->x + b->x + c->x ) / 3, gy = ( a->y + b->y + c->y ) / 3;
                        bool rim = fabs( gx ) < 0.5 || fabs( gy ) < 0.5 || fabs( gx - h.lx * 3.125 ) < 0.5 || fabs( gy - h.dy * 3.125 ) < 0.5;     // (on the outline: not the reveals of the windows)
                        if ( ( t == 1 || t == 3 ) && stage == 0 && level == 1 && tr->mat == HM_PLASTER && fabs( nz / len ) < 0.5 && rim ) {      // an outer wall of the plain houses faces away from the middle
                            double cx = gx - h.lx * 3.125 / 2, cy = gy - h.dy * 3.125 / 2;
                            ++wallsn;
                            if ( nx * cx + ny * cy > 0 ) { ++outward; }
                        }
                    }
                    if ( level == 0 ) { if ( m.nt < minl0 ) { minl0 = m.nt; } if ( m.nt > maxl0 ) { maxl0 = m.nt; } }
                    else              { if ( m.nt < minl1 ) { minl1 = m.nt; } if ( m.nt > maxl1 ) { maxl1 = m.nt; } }
                    house_mesh_free( &m );
                }
                CHECK( ntl[0] <= ntl[1] );
            }
        }
    }
    printf( "house meshes: far %d .. %d triangles, middle %d .. %d; %d outer wall triangles of the plain houses, %d facing outward\n", minl0, maxl0, minl1, maxl1, wallsn, outward );
    CHECK( bad == 0 );
    CHECK( degenerate == 0 );
    CHECK( wallsn > 100 && outward == wallsn );
    CHECK( minl0 >= 20 && maxl0 <= 1500 && minl1 >= 100 && maxl1 <= 4000 );
    // the same house twice gives the same mesh; a house of another seed another one
    hmesh_t a, b;
    house_gen( &h, 5, 9 );
    CHECK( house_mesh( &h, 2, 1, &a ) && house_mesh( &h, 2, 1, &b ) );
    CHECK( a.nt == b.nt && a.nv == b.nv && memcmp( a.v, b.v, sizeof(hvert_t) * (size_t) a.nv ) == 0 && memcmp( a.t, b.t, sizeof(htri_t) * (size_t) a.nt ) == 0 );
    house_mesh_free( &a ); house_mesh_free( &b );
    // a stage that is gone stays gone: the triangles of the roof (material HM_ROOF) never grow with the damage
    for ( int t = 1; t <= 5; ++t ) {
        house_gen( &h, t, 5 );
        int prev = 1 << 30;
        for ( int stage = 0; stage < 5; ++stage ) {
            hmesh_t m;
            CHECK( house_mesh( &h, stage, 1, &m ) );
            int nr = 0;
            for ( int i = 0; i < m.nt; ++i ) { if ( m.t[i].mat == HM_ROOF ) { ++nr; } }
            CHECK( nr <= prev );
            prev = nr;
            house_mesh_free( &m );
        }
    }
}

int main( void ) {
    test_gen();
    test_mesh();
    test_glass();
    test_walk();
    test_inside();
    test_parts();
    printf( "housetest1: %d cases, %d failures\n", cases, failures );
    return failures;
}
