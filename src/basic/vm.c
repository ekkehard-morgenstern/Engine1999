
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

#include <ctype.h>
#include "vm.h"
#include "printusing.h"
#include "clipboard.h"
#include "iodev.h"
#include "keyseq.h"
#include "keystate.h"
#include "sprscreen.h"
#include "gfxops.h"
#include "mml.h"
#include "joy.h"
#include "noise.h"
#include "fixclock.h"
#include "rex.h"
#include "instset.h"

// -- helpers ---------------------------------------------------------------

static bool vm_randomize( vm_t* vm, bool hasseed );

static void vm_chanstate_default( vm_chanstate_t* st ) {
    st->wave = 0;
    st->env[0] = -1.0f; st->env[1] = st->env[2] = st->env[3] = 0.0f;
    st->vib[0] = st->vib[1] = 0.0f;
    st->trem[0] = st->trem[1] = 0.0f;
    st->cut = -1.0f;
    st->pan = 0.0f;
}

void init_vm( vm_t* vm, codegen_t* cgen, varmem_t* vmem ) {
    vm->cgen     = cgen;
    vm->vmem     = vmem;
    vm->subkey   = 0;
    vm->subkeylen = 0;
    vm->fuse     = 0;
    vm->fusesize = 0;
    vm->fusing   = false;
    vm->dstack   = 0;
    vm->dsp      = 0;
    vm->dmax     = 0;
    vm->rstack   = 0;
    vm->rsp      = 0;
    vm->rmax     = 0;
    vm->ctxs     = 0;
    vm->nctx     = 0;
    vm->maxctx   = 0;
    vm->pc       = UINT32_C(0);
    vm->datapos  = cgen->datafirst;
    vm->moddata  = 0;
    vm->nmoddata = 0;
    vm->line     = LINENO_NONE;
    vm->maxsteps = UINT64_C(0);
    vm->debug = false;
    vm->suspended = false;
    vm->breakpoints = 0;
    vm->nbreakpoints = 0;
    vm->stopreason = VMSTOP_NONE;
    vm->brkhit = false;
    vm->channel  = 0;
    vm->column   = 0;
    vm->userdata = 0;
    vm->print    = 0;
    vm->printn   = 0;
    vm->report   = 0;
    vm->inkey    = 0;
    vm->keyback  = 0;
    vm->escbreak = true;
    vm->breakesc = 0;
    vm->sound    = 0;
    memset( vm->sfx, 0, sizeof(vm->sfx) );
    memset( vm->sfx_defined, 0, sizeof(vm->sfx_defined) );
    vm->instdefined = 0;
    for ( int c=0; c < SND_NCHAN; ++c ) vm_chanstate_default( &vm->chanstate[c] );
    vm->input    = 0;
    vm->interrupt = 0;
    vm->getkey   = 0;
    vm->inbuf    = 0;
    vm->inlen    = vm->inpos = 0;
    vm->inredo   = 0;
    vm->save     = 0;
    vm->list     = 0;
    vm->deletelines = 0;
    vm->renumber = 0;
    iotab_init( &vm->io );
    vm->errset = vm->errgosub = vm->errinhandler = vm->errcaught = false;
    vm->resumestate = 0;
    vm->errtarget = 0; vm->errrsp = 0;
    vm->errlast[0] = vm->errtext[0] = '\0';
    vm->errlastline = vm->errtextline = 0;
    vm->fields = 0;
    vm->numfields = vm->capfields = 0;
    vm->rndlast = 0.0;
    vm->angmode = 2;
    vm_randomize( vm, false );          // RND is different every time unless the program seeds it
    vm->gfx = 0;
    vm->colpending = false;
    vm->mousepending = false;
    vm->mouseseen = 0;
    vm->joypending = false;
    vm->joyseen = 0;
    vm->keypending = false;
    vm->keyseen = 0;
    vm->uipending = false;
    vm->uiseen = 0;
    vm->sprpending = false;
    vm->sprseen = 0;
    vm->design.active = false;
    snprintf( vm->addrcur, sizeof(vm->addrcur), "file" );
    snprintf( vm->addrprev, sizeof(vm->addrprev), "file" );
    vm->iofail = 0;
    vm->inerr = 0;
    vm->merge    = 0;
    vm->eval     = 0;
    vm->evaldepth = 0;
    memset( vm->timers, 0, sizeof(vm->timers) );
    vm->numtimers = 0;
    vm->irqdepth = 0;
    vm->irqsafe = false;
    vm->irqpending = false;
    vm->files    = 0;
    vm->libraries = 0;
    vm->argc     = 0;
    vm->argv     = 0;
    vm->build    = 0;
    vm->request  = VMREQ_NONE;
    vm->reqname  = 0;
    vm->reqline  = -1;
    vm->reqlabel = 0;
    vm->reqmerge = false;
    vm->reqstep  = -1;
    memset( &vm->stopped, 0, sizeof(vm->stopped) );
    vm->trace    = false;
    vm->ram      = 0;
    clock_gettime( CLOCK_MONOTONIC, &vm->started );
    vm->startfix = fixclock_on() ? fixclock_ns() : 0;
}

static void vm_clear_stacks( vm_t* vm ) {
    while ( vm->dsp ) {
        vmval_t* v = &vm->dstack[ --vm->dsp ];
        if ( v->isstr ) {
            free( v->str );
        }
    }
    vm->rsp = 0;
    free( vm->inbuf );
    vm->inbuf = 0;
    // function contexts still open (after an error): free the saved strings
    while ( vm->nctx ) {
        vm_context_t* ctx = &vm->ctxs[ --vm->nctx ];
        for ( size_t i = ctx->numsaved; i > 0; --i ) {
            vm_savedvar_t* sv = &ctx->saved[ i - 1U ];
            if ( sv->isarray ) {
                vmem_array_restore( vm->vmem, sv->varoffs, &sv->arr );
            } else if ( sv->value.isstr ) {
                free( sv->value.str );
            }
        }
        ctx->numsaved = 0;
    }
}

// -- STOP / CONT -------------------------------------------------------------

// gives back what the open calls of a context list hold (array parameters, strings) and frees the list
static void vm_free_contexts( vm_t* vm, vm_context_t* ctxs, size_t nctx, size_t maxctx ) {
    for ( size_t c = nctx; c > 0; --c ) {
        vm_context_t* ctx = &ctxs[ c - 1U ];
        for ( size_t i = ctx->numsaved; i > 0; --i ) {
            vm_savedvar_t* sv = &ctx->saved[ i - 1U ];
            if ( sv->isarray ) {
                vmem_array_restore( vm->vmem, sv->varoffs, &sv->arr );
            } else if ( sv->value.isstr ) {
                free( sv->value.str );
            }
        }
    }
    for ( size_t c=0; c < maxctx; ++c ) {
        free( ctxs[c].saved );
    }
    free( ctxs );
}

void vm_discard_stop( vm_t* vm ) {
    vm_stopstate_t* st = &vm->stopped;
    if ( !st->valid ) {
        return;
    }
    for ( size_t i=0; i < st->dsp; ++i ) {
        if ( st->dstack[i].isstr ) {
            free( st->dstack[i].str );
        }
    }
    free( st->dstack );
    free( st->rstack );
    vm_free_contexts( vm, st->ctxs, st->nctx, st->maxctx );
    memset( st, 0, sizeof(*st) );
}

// STOP and the Break key: keep the stacks and the next instruction for CONT (only for the code of the program, not of a direct line)
static void vm_save_stop( vm_t* vm, uint32_t pc ) {
    if ( pc >= vm->cgen->progsize ) {
        return;
    }
    vm_discard_stop( vm );
    vm_stopstate_t* st = &vm->stopped;
    st->valid = true;
    st->pc = pc;
    st->line = vm->line;
    st->dstack = vm->dstack; st->dsp = vm->dsp; st->dmax = vm->dmax;
    st->rstack = vm->rstack; st->rsp = vm->rsp; st->rmax = vm->rmax;
    st->ctxs = vm->ctxs; st->nctx = vm->nctx; st->maxctx = vm->maxctx;
    vm->dstack = 0; vm->dsp = vm->dmax = 0;
    vm->rstack = 0; vm->rsp = vm->rmax = 0;
    vm->ctxs = 0; vm->nctx = vm->maxctx = 0;
}

void vm_clear_request( vm_t* vm ) {
    vm->request = VMREQ_NONE;
    free( vm->reqname );
    vm->reqname = 0;
    vm->reqline = -1;
    free( vm->reqlabel );
    vm->reqlabel = 0;
    vm->reqmerge = false;
}

void cleanup_vm( vm_t* vm ) {
    vm_discard_stop( vm );
    free( vm->subkey );
    vm->subkey = 0;
    vm->subkeylen = 0;
    free( vm->fuse );
    vm->fuse = 0;
    vm->fusesize = 0;
    vm->fusing = false;
    free( vm->moddata );
    vm->moddata = 0;
    vm->nmoddata = 0;
    free( vm->ram );
    vm->ram = 0;
    iotab_closeall( &vm->io );
    free( vm->fields );
    vm->fields = 0;
    vm->numfields = vm->capfields = 0;
    for ( int i=0; i < SND_MAXSFX; ++i ) {
        mml_free( &vm->sfx[i] );
        vm->sfx_defined[i] = false;
    }
    vm->instdefined = 0;                                    // the program's instruments go (the channels keep the snapshots they hold)
    vm_clear_request( vm );
    vm_clear_stacks( vm );
    free( vm->dstack );
    free( vm->rstack );
    for ( size_t i=0; i < vm->maxctx; ++i ) {
        free( vm->ctxs[i].saved );
    }
    free( vm->ctxs );
    vm->ctxs = 0; vm->nctx = vm->maxctx = 0;
    vm->dstack = 0; vm->dsp = vm->dmax = 0;
    vm->rstack = 0; vm->rsp = vm->rmax = 0;
}

static void vm_report_error( vm_t* vm, const char* text ) {
    if ( vm->errcaught ) {
        return;                 // the first error of a failing statement counts
    }
    if ( vm->errset && !vm->errinhandler && strcmp( text, "Break" ) != 0 && strcmp( text, "Step limit exceeded" ) != 0 ) {
        snprintf( vm->errtext, sizeof(vm->errtext), "%s", text );       // ON ERROR: kept for the handler, not reported
        vm->errtextline = vm->line != LINENO_NONE ? (uint32_t) vm->line : 0U;
        vm->errcaught = true;
        vm->errpc = vm->steppc;
        return;
    }
    char buf[240];
    const cgen_module_t* lib = vm->cgen != 0 && vm->line != LINENO_NONE ? cgen_module_at( vm->cgen, vm->steppc ) : 0;
    if ( vm->line != LINENO_NONE && lib != 0 ) {
        snprintf( buf, sizeof(buf), "? %s in line %u of the library %s\n", text, (unsigned) vm->line, lib->name );
    } else if ( vm->line != LINENO_NONE ) {
        snprintf( buf, sizeof(buf), "? %s in line %u\n", text, (unsigned) vm->line );
    } else {
        snprintf( buf, sizeof(buf), "? %s\n", text );
    }
    if ( vm->report ) {
        vm->report( vm, vm->userdata, buf );
    } else {
        fputs( buf, stderr );
    }
}

// -- error numbers (ERR, ERROR n) ------------------------------------------

// The messages of the run time errors that have a number (the numbers are those of GW-BASIC where there is one). Other messages are 255.
static const struct { int num; const char* text; } errtab[] = {
    { 4, "Out of DATA" }, { 5, "Illegal argument" }, { 6, "Overflow" }, { 7, "Out of memory" }, { 9, "Subscript out of range" },
    { 11, "Division by zero" }, { 13, "Type mismatch" }, { 15, "String too long" }, { 52, "Bad file number" }, { 53, "File not found" }, { 68, "Device not found" },
    { 0, 0 }
};

// the number of an error message: the table entry the text begins with, "Error n" gives n, anything else 255; "" (no error yet) is 0
static int vm_error_number( const char* text ) {
    if ( text[0] == '\0' ) {
        return 0;
    }
    if ( strncmp( text, "Error ", 6U ) == 0 && text[6] >= '0' && text[6] <= '9' ) {
        return atoi( text + 6 );
    }
    for ( int i=0; errtab[i].num; ++i ) {
        size_t len = strlen( errtab[i].text );
        if ( strncmp( text, errtab[i].text, len ) == 0 && ( text[len] == '\0' || text[len] == ' ' || text[len] == '(' ) ) {
            return errtab[i].num;
        }
    }
    return 255;
}

// the text for ERROR n
static const char* vm_error_text( int n, char* buf, size_t bufsz ) {
    for ( int i=0; errtab[i].num; ++i ) {
        if ( errtab[i].num == n ) {
            return errtab[i].text;
        }
    }
    snprintf( buf, bufsz, "Error %d", n );
    return buf;
}

// always false, so that callers can write "return vm_error( ... )" (the compiler knows the value)
static bool vm_error( vm_t* vm, const char* text ) {
    vm_report_error( vm, text );
    return false;
}

// writes len bytes (zero bytes included) to the current channel
static void vm_out_bytes( vm_t* vm, const char* text, size_t len ) {
    if ( vm->channel > 0 ) {
        // a file or device opened with OPEN
        const char* err = 0;
        if ( !iotab_write( &vm->io, vm->channel, text, len, &err ) && vm->iofail == 0 ) {
            vm->iofail = err ? err : "Device I/O error";
        }
        return;
    }
    if ( vm->printn ) {
        vm->printn( vm, vm->userdata, vm->channel, text, len );
    } else {
        // a host without zero byte support: the pieces between the zero bytes
        for ( size_t i=0; i < len; ) {
            size_t n = strnlen( text + i, len - i );
            if ( n > 0 ) {
                char* piece = (char*) malloc( n + 1U );
                if ( piece == 0 ) {
                    return;
                }
                memcpy( piece, text + i, n );
                piece[n] = '\0';
                if ( vm->print ) {
                    vm->print( vm, vm->userdata, vm->channel, piece );
                } else {
                    fputs( piece, stdout );
                }
                free( piece );
            }
            i += n + 1U;        // (the zero byte is left out)
        }
    }
    for ( size_t i=0; i < len; ++i ) {
        if ( text[i] == '\n' ) {
            vm->column = 0;
        } else {
            ++vm->column;
        }
    }
}

// writes a text to the current channel (the screen or a file / device opened with OPEN); used by LIST to a channel
void vm_out_text( vm_t* vm, const char* text ) {
    vm_out_bytes( vm, text, strlen( text ) );
}

static void vm_out( vm_t* vm, const char* text ) {
    vm_out_bytes( vm, text, strlen( text ) );
}

// -- stacks ----------------------------------------------------------------

static bool vm_dpush_grow( vm_t* vm );

static inline bool vm_dpush( vm_t* vm, vmval_t val ) {
    if ( __builtin_expect( vm->dsp == vm->dmax, 0 ) && !vm_dpush_grow( vm ) ) {
        return false;
    }
    vm->dstack[ vm->dsp++ ] = val;
    return true;
}

static bool vm_dpush_grow( vm_t* vm ) {
    {
        size_t newmax = vm->dmax ? vm->dmax * 2U : 64U;
        vmval_t* p = (vmval_t*) realloc( vm->dstack, newmax * sizeof(vmval_t) );
        if ( p == 0 ) {
            return vm_error( vm, "Out of memory" );
        }
        vm->dstack = p;
        vm->dmax = newmax;
    }
    return true;
}

static inline bool vm_dpush_num( vm_t* vm, double num ) {
    vmval_t v; v.isstr = false; v.num = num;
    return vm_dpush( vm, v );
}

static bool vm_dpop( vm_t* vm, vmval_t* pval ) {
    if ( vm->dsp == 0 ) {
        pval->isstr = false;        // (a defined value for the callers that look at it anyway)
        pval->num = 0.0;
        return vm_error( vm, "Data stack underflow" );
    }
    *pval = vm->dstack[ --vm->dsp ];
    return true;
}

static bool vm_dpop_num( vm_t* vm, double* pnum ) {
    vmval_t v;
    *pnum = 0.0;
    if ( !vm_dpop( vm, &v ) ) {
        return false;
    }
    if ( v.isstr ) {
        free( v.str );
        return vm_error( vm, "Type mismatch (number expected)" );
    }
    *pnum = v.num;
    return true;
}

// pops a string; the caller owns the result
static bool vm_dpop_bstr( vm_t* vm, char** pstr, size_t* plen ) {
    vmval_t v; v.isstr = false; v.len = 0; v.num = 0.0;
    *pstr = 0; *plen = 0;
    if ( !vm_dpop( vm, &v ) ) {
        return false;
    }
    if ( !v.isstr ) {
        return vm_error( vm, "Type mismatch (string expected)" );
    }
    *pstr = v.str;
    *plen = v.len;
    return true;
}

// pops a string that is used as a C string (a name, a command, music): a zero byte in it is refused
static bool vm_dpop_str( vm_t* vm, char** pstr ) {
    size_t len = 0;
    if ( !vm_dpop_bstr( vm, pstr, &len ) ) {
        return false;
    }
    if ( strlen( *pstr ) != len ) {
        free( *pstr );
        *pstr = 0;
        return vm_error( vm, "Illegal argument (zero byte in string)" );
    }
    return true;
}

static bool vm_rpush( vm_t* vm, uint32_t addr ) {
    if ( vm->rsp == vm->rmax ) {
        size_t newmax = vm->rmax ? vm->rmax * 2U : 64U;
        uint32_t* p = (uint32_t*) realloc( vm->rstack, newmax * sizeof(uint32_t) );
        if ( p == 0 ) {
            return vm_error( vm, "Out of memory" );
        }
        vm->rstack = p;
        vm->rmax = newmax;
    }
    vm->rstack[ vm->rsp++ ] = addr;
    return true;
}

static bool vm_rpop( vm_t* vm, uint32_t* paddr ) {
    if ( vm->rsp == 0 ) {
        return vm_error( vm, "Return stack underflow" );
    }
    *paddr = vm->rstack[ --vm->rsp ];
    return true;
}

// -- values ----------------------------------------------------------------

static int32_t vm_to_int32( double num ) {
    if ( num != num ) {
        return 0;
    }
    if ( num >= 2147483647.0 ) {
        return INT32_MAX;
    }
    if ( num <= -2147483648.0 ) {
        return INT32_MIN;
    }
    return (int32_t) num;
}

static char* vm_new_string( vm_t* vm, const char* text, size_t len ) {
    if ( len > UINT16_MAX ) {
        vm_error( vm, "String too long" );
        return 0;
    }
    char* s = (char*) malloc( len + 1U );
    if ( s == 0 ) {
        vm_error( vm, "Out of memory" );
        return 0;
    }
    if ( len ) {
        memcpy( s, text, len );
    }
    s[ len ] = '\0';
    return s;
}

static bool vm_push_string_n( vm_t* vm, char* s, size_t len ) {
    // takes ownership of s (len bytes, followed by a zero byte)
    vmval_t v; v.isstr = true; v.len = (uint32_t) len; v.str = s;
    if ( !vm_dpush( vm, v ) ) {
        free( s );
        return false;
    }
    return true;
}

// ... of a C string
static bool vm_push_string( vm_t* vm, char* s ) {
    return vm_push_string_n( vm, s, strlen( s ) );
}

// pushes a copy of len bytes (zero bytes included): the way to make a binary string (the number packing functions use it)
static bool vm_push_bytes( vm_t* vm, const char* text, size_t len ) {
    char* s = vm_new_string( vm, text, len );
    return s && vm_push_string_n( vm, s, len );
}

static double vm_extract_float( const uint8_t* mem ) {
    uint64_t val = 0;
    for ( unsigned i=0; i < 8U; ++i ) {
        val = ( val << UINT8_C(8) ) | mem[i];
    }
    union { uint64_t ui64; double dbl; } u;
    u.ui64 = val;
    return u.dbl;
}

// returns the segment (code or data) and its size
static const uint8_t* vm_segment( const vm_t* vm, bool code, uint32_t* psize ) {
    if ( code ) {
        *psize = vm->cgen->codesize;
        return vm->cgen->code;
    }
    *psize = vm->cgen->datasize;
    return vm->cgen->data;
}

// pops an address from the data stack and checks that <size> bytes are available there
static bool vm_pop_address( vm_t* vm, bool code, uint32_t size, const uint8_t** pmem, uint32_t* pavail ) {
    double addr = 0.0;
    if ( !vm_dpop_num( vm, &addr ) ) {
        return false;
    }
    uint32_t segsize = 0;
    const uint8_t* seg = vm_segment( vm, code, &segsize );
    if ( !( addr >= 0.0 && addr < (double) segsize ) || (uint32_t) addr + size > segsize ) {
        return vm_error( vm, "Address out of range" );
    }
    *pmem = &seg[ (uint32_t) addr ];
    *pavail = segsize - (uint32_t) addr;
    return true;
}

// -- numbers and printing --------------------------------------------------

static void vm_format_number( double num, char buf[40] ) {
    snprintf( buf, 40U, "%.15g", num );
}

static bool vm_print_sep( vm_t* vm, bool hassep, uint16_t sep ) {
    if ( hassep && ( sep & PRTARG_WRITE ) != 0 ) {
        vm_out( vm, ( sep & ( VM_PRINT_SEP_SEMIC | VM_PRINT_SEP_COMMA ) ) != 0 ? "," : "\n" );      // WRITE
        return true;
    }
    if ( !hassep || sep == VM_PRINT_SEP_NONE ) {
        vm_out( vm, "\n" );
    } else if ( sep == VM_PRINT_SEP_COMMA ) {
        char pad[ VM_ZONE_WIDTH + 1U ];
        unsigned n = VM_ZONE_WIDTH - ( vm->column % VM_ZONE_WIDTH );
        memset( pad, ' ', n );
        pad[n] = '\0';
        vm_out( vm, pad );
    } else if ( sep != VM_PRINT_SEP_SEMIC ) {
        return vm_error( vm, "Bad print separator" );
    }
    return true;
}

static bool vm_branch_to( vm_t* vm, uint32_t target );

// -- PRINT USING -----------------------------------------------------------

// PUSG 0: takes the format from the stack
static bool vm_using_begin( vm_t* vm ) {
    char* str = 0;
    size_t slen = 0;
    if ( !vm_dpop_bstr( vm, &str, &slen ) ) {
        return false;
    }
    if ( slen >= sizeof(vm->usefmt) ) {
        free( str );
        return vm_error( vm, "Illegal argument (format longer than 255 bytes)" );
    }
    memcpy( vm->usefmt, str, slen );
    free( str );
    vm->uselen = slen;
    vm->usepos = 0;
    vm->useactive = true;
    vm->usehasfield = pu_has_field( vm->usefmt, slen );
    return true;
}

// prints the literal text up to the next field (and no field)
static void vm_using_trailing( vm_t* vm ) {
    char lit[256];
    size_t n = 0;
    pu_field_t f;
    size_t end = pu_next( vm->usefmt, vm->uselen, vm->usepos, lit, &n, &f );
    if ( f.kind == PU_NONE ) {
        vm_out_bytes( vm, lit, n );
        vm->usepos = end;
    } else {
        vm_out_bytes( vm, lit, n );
        vm->usepos = f.start;                   // the next field stays where it is (and the text in front of it is printed)
    }
}

// PUSG 1: the end of the statement
static bool vm_using_end( vm_t* vm ) {
    if ( vm->useactive ) {
        vm_using_trailing( vm );
        vm->useactive = false;
    }
    return true;
}

// puts a value into the next field; the separator (parameter of PNUM / PSTR) decides what follows
static bool vm_using_item( vm_t* vm, bool isstr, double num, const char* str, size_t slen, bool hassep, uint16_t sep ) {
    if ( !vm->useactive ) {
        return vm_error( vm, "PRINT USING without a format" );
    }
    char* out = 0;
    size_t outlen = 0;
    int rc = pu_item( vm->usefmt, vm->uselen, &vm->usepos, false, isstr, num, str, slen, &out, &outlen );
    switch ( rc ) {
        case PU_OK:         break;
        case PU_NOFIELD:    return vm_error( vm, "Illegal argument (the format has no field)" );
        case PU_NUMTOSTR:   return vm_error( vm, "Type mismatch (the field is a string field)" );
        case PU_STRTONUM:   return vm_error( vm, "Type mismatch (the field is a number field)" );
        default:            return vm_error( vm, "Out of memory" );
    }
    vm_out_bytes( vm, out, outlen );
    free( out );
    if ( !hassep || ( sep & ( VM_PRINT_SEP_SEMIC | VM_PRINT_SEP_COMMA ) ) == 0 ) {
        vm_using_trailing( vm );                // the last value: the text behind its field, then the line end
        vm_out( vm, "\n" );
    }
    return true;
}

// CLPG ( -- text ): CLIPBOARD$
static bool vm_clipboard_get( vm_t* vm ) {
    size_t len = 0;
    char* text = vm->clipget != 0 ? vm->clipget( vm, vm->userdata, &len ) : clip_internal_get( &len );
    if ( text == 0 ) {
        return vm_push_bytes( vm, "", 0 );
    }
    if ( len > UINT16_MAX ) {
        free( text );
        return vm_error( vm, "String too long" );
    }
    bool ok = vm_push_bytes( vm, text, len );
    free( text );
    return ok;
}

// CLPS ( text -- ): CLIPBOARD a$
static bool vm_clipboard_set( vm_t* vm ) {
    char* str = 0;
    size_t slen = 0;
    if ( !vm_dpop_bstr( vm, &str, &slen ) ) {
        return false;
    }
    if ( vm->clipset != 0 ) {
        vm->clipset( vm, vm->userdata, str, slen );
    } else {
        clip_internal_set( str, slen );
    }
    free( str );
    return true;
}

// TOOL ( name [arg] -- ): TOOL name$ [, arg$]
static bool vm_run_tool( vm_t* vm, bool hasarg ) {
    char *name = 0, *arg = 0;
    if ( hasarg && !vm_dpop_str( vm, &arg ) ) {
        return false;
    }
    if ( !vm_dpop_str( vm, &name ) ) {
        free( arg );
        return false;
    }
    bool ok = true;
    if ( vm->tool == 0 ) {
        ok = vm_error( vm, "TOOL is not available in the console host" );
    } else {
        const char* err = vm->tool( vm, vm->userdata, name, arg != 0 ? arg : "" );
        if ( err != 0 ) {
            ok = vm_error( vm, err );
        }
        vm->column = 0;
    }
    free( name );
    free( arg );
    return ok;
}

// FMTS ( value format -- text ): FORMAT$( value, format$ ): the value in the first field of the format, with the literal text around it
static bool vm_format_function( vm_t* vm, uint16_t isstr ) {
    char *fmt = 0, *sval = 0;
    size_t flen = 0, slen = 0;
    double num = 0.0;
    if ( !vm_dpop_bstr( vm, &fmt, &flen ) ) {
        return false;
    }
    if ( isstr ? !vm_dpop_bstr( vm, &sval, &slen ) : !vm_dpop_num( vm, &num ) ) {
        free( fmt );
        return false;
    }
    char* out = 0;
    size_t outlen = 0, pos = 0;
    int rc = pu_item( fmt, flen, &pos, true, isstr != 0, num, sval, slen, &out, &outlen );
    free( fmt );
    free( sval );
    switch ( rc ) {
        case PU_OK:         break;
        case PU_NOFIELD:    return vm_error( vm, "Illegal argument (the format has no field)" );
        case PU_NUMTOSTR:   return vm_error( vm, "Type mismatch (the field is a string field)" );
        case PU_STRTONUM:   return vm_error( vm, "Type mismatch (the field is a number field)" );
        default:            return vm_error( vm, "Out of memory" );
    }
    if ( outlen > UINT16_MAX ) {
        free( out );
        return vm_error( vm, "String too long" );
    }
    bool ok = vm_push_bytes( vm, out, outlen );
    free( out );
    return ok;
}


// -- variables -------------------------------------------------------------

// the number of subscripts that stands for "a string subscript" (the key is in vm->subkey)
#define VM_KEYSUB   UINT8_C(0XFF)

// reads a regular variable or an array element into a value (a string is copied to the heap)
static bool vm_get_value( vm_t* vm, uint16_t varoffs, uint8_t vartype, uint8_t numdims, const int32_t* diminx, vmval_t* pval ) {
    varvalue_t value;
    bool got = numdims == VM_KEYSUB ? vmem_assoc_get( vm->vmem, varoffs, vartype, vm->subkey ? vm->subkey : "", vm->subkeylen, &value ) :
               vmem_get_var( vm->vmem, varoffs, vartype, numdims, diminx, &value );
    if ( !got ) {
        return vm_error( vm, vm->vmem->errtext ? vm->vmem->errtext : numdims ? "Subscript out of range" : "Undefined variable" );
    }
    pval->isstr = false;
    switch ( vartype & VARTYPEM_BASE ) {
        case VARTYPEV_FLOAT:
            pval->num = value.dblval;
            return true;
        case VARTYPEV_INT:
            pval->num = (double) value.intval;
            return true;
        case VARTYPEV_STR:
            if ( value.strlen > UINT16_MAX ) {
                return vm_error( vm, "String too long" );
            }
            pval->isstr = true;
            pval->len = value.strptr ? (uint32_t) value.strlen : 0U;
            pval->str = vm_new_string( vm, value.strptr ? value.strptr : "", value.strptr ? value.strlen : 0U );
            return pval->str != 0;
        default:
            break;
    }
    return vm_error( vm, "Unsupported variable type" );
}

// writes a value to a regular variable or an array element; takes ownership of a string value
static bool vm_set_value( vm_t* vm, uint16_t varoffs, uint8_t vartype, uint8_t numdims, const int32_t* diminx, vmval_t val ) {
    varvalue_t value;
    memset( &value, 0, sizeof(value) );
    bool wantstr = ( vartype & VARTYPEM_BASE ) == VARTYPEV_STR;
    if ( val.isstr != wantstr ) {
        if ( val.isstr ) {
            free( val.str );
        }
        return vm_error( vm, wantstr ? "Type mismatch (string expected)" : "Type mismatch (number expected)" );
    }
    switch ( vartype & VARTYPEM_BASE ) {
        case VARTYPEV_FLOAT:
            value.dblval = val.num;
            break;
        case VARTYPEV_INT:
            if ( !( val.num > -32769.0 && val.num < 32768.0 ) ) {
                return vm_error( vm, "Integer out of range" );
            }
            value.intval = (int16_t) val.num;
            break;
        case VARTYPEV_STR: {
            size_t len = val.len;
            if ( len > UINT16_MAX ) {
                free( val.str );
                return vm_error( vm, "String too long" );
            }
            value.strptr = val.str;     // the variable makes its own copy
            value.strlen = len;
            if ( !( numdims == VM_KEYSUB ? vmem_assoc_set( vm->vmem, varoffs, vartype, vm->subkey ? vm->subkey : "", vm->subkeylen, &value ) :
                    vmem_set_var( vm->vmem, varoffs, vartype, numdims, diminx, &value ) ) ) {
                free( val.str );
                return vm_error( vm, vm->vmem->errtext ? vm->vmem->errtext : numdims ? "Subscript out of range" : "Undefined variable" );
            }
            free( val.str );
            return true;
        }
        default:
            return vm_error( vm, "Unsupported variable type" );
    }
    if ( !( numdims == VM_KEYSUB ? vmem_assoc_set( vm->vmem, varoffs, vartype, vm->subkey ? vm->subkey : "", vm->subkeylen, &value ) :
            vmem_set_var( vm->vmem, varoffs, vartype, numdims, diminx, &value ) ) ) {
        return vm_error( vm, vm->vmem->errtext ? vm->vmem->errtext : numdims ? "Subscript out of range" : "Undefined variable" );
    }
    return true;
}

static bool vm_rpush( vm_t* vm, uint32_t addr );

static bool vm_read_var( vm_t* vm, uint16_t varoffs, uint8_t vartype ) {
    if ( vartype == VARTYPEV_FLOAT ) {                  // the common case: a plain numeric variable
        const var_t* var = vmem_var( vm->vmem, varoffs );
        if ( var != 0 && var->type == VARTYPEV_FLOAT ) {
            return vm_dpush_num( vm, var->v.dbl );
        }
    }
    if ( ( vartype & VARTYPEM_BASE ) == VARTYPEV_LABEL ) {
        // a label is a code address; it goes on the return stack
        varvalue_t value;
        if ( !vmem_get_var( vm->vmem, varoffs, vartype, 0, 0, &value ) ) {
            return vm_error( vm, "Undefined variable" );
        }
        if ( value.lbloffs == CODEOFFS_NONE ) {
            return vm_error( vm, "Undefined label" );
        }
        return vm_rpush( vm, value.lbloffs );
    }
    vmval_t val;
    if ( !vm_get_value( vm, varoffs, vartype, 0, 0, &val ) ) {
        return false;
    }
    return val.isstr ? vm_push_string_n( vm, val.str, val.len ) : vm_dpush_num( vm, val.num );
}

static bool vm_write_var( vm_t* vm, uint16_t varoffs, uint8_t vartype ) {
    if ( vartype == VARTYPEV_FLOAT && vm->dsp > 0 && !vm->dstack[ vm->dsp - 1 ].isstr ) {
        var_t* var = vmem_var( vm->vmem, varoffs );
        if ( var != 0 && var->type == VARTYPEV_FLOAT ) {
            var->v.dbl = vm->dstack[ --vm->dsp ].num;
            return true;
        }
    }
    vmval_t val;
    return vm_dpop( vm, &val ) && vm_set_value( vm, varoffs, vartype, 0, 0, val );
}

// pops the subscripts of an array element access: ( inx ... ndim -- ), ndim is 0 for a regular variable
static bool vm_pop_subscripts( vm_t* vm, uint8_t* pnumdims, int32_t diminx[MAXDIM] ) {
    double num;
    if ( !vm_dpop_num( vm, &num ) ) {
        return false;
    }
    if ( num == -1.0 ) {            // a string subscript: the key is below the count
        char* key = 0; size_t keylen = 0;
        if ( !vm_dpop_bstr( vm, &key, &keylen ) ) {
            return false;
        }
        free( vm->subkey );
        vm->subkey = key;
        vm->subkeylen = keylen;
        *pnumdims = VM_KEYSUB;
        return true;
    }
    if ( !( num >= 0.0 && num <= (double) MAXDIM ) ) {
        return vm_error( vm, "Bad number of subscripts" );
    }
    uint8_t numdims = (uint8_t) num;
    for ( uint8_t i = numdims; i > 0; --i ) {
        if ( !vm_dpop_num( vm, &num ) ) {
            return false;
        }
        if ( !( num > -2147483649.0 && num < 2147483648.0 ) ) {
            return vm_error( vm, "Subscript out of range" );
        }
        diminx[ i - 1U ] = (int32_t) num;
    }
    *pnumdims = numdims;
    return true;
}

// ACNT ( -- n ): the number of elements of an array; AFLT ( inx -- value ): the element with the flat (row-major) index
static bool vm_array_flat( vm_t* vm, uint16_t opcode, uint16_t varoffs ) {
    var_t* var = vmem_var( vm->vmem, varoffs );
    if ( var == 0 || !( var->type & VARTYPEF_ARRAY ) ) {
        return vm_error( vm, "Not an array" );
    }
    if ( var->assoc ) {
        return vm_error( vm, "Not supported for an associative array" );
    }
    if ( opcode == INS_ACNT ) {
        return vm_dpush_num( vm, (double) var->numelems );
    }
    double inx;
    if ( !vm_dpop_num( vm, &inx ) ) {
        return false;
    }
    if ( !( inx >= 0.0 && inx < (double) var->numelems ) ) {
        return vm_error( vm, "Subscript out of range" );
    }
    size_t i = (size_t) inx;
    switch ( var->type & VARTYPEM_BASE ) {
        case VARTYPEV_FLOAT: return vm_dpush_num( vm, var->elems.dbls[i] );
        case VARTYPEV_INT:   return vm_dpush_num( vm, (double) var->elems.ints[i] );
        case VARTYPEV_STR: {
            const vstr_t* s = &var->elems.strs[i];
            if ( s->len > UINT16_MAX ) {
                return vm_error( vm, "String too long" );
            }
            return vm_push_bytes( vm, s->ptr ? s->ptr : "", s->ptr ? s->len : 0U );
        }
    }
    return vm_error( vm, "Unsupported variable type" );
}

static int vm_cmp_dbl( const void* a, const void* b ) { double x = *(const double*) a, y = *(const double*) b; return x < y ? -1 : x > y ? 1 : 0; }
static int vm_cmp_int( const void* a, const void* b ) { int x = *(const int16_t*) a, y = *(const int16_t*) b; return x < y ? -1 : x > y ? 1 : 0; }
static int vm_cmp_str( const void* a, const void* b ) {
    const vstr_t* x = (const vstr_t*) a; const vstr_t* y = (const vstr_t*) b;
    size_t lx = x->ptr ? x->len : 0U, ly = y->ptr ? y->len : 0U;
    int c = memcmp( x->ptr ? x->ptr : "", y->ptr ? y->ptr : "", lx < ly ? lx : ly );
    return c != 0 ? c : ( lx < ly ? -1 : lx > ly ? 1 : 0 );
}

// RDIM ( d1 .. dn n -- ): REDIM a(d1, ..): a dynamic array gets d1 used elements, a static one the new dimensions (the elements in both shapes are kept)
static bool vm_redim( vm_t* vm, uint16_t varoffs ) {
    var_t* var = vmem_var( vm->vmem, varoffs );
    if ( var == 0 || !( var->type & VARTYPEF_ARRAY ) ) {
        return vm_error( vm, "Not an array" );
    }
    double num;
    if ( !vm_dpop_num( vm, &num ) ) {
        return false;
    }
    if ( !( num >= 1.0 && num <= (double) MAXDIM ) ) {
        return vm_error( vm, "Bad number of subscripts" );
    }
    uint8_t n = (uint8_t) num;
    uint32_t dims[MAXDIM];
    for ( uint8_t i = n; i > 0; --i ) {
        if ( !vm_dpop_num( vm, &num ) ) {
            return false;
        }
        if ( !( num >= 0.0 && num < 4294967296.0 ) ) {
            return vm_error( vm, "Array too large" );
        }
        dims[ i - 1U ] = (uint32_t) num;
    }
    const char* err = vmem_redim( vm->vmem, varoffs, n, dims );
    return err == 0 ? true : vm_error( vm, err );
}

// ABND ( d -- n ): the highest index of dimension d (0: the number of dimensions); SORT ( desc first last -- ): sorts the elements first .. last (flat indices) in place
static bool vm_array_bound_sort( vm_t* vm, uint16_t opcode, uint16_t varoffs ) {
    var_t* var = vmem_var( vm->vmem, varoffs );
    if ( var == 0 || !( var->type & VARTYPEF_ARRAY ) ) {
        return vm_error( vm, "Not an array" );
    }
    if ( var->assoc ) {
        return vm_error( vm, "Not supported for an associative array" );
    }
    if ( opcode == INS_ABAS ) {     // ABAS ( l -- ): the lower bound of every dimension
        double l;
        if ( !vm_dpop_num( vm, &l ) ) {
            return false;
        }
        if ( !( l >= -1000000000.0 && l <= 1000000000.0 ) ) {
            return vm_error( vm, "Illegal argument" );
        }
        return vmem_set_lbound( vm->vmem, varoffs, (int32_t) l ) || vm_error( vm, "Not an array" );
    }
    if ( opcode == INS_ABND || opcode == INS_ALBD ) {
        double d;
        if ( !vm_dpop_num( vm, &d ) ) {
            return false;
        }
        if ( d == 0.0 ) {
            return vm_dpush_num( vm, (double) var->numdims );
        }
        if ( !( d >= 1.0 && d <= (double) var->numdims ) ) {
            return vm_error( vm, "Subscript out of range" );
        }
        if ( opcode == INS_ALBD ) {
            return vm_dpush_num( vm, (double) var->lbound[ (size_t) d - 1U ] );
        }
        return vm_dpush_num( vm, (double) var->lbound[ (size_t) d - 1U ] + (double) var->dims[ (size_t) d - 1U ] - 1.0 );
    }
    double desc, first, last;
    if ( !vm_dpop_num( vm, &last ) || !vm_dpop_num( vm, &first ) || !vm_dpop_num( vm, &desc ) ) {
        return false;
    }
    size_t n = var->numelems;
    size_t a = first > 0.0 ? ( first < (double) n ? (size_t) first : n ) : 0U;
    size_t b = last < 0.0 || last >= (double) n ? n : (size_t) last + 1U;      // one past the last
    if ( b <= a + 1U ) {
        return true;
    }
    size_t cnt = b - a;
    int (*cmp)( const void*, const void* ) = 0;
    void* base = 0; size_t esz = 0;
    switch ( var->type & VARTYPEM_BASE ) {
        case VARTYPEV_FLOAT: base = var->elems.dbls + a; esz = sizeof(var->elems.dbls[0]); cmp = vm_cmp_dbl; break;
        case VARTYPEV_INT:   base = var->elems.ints + a; esz = sizeof(var->elems.ints[0]); cmp = vm_cmp_int; break;
        case VARTYPEV_STR:   base = var->elems.strs + a; esz = sizeof(var->elems.strs[0]); cmp = vm_cmp_str; break;
        default: return vm_error( vm, "Unsupported variable type" );
    }
    qsort( base, cnt, esz, cmp );
    if ( desc != 0.0 ) {                                    // reverse the sorted run
        uint8_t tmp[64];
        uint8_t* lo = (uint8_t*) base; uint8_t* hi = lo + ( cnt - 1U ) * esz;
        while ( lo < hi ) {
            memcpy( tmp, lo, esz ); memcpy( lo, hi, esz ); memcpy( hi, tmp, esz );
            lo += esz; hi -= esz;
        }
    }
    return true;
}

static bool vm_read_elem( vm_t* vm, uint16_t varoffs, uint8_t basetype ) {
    uint8_t numdims = 0; int32_t diminx[MAXDIM]; vmval_t val;
    if ( !vm_pop_subscripts( vm, &numdims, diminx ) ||
         !vm_get_value( vm, varoffs, VARTYPEF_ARRAY | basetype, numdims, diminx, &val ) ) {
        return false;
    }
    return val.isstr ? vm_push_string_n( vm, val.str, val.len ) : vm_dpush_num( vm, val.num );
}

static bool vm_write_elem( vm_t* vm, uint16_t varoffs, uint8_t basetype ) {
    // ( n inx ... ndim -- )
    uint8_t numdims = 0; int32_t diminx[MAXDIM]; vmval_t val;
    if ( !vm_pop_subscripts( vm, &numdims, diminx ) || !vm_dpop( vm, &val ) ) {
        return false;
    }
    return vm_set_value( vm, varoffs, VARTYPEF_ARRAY | basetype, numdims, diminx, val );
}

// SLFT, SRGT, SMID: ( s n inx ... ndim -- ) or ( s start len inx ... ndim -- ), see instset.h
static bool vm_set_substring( vm_t* vm, uint16_t opcode, uint16_t varoffs ) {
    uint8_t numdims = 0; int32_t diminx[MAXDIM];
    double a = 0.0, b = 0.0; char* s = 0; size_t slen = 0; vmval_t target;
    if ( !vm_pop_subscripts( vm, &numdims, diminx ) ) {
        return false;
    }
    if ( ( opcode == INS_SMID && !vm_dpop_num( vm, &b ) ) || !vm_dpop_num( vm, &a ) || !vm_dpop_bstr( vm, &s, &slen ) ) {
        return false;
    }
    uint8_t vartype = VARTYPEV_STR | ( numdims ? VARTYPEF_ARRAY : UINT8_C(0) );
    if ( !vm_get_value( vm, varoffs, vartype, numdims, diminx, &target ) ) {
        free( s );
        return false;
    }
    size_t tlen = target.len, pos = 0, count = 0;
    bool ok = true;
    if ( opcode == INS_SMID ) {
        if ( !( a >= 1.0 ) || a > (double) tlen ) {
            ok = vm_error( vm, "Illegal argument" );
        } else {
            pos = (size_t) a - 1U;
            size_t avail = tlen - pos;
            count = b >= 0.0 && b < (double) avail ? (size_t) b : avail;
        }
    } else if ( a < 0.0 ) {
        ok = vm_error( vm, "Illegal argument" );
    } else {
        count = a < (double) tlen ? (size_t) a : tlen;
        if ( opcode == INS_SRGT ) {
            pos = 0;    // set below, when the number of characters is known
        }
    }
    if ( ok ) {
        if ( count > slen ) {
            count = slen;
        }
        if ( opcode == INS_SRGT ) {
            pos = tlen - ( count < tlen ? count : tlen );
        }
        memcpy( target.str + pos, s, count );
    }
    free( s );
    if ( !ok ) {
        free( target.str );
        return false;
    }
    return vm_set_value( vm, varoffs, vartype, numdims, diminx, target );
}

// -- DATA ----------------------------------------------------------------------

// the data pointer that the code at the current instruction uses: the program's, or that of the library the instruction belongs to
// (docs/library-support.md: every module has its own DATA chain and READ pointer); *pfirst receives the first item of that chain
static uint32_t* vm_datapos_ref( vm_t* vm, uint32_t* pfirst ) {
    const codegen_t* cgen = vm->cgen;
    const cgen_module_t* m = cgen->nummodules > 0U ? cgen_module_at( cgen, vm->steppc ) : 0;
    if ( m == 0 ) {
        *pfirst = cgen->datafirst;
        return &vm->datapos;
    }
    size_t idx = (size_t)( m - cgen->modules );
    if ( idx >= vm->nmoddata ) {
        uint32_t* p = (uint32_t*) realloc( vm->moddata, cgen->nummodules * sizeof(uint32_t) );
        if ( p == 0 ) {
            *pfirst = cgen->datafirst;
            return &vm->datapos;
        }
        for ( size_t i = vm->nmoddata; i < cgen->nummodules; ++i ) {
            p[i] = cgen->modules[i].datafirst;
        }
        vm->moddata = p;
        vm->nmoddata = cgen->nummodules;
    }
    *pfirst = m->datafirst;
    return &vm->moddata[idx];
}

// every READ pointer to the first item of its chain (what a run starts with, and RESTORE)
void vm_reset_data( vm_t* vm ) {
    const codegen_t* cgen = vm->cgen;
    vm->datapos = cgen->datafirst;
    if ( cgen->nummodules > vm->nmoddata ) {
        uint32_t* p = (uint32_t*) realloc( vm->moddata, cgen->nummodules * sizeof(uint32_t) );
        if ( p == 0 ) {
            return;
        }
        vm->moddata = p;
        vm->nmoddata = cgen->nummodules;
    }
    for ( size_t i=0; i < cgen->nummodules; ++i ) {
        vm->moddata[i] = cgen->modules[i].datafirst;
    }
}

// RDNM, RDST: ( -- n ) or ( -- s ): reads the next DATA item, see instset.h
static bool vm_read_data( vm_t* vm, bool wantstr ) {
    const codegen_t* cgen = vm->cgen;
    uint32_t first = DATAOFFS_NONE;
    uint32_t* ppos = vm_datapos_ref( vm, &first );
    uint32_t pos = *ppos;
    if ( pos == DATAOFFS_NONE || pos > cgen->datasize || DATAREC_HEADER > cgen->datasize - pos ) {
        return vm_error( vm, "Out of DATA" );
    }
    uint8_t type = cgen->data[ pos ];
    uint32_t next = cgen_datarec_next( cgen->data, pos );
    const uint8_t* payload = &cgen->data[ pos + DATAREC_HEADER ];
    if ( ( type != 0 && type != 1 ) || ( wantstr ? type != 1 : type != 0 ) ) {
        return vm_error( vm, wantstr ? "Type mismatch (DATA item is not a string)" : "Type mismatch (DATA item is not a number)" );
    }
    if ( !wantstr ) {
        if ( pos + DATAREC_HEADER + 8U > cgen->datasize ) {
            return vm_error( vm, "Bad DATA item" );
        }
        if ( !vm_dpush_num( vm, vm_extract_float( payload ) ) ) {
            return false;
        }
    } else {
        const uint8_t* end = memchr( payload, '\0', cgen->datasize - ( pos + DATAREC_HEADER ) );
        if ( end == 0 ) {
            return vm_error( vm, "Bad DATA item" );
        }
        char* s = vm_new_string( vm, (const char*) payload, (size_t)( end - payload ) );
        if ( s == 0 || !vm_push_string( vm, s ) ) {
            return false;
        }
    }
    *ppos = next;
    return true;
}

// -- INPUT, GET ----------------------------------------------------------------

static bool vm_interrupted( vm_t* vm ) {
    return vm->interrupt && vm->interrupt( vm, vm->userdata );
}

// the line from the host (malloc'd, no newline), 0 = end of input
static char* vm_get_line( vm_t* vm, size_t* plen ) {
    vm->inerr = 0;
    if ( vm->channel > 0 ) {
        const char* err = 0;
        char* line = 0;
        if ( !iotab_readline_n( &vm->io, vm->channel, &line, plen, &err ) ) {
            vm->inerr = err ? err : "Input past end";
            return 0;
        }
        return line;
    }
    if ( vm->input ) {
        char* line = vm->input( vm, vm->userdata, vm->channel );
        *plen = line ? strlen( line ) : 0U;
        return line;
    }
    char* line = 0; size_t cap = 0;
    ssize_t n = getline( &line, &cap, stdin );
    if ( n < 0 ) {
        free( line );
        return 0;
    }
    while ( n > 0 && ( line[ n - 1 ] == '\n' || line[ n - 1 ] == '\r' ) ) {
        line[ --n ] = '\0';
    }
    *plen = (size_t) n;
    return line;
}

// INPL: prints the prompt, reads the line
static bool vm_input_line( vm_t* vm, uint32_t promptoffs, uint32_t inspc ) {
    const codegen_t* cgen = vm->cgen;
    if ( promptoffs >= cgen->datasize || memchr( &cgen->data[ promptoffs ], '\0', cgen->datasize - promptoffs ) == 0 ) {
        return vm_error( vm, "Bad prompt" );
    }
    if ( vm->channel == 0 ) {
        vm_out( vm, (const char*) &cgen->data[ promptoffs ] );       // a file gets no prompt
    }
    free( vm->inbuf );
    vm->inlen = 0;
    vm->inbuf = vm_get_line( vm, &vm->inlen );
    if ( vm->inbuf == 0 ) {
        return vm_error( vm, vm->inerr ? vm->inerr : vm_interrupted( vm ) ? "Break" : "End of input" );
    }
    vm->inpos  = 0;
    vm->inredo = inspc;
    vm->column = 0;
    return true;
}

// is the whole text a decimal number: [+-] digits [. digits] [E [+-] digits], or empty?
static bool vm_is_number( const char* s ) {
    if ( *s == '+' || *s == '-' ) {
        ++s;
    }
    unsigned digits = 0;
    while ( isdigit( (unsigned char) *s ) ) { ++s; ++digits; }
    if ( *s == '.' ) {
        ++s;
        while ( isdigit( (unsigned char) *s ) ) { ++s; ++digits; }
    }
    if ( digits == 0 ) {
        return false;
    }
    if ( *s == 'E' || *s == 'e' ) {
        ++s;
        if ( *s == '+' || *s == '-' ) {
            ++s;
        }
        if ( !isdigit( (unsigned char) *s ) ) {
            return false;
        }
        while ( isdigit( (unsigned char) *s ) ) { ++s; }
    }
    return *s == '\0';
}

// INPN, INPS: ( -- n ) or ( -- s ): takes the next field of the input line, see instset.h
static bool vm_input_field( vm_t* vm, bool wantstr ) {
    if ( vm->inbuf == 0 ) {
        return vm_error( vm, "INPUT field without INPUT" );
    }
    if ( vm->channel > 0 && vm->inpos > vm->inlen ) {
        // a file: the next line goes on with the fields (a line end separates fields like a comma)
        size_t linelen = 0;
        char* line = vm_get_line( vm, &linelen );
        if ( line == 0 ) {
            return vm_error( vm, vm->inerr ? vm->inerr : "Input past end" );
        }
        free( vm->inbuf );
        vm->inbuf = line;
        vm->inlen = linelen;
        vm->inpos = 0;
    }
    bool redo = vm->inpos > vm->inlen;      // no more fields
    char* field = 0;
    size_t flen = 0;
    if ( !redo ) {
        const char* base = vm->inbuf;
        const char* lend = base + vm->inlen;
        const char* p = base + vm->inpos;
        const char* end;
        while ( p < lend && ( *p == ' ' || *p == '\t' ) ) {
            ++p;
        }
        const char* text = p;
        size_t tlen;
        if ( p < lend && *p == '"' ) {
            text = ++p;
            while ( p < lend && *p != '"' ) {
                ++p;
            }
            tlen = (size_t)( p - text );
            if ( p < lend && *p == '"' ) {
                ++p;
            }
            while ( p < lend && *p != ',' ) {     // ignore what follows the closing quote
                ++p;
            }
            end = p;
        } else {
            while ( p < lend && *p != ',' ) {
                ++p;
            }
            end = p;
            while ( end > text && ( end[-1] == ' ' || end[-1] == '\t' ) ) {
                --end;
            }
            tlen = (size_t)( end - text );
            end = p;
        }
        field = vm_new_string( vm, text, tlen );
        if ( field == 0 ) {
            return false;
        }
        flen = tlen;
        vm->inpos = end < lend && *end == ',' ? (size_t)( end - vm->inbuf ) + 1U : vm->inlen + 1U;
    }
    if ( !redo && !wantstr ) {
        char* q = field;
        while ( *q == ' ' || *q == '\t' ) {
            ++q;
        }
        size_t n = strlen( q );
        while ( n > 0 && ( q[ n - 1 ] == ' ' || q[ n - 1 ] == '\t' ) ) {
            q[ --n ] = '\0';
        }
        if ( n == 0 && strlen( field ) == flen ) {
            free( field );
            return vm_dpush_num( vm, 0.0 );
        }
        redo = strlen( field ) != flen || !vm_is_number( q );     // (a zero byte in a number is bad data)
        if ( !redo ) {
            double val = strtod( q, 0 );
            free( field );
            return vm_dpush_num( vm, val );
        }
    }
    if ( redo && vm->channel > 0 ) {
        free( field );
        return vm_error( vm, "Bad data in file" );
    }
    if ( redo ) {
        free( field );
        vm_out( vm, "?Redo from start\n" );
        vm->pc = vm->inredo;
        return true;
    }
    return vm_push_string_n( vm, field, flen );
}

// INPE: reports leftover fields, releases the line
static bool vm_input_end( vm_t* vm ) {
    if ( vm->inbuf && vm->inpos <= vm->inlen && vm->channel == 0 ) {
        vm_out( vm, "?Extra ignored\n" );
    }
    free( vm->inbuf );
    vm->inbuf = 0;
    return true;
}

// INPW ( -- s ): LINE INPUT: the whole line
static bool vm_input_whole( vm_t* vm ) {
    if ( vm->inbuf == 0 ) {
        return vm_error( vm, "INPUT field without INPUT" );
    }
    vm->inpos = vm->inlen + 1U;
    return vm_push_bytes( vm, vm->inbuf, vm->inlen );
}

// GETK: ( -- s ): waits for a key
// a key from the keyboard (channel 0); <= 0 = none / interrupted
static int vm_console_key( vm_t* vm ) {
    int key;
    if ( vm->keyback != 0 ) {
        key = vm->keyback;
        vm->keyback = 0;
        return key;
    }
    if ( vm->getkey ) {
        key = vm->getkey( vm, vm->userdata, 0 );
    } else if ( vm->inkey ) {
        struct timespec delay = { 0, 1000000L };
        while ( ( key = vm->inkey( vm, vm->userdata ) ) == 0 ) {
            nanosleep( &delay, 0 );
        }
    } else {
        key = getchar();
    }
    return key;
}

// a key that is a sequence: after an ESC the host's following keys are taken as long as they continue an escape sequence (keyseq_parse(): the
// cursor and function keys), up to its end. The first byte that does not continue it is kept for the next read (keyback). A lone ESC stays one.
// first is the key just read; buf (KEYSEQ_MAXLEN bytes) gets the bytes, the length is returned.
static size_t vm_key_sequence( vm_t* vm, int first, char* buf ) {
    size_t n = 0;
    buf[n++] = (char) first;
    if ( first != 27 || vm->inkey == 0 ) {
        return n;
    }
    while ( n + 1U < KEYSEQ_MAXLEN ) {
        int c = vm->inkey( vm, vm->userdata );
        if ( c <= 0 || c > 255 ) {
            break;
        }
        buf[n++] = (char) c;
        int key, mods;
        int r = keyseq_parse( buf, n, &key, &mods );
        if ( r > 0 ) {
            break;
        }
        if ( r == 0 ) {
            vm->keyback = c;
            --n;
            break;
        }
    }
    return n;
}

static bool vm_con_write( void* usrdata, const char* text, size_t len ) {
    vm_t* vm = (vm_t*) usrdata;
    int saved = vm->channel;
    vm->channel = 0;
    vm_out_bytes( vm, text, len );
    vm->channel = saved;
    return true;
}

static int vm_con_getkey( void* usrdata ) {
    vm_t* vm = (vm_t*) usrdata;
    int key = vm_console_key( vm );
    return key > 0 && key <= 255 ? key : vm_interrupted( vm ) ? -1 : 0;
}

static bool vm_get_key( vm_t* vm ) {
    int key;
    if ( vm->channel > 0 ) {
        const char* err = 0;
        key = iotab_getc( &vm->io, vm->channel, &err );
        if ( key < 0 ) {
            return vm_error( vm, key == -1 ? "Input past end" : err ? err : "Device I/O error" );
        }
        char c = (char) key;        // (a zero byte from a file is a one character string)
        return vm_push_bytes( vm, &c, 1U );
    }
    key = vm_console_key( vm );
    if ( key <= 0 || key > 255 ) {
        return vm_error( vm, vm_interrupted( vm ) ? "Break" : "End of input" );
    }
    char buf[KEYSEQ_MAXLEN];
    size_t n = vm_key_sequence( vm, key, buf );
    return vm_push_bytes( vm, buf, n );
}

// -- user function calls -----------------------------------------------------

// pushes a context for a call: the values of the parameter variables before the call are saved,
// to be restored by RETF. The return stack gets <retoffs> <context index>.
// adds an entry to the saved variables of a context (numsaved counts it at once; NULL if out of memory)
static vm_savedvar_t* vm_ctx_add( vm_context_t* ctx ) {
    if ( ctx->numsaved == ctx->maxsaved ) {
        size_t newmax = ctx->maxsaved ? ctx->maxsaved * 2U : 8U;
        vm_savedvar_t* p = (vm_savedvar_t*) realloc( ctx->saved, newmax * sizeof(vm_savedvar_t) );
        if ( p == 0 ) {
            return 0;
        }
        ctx->saved = p;
        ctx->maxsaved = newmax;
    }
    return &ctx->saved[ ctx->numsaved++ ];
}

static bool vm_call_function( vm_t* vm, uint16_t funcoffs, uint32_t retaddr ) {
    double num;
    if ( !vm_dpop_num( vm, &num ) ) {
        return false;
    }
    uint8_t functype = 0, numparams = 0; uint32_t codeoffs = CODEOFFS_NONE;
    if ( !vmem_get_func_info( vm->vmem, funcoffs, &functype, &numparams, &codeoffs ) ) {
        return vm_error( vm, "Undefined function" );
    }
    if ( codeoffs == CODEOFFS_NONE ) {
        return vm_error( vm, "Undefined function" );
    }
    if ( num != (double) numparams ) {
        return vm_error( vm, "Argument count mismatch" );
    }
    // the arguments, last one on top
    vmval_t args[MAXPARAM];
    for ( uint8_t i = numparams; i > 0; --i ) {
        if ( !vm_dpop( vm, &args[ i - 1U ] ) ) {
            for ( uint8_t j = i; j < numparams; ++j ) {
                if ( args[j].isstr ) {
                    free( args[j].str );
                }
            }
            return false;
        }
    }
    // make room for the context
    if ( vm->nctx == vm->maxctx ) {
        size_t newmax = vm->maxctx ? vm->maxctx * 2U : 16U;
        if ( newmax > UINT16_MAX ) {
            newmax = UINT16_MAX;
        }
        vm_context_t* p = vm->nctx < newmax ? (vm_context_t*) realloc( vm->ctxs, newmax * sizeof(vm_context_t) ) : 0;
        if ( p == 0 ) {
            goto FAIL;
        }
        memset( p + vm->maxctx, 0, ( newmax - vm->maxctx ) * sizeof(vm_context_t) );
        vm->ctxs = p;
        vm->maxctx = newmax;
    }
    vm_context_t* ctx = &vm->ctxs[ vm->nctx ];
    ctx->numsaved = 0;
    ctx->rsp = vm->rsp;
    ctx->channel = vm->channel;
    for ( uint8_t i=0; i < numparams; ++i ) {
        uint8_t ptype = 0; const char* name = 0; uint16_t poffs = VAROFFS_NONE;
        if ( !vmem_get_func_param( vm->vmem, funcoffs, i, &ptype, &name ) ) {
            vm_error( vm, "Bad function parameter" );
            goto FAILCTX;
        }
        if ( !vmem_lookup_var( vm->vmem, ptype, name, &poffs ) || poffs == VAROFFS_NONE ) {
            vm_error( vm, "Undefined parameter variable" );
            goto FAILCTX;
        }
        vm_savedvar_t* sv = vm_ctx_add( ctx );
        if ( sv == 0 ) {
            vm_error( vm, "Out of memory" );
            goto FAILCTX;
        }
        sv->varoffs = poffs;
        sv->vartype = ptype;
        sv->isarray = false;
        sv->value.isstr = false;
        if ( ptype & VARTYPEF_ARRAY ) {
            // an array parameter: the argument is the variable number of an array; the parameter becomes that array
            const var_t* src = args[i].isstr ? 0 : vmem_var( vm->vmem, (uint16_t) args[i].num );
            if ( src == 0 || src->type != ptype || !vmem_array_alias( vm->vmem, poffs, src->num, &sv->arr ) ) {
                --ctx->numsaved;
                vm_error( vm, "Array expected as argument" );
                goto FAILCTX;
            }
            sv->isarray = true;
            continue;
        }
        --ctx->numsaved;        // (counted again when the value was fetched)
        if ( !vm_get_value( vm, poffs, ptype, 0, 0, &sv->value ) ) {
            goto FAILCTX;
        }
        ++ctx->numsaved;
        // the argument is consumed by the assignment
        vmval_t arg = args[i];
        args[i].isstr = false;
        args[i].num = 0.0;
        if ( !vm_set_value( vm, poffs, ptype, 0, 0, arg ) ) {
            goto FAILCTX;
        }
    }
    if ( !vm_rpush( vm, retaddr ) || !vm_rpush( vm, (uint32_t) vm->nctx ) ) {
        goto FAILCTX;
    }
    ++vm->nctx;
    return vm_branch_to( vm, codeoffs );

FAILCTX:
    for ( size_t i = ctx->numsaved; i > 0; --i ) {
        vm_savedvar_t* sv = &ctx->saved[ i - 1U ];
        if ( sv->isarray ) {
            vmem_array_restore( vm->vmem, sv->varoffs, &sv->arr );
        } else if ( sv->value.isstr ) {
            free( sv->value.str );
        }
    }
FAIL:
    for ( uint8_t i=0; i < numparams; ++i ) {
        if ( args[i].isstr ) {
            free( args[i].str );
        }
    }
    return false;
}

// RTRP: a plain RETURN in a procedure: a GOSUB of the procedure that has not returned is returned from, else nothing happens (the next instruction leaves)
static bool vm_return_proc( vm_t* vm ) {
    if ( vm->nctx > 0 && vm->rsp > vm->ctxs[ vm->nctx - 1U ].rsp + 2U ) {
        uint32_t addr = 0;
        return vm_rpop( vm, &addr ) && vm_branch_to( vm, addr );
    }
    return true;
}

static bool vm_return_function( vm_t* vm ) {
    uint32_t ctxindex = 0, retaddr = 0;
    if ( !vm_rpop( vm, &ctxindex ) || !vm_rpop( vm, &retaddr ) ) {
        return false;
    }
    if ( vm->nctx == 0 || ctxindex != vm->nctx - 1U ) {
        return vm_error( vm, "RETF without function call" );
    }
    vm_context_t* ctx = &vm->ctxs[ --vm->nctx ];
    vm->channel = ctx->channel;             // (a PRINT that calls a function which used #1 goes on writing to the screen)
    // the result stays on the data stack; restore the parameter variables in reverse order
    bool ok = true;
    for ( size_t i = ctx->numsaved; i > 0; --i ) {
        vm_savedvar_t* sv = &ctx->saved[ i - 1U ];
        if ( sv->isarray ) {
            vmem_array_restore( vm->vmem, sv->varoffs, &sv->arr );
        } else {
            ok = vm_set_value( vm, sv->varoffs, sv->vartype, 0, 0, sv->value ) && ok;
        }
    }
    ctx->numsaved = 0;
    return ok && vm_branch_to( vm, retaddr );
}

// -- system functions --------------------------------------------------------

// ASC, LEN, VAL: ( s -- n )
static bool vm_str_to_num( vm_t* vm, uint16_t opcode ) {
    char* s; size_t slen = 0;
    if ( !vm_dpop_bstr( vm, &s, &slen ) ) {
        return false;
    }
    double r = 0.0;
    bool ok = true;
    switch ( opcode ) {
        case INS_LEN:
            r = (double) slen;
            break;
        case INS_ASC:
            if ( slen == 0 ) {
                ok = vm_error( vm, "Illegal argument" );
            } else {
                r = (double)(uint8_t) s[0];
            }
            break;
        default: {  // INS_VAL: the leading decimal number of the string, 0 if there is none
            const char* p = s;
            while ( *p == ' ' ) {
                ++p;
            }
            const char* start = p;
            if ( *p == '+' || *p == '-' ) {
                ++p;
            }
            unsigned digits = 0;
            while ( *p >= '0' && *p <= '9' ) {
                ++p; ++digits;
            }
            if ( *p == '.' ) {
                ++p;
                while ( *p >= '0' && *p <= '9' ) {
                    ++p; ++digits;
                }
            }
            if ( digits && ( *p == 'e' || *p == 'E' ) ) {
                const char* q = p + 1;
                if ( *q == '+' || *q == '-' ) {
                    ++q;
                }
                if ( *q >= '0' && *q <= '9' ) {
                    while ( *q >= '0' && *q <= '9' ) {
                        ++q;
                    }
                    p = q;
                }
            }
            if ( digits ) {
                char* tmp = vm_new_string( vm, start, (size_t)( p - start ) );
                if ( tmp == 0 ) {
                    free( s );
                    return false;
                }
                r = strtod( tmp, 0 );
                free( tmp );
            }
            break;
        }
    }
    free( s );
    return ok && vm_dpush_num( vm, r );
}

// BINS, QUAS, OCTS, HEXS, DECS: ( n digits -- s ), the number is converted as a 32 bit integer and padded with zeros
// to at least <digits> digits (0 = no padding); DECS is signed, the others show negative numbers as 32 bit patterns
static bool vm_radix_string( vm_t* vm, unsigned base, bool issigned ) {
    double num, digits;
    if ( !vm_dpop_num( vm, &digits ) || !vm_dpop_num( vm, &num ) ) {
        return false;
    }
    if ( digits > 255.0 ) {
        return vm_error( vm, "Illegal argument" );
    }
    unsigned pad = digits > 0.0 ? (unsigned) digits : 0U;     // negative: not given
    int32_t ival = vm_to_int32( num );
    bool neg = issigned && ival < 0;
    uint32_t u = neg ? (uint32_t)( -(int64_t) ival ) : (uint32_t) ival;
    char rev[40]; unsigned len = 0;
    do {
        rev[ len++ ] = "0123456789ABCDEF"[ u % base ];
        u /= base;
    } while ( u );
    char out[ 1U + 255U + 40U ]; unsigned n = 0;
    if ( neg ) {
        out[ n++ ] = '-';
    }
    for ( unsigned i = len; i < pad; ++i ) {
        out[ n++ ] = '0';
    }
    while ( len ) {
        out[ n++ ] = rev[ --len ];
    }
    char* s = vm_new_string( vm, out, n );
    return s && vm_push_string( vm, s );
}

// LFTS, RGTS: ( s n -- s ), MIDS: ( s start len -- s ), start counts from 1
static bool vm_substring( vm_t* vm, uint16_t opcode ) {
    double n, m = 0.0; char* s;
    if ( opcode == INS_MIDS && !vm_dpop_num( vm, &m ) ) {
        return false;
    }
    size_t len = 0;
    if ( !vm_dpop_num( vm, &n ) || !vm_dpop_bstr( vm, &s, &len ) ) {
        return false;
    }
    size_t from = 0, count = 0;
    bool ok = true;
    if ( n < 0.0 || ( opcode == INS_MIDS && n < 1.0 ) ) {
        ok = vm_error( vm, "Illegal argument" );
    } else if ( opcode == INS_LFTS ) {
        count = n < (double) len ? (size_t) n : len;
    } else if ( opcode == INS_RGTS ) {
        count = n < (double) len ? (size_t) n : len;
        from = len - count;
    } else {
        from = n - 1.0 < (double) len ? (size_t)( n - 1.0 ) : len;
        count = m >= 0.0 && m < (double)( len - from ) ? (size_t) m : len - from;     // negative: rest of the string
    }
    bool pushed = ok && vm_push_bytes( vm, s + from, count );
    free( s );
    return pushed;
}

// SHEX: ( s -- s ) runs the shell command and returns what it wrote to its standard output, without the
// trailing newlines (like a shell command substitution); the exit status is ignored
static bool vm_shell_execute( vm_t* vm ) {
    char* cmd;
    if ( !vm_dpop_str( vm, &cmd ) ) {
        return false;
    }
    if ( !iodev_allowed( "shell", 0, cmd ) ) {      // (the security policy: a program has to be allowed to run a shell command)
        free( cmd );
        return vm_error( vm, "Permission denied" );
    }
    fflush( stdout );
    FILE* pipe = popen( cmd, "r" );
    free( cmd );
    if ( pipe == 0 ) {
        return vm_error( vm, "Failed to run shell command" );
    }
    size_t size = 0, alloc = 256;
    char* text = (char*) malloc( alloc );
    bool toolong = false;
    while ( text ) {
        if ( size + 128U > alloc ) {
            alloc *= 2U;
            char* p = (char*) realloc( text, alloc );
            if ( p == 0 ) {
                free( text );
                text = 0;
                break;
            }
            text = p;
        }
        size_t rd = fread( text + size, 1U, 128U, pipe );
        size += rd;
        if ( size > UINT16_MAX + 1024U ) {      // keep reading, but not storing, so the command can finish
            toolong = true;
            size = UINT16_MAX + 1U;
        }
        if ( rd < 128U ) {
            break;
        }
    }
    iodev_set_shell_status( pclose( pipe ) );
    if ( text == 0 ) {
        return vm_error( vm, "Out of memory" );
    }
    while ( size && text[ size - 1U ] == '\n' ) {
        --size;
    }
    char* s = toolong || size > UINT16_MAX ? 0 : vm_new_string( vm, text, strnlen( text, size ) );
    bool tl = toolong || size > UINT16_MAX;
    free( text );
    if ( tl ) {
        return vm_error( vm, "String too long" );
    }
    return s && vm_push_string( vm, s );
}

// SAVE: ( mode name -- ) the program belongs to the host, so it does the saving through the save callback
// parameter 1: no file name was given, only the mode is on the stack; the host is called with a null name (the name of the last LOAD / SAVE)
static bool vm_save_program( vm_t* vm, uint16_t noname ) {
    char* name = 0; char* mode;
    if ( !noname && !vm_dpop_str( vm, &name ) ) {
        return false;
    }
    if ( !vm_dpop_str( vm, &mode ) ) {
        free( name );
        return false;
    }
    bool ok = true;
    bool ascii = true;      // the default is the text listing (or, without a file name, the format of the file that was loaded); B asks for the tokenized binary form
    vm->savemode = 0;
    const char* opt = mode;
    if ( mode[0] == 'L' ) {                 // SAVE LIBRARY: the library extensions (.lib / .l99); the option follows the L
        vm->savemode = 4;
        ++opt;
    }
    if ( strcmp( opt, "B" ) == 0 ) {
        ascii = false;
        vm->savemode |= 2;
    } else if ( strcmp( opt, "A" ) == 0 ) {
        vm->savemode |= 1;
    } else if ( opt[0] != '\0' ) {
        ok = vm_error( vm, "Bad SAVE mode" );
    }
    if ( ok && name != 0 && name[0] == '\0' ) {
        ok = vm_error( vm, "Illegal argument" );
    }
    if ( ok && vm->save == 0 ) {
        ok = vm_error( vm, "SAVE is not available" );
    }
    if ( ok && !vm->save( vm, vm->userdata, name, ascii ) ) {
        ok = vm_error( vm, "Save failed" );
    }
    free( name );
    free( mode );
    return ok;
}

// LOAD ( s -- ): leaves a request for the host and ends the run
static bool vm_load_program( vm_t* vm ) {
    char* name;
    if ( !vm_dpop_str( vm, &name ) ) {
        return false;
    }
    if ( name[0] == '\0' ) {
        free( name );
        return vm_error( vm, "Illegal argument" );
    }
    vm_clear_request( vm );
    vm->request = VMREQ_LOAD;
    vm->reqname = name;
    vm->pc = vm->cgen->codesize;
    return true;
}

// RUNP ( s n -- ): label name ("" = none) and line number (-1 = none)
static bool vm_run_program( vm_t* vm ) {
    double num; char* name;
    if ( !vm_dpop_num( vm, &num ) ) {
        return false;
    }
    if ( !vm_dpop_str( vm, &name ) ) {
        return false;
    }
    if ( num < -1.0 || num > (double) LINENO_MAX ) {
        free( name );
        return vm_error( vm, "Illegal argument" );
    }
    vm_clear_request( vm );
    vm->request = VMREQ_RUN;
    vm->reqname = name;
    vm->reqline = (int32_t) num;
    vm->pc = vm->cgen->codesize;
    return true;
}

// MRG ( s -- ): merges a program file into the stored program through the host; the program changed: the run ends
static bool vm_merge_program( vm_t* vm, bool append ) {
    char* name;
    if ( !vm_dpop_str( vm, &name ) ) {
        return false;
    }
    bool ok = true;
    if ( name[0] == '\0' ) {
        ok = vm_error( vm, "Illegal argument" );
    } else if ( vm->merge == 0 ) {
        ok = vm_error( vm, "MERGE is not available" );
    } else {
        ok = vm->merge( vm, vm->userdata, name, append );
        vm->pc = vm->cgen->codesize;
    }
    free( name );
    return ok;
}

// BLD ( s -- ): the host builds an executable from the stored program
static bool vm_build_program( vm_t* vm, uint16_t kind ) {
    char* name;
    if ( !vm_dpop_str( vm, &name ) ) {
        return false;
    }
    bool ok = true;
    if ( name[0] == '\0' ) {
        ok = vm_error( vm, "Illegal argument" );
    } else if ( vm->build == 0 ) {
        ok = vm_error( vm, "BUILD is not available" );
    } else {
        ok = vm->build( vm, vm->userdata, name, (int) kind );
    }
    free( name );
    return ok;
}

// FILS ( s -- ): lists files through the host
// LIBS ( name -- ): LIBRARIES [name$]
static bool vm_list_libraries( vm_t* vm ) {
    char* name;
    if ( !vm_dpop_str( vm, &name ) ) {
        return false;
    }
    bool ok = true;
    if ( vm->libraries == 0 ) {
        ok = vm_error( vm, "LIBRARIES is not available" );
    } else {
        ok = vm->libraries( vm, vm->userdata, name );
        vm->column = 0;
    }
    free( name );
    return ok;
}

static bool vm_list_files( vm_t* vm ) {
    char* spec;
    if ( !vm_dpop_str( vm, &spec ) ) {
        return false;
    }
    bool ok = true;
    if ( vm->files == 0 ) {
        ok = vm_error( vm, "FILES is not available" );
    } else {
        ok = vm->files( vm, vm->userdata, spec );
    }
    free( spec );
    return ok;
}

static bool vm_music_play( void* usrdata, int voice, const char* text, char* err, size_t errsz );
static bool vm_resume_error( vm_t* vm, uint16_t kind );
static bool vm_randomize( vm_t* vm, bool hasseed );
static bool vm_set_errtrap( vm_t* vm, uint16_t param );
static bool vm_interrupt_hook( void* usrdata );

// forgets the FIELD bindings of a channel (-1 = all)
static void vm_drop_fields( vm_t* vm, int chan ) {
    size_t n = 0;
    for ( size_t i=0; i < vm->numfields; ++i ) {
        if ( chan >= 0 && vm->fields[i].chan != chan ) {
            vm->fields[n++] = vm->fields[i];
        }
    }
    vm->numfields = n;
}

// OPEN ( name mode n reclen -- ) or, short form, ( mode n name reclen -- )
static bool vm_open_channel( vm_t* vm, bool shortform ) {
    double chan = 0, reclen = 0; char* name = 0; char* mode = 0;
    if ( !vm_dpop_num( vm, &reclen ) ) {
        return false;
    }
    bool ok = shortform ? ( vm_dpop_str( vm, &name ) && vm_dpop_num( vm, &chan ) && vm_dpop_str( vm, &mode ) ) :
        ( vm_dpop_num( vm, &chan ) && vm_dpop_str( vm, &mode ) && vm_dpop_str( vm, &name ) );
    if ( !ok ) {
        free( name );
        free( mode );
        return false;
    }
    unsigned m = 0;
    switch ( mode[0] ) {
        case 'I': case 'i': m = IOMODE_READ; break;
        case 'O': case 'o': m = IOMODE_WRITE; break;
        case 'A': case 'a': m = IOMODE_WRITE | IOMODE_APPEND; break;
        case 'U': case 'u': m = IOMODE_READ | IOMODE_WRITE; break;
        case 'R': case 'r': m = IOMODE_READ | IOMODE_WRITE | IOMODE_RANDOM; break;
        default: break;
    }
    const char* err = 0;
    iocon_t con = { vm_con_write, vm_con_getkey, vm };
    iodev_set_console( &con );          // the "con" driver talks to this VM's host callbacks
    iomusic_t music = { vm_music_play, vm };
    iodev_set_music( &music );          // the "play" driver plays on this VM's sound output
    iodev_set_interrupt( vm_interrupt_hook, vm );       // the "tcp" driver stops waiting on Break
    if ( m == 0 || mode[1] != '\0' ) {
        ok = vm_error( vm, "Bad file mode" );
    } else if ( !( reclen == 0.0 || ( reclen >= 1.0 && reclen <= (double) IOREC_MAX ) ) || ( reclen != 0.0 && ( m & IOMODE_RANDOM ) == 0 ) ) {
        ok = vm_error( vm, "Illegal argument" );
    } else if ( name[0] == '\0' ) {
        ok = vm_error( vm, "Bad file name" );
    } else if ( !( chan >= 1.0 && chan <= (double) IOCHAN_MAX ) ) {
        ok = vm_error( vm, "Bad file number" );
    } else if ( !iotab_open_ex( &vm->io, (int) chan, name, vm->addrcur, m, (size_t) reclen, &err ) ) {
        ok = vm_error( vm, err ? err : "Device I/O error" );
    }
    free( name );
    free( mode );
    return ok;
}

// CLOS ( n -- ): -1 = all
static bool vm_close_channel( vm_t* vm ) {
    double chan = 0;
    if ( !vm_dpop_num( vm, &chan ) ) {
        return false;
    }
    if ( chan == -1.0 ) {
        iotab_closeall( &vm->io );
        vm_drop_fields( vm, -1 );
        return true;
    }
    const char* err = 0;
    if ( !( chan >= 1.0 && chan <= (double) IOCHAN_MAX ) ) {
        return vm_error( vm, "Bad file number" );
    }
    vm_drop_fields( vm, (int) chan );
    return iotab_close( &vm->io, (int) chan, &err ) || vm_error( vm, err ? err : "Device I/O error" );
}

// FOP: KILL ( s -- ), RENAME ( s s -- ), MKDIR ( s -- ), CHDIR ( s -- ), SEEK ( n pos -- )
static bool vm_file_operation( vm_t* vm, uint16_t kind ) {
    const char* err = 0;
    bool ok = true;
    if ( kind == FOPK_SEEK ) {
        double chan, pos;
        if ( !vm_dpop_num( vm, &pos ) || !vm_dpop_num( vm, &chan ) ) {
            return false;
        }
        if ( !( chan >= 1.0 && chan <= (double) IOCHAN_MAX ) ) {
            return vm_error( vm, "Bad file number" );
        }
        if ( !( pos >= 0.0 && pos < 9007199254740992.0 ) ) {
            return vm_error( vm, "Bad position" );
        }
        return iotab_seek( &vm->io, (int) chan, (int64_t) pos, &err ) || vm_error( vm, err ? err : "Device I/O error" );
    }
    char* name = 0; char* name2 = 0;
    if ( kind == FOPK_RENAME && !vm_dpop_str( vm, &name2 ) ) {
        return false;
    }
    if ( !vm_dpop_str( vm, &name ) ) {
        free( name2 );
        return false;
    }
    switch ( kind ) {
        case FOPK_KILL:     ok = iodev_remove( name, vm->addrcur, &err ); break;
        case FOPK_RENAME:   ok = iodev_rename( name, name2, vm->addrcur, &err ); break;
        case FOPK_MKDIR:    ok = iodev_mkdir( name, vm->addrcur, &err ); break;
        case FOPK_CHDIR:    ok = iodev_chdir( name, vm->addrcur, &err ); break;
        default:            ok = false; err = "Illegal argument"; break;
    }
    free( name );
    free( name2 );
    return ok || vm_error( vm, err ? err : "Device I/O error" );
}

// ADDR ( s -- ) or, with parameter 1, ( -- ): the default driver
static bool vm_set_address( vm_t* vm, bool swap ) {
    if ( swap ) {
        char tmp[VM_ADDRLEN];
        memcpy( tmp, vm->addrcur, sizeof(tmp) );
        memcpy( vm->addrcur, vm->addrprev, sizeof(tmp) );
        memcpy( vm->addrprev, tmp, sizeof(tmp) );
        return true;
    }
    char* name = 0;
    if ( !vm_dpop_str( vm, &name ) ) {
        return false;
    }
    size_t len = strlen( name );
    if ( len > 0 && name[ len - 1U ] == ':' ) {
        name[ --len ] = '\0';          // "mem:" is accepted as well as "mem"
    }
    iodev_init();
    bool ok = true;
    if ( len == 0 || len >= VM_ADDRLEN || iodev_find( name ) == 0 ) {
        ok = vm_error( vm, "Device not found" );
    } else {
        memcpy( vm->addrprev, vm->addrcur, sizeof(vm->addrprev) );
        for ( size_t i=0; i <= len; ++i ) {
            vm->addrcur[i] = (char) tolower( (unsigned char) name[i] );
        }
    }
    free( name );
    return ok;
}

// CHN ( s1 s2 n -- ): file name, label name ("" = none) and line number (-1 = none); leaves a request for the host and ends the run
static bool vm_chain_program( vm_t* vm, bool merge ) {
    double num; char* label; char* name;
    if ( !vm_dpop_num( vm, &num ) || !vm_dpop_str( vm, &label ) ) {
        return false;
    }
    if ( !vm_dpop_str( vm, &name ) ) {
        free( label );
        return false;
    }
    if ( name[0] == '\0' || num < -1.0 || num > (double) LINENO_MAX ) {
        free( label );
        free( name );
        return vm_error( vm, "Illegal argument" );
    }
    vm_clear_request( vm );
    vm->request = VMREQ_CHAIN;
    vm->reqname = name;
    vm->reqlabel = label;
    vm->reqline = (int32_t) num;
    vm->reqmerge = merge;
    vm->pc = vm->cgen->codesize;
    return true;
}

// EDIT ( s n -- ): label name ("" = none) and line number (-1 = none)
static bool vm_edit_request( vm_t* vm ) {
    double num; char* name;
    if ( !vm_dpop_num( vm, &num ) ) {
        return false;
    }
    if ( !vm_dpop_str( vm, &name ) ) {
        return false;
    }
    if ( num < -2.0 || num > (double) LINENO_MAX ) {            // (-1: no target, -2: EDIT WINDOW)
        free( name );
        return vm_error( vm, "Illegal argument" );
    }
    vm_clear_request( vm );
    vm->request = VMREQ_EDIT;
    vm->reqname = name;
    vm->reqline = (int32_t) num;
    vm->pc = vm->cgen->codesize;
    return true;
}

// NEW ( -- ): leaves a request for the host and ends the run
static bool vm_new_program( vm_t* vm ) {
    vm_clear_request( vm );
    vm->request = VMREQ_NEW;
    vm->pc = vm->cgen->codesize;
    return true;
}

// STOP ( -- ): ends the run like the Break key, but keeps the state for CONT
static bool vm_stop_program( vm_t* vm ) {
    vm_save_stop( vm, vm->pc );
    return vm_error( vm, "Break" );
}

// CONT ( -- ): goes on where STOP / Break left the program: its stacks come back, the stacks of this (direct mode) run are given up
static bool vm_continue_program( vm_t* vm ) {
    vm_stopstate_t* st = &vm->stopped;
    if ( !st->valid ) {
        return vm_error( vm, "Cannot continue" );
    }
    vm_clear_stacks( vm );
    free( vm->dstack );
    free( vm->rstack );
    vm_free_contexts( vm, vm->ctxs, vm->nctx, vm->maxctx );
    vm->dstack = st->dstack; vm->dsp = st->dsp; vm->dmax = st->dmax;
    vm->rstack = st->rstack; vm->rsp = st->rsp; vm->rmax = st->rmax;
    vm->ctxs = st->ctxs; vm->nctx = st->nctx; vm->maxctx = st->maxctx;
    vm->line = st->line;
    vm->pc = st->pc;
    memset( st, 0, sizeof(*st) );
    return true;
}

// the block addr .. addr+len-1 of the RAM: false (after the error) if it is not inside
static bool vm_ram_range( vm_t* vm, double addr, size_t len ) {
    if ( !( addr >= 0.0 && addr < (double) VM_RAMSIZE ) || len > VM_RAMSIZE - (size_t) addr ) {
        return vm_error( vm, "Illegal address" );
    }
    return true;
}

static int vm_ram_size( double size ) {
    return size == 1.0 ? 1 : size == 2.0 ? 2 : size == 4.0 ? 4 : size == -4.0 ? -4 : size == -8.0 ? -8 : 0;
}

// PEEK ( addr size -- n )
static bool vm_peek( vm_t* vm ) {
    double addr, size;
    if ( !vm_dpop_num( vm, &size ) || !vm_dpop_num( vm, &addr ) ) {
        return false;
    }
    int n = vm_ram_size( size );
    if ( n == 0 ) {
        return vm_error( vm, "Illegal argument" );
    }
    size_t len = (size_t)( n < 0 ? -n : n );
    if ( !vm_ram_range( vm, addr, len ) ) {
        return false;
    }
    uint8_t b[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    if ( vm->ram != 0 ) {
        memcpy( b, &vm->ram[ (size_t) addr ], len );
    }
    uint32_t b32 = ( (uint32_t) b[0] << 24 ) | ( (uint32_t) b[1] << 16 ) | ( (uint32_t) b[2] << 8 ) | b[3];
    double r = 0.0;
    switch ( n ) {
        case 1: r = b[0]; break;
        case 2: r = (double)( ( (unsigned) b[0] << 8 ) | b[1] ); break;
        case 4: r = (double)(int32_t) b32; break;
        case -4: {
            float f;
            memcpy( &f, &b32, sizeof(f) );
            r = (double) f;
            break;
        }
        default: {
            uint64_t bits = 0;
            for ( int i=0; i < 8; ++i ) {
                bits = ( bits << 8 ) | b[i];
            }
            memcpy( &r, &bits, sizeof(r) );
            break;
        }
    }
    return vm_dpush_num( vm, isfinite( r ) ? r : 0.0 );
}

// PEKS ( addr len -- s )
static bool vm_peek_string( vm_t* vm ) {
    double addr, len;
    if ( !vm_dpop_num( vm, &len ) || !vm_dpop_num( vm, &addr ) ) {
        return false;
    }
    if ( !( len >= 0.0 && len <= 65535.0 ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    size_t n = (size_t) len;
    if ( !vm_ram_range( vm, addr, n ) ) {
        return false;
    }
    char* s = (char*) calloc( n + 1U, 1U );
    if ( s == 0 ) {
        return vm_error( vm, "Out of memory" );
    }
    if ( vm->ram != 0 && n > 0 ) {
        memcpy( s, &vm->ram[ (size_t) addr ], n );
    }
    return vm_push_string_n( vm, s, n );
}

// POKE ( addr value size -- )
static bool vm_poke( vm_t* vm ) {
    double addr, size; vmval_t val;
    if ( !vm_dpop_num( vm, &size ) || !vm_dpop( vm, &val ) ) {
        return false;
    }
    if ( !vm_dpop_num( vm, &addr ) ) {
        if ( val.isstr ) {
            free( val.str );
        }
        return false;
    }
    size_t len = 0;
    int n = 0;
    const char* why = 0;
    if ( val.isstr ) {
        len = val.len;
    } else {
        n = vm_ram_size( size );
        len = (size_t)( n < 0 ? -n : n );
        if ( n == 0 || ( n > 0 && !( val.num > -2147483649.0 && val.num < 4294967296.0 ) ) ) {
            why = "Illegal argument";
        }
    }
    if ( why == 0 && !( addr >= 0.0 && addr < (double) VM_RAMSIZE && len <= VM_RAMSIZE - (size_t) addr ) ) {
        why = "Illegal address";
    }
    if ( why == 0 && len > 0 && vm->ram == 0 ) {
        vm->ram = (uint8_t*) calloc( VM_RAMSIZE, 1U );
        if ( vm->ram == 0 ) {
            why = "Out of memory";
        }
    }
    if ( why != 0 ) {
        if ( val.isstr ) {
            free( val.str );
        }
        return vm_error( vm, why );
    }
    uint8_t* dst = vm->ram ? &vm->ram[ (size_t) addr ] : 0;
    if ( val.isstr ) {
        if ( len > 0 ) {
            memcpy( dst, val.str, len );
        }
        free( val.str );
        return true;
    }
    uint64_t bits = 0;
    if ( n > 0 ) {
        bits = (uint64_t)(uint32_t)( val.num < 0.0 ? (uint32_t)(int32_t) val.num : (uint32_t) val.num );
    } else if ( n == -4 ) {
        float f = (float) val.num;
        uint32_t b32;
        memcpy( &b32, &f, sizeof(b32) );
        bits = b32;
    } else {
        memcpy( &bits, &val.num, sizeof(bits) );
    }
    for ( size_t i = len; i > 0; --i ) {
        dst[ i - 1U ] = (uint8_t) bits;
        bits >>= 8;
    }
    return true;
}

// AUTO ( start step -- ): leaves a request for the host and ends the run
static bool vm_auto_request( vm_t* vm ) {
    double start, step;
    if ( !vm_dpop_num( vm, &step ) || !vm_dpop_num( vm, &start ) ) {
        return false;
    }
    if ( start < -1.0 || start > (double) LINENO_MAX || step < -1.0 || step > (double) LINENO_MAX ) {
        return vm_error( vm, "Illegal argument" );
    }
    vm_clear_request( vm );
    vm->request = VMREQ_AUTO;
    vm->reqline = (int32_t) start;
    vm->reqstep = (int32_t) step;
    vm->pc = vm->cgen->codesize;
    return true;
}

// MON ( -- ): leaves a request for the host and ends the run
static bool vm_monitor_request( vm_t* vm ) {
    vm_clear_request( vm );
    vm->request = VMREQ_MONITOR;
    vm->pc = vm->cgen->codesize;
    return true;
}

// BYE ( code -- ): leaves a request for the host and ends the run
static bool vm_quit_request( vm_t* vm ) {
    double code;
    if ( !vm_dpop_num( vm, &code ) ) {
        return false;
    }
    if ( !( code >= 0.0 && code <= 255.0 ) || code != floor( code ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    vm_clear_request( vm );
    vm->request = VMREQ_QUIT;
    vm->reqline = (int32_t) code;
    vm->pc = vm->cgen->codesize;
    return true;
}

// the channel number 1..16 -> 0..15; false after reporting an error
static bool vm_sound_channel( vm_t* vm, double num, int* pchan ) {
    if ( !( num >= 1.0 && num < (double)( SND_NCHAN + 1 ) ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    *pchan = (int) num - 1;
    return true;
}

// the sound settings of a channel: every change goes through these, so that the VM knows what a channel was set to
// the definition of instrument n (4..63) as it is now: the program's own or the factory preset
static void vm_inst_get( const vm_t* vm, int n, synth_inst_t* def ) {
    if ( ( vm->instdefined & ( UINT64_C(1) << n ) ) != 0 ) {
        *def = vm->instdef[n];
    } else {
        synth_instpreset( n, def );
    }
}

// wave 4..63 = an instrument: the channel gets a snapshot of its current definition, queued at the channel's time like a wave change
static void vm_set_wave( vm_t* vm, int chan, int wave ) {
    if ( wave >= SYNTH_NBASIC && vm->sound->setinst != 0 ) {
        synth_inst_t def;
        vm_inst_get( vm, wave, &def );
        vm->sound->setinst( vm->userdata, chan, wave, &def );
    } else {
        vm->sound->setwave( vm->userdata, chan, wave );
    }
    vm->chanstate[chan].wave = wave;
}

static void vm_set_env( vm_t* vm, int chan, float a, float d, float s, float r ) {
    vm->sound->setenv( vm->userdata, chan, a, d, s, r );
    vm_chanstate_t* st = &vm->chanstate[chan];
    if ( a < 0.0f ) { a = -1.0f; d = s = r = 0.0f; }        // one form for "no envelope"
    st->env[0] = a; st->env[1] = d; st->env[2] = s; st->env[3] = r;
}

static void vm_set_vib( vm_t* vm, int chan, float rate, float depth ) {
    vm->sound->setvib( vm->userdata, chan, rate, depth );
    vm->chanstate[chan].vib[0] = rate; vm->chanstate[chan].vib[1] = depth;
}

static void vm_set_cut( vm_t* vm, int chan, float mult, float seconds ) {
    if ( vm->sound->setcut != 0 ) vm->sound->setcut( vm->userdata, chan, mult, seconds );
    vm->chanstate[chan].cut = mult;
}

static void vm_set_pan( vm_t* vm, int chan, float pos ) {
    if ( vm->sound->setpan != 0 ) vm->sound->setpan( vm->userdata, chan, pos );
    vm->chanstate[chan].pan = pos;
}

static void vm_set_trem( vm_t* vm, int chan, float rate, float depth ) {
    vm->sound->settrem( vm->userdata, chan, rate, depth );
    vm->chanstate[chan].trem[0] = rate; vm->chanstate[chan].trem[1] = depth;
}

// the events of a music string on a channel (the caller has synced the channels); the voice ends with a stop
static void vm_queue_voice( vm_t* vm, int chan, const mml_t* m, double tobeats ) {
    const vm_sound_t* snd = vm->sound;
    void* ud = vm->userdata;
    for ( size_t k=0; k < m->count; ++k ) {
        const mml_event_t* ev = &m->events[k];
        switch ( ev->kind ) {
            case MML_TONE:
                snd->tone( ud, chan, ev->freq, ev->freq2, ev->vol, (float)( ev->seconds * tobeats ) );
                if ( ev->gap > 0.0f ) {
                    snd->tone( ud, chan, 0.0f, 0.0f, 0.0f, (float)( ev->gap * tobeats ) );
                }
                break;
            case MML_REST:
                snd->tone( ud, chan, 0.0f, 0.0f, 0.0f, (float)( ev->seconds * tobeats ) );
                break;
            case MML_WAVE:
                vm_set_wave( vm, chan, ev->wave );
                break;
            case MML_ENV:
                vm_set_env( vm, chan, ev->p[0], ev->p[1], ev->p[2], ev->p[3] );
                break;
            case MML_VIB:
                vm_set_vib( vm, chan, ev->p[0], ev->p[1] );
                break;
            case MML_TREM:
                vm_set_trem( vm, chan, ev->p[0], ev->p[1] );
                break;
            case MML_CUT:
                vm_set_cut( vm, chan, ev->p[0], ev->p[1] );
                break;
            case MML_PAN:
                vm_set_pan( vm, chan, ev->p[0] );
                break;
            case MML_CHORD:
                if ( snd->chord != 0 ) snd->chord( ud, chan, ev->freq, ev->vol );
                break;
        }
    }
    snd->tone( ud, chan, 0.0f, 0.0f, 0.0f, 0.0f );      // the end of the voice: nothing goes on sounding
}

// an effect gives the channel back as it was before the effect (wave, envelope, vibrato, tremolo as the program had set them,
// "before"), so that the next note on the channel is not affected (an envelope with sustain 0 would silence it, a changed wave
// can make a note inaudible); the envelope's release is awaited first
static void vm_sfx_cleanup( vm_t* vm, int chan, const mml_t* m, double tobeats, const vm_chanstate_t* before ) {
    const vm_sound_t* snd = vm->sound;
    void* ud = vm->userdata;
    bool env = false;
    double release = 0.0;
    for ( size_t k=0; k < m->count; ++k ) {
        const mml_event_t* ev = &m->events[k];
        if ( ev->kind == MML_ENV ) {
            env = true; release = ev->p[0] < 0.0f ? 0.0 : (double) ev->p[3];
        }
    }
    const vm_chanstate_t* now = &vm->chanstate[chan];
    bool wave = now->wave != before->wave;
    bool envd = memcmp( now->env, before->env, sizeof(now->env) ) != 0;
    bool vib  = memcmp( now->vib, before->vib, sizeof(now->vib) ) != 0;
    bool trem = memcmp( now->trem, before->trem, sizeof(now->trem) ) != 0;
    bool cut  = now->cut != before->cut;
    bool pan  = now->pan != before->pan;
    if ( !wave && !envd && !vib && !trem && !cut && !pan ) {
        return;
    }
    if ( env && release > 0.0 ) {
        snd->tone( ud, chan, 0.0f, 0.0f, 0.0f, (float)( release * tobeats ) );      // the channel is busy until the release is over
    }
    if ( wave ) vm_set_wave( vm, chan, before->wave );
    if ( envd ) vm_set_env( vm, chan, before->env[0], before->env[1], before->env[2], before->env[3] );
    if ( vib  ) vm_set_vib( vm, chan, before->vib[0], before->vib[1] );
    if ( trem ) vm_set_trem( vm, chan, before->trem[0], before->trem[1] );
    if ( cut  ) vm_set_cut( vm, chan, before->cut, 0.0f );
    if ( pan  ) vm_set_pan( vm, chan, before->pan );
}

// the host's beats per second of music-string time
static double vm_sound_tobeats( vm_t* vm ) {
    int bpm = vm->sound->getbpm( vm->userdata );
    return (double)( bpm > 0 ? bpm : 60 ) / 60.0;
}

// PLAY ( s1 .. sn n -- ): the voices are parsed first, then queued
static bool vm_play( vm_t* vm ) {
    double count = 0; char* strs[SND_MAXVOICES]; mml_t mml[SND_MAXVOICES]; int n = 0, parsed = 0;
    bool ok = vm_dpop_num( vm, &count );
    if ( ok && !( count >= 1.0 && count <= (double) SND_MAXVOICES ) ) {
        ok = vm_error( vm, "Illegal argument" );
    }
    if ( ok ) {
        n = (int) count;
        int popped = 0;
        for ( int i=n-1; ok && i >= 0; --i ) {      // the last string is on top
            ok = vm_dpop_str( vm, &strs[i] );
            if ( ok ) ++popped;
        }
        if ( !ok ) {        // the strings that were popped belong to the voices n-popped .. n-1
            for ( int i=n-popped; i < n; ++i ) free( strs[i] );
            n = 0;
        }
    }
    for ( int i=0; ok && i < n; ++i ) {
        char err[MML_ERRLEN];
        if ( mml_parse( strs[i], &mml[i], err ) ) {
            ++parsed;
        } else {
            ok = vm_error( vm, err );
        }
    }
    if ( ok && vm->sound != 0 ) {
        double tobeats = vm_sound_tobeats( vm );
        vm->sound->sync( vm->userdata, ( 1U << n ) - 1U );
        for ( int v=0; v < n; ++v ) {
            vm_queue_voice( vm, v, &mml[v], tobeats );
        }
    }
    for ( int i=0; i < parsed; ++i ) mml_free( &mml[i] );
    for ( int i=0; i < n; ++i ) free( strs[i] );
    return ok;
}

// the "play" driver: a line of music is played on one voice
static bool vm_music_play( void* usrdata, int voice, const char* text, char* err, size_t errsz ) {
    vm_t* vm = (vm_t*) usrdata;
    mml_t m; char e[MML_ERRLEN];
    if ( !mml_parse( text, &m, e ) ) {
        snprintf( err, errsz, "%s", e );
        return false;
    }
    if ( vm->sound != 0 && voice >= 1 && voice <= SND_MAXVOICES ) {
        vm->sound->sync( vm->userdata, 1U << ( voice - 1 ) );
        vm_queue_voice( vm, voice - 1, &m, vm_sound_tobeats( vm ) );
    }
    mml_free( &m );
    return true;
}

static bool vm_interrupt_hook( void* usrdata ) {
    return vm_interrupted( (vm_t*) usrdata );
}

// FLD ( n len first -- ): FIELD binds a string variable to the next len bytes of the record of random file n
static bool vm_field( vm_t* vm, uint16_t var ) {
    double chan, len, first;
    if ( !vm_dpop_num( vm, &first ) || !vm_dpop_num( vm, &len ) || !vm_dpop_num( vm, &chan ) ) {
        return false;
    }
    if ( !( chan >= 1.0 && chan <= (double) IOCHAN_MAX ) ) {
        return vm_error( vm, "Bad file number" );
    }
    size_t reclen = 0;
    if ( iotab_recbuf( &vm->io, (int) chan, &reclen ) == 0 ) {
        return vm_error( vm, iotab_isopen( &vm->io, (int) chan ) ? "Bad file mode" : "File not open" );
    }
    if ( !( len >= 0.0 && len <= (double) IOREC_MAX ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    if ( first != 0.0 ) {
        vm_drop_fields( vm, (int) chan );
    }
    uint32_t off = 0;
    for ( size_t i=0; i < vm->numfields; ++i ) {
        if ( vm->fields[i].chan == (int) chan && vm->fields[i].off + vm->fields[i].len > off ) {
            off = vm->fields[i].off + vm->fields[i].len;
        }
        if ( vm->fields[i].var == var ) {       // a variable belongs to one slice only
            vm->fields[i].chan = -2;
        }
    }
    {
        size_t n = 0;
        for ( size_t i=0; i < vm->numfields; ++i ) {
            if ( vm->fields[i].chan != -2 ) {
                vm->fields[n++] = vm->fields[i];
            }
        }
        vm->numfields = n;
    }
    if ( (size_t) off + (size_t) len > reclen ) {
        return vm_error( vm, "Field overflow" );
    }
    if ( vm->numfields == vm->capfields ) {
        size_t cap = vm->capfields ? vm->capfields * 2U : 16U;
        vm_field_t* f = (vm_field_t*) realloc( vm->fields, cap * sizeof(*f) );
        if ( f == 0 ) {
            return vm_error( vm, "Out of memory" );
        }
        vm->fields = f; vm->capfields = cap;
    }
    vm_field_t* f = &vm->fields[ vm->numfields++ ];
    f->chan = (int) chan; f->var = var; f->off = off; f->len = (uint32_t) len;
    return true;
}

// sets a plain string variable
static bool vm_set_string_var( vm_t* vm, uint16_t var, const char* text, size_t len ) {
    char* s = vm_new_string( vm, text, len );
    if ( s == 0 ) {
        return false;
    }
    vmval_t val; val.isstr = true; val.len = (uint32_t) len; val.str = s;
    return vm_set_value( vm, var, VARTYPEV_STR, 0, 0, val );
}

// LRS ( s right -- ): LSET / RSET
static bool vm_lset( vm_t* vm, uint16_t var ) {
    double right; char* s = 0; size_t slen = 0;
    if ( !vm_dpop_num( vm, &right ) || !vm_dpop_bstr( vm, &s, &slen ) ) {
        return false;
    }
    vm_field_t* f = 0;
    for ( size_t i=0; i < vm->numfields && f == 0; ++i ) {
        if ( vm->fields[i].var == var && iotab_recbuf( &vm->io, vm->fields[i].chan, 0 ) != 0 ) {
            f = &vm->fields[i];
        }
    }
    size_t width = 0;
    if ( f != 0 ) {
        width = f->len;
    } else {
        vmval_t cur;
        if ( !vm_get_value( vm, var, VARTYPEV_STR, 0, 0, &cur ) ) {
            free( s );
            return false;
        }
        width = cur.len;
        free( cur.str );
    }
    char* out = (char*) malloc( width + 1U );
    if ( out == 0 ) {
        free( s );
        return vm_error( vm, "Out of memory" );
    }
    size_t n = slen < width ? slen : width;
    memset( out, ' ', width );
    memcpy( out + ( right != 0.0 ? width - n : 0U ), s, n );
    out[width] = '\0';
    if ( f != 0 ) {
        memcpy( iotab_recbuf( &vm->io, f->chan, 0 ) + f->off, out, width );
    }
    bool ok = vm_set_string_var( vm, var, out, width );
    free( out );
    free( s );
    return ok;
}

// REC ( n rec -- ): GETREC (parameter 0) / PUTREC (1)
static bool vm_record( vm_t* vm, bool put ) {
    double chan, rec;
    if ( !vm_dpop_num( vm, &rec ) || !vm_dpop_num( vm, &chan ) ) {
        return false;
    }
    if ( !( chan >= 1.0 && chan <= (double) IOCHAN_MAX ) ) {
        return vm_error( vm, "Bad file number" );
    }
    if ( !( rec >= 0.0 && rec < 1073741824.0 ) ) {
        return vm_error( vm, "Bad record number" );
    }
    const char* err = 0;
    if ( put ) {
        return iotab_putrec( &vm->io, (int) chan, (uint32_t) rec, &err ) || vm_error( vm, err ? err : "Device I/O error" );
    }
    if ( !iotab_getrec( &vm->io, (int) chan, (uint32_t) rec, &err ) ) {
        return vm_error( vm, err ? err : "Device I/O error" );
    }
    size_t reclen = 0;
    const uint8_t* buf = iotab_recbuf( &vm->io, (int) chan, &reclen );
    for ( size_t i=0; i < vm->numfields; ++i ) {
        if ( vm->fields[i].chan == (int) chan ) {
            const char* p = (const char*) buf + vm->fields[i].off;
            if ( !vm_set_string_var( vm, vm->fields[i].var, p, vm->fields[i].len ) ) {
                return false;
            }
        }
    }
    return true;
}

// -- numeric functions and random numbers -----------------------------------------------------

static uint64_t vm_splitmix( uint64_t* z ) {
    uint64_t x = ( *z += UINT64_C(0X9E3779B97F4A7C15) );
    x = ( x ^ ( x >> 30 ) ) * UINT64_C(0XBF58476D1CE4E5B9);
    x = ( x ^ ( x >> 27 ) ) * UINT64_C(0X94D049BB133111EB);
    return x ^ ( x >> 31 );
}

static void vm_seed_rnd( vm_t* vm, uint64_t seed ) {
    uint64_t z = seed;
    vm->rndstate = vm_splitmix( &z );
    if ( vm->rndstate == 0 ) {
        vm->rndstate = UINT64_C(0X2545F4914F6CDD1D);
    }
}

// the next random number, 0 <= r < 1
static double vm_next_rnd( vm_t* vm ) {
    uint64_t x = vm->rndstate;
    x ^= x >> 12; x ^= x << 25; x ^= x >> 27;
    vm->rndstate = x;
    uint64_t r = x * UINT64_C(0X2545F4914F6CDD1D);
    return (double)( r >> 11 ) * ( 1.0 / 9007199254740992.0 );
}

// RAND ( [seed] -- ): RANDOMIZE
static bool vm_randomize( vm_t* vm, bool hasseed ) {
    double seed = 0;
    if ( hasseed && !vm_dpop_num( vm, &seed ) ) {
        return false;
    }
    if ( hasseed ) {
        uint64_t bits;
        memcpy( &bits, &seed, sizeof(bits) );
        vm_seed_rnd( vm, bits );
    } else {
        struct timespec ts;
        clock_gettime( CLOCK_MONOTONIC, &ts );
        if ( fixclock_on() ) {                      // (the fixed step clock: RND is reproducible)
            vm_seed_rnd( vm, fixclock_ns() ^ UINT64_C(0X5DEECE66D) );
        } else {
            vm_seed_rnd( vm, (uint64_t) ts.tv_nsec ^ ( (uint64_t) ts.tv_sec << 30 ) ^ (uint64_t) time( 0 ) );
        }
    }
    return true;
}

// SIN, COS, TAN of x in the unit chosen by DEG / RAD / GRAD; the multiples of a quarter turn are exact in degrees and gradians
static bool vm_trig( vm_t* vm, uint16_t kind, double x, double* pr ) {
    double turn = vm->angmode == 1 ? 360.0 : vm->angmode == 3 ? 400.0 : 0.0;
    if ( turn == 0.0 ) {
        *pr = kind == 6 ? sin( x ) : kind == 7 ? cos( x ) : tan( x );
        return true;
    }
    double q = turn / 4.0, a = fmod( x, turn );
    if ( a < 0.0 ) {
        a += turn;
    }
    if ( fmod( a, q ) == 0.0 ) {
        int quarter = (int)( a / q );                          // 0..3
        static const double sins[4] = { 0.0, 1.0, 0.0, -1.0 }, coss[4] = { 1.0, 0.0, -1.0, 0.0 };
        if ( kind == 8 && ( quarter & 1 ) != 0 ) {
            return vm_error( vm, "Overflow" );                 // TAN of 90, 270 degrees
        }
        *pr = kind == 6 ? sins[quarter] : kind == 7 ? coss[quarter] : 0.0;
        return true;
    }
    double rad = a * ( 2.0 * 3.14159265358979323846 / turn );
    *pr = kind == 6 ? sin( rad ) : kind == 7 ? cos( rad ) : tan( rad );
    return true;
}

// JOYQ ( name player -- v ): JOY(name$, player), see instset.h
static bool vm_joy_query( vm_t* vm ) {
    double pl = 0.0;
    char* name = 0; size_t len = 0;
    if ( !vm_dpop_num( vm, &pl ) || !vm_dpop_bstr( vm, &name, &len ) ) {
        return false;
    }
    int slot = -1;
    bool playeropt = false;
    uint32_t bit = 0U;
    int axis = -1;
    enum { JQ_BUTTON, JQ_AXIS, JQ_CONNECTED, JQ_COUNT, JQ_BUTTONS, JQ_PRESSED, JQ_RELEASED, JQ_EVENTS, JQ_DEADZONE, JQ_NONE } kind = JQ_NONE;
    if ( len == 9U && strncasecmp( name, "CONNECTED", 9U ) == 0 ) kind = JQ_CONNECTED;
    else if ( len == 5U && strncasecmp( name, "COUNT", 5U ) == 0 ) { kind = JQ_COUNT; playeropt = true; }
    else if ( len == 7U && strncasecmp( name, "BUTTONS", 7U ) == 0 ) kind = JQ_BUTTONS;
    else if ( len == 7U && strncasecmp( name, "PRESSED", 7U ) == 0 ) kind = JQ_PRESSED;
    else if ( len == 8U && strncasecmp( name, "RELEASED", 8U ) == 0 ) kind = JQ_RELEASED;
    else if ( len == 6U && strncasecmp( name, "EVENTS", 6U ) == 0 ) { kind = JQ_EVENTS; playeropt = true; }
    else if ( len == 8U && strncasecmp( name, "DEADZONE", 8U ) == 0 ) { kind = JQ_DEADZONE; playeropt = true; }
    else if ( ( bit = (uint32_t) joy_button_by_name( name, len ) ) != 0U ) kind = JQ_BUTTON;
    else if ( ( axis = joy_axis_by_name( name, len ) ) >= 0 ) kind = JQ_AXIS;
    free( name );
    if ( kind == JQ_NONE ) {
        return vm_error( vm, "Illegal argument" );
    }
    if ( !playeropt ) {
        if ( !( pl >= 1.0 && pl < (double)( JOY_MAXPLAYERS + 1 ) ) ) {
            return vm_error( vm, "Illegal argument" );
        }
        slot = (int) pl - 1;
    }
    double v = 0.0;
    switch ( kind ) {
        case JQ_BUTTON:     v = ( joy_buttons( slot ) & bit ) != 0U ? -1.0 : 0.0; break;
        case JQ_AXIS:       v = joy_axis( slot, axis ); break;
        case JQ_CONNECTED:  v = joy_connected( slot ) ? -1.0 : 0.0; break;
        case JQ_COUNT:      v = (double) joy_count(); break;
        case JQ_BUTTONS:    v = (double) joy_buttons( slot ); break;
        case JQ_PRESSED:    v = (double) joy_pressed( slot ); break;
        case JQ_RELEASED:   v = (double) joy_released( slot ); break;
        case JQ_EVENTS:     v = (double) joy_events(); break;
        case JQ_DEADZONE:   v = joy_getdeadzone(); break;
        default:            break;
    }
    return vm_dpush_num( vm, v );
}

// KEYS ( name -- s ): KEY$("EVENT"): the oldest key event that has not been read, "+A" (down) / "-A" (up), "" if there is none
static bool vm_key_event_text( vm_t* vm ) {
    char* name = 0; size_t len = 0;
    if ( !vm_dpop_bstr( vm, &name, &len ) ) {
        return false;
    }
    bool isevent = len == 5U && strncasecmp( name, "EVENT", 5U ) == 0;
    free( name );
    if ( !isevent ) {
        return vm_error( vm, "Illegal argument" );
    }
    if ( vm->keydown == 0 ) {
        return vm_error( vm, "KEY is not available in this host" );
    }
    int id = 0; bool down = false;
    char text[24];
    if ( !keystate_event_pop( &id, &down ) ) {
        text[0] = '\0';
    } else {
        snprintf( text, sizeof(text), "%c%s", down ? '+' : '-', keystate_name( id ) );
    }
    return vm_push_bytes( vm, text, strlen( text ) );
}

// JOYS ( name player -- s ): JOY$(name$, player)
static bool vm_joy_text( vm_t* vm ) {
    double pl = 0.0;
    char* name = 0; size_t len = 0;
    if ( !vm_dpop_num( vm, &pl ) || !vm_dpop_bstr( vm, &name, &len ) ) {
        return false;
    }
    bool isname = len == 4U && strncasecmp( name, "NAME", 4U ) == 0;
    free( name );
    if ( !isname || !( pl >= 1.0 && pl < (double)( JOY_MAXPLAYERS + 1 ) ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    char copy[64];
    snprintf( copy, sizeof(copy), "%s", joy_name( (int) pl - 1 ) );        // (a copy: the pad may be unplugged while the text is made)
    return vm_push_bytes( vm, copy, strlen( copy ) );
}

// JOYD ( d -- ): JOY DEADZONE d
static bool vm_joy_deadzone( vm_t* vm ) {
    double d = 0.0;
    if ( !vm_dpop_num( vm, &d ) ) {
        return false;
    }
    if ( !( d >= 0.0 && d <= 0.9 ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    joy_setdeadzone( d );
    return true;
}

// MTH2 ( x y -- z ): MIN (1), MAX (2), ATAN2 (3: x = the first argument y, y = the second x), ROUND (4: x rounded to y decimals)
static bool vm_math2( vm_t* vm, uint16_t kind ) {
    double a = 0.0, b = 0.0, r = 0.0;
    if ( !vm_dpop_num( vm, &b ) || !vm_dpop_num( vm, &a ) ) {
        return false;
    }
    switch ( kind ) {
        case 1:  r = a < b ? a : b; break;
        case 2:  r = a > b ? a : b; break;
        case 3: {
            r = atan2( a, b );
            if ( vm->angmode == 1 ) {
                r *= 180.0 / 3.14159265358979323846;
            } else if ( vm->angmode == 3 ) {
                r *= 200.0 / 3.14159265358979323846;
            }
            break;
        }
        case 4: {                           // ROUND(x,n): halves away from zero; n < 0 rounds to tens, hundreds ...
            int32_t n = vm_to_int32( b );
            if ( n > 15 ) {
                r = a;
            } else if ( n < -15 ) {
                r = 0.0;
            } else {
                double p = pow( 10.0, (double) ( n < 0 ? -n : n ) );
                r = n >= 0 ? round( a * p ) / p : round( a / p ) * p;
            }
            if ( !isfinite( r ) ) {
                return vm_error( vm, "Overflow" );
            }
            r += 0.0;                       // no negative zero
            break;
        }
        default:
            return vm_error( vm, "Illegal instruction" );
    }
    return vm_dpush_num( vm, r );
}

// INSR ( [start] hay needle -- n ): INSTR; kind 1 has a start position (1 = the first byte)
static bool vm_instr( vm_t* vm, uint16_t kind ) {
    char* needle = 0; size_t nlen = 0;
    char* hay = 0; size_t hlen = 0;
    double dstart = 1.0;
    if ( !vm_dpop_bstr( vm, &needle, &nlen ) ) {
        return false;
    }
    if ( !vm_dpop_bstr( vm, &hay, &hlen ) ) {
        free( needle );
        return false;
    }
    if ( kind == 1 && !vm_dpop_num( vm, &dstart ) ) {
        free( needle );
        free( hay );
        return false;
    }
    int32_t start = vm_to_int32( dstart );
    double result = 0.0;
    bool ok = true;
    if ( start < 1 ) {
        ok = false;
    } else if ( (size_t) start <= hlen ) {
        size_t from = (size_t) start - 1U;
        if ( nlen == 0 ) {
            result = (double) start;
        } else {
            for ( size_t i = from; i + nlen <= hlen; ++i ) {
                const char* q = memchr( hay + i, needle[0], hlen - nlen - i + 1U );
                if ( q == 0 ) {
                    break;
                }
                i = (size_t)( q - hay );
                if ( memcmp( hay + i, needle, nlen ) == 0 ) {
                    result = (double) ( i + 1U );
                    break;
                }
            }
        }
    }
    free( needle );
    free( hay );
    if ( !ok ) {
        return vm_error( vm, "Illegal argument" );
    }
    return vm_dpush_num( vm, result );
}

// upper / lower case of one byte in ISO-8859-15 (ASCII, the Latin-9 letters; the sharp s, the micro sign and the like stay)
static uint8_t vm_latin9_upper( uint8_t c ) {
    if ( c >= 'a' && c <= 'z' ) { return (uint8_t)( c - 32 ); }
    if ( c >= 0xE0 && c <= 0xFE && c != 0xF7 ) { return (uint8_t)( c - 32 ); }
    switch ( c ) { case 0xFF: return 0xBE; case 0xA8: return 0xA6; case 0xB8: return 0xB4; case 0xBD: return 0xBC; default: return c; }
}
static uint8_t vm_latin9_lower( uint8_t c ) {
    if ( c >= 'A' && c <= 'Z' ) { return (uint8_t)( c + 32 ); }
    if ( c >= 0xC0 && c <= 0xDE && c != 0xD7 ) { return (uint8_t)( c + 32 ); }
    switch ( c ) { case 0xA6: return 0xA8; case 0xB4: return 0xB8; case 0xBC: return 0xBD; case 0xBE: return 0xFF; default: return c; }
}
static bool vm_is_trimblank( char c ) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// FILX: READFILE$ ( name -- s ) and WRITEFILE ( name a [append] -- ), parameter 0 / 1 / 2 (instset.h)
static bool vm_filx( vm_t* vm, uint16_t param ) {
    if ( param == 3 ) {
        return vm_dpush_num( vm, (double) iodev_shell_status );
    }
    double app = 0.0;
    char* name = 0; size_t namelen = 0; char* data = 0; size_t datalen = 0;
    if ( ( param == 2 && !vm_dpop_num( vm, &app ) ) || ( param != 0 && !vm_dpop_bstr( vm, &data, &datalen ) ) ) {
        return false;
    }
    if ( !vm_dpop_bstr( vm, &name, &namelen ) ) {
        free( data );
        return false;
    }
    const char* err = 0;
    bool ok;
    if ( memchr( name, '\0', namelen ) != 0 || name[0] == '\0' ) {
        err = "Bad file name";
        ok = false;
    } else if ( param == 0 ) {
        uint8_t* buf = 0; size_t len = 0;
        ok = iodev_read_all( name, vm->addrcur, &buf, &len, &err );
        free( name );
        if ( ok && len > 65535U ) {
            free( buf );
            return vm_error( vm, "String too long" );
        }
        if ( !ok ) {
            return vm_error( vm, err != 0 ? err : "Device I/O error" );
        }
        char* str = vm_new_string( vm, (const char*) buf, len );
        free( buf );
        return str != 0 && vm_push_string_n( vm, str, len );
    } else {
        ok = app != 0.0 ? iodev_append_all( name, vm->addrcur, data, datalen, &err ) : iodev_write_all( name, vm->addrcur, data, datalen, &err );
    }
    free( name ); free( data );
    return ok || vm_error( vm, err != 0 ? err : "Device I/O error" );
}

// EVAL ( e$ -- n | s ): STRX op 9; kind 0 = number, 1 = integer, 2 = string. The host compiles the text to the end of the code segment (the expression's code is
// followed by a NOP); it runs here, nested, up to that NOP, and the code and data segments are rolled back to what they were. An error in the text or in
// the running expression is an error of the EVAL instruction (it can be caught with ON ERROR). A program that ends inside a function the expression calls
// (END, a LOAD / RUN request) ends the run.
#define VM_EVAL_MAXDEPTH    16

static bool vm_step( vm_t* vm );

static bool vm_eval( vm_t* vm, int kind ) {
    char* text = 0;
    if ( !vm_dpop_str( vm, &text ) ) {
        return false;
    }
    if ( vm->eval == 0 ) {
        free( text );
        return vm_error( vm, "EVAL is not available" );
    }
    if ( vm->evaldepth >= VM_EVAL_MAXDEPTH ) {
        free( text );
        return vm_error( vm, "EVAL nested too deeply" );
    }
    codegen_t* cgen = vm->cgen;
    const uint32_t base = cgen->codesize, dbase = cgen->datasize;
    const size_t dsp0 = vm->dsp;
    char err[160];
    err[0] = '\0';
    bool ok = vm->eval( vm, vm->userdata, text, strlen( text ), kind == 2, err, sizeof(err) );
    free( text );
    if ( !ok || cgen->codesize <= base + 1U ) {
        cgen_rollback( cgen, base, dbase );
        return vm_error( vm, err[0] != '\0' ? err : "Syntax error" );
    }
    const uint32_t resume = vm->pc, steppc = vm->steppc;
    const uint32_t evalend = cgen->codesize - 1U;           // the NOP
    uint64_t steps = 0;
    ++vm->evaldepth;
    vm->pc = base;
    ok = true;
    while ( vm->pc < evalend ) {
        if ( vm->interrupt && ++steps % VM_INTERRUPT_STEPS == 0 && vm_interrupted( vm ) ) {
            vm_error( vm, "Break" );
            ok = false;
            break;
        }
        bool stepok = vm_step( vm );
        if ( stepok && vm->iofail != 0 ) {
            const char* msg = vm->iofail;
            vm->iofail = 0;
            stepok = vm_error( vm, msg );
        }
        if ( !stepok || vm->errcaught ) {
            ok = false;
            break;
        }
    }
    --vm->evaldepth;
    const bool finished = ok && vm->pc == evalend;
    if ( ok && !finished ) {
        // the run ended inside the expression (END or a request in a function it called): it ends the run of the program, too
        cgen_rollback( cgen, base, dbase );
        vm->pc = cgen->codesize;
        return true;
    }
    cgen_rollback( cgen, base, dbase );
    vm->steppc = steppc;                // (an error is the error of the EVAL instruction: RESUME goes back to its statement)
    if ( !ok ) {
        if ( vm->errcaught ) {
            vm->errpc = steppc;
        }
        return false;
    }
    vm->pc = resume;
    if ( vm->dsp != dsp0 + 1U || vm->dstack[ dsp0 ].isstr != ( kind == 2 ) ) {
        return vm_error( vm, "Internal error (EVAL)" );
    }
    if ( kind == 1 ) {
        double r = round( vm->dstack[ dsp0 ].num ) + 0.0;
        if ( !( r >= -2147483648.0 && r <= 2147483647.0 ) ) {
            return vm_error( vm, "Overflow" );
        }
        vm->dstack[ dsp0 ].num = r;
    }
    return true;
}

// STRX ( ... ): UPPER$ LOWER$ TRIM$ LTRIM$ RTRIM$ REPLACE$ SEGMENT$ SEGMENTS; param = op * 16 + the number of arguments (instset.h)
static bool vm_strx( vm_t* vm, uint16_t param ) {
    int op = param >> 4, nargs = param & 15;
    if ( op == 9 ) {
        return vm_eval( vm, nargs );
    }
    char* a[3] = { 0, 0, 0 };
    size_t al[3] = { 0, 0, 0 };
    double num = 0.0, cnt = 0.0;
    bool ok = true;
    // arguments come off the stack last first; SEGMENT$'s middle one and REPLACE$'s fourth are numbers
    if ( op == 5 && nargs == 4 ) {
        ok = vm_dpop_num( vm, &cnt );
    }
    if ( ok && op == 6 ) {
        ok = vm_dpop_bstr( vm, &a[2], &al[2] ) && vm_dpop_num( vm, &num ) && vm_dpop_bstr( vm, &a[0], &al[0] );
    } else {
        int ns = op == 5 ? 3 : nargs;
        for ( int i = ns - 1; ok && i >= 0; --i ) {
            ok = vm_dpop_bstr( vm, &a[i], &al[i] );
        }
    }
    if ( !ok ) {
        for ( int i=0; i < 3; ++i ) { free( a[i] ); }
        return false;
    }
    char* out = 0; size_t outlen = 0;
    const char* err = 0;
    double numres = 0.0;
    const char* s = a[0]; size_t sl = al[0];
    switch ( op ) {
        case 0: case 1:
            out = (char*) malloc( sl + 1U );
            if ( out != 0 ) {
                for ( size_t i=0; i < sl; ++i ) {
                    out[i] = (char)( op == 0 ? vm_latin9_upper( (uint8_t) s[i] ) : vm_latin9_lower( (uint8_t) s[i] ) );
                }
                outlen = sl;
            }
            break;
        case 2: case 3: case 4: {
            size_t b = 0, e = sl;
            while ( op != 4 && b < e && vm_is_trimblank( s[b] ) ) { ++b; }
            while ( op != 3 && e > b && vm_is_trimblank( s[e-1] ) ) { --e; }
            outlen = e - b;
            out = (char*) malloc( outlen + 1U );
            if ( out != 0 ) { memcpy( out, s + b, outlen ); }
            break;
        }
        case 5: {
            const char* old = a[1]; size_t ol = al[1];
            const char* nw = a[2];  size_t nl = al[2];
            if ( ol == 0U || cnt < 0.0 || cnt > 2147483647.0 ) { err = "Illegal argument"; break; }
            size_t limit = nargs == 4 && cnt > 0.0 ? (size_t) cnt : (size_t) -1;
            size_t cap = sl + 1U, pos = 0, done = 0;
            out = (char*) malloc( cap );
            while ( out != 0 && pos < sl ) {
                if ( done < limit && sl - pos >= ol && memcmp( s + pos, old, ol ) == 0 ) {
                    if ( outlen + nl + 1U > cap ) {
                        cap = ( outlen + nl + 1U ) * 2U;
                        char* bigger = (char*) realloc( out, cap );
                        if ( bigger == 0 ) { free( out ); out = 0; break; }
                        out = bigger;
                    }
                    memcpy( out + outlen, nw, nl ); outlen += nl; pos += ol; ++done;
                } else {
                    if ( outlen + 2U > cap ) {
                        cap = ( outlen + 2U ) * 2U;
                        char* bigger = (char*) realloc( out, cap );
                        if ( bigger == 0 ) { free( out ); out = 0; break; }
                        out = bigger;
                    }
                    out[outlen++] = s[pos++];
                }
                if ( outlen > 65535U ) { err = "String too long"; break; }
            }
            break;
        }
        case 6: case 7: {
            const char* sep = op == 6 ? a[2] : a[1]; size_t pl = op == 6 ? al[2] : al[1];
            if ( pl == 0U || ( op == 6 && !( num >= 1.0 && num < 2147483647.0 ) ) ) { err = "Illegal argument"; break; }
            size_t want = op == 6 ? (size_t) num : 0U, idx = 1, start = 0, pos = 0, total = 1;
            bool found = false;
            while ( pos < sl ) {
                if ( sl - pos >= pl && memcmp( s + pos, sep, pl ) == 0 ) {
                    if ( idx == want ) { outlen = pos - start; found = true; start = start; break; }
                    ++idx; ++total; pos += pl; start = pos;
                } else {
                    ++pos;
                }
            }
            if ( op == 7 ) { numres = (double) total; break; }
            if ( !found && idx == want ) { outlen = sl - start; found = true; }
            if ( !found ) { outlen = 0; start = sl; }
            out = (char*) malloc( outlen + 1U );
            if ( out != 0 ) { memcpy( out, s + start, outlen ); }
            break;
        }
        case 8: {
            out = (char*) malloc( sl + 1U );
            for ( size_t i=0; out != 0 && i < sl; ++i ) {
                if ( s[i] != '\\' ) { out[outlen++] = s[i]; continue; }
                if ( ++i >= sl ) { err = "Illegal argument"; break; }
                switch ( s[i] ) {
                    case 'n': out[outlen++] = '\n'; break;
                    case 'r': out[outlen++] = '\r'; break;
                    case 't': out[outlen++] = '\t'; break;
                    case 'a': out[outlen++] = '\a'; break;
                    case 'b': out[outlen++] = '\b'; break;
                    case 'f': out[outlen++] = '\f'; break;
                    case 'v': out[outlen++] = '\v'; break;
                    case 'e': out[outlen++] = 27; break;
                    case '0': out[outlen++] = 0; break;
                    case '\\': case '"': case '\'': out[outlen++] = s[i]; break;
                    case 'x': {
                        int v = 0, got = 0;
                        while ( got < 2 && i + 1U < sl && isxdigit( (unsigned char) s[i+1U] ) ) {
                            int c = (unsigned char) s[++i];
                            v = v * 16 + ( c <= '9' ? c - '0' : ( c | 32 ) - 'a' + 10 );
                            ++got;
                        }
                        if ( got == 0 ) { err = "Illegal argument"; } else { out[outlen++] = (char) v; }
                        break;
                    }
                    default: err = "Illegal argument"; break;
                }
                if ( err != 0 ) { break; }
            }
            break;
        }
        default:
            err = "Illegal argument";
            break;
    }
    for ( int i=0; i < 3; ++i ) { free( a[i] ); }
    if ( err != 0 ) {
        free( out );
        return vm_error( vm, err );
    }
    if ( op == 7 ) {
        return vm_dpush_num( vm, numres );
    }
    if ( out == 0 ) {
        return vm_error( vm, "Out of memory" );
    }
    char* str = vm_new_string( vm, out, outlen );
    free( out );
    return str != 0 && vm_push_string_n( vm, str, outlen );
}

// REX ( ... ): REMATCH / REGROUP$ / REREPLACE$ / REGROUPS; param = op * 16 + the number of arguments (rex.h)
static bool vm_rex( vm_t* vm, uint16_t param ) {
    int op = param >> 4, nargs = param & 15;
    char* a[4] = { 0, 0, 0, 0 };
    size_t al[4] = { 0, 0, 0, 0 };
    double start = 1.0, grp = 0.0;
    const char* err = 0;
    bool ok = true, isstrres = op == 1 || op == 2;
    char* out = 0; size_t outlen = 0;
    long pos = 0;
    // the arguments come off the stack last first; REMATCH's third one is a number
    if ( op == 3 ) {
        return vm_dpush_num( vm, (double) rex_groups() );
    }
    if ( op == 1 ) {
        ok = vm_dpop_num( vm, &grp );
    } else {
        int cnt = nargs;
        if ( op == 0 && nargs == 4 ) {                      // flags, then start (a number), subject and pattern below
            ok = vm_dpop_bstr( vm, &a[3], &al[3] ) && vm_dpop_num( vm, &start );
            cnt = 2;
        } else if ( op == 0 && nargs == 3 ) {
            ok = vm_dpop_num( vm, &start );
            cnt = 2;
        } else if ( op == 2 && nargs == 4 ) {
            ok = vm_dpop_bstr( vm, &a[3], &al[3] );
            cnt = 3;
        }
        for ( int i = cnt - 1; ok && i >= 0; --i ) {
            ok = vm_dpop_bstr( vm, &a[i], &al[i] );
        }
    }
    if ( ok ) {
        if ( op == 1 ) {
            if ( !( grp >= 0.0 && grp <= 9.0 ) || grp != floor( grp ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            size_t gl = 0;
            const char* gt = rex_group( (int) grp, &gl );
            out = vm_new_string( vm, gt, gl );
            return out != 0 && vm_push_string_n( vm, out, gl );
        }
        if ( op == 0 ) {
            if ( !( start >= 1.0 && start < 2147483647.0 ) ) {
                ok = false;
                err = "Illegal argument";
            } else {
                ok = rex_match( a[0], al[0], a[1], al[1], (size_t) start - 1U, a[3], al[3], &pos, &err );
            }
        } else {
            ok = rex_replace( a[0], al[0], a[1], al[1], a[2], al[2], a[3], al[3], &out, &outlen, &err );
        }
    }
    bool bad = !ok;
    for ( int i=0; i < 4; ++i ) {
        free( a[i] );
    }
    if ( bad ) {
        if ( err != 0 ) {
            return vm_error( vm, err );
        }
        return false;                                   // (a pop failed: the error is already reported)
    }
    if ( isstrres ) {
        char* s = vm_new_string( vm, out, outlen );
        free( out );
        return s != 0 && vm_push_string_n( vm, s, outlen );
    }
    return vm_dpush_num( vm, (double) pos );
}

// STRN ( n c -- s ) / ( n -- s ): STRING$ with a character code (0) or a string (1), SPACE$ (2)
static bool vm_string_n( vm_t* vm, uint16_t kind ) {
    char c = ' ';
    if ( kind == 0 ) {
        double code = 0.0;
        if ( !vm_dpop_num( vm, &code ) ) {
            return false;
        }
        int32_t v = vm_to_int32( code );
        if ( v < 0 || v > 255 ) {
            return vm_error( vm, "Illegal argument" );
        }
        c = (char) v;
    } else if ( kind == 1 ) {
        char* sv; size_t slen;
        if ( !vm_dpop_bstr( vm, &sv, &slen ) ) {
            return false;
        }
        bool empty = slen == 0;
        if ( !empty ) {
            c = sv[0];
        }
        free( sv );
        if ( empty ) {
            return vm_error( vm, "Illegal argument" );
        }
    }
    double n = 0.0;
    if ( !vm_dpop_num( vm, &n ) ) {
        return false;
    }
    int32_t count = vm_to_int32( n );
    if ( count < 0 || count > 65535 ) {
        return vm_error( vm, "Illegal argument" );
    }
    char* buf = malloc( (size_t) count + 1U );
    if ( buf == 0 ) {
        return vm_error( vm, "Out of memory" );
    }
    memset( buf, c, (size_t) count );
    bool ok = vm_push_bytes( vm, buf, (size_t) count );
    free( buf );
    return ok;
}

// seconds since the VM was created: the wall clock, or the fixed step clock (fixclock.h)
static double vm_elapsed( const vm_t* vm ) {
    if ( fixclock_on() ) {
        return (double)( fixclock_ns() - vm->startfix ) / 1e9;
    }
    struct timespec now;
    clock_gettime( CLOCK_MONOTONIC, &now );
    return (double)( now.tv_sec - vm->started.tv_sec ) + (double)( now.tv_nsec - vm->started.tv_nsec ) / 1e9;
}

// MATH ( x -- y ): INT FIX ABS SGN SQR SIN COS TAN ATN EXP LOG RND, PI ( -- pi )
static bool vm_math( vm_t* vm, uint16_t kind ) {
    double x = 0.0, r = 0.0;
    if ( kind == 13 ) {
        return vm_dpush_num( vm, 3.14159265358979323846 );
    }
    if ( kind == 27 ) {                     // TIMER: seconds since the VM was created (the clock behind TI, not cut to whole ticks)
        return vm_dpush_num( vm, vm_elapsed( vm ) );
    }
    if ( !vm_dpop_num( vm, &x ) ) {
        return false;
    }
    switch ( kind ) {
        case 1:  r = floor( x ); break;
        case 2:  r = trunc( x ); break;
        case 3:  r = fabs( x ); break;
        case 4:  r = x > 0.0 ? 1.0 : x < 0.0 ? -1.0 : 0.0; break;
        case 5:
            if ( x < 0.0 ) {
                return vm_error( vm, "Illegal argument" );
            }
            r = sqrt( x );
            break;
        case 6: case 7: case 8:
            if ( !vm_trig( vm, kind, x, &r ) ) {
                return false;
            }
            break;
        case 9:
            r = atan( x );
            if ( vm->angmode == 1 ) {
                r *= 180.0 / 3.14159265358979323846;
            } else if ( vm->angmode == 3 ) {
                r *= 200.0 / 3.14159265358979323846;
            }
            break;
        case 10: r = exp( x ); break;
        case 14: r = ceil( x ); break;
        case 17: case 18:                   // ASN, ACS: -1 <= x <= 1; the angle in the unit of DEG / RAD / GRAD
            if ( !( x >= -1.0 && x <= 1.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            r = kind == 17 ? asin( x ) : acos( x );
            if ( vm->angmode == 1 ) {
                r *= 180.0 / 3.14159265358979323846;
            } else if ( vm->angmode == 3 ) {
                r *= 200.0 / 3.14159265358979323846;
            }
            break;
        case 19: r = sinh( x ); break;
        case 20: r = cosh( x ); break;
        case 21: r = tanh( x ); break;
        case 22: r = asinh( x ); break;
        case 23:
            if ( !( x >= 1.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            r = acosh( x );
            break;
        case 24:
            if ( !( x > -1.0 && x < 1.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            r = atanh( x );
            break;
        case 25:                            // CINT: the nearest integer, halves away from zero, within the 32-bit range
            r = round( x ) + 0.0;               // + 0.0: no negative zero
            if ( !( r >= -2147483648.0 && r <= 2147483647.0 ) ) {
                return vm_error( vm, "Overflow" );
            }
            break;
        case 26: r = x; break;              // CDBL
        case 15: case 16:
            if ( !( x > 0.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            r = kind == 15 ? log2( x ) : log10( x );
            break;
        case 11:
            if ( !( x > 0.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            r = log( x );
            break;
        case 12:
            if ( x < 0.0 ) {
                uint64_t bits;
                memcpy( &bits, &x, sizeof(bits) );
                vm_seed_rnd( vm, bits );
                vm->rndlast = vm_next_rnd( vm );
            } else if ( x > 0.0 ) {
                vm->rndlast = vm_next_rnd( vm );
            }
            r = vm->rndlast;
            break;
        default:
            return vm_error( vm, "Internal error (bad numeric function)" );
    }
    if ( !isfinite( r ) ) {
        return vm_error( vm, "Overflow" );
    }
    return vm_dpush_num( vm, r );
}

// PACK ( n -- s ): MKI$ (1), MKL$ (2), MKS$ (3), MKD$ (4): big endian (network byte order)
static bool vm_pack( vm_t* vm, uint16_t kind ) {
    double num;
    if ( !vm_dpop_num( vm, &num ) ) {
        return false;
    }
    uint64_t bits = 0;
    size_t size = 0;
    switch ( kind ) {
        case 1:
            if ( !( num > -32769.0 && num < 65536.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            size = 2U;
            bits = (uint64_t)(uint16_t)( num < 0.0 ? (int32_t) num : (int32_t)(uint32_t) num );
            break;
        case 2:
            if ( !( num > -2147483649.0 && num < 4294967296.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            size = 4U;
            bits = (uint64_t)(uint32_t)( num < 0.0 ? (int64_t) num : (int64_t) num );
            break;
        case 3: {
            float f = (float) num;
            uint32_t u;
            memcpy( &u, &f, sizeof(u) );
            size = 4U;
            bits = u;
            break;
        }
        case 4:
            memcpy( &bits, &num, sizeof(bits) );
            size = 8U;
            break;
        default:
            return vm_error( vm, "Internal error (bad PACK kind)" );
    }
    char buf[8];
    for ( size_t i=0; i < size; ++i ) {
        buf[i] = (char)( bits >> ( 8U * ( size - 1U - i ) ) );
    }
    return vm_push_bytes( vm, buf, size );
}

// UNPK ( s -- n ): CVI (1), CVL (2), CVS (3), CVD (4)
static bool vm_unpack( vm_t* vm, uint16_t kind ) {
    char* s = 0; size_t len = 0;
    if ( !vm_dpop_bstr( vm, &s, &len ) ) {
        return false;
    }
    static const size_t sizes[5] = { 0, 2, 4, 4, 8 };
    if ( kind < 1 || kind > 4 ) {
        free( s );
        return vm_error( vm, "Internal error (bad UNPK kind)" );
    }
    size_t size = sizes[kind];
    if ( len < size ) {
        free( s );
        return vm_error( vm, "Illegal argument" );
    }
    uint64_t bits = 0;
    for ( size_t i=0; i < size; ++i ) {
        bits = ( bits << 8U ) | (uint8_t) s[i];
    }
    free( s );
    double r = 0.0;
    switch ( kind ) {
        case 1: r = (double)(int16_t)(uint16_t) bits; break;
        case 2: r = (double)(int32_t)(uint32_t) bits; break;
        case 3: {
            uint32_t u = (uint32_t) bits;
            float f;
            memcpy( &f, &u, sizeof(f) );
            r = (double) f;
            break;
        }
        default:
            memcpy( &r, &bits, sizeof(r) );
            break;
    }
    return vm_dpush_num( vm, r );
}

// SFX n, a$ ( n s -- ): parses the string and stores it as effect n
static bool vm_sfx_define( vm_t* vm ) {
    double n = 0; char* str = 0;
    if ( !vm_dpop_str( vm, &str ) ) {
        return false;
    }
    if ( !vm_dpop_num( vm, &n ) ) {
        free( str );
        return false;
    }
    bool ok = true; mml_t m; char err[MML_ERRLEN];
    if ( !( n >= 1.0 && n < (double)( SND_MAXSFX + 1 ) ) ) {
        ok = vm_error( vm, "Illegal argument" );
    } else if ( !mml_parse( str, &m, err ) ) {
        ok = vm_error( vm, err );
    } else {
        mml_free( &vm->sfx[ (int) n - 1 ] );
        vm->sfx[ (int) n - 1 ] = m;
        vm->sfx_defined[ (int) n - 1 ] = true;
    }
    free( str );
    return ok;
}

// INSS ( n -- s ): INSTRUMENT$(n), the definition string of instrument n as it is now
static bool vm_instrument_string( vm_t* vm ) {
    double n = 0;
    if ( !vm_dpop_num( vm, &n ) ) {
        return false;
    }
    if ( !( n >= 0.0 && n < (double) SYNTH_NINST ) || n != floor( n ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    char text[MML_INSTSTRLEN];
    if ( n < (double) SYNTH_NBASIC ) {
        static const char* const names[SYNTH_NBASIC] = { "NAME SINE", "NAME SQUARE", "NAME TRIANGLE", "NAME NOISE" };
        snprintf( text, sizeof(text), "%s", names[(int) n] );
    } else {
        synth_inst_t def;
        vm_inst_get( vm, (int) n, &def );
        mml_inst_string( &def, text, sizeof(text) );
    }
    char* s = vm_new_string( vm, text, strlen( text ) );
    return s && vm_push_string( vm, s );
}

// INSTRUMENT n, a$ ( n s -- ): parses the definition and hands it to the host; INSTRUMENT n ( n -- ): the factory instrument again
static bool vm_instrument( vm_t* vm, bool define ) {
    double n = 0; char* str = 0;
    if ( define && !vm_dpop_str( vm, &str ) ) {
        return false;
    }
    if ( !vm_dpop_num( vm, &n ) ) {
        free( str );
        return false;
    }
    bool ok = true; synth_inst_t def; char err[MML_ERRLEN];
    if ( !( n >= (double) SYNTH_NBASIC && n < (double) SYNTH_NINST ) ) {
        ok = vm_error( vm, "Illegal argument" );
    } else if ( define && !mml_parse_inst( str, &def, err ) ) {
        ok = vm_error( vm, err );
    } else {
        uint64_t bit = UINT64_C(1) << (int) n;
        if ( define ) {
            vm->instdef[(int) n] = def;
            vm->instdefined |= bit;
        } else {
            vm->instdefined &= ~bit;
        }
        // the channels that use the instrument switch to the new definition at their own time (after what they have queued):
        // notes queued before keep the old one, notes queued after use the new one, like PLAY
        if ( vm->sound != 0 && vm->sound->setinst != 0 ) {
            for ( int c=0; c < SND_NCHAN; ++c ) {
                if ( vm->chanstate[c].wave == (int) n ) vm_set_wave( vm, c, (int) n );
            }
        }
    }
    free( str );
    return ok;
}

// SFX n [, ch] ( n ch -- ): plays the effect on the channel; 0 = a free effects channel (the highest of 9..16 that isn't busy)
static bool vm_sfx_play( vm_t* vm ) {
    double n = 0, ch = 0;
    if ( !vm_dpop_num( vm, &ch ) || !vm_dpop_num( vm, &n ) ) {
        return false;
    }
    if ( !( n >= 1.0 && n < (double)( SND_MAXSFX + 1 ) ) || !( ch >= 0.0 && ch < (double)( SND_NCHAN + 1 ) ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    const mml_t* m = &vm->sfx[ (int) n - 1 ];
    if ( !vm->sfx_defined[ (int) n - 1 ] ) {
        return vm_error( vm, "Undefined effect" );
    }
    if ( vm->sound == 0 ) {
        return true;
    }
    const vm_sound_t* snd = vm->sound;
    int chan = (int) ch - 1;
    if ( chan < 0 ) {
        chan = SND_NCHAN - 1;           // none free: the last one, the effect waits behind what it has queued
        for ( int c=SND_NCHAN-1; c >= SND_NMUSIC; --c ) {       // the effects channels 9..16, the highest free one
            if ( !snd->busy( vm->userdata, c ) ) {
                chan = c;
                break;
            }
        }
    }
    double tobeats = vm_sound_tobeats( vm );
    snd->sync( vm->userdata, 1U << chan );
    const vm_chanstate_t before = vm->chanstate[chan];      // what the program had set: the effect gives it back
    vm_set_wave( vm, chan, 0 );                             // an effect starts from a clean channel
    vm_set_env( vm, chan, -1.0f, 0.0f, 0.0f, 0.0f );
    vm_set_vib( vm, chan, 0.0f, 0.0f );
    vm_set_trem( vm, chan, 0.0f, 0.0f );
    if ( vm->chanstate[chan].cut != -1.0f ) vm_set_cut( vm, chan, -1.0f, 0.0f );
    if ( vm->chanstate[chan].pan != 0.0f ) vm_set_pan( vm, chan, 0.0f );        // an effect is heard in the centre unless it says otherwise
    vm_queue_voice( vm, chan, m, tobeats );
    vm_sfx_cleanup( vm, chan, m, tobeats, &before );
    return true;
}

// -- AFTER, EVERY ----------------------------------------------------------------------

static uint64_t vm_now_ns( void ) {
    if ( fixclock_on() ) {
        return fixclock_ns();
    }
    struct timespec ts;
    clock_gettime( CLOCK_MONOTONIC, &ts );
    return (uint64_t) ts.tv_sec * UINT64_C(1000000000) + (uint64_t) ts.tv_nsec;
}

static void vm_count_timers( vm_t* vm ) {
    vm->numtimers = 0;
    for ( int i=0; i < VM_NTIMERS; ++i ) {
        if ( vm->timers[i].active ) {
            ++vm->numtimers;
        }
    }
}

// TMR ( delay timer -- ) ( r: target -- ), param bit 0 = EVERY, bit 1 = GOTO
static bool vm_set_timer( vm_t* vm, uint16_t param ) {
    double timer = 0, delay = 0; uint32_t target = 0;
    if ( !vm_dpop_num( vm, &timer ) || !vm_dpop_num( vm, &delay ) || !vm_rpop( vm, &target ) ) {
        return false;
    }
    if ( !( timer >= 0.0 && timer < (double) VM_NUSERTIMERS ) || !( delay > 0.0 && delay <= 16777216.0 ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    vm_timer_t* tm = &vm->timers[ (int) timer ];
    tm->active = true;
    tm->every = ( param & 1U ) != 0;
    tm->gosub = ( param & 2U ) == 0;
    tm->interval = (uint64_t)( delay * 1.0e9 / 60.0 );
    tm->due = vm_now_ns() + tm->interval;
    tm->target = target;
    vm_count_timers( vm );
    return true;
}

// TMRO ( timer -- ), param bit 0 = EVERY; -1 = all timers of the kind
static bool vm_clear_timers( vm_t* vm, uint16_t param ) {
    double timer = 0;
    if ( !vm_dpop_num( vm, &timer ) ) {
        return false;
    }
    if ( !( timer >= -1.0 && timer < (double) VM_NUSERTIMERS ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    bool every = ( param & 1U ) != 0;
    for ( int i=0; i < VM_NUSERTIMERS; ++i ) {
        if ( ( timer < 0.0 || i == (int) timer ) && vm->timers[i].active && vm->timers[i].every == every ) {
            vm->timers[i].active = false;
        }
    }
    vm_count_timers( vm );
    return true;
}

// the number of the highest timer that is due and may interrupt what runs now (higher than the running handler), or -1
static int vm_irq_find( const vm_t* vm, uint64_t now ) {
    int level = vm->irqdepth > 0 ? vm->irq[ vm->irqdepth - 1 ].timer : -1;
    for ( int i=VM_NTIMERS-1; i > level; --i ) {
        if ( i == VM_COLSLOT ? vm->timers[i].active && vm->colpending : i == VM_MOUSESLOT ? vm->timers[i].active && vm->mousepending :
                i == VM_SPRSLOT ? vm->timers[i].active && vm->sprpending : i == VM_UISLOT ? vm->timers[i].active && vm->uipending : i == VM_KEYSLOT ? vm->timers[i].active && vm->keypending : i == VM_JOYSLOT ? vm->timers[i].active && vm->joypending :
                vm->timers[i].active && vm->timers[i].due <= now ) {
            return i;
        }
    }
    return -1;
}

// enters the handler of timer t (between two statements): the interrupted address is the return address
static bool vm_irq_fire( vm_t* vm, int t ) {
    vm_timer_t* tm = &vm->timers[t];
    uint32_t target = tm->target;
    if ( t == VM_SPRSLOT ) {
        vm->sprpending = false;         // the sprite path handler stays set
    } else if ( t == VM_UISLOT ) {
        vm->uipending = false;          // the UI handler stays set
    } else if ( t == VM_KEYSLOT ) {
        vm->keypending = false;         // the key handler stays set
    } else if ( t == VM_JOYSLOT ) {
        vm->joypending = false;         // the controller handler stays set
    } else if ( t == VM_MOUSESLOT ) {
        vm->mousepending = false;       // the mouse handler stays set, too
    } else if ( t == VM_COLSLOT ) {
        vm->colpending = false;         // the collision handler stays set
    } else if ( tm->every ) {
        uint64_t now = vm_now_ns();
        tm->due += tm->interval;
        if ( tm->due <= now ) {
            tm->due = now + tm->interval;       // behind: the missed ticks are dropped
        }
    } else {
        tm->active = false;
        vm_count_timers( vm );
    }
    if ( target >= vm->cgen->codesize ) {
        return vm_error( vm, "Branch out of range" );
    }
    if ( tm->gosub ) {
        if ( vm->irqdepth >= VM_NTIMERS ) {
            return vm_error( vm, "Too many interrupts" );
        }
        vm_irq_t* ir = &vm->irq[ vm->irqdepth++ ];
        ir->timer = t;
        ir->rsp = vm->rsp;
        ir->line = vm->line;
        if ( !vm_rpush( vm, vm->pc ) ) {
            --vm->irqdepth;
            return false;
        }
    }
    vm->pc = target;
    return true;
}

// called before each instruction while timers are active: ends handlers that have returned and enters a due one when the
// program is between two statements (nothing on the data stack, no function call under way), or when WAIT gave way
static bool vm_irq_poll( vm_t* vm, uint64_t steps ) {
    bool safe = vm->irqsafe;
    vm->irqsafe = false;
    while ( vm->irqdepth > 0 && vm->rsp <= vm->irq[ vm->irqdepth - 1 ].rsp ) {      // RETURN (or POP) ended the handler
        --vm->irqdepth;
        vm->line = vm->irq[ vm->irqdepth ].line;
    }
    if ( !safe && ( steps & 31U ) != 0 && !vm->irqpending ) {
        return true;
    }
    if ( vm->timers[VM_COLSLOT].active && !vm->colpending && vm->gfx && vm->gfx->query && ( safe || ( steps & 31U ) == 0 ) ) {
        double ev = -1.0;
        if ( vm->gfx->query( vm->userdata, GFXQ_EVENT, 0, 0, &ev ) && ev >= 0.0 ) {
            vm->colpending = true;
        }
    }
    if ( vm->timers[VM_MOUSESLOT].active && !vm->mousepending && vm->gfx && vm->gfx->query && ( safe || ( steps & 31U ) == 0 ) ) {
        double cnt = 0.0;
        if ( vm->gfx->query( vm->userdata, GFXQ_MOUSEEVENT, 0, 0, &cnt ) && (uint32_t) cnt != vm->mouseseen ) {
            vm->mouseseen = (uint32_t) cnt;
            vm->mousepending = true;
        }
    }
    if ( vm->timers[VM_SPRSLOT].active && !vm->sprpending && vm->gfx && vm->gfx->query && ( safe || ( steps & 31U ) == 0 ) ) {
        double cnt = 0.0;
        if ( vm->gfx->query( vm->userdata, GFXQ_SPREVENTS, 0, 0, &cnt ) && (uint32_t) cnt != vm->sprseen ) {
            vm->sprseen = (uint32_t) cnt;
            vm->sprpending = true;
        }
    }
    if ( vm->timers[VM_UISLOT].active && !vm->uipending && vm->gfx && vm->gfx->query && ( safe || ( steps & 31U ) == 0 ) ) {
        double cnt = 0.0;
        if ( vm->gfx->query( vm->userdata, GFXQ_UIEVENTS, 0, 0, &cnt ) && (uint32_t) cnt != vm->uiseen ) {
            vm->uiseen = (uint32_t) cnt;
            vm->uipending = true;
        }
    }
    if ( vm->timers[VM_KEYSLOT].active && !vm->keypending && ( safe || ( steps & 31U ) == 0 ) ) {
        uint32_t cnt = keystate_event_count();
        if ( cnt != vm->keyseen ) {
            vm->keyseen = cnt;
            vm->keypending = true;
        }
    }
    if ( vm->timers[VM_JOYSLOT].active && !vm->joypending && ( safe || ( steps & 31U ) == 0 ) ) {
        uint32_t cnt = joy_events();
        if ( cnt != vm->joyseen ) {
            vm->joyseen = cnt;
            vm->joypending = true;
        }
    }
    int t = vm_irq_find( vm, vm_now_ns() );
    if ( t < 0 ) {
        vm->irqpending = false;
        return true;
    }
    if ( !safe && vm->dsp != 0 ) {
        vm->irqpending = true;      // in the middle of a statement: look again after the next instruction
        return true;
    }
    vm->irqpending = false;
    return vm_irq_fire( vm, t );
}

// -- graphics (gfxops.h) --------------------------------------------------------------------

#define GFX_ISNONE(v)   ( (v) < -1.0e8 )

// the argument ranges of the operations; false after the error was reported
static bool vm_gfx_check( vm_t* vm, int op, const double* a, int na, size_t slen ) {
    #define IN(i,lo,hi)     ( (i) < na && a[i] >= (lo) && a[i] <= (hi) )
    #define OPT(i,lo,hi)    ( (i) >= na || GFX_ISNONE( a[i] ) || ( a[i] >= (lo) && a[i] <= (hi) ) )
    for ( int i=0; i < na; ++i ) {
        if ( !GFX_ISNONE( a[i] ) && !( a[i] > -4.4e9 && a[i] < 4.4e9 ) ) {      // (also refuses NaN)
            return vm_error( vm, "Illegal argument" );
        }
    }
    bool ok = true;
    switch ( op ) {
        case GFXOP_LAYER:       ok = IN( 0, 0, 4 ) && IN( 1, 0, 1 ); break;
        case GFXOP_MOUSEPOS:    ok = IN( 0, 0, 32767 ) && IN( 1, 0, 32767 ); break;      // (put at the edge of the area if it is bigger than that)
        case GFXOP_MOUSESHAPE:  ok = IN( 0, 0, 11 ); break;
        case GFXOP_MOUSETMO:    ok = IN( 0, 0, 3600 ); break;
        case GFXOP_PRIORITY:    ok = IN( 0, 0, 4 ) && IN( 1, 0, 4 ); break;
        case GFXOP_PALETTE:     ok = IN( 0, 0, 4 ) && IN( 1, 0, 255 ) && IN( 2, -2147483648.0, 4294967295.0 ); break;
        case GFXOP_PALNAME:     ok = IN( 0, 0, 4 ) && IN( 1, 0, 255 ); break;
        case GFXOP_PALRESET:    ok = OPT( 0, 0, 4 ); break;
        case GFXOP_BACKDROP:    ok = IN( 0, -2147483648.0, 4294967295.0 ); break;
        case GFXOP_TARGET:      ok = IN( 0, 0, 3 ) && ( a[0] == 0.0 || a[0] == 3.0 ); break;
        case GFXOP_PEN:         ok = IN( 0, 0, 255 ); break;
        case GFXOP_MODE:        ok = IN( 0, 0, 4 ); break;
        case GFXOP_CLEAR:       ok = OPT( 0, 0, 255 ); break;
        case GFXOP_PSET:        ok = OPT( 2, 0, 255 ); break;
        case GFXOP_LINE:        ok = OPT( 4, 0, 255 ); break;
        case GFXOP_CIRCLE:      ok = IN( 2, 0, 20000 ) && OPT( 3, 0, 255 ) && OPT( 6, 0.0, 1000.0 ); break;
        case GFXOP_PAINT:       ok = IN( 2, 0, 255 ) && OPT( 3, 0, 255 ); break;
        case GFXOP_RADIUS:      ok = IN( 2, 0, 20000 ) && OPT( 4, 0, 255 ); break;
        case GFXOP_BLIT:        ok = slen >= 4U; break;
        case GFXOP_TEXT:        ok = OPT( 2, 0, 255 ) && OPT( 3, 1, 32 ) && OPT( 4, 1, 32 ); break;
        case GFXOP_TXTFILL:     ok = OPT( 4, 0, 255 ) && OPT( 5, 0, 255 ) && OPT( 6, 0, 255 ); break;
        case GFXOP_TXTLOAD:     ok = slen == 8000U; break;
        case GFXOP_LOCATE:      ok = IN( 0, 0, 79 ) && IN( 1, 0, 24 ); break;
        case GFXOP_HTAB:        ok = IN( 0, 0, 79 ); break;
        case GFXOP_VTAB:        ok = IN( 0, 0, 24 ); break;
        case GFXOP_COLOR:       ok = IN( 0, 0, 255 ) && OPT( 1, 0, 255 ); break;
        case GFXOP_SYMBOL:      ok = IN( 0, 0, 255 ) && slen == 12U; break;
        case GFXOP_TILEDEF:     ok = IN( 0, 0, 255 ) && slen == 384U; break;
        case GFXOP_TILEGET:     ok = IN( 0, 0, 255 ); break;
        case GFXOP_TILESET:     ok = IN( 0, 0, 40 ) && IN( 1, 0, 12 ) && IN( 2, 0, 255 ); break;
        case GFXOP_TILEFILL:    ok = slen == 533U; break;
        case GFXOP_SPRDEF:      ok = IN( 0, 0, 255 ) && slen == 384U; break;
        case GFXOP_PALLOAD: case GFXOP_PALSAVE:
                                ok = IN( 0, 0, 4 ) && slen >= 1U; break;
        case GFXOP_GFXLOAD:     ok = slen >= 1U && OPT( 0, -32768, 32767 ) && OPT( 1, -32768, 32767 ); break;
        case GFXOP_GFXSAVE:     ok = slen >= 1U && OPT( 0, -32768, 32767 ) && OPT( 1, -32768, 32767 ) && OPT( 2, -32768, 32767 ) && OPT( 3, -32768, 32767 ); break;
        case GFXOP_SPRLOAD: case GFXOP_TILELOAD:
                                ok = slen >= 1U && IN( 0, 0, 255 ) && OPT( 1, 1, 256 ); break;
        case GFXOP_SPRSAVE: case GFXOP_TILESAVE:
                                ok = slen >= 1U && IN( 0, 0, 255 ) && IN( 1, 1, 256 ) && OPT( 2, 1, 256 ); break;
        case GFXOP_SPRGET:      ok = IN( 0, 0, 255 ); break;
        case GFXOP_SPRSEQ:      ok = IN( 0, 0, 255 ) && slen >= 1U && slen <= 15U; break;
        // the sprite numbers of a program are 0..SPR_USER_COUNT-1; the reserved sprites (the mouse pointer) are the engine's (sprscreen.h)
        case GFXOP_SPRON: case GFXOP_SPROFF:
                                ok = IN( 0, 0, SPR_USER_COUNT - 1 ); break;
        case GFXOP_SPRPRIO:     ok = IN( 0, 0, SPR_USER_COUNT - 1 ) && IN( 1, 0, 7 ); break;
        case GFXOP_SPRIMAGE:    ok = IN( 0, 0, SPR_USER_COUNT - 1 ) && IN( 1, 0, 255 ); break;
        case GFXOP_SPRANIM:     ok = IN( 0, 0, SPR_USER_COUNT - 1 ) && IN( 1, 0, 255 ) && IN( 2, 0, 15 ) && IN( 3, 0, 31 ); break;
        case GFXOP_SPRMOVETO:   ok = IN( 0, 0, SPR_USER_COUNT - 1 ) && IN( 1, -1024, 1023 ) && IN( 2, -1024, 1023 ) && IN( 3, 0, 65535 ); break;
        case GFXOP_SPRCOLL:     ok = IN( 0, 0, SPR_USER_COUNT - 1 ) && IN( 1, 0, 1 ) && OPT( 2, 0, 0 ); break;
        case GFXOP_SPRPATH:     ok = IN( 0, 0, SPR_USER_COUNT - 1 ) && slen <= 65535U; break;
        case GFXOP_SPRSIZE:     ok = IN( 0, 0, SPR_USER_COUNT - 1 ) && IN( 1, 1, SPR_GROUP_MAX ) && IN( 2, 1, SPR_GROUP_MAX ); break;
        case GFXOP_SPRMOVE:     ok = IN( 0, 0, SPR_USER_COUNT - 1 ) && IN( 1, -1024, 1023 ) && IN( 2, -1024, 1023 ) && OPT( 3, 0, 255 ); break;
        default:                break;
    }
    #undef IN
    #undef OPT
    return ok || vm_error( vm, "Illegal argument" );
}

// GFXC ( args -- [s] ): the statements of gfxops.h
static bool vm_gfx_command( vm_t* vm, uint16_t op ) {
    const gfxcmd_t* cmd = gfxops_byop( op );
    if ( cmd == 0 ) {
        return vm_error( vm, "Internal error (bad graphics operation)" );
    }
    double a[GFX_MAXARGS];
    int na = 0, total = (int) strlen( cmd->sig );
    char* s = 0; size_t slen = 0;
    bool hasresult = false, hasstr = false;
    int nnum = 0;
    for ( int i=0; i < total; ++i ) {
        char k = cmd->sig[i];
        if ( k == 'v' ) hasresult = true; else if ( k == 's' || k == 'S' ) hasstr = true; else ++nnum;
    }
    na = nnum;
    // pop in reverse order of the signature
    int ni = nnum;
    for ( int i = total - 1; i >= 0; --i ) {
        char k = cmd->sig[i];
        if ( k == 'v' ) {
            continue;
        }
        if ( k == 's' || k == 'S' ) {
            if ( s != 0 ) {
                // a second string (the one before it in the source): the host gets both in one buffer, the first, a NUL byte, the second
                char* s2 = 0; size_t l2 = 0;
                if ( !vm_dpop_bstr( vm, &s2, &l2 ) ) {
                    free( s2 );
                    free( s );
                    return false;
                }
                char* both = (char*) malloc( l2 + 1U + slen + 1U );
                if ( both == 0 ) {
                    free( s2 );
                    free( s );
                    return vm_error( vm, "Out of memory" );
                }
                memcpy( both, s2, l2 );
                both[l2] = '\0';
                memcpy( both + l2 + 1U, s, slen );
                both[l2 + 1U + slen] = '\0';
                free( s2 );
                free( s );
                s = both;
                slen = l2 + 1U + slen;
            } else if ( !vm_dpop_bstr( vm, &s, &slen ) ) {
                free( s );
                return false;
            }
        } else if ( !vm_dpop_num( vm, &a[--ni] ) ) {
            free( s );
            return false;
        }
    }
    bool ok = vm_gfx_check( vm, op, a, na, slen );
    uint8_t* out = 0; size_t outlen = 0;
    if ( ok && hasresult ) {
        out = (uint8_t*) malloc( 65536U );
        if ( out == 0 ) {
            ok = vm_error( vm, "Out of memory" );
        }
    }
    if ( ok && op == GFXOP_VSYNC && vm_interrupted( vm ) ) {
        ok = vm_error( vm, "Break" );
    }
    if ( ok && vm->gfx != 0 && vm->gfx->op != 0 ) {
        const char* err = 0;
        if ( !vm->gfx->op( vm->userdata, op, a, na, s, slen, out, 65536U, &outlen, &err ) ) {
            ok = vm_error( vm, err ? err : "Illegal argument" );
        } else if ( hasresult && outlen > 65535U ) {
            ok = vm_error( vm, "String too long" );
        }
    }
    if ( ok && ( op == GFXOP_LOCATE || op == GFXOP_HTAB ) && na > 0 ) {
        vm->column = (unsigned) a[0];           // the column the zones of PRINT count from
    }
    (void) hasstr;
    free( s );
    if ( ok && hasresult ) {
        ok = vm_push_bytes( vm, (const char*) out, outlen );
    }
    free( out );
    return ok;
}

// GFXQ ( args -- n ): the functions of the graphics system
static bool vm_gfx_query( vm_t* vm, uint16_t q ) {
    const gfxquery_t* qd = gfxops_queryby( q );
    if ( qd == 0 ) {
        return vm_error( vm, "Internal error (bad graphics query)" );
    }
    double a[GFX_MAXARGS];
    bool isnoise = q == GFXQ_HASH || q == GFXQ_NOISE || q == GFXQ_FBM || q == GFXQ_RIDGED;
    int na = q == GFXQ_RGB ? 4 : isnoise ? qd->maxargs + 1 : qd->maxargs;      // HASH / NOISE / FBM: the count of the given arguments is the last one
    for ( int i = na - 1; i >= 0; --i ) {
        if ( !vm_dpop_num( vm, &a[i] ) ) {
            return false;
        }
    }
    if ( isnoise ) {
        for ( int i=0; i < na; ++i ) {
            if ( !( a[i] > -4.4e9 && a[i] < 4.4e9 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
        }
        if ( q == GFXQ_HASH ) {
            return vm_dpush_num( vm, nz_hash( (int64_t) floor( a[0] ), (int64_t) floor( a[1] ), (int64_t) floor( a[2] ), (int64_t) floor( a[3] ) ) );
        }
        if ( q == GFXQ_NOISE ) {
            return vm_dpush_num( vm, nz_noise( (uint64_t)(int64_t) floor( a[0] ), (int) a[4] - 1, a[1], a[2], a[3] ) );
        }
        if ( !( a[3] >= 1.0 && a[3] <= (double) NZ_MAXOCTAVES && a[4] >= 0.0 && a[4] <= 4.0 && a[5] >= 1.0 && a[5] <= 16.0 ) ) {
            return vm_error( vm, "Illegal argument" );
        }
        if ( q == GFXQ_RIDGED ) {
            return vm_dpush_num( vm, nz_ridged( (uint64_t)(int64_t) floor( a[0] ), a[1], a[2], (int) a[3], a[4], a[5] ) );
        }
        return vm_dpush_num( vm, nz_fbm( (uint64_t)(int64_t) floor( a[0] ), a[1], a[2], (int) a[3], a[4], a[5] ) );
    }
    if ( q == GFXQ_RGB ) {
        for ( int i=0; i < 4; ++i ) {
            if ( !( a[i] >= 0.0 && a[i] <= 255.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
        }
        uint32_t argb = ( (uint32_t) a[3] << 24 ) | ( (uint32_t) a[0] << 16 ) | ( (uint32_t) a[1] << 8 ) | (uint32_t) a[2];
        return vm_dpush_num( vm, (double) argb );
    }
    for ( int i=0; i < na; ++i ) {
        if ( !( a[i] > -4.4e9 && a[i] < 4.4e9 ) ) {
            return vm_error( vm, "Illegal argument" );
        }
    }
    if ( q == GFXQ_SPRX || q == GFXQ_SPRY || q == GFXQ_SPRIMAGE || q == GFXQ_SPRON || q == GFXQ_SPRHITS || q == GFXQ_SPRCOLLIDE ||
         q == GFXQ_SPRMOVING || q == GFXQ_SPRCOLS || q == GFXQ_SPRROWS || q == GFXQ_SPRPATH ) {
        if ( !( a[0] >= 0.0 && a[0] <= (double)( SPR_USER_COUNT - 1 ) ) ) {
            return vm_error( vm, "Illegal argument" );
        }
    }
    if ( ( q == GFXQ_LAYER || q == GFXQ_PRIORITY ) && !( a[0] >= 0.0 && a[0] <= 4.0 ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    if ( q == GFXQ_PALETTE && !( a[0] >= 0.0 && a[0] <= 4.0 && a[1] >= 0.0 && a[1] <= 255.0 ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    double result = 0.0;
    if ( vm->gfx != 0 && vm->gfx->query != 0 && !vm->gfx->query( vm->userdata, q, a, na, &result ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    return vm_dpush_num( vm, result );
}

// DSGN ( n [base] -- ): DESIGN SPRITE (1) / TILE (2) / CHAR (3), +4 when there is a base
static bool vm_design_start( vm_t* vm, uint16_t param ) {
    double num = 0, base = 0;
    if ( ( ( param & 4U ) != 0 && !vm_dpop_num( vm, &base ) ) || !vm_dpop_num( vm, &num ) ) {
        return false;
    }
    int kind = (int)( param & 3U );
    if ( kind < 1 || kind > 3 || !( num >= 0.0 && num <= 255.0 ) || !( base >= 0.0 && base <= 255.0 ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    vm->design.active = true;
    vm->design.kind = kind;
    vm->design.num = (int) num;
    vm->design.base = (int) base;
    vm->design.rows = 0;
    memset( vm->design.pix, 0, sizeof(vm->design.pix) );
    return true;
}

// DROW ( s -- ): one row of the picture
static bool vm_design_row( vm_t* vm ) {
    char* s = 0; size_t len = 0;
    if ( !vm_dpop_bstr( vm, &s, &len ) ) {
        return false;
    }
    bool ok = true;
    if ( !vm->design.active ) {
        ok = vm_error( vm, "Design without DESIGN" );
    } else {
        bool chr = vm->design.kind == DESK_CHAR;
        size_t width = chr ? 8U : 16U;
        int row = vm->design.rows;
        if ( len != width ) {
            ok = vm_error( vm, "Bad design row" );
        }
        uint8_t bits = 0;
        for ( size_t i=0; ok && i < width; ++i ) {
            int v = -1;
            char c = s[i];
            if ( c == '.' || c == ' ' ) v = 0;
            else if ( c >= '1' && c <= '9' ) v = c - '0';
            else if ( c >= 'A' && c <= 'F' ) v = c - 'A' + 10;
            else if ( c >= 'a' && c <= 'f' ) v = c - 'a' + 10;
            else if ( c == 'o' || c == 'O' ) v = 1;
            if ( v < 0 || ( v != 0 && v + vm->design.base > 255 ) ) {
                ok = vm_error( vm, "Bad design row" );
                break;
            }
            if ( chr ) {
                if ( v != 0 ) {
                    bits = (uint8_t)( bits | ( 0x80U >> i ) );
                }
            } else {
                vm->design.pix[ (size_t) row * 16U + i ] = (uint8_t)( v != 0 ? v + vm->design.base : 0 );
            }
        }
        if ( ok && chr ) {
            vm->design.pix[row] = bits;
        }
        if ( ok ) {
            ++vm->design.rows;
            int height = chr ? 12 : 24;
            if ( vm->design.rows == height ) {
                // complete: define the image through the host
                vm->design.active = false;
                int op = vm->design.kind == DESK_SPRITE ? GFXOP_SPRDEF : vm->design.kind == DESK_TILE ? GFXOP_TILEDEF : GFXOP_SYMBOL;
                double a[1] = { (double) vm->design.num };
                const char* err = 0;
                if ( vm->gfx != 0 && vm->gfx->op != 0 &&
                     !vm->gfx->op( vm->userdata, op, a, 1, (const char*) vm->design.pix, chr ? 12U : 384U, 0, 0, 0, &err ) ) {
                    ok = vm_error( vm, err ? err : "Illegal argument" );
                }
            }
        }
    }
    free( s );
    return ok;
}

// COLT ( -- ) ( r: target -- ): ON COLLISION GOSUB (1) / GOTO (2), OFF (0); with the bit 4: ON MOUSE (5, 6, 4)
static bool vm_set_collision( vm_t* vm, uint16_t param ) {
    bool spr = ( param & 64U ) != 0;
    bool ui = !spr && ( param & 32U ) != 0;
    bool key = !ui && !spr && ( param & 16U ) != 0;
    bool joy = !ui && !spr && !key && ( param & 8U ) != 0;
    bool mouse = !ui && !spr && !key && !joy && ( param & 4U ) != 0;
    vm_timer_t* tm = &vm->timers[ spr ? VM_SPRSLOT : ui ? VM_UISLOT : key ? VM_KEYSLOT : joy ? VM_JOYSLOT : mouse ? VM_MOUSESLOT : VM_COLSLOT ];
    param &= 3U;
    if ( key && param != 0 && vm->keydown == 0 ) {
        return vm_error( vm, "KEY is not available in this host" );        // (no key events in the console host: a terminal does not tell when a key is let go)
    }
    if ( param == 0 ) {
        tm->active = false;
        if ( spr ) vm->sprpending = false; else if ( ui ) vm->uipending = false; else if ( key ) vm->keypending = false; else if ( joy ) vm->joypending = false; else if ( mouse ) vm->mousepending = false; else vm->colpending = false;
        vm_count_timers( vm );
        return true;
    }
    uint32_t target = 0;
    if ( !vm_rpop( vm, &target ) ) {
        return false;
    }
    tm->active = true;
    tm->every = false;
    tm->gosub = param == 1;
    tm->target = target;
    if ( spr ) {
        double cnt = 0.0;
        vm->sprpending = false;
        vm->sprseen = vm->gfx && vm->gfx->query && vm->gfx->query( vm->userdata, GFXQ_SPREVENTS, 0, 0, &cnt ) ? (uint32_t) cnt : 0U;
    } else if ( ui ) {
        double cnt = 0.0;
        vm->uipending = false;
        vm->uiseen = vm->gfx && vm->gfx->query && vm->gfx->query( vm->userdata, GFXQ_UIEVENTS, 0, 0, &cnt ) ? (uint32_t) cnt : 0U;   // (only what happens from now on counts)
    } else if ( key ) {
        vm->keypending = false;
        vm->keyseen = keystate_event_count();       // (only what happens from now on counts)
    } else if ( joy ) {
        vm->joypending = false;
        vm->joyseen = joy_events();     // (only what happens from now on counts)
    } else if ( mouse ) {
        // only what happens from now on counts: the events so far are taken as seen
        double cnt = 0.0;
        vm->mousepending = false;
        vm->mouseseen = vm->gfx && vm->gfx->query && vm->gfx->query( vm->userdata, GFXQ_MOUSEEVENT, 0, 0, &cnt ) ? (uint32_t) cnt : 0U;
    } else {
        vm->colpending = false;
    }
    vm_count_timers( vm );
    return true;
}

// the host's frame counter (GFX("FRAME")); without a host that has one, 60 frames a second by the clock
static bool vm_frame_count( vm_t* vm, uint64_t* pcount ) {
    double cnt = 0.0;
    if ( vm->gfx && vm->gfx->query && vm->gfx->query( vm->userdata, GFXQ_FRAME, 0, 0, &cnt ) ) {
        *pcount = cnt > 0.0 ? (uint64_t) cnt : 0U;
        return true;
    }
    *pcount = vm_now_ns() / UINT64_C(16666667);
    return true;
}

// FRAM ( n -- ): FRAME n waits until n more frames have begun
static bool vm_frame_body( vm_t* vm, uint32_t inspc ) {
    double n = 0.0;
    if ( !vm_dpop_num( vm, &n ) ) {
        return false;
    }
    if ( !( n >= 0.0 && n <= 3600.0 ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    uint64_t cnt = 0;
    vm_frame_count( vm, &cnt );
    uint64_t target = cnt + (uint64_t) n;
    for (;;) {
        uint64_t tk = fixclock_ticks();             // (read before the test: the fixed step clock's turn taking)
        vm_frame_count( vm, &cnt );
        if ( cnt >= target ) {
            return true;
        }
        if ( vm_interrupted( vm ) ) {
            return vm_error( vm, "Break" );
        }
        if ( vm->numtimers > 0 && vm_irq_find( vm, vm_now_ns() ) >= 0 ) {
            // a handler is due: it runs now and the rest of the frames are waited for afterwards (FRAME starts again)
            if ( !vm_dpush_num( vm, (double)( target - cnt ) ) ) {
                return false;
            }
            vm->pc = inspc;
            vm->irqsafe = true;
            return true;
        }
        if ( fixclock_on() ) {
            fixclock_park( tk );
        }
        struct timespec nap = { 0, fixclock_on() ? 200000L : 1000000L };      // (1 ms: the frame is 16.7 ms)
        nanosleep( &nap, 0 );
    }
}

static bool vm_frame( vm_t* vm, uint32_t inspc ) {
    bool ok = vm_frame_body( vm, inspc );
    if ( fixclock_on() ) {
        fixclock_unpark();
    }
    return ok;
}

// WAIT on the fixed step clock: the time is the screen frames; the program says that it waits (fixclock.h)
static bool vm_wait_fixed( vm_t* vm, uint32_t inspc, double ticks ) {
    uint64_t end = fixclock_ns() + (uint64_t)( ticks * ( 1.0e9 / 60.0 ) + 0.5 );
    for (;;) {
        uint64_t tk = fixclock_ticks();
        uint64_t now = fixclock_ns();
        if ( now >= end ) {
            fixclock_unpark();
            return true;
        }
        if ( vm_interrupted( vm ) ) {
            fixclock_unpark();
            return vm_error( vm, "Break" );
        }
        if ( vm->numtimers > 0 && vm_irq_find( vm, now ) >= 0 ) {
            fixclock_unpark();
            if ( !vm_dpush_num( vm, (double)( end - now ) / ( 1.0e9 / 60.0 ) ) ) {
                return false;
            }
            vm->pc = inspc;
            vm->irqsafe = true;
            return true;
        }
        fixclock_park( tk );
        struct timespec nap = { 0, 200000L };
        nanosleep( &nap, 0 );
    }
}

// WAIT ( n -- ): sleeps n/60 s; asks the interrupt callback every 10 ms
static bool vm_wait( vm_t* vm, uint32_t inspc ) {
    double ticks = 0;
    if ( !vm_dpop_num( vm, &ticks ) ) {
        return false;
    }
    if ( !( ticks >= 0.0 && ticks <= 216000.0 ) ) {
        return vm_error( vm, "Illegal argument" );
    }
    if ( fixclock_on() ) {
        return vm_wait_fixed( vm, inspc, ticks );
    }
    struct timespec now, end;
    clock_gettime( CLOCK_MONOTONIC, &now );
    double secs = ticks / 60.0;
    end.tv_sec = now.tv_sec + (time_t) secs;
    end.tv_nsec = now.tv_nsec + (long)( ( secs - floor( secs ) ) * 1.0e9 );
    if ( end.tv_nsec >= 1000000000L ) {
        end.tv_nsec -= 1000000000L;
        ++end.tv_sec;
    }
    for (;;) {
        clock_gettime( CLOCK_MONOTONIC, &now );
        long long left = (long long)( end.tv_sec - now.tv_sec ) * 1000000000LL + ( end.tv_nsec - now.tv_nsec );
        if ( left <= 0 ) {
            return true;
        }
        if ( vm_interrupted( vm ) ) {
            return vm_error( vm, "Break" );
        }
        if ( vm->numtimers > 0 && vm_irq_find( vm, vm_now_ns() ) >= 0 ) {
            // a timer is due: the handler runs now and the rest of the wait is done afterwards (WAIT starts again)
            if ( !vm_dpush_num( vm, (double) left / ( 1.0e9 / 60.0 ) ) ) {
                return false;
            }
            vm->pc = inspc;
            vm->irqsafe = true;
            return true;
        }
        struct timespec nap;
        long long slice = left < 10000000LL ? left : 10000000LL;
        nap.tv_sec = 0; nap.tv_nsec = (long) slice;
        nanosleep( &nap, 0 );
    }
}

// SND ( args -- ), kind = SNDK_*
static bool vm_sound( vm_t* vm, uint16_t kind ) {
    double a = 0, b = 0, c = 0, d = 0, e = 0; int chan = 0;
    const vm_sound_t* snd = vm->sound;
    switch ( kind ) {
        case SNDK_SOUND:
            if ( !vm_dpop_num( vm, &e ) || !vm_dpop_num( vm, &d ) || !vm_dpop_num( vm, &c ) || !vm_dpop_num( vm, &b ) ||
                 !vm_dpop_num( vm, &a ) || !vm_sound_channel( vm, a, &chan ) ) {
                return false;
            }
            // beats -1: the tone is held until the next event of the channel; 0: a note of zero length (only the state changes count)
            if ( !( ( b == 0.0 || ( b >= 20.0 && b <= 20000.0 ) ) && ( c == -1.0 || ( c >= 0.0 && c <= 1.0e6 ) ) && d >= 0.0 && d <= 1.0 &&
                    ( e == 0.0 || ( e >= 20.0 && e <= 20000.0 && c > 0.0 ) ) ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            if ( snd ) snd->tone( vm->userdata, chan, (float) b, b == 0.0 ? 0.0f : (float) e, b == 0.0 ? 0.0f : (float) d, (float) c );
            return true;
        case SNDK_PLAY:
            return vm_play( vm );
        case SNDK_SFXDEF:
            return vm_sfx_define( vm );
        case SNDK_SFXPLAY:
            return vm_sfx_play( vm );
        case SNDK_INSTDEF:
            return vm_instrument( vm, true );
        case SNDK_INSTRESET:
            return vm_instrument( vm, false );
        case SNDK_WAVE:
            if ( !vm_dpop_num( vm, &b ) || !vm_dpop_num( vm, &a ) || !vm_sound_channel( vm, a, &chan ) ) {
                return false;
            }
            if ( !( b >= 0.0 && b < (double) SYNTH_NINST ) ) {       // 0..3 a basic wave, 4..63 an instrument
                return vm_error( vm, "Illegal argument" );
            }
            if ( snd ) vm_set_wave( vm, chan, (int) b );
            return true;
        case SNDK_PITCH:
        case SNDK_VOLUME:
            if ( !vm_dpop_num( vm, &b ) || !vm_dpop_num( vm, &a ) || !vm_sound_channel( vm, a, &chan ) ) {
                return false;
            }
            if ( kind == SNDK_PITCH ? !( b >= 20.0 && b <= 20000.0 ) : !( b >= 0.0 && b <= 1.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            if ( snd ) {
                if ( kind == SNDK_PITCH ) snd->setpitch( vm->userdata, chan, (float) b );
                else snd->setvolume( vm->userdata, chan, (float) b );
            }
            return true;
        case SNDK_ENVELOPE:
            if ( !vm_dpop_num( vm, &e ) || !vm_dpop_num( vm, &d ) || !vm_dpop_num( vm, &c ) || !vm_dpop_num( vm, &b ) ||
                 !vm_dpop_num( vm, &a ) ) {
                return false;
            }
            if ( !vm_sound_channel( vm, a, &chan ) ) {      // popped: release, sustain, decay, attack, channel
                return false;
            }
            if ( b >= 0.0 && !( b <= 60.0 && c >= 0.0 && c <= 60.0 && d >= 0.0 && d <= 1.0 && e >= 0.0 && e <= 60.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            if ( snd ) vm_set_env( vm, chan, b < 0.0 ? -1.0f : (float) b, (float) c, (float) d, (float) e );
            return true;
        case SNDK_VIBRATO:
        case SNDK_TREMOLO:
            if ( !vm_dpop_num( vm, &c ) || !vm_dpop_num( vm, &b ) || !vm_dpop_num( vm, &a ) || !vm_sound_channel( vm, a, &chan ) ) {
                return false;
            }
            if ( !( b >= 0.0 && b <= 100.0 && c >= 0.0 && c <= ( kind == SNDK_VIBRATO ? 24.0 : 1.0 ) ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            if ( snd ) {
                if ( kind == SNDK_VIBRATO ) vm_set_vib( vm, chan, (float) b, (float) c );
                else vm_set_trem( vm, chan, (float) b, (float) c );
            }
            return true;
        case SNDK_CUTOFF:
            if ( !vm_dpop_num( vm, &c ) || !vm_dpop_num( vm, &b ) || !vm_dpop_num( vm, &a ) || !vm_sound_channel( vm, a, &chan ) ) {
                return false;
            }
            if ( !( ( b == -1.0 || ( b >= 0.01 && b <= 64.0 ) ) && c >= 0.0 && c <= 60.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            if ( snd ) vm_set_cut( vm, chan, (float) b, (float) c );
            return true;
        case SNDK_PAN:
            if ( !vm_dpop_num( vm, &b ) || !vm_dpop_num( vm, &a ) || !vm_sound_channel( vm, a, &chan ) ) {
                return false;
            }
            if ( !( b >= -1.0 && b <= 1.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            if ( snd ) vm_set_pan( vm, chan, (float) b );
            return true;
        case SNDK_TEMPO:
            if ( !vm_dpop_num( vm, &a ) ) {
                return false;
            }
            if ( !( a >= 1.0 && a <= 1000.0 ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            if ( snd ) snd->setbpm( vm->userdata, (int) a );
            return true;
        case SNDK_OFF:
            if ( !vm_dpop_num( vm, &a ) ) {
                return false;
            }
            if ( a == 0.0 ) {
                chan = -1;
            } else if ( !vm_sound_channel( vm, a, &chan ) ) {
                return false;
            }
            if ( snd ) snd->silence( vm->userdata, chan );
            return true;
        case SNDK_SYNC: {
            if ( !vm_dpop_num( vm, &a ) ) {
                return false;
            }
            if ( !( a >= 1.0 && a <= (double) SND_NCHAN ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            int n = (int) a; unsigned mask = 0; bool ok = true;
            for ( int i=0; i < n; ++i ) {       // all are popped, even after an error
                double ch = 0; int cn = 0;
                if ( !vm_dpop_num( vm, &ch ) ) {
                    return false;
                }
                if ( ok && !vm_sound_channel( vm, ch, &cn ) ) {
                    ok = false;
                } else if ( ok ) {
                    mask |= 1U << cn;
                }
            }
            if ( ok && snd ) snd->sync( vm->userdata, mask );
            return ok;
        }
        default:
            break;
    }
    return vm_error( vm, "Internal error (bad sound statement)" );
}

// LIST ( s1 n1 s2 n2 -- )
static bool vm_list_program( vm_t* vm ) {
    double n1 = 0, n2 = 0; char* s1 = 0; char* s2 = 0;
    bool ok = vm_dpop_num( vm, &n2 ) && vm_dpop_str( vm, &s2 ) && vm_dpop_num( vm, &n1 ) && vm_dpop_str( vm, &s1 );
    if ( ok && ( n1 < -1.0 || n1 > (double) LINENO_MAX || n2 < -1.0 || n2 > (double) LINENO_MAX ) ) {
        ok = vm_error( vm, "Illegal argument" );
    }
    if ( ok && vm->list == 0 ) {
        ok = vm_error( vm, "LIST is not available" );
    }
    if ( ok ) {
        ok = vm->list( vm, vm->userdata, s1, (int32_t) n1, s2, (int32_t) n2 );
        vm->column = 0;
    }
    free( s1 );
    free( s2 );
    return ok;
}

// DELE ( s1 n1 s2 n2 -- ) and RENM ( s1 n1 s2 n2 step -- )
static bool vm_edit_program( vm_t* vm, bool renumber ) {
    double step = 10.0, n1 = 0, n2 = 0; char* s1 = 0; char* s2 = 0;
    bool ok = ( !renumber || vm_dpop_num( vm, &step ) ) &&
        vm_dpop_num( vm, &n2 ) && vm_dpop_str( vm, &s2 ) && vm_dpop_num( vm, &n1 ) && vm_dpop_str( vm, &s1 );
    if ( ok && ( n1 < -1.0 || n1 > (double) LINENO_MAX || n2 < -1.0 || n2 > (double) LINENO_MAX ||
                 step < 1.0 || step > (double) LINENO_MAX ) ) {
        ok = vm_error( vm, "Illegal argument" );
    }
    if ( ok && ( renumber ? vm->renumber == 0 : vm->deletelines == 0 ) ) {
        ok = vm_error( vm, renumber ? "RENUM is not available" : "DELETE is not available" );
    }
    if ( ok ) {
        ok = renumber ? vm->renumber( vm, vm->userdata, s1, (int32_t) n1, s2, (int32_t) n2, (int32_t) step ) :
            vm->deletelines( vm, vm->userdata, s1, (int32_t) n1, s2, (int32_t) n2 );
        vm->pc = vm->cgen->codesize;        // the program changed: the run ends
    }
    free( s1 );
    free( s2 );
    return ok;
}

// FRE: the memory that is available for allocation, in bytes (Linux: MemAvailable from /proc/meminfo, else 0)
static double vm_free_memory( void ) {
    FILE* f = fopen( "/proc/meminfo", "r" );
    if ( f == 0 ) {
        return 0.0;
    }
    char line[128]; double result = 0.0;
    while ( fgets( line, sizeof(line), f ) ) {
        unsigned long long kb = 0;
        if ( sscanf( line, "MemAvailable: %llu kB", &kb ) == 1 ) {
            result = (double) kb * 1024.0;
            break;
        }
    }
    fclose( f );
    return result;
}

// DTIM ( -- s ): the local time as text, kind 1 "HH:MM:SS", 2 "YYYY-MM-DD", 3 both
static bool vm_date_time( vm_t* vm, uint16_t kind ) {
    time_t now = time( 0 );
    struct tm lt;
    char text[32];
    if ( kind < 1 || kind > 3 || localtime_r( &now, &lt ) == 0 ) {
        return vm_error( vm, "Time not available" );
    }
    const char* fmt = kind == 1 ? "%H:%M:%S" : kind == 2 ? "%Y-%m-%d" : "%Y-%m-%d %H:%M:%S";
    size_t n = strftime( text, sizeof(text), fmt, &lt );
    char* str = vm_new_string( vm, text, n );
    return str && vm_push_string_n( vm, str, n );
}

// LOCL: the variable is local to the running PROC / FUNC: save its value in the context, start from 0 or ""
static bool vm_local( vm_t* vm, uint16_t varoffs ) {
    var_t* var = vmem_var( vm->vmem, varoffs );
    if ( var == 0 || ( var->type & VARTYPEF_FUNC ) || ( var->type & VARTYPEM_BASE ) == VARTYPEV_LABEL ) {
        return vm_error( vm, "Illegal LOCAL variable" );
    }
    if ( vm->nctx == 0 ) {
        return vm_error( vm, "LOCAL outside a procedure" );
    }
    uint8_t vartype = var->type;
    vm_context_t* ctx = &vm->ctxs[ vm->nctx - 1U ];
    vm_savedvar_t* sv = vm_ctx_add( ctx );
    if ( sv == 0 ) {
        return vm_error( vm, "Out of memory" );
    }
    sv->varoffs = varoffs;
    sv->vartype = vartype;
    sv->isarray = false;
    sv->value.isstr = false;
    if ( vartype & VARTYPEF_ARRAY ) {
        // a LOCAL array: new zeroed elements of the same shape, the old ones come back at the end of the call
        if ( !vmem_array_fresh( vm->vmem, varoffs, &sv->arr ) ) {
            --ctx->numsaved;
            return vm_error( vm, "Out of memory" );
        }
        sv->isarray = true;
        return true;
    }
    --ctx->numsaved;
    if ( !vm_get_value( vm, varoffs, vartype, 0, 0, &sv->value ) ) {
        return false;
    }
    ++ctx->numsaved;
    vmval_t fresh;
    fresh.isstr = ( vartype & VARTYPEM_BASE ) == VARTYPEV_STR;
    fresh.num = 0.0;
    if ( fresh.isstr ) {
        fresh.len = 0;
        fresh.str = vm_new_string( vm, "", 0 );
        if ( fresh.str == 0 ) {
            return false;
        }
    }
    return vm_set_value( vm, varoffs, vartype, 0, 0, fresh );
}

static bool vm_system_function( vm_t* vm, uint16_t opcode ) {
    double num; char buf[40];
    switch ( opcode ) {
        case INS_TI: {
            // the system timer counts 1/60 second ticks since the VM was created
            return vm_dpush_num( vm, floor( vm_elapsed( vm ) * 60.0 ) );
        }
        case INS_INKY: {
            int key = vm->keyback != 0 ? vm->keyback : vm->inkey ? vm->inkey( vm, vm->userdata ) : 0;
            vm->keyback = 0;
            if ( key <= 0 || key > 255 ) {
                char* s = vm_new_string( vm, "", 0U );
                return s && vm_push_string( vm, s );
            }
            char seq[KEYSEQ_MAXLEN];
            size_t n = vm_key_sequence( vm, key, seq );
            return vm_push_bytes( vm, seq, n );
        }
        case INS_FRE:
            // the argument is ignored; the result is the available physical memory
            if ( !vm_dpop_num( vm, &num ) ) {
                return false;
            }
            return vm_dpush_num( vm, vm_free_memory() );
        case INS_STRS: {
            if ( !vm_dpop_num( vm, &num ) ) {
                return false;
            }
            vm_format_number( num, buf );
            char* s = vm_new_string( vm, buf, strlen( buf ) );
            return s && vm_push_string( vm, s );
        }
        case INS_EOFN:
        case INS_LOFN:
        case INS_LOCN: {
            const char* err = 0;
            if ( !vm_dpop_num( vm, &num ) ) {
                return false;
            }
            int chan = num >= 0.0 && num <= (double) IOCHAN_MAX ? (int) num : 0;
            int64_t value = 0;
            bool ok;
            if ( opcode == INS_EOFN ) {
                bool eof = false;
                ok = iotab_eof( &vm->io, chan, &eof, &err );
                value = eof ? -1 : 0;
            } else if ( opcode == INS_LOFN ) {
                ok = iotab_lof( &vm->io, chan, &value, &err );
            } else {
                ok = iotab_loc( &vm->io, chan, &value, &err );
            }
            if ( !ok ) {
                return vm_error( vm, err ? err : "Device I/O error" );
            }
            return vm_dpush_num( vm, (double) value );
        }
        case INS_INPD: {
            double count = 0, chan = 0;
            if ( !vm_dpop_num( vm, &chan ) || !vm_dpop_num( vm, &count ) ) {
                return false;
            }
            if ( !( count >= 0.0 && count <= 65535.0 ) || !( chan >= 0.0 && chan <= (double) IOCHAN_MAX ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            size_t n = (size_t) count;
            char* text = (char*) malloc( n + 1U );
            if ( text == 0 ) {
                return vm_error( vm, "Out of memory" );
            }
            for ( size_t i=0; i < n; ++i ) {
                int key;
                const char* err = 0;
                if ( chan > 0.0 ) {
                    key = iotab_getc( &vm->io, (int) chan, &err );
                    if ( key < 0 ) {
                        free( text );
                        return vm_error( vm, key == -1 ? "Input past end" : err ? err : "Device I/O error" );
                    }
                } else if ( vm->getkey ) {
                    key = vm_console_key( vm );
                    if ( key <= 0 || key > 255 ) {
                        free( text );
                        return vm_error( vm, vm_interrupted( vm ) ? "Break" : "End of input" );
                    }
                } else {
                    free( text );
                    return vm_error( vm, "End of input" );
                }
                text[i] = (char) key;
            }
            text[n] = '\0';
            return vm_push_string_n( vm, text, n );
        }
        case INS_ARGC:
            return vm_dpush_num( vm, vm->argc > 1 ? (double)( vm->argc - 1 ) : 0.0 );
        case INS_ARGS: {
            if ( !vm_dpop_num( vm, &num ) ) {
                return false;
            }
            if ( !( num >= 0.0 && num <= 65535.0 ) || num != floor( num ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            const char* a = vm->argv != 0 && (int) num < vm->argc ? vm->argv[ (int) num ] : "";
            char* s = vm_new_string( vm, a, strlen( a ) );
            return s && vm_push_string( vm, s );
        }
        case INS_ENVS: {
            char* name;
            if ( !vm_dpop_str( vm, &name ) ) {
                return false;
            }
            const char* v = name[0] != '\0' ? getenv( name ) : 0;
            free( name );
            char* s = vm_new_string( vm, v ? v : "", v ? strlen( v ) : 0U );
            return s && vm_push_string( vm, s );
        }
        case INS_EXST: {
            char* name;
            if ( !vm_dpop_str( vm, &name ) ) {
                return false;
            }
            bool found = name[0] != '\0' && iodev_exists( name, vm->addrcur );
            free( name );
            return vm_dpush_num( vm, found ? -1.0 : 0.0 );
        }
        case INS_KEYD: {
            char* name;
            if ( !vm_dpop_str( vm, &name ) ) {
                return false;
            }
            int id = keystate_id( name, strlen( name ) );
            free( name );
            if ( id < 0 ) {
                return vm_error( vm, "Illegal argument" );
            }
            if ( vm->keydown == 0 ) {
                return vm_error( vm, "KEY is not available in this host" );     // (the console host: a terminal can't tell when a key is let go)
            }
            return vm_dpush_num( vm, vm->keydown( vm, vm->userdata, id ) ? -1.0 : 0.0 );
        }
        case INS_ERL:
            return vm_dpush_num( vm, (double) vm->errlastline );
        case INS_ERRN:
            return vm_dpush_num( vm, (double) vm_error_number( vm->errlast ) );
        case INS_ERRR: {
            if ( !vm_dpop_num( vm, &num ) ) {
                return false;
            }
            int32_t n = vm_to_int32( num );
            if ( n < 1 || n > 255 ) {
                return vm_error( vm, "Illegal argument" );
            }
            char text[40];
            return vm_error( vm, vm_error_text( n, text, sizeof(text) ) );
        }
        case INS_ERRS: {
            char* s = vm_new_string( vm, vm->errlast, strlen( vm->errlast ) );
            return s && vm_push_string( vm, s );
        }
        case INS_ADRS: {
            char* s = vm_new_string( vm, vm->addrcur, strlen( vm->addrcur ) );
            return s && vm_push_string( vm, s );
        }
        case INS_RMN: {
            if ( !vm_dpop_num( vm, &num ) ) {
                return false;
            }
            if ( !( num >= 0.0 && num < (double) VM_NUSERTIMERS ) ) {
                return vm_error( vm, "Illegal argument" );
            }
            vm_timer_t* tm = &vm->timers[ (int) num ];
            double left = 0.0;
            if ( tm->active ) {
                uint64_t now = vm_now_ns();
                left = tm->due > now ? ceil( (double)( tm->due - now ) * 60.0 / 1.0e9 ) : 0.0;
                tm->active = false;
                vm_count_timers( vm );
            }
            return vm_dpush_num( vm, left );
        }
        case INS_PLNG: {
            int chan = 0;
            if ( !vm_dpop_num( vm, &num ) || !vm_sound_channel( vm, num, &chan ) ) {
                return false;
            }
            return vm_dpush_num( vm, vm->sound != 0 && vm->sound->busy( vm->userdata, chan ) ? -1.0 : 0.0 );
        }
        case INS_CHRS: {
            if ( !vm_dpop_num( vm, &num ) ) {
                return false;
            }
            int32_t code = vm_to_int32( num );
            if ( code < 0 || code > 255 ) {
                return vm_error( vm, "Illegal argument" );
            }
            char c = (char) code;
            return vm_push_bytes( vm, &c, 1U );
        }
        case INS_ASC: case INS_LEN: case INS_VAL:
            return vm_str_to_num( vm, opcode );
        case INS_BINS:  return vm_radix_string( vm, 2U, false );
        case INS_QUAS:  return vm_radix_string( vm, 4U, false );
        case INS_OCTS:  return vm_radix_string( vm, 8U, false );
        case INS_HEXS:  return vm_radix_string( vm, 16U, false );
        case INS_DECS:  return vm_radix_string( vm, 10U, true );
        case INS_LFTS: case INS_RGTS: case INS_MIDS:
            return vm_substring( vm, opcode );
        default:
            break;
    }
    return vm_error( vm, "Internal error (bad system function)" );
}

// -- execution -------------------------------------------------------------

static bool vm_binary_num( vm_t* vm, uint16_t opcode ) {
    double a, b, r = 0.0;
    if ( vm->dsp >= 2 && !vm->dstack[ vm->dsp - 1 ].isstr && !vm->dstack[ vm->dsp - 2 ].isstr ) {      // fast path: no integer conversion needed
        b = vm->dstack[ vm->dsp - 1 ].num; a = vm->dstack[ vm->dsp - 2 ].num;
        bool done = true;
        switch ( opcode ) {
            case INS_ADD:  r = a + b; break;
            case INS_SUB:  r = a - b; break;
            case INS_MUL:  r = a * b; break;
            case INS_CNEQ: r = a == b ? -1.0 : 0.0; break;
            case INS_CNNE: r = a != b ? -1.0 : 0.0; break;
            case INS_CNGE: r = a >= b ? -1.0 : 0.0; break;
            case INS_CNLE: r = a <= b ? -1.0 : 0.0; break;
            case INS_CNGT: r = a >  b ? -1.0 : 0.0; break;
            case INS_CNLT: r = a <  b ? -1.0 : 0.0; break;
            case INS_DIV:  if ( b == 0.0 ) { done = false; } else { r = a / b; } break;
            default:       done = false; break;
        }
        if ( done ) {
            vm->dsp -= 2;
            vm->dstack[ vm->dsp ].isstr = false; vm->dstack[ vm->dsp ].num = r; ++vm->dsp;
            return true;
        }
    }
    if ( !vm_dpop_num( vm, &b ) || !vm_dpop_num( vm, &a ) ) {
        return false;
    }
    int32_t ia = vm_to_int32( a ), ib = vm_to_int32( b );
    switch ( opcode ) {
        case INS_LSH:   r = ib >= 0 && ib < 32 ? (double)(int32_t)( (uint32_t) ia << ib ) : 0.0; break;
        case INS_RSH:   r = (double)( ib >= 0 && ib < 32 ? ia >> ib : ( ia < 0 ? -1 : 0 ) ); break;
        case INS_URSH:  r = (double)(int32_t)( ib >= 0 && ib < 32 ? (uint32_t) ia >> ib : 0U ); break;
        case INS_IMP:   r = (double)( ~ia | ib ); break;
        case INS_NIMP:  r = (double)( ia & ~ib ); break;
        case INS_ADD:   r = a + b; break;
        case INS_SUB:   r = a - b; break;
        case INS_MUL:   r = a * b; break;
        case INS_DIV:
            if ( b == 0.0 ) {
                return vm_error( vm, "Division by zero" );
            }
            r = a / b;
            break;
        case INS_AND:   r = (double)( ia & ib ); break;
        case INS_NAND:  r = (double)( ~( ia & ib ) ); break;
        case INS_OR:    r = (double)( ia | ib ); break;
        case INS_NOR:   r = (double)( ~( ia | ib ) ); break;
        case INS_XOR:   r = (double)( ia ^ ib ); break;
        case INS_XNOR:  r = (double)( ~( ia ^ ib ) ); break;
        case INS_POW:   r = pow( a, b ); break;
        case INS_IDIV:
        case INS_MOD:
            a = trunc( a ); b = trunc( b );
            if ( b == 0.0 ) {
                return vm_error( vm, "Division by zero" );
            }
            r = opcode == INS_IDIV ? trunc( a / b ) : fmod( a, b );
            break;
        case INS_CNEQ:  r = a == b ? -1.0 : 0.0; break;
        case INS_CNNE:  r = a != b ? -1.0 : 0.0; break;
        case INS_CNGE:  r = a >= b ? -1.0 : 0.0; break;
        case INS_CNLE:  r = a <= b ? -1.0 : 0.0; break;
        case INS_CNGT:  r = a >  b ? -1.0 : 0.0; break;
        case INS_CNLT:  r = a <  b ? -1.0 : 0.0; break;
        default:        return vm_error( vm, "Internal error (bad binary operator)" );
    }
    return vm_dpush_num( vm, r );
}

static bool vm_binary_str( vm_t* vm, uint16_t opcode ) {
    char* a; char* b; size_t la = 0, lb = 0;
    if ( !vm_dpop_bstr( vm, &b, &lb ) ) {
        return false;
    }
    if ( !vm_dpop_bstr( vm, &a, &la ) ) {
        free( b );
        return false;
    }
    bool ok = true;
    if ( opcode == INS_CON ) {
        char* s = 0;
        if ( la + lb > UINT16_MAX ) {
            ok = vm_error( vm, "String too long" );
        } else if ( ( s = (char*) malloc( la + lb + 1U ) ) == 0 ) {
            ok = vm_error( vm, "Out of memory" );
        } else {
            memcpy( s, a, la );
            memcpy( s + la, b, lb );
            s[ la + lb ] = '\0';
        }
        free( a );
        free( b );
        return ok && vm_push_string_n( vm, s, la + lb );
    }
    size_t common = la < lb ? la : lb;
    int cmp = memcmp( a, b, common );        // bytes as unsigned values; the shorter string is the smaller if it is a prefix
    if ( cmp == 0 ) {
        cmp = la < lb ? -1 : la > lb ? 1 : 0;
    }
    free( a );
    free( b );
    double r = 0.0;
    switch ( opcode ) {
        case INS_CSEQ:  r = cmp == 0; break;
        case INS_CSNE:  r = cmp != 0; break;
        case INS_CSGE:  r = cmp >= 0; break;
        case INS_CSLE:  r = cmp <= 0; break;
        case INS_CSGT:  r = cmp >  0; break;
        case INS_CSLT:  r = cmp <  0; break;
        default:        return vm_error( vm, "Internal error (bad string operator)" );
    }
    return vm_dpush_num( vm, r != 0.0 ? -1.0 : 0.0 );
}

static bool vm_branch_to( vm_t* vm, uint32_t target ) {
    if ( target > vm->cgen->codesize ) {
        return vm_error( vm, "Branch out of range" );
    }
    vm->pc = target;
    return true;
}


// -- fused instructions ------------------------------------------------------
/*
A side table (vm->fuse, one byte per code address, built lazily while the program runs: 0xFF = this address was not looked
at yet) says for an address which "fused" handler can execute the instruction there together with the ones that follow, in
one go and without the general decoding of vm_step(). The code itself is not changed (the monitor, LIST and every jump into
the middle of a sequence keep working: each address has its own entry). A fused handler checks all its preconditions first
(types, a free stack slot, subscripts in range, a divisor that is not 0 ...) and, if any fails, executes just the first
instruction with vm_step() so that the error messages and effects are exactly the ordinary ones. Fusing is switched off
while single-stepping, with breakpoints, with a step limit (the step count would change) and by E1999_NOFUSE in the environment.
*/
enum { FZ_NONE = 0, FZ_LINE, FZ_RRNV, FZ_WRNV, FZ_PHIM, FZ_BIN, FZ_RR_RR, FZ_RR_PHIM, FZ_RR_BIN, FZ_PHIM_BIN, FZ_BIN_WR,
    FZ_JC, FZ_CMP_JC, FZ_ARR_R, FZ_ARR_W, FZ_RR_AR1, FZ_RR_AW1, FZ_BRIA, FZ_LANC, FZ_UNKNOWN = 0xFF };
enum { FI_OTHER = 0, FI_LINE, FI_RRNV, FI_WRNV, FI_PHIM, FI_BIN, FI_CMP, FI_PHPAC, FI_JPCC, FI_BRIA, FI_PHPAD, FI_LAND, FI_RAE, FI_WAE };

#define FZ_RD16(p)  ( (uint16_t)( ( (uint16_t)(p)[0] << UINT8_C(8) ) | (p)[1] ) )
#define FZ_RD32(p)  ( ( (uint32_t)(p)[0] << UINT8_C(24) ) | ( (uint32_t)(p)[1] << UINT8_C(16) ) | ( (uint32_t)(p)[2] << UINT8_C(8) ) | (p)[3] )

// what the instruction at q is (only the short forms the code generator uses for the hot cases); *plen = its length
static unsigned fz_probe( const uint8_t* c, uint32_t size, uint32_t q, uint32_t* plen ) {
    unsigned tag = FI_OTHER; uint32_t len = 0;
    if ( q < size ) {
        switch ( c[q] ) {
            case 0x89: tag = FI_LINE; len = 3U; break;
            case 0x99: tag = FI_LINE; len = 5U; break;
            case 0x83: case 0xC3: tag = FI_PHIM; len = 3U; break;
            case 0xD2: tag = FI_PHPAC; len = 5U; break;
            case 0x46: tag = FI_JPCC; len = 1U; break;
            case 0x94: tag = FI_BRIA; len = 5U; break;
            case 0x82: tag = FI_PHPAD; len = 3U; break;
            case 0x92: tag = FI_PHPAD; len = 5U; break;
            case 0x0A: tag = FI_LAND; len = 1U; break;
            case 0xA1:
                len = 4U;
                switch ( q + 1U < size ? c[ q + 1U ] : 0xFF ) {
                    case 0x00: tag = FI_RRNV; break;
                    case 0x08: tag = FI_WRNV; break;
                    case 0x04: case 0x05: tag = FI_RAE; break;
                    case 0x0C: case 0x0D: tag = FI_WAE; break;
                    default: len = 0; break;
                }
                break;
            case 0x20:
                len = 2U;
                switch ( q + 1U < size ? c[ q + 1U ] : 0xFF ) {
                    case 0x14: case 0x15: case 0x16: case 0x17: case 0x18: case 0x1A: case 0x1C: tag = FI_BIN; break;
                    case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25: tag = FI_CMP; break;
                    default: len = 0; break;
                }
                break;
            default:
                break;
        }
    }
    if ( len == 0 || q + len > size ) {
        *plen = 0;
        return FI_OTHER;
    }
    *plen = len;
    return tag;
}

static uint8_t fz_classify( const uint8_t* c, uint32_t size, uint32_t p ) {
    uint32_t l1 = 0, l2 = 0, l3 = 0;
    unsigned t1 = fz_probe( c, size, p, &l1 ), t2, t3;
    switch ( t1 ) {
        case FI_LINE: return FZ_LINE;
        case FI_RRNV:
            t2 = fz_probe( c, size, p + l1, &l2 );
            if ( t2 == FI_RRNV ) { return FZ_RR_RR; }
            if ( t2 == FI_PHIM ) {
                t3 = fz_probe( c, size, p + l1 + l2, &l3 );
                if ( c[ p + l1 ] == 0x83 && FZ_RD16( &c[ p + l1 + 1U ] ) == 1U ) {
                    if ( t3 == FI_RAE ) { return FZ_RR_AR1; }
                    if ( t3 == FI_WAE ) { return FZ_RR_AW1; }
                }
                return FZ_RR_PHIM;
            }
            if ( t2 == FI_BIN || t2 == FI_CMP ) { return FZ_RR_BIN; }
            return FZ_RRNV;
        case FI_WRNV: return FZ_WRNV;
        case FI_PHIM:
            t2 = fz_probe( c, size, p + l1, &l2 );
            if ( c[p] == 0x83 && ( FZ_RD16( &c[ p + 1U ] ) == 1U || FZ_RD16( &c[ p + 1U ] ) == 2U ) ) {
                if ( t2 == FI_RAE ) { return FZ_ARR_R; }
                if ( t2 == FI_WAE ) { return FZ_ARR_W; }
            }
            if ( t2 == FI_BIN || t2 == FI_CMP ) { return FZ_PHIM_BIN; }
            return FZ_PHIM;
        case FI_BIN: case FI_CMP:
            t2 = fz_probe( c, size, p + l1, &l2 );
            if ( t1 == FI_CMP && t2 == FI_PHPAC && fz_probe( c, size, p + l1 + l2, &l3 ) == FI_JPCC ) { return FZ_CMP_JC; }
            return t2 == FI_WRNV ? FZ_BIN_WR : FZ_BIN;
        case FI_PHPAC:
            return fz_probe( c, size, p + l1, &l2 ) == FI_JPCC ? FZ_JC : FZ_NONE;
        case FI_BRIA: return FZ_BRIA;
        case FI_PHPAD:
            return fz_probe( c, size, p + l1, &l2 ) == FI_LAND ? FZ_LANC : FZ_NONE;
        default:
            break;
    }
    return FZ_NONE;
}

// the binary operators of the fast path (numbers only); false: leave it to vm_binary_num() (errors, the rare operators)
static inline bool fz_bin( uint8_t op, double a, double b, double* r ) {
    switch ( op ) {
        case (uint8_t) INS_ADD:  *r = a + b; return true;
        case (uint8_t) INS_SUB:  *r = a - b; return true;
        case (uint8_t) INS_MUL:  *r = a * b; return true;
        case (uint8_t) INS_DIV:  if ( b == 0.0 ) { return false; } *r = a / b; return true;
        case (uint8_t) INS_AND:  *r = (double)( vm_to_int32( a ) & vm_to_int32( b ) ); return true;
        case (uint8_t) INS_OR:   *r = (double)( vm_to_int32( a ) | vm_to_int32( b ) ); return true;
        case (uint8_t) INS_XOR:  *r = (double)( vm_to_int32( a ) ^ vm_to_int32( b ) ); return true;
        case (uint8_t) INS_CNEQ: *r = a == b ? -1.0 : 0.0; return true;
        case (uint8_t) INS_CNNE: *r = a != b ? -1.0 : 0.0; return true;
        case (uint8_t) INS_CNGE: *r = a >= b ? -1.0 : 0.0; return true;
        case (uint8_t) INS_CNLE: *r = a <= b ? -1.0 : 0.0; return true;
        case (uint8_t) INS_CNGT: *r = a >  b ? -1.0 : 0.0; return true;
        case (uint8_t) INS_CNLT: *r = a <  b ? -1.0 : 0.0; return true;
        default: break;
    }
    return false;
}

// a 17 bit immediate of a short PHIM at p (sign extended)
static inline double fz_imm( const uint8_t* p ) {
    uint32_t v = FZ_RD16( &p[1] ) | ( p[0] & INSF_C ? UINT32_C(0x10000) : UINT32_C(0) );
    return (double)( v & UINT32_C(0x10000) ? (int32_t)( v | UINT32_C(0xFFFE0000) ) : (int32_t) v );
}

// a regular numeric variable's value, as the number it holds (false: not a plain numeric variable)
static inline var_t* fz_numvar( vm_t* vm, const uint8_t* p ) {
    var_t* v = vmem_var( vm->vmem, FZ_RD16( p ) );
    return v != 0 && v->type == VARTYPEV_FLOAT ? v : 0;
}

// the element of a one or two dimensional numeric / integer array; false: anything out of the ordinary
static inline bool fz_elem( const var_t* v, uint8_t basetype, unsigned n, double i0, double i1, size_t* pindex ) {
    if ( v == 0 || v->type != ( VARTYPEF_ARRAY | basetype ) || v->numdims != n || !( i0 > -2147483649.0 && i0 < 2147483648.0 ) ) {
        return false;
    }
    int64_t u0 = (int64_t)(int32_t) i0 - (int64_t) v->lbound[0];
    if ( u0 < 0 || u0 >= (int64_t) v->dims[0] ) {
        return false;
    }
    size_t index = (size_t) u0 * v->slice[0];
    if ( n == 2U ) {
        if ( !( i1 > -2147483649.0 && i1 < 2147483648.0 ) ) {
            return false;
        }
        int64_t u1 = (int64_t)(int32_t) i1 - (int64_t) v->lbound[1];
        if ( u1 < 0 || u1 >= (int64_t) v->dims[1] ) {
            return false;
        }
        index += (size_t) u1 * v->slice[1];
    }
    *pindex = index;
    return true;
}

// ( inx ... -- n ): reads the element, base = INS_RNAE / INS_RIAE low byte; false = leave it
static inline bool fz_aread( const var_t* v, uint8_t rop, unsigned n, double i0, double i1, double* out ) {
    uint8_t bt = rop == (uint8_t) INS_RIAE ? VARTYPEV_INT : VARTYPEV_FLOAT;
    size_t index = 0;
    if ( !fz_elem( v, bt, n, i0, i1, &index ) ) {
        return false;
    }
    *out = bt == VARTYPEV_INT ? (double) v->elems.ints[ index ] : v->elems.dbls[ index ];
    return true;
}

static inline bool fz_awrite( var_t* v, uint8_t wop, unsigned n, double i0, double i1, double val ) {
    uint8_t bt = wop == (uint8_t) INS_WIAE ? VARTYPEV_INT : VARTYPEV_FLOAT;
    size_t index = 0;
    if ( !fz_elem( v, bt, n, i0, i1, &index ) ) {
        return false;
    }
    if ( bt == VARTYPEV_INT ) {
        if ( !( val > -32769.0 && val < 32768.0 ) ) {
            return false;
        }
        v->elems.ints[ index ] = (int16_t) val;
    } else {
        v->elems.dbls[ index ] = val;
    }
    return true;
}

static bool vm_step( vm_t* vm );

// executes the fused instruction(s) of <kind> at vm->pc
static bool vm_fused( vm_t* vm, uint8_t kind ) {
    const uint8_t* c = vm->cgen->code;
    uint32_t pc = vm->pc;
    vmval_t* ds = vm->dstack;
    size_t sp = vm->dsp;
    for (;;) {
        switch ( kind ) {
            case FZ_LINE: {
                if ( vm->trace ) {
                    goto slow;
                }
                if ( c[pc] == 0x89 ) { vm->line = FZ_RD16( &c[ pc + 1U ] ); pc += 3U; }
                else                 { vm->line = FZ_RD32( &c[ pc + 1U ] ); pc += 5U; }
                vm->pc = pc;
                kind = vm->fuse[pc];
                if ( kind == FZ_UNKNOWN ) {
                    kind = vm->fuse[pc] = fz_classify( c, vm->cgen->codesize, pc );
                }
                if ( kind == FZ_NONE ) {
                    return true;
                }
                continue;
            }
            case FZ_RRNV: {
                var_t* v = fz_numvar( vm, &c[ pc + 2U ] );
                if ( v == 0 || sp >= vm->dmax ) { goto slow; }
                ds[sp].isstr = false; ds[sp].num = v->v.dbl; vm->dsp = sp + 1U;
                vm->pc = pc + 4U;
                return true;
            }
            case FZ_WRNV: {
                var_t* v = fz_numvar( vm, &c[ pc + 2U ] );
                if ( v == 0 || sp < 1U || ds[ sp - 1U ].isstr ) { goto slow; }
                v->v.dbl = ds[ sp - 1U ].num; vm->dsp = sp - 1U;
                vm->pc = pc + 4U;
                return true;
            }
            case FZ_PHIM:
                if ( sp >= vm->dmax ) { goto slow; }
                ds[sp].isstr = false; ds[sp].num = fz_imm( &c[pc] ); vm->dsp = sp + 1U;
                vm->pc = pc + 3U;
                return true;
            case FZ_BIN: {
                double r;
                if ( sp < 2U || ds[ sp - 1U ].isstr || ds[ sp - 2U ].isstr ||
                     !fz_bin( c[ pc + 1U ], ds[ sp - 2U ].num, ds[ sp - 1U ].num, &r ) ) { goto slow; }
                ds[ sp - 2U ].isstr = false; ds[ sp - 2U ].num = r; vm->dsp = sp - 1U;
                vm->pc = pc + 2U;
                return true;
            }
            case FZ_RR_RR: {
                var_t* a = fz_numvar( vm, &c[ pc + 2U ] );
                var_t* b = fz_numvar( vm, &c[ pc + 6U ] );
                if ( a == 0 || b == 0 || sp + 2U > vm->dmax ) { goto slow; }
                ds[sp].isstr = false; ds[sp].num = a->v.dbl; ds[ sp + 1U ].isstr = false; ds[ sp + 1U ].num = b->v.dbl;
                vm->dsp = sp + 2U;
                vm->pc = pc + 8U;
                return true;
            }
            case FZ_RR_PHIM: {
                var_t* a = fz_numvar( vm, &c[ pc + 2U ] );
                if ( a == 0 || sp + 2U > vm->dmax ) { goto slow; }
                ds[sp].isstr = false; ds[sp].num = a->v.dbl; ds[ sp + 1U ].isstr = false; ds[ sp + 1U ].num = fz_imm( &c[ pc + 4U ] );
                vm->dsp = sp + 2U;
                vm->pc = pc + 7U;
                return true;
            }
            case FZ_RR_BIN: {
                var_t* b = fz_numvar( vm, &c[ pc + 2U ] );
                double r;
                if ( b == 0 || sp < 1U || ds[ sp - 1U ].isstr || !fz_bin( c[ pc + 5U ], ds[ sp - 1U ].num, b->v.dbl, &r ) ) { goto slow; }
                ds[ sp - 1U ].num = r;
                vm->pc = pc + 6U;
                return true;
            }
            case FZ_PHIM_BIN: {
                double r;
                if ( sp < 1U || ds[ sp - 1U ].isstr || !fz_bin( c[ pc + 4U ], ds[ sp - 1U ].num, fz_imm( &c[pc] ), &r ) ) { goto slow; }
                ds[ sp - 1U ].num = r;
                vm->pc = pc + 5U;
                return true;
            }
            case FZ_BIN_WR: {
                var_t* v = fz_numvar( vm, &c[ pc + 4U ] );
                double r;
                if ( v == 0 || sp < 2U || ds[ sp - 1U ].isstr || ds[ sp - 2U ].isstr ||
                     !fz_bin( c[ pc + 1U ], ds[ sp - 2U ].num, ds[ sp - 1U ].num, &r ) ) { goto slow; }
                v->v.dbl = r; vm->dsp = sp - 2U;
                vm->pc = pc + 6U;
                return true;
            }
            case FZ_JC: {      // PHPA.C a ; JPCC
                uint32_t target = FZ_RD32( &c[ pc + 1U ] );
                if ( sp < 1U || ds[ sp - 1U ].isstr || target > vm->cgen->codesize ) { goto slow; }
                vm->dsp = sp - 1U;
                vm->pc = vm_to_int32( ds[ sp - 1U ].num ) != 0 ? target : pc + 6U;
                return true;
            }
            case FZ_CMP_JC: {  // CMPxx ; PHPA.C a ; JPCC
                uint32_t target = FZ_RD32( &c[ pc + 3U ] );
                double r;
                if ( sp < 2U || ds[ sp - 1U ].isstr || ds[ sp - 2U ].isstr || target > vm->cgen->codesize ||
                     !fz_bin( c[ pc + 1U ], ds[ sp - 2U ].num, ds[ sp - 1U ].num, &r ) ) { goto slow; }
                vm->dsp = sp - 2U;
                vm->pc = r != 0.0 ? target : pc + 8U;
                return true;
            }
            case FZ_ARR_R: {   // PHIM n ; RNAE / RIAE v
                unsigned n = FZ_RD16( &c[ pc + 1U ] );
                double r;
                if ( sp < n || ds[ sp - 1U ].isstr || ( n == 2U && ds[ sp - 2U ].isstr ) ||
                     !fz_aread( vmem_var( vm->vmem, FZ_RD16( &c[ pc + 5U ] ) ), c[ pc + 4U ], n,
                                ds[ sp - n ].num, ds[ sp - 1U ].num, &r ) ) { goto slow; }
                ds[ sp - n ].isstr = false; ds[ sp - n ].num = r; vm->dsp = sp - n + 1U;
                vm->pc = pc + 7U;
                return true;
            }
            case FZ_ARR_W: {   // PHIM n ; WNAE / WIAE v
                unsigned n = FZ_RD16( &c[ pc + 1U ] );
                if ( sp < n + 1U || ds[ sp - 1U ].isstr || ( n == 2U && ds[ sp - 2U ].isstr ) || ds[ sp - n - 1U ].isstr ||
                     !fz_awrite( vmem_var( vm->vmem, FZ_RD16( &c[ pc + 5U ] ) ), c[ pc + 4U ], n,
                                 ds[ sp - n ].num, ds[ sp - 1U ].num, ds[ sp - n - 1U ].num ) ) { goto slow; }
                vm->dsp = sp - n - 1U;
                vm->pc = pc + 7U;
                return true;
            }
            case FZ_RR_AR1: {  // RRNV i ; PHIM 1 ; RNAE / RIAE v
                var_t* iv = fz_numvar( vm, &c[ pc + 2U ] );
                double r;
                if ( iv == 0 || sp >= vm->dmax ||
                     !fz_aread( vmem_var( vm->vmem, FZ_RD16( &c[ pc + 9U ] ) ), c[ pc + 8U ], 1U, iv->v.dbl, 0.0, &r ) ) { goto slow; }
                ds[sp].isstr = false; ds[sp].num = r; vm->dsp = sp + 1U;
                vm->pc = pc + 11U;
                return true;
            }
            case FZ_RR_AW1: {  // value ; RRNV i ; PHIM 1 ; WNAE / WIAE v
                var_t* iv = fz_numvar( vm, &c[ pc + 2U ] );
                if ( iv == 0 || sp < 1U || ds[ sp - 1U ].isstr ||
                     !fz_awrite( vmem_var( vm->vmem, FZ_RD16( &c[ pc + 9U ] ) ), c[ pc + 8U ], 1U, iv->v.dbl, 0.0, ds[ sp - 1U ].num ) ) { goto slow; }
                vm->dsp = sp - 1U;
                vm->pc = pc + 11U;
                return true;
            }
            case FZ_BRIA: {
                uint32_t target = FZ_RD32( &c[ pc + 1U ] );
                if ( target > vm->cgen->codesize ) { goto slow; }
                vm->pc = target;
                return true;
            }
            case FZ_LANC: {    // PHPA.D a ; LAN.D
                uint32_t a, n;
                if ( c[pc] == 0x82 ) { a = FZ_RD16( &c[ pc + 1U ] ); n = 3U; } else { a = FZ_RD32( &c[ pc + 1U ] ); n = 5U; }
                if ( sp >= vm->dmax || (uint64_t) a + 8U > vm->cgen->datasize ) { goto slow; }
                ds[sp].isstr = false; ds[sp].num = vm_extract_float( &vm->cgen->data[a] ); vm->dsp = sp + 1U;
                vm->pc = pc + n + 1U;
                return true;
            }
            default:
                break;
        }
        break;
    }
slow:
    vm->pc = pc;
    return vm_step( vm );
}

// vm_resume() calls this: is fusing on, and the table ready (everything "not looked at yet")?
static bool vm_fuse_prepare( vm_t* vm, bool singlestep ) {
    vm->fusing = false;
    if ( singlestep || vm->nbreakpoints != 0 || vm->maxsteps != 0 || getenv( "E1999_NOFUSE" ) != 0 ) {
        return false;
    }
    uint32_t need = vm->cgen->codesize + 1U;
    if ( vm->fusesize < need ) {
        free( vm->fuse );
        vm->fuse = (uint8_t*) malloc( need );
        vm->fusesize = 0;
        if ( vm->fuse == 0 ) {
            return false;
        }
        vm->fusesize = need;
    }
    memset( vm->fuse, FZ_UNKNOWN, need );
    vm->fuse[ need - 1U ] = FZ_NONE;
    vm->fusing = true;
    return true;
}

static bool vm_step( vm_t* vm ) {
    const codegen_t* cgen = vm->cgen;
    uint32_t pc = vm->pc;
    const uint32_t inspc = pc;
    vm->steppc = pc;
    // fetch and decode
    uint8_t ins = cgen->code[ pc++ ];
    uint8_t ext = 0; uint32_t param = 0;
    bool wide = ( ins & INSF_P ) != 0 && ( ins & INSF_W ) != 0;
    uint32_t need = ( ( ins & INSF_E ) ? 1U : 0U ) + ( ( ins & INSF_P ) ? ( wide ? 4U : 2U ) : 0U );
    if ( need > cgen->codesize - pc ) {
        return vm_error( vm, "Truncated instruction" );
    }
    if ( ins & INSF_E ) {
        ext = cgen->code[ pc++ ];
    }
    if ( wide ) {
        param = ( ( (uint32_t) cgen->code[ pc ] ) << UINT8_C(24) ) | ( ( (uint32_t) cgen->code[ pc + 1U ] ) << UINT8_C(16) ) |
            ( ( (uint32_t) cgen->code[ pc + 2U ] ) << UINT8_C(8) ) | cgen->code[ pc + 3U ];
        pc += 4U;
    } else if ( ins & INSF_P ) {
        param = (uint32_t)( ( ( (uint16_t) cgen->code[ pc ] ) << UINT8_C(8) ) | cgen->code[ pc + 1U ] );
        pc += 2U;
    }
    vm->pc = pc;    // address of the following instruction
    bool hasp = ( ins & INSF_P ) != 0, code = ( ins & INSF_C ) != 0;
    uint16_t opcode = ins & INSM_I;
    if ( ins & INSF_E ) {
        opcode = (uint16_t)( ( opcode << UINT8_C(8) ) | ext );
    }
    // immediate: 17 bit, the C bit is the uppermost bit; or the whole 32 bit parameter of a wide instruction
    uint32_t imm17 = wide ? param : ( param | ( code ? UINT32_C(0x10000) : UINT32_C(0) ) );
    int32_t  simm17 = wide ? (int32_t) param :
        ( imm17 & UINT32_C(0x10000) ? (int32_t)( imm17 | UINT32_C(0xFFFE0000) ) : (int32_t) imm17 );
    double num; const uint8_t* mem; uint32_t avail; uint32_t addr = 0; char* str;
    // only these take a parameter above 16 bits (the others have variable numbers, counts, ...)
    if ( param > UINT16_MAX && opcode != INS_PHPA && opcode != INS_PHIM && opcode != INS_BRIA && opcode != INS_BRIR &&
         opcode != INS_LINE && opcode != INS_RSTR && opcode != INS_INPL ) {
        return vm_error( vm, "Parameter out of range" );
    }
    const uint16_t param16 = (uint16_t) param;

    switch ( opcode ) {
        case INS_BRK:
            if ( !vm->debug ) {
                return vm_error( vm, "Breakpoint" );
            }
            vm->brkhit = true;
            return true;
        case INS_NOP:
            return true;
        case INS_PHPA:
            if ( !hasp ) {
                return vm_error( vm, "Parameter missing" );
            }
            return code ? vm_rpush( vm, param ) : vm_dpush_num( vm, (double) param );
        case INS_PHIM:
            return vm_dpush_num( vm, (double) simm17 );
        case INS_BRIA:
            return vm_branch_to( vm, imm17 );
        case INS_BRIR: {
            int64_t target = (int64_t) pc + simm17;
            if ( target < 0 || target > (int64_t) cgen->codesize ) {
                return vm_error( vm, "Branch out of range" );
            }
            return vm_branch_to( vm, (uint32_t) target );
        }
        case INS_JPCC:
            if ( !vm_dpop_num( vm, &num ) || !vm_rpop( vm, &addr ) ) {
                return false;
            }
            return vm_to_int32( num ) != 0 ? vm_branch_to( vm, addr ) : true;
        case INS_JUMP:
            return vm_rpop( vm, &addr ) && vm_branch_to( vm, addr );
        case INS_DROP: {
            size_t cnt = hasp ? param : 1U;
            size_t* sp = code ? &vm->rsp : &vm->dsp;
            if ( cnt > *sp ) {
                return vm_error( vm, code ? "Return stack underflow" : "Data stack underflow" );
            }
            if ( !code ) {
                while ( cnt-- ) {   // strings are freed, numbers just dropped
                    vmval_t* item = &vm->dstack[ --vm->dsp ];
                    if ( item->isstr ) {
                        free( item->str );
                    }
                }
                return true;
            }
            *sp -= cnt;
            return true;
        }
        case INS_LINE:
            vm->line = param;
            if ( vm->trace ) {
                char tr[24];
                snprintf( tr, sizeof(tr), "[%u]", (unsigned) param );
                vm_out( vm, tr );
            }
            return true;
        case INS_LAN:
            return vm_pop_address( vm, code, 8U, &mem, &avail ) && vm_dpush_num( vm, vm_extract_float( mem ) );
        case INS_LIAN:
            return vm_pop_address( vm, code, 2U, &mem, &avail ) &&
                vm_dpush_num( vm, (double)(int16_t)( ( ( (uint16_t) mem[0] ) << UINT8_C(8) ) | mem[1] ) );
        case INS_LUAN:
            return vm_pop_address( vm, code, 2U, &mem, &avail ) &&
                vm_dpush_num( vm, (double)(uint16_t)( ( ( (uint16_t) mem[0] ) << UINT8_C(8) ) | mem[1] ) );
        case INS_LAS: {
            if ( !vm_pop_address( vm, code, 1U, &mem, &avail ) ) {
                return false;
            }
            const uint8_t* end = memchr( mem, '\0', avail );
            if ( end == 0 ) {
                return vm_error( vm, "Unterminated string" );
            }
            char* s = vm_new_string( vm, (const char*) mem, (size_t)( end - mem ) );
            return s && vm_push_string( vm, s );
        }
        case INS_FRES: {
            size_t slen = 0;
            if ( !vm_dpop_bstr( vm, &str, &slen ) ) {
                return false;
            }
            free( str );
            return true;
        }
        case INS_NEG:
            return vm_dpop_num( vm, &num ) && vm_dpush_num( vm, -num );
        case INS_NOT:
            return vm_dpop_num( vm, &num ) && vm_dpush_num( vm, (double)( ~vm_to_int32( num ) ) );
        case INS_LSH: case INS_RSH: case INS_ADD: case INS_SUB: case INS_MUL: case INS_DIV: case INS_AND: case INS_NAND:
        case INS_OR: case INS_NOR: case INS_XOR: case INS_XNOR: case INS_POW: case INS_CNEQ: case INS_CNNE:
        case INS_CNGE: case INS_CNLE: case INS_CNGT: case INS_CNLT: case INS_IDIV: case INS_MOD:
        case INS_URSH: case INS_IMP: case INS_NIMP:
            return vm_binary_num( vm, opcode );
        case INS_CON: case INS_CSEQ: case INS_CSNE: case INS_CSGE: case INS_CSLE: case INS_CSGT: case INS_CSLT:
            return vm_binary_str( vm, opcode );
        case INS_RRNV: return vm_read_var( vm, param16, VARTYPEV_FLOAT );
        case INS_RRIV: return vm_read_var( vm, param16, VARTYPEV_INT );
        case INS_RRSV: return vm_read_var( vm, param16, VARTYPEV_STR );
        case INS_RRLV: return vm_read_var( vm, param16, VARTYPEV_LABEL );
        case INS_RNAE: return vm_read_elem( vm, param16, VARTYPEV_FLOAT );
        case INS_RIAE: return vm_read_elem( vm, param16, VARTYPEV_INT );
        case INS_RSAE: return vm_read_elem( vm, param16, VARTYPEV_STR );
        case INS_WNAE: return vm_write_elem( vm, param16, VARTYPEV_FLOAT );
        case INS_WIAE: return vm_write_elem( vm, param16, VARTYPEV_INT );
        case INS_WSAE: return vm_write_elem( vm, param16, VARTYPEV_STR );
        case INS_TI: case INS_INKY: case INS_FRE: case INS_STRS: case INS_CHRS: case INS_ASC: case INS_LEN: case INS_VAL:
        case INS_EXST: case INS_PLNG: case INS_RMN: case INS_EOFN: case INS_LOFN: case INS_LOCN: case INS_INPD: case INS_ADRS: case INS_ERL: case INS_ERRN: case INS_ERRR: case INS_ERRS: case INS_ARGC: case INS_ARGS: case INS_ENVS: case INS_KEYD:
        case INS_BINS: case INS_QUAS: case INS_OCTS: case INS_HEXS: case INS_DECS:
        case INS_LFTS: case INS_RGTS: case INS_MIDS:
            return vm_system_function( vm, opcode );
        case INS_INSS: return vm_instrument_string( vm );
        case INS_SHEX: return vm_shell_execute( vm );
        case INS_SAVE: return vm_save_program( vm, param16 );
        case INS_LOAD: return vm_load_program( vm );
        case INS_RUNP: return vm_run_program( vm );
        case INS_LIST: return vm_list_program( vm );
        case INS_NEW: return vm_new_program( vm );
        case INS_MON: return vm_monitor_request( vm );
        case INS_SND: return vm_sound( vm, param16 );
        case INS_WAIT: return vm_wait( vm, inspc );
        case INS_FRAM: return vm_frame( vm, inspc );
        case INS_HLT: vm->pc = vm->cgen->codesize; return true;
        case INS_FMTS: return vm_format_function( vm, param16 );
        case INS_CLPG: return vm_clipboard_get( vm );
        case INS_CLPS: return vm_clipboard_set( vm );
        case INS_TOOL: return vm_run_tool( vm, param16 != 0 );
        case INS_PUSG: return param16 == 0 ? vm_using_begin( vm ) : vm_using_end( vm );
        case INS_OPEN: return vm_open_channel( vm, param16 != 0 );
        case INS_CLOS: return vm_close_channel( vm );
        case INS_INPW: return vm_input_whole( vm );
        case INS_ADDR: return vm_set_address( vm, param16 != 0 );
        case INS_FOP: return vm_file_operation( vm, param16 );
        case INS_ERRT: return vm_set_errtrap( vm, param16 );
        case INS_PACK: return vm_pack( vm, param16 );
        case INS_MATH: return vm_math( vm, param16 );
        case INS_MTH2: return vm_math2( vm, param16 );
        case INS_JOYQ: return vm_joy_query( vm );
        case INS_JOYS: return vm_joy_text( vm );
        case INS_KEYS: return vm_key_event_text( vm );
        case INS_LIBS: return vm_list_libraries( vm );
        case INS_JOYD: return vm_joy_deadzone( vm );
        case INS_STRN: return vm_string_n( vm, param16 );
        case INS_INSR: return vm_instr( vm, param16 );
        case INS_REX: return vm_rex( vm, param16 );
        case INS_STRX: return vm_strx( vm, param16 );
        case INS_RAND: return vm_randomize( vm, param16 != 0 );
        case INS_ANGM:
            if ( param16 < 1 || param16 > 3 ) {
                return vm_error( vm, "Internal error (bad angle unit)" );
            }
            vm->angmode = (int) param16;
            return true;
        case INS_DTIM: return vm_date_time( vm, param16 );
        case INS_LOCL: return vm_local( vm, param16 );
        case INS_RSM: return vm_resume_error( vm, param16 );
        case INS_STOP: return vm_stop_program( vm );
        case INS_CONT: return vm_continue_program( vm );
        case INS_TRON: vm->trace = param16 != 0; return true;
        case INS_BRKM:
            vm->escbreak = param16 != 0;
            if ( vm->breakesc != 0 ) {
                vm->breakesc( vm, vm->userdata, vm->escbreak );
            }
            return true;
        case INS_AUTO: return vm_auto_request( vm );
        case INS_PEEK: return vm_peek( vm );
        case INS_PEKS: return vm_peek_string( vm );
        case INS_POKE: return vm_poke( vm );
        case INS_ACNT: case INS_AFLT: return vm_array_flat( vm, opcode, param16 );
        case INS_FILX: return vm_filx( vm, param16 );
        case INS_ABND: case INS_ALBD: case INS_ABAS: case INS_SORT: return vm_array_bound_sort( vm, opcode, param16 );
        case INS_RDIM: return vm_redim( vm, param16 );
        case INS_GFXC: return vm_gfx_command( vm, param16 );
        case INS_GFXQ: return vm_gfx_query( vm, param16 );
        case INS_DSGN: return vm_design_start( vm, param16 );
        case INS_DROW: return vm_design_row( vm );
        case INS_COLT: return vm_set_collision( vm, param16 );
        case INS_UNPK: return vm_unpack( vm, param16 );
        case INS_FLD: return vm_field( vm, param16 );
        case INS_LRS: return vm_lset( vm, param16 );
        case INS_REC: return vm_record( vm, param16 != 0 );
        case INS_TMR: return vm_set_timer( vm, param16 );
        case INS_TMRO: return vm_clear_timers( vm, param16 );
        case INS_MRG: return vm_merge_program( vm, param16 != 0 );
        case INS_CHN: return vm_chain_program( vm, param16 != 0 );
        case INS_FILS: return vm_list_files( vm );
        case INS_BLD: return vm_build_program( vm, param16 );
        case INS_BYE: return vm_quit_request( vm );
        case INS_EDIT: return vm_edit_request( vm );
        case INS_DELE: return vm_edit_program( vm, false );
        case INS_RENM: return vm_edit_program( vm, true );
        case INS_CLR:
            if ( hasp ) {       // CLEAR a, b$, c(): one variable
                return vmem_clear_var( vm->vmem, param16 ) || vm_error( vm, "Illegal argument" );
            }
            vmem_clear_vars( vm->vmem );
            return true;
        case INS_SLFT: case INS_SRGT: case INS_SMID:
            return vm_set_substring( vm, opcode, param16 );
        case INS_ERAS:
            return vmem_erase_array( vm->vmem, param16 ) || vm_error( vm, "Not an array" );
        case INS_RDNM: return vm_read_data( vm, false );
        case INS_RDST: return vm_read_data( vm, true );
        case INS_RSTR: {
            uint32_t first = DATAOFFS_NONE;
            uint32_t* ppos = vm_datapos_ref( vm, &first );
            *ppos = hasp ? param : first;
            return true;
        }
        case INS_CALF: return vm_call_function( vm, param16, pc );
        case INS_RETF: return vm_return_function( vm );
        case INS_RTRP: return vm_return_proc( vm );
        case INS_WRNV: return vm_write_var( vm, param16, VARTYPEV_FLOAT );
        case INS_WRIV: return vm_write_var( vm, param16, VARTYPEV_INT );
        case INS_WRSV: return vm_write_var( vm, param16, VARTYPEV_STR );
        case INS_INPL: return vm_input_line( vm, param, inspc );
        case INS_INPN: return vm_input_field( vm, false );
        case INS_INPS: return vm_input_field( vm, true );
        case INS_INPE: return vm_input_end( vm );
        case INS_GETK: return vm_get_key( vm );
        case INS_PCHN:
            if ( !vm_dpop_num( vm, &num ) ) {
                return false;
            }
            vm->channel = (int) vm_to_int32( num );
            return true;
        case INS_PNUM: {
            char buf[40];
            if ( !vm_dpop_num( vm, &num ) ) {
                return false;
            }
            if ( hasp && ( param16 & PRTARG_USING ) != 0 ) {
                return vm_using_item( vm, false, num, 0, 0, hasp, param16 );
            }
            vm_format_number( num, buf );
            vm_out( vm, buf );
            return vm_print_sep( vm, hasp, param16 );
        }
        case INS_PSTR: {
            size_t slen = 0;
            if ( !vm_dpop_bstr( vm, &str, &slen ) ) {
                return false;
            }
            if ( hasp && ( param16 & PRTARG_USING ) != 0 ) {
                bool okk = vm_using_item( vm, true, 0.0, str, slen, hasp, param16 );
                free( str );
                return okk;
            }
            if ( hasp && ( param16 & PRTARG_WRITE ) != 0 ) {
                vm_out( vm, "\"" );
                vm_out_bytes( vm, str, slen );
                vm_out( vm, "\"" );
            } else {
                vm_out_bytes( vm, str, slen );
            }
            free( str );
            return vm_print_sep( vm, hasp, param16 );
        }
        default:
            break;
    }
    char buf[64];
    snprintf( buf, sizeof(buf), "Instruction %03X not implemented", (unsigned) opcode );
    return vm_error( vm, buf );
}

bool vm_run( vm_t* vm ) {
    vm_reset_data( vm );                    // like RESTORE: a program starts with the first DATA item (of every module)
    return vm_run_at( vm, UINT32_C(0) );
}

// RSM: RESUME (kind 0), RESUME NEXT (1), RESUME target (2, the address is on the return stack)
static bool vm_resume_error( vm_t* vm, uint16_t kind ) {
    uint32_t dest = 0;
    if ( kind == 2 && !vm_rpop( vm, &dest ) ) {
        return false;
    }
    if ( vm->resumestate == 0 ) {
        return vm_error( vm, "RESUME without error" );
    }
    if ( vm->resumestate == 2 && kind != 2 ) {
        // the call was unwound by the trap: only a jump to a place outside of it is possible
        return vm_error( vm, "Cannot RESUME (the error was in a PROC or FUNC)" );
    }
    vm->resumestate = 0;
    if ( vm->errgosub ) {
        vm->rsp = vm->errrsp;           // the handler's return address goes
        vm->errinhandler = false;
    } else {
        vm->errset = true;              // the handler is over: the trap is armed again
    }
    if ( kind < 2 ) {
        dest = kind == 0 ? vm->resumestart : vm->resumeend;
        vm->line = vm->errlastline != 0 ? vm->errlastline : LINENO_NONE;
    } else if ( vm->irqdepth > 0 ) {
        // RESUME label goes to the main program: the handlers (AFTER / EVERY / ON UI / ON KEY ...) that were running when the error was
        // trapped are left, with their return addresses (else the slot stays "busy" for good and no further event ever reaches a handler)
        vm->rsp = vm->irq[0].rsp;
        vm->line = vm->irq[0].line;
        vm->irqdepth = 0;
    }
    return vm_branch_to( vm, dest );
}

// ERRT: ON ERROR GOSUB (1) / GOTO (2) with the handler's address on the return stack, or OFF (0)
static bool vm_set_errtrap( vm_t* vm, uint16_t param ) {
    if ( param == 0 ) {
        vm->errset = false;
        return true;
    }
    uint32_t target = 0;
    if ( !vm_rpop( vm, &target ) ) {
        return false;
    }
    vm->errset = true;
    vm->errgosub = param == 1;
    vm->errtarget = target;
    vm->errinhandler = false;
    return true;
}

// the first code address of the line after the current one (the end of the code if there is none)
static uint32_t vm_next_line_addr( const vm_t* vm ) {
    const codegen_t* cg = vm->cgen;
    if ( vm->line != LINENO_NONE ) {
        for ( size_t i=0; i < cg->numlineaddrs; ++i ) {
            if ( cg->lineaddrs[i].lineno > (uint32_t) vm->line ) {
                return cg->lineaddrs[i].addr;
            }
        }
    }
    return cg->codesize;
}

// an error was caught by vm_error(): forget what the failing statement left, set ERR$ / ERL and enter the handler
static bool vm_trap_error( vm_t* vm ) {
    vm->errcaught = false;
    // where RESUME may go: the statement that failed (not possible inside a PROC / FUNC call, whose frame is unwound below)
    vm->resumestate = vm->nctx != 0 ? 2 : cgen_find_stmt( vm->cgen, vm->errpc, &vm->resumestart, &vm->resumeend ) ? 1 : 2;
    memcpy( vm->errlast, vm->errtext, sizeof(vm->errlast) );
    vm->errlastline = vm->errtextline;
    while ( vm->dsp ) {
        vmval_t* v = &vm->dstack[ --vm->dsp ];
        if ( v->isstr ) {
            free( v->str );
        }
    }
    if ( vm->nctx ) {       // the error happened inside a function: give the parameter variables back
        size_t rsp = vm->ctxs[0].rsp;
        while ( vm->nctx ) {
            vm_context_t* ctx = &vm->ctxs[ --vm->nctx ];
            for ( size_t i = ctx->numsaved; i > 0; --i ) {
                vm_savedvar_t* sv = &ctx->saved[ i - 1U ];
                if ( sv->isarray ) {
                    vmem_array_restore( vm->vmem, sv->varoffs, &sv->arr );
                } else {
                    vm_set_value( vm, sv->varoffs, sv->vartype, 0, 0, sv->value );
                }
            }
            ctx->numsaved = 0;
        }
        vm->rsp = rsp;
    }
    vm->errinhandler = true;        // an error in the handler's first instruction is an ordinary error
    if ( vm->errgosub ) {
        vm->errrsp = vm->rsp;
        if ( !vm_rpush( vm, vm_next_line_addr( vm ) ) ) {
            return false;
        }
    } else {
        vm->errset = false;         // GOTO: the trap is off until ON ERROR is executed again
        vm->errinhandler = false;
    }
    return vm_branch_to( vm, vm->errtarget );
}

bool vm_begin( vm_t* vm, uint32_t start ) {
    if ( !vm->escbreak ) {                  // every run starts with BREAK ON
        vm->escbreak = true;
        if ( vm->breakesc != 0 ) {
            vm->breakesc( vm, vm->userdata, true );
        }
    }
    vm_clear_stacks( vm );
    vm_clear_request( vm );
    memset( vm->timers, 0, sizeof(vm->timers) );        // timers end with the run: their handlers are in this program's code
    vm->numtimers = 0;
    vm->irqdepth = 0;
    vm->irqsafe = false;
    vm->irqpending = false;
    vm->colpending = false;
    vm->mousepending = false;
    vm->joypending = false;
    vm->keypending = false;
    vm->uipending = false;
    vm->sprpending = false;
    keystate_event_clear();                             // (events of the run before are forgotten)
    vm->design.active = false;
    vm->errset = vm->errgosub = vm->errinhandler = vm->errcaught = false;      // the error handler ends with the run, too
    vm->resumestate = 0;
    vm->errlast[0] = '\0';
    vm->errlastline = 0;
    vm->pc = start;
    vm->line = LINENO_NONE;
    vm->column = 0;
    vm->stopreason = VMSTOP_NONE;
    vm->brkhit = false;
    vm->suspended = true;
    return true;
}

static bool vm_at_breakpoint( const vm_t* vm ) {
    for ( size_t i=0; i < vm->nbreakpoints; ++i ) {
        if ( vm->breakpoints[i] == vm->pc ) {
            return true;
        }
    }
    return false;
}

bool vm_resume( vm_t* vm, bool singlestep ) {
    uint64_t steps = UINT64_C(0);
    vm->stopreason = VMSTOP_NONE;
    vm->brkhit = false;
    vm->suspended = false;
    const bool fz = vm_fuse_prepare( vm, singlestep );
    while ( vm->pc < vm->cgen->codesize ) {
        if ( steps > 0 && vm_at_breakpoint( vm ) ) {
            vm->stopreason = VMSTOP_BREAKPOINT;
            vm->suspended = true;
            return true;
        }
        ++steps;
        if ( vm->maxsteps && steps > vm->maxsteps ) {
            return vm_error( vm, "Step limit exceeded" );
        }
        if ( vm->interrupt && steps % VM_INTERRUPT_STEPS == 0 && vm_interrupted( vm ) ) {
            vm_save_stop( vm, vm->pc );
            return vm_error( vm, "Break" );
        }
        if ( vm->errinhandler && vm->rsp <= vm->errrsp ) {
            vm->errinhandler = false;       // the GOSUB handler has returned: the trap is on again
        }
        if ( vm->numtimers > 0 && !vm_irq_poll( vm, steps ) ) {
            if ( vm->errcaught && vm_trap_error( vm ) ) {
                continue;
            }
            return false;
        }
        uint8_t fk = FZ_NONE;
        if ( fz ) {
            fk = vm->fuse[ vm->pc ];
            if ( fk == FZ_UNKNOWN ) {
                fk = vm->fuse[ vm->pc ] = fz_classify( vm->cgen->code, vm->cgen->codesize, vm->pc );
            }
        }
        bool stepok = fk != FZ_NONE ? vm_fused( vm, fk ) : vm_step( vm );
        if ( stepok && vm->iofail != 0 ) {
            const char* text = vm->iofail;
            vm->iofail = 0;
            stepok = vm_error( vm, text );
        }
        if ( vm->errcaught ) {
            if ( !vm_trap_error( vm ) ) {
                return false;
            }
            continue;
        }
        if ( !stepok ) {
            return false;
        }
        if ( vm->brkhit ) {
            vm->brkhit = false;
            vm->stopreason = VMSTOP_BRK;
            vm->suspended = true;
            return true;
        }
        if ( singlestep && vm->pc < vm->cgen->codesize ) {
            vm->stopreason = VMSTOP_STEP;
            vm->suspended = true;
            return true;
        }
    }
    return true;
}

bool vm_run_at( vm_t* vm, uint32_t start ) {
    vm_begin( vm, start );
    return vm_resume( vm, false );
}
