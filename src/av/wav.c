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

#include "wav.h"

static void wr16( uint8_t* p, uint32_t v ) { p[0] = (uint8_t) v; p[1] = (uint8_t)( v >> 8 ); }
static void wr32( uint8_t* p, uint32_t v ) { wr16( p, v ); wr16( p + 2, v >> 16 ); }

void wav_header( uint8_t* o, int rate, int channels, uint64_t databytes ) {
    uint64_t maxdata = UINT64_C(0xFFFFFFFF) - ( WAV_HEADER - 8 );
    if ( databytes > maxdata ) {
        databytes = maxdata & ~UINT64_C(3);
    }
    memset( o, 0, WAV_HEADER );
    memcpy( o, "RIFF", 4 ); wr32( o + 4, (uint32_t)( databytes + WAV_HEADER - 8 ) );
    memcpy( o + 8, "WAVE", 4 );
    memcpy( o + 12, "fmt ", 4 ); wr32( o + 16, 16 );
    wr16( o + 20, 1 );                                          // PCM
    wr16( o + 22, (uint32_t) channels );
    wr32( o + 24, (uint32_t) rate );
    wr32( o + 28, (uint32_t)( rate * channels * 2 ) );          // bytes a second
    wr16( o + 32, (uint32_t)( channels * 2 ) );                 // bytes a frame
    wr16( o + 34, 16 );
    memcpy( o + 36, "data", 4 ); wr32( o + 40, (uint32_t) databytes );
}

void wav_pcm16( const float* in, size_t n, uint8_t* out ) {
    for ( size_t i=0; i < n; ++i ) {
        float v = in[i];
        if ( !( v > -1.0f ) ) {                                 // (also NaN)
            v = -1.0f;
        } else if ( v > 1.0f ) {
            v = 1.0f;
        }
        int s = (int) lrintf( v * 32767.0f );
        uint16_t u = (uint16_t)(int16_t) s;
        out[2*i] = (uint8_t) u; out[2*i+1] = (uint8_t)( u >> 8 );
    }
}

bool wav_open( wav_t* w, const char* path, int rate, int channels ) {
    memset( w, 0, sizeof(*w) );
    if ( rate < 1 || channels < 1 || channels > 8 ) {
        return false;
    }
    w->rate = rate; w->channels = channels;
    w->f = fopen( path, "wb" );
    if ( w->f == 0 ) {
        return false;
    }
    uint8_t h[WAV_HEADER];
    wav_header( h, rate, channels, 0 );
    if ( fwrite( h, 1U, WAV_HEADER, w->f ) != WAV_HEADER ) {
        w->err = true;
    }
    return true;
}

bool wav_write( wav_t* w, const float* samples, size_t frames ) {
    if ( w->f == 0 ) {
        return false;
    }
    uint8_t buf[4096];
    size_t n = frames * (size_t) w->channels, done = 0;
    while ( done < n ) {
        size_t k = n - done;
        if ( k > sizeof(buf) / 2U ) {
            k = sizeof(buf) / 2U;
        }
        wav_pcm16( samples + done, k, buf );
        if ( fwrite( buf, 1U, 2U * k, w->f ) != 2U * k ) {
            w->err = true;
            return false;
        }
        done += k;
    }
    w->frames += frames;
    return !w->err;
}

bool wav_close( wav_t* w ) {
    if ( w->f == 0 ) {
        return false;
    }
    bool ok = !w->err;
    uint8_t h[WAV_HEADER];
    wav_header( h, w->rate, w->channels, w->frames * (uint64_t) w->channels * 2U );
    if ( fseek( w->f, 0L, SEEK_SET ) != 0 || fwrite( h, 1U, WAV_HEADER, w->f ) != WAV_HEADER ) {
        ok = false;
    }
    if ( fclose( w->f ) != 0 ) {
        ok = false;
    }
    w->f = 0;
    return ok;
}
