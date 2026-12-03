#!/usr/bin/env python3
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
# palette1987.py: the tables of the 3D palette of demos/1987.bas (layers 0 and 3) in docs/1987.md, between the lines <!-- PALETTE-BEGIN --> and
# <!-- PALETTE-END -->: every entry with its ARGB value and what uses it (owner, 2026-12-03: "keep them current while working on the game").
#
#   python3 tools/palette1987.py            rewrites the tables in docs/1987.md
#   python3 tools/palette1987.py --check    exit status 1 when the tables are not current
#
# How the usage is found: every FN CC(h,s) of the game and FN W3K_C(h,s) of the libraries it runs (w3dkit: only the procedures the game calls,
# banner3d) is evaluated over all values its arguments can take: FN RN(m) / FN W3K_R(m) are 0 .. m-1, the loop variables of FOR loops with
# known bounds, simple assignments (V=expression) in the same procedure, and the parameters of a procedure from the calls with plain numbers.
# What cannot be evaluated is listed in MANUAL below (it fails loudly when a new call cannot be resolved). Added to that: the palettes of the
# indoor pictures (DATA at INDOORDATA), the engine's house colours (house_mats() in m3d.c, copied into HOUSEMATS below), the veil, the pane tint.
import itertools, math, os, re, sys

ROOT = os.path.dirname( os.path.dirname( os.path.abspath( __file__ ) ) )
GAME = os.path.join( ROOT, "demos", "1987.bas" )
LIBS = [ ( os.path.join( ROOT, "demos", "lib", "w3dkit.lib" ), "w3dkit" ), ( os.path.join( ROOT, "demos", "lib", "banner3d.lib" ), "banner3d" ) ]
DOC = os.path.join( ROOT, "docs", "1987.md" )

HUES = [ ( 255, 255, 255 ), ( 255, 70, 60 ), ( 255, 150, 40 ), ( 255, 230, 70 ), ( 160, 230, 60 ), ( 60, 200, 80 ), ( 50, 200, 170 ), ( 80, 220, 255 ),
         ( 90, 160, 255 ), ( 70, 80, 240 ), ( 150, 80, 220 ), ( 230, 80, 200 ), ( 170, 110, 60 ), ( 225, 200, 150 ), ( 255, 175, 150 ) ]
HUENAME = [ "gray", "red", "orange", "yellow", "lime", "green", "teal", "sky", "blue", "indigo", "violet", "pink", "brown", "sand", "salmon" ]

# the engine's colours of a house (m3d.c, house_mats(): keep in step), as (hue, shade, what)
HOUSEMATS = [ ( 13, 12, "house plaster 0, room paint 0" ), ( 3, 13, "house plaster 1, room paint 1, wallpaper fallback" ), ( 8, 12, "house plaster 2, room paint 2, wallpaper fallback" ),
              ( 14, 12, "house plaster 3, room paint 3, wallpaper fallback" ), ( 5, 12, "house plaster 4, room paint 4, wallpaper fallback" ),
              ( 0, 13, "house plaster 5, room paint 5, wallpaper fallback" ), ( 1, 10, "roof 0" ), ( 12, 10, "roof 1, window frame" ), ( 0, 10, "roof 2" ),
              ( 0, 2, "charred wood" ), ( 0, 8, "brick, garage door" ), ( 9, 3, "window glass, see-through pane, dark glass" ), ( 12, 6, "door" ), ( 12, 8, "wood" ),
              ( 0, 9, "concrete" ), ( 7, 12, "rim" ), ( 12, 4, "painting fallback" ), ( 12, 5, "painting fallback" ), ( 12, 6, "painting fallback" ),
              ( 12, 7, "painting fallback" ), ( 0, 4, "inside of a house whose rooms are not built" ) ]

# calls the evaluator cannot resolve: (file tag, BASIC line, argument text) -> list of (hue, shade) or a note why there is nothing
MANUAL = {
    ( "1987", 60360, "SKHU,LV" ): ( [ ( h, s ) for h in ( 8, 14 ) for s in range( 2, 15 ) ], "DAYNIGHT: the colour of the haze (fog), sky / dusk hue, shade 2 .. 14 by the daylight" ),
    ( "1987", 69364, "13,C" ): ( [ ( 13, s ) for s in range( 6, 16 ) ], None ),
    ( "1987", 69366, "2,C" ): ( [ ( 2, s ) for s in range( 6, 16 ) ], None ),
    ( "1987", 69366, "14,C" ): ( [ ( 14, s ) for s in range( 6, 16 ) ], None ),
    ( "1987", 69368, "10,C" ): ( [ ( 10, s ) for s in range( 6, 16 ) ], None ),
    ( "1987", 15610, "H,7+FN RN(3)" ): ( [ ( h, s ) for h in range( 1, 9 ) for s in range( 7, 10 ) ], None ),
    ( "1987", 35060, "H,2+K" ): ( [ ( h, s ) for h in range( 1, 15 ) for s in range( 2, 16 ) ], None ),
    ( "w3dkit", 1670, "I,10" ): ( [ ( 12, 10 ) ], None ),                   # (W3K_TILES: I is the hue H1 / H2 there, and a loop counter further down)
    ( "w3dkit", 1680, "I,13" ): ( [ ( 12, 13 ) ], None ),
    ( "banner3d", 140, "H,INT(S*Q)" ): ( [], "skipped: the banner's colour function, its uses are evaluated where it is called" ),
}

def palette():
    pal = [ 0 ] * 256
    pal[ 0 ] = 0x00000000                                   # see-through
    pal[ 1 ] = 0xFF000000                                   # black (the engine's start palette; the veil's opaque level)
    for e in range( 2, 16 ):                                # VEILPAL: black with the alpha (e - 1) * 17
        pal[ e ] = ( ( ( e - 1 ) * 17 ) << 24 )
    for h, ( r, g, b ) in enumerate( HUES ):                # W3K_PALETTE with W3K_GAMMA 1
        for s in range( 16 ):
            f = ( 0.06 + 0.94 * s / 15 ) ** 1.0
            pal[ 16 + h * 16 + s ] = 0xFF000000 | ( int( r * f ) << 16 ) | ( int( g * f ) << 8 ) | int( b * f )
    return pal

def readlines( path ):
    out = []
    for line in open( path, encoding="latin-1" ):
        m = re.match( r"\s*(\d+)\s?(.*)", line.rstrip( "\n" ) )
        if m:
            out.append( ( int( m.group( 1 ) ), m.group( 2 ) ) )
    return out

def code_of( text ):                                        # the statement part of a line, without a comment and strings
    if re.match( r"\s*(')", text ) or re.match( r"\s*REM\b", text ):
        return ""
    res, q = [], False
    for ch in text:
        if ch == '"':
            q = not q; res.append( '"' ); continue
        if not q and ch == "'":
            break
        res.append( "_" if q else ch )
    return "".join( res )

def calls( text, name ):                                    # the argument texts of name(...) in text
    out = []
    for m in re.finditer( re.escape( name ) + r"\(", text ):
        i = m.end(); d = 1; j = i
        while d and j < len( text ):
            d += { "(": 1, ")": -1 }.get( text[ j ], 0 ); j += 1
        out.append( text[ i:j - 1 ] )
    return out

def split_args( a ):
    out, d, cur = [], 0, ""
    for ch in a:
        if ch == "," and d == 0:
            out.append( cur ); cur = ""; continue
        d += { "(": 1, ")": -1 }.get( ch, 0 ); cur += ch
    out.append( cur )
    return [ x.strip() for x in out ]

LIMIT = 4096

def evaluate( expr, env ):                                  # the set of integer values of a BASIC expression, None when unknown
    e = expr.replace( "FN W3K_R(", "RN(" ).replace( "FN RN(", "RN(" )
    if "FN " in e or '"' in e:
        return None
    e = re.sub( r"\bMOD\b", "%", e ).replace( "\\", "//" ).replace( "<>", "!=" )
    e = re.sub( r"\bAND\b", "&", e )
    names = sorted( set( re.findall( r"\b[A-Z][A-Z0-9_]*\b", e ) ) - { "RN", "INT", "MIN", "MAX", "ABS" } )
    rns = []
    def rn( m ):
        rns.append( m.group( 1 ) ); return "__r%d" % ( len( rns ) - 1 )
    while True:                                             # RN(m) with a plain or known m
        m = re.search( r"\bRN\(([^()]*)\)", e )
        if not m:
            break
        e = e[ :m.start() ] + rn( m ) + e[ m.end(): ]
    doms = []
    for n in names:
        if n not in env:
            return None
        doms.append( sorted( env[ n ] ) )
    rdoms = []
    for r in rns:
        v = evaluate( r, env )
        if v is None:
            return None
        rdoms.append( sorted( set( x for m in v for x in range( max( 1, int( m ) ) ) ) ) )
    space = 1
    for d in doms + rdoms:
        space *= max( 1, len( d ) )
    if space > LIMIT * 16:
        return None
    vals = set()
    g = { "INT": lambda x: int( math.floor( x ) ), "MIN": min, "MAX": max, "ABS": abs, "__builtins__": {} }
    for combo in itertools.product( *( doms + rdoms ) ):
        loc = dict( zip( names, combo ) )
        loc.update( { "__r%d" % i: combo[ len( names ) + i ] for i in range( len( rns ) ) } )
        try:
            v = eval( e, g, loc )
        except Exception:
            return None
        if isinstance( v, bool ):
            v = -1 if v else 0
        vals.add( int( math.floor( v ) ) )
    return vals

def procs( lines ):                                         # [(name, params, first line index, last line index)]
    out, cur = [], None
    for i, ( n, t ) in enumerate( lines ):
        c = code_of( t )
        m = re.match( r"\s*(PROC|FUNC)\s+([A-Z0-9_]+)\s*(?:\((.*)\))?", c )
        if m:
            cur = [ m.group( 2 ), [ p.strip() for p in ( m.group( 3 ) or "" ).split( "," ) if p.strip() ], i, i ]
            out.append( cur )
        elif cur is not None:
            cur[ 3 ] = i
            if re.match( r"\s*END\s+(PROC|FUNC)", c ):
                cur = None
    return out

def callsite_args( alllines, name ):                        # the values of each parameter from calls with evaluable arguments
    res = None
    for lines in alllines:
        for n, t in lines:
            for a in calls( code_of( t ), "CALL " + name ):
                args = split_args( a )
                vals = [ evaluate( x, {} ) for x in args ]
                if res is None:
                    res = [ set() for _ in args ]
                for k, v in enumerate( vals ):
                    if k < len( res ):
                        res[ k ] = None if v is None or res[ k ] is None else res[ k ] | v
    return res

def proc_env( lines, p, alllines ):
    name, params, i0, i1 = p
    env = {}
    cs = callsite_args( alllines, name )
    if cs:
        for k, prm in enumerate( params ):
            if k < len( cs ) and cs[ k ]:
                env[ prm ] = cs[ k ]
    for _ in range( 4 ):                                    # loops and assignments, a few rounds for the ones that depend on each other
        for n, t in lines[ i0:i1 + 1 ]:
            c = code_of( t )
            for m in re.finditer( r"\bFOR\s+([A-Z][A-Z0-9_]*)\s*=\s*(.+?)\s+(?:TO|DOWNTO)\s+(.+?)(?:\s+STEP\s+(\S+))?\s*(?::|$)", c ):
                a, b = evaluate( m.group( 2 ), env ), evaluate( m.group( 3 ), env )
                st = evaluate( m.group( 4 ), env ) if m.group( 4 ) else { 1 }
                if a and b and st and len( st ) == 1:
                    s = abs( next( iter( st ) ) ) or 1
                    env[ m.group( 1 ) ] = set( range( min( a ), max( b ) + 1, s ) ) | env.get( m.group( 1 ), set() )
            for stmt in re.split( r":|\bTHEN\b|\bELSE\b", c ):
                m = re.match( r"\s*(?:LET\s+)?([A-Z][A-Z0-9_]*)\s*=\s*(.+)$", stmt )
                if m and m.group( 1 ) not in params and not re.match( r"\s*FOR\b", stmt ):
                    v = evaluate( m.group( 2 ), env )
                    if v is not None and len( v ) <= 64:
                        env[ m.group( 1 ) ] = env.get( m.group( 1 ), set() ) | v
    return env

def collect():
    use = { i: {} for i in range( 256 ) }                   # index -> {label: set of lines}
    problems = []
    def add( idx, label, where ):
        if 0 <= idx < 256:
            use[ idx ].setdefault( label, set() ).add( where )
    game = readlines( GAME )
    libs = [ ( readlines( p ), tag ) for p, tag in LIBS ]
    allsrc = [ game ] + [ l for l, _ in libs ]
    kitcalled = set( re.findall( r"CALL (W3K_[A-Z0-9_]+)", open( GAME, encoding="latin-1" ).read() ) )
    for lines, tag, fn in [ ( game, "1987", "FN CC" ) ] + [ ( l, t, "FN W3K_C" ) for l, t in libs ]:
        for p in procs( lines ):
            name, params, i0, i1 = p
            if tag == "w3dkit" and name not in kitcalled and name not in ( "W3K_SETUP", "W3K_MESH", "W3K_HUDBAR" ):
                continue
            env = None
            label = name if tag == "1987" else tag + " " + name
            for n, t in lines[ i0:i1 + 1 ]:
                for a in calls( code_of( t ), fn ):
                    key = ( tag, n, a.replace( " ", "" ) )
                    man = next( ( v for k, v in MANUAL.items() if k[ 0 ] == tag and k[ 1 ] == n and k[ 2 ].replace( " ", "" ) == key[ 2 ] ), None )
                    if man is not None:
                        for h, s in man[ 0 ]:
                            add( 16 + h * 16 + s, label, n )
                        continue
                    if env is None:
                        env = proc_env( lines, p, allsrc )
                    args = split_args( a )
                    hs, ss = ( evaluate( args[ 0 ], env ), evaluate( args[ 1 ], env ) ) if len( args ) == 2 else ( None, None )
                    if hs is None or ss is None:
                        problems.append( "%s line %d: %s(%s) cannot be evaluated: add it to MANUAL" % ( tag, n, fn, a ) )
                        continue
                    for h in hs:
                        for s in ss:
                            if 0 <= h <= 14 and 0 <= s <= 15:
                                add( 16 + h * 16 + s, label, n )
                            else:
                                problems.append( "%s line %d: %s(%s) gives hue %d shade %d, outside the palette" % ( tag, n, fn, a, h, s ) )
    # the indoor pictures: DATA "wall"/"art",size,colours,"pairs of letters hue / shade"
    wall = art = 0
    for n, t in game:
        m = re.match( r'\s*DATA\s+"(wall|art)",(\d+),(\d+),"([A-Z]+)"', t )
        if m:
            lab = "wallpaper %d" % wall if m.group( 1 ) == "wall" else "painting %d" % art
            if m.group( 1 ) == "wall":
                wall += 1
            else:
                art += 1
            pr = m.group( 4 )
            for k in range( 0, len( pr ), 2 ):
                add( 16 + ( ord( pr[ k ] ) - 65 ) * 16 + ord( pr[ k + 1 ] ) - 65, "INDOORTEX " + lab, 0 )
    for h, s, what in HOUSEMATS:
        add( 16 + h * 16 + s, "engine: " + what, 0 )
    add( 0, "see-through: the edges of the road / leaf / window pictures, collision boxes, the missing panes", 0 )
    add( 1, "VEIL: the opaque level of the blackout veil", 0 )
    for e in range( 2, 16 ):
        add( e, "VEILPAL / VEIL: the blackout veil, level %d" % ( e - 1 ), 0 )
    add( 5, "M3D HOUSEPIC 36,5: the tint of the see-through window panes", 0 )
    return use, problems

def fmt_use( u ):
    u = dict( u )
    if not u:
        return "(nothing found)"
    parts, pics = [], { "wallpaper": [], "painting": [] }
    for lab in list( u ):                                   # the indoor pictures in one item: "INDOORTEX wallpapers 0, 6, paintings 1, 5"
        m = re.match( r"INDOORTEX (wallpaper|painting) (\d+)$", lab )
        if m:
            pics[ m.group( 1 ) ].append( int( m.group( 2 ) ) ); del u[ lab ]
    if pics[ "wallpaper" ] or pics[ "painting" ]:
        u[ "INDOORTEX " + ", ".join( "%ss %s" % ( k, ", ".join( str( x ) for x in sorted( v ) ) ) for k, v in pics.items() if v ) ] = set()
    for lab in sorted( u ):
        ls = sorted( x for x in u[ lab ] if x )
        parts.append( lab + ( " " + ", ".join( str( x ) for x in ls[ :4 ] ) + ( " ..." if len( ls ) > 4 else "" ) if ls else "" ) )
    return "; ".join( parts )

def tables():
    pal = palette()
    use, problems = collect()
    def name( i ):
        if i < 16:
            return "special"
        return "%s %d" % ( HUENAME[ ( i - 16 ) // 16 ], ( i - 16 ) % 16 )
    def row( i ):
        return "| %d | `%08X` | %s | %s |" % ( i, pal[ i ], name( i ), fmt_use( use[ i ] ).replace( "|", "/" ) )
    head = "| Index | ARGB | Hue, shade | Used by |\n|---:|---|---|---|"
    unused = [ i for i in range( 256 ) if not use[ i ] ]
    out = [ "<!-- PALETTE-BEGIN (made by tools/palette1987.py; do not edit by hand) -->", "",
            "Entries with no use found: %d of 256%s." % ( len( unused ), ( " (" + ", ".join( str( i ) for i in unused ) + ")" ) if unused else "" ), "",
            "#### Sorted by color index", "", head ] + [ row( i ) for i in range( 256 ) ] + [ "", "#### Sorted by ARGB value", "", head ]
    out += [ row( i ) for i in sorted( range( 256 ), key=lambda i: ( pal[ i ], i ) ) ]
    out += [ "", "<!-- PALETTE-END -->" ]
    return "\n".join( out ), problems

def main():
    text, problems = tables()
    for p in problems:
        print( "palette1987: " + p, file=sys.stderr )
    doc = open( DOC, encoding="utf-8" ).read()
    m = re.search( r"<!-- PALETTE-BEGIN.*?<!-- PALETTE-END -->", doc, re.S )
    if not m:
        print( "palette1987: no <!-- PALETTE-BEGIN --> ... <!-- PALETTE-END --> in docs/1987.md", file=sys.stderr )
        return 2
    new = doc[ :m.start() ] + text + doc[ m.end(): ]
    if "--check" in sys.argv[ 1: ]:
        if new != doc or problems:
            print( "palette1987: the palette tables in docs/1987.md are not current (python3 tools/palette1987.py)", file=sys.stderr )
            return 1
        return 0
    if new != doc:
        open( DOC, "w", encoding="utf-8" ).write( new )
    return 1 if problems else 0

if __name__ == "__main__":
    sys.exit( main() )
