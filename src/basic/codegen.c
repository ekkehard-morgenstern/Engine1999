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

#include "codegen.h"
#include "instset.h"
#include "basdebug.h"

void init_codegen( codegen_t* cgen ) {
    cgen->report   = 0;
    cgen->halt     = 0;
    cgen->userdata = 0;
    cgen->code     = cgen->data = 0;
    cgen->codesize = UINT32_C(0);
    cgen->datasize = UINT32_C(0);
    cgen->codecap  = cgen->datacap = 0;
    cgen->persistent = 0;
    cgen->endaddr = CODEOFFS_NONE;
    cgen->progsize = 0;
    cgen->consts   = 0; cgen->numconsts = cgen->maxconsts = 0;
    cgen->lineaddrs = 0; cgen->numlineaddrs = cgen->maxlineaddrs = 0;
    cgen->fixups    = 0; cgen->numfixups    = cgen->maxfixups    = 0;
    cgen->stmts     = 0; cgen->numstmts     = cgen->maxstmts     = 0;
    cgen->loops     = 0; cgen->numloops     = cgen->maxloops     = 0;
    cgen->loopjumps = 0; cgen->numloopjumps = cgen->maxloopjumps = 0;
    cgen->loopbase  = 0;
    cgen->inproc    = false;
    cgen->scratch   = 0; cgen->numscratch   = cgen->maxscratch   = 0;
    cgen->forserial = cgen->progserial = 0;
    cgen->datafirst = cgen->datalast = DATAOFFS_NONE;
    cgen->dataoffs  = 0; cgen->numdataitems = cgen->maxdataitems = 0;
    cgen->restorefix = 0; cgen->numrestorefix = cgen->maxrestorefix = 0;
    cgen->labeldata = 0; cgen->numlabeldata = cgen->maxlabeldata = 0;
    cgen->modules = 0; cgen->nummodules = cgen->maxmodules = 0;
    cgen->publabels = 0; cgen->numpublabels = cgen->maxpublabels = 0;
    cgen->mainstart = 0;
    cgen->initjump = cgen->initnext = CODEOFFS_NONE;
    cgen->keepstmts = false;
    cgen->libprefix = 0;
    cgen->libincode = false;
}

static void cgen_free_modules( codegen_t* cgen ) {
    for ( size_t i=0; i < cgen->nummodules; ++i ) {
        free( cgen->modules[i].name );
        free( cgen->modules[i].prefix );
    }
    free( cgen->modules );
    free( cgen->publabels );
    cgen->publabels = 0;
    cgen->numpublabels = cgen->maxpublabels = 0;
    cgen->modules = 0;
    cgen->nummodules = cgen->maxmodules = 0;
    cgen->mainstart = 0;
    cgen->initjump = cgen->initnext = CODEOFFS_NONE;
    cgen->keepstmts = false;
    cgen->libprefix = 0;
}

bool cgen_module_begin( codegen_t* cgen, const char* name, const char* prefix ) {
    if ( cgen->nummodules == cgen->maxmodules ) {
        size_t cap = cgen->maxmodules ? cgen->maxmodules * 2U : 8U;
        cgen_module_t* p = (cgen_module_t*) realloc( cgen->modules, cap * sizeof(cgen_module_t) );
        if ( p == 0 ) {
            return false;
        }
        memset( p + cgen->maxmodules, 0, ( cap - cgen->maxmodules ) * sizeof(cgen_module_t) );
        cgen->modules = p;
        cgen->maxmodules = cap;
    }
    cgen_module_t* m = &cgen->modules[ cgen->nummodules ];
    memset( m, 0, sizeof(*m) );
    m->name = strdup( name );
    m->prefix = strdup( prefix );
    if ( m->name == 0 || m->prefix == 0 ) {
        free( m->name );
        free( m->prefix );
        m->name = m->prefix = 0;
        return false;
    }
    m->codestart = cgen->codesize;
    m->codeend = cgen->codesize;
    m->datafirst = m->datalast = DATAOFFS_NONE;
    ++cgen->nummodules;
    cgen->datafirst = cgen->datalast = DATAOFFS_NONE;       // a chain of its own
    cgen->keepstmts = cgen->nummodules > 1U;
    cgen->libincode = false;
    cgen->libprefix = m->prefix;
    return true;
}

void cgen_module_end( codegen_t* cgen ) {
    cgen_module_t* m = &cgen->modules[ cgen->nummodules - 1U ];
    m->codeend = cgen->codesize;
    m->datafirst = cgen->datafirst;
    m->datalast = cgen->datalast;
    // its labels stay known to the modules after it (RESTORE label of labelled DATA); a label with no DATA item behind it in this library has none
    for ( size_t i=0; i < cgen->numlabeldata; ++i ) {
        if ( !cgen_grow( (void**) &cgen->publabels, &cgen->numpublabels, &cgen->maxpublabels, sizeof(cgen_labeldata_t) ) ) {
            return;
        }
        cgen_labeldata_t ld = cgen->labeldata[i];
        if ( ld.dataindex >= cgen->numdataitems ) {
            ld.dataindex = SIZE_MAX;
        }
        cgen->publabels[ cgen->numpublabels++ ] = ld;
    }
}

void cgen_main_begin( codegen_t* cgen ) {
    cgen->initjump = cgen->initnext = CODEOFFS_NONE;
    cgen->libprefix = 0;
    cgen->libincode = false;
    cgen->mainstart = cgen->codesize;
    cgen->datafirst = cgen->datalast = DATAOFFS_NONE;       // the program's own chain
    cgen->keepstmts = cgen->nummodules > 0U;
}

bool cgen_defined_elsewhere( const codegen_t* cgen, uint32_t addr, const char** plib ) {
    if ( addr == CODEOFFS_NONE || cgen->nummodules == 0U ) {
        return false;
    }
    uint32_t start = cgen->libprefix != 0 ? cgen->modules[ cgen->nummodules - 1U ].codestart : cgen->mainstart;
    if ( addr >= start ) {
        return false;
    }
    const cgen_module_t* m = cgen_module_at( cgen, addr );
    *plib = m != 0 ? m->name : 0;
    return true;
}

const cgen_module_t* cgen_module_at( const codegen_t* cgen, uint32_t addr ) {
    for ( size_t i=0; i < cgen->nummodules; ++i ) {
        if ( addr >= cgen->modules[i].codestart && addr < cgen->modules[i].codeend ) {
            return &cgen->modules[i];
        }
    }
    return 0;
}

void cleanup_codegen( codegen_t* cgen ) {
    free( cgen->code );
    free( cgen->data );
    free( cgen->consts );
    free( cgen->lineaddrs );
    free( cgen->fixups );
    free( cgen->stmts );
    free( cgen->loops );
    free( cgen->loopjumps );
    free( cgen->scratch );
    free( cgen->dataoffs );
    free( cgen->restorefix );
    free( cgen->labeldata );
    cgen_free_modules( cgen );
    cgen->code      = cgen->data = 0;
    cgen->codesize  = cgen->datasize = 0;
    cgen->codecap   = cgen->datacap = 0;
    cgen->consts    = 0; cgen->numconsts = cgen->maxconsts = 0;
    cgen->lineaddrs = 0; cgen->numlineaddrs = cgen->maxlineaddrs = 0;
    cgen->fixups    = 0; cgen->numfixups    = cgen->maxfixups    = 0;
    cgen->stmts     = 0; cgen->numstmts     = cgen->maxstmts     = 0;
    cgen->loops     = 0; cgen->numloops     = cgen->maxloops     = 0;
    cgen->loopjumps = 0; cgen->numloopjumps = cgen->maxloopjumps = 0;
    cgen->scratch   = 0; cgen->numscratch   = cgen->maxscratch   = 0;
    cgen->dataoffs  = 0; cgen->numdataitems = cgen->maxdataitems = 0;
    cgen->restorefix = 0; cgen->numrestorefix = cgen->maxrestorefix = 0;
    cgen->labeldata = 0; cgen->numlabeldata = cgen->maxlabeldata = 0;
}

void cgen_reset( codegen_t* cgen ) {
    cgen->codesize = UINT32_C(0);
    cgen->datasize = UINT32_C(0);
    cgen->datafirst = cgen->datalast = DATAOFFS_NONE;
    cgen->numdataitems = 0;
    cgen_free_modules( cgen );
    for ( size_t i=0; i < cgen->maxconsts; ++i ) {
        cgen->consts[i].offs = CGEN_CONST_FREE;
    }
    cgen->numconsts = 0;
    cgen_begin_control( cgen );
}

void cgen_note_persistent( codegen_t* cgen ) {
    ++cgen->persistent;
}

void cgen_rollback( codegen_t* cgen, uint32_t codesize, uint32_t datasize ) {
    while ( cgen->numstmts > 0 && cgen->stmts[ cgen->numstmts - 1U ].start >= codesize ) {
        --cgen->numstmts;
    }
    if ( codesize < cgen->codesize ) {
        memset( &cgen->code[ codesize ], 0, cgen->codesize - codesize );
        cgen->codesize = codesize;
    }
    if ( datasize < cgen->datasize ) {
        memset( &cgen->data[ datasize ], 0, cgen->datasize - datasize );
        cgen->datasize = datasize;
        // drop the shared constants that lived in the part that is gone (linear probing: rebuild the table)
        if ( cgen->maxconsts ) {
            cgen_const_t* old = cgen->consts;
            size_t oldmax = cgen->maxconsts;
            cgen_const_t* table = (cgen_const_t*) malloc( oldmax * sizeof(cgen_const_t) );
            if ( table == 0 ) {
                // cannot rebuild: forget all of them (they are only an optimization)
                for ( size_t i=0; i < oldmax; ++i ) {
                    old[i].offs = CGEN_CONST_FREE;
                }
                cgen->numconsts = 0;
                return;
            }
            for ( size_t i=0; i < oldmax; ++i ) {
                table[i].offs = CGEN_CONST_FREE;
            }
            size_t kept = 0;
            for ( size_t i=0; i < oldmax; ++i ) {
                if ( old[i].offs != CGEN_CONST_FREE && (uint64_t) old[i].offs + old[i].size <= datasize ) {
                    size_t slot = old[i].hash & ( oldmax - 1U );
                    while ( table[slot].offs != CGEN_CONST_FREE ) {
                        slot = ( slot + 1U ) & ( oldmax - 1U );
                    }
                    table[slot] = old[i];
                    ++kept;
                }
            }
            free( old );
            cgen->consts    = table;
            cgen->numconsts = kept;
        }
    }
}

// makes sure that the segment has room for <needed> bytes; new memory is zeroed
static bool cgen_ensure_segment( uint8_t** pseg, size_t* pcap, size_t needed ) {
    if ( needed <= *pcap ) {
        return true;
    }
    size_t newcap = *pcap ? *pcap : 4096U;
    while ( newcap < needed ) {
        newcap *= 2U;
    }
    uint8_t* p = (uint8_t*) realloc( *pseg, newcap );
    if ( p == 0 ) {
        return false;
    }
    memset( p + *pcap, 0, newcap - *pcap );
    *pseg = p;
    *pcap = newcap;
    return true;
}

bool cgen_alloc_code( codegen_t* cgen, uint32_t size, uint32_t* poffs ) {
    if ( size > CODESIZE_MAX - cgen->codesize || !cgen_ensure_segment( &cgen->code, &cgen->codecap, (size_t) cgen->codesize + size ) ) {
        return false;
    }
    *poffs = cgen->codesize;
    cgen->codesize += size;
    return true;
}

bool cgen_alloc_data( codegen_t* cgen, uint32_t size, uint32_t* poffs ) {
    if ( size > DATASIZE_MAX - cgen->datasize || !cgen_ensure_segment( &cgen->data, &cgen->datacap, (size_t) cgen->datasize + size ) ) {
        return false;
    }
    *poffs = cgen->datasize;
    cgen->datasize += size;
    return true;
}

// -- shared constants ----------------------------------------------------------

static uint32_t cgen_const_hash( const uint8_t* bytes, size_t len, bool nul ) {
    uint32_t h = UINT32_C(2166136261);          // FNV-1a
    for ( size_t i=0; i < len; ++i ) {
        h = ( h ^ bytes[i] ) * UINT32_C(16777619);
    }
    if ( nul ) {
        h *= UINT32_C(16777619);
    }
    return h;
}

// makes the hash table twice as big (or creates it)
static bool cgen_const_grow( codegen_t* cgen ) {
    size_t newmax = cgen->maxconsts ? cgen->maxconsts * 2U : 256U;
    cgen_const_t* table = (cgen_const_t*) malloc( newmax * sizeof(cgen_const_t) );
    if ( table == 0 ) {
        return false;
    }
    for ( size_t i=0; i < newmax; ++i ) {
        table[i].offs = CGEN_CONST_FREE;
    }
    for ( size_t i=0; i < cgen->maxconsts; ++i ) {
        if ( cgen->consts[i].offs != CGEN_CONST_FREE ) {
            size_t slot = cgen->consts[i].hash & ( newmax - 1U );
            while ( table[slot].offs != CGEN_CONST_FREE ) {
                slot = ( slot + 1U ) & ( newmax - 1U );
            }
            table[slot] = cgen->consts[i];
        }
    }
    free( cgen->consts );
    cgen->consts    = table;
    cgen->maxconsts = newmax;
    return true;
}

bool cgen_data_const( codegen_t* cgen, const void* bytes, uint32_t len, bool nul, uint32_t* poffs ) {
    const uint8_t* b = (const uint8_t*) bytes;
    if ( len > DATASIZE_MAX ) {
        return false;
    }
    uint32_t size = len + ( nul ? 1U : 0U );
    uint32_t hash = cgen_const_hash( b, len, nul );
    // find an identical constant
    if ( cgen->maxconsts ) {
        size_t slot = hash & ( cgen->maxconsts - 1U );
        while ( cgen->consts[slot].offs != CGEN_CONST_FREE ) {
            const cgen_const_t* c = &cgen->consts[slot];
            if ( c->hash == hash && c->size == size && ( len == 0 || memcmp( &cgen->data[ c->offs ], b, len ) == 0 ) &&
                 ( !nul || cgen->data[ c->offs + len ] == 0 ) ) {
                *poffs = c->offs;
                return true;
            }
            slot = ( slot + 1U ) & ( cgen->maxconsts - 1U );
        }
    }
    // a new one
    uint32_t offs = DATAOFFS_NONE;
    if ( !cgen_alloc_data( cgen, size, &offs ) ) {
        return false;
    }
    if ( len ) {
        memcpy( &cgen->data[ offs ], b, len );
    }
    if ( nul ) {
        cgen->data[ offs + len ] = '\0';
    }
    // the table stays at most half full; if growing fails the constant is simply not shared
    if ( ( cgen->numconsts + 1U ) * 2U > cgen->maxconsts && !cgen_const_grow( cgen ) && cgen->maxconsts == 0 ) {
        *poffs = offs;
        return true;
    }
    if ( ( cgen->numconsts + 1U ) * 2U <= cgen->maxconsts ) {
        size_t slot = hash & ( cgen->maxconsts - 1U );
        while ( cgen->consts[slot].offs != CGEN_CONST_FREE ) {
            slot = ( slot + 1U ) & ( cgen->maxconsts - 1U );
        }
        cgen->consts[slot].offs = offs;
        cgen->consts[slot].size = size;
        cgen->consts[slot].hash = hash;
        ++cgen->numconsts;
    }
    *poffs = offs;
    return true;
}

bool cgen_push_number( codegen_t* cgen, compiler_t* comp, double value ) {
    // integers up to 32 bit fit the immediate of PHIM (17 bit, or wide: 5 bytes); negative zero must stay a double
    if ( value >= -2147483648.0 && value <= 2147483647.0 && value == (double)(int32_t) value && !( value == 0.0 && signbit( value ) ) ) {
        return cgen_gen_phim( cgen, (int32_t) value ) || cgen_out_of_code_memory( comp );
    }
    uint8_t bytes[8];
    union {
        uint64_t    ui64;
        double      dbl;
    } u;
    u.dbl = value;
    for ( unsigned i=0; i < 8U; ++i ) {      // big endian, like the NT_NUMLIT node data
        bytes[i] = (uint8_t)( u.ui64 >> ( 8U * ( 7U - i ) ) );
    }
    uint32_t off = DATAOFFS_NONE;
    if ( !cgen_data_const( cgen, bytes, 8U, false, &off ) || off == DATAOFFS_NONE ) {
        return cgen_out_of_data_memory( comp );
    }
    if ( !cgen_gen_phpa_d( cgen, off ) || !cgen_gen_lan_d( cgen ) ) {
        return cgen_out_of_code_memory( comp );
    }
    return true;
}

const char* cgen_opcode_name( uint16_t opcode ) {
    switch ( opcode ) {
        case INS_BRK:       return "BRK";
        case INS_NOP:       return "NOP";
        case INS_PHPA:      return "PHPA";
        case INS_PHIM:      return "PHIM";
        case INS_BRIA:      return "BRIA";
        case INS_BRIR:      return "BRIR";
        case INS_JPCC:      return "JPCC";
        case INS_JUMP:      return "JUMP";
        case INS_DROP:      return "DROP";
        case INS_LINE:      return "LINE";
        case INS_LAN:       return "LAN";
        case INS_LIAN:      return "LIAN";
        case INS_LUAN:      return "LUAN";
        case INS_LAS:       return "LAS";
        case INS_FRES:      return "FRES";
        case INS_NEG:       return "NEG";
        case INS_NOT:       return "NOT";
        case INS_LSH:       return "LSH";
        case INS_RSH:       return "RSH";
        case INS_ADD:       return "ADD";
        case INS_SUB:       return "SUB";
        case INS_MUL:       return "MUL";
        case INS_DIV:       return "DIV";
        case INS_AND:       return "AND";
        case INS_NAND:      return "NAND";
        case INS_OR:        return "OR";
        case INS_NOR:       return "NOR";
        case INS_XOR:       return "XOR";
        case INS_XNOR:      return "XNOR";
        case INS_POW:       return "POW";
        case INS_CON:       return "CON";
        case INS_CNEQ:      return "CNEQ";
        case INS_CNNE:      return "CNNE";
        case INS_CNGE:      return "CNGE";
        case INS_CNLE:      return "CNLE";
        case INS_CNGT:      return "CNGT";
        case INS_CNLT:      return "CNLT";
        case INS_CSEQ:      return "CSEQ";
        case INS_CSNE:      return "CSNE";
        case INS_CSGE:      return "CSGE";
        case INS_CSLE:      return "CSLE";
        case INS_CSGT:      return "CSGT";
        case INS_CSLT:      return "CSLT";
        case INS_RRNV:      return "RRNV";
        case INS_RRIV:      return "RRIV";
        case INS_RRSV:      return "RRSV";
        case INS_RRLV:      return "RRLV";
        case INS_RNAE:      return "RNAE";
        case INS_RIAE:      return "RIAE";
        case INS_RSAE:      return "RSAE";
        case INS_WRNV:      return "WRNV";
        case INS_WRIV:      return "WRIV";
        case INS_WRSV:      return "WRSV";
        case INS_WRLV:      return "WRLV";
        case INS_WNAE:      return "WNAE";
        case INS_WIAE:      return "WIAE";
        case INS_WSAE:      return "WSAE";
        case INS_SHEX:      return "SHEX";
        case INS_CALF:      return "CALF";
        case INS_RETF:      return "RETF";
        case INS_GADC:      return "GADC";
        case INS_GFAC:      return "GFAC";
        case INS_ERAS:      return "ERAS";
        case INS_RDNM:      return "RDNM";
        case INS_RDST:      return "RDST";
        case INS_RSTR:      return "RSTR";
        case INS_SLFT:      return "SLFT";
        case INS_SRGT:      return "SRGT";
        case INS_SMID:      return "SMID";
        case INS_TI:        return "TI";
        case INS_INKY:      return "INKY";
        case INS_ASC:       return "ASC";
        case INS_VAL:       return "VAL";
        case INS_FRE:       return "FRE";
        case INS_LEN:       return "LEN";
        case INS_BINS:      return "BINS";
        case INS_QUAS:      return "QUAS";
        case INS_OCTS:      return "OCTS";
        case INS_DECS:      return "DECS";
        case INS_HEXS:      return "HEXS";
        case INS_STRS:      return "STRS";
        case INS_CHRS:      return "CHRS";
        case INS_LFTS:      return "LFTS";
        case INS_RGTS:      return "RGTS";
        case INS_MIDS:      return "MIDS";
        case INS_SAVE:      return "SAVE";
        case INS_PCHN:      return "PCHN";
        case INS_PNUM:      return "PNUM";
        case INS_PSTR:      return "PSTR";
        case INS_INPL:      return "INPL";
        case INS_INPN:      return "INPN";
        case INS_INPS:      return "INPS";
        case INS_INPE:      return "INPE";
        case INS_GETK:      return "GETK";
        case INS_LOAD:      return "LOAD";
        case INS_RUNP:      return "RUNP";
        case INS_LIST:      return "LIST";
        case INS_NEW:       return "NEW";
        case INS_CLR:       return "CLR";
        case INS_DELE:      return "DELE";
        case INS_RENM:      return "RENM";
        case INS_EDIT:      return "EDIT";
        case INS_MON:       return "MON";
        case INS_SND:       return "SND";
        case INS_PLNG:      return "PLNG";
        case INS_RMN:       return "RMN";
        case INS_HLT:       return "HLT";
        case INS_OPEN:      return "OPEN";
        case INS_CLOS:      return "CLOS";
        case INS_INPW:      return "INPW";
        case INS_EOFN:      return "EOFN";
        case INS_LOFN:      return "LOFN";
        case INS_LOCN:      return "LOCN";
        case INS_INPD:      return "INPD";
        case INS_ADDR:      return "ADDR";
        case INS_ADRS:      return "ADRS";
        case INS_FOP:       return "FOP";
        case INS_ERRT:      return "ERRT";
        case INS_ERL:       return "ERL";
        case INS_ERRS:      return "ERRS";
        case INS_IDIV:      return "IDIV";
        case INS_MOD:       return "MOD";
        case INS_MATH:      return "MATH";
        case INS_RAND:      return "RAND";
        case INS_ANGM:      return "ANGM";
        case INS_ACNT:      return "ACNT";
        case INS_URSH:      return "URSH";
        case INS_IMP:       return "IMP";
        case INS_NIMP:      return "NIMP";
        case INS_DTIM:      return "DTIM";
        case INS_LOCL:      return "LOCL";
        case INS_RSM:       return "RSM";
        case INS_STOP:      return "STOP";
        case INS_CONT:      return "CONT";
        case INS_TRON:      return "TRON";
        case INS_AUTO:      return "AUTO";
        case INS_PEEK:      return "PEEK";
        case INS_PEKS:      return "PEKS";
        case INS_POKE:      return "POKE";
        case INS_BLD:       return "BLD";
        case INS_BYE:       return "BYE";
        case INS_ARGC:      return "ARGC";
        case INS_ARGS:      return "ARGS";
        case INS_ENVS:      return "ENVS";
        case INS_BRKM:      return "BRKM";
        case INS_KEYD:      return "KEYD";
        case INS_MTH2:      return "MTH2";
        case INS_STRN:      return "STRN";
        case INS_ERRN:      return "ERRN";
        case INS_ERRR:      return "ERRR";
        case INS_JOYQ:      return "JOYQ";
        case INS_JOYD:      return "JOYD";
        case INS_FRAM:      return "FRAM";
        case INS_JOYS:      return "JOYS";
        case INS_KEYS:      return "KEYS";
        case INS_LIBS:      return "LIBS";
        case INS_EXST:      return "EXST";
        case INS_PUSG:      return "PUSG";
        case INS_FMTS:      return "FMTS";
        case INS_CLPG:      return "CLPG";
        case INS_CLPS:      return "CLPS";
        case INS_TOOL:      return "TOOL";
        case INS_RTRP:      return "RTRP";
        case INS_INSR:      return "INSR";
        case INS_REX:       return "REX";
        case INS_STRX:      return "STRX";
        case INS_ABND:      return "ABND";
        case INS_ALBD:      return "ALBD";
        case INS_ABAS:      return "ABAS";
        case INS_RDIM:      return "RDIM";
        case INS_SORT:      return "SORT";
        case INS_FILX:      return "FILX";
        case INS_INSS:      return "INSS";
        case INS_AFLT:      return "AFLT";
        case INS_GFXC:      return "GFXC";
        case INS_GFXQ:      return "GFXQ";
        case INS_DSGN:      return "DSGN";
        case INS_DROW:      return "DROW";
        case INS_COLT:      return "COLT";
        case INS_PACK:      return "PACK";
        case INS_UNPK:      return "UNPK";
        case INS_FLD:       return "FLD";
        case INS_LRS:       return "LRS";
        case INS_REC:       return "REC";
        case INS_WAIT:      return "WAIT";
        case INS_MRG:       return "MRG";
        case INS_CHN:       return "CHN";
        case INS_FILS:      return "FILS";
        case INS_TMR:       return "TMR";
        case INS_TMRO:      return "TMRO";
        default:            break;
    }
    return "???";
}

bool cgen_has_cd( uint16_t opcode ) {
    switch ( opcode ) {
        case INS_PHPA: case INS_DROP: case INS_LAN: case INS_LIAN: case INS_LUAN: case INS_LAS:
            return true;
        default:
            break;
    }
    return false;
}

void cgen_disasm_ins( const uint8_t* area, uint32_t* poffs, char linebuf[96] ) {
    uint32_t offs = *poffs;       char offhex[12];
    snprintf( offhex, sizeof(offhex), "%04" PRIX32, offs );

    uint8_t ins = area[ offs++ ]; char inshex[3];
    snprintf( inshex, 3U, "%02" PRIX8, ins );

    uint8_t ext = UINT8_C(0);     char exthex[3];
    uint32_t param = UINT32_C(0); char parhex[12];
    memset( exthex, ' ', 2U ); exthex[2] = '\0';
    memset( parhex, ' ', 4U ); parhex[4] = '\0';

    if ( ins & INSF_E ) {
        ext = area[ offs++ ];
        snprintf( exthex, 3U, "%02" PRIX8, ext );
    }
    if ( ins & INSF_P ) {
        if ( ins & INSF_W ) {
            param = ( ( (uint32_t) area[ offs ] ) << UINT8_C(24) ) | ( ( (uint32_t) area[ offs + 1U ] ) << UINT8_C(16) ) |
                    ( ( (uint32_t) area[ offs + 2U ] ) << UINT8_C(8) ) | area[ offs + 3U ];
            offs += 4U;
            snprintf( parhex, sizeof(parhex), "%08" PRIX32, param );
        } else {
            param = ( ( (uint32_t) area[ offs ] ) << UINT8_C(8) ) | area[ offs + 1U ];
            offs += 2U;
            snprintf( parhex, sizeof(parhex), "%04" PRIX32, param );
        }
    }
    bool code = ( ins & INSF_C ) ? true : false;
    uint16_t opcode = ins & INSM_I;

    if ( ins & INSF_E ) {
        opcode = ( opcode << UINT8_C(8) ) | ext;
    }
    const char* opstr = cgen_opcode_name( opcode );
    const char* option = "  ";
    if ( cgen_has_cd( opcode ) ) {
        option = code ? ".C" : ".D";
    }
    char opcstr[10]; snprintf( opcstr, 10U, "%s%s", opstr, option );

    // 0000000000111111111122222222223333333333
    // 0123456789012345678901234567890123456789
    // 0000: 00 00 0000    AAAA.O  0000
    snprintf( linebuf, 96U, "%s: %s %s %s    %-7s %s", offhex, inshex, exthex, parhex, opcstr, parhex );

    *poffs = offs;
}

void cgen_print_ins( const uint8_t* area, uint32_t* poffs ) {
    static char linebuf[96];
    cgen_disasm_ins( area, poffs, linebuf );
    printf( "[code] %s\n", linebuf );
}

bool cgen_gen_ins( codegen_t* cgen, uint8_t ins, uint8_t ext, uint32_t param ) {
    if ( ( ins & INSF_P ) && param > UINT16_MAX ) {
        ins |= INSF_W;
    }
    if ( ( ins & INSF_W ) && !( ins & INSF_P ) ) {
        ins &= (uint8_t) ~INSF_W;
    }
    uint32_t size = UINT32_C(1);
    if ( ins & INSF_E ) ++size;
    if ( ins & INSF_P ) size += ( ins & INSF_W ) ? 4U : 2U;
    uint32_t offs = INS_NODATA;
    if ( !cgen_alloc_code( cgen, size, &offs ) ) {
        return false;
    }
    uint32_t offs0 = offs;
    cgen->code[ offs++ ] = ins;
    if ( ins & INSF_E ) {
        cgen->code[ offs++ ] = ext;
    }
    if ( ins & INSF_P ) {
        if ( ins & INSF_W ) {
            cgen->code[ offs++ ] = (uint8_t)( param >> UINT8_C(24) );
            cgen->code[ offs++ ] = (uint8_t)( param >> UINT8_C(16) );
        }
        cgen->code[ offs++ ] = (uint8_t)( param >> UINT8_C(8) );
        cgen->code[ offs++ ] = (uint8_t)  param;
    }
    offs = offs0;
    if ( basdbg_on( BASDBG_CODE ) ) {
        cgen_print_ins( cgen->code, &offs );
    }
    return true;
}

uint32_t cgen_datarec_next( const uint8_t* data, uint32_t pos ) {
    return ( ( (uint32_t) data[ pos + 1U ] ) << UINT8_C(24) ) | ( ( (uint32_t) data[ pos + 2U ] ) << UINT8_C(16) ) |
        ( ( (uint32_t) data[ pos + 3U ] ) << UINT8_C(8) ) | data[ pos + 4U ];
}

void cgen_datarec_set_next( uint8_t* data, uint32_t pos, uint32_t next ) {
    data[ pos + 1U ] = (uint8_t)( next >> UINT8_C(24) );
    data[ pos + 2U ] = (uint8_t)( next >> UINT8_C(16) );
    data[ pos + 3U ] = (uint8_t)( next >> UINT8_C(8) );
    data[ pos + 4U ] = (uint8_t)  next;
}

void cgen_patch_param( codegen_t* cgen, uint32_t insoffs, uint32_t value ) {
    // the instruction must have been generated wide: <ins> [<ext>] <b3> <b2> <b1> <b0>
    uint32_t at = insoffs + 1U + ( ( cgen->code[ insoffs ] & INSF_E ) ? 1U : 0U );
    cgen->code[ at     ] = (uint8_t)( value >> UINT8_C(24) );
    cgen->code[ at + 1U ] = (uint8_t)( value >> UINT8_C(16) );
    cgen->code[ at + 2U ] = (uint8_t)( value >> UINT8_C(8) );
    cgen->code[ at + 3U ] = (uint8_t)  value;
}

bool cgen_gen_ins12( codegen_t* cgen, uint16_t ins12, bool code, bool hasparam, uint32_t param ) {
    uint8_t ins = UINT8_C(0), ext = UINT8_C(0);
    if ( ins12 < UINT16_C(16) ) {
        ins =   (uint8_t)  ins12;
    } else {
        ins = ( (uint8_t)( ins12 >> UINT8_C(8) ) & INSM_I ) | INSF_E;
        ext =   (uint8_t)  ins12;
    }
    if ( hasparam ) {
        ins |= INSF_P;
    }
    if ( code ) {
        ins |= INSF_C;
    }
    return cgen_gen_ins( cgen, ins, ext, param );
}

bool cgen_gen_ins12_wide( codegen_t* cgen, uint16_t ins12, bool code, uint32_t param ) {
    uint8_t ins = UINT8_C(0), ext = UINT8_C(0);
    if ( ins12 < UINT16_C(16) ) {
        ins =   (uint8_t)  ins12;
    } else {
        ins = ( (uint8_t)( ins12 >> UINT8_C(8) ) & INSM_I ) | INSF_E;
        ext =   (uint8_t)  ins12;
    }
    ins |= INSF_P | INSF_W;
    if ( code ) {
        ins |= INSF_C;
    }
    return cgen_gen_ins( cgen, ins, ext, param );
}

bool cgen_gen_ins12_imm17( codegen_t* cgen, uint16_t ins12, int32_t imm17 ) {
    uint16_t param = (uint16_t) imm17;
    bool     code  = imm17 & INT32_C(0X00010000) ? true : false;
    return cgen_gen_ins12( cgen, ins12, code, true, param );
}

bool cgen_gen_ins4_imm17( codegen_t* cgen, uint8_t ins, int32_t imm ) {
    return cgen_gen_ins12_imm17( cgen, ins & INSM_I, imm );
}

// special instructions

bool cgen_gen_brk( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_BRK, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_nop( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_NOP, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_phpa_c( codegen_t* cgen, uint32_t offs ) {
    return cgen_gen_ins( cgen, INS_PHPA_C | INSF_P | INSF_W, UINT8_C(0), offs );
}

bool cgen_gen_phpa_d( codegen_t* cgen, uint32_t offs ) {
    return cgen_gen_ins( cgen, INS_PHPA_D | INSF_P, UINT8_C(0), offs );     // wide if the offset needs it
}

bool cgen_gen_phim( codegen_t* cgen, int32_t imm ) {
    if ( imm >= -65536 && imm <= 65535 ) {
        return cgen_gen_ins4_imm17( cgen, INS_PHIM, imm );
    }
    return cgen_gen_ins12_wide( cgen, INS_PHIM, false, (uint32_t) imm );
}

bool cgen_gen_bria( codegen_t* cgen, int32_t abs_offs ) {
    return cgen_gen_ins12_wide( cgen, INS_BRIA, false, (uint32_t) abs_offs );
}

bool cgen_gen_brir( codegen_t* cgen, int32_t rel_offs ) {
    return cgen_gen_ins12_wide( cgen, INS_BRIR, false, (uint32_t) rel_offs );
}

bool cgen_gen_jpcc( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_JPCC | INSF_C, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_jump( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_JUMP | INSF_C, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_drop( codegen_t* cgen, uint16_t cnt ) {
    if ( cnt == UINT16_C(0) ) {
        return true;
    }
    if ( cnt == UINT16_C(1) ) {
        return cgen_gen_ins( cgen, INS_DROP, UINT8_C(0), UINT16_C(0) );
    }
    return cgen_gen_ins( cgen, INS_DROP | INSF_P, UINT8_C(0), cnt );
}

bool cgen_gen_drop_c( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_DROP | INSF_C, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_line( codegen_t* cgen, uint32_t line ) {
    return cgen_gen_ins( cgen, INS_LINE | INSF_P, UINT8_C(0), line );
}

bool cgen_gen_lan_c( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_LAN | INSF_C, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_lan_d( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_LAN, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_lian_c( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_LIAN | INSF_C, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_lian_d( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_LIAN, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_luan_c( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_LUAN | INSF_C, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_luan_d( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_LUAN, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_las_c( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_LAS | INSF_C, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_las_d( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_LAS, UINT8_C(0), UINT16_C(0) );
}

bool cgen_gen_fres( codegen_t* cgen ) {
    return cgen_gen_ins( cgen, INS_FRES, UINT8_C(0), UINT16_C(0) );
}

// arithmetical / logical instructions

bool cgen_gen_neg( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_NEG, false, false, UINT16_C(0) );
}

bool cgen_gen_not( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_NOT, false, false, UINT16_C(0) );
}

bool cgen_gen_lsh( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_LSH, false, false, UINT16_C(0) );
}

bool cgen_gen_rsh( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_RSH, false, false, UINT16_C(0) );
}

bool cgen_gen_add( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_ADD, false, false, UINT16_C(0) );
}

bool cgen_gen_sub( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_SUB, false, false, UINT16_C(0) );
}

bool cgen_gen_mul( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_MUL, false, false, UINT16_C(0) );
}

bool cgen_gen_div( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_DIV, false, false, UINT16_C(0) );
}

bool cgen_gen_and( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_AND, false, false, UINT16_C(0) );
}

bool cgen_gen_nand( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_NAND, false, false, UINT16_C(0) );
}

bool cgen_gen_or( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_OR, false, false, UINT16_C(0) );
}

bool cgen_gen_nor( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_NOR, false, false, UINT16_C(0) );
}

bool cgen_gen_xor( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_XOR, false, false, UINT16_C(0) );
}

bool cgen_gen_xnor( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_XNOR, false, false, UINT16_C(0) );
}

bool cgen_gen_pow( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_POW, false, false, UINT16_C(0) );
}

bool cgen_gen_con( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CON, false, false, UINT16_C(0) );
}

bool cgen_gen_cneq( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CNEQ, false, false, UINT16_C(0) );
}

bool cgen_gen_cnne( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CNNE, false, false, UINT16_C(0) );
}

bool cgen_gen_cnge( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CNGE, false, false, UINT16_C(0) );
}

bool cgen_gen_cnle( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CNLE, false, false, UINT16_C(0) );
}

bool cgen_gen_cngt( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CNGT, false, false, UINT16_C(0) );
}

bool cgen_gen_cnlt( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CNLT, false, false, UINT16_C(0) );
}

bool cgen_gen_cseq( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CSEQ, false, false, UINT16_C(0) );
}

bool cgen_gen_csne( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CSNE, false, false, UINT16_C(0) );
}

bool cgen_gen_csge( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CSGE, false, false, UINT16_C(0) );
}

bool cgen_gen_csle( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CSLE, false, false, UINT16_C(0) );
}

bool cgen_gen_csgt( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CSGT, false, false, UINT16_C(0) );
}

bool cgen_gen_cslt( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CSLT, false, false, UINT16_C(0) );
}

// variable access instructions

bool cgen_gen_rrnv( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_RRNV, (int32_t) varoffs );
}

bool cgen_gen_rriv( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_RRIV, (int32_t) varoffs );
}

bool cgen_gen_rrsv( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_RRSV, (int32_t) varoffs );
}

bool cgen_gen_rrlv( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12( cgen, INS_RRLV, true, true, varoffs );
}

bool cgen_gen_rnae( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_RNAE, (int32_t) varoffs );
}

bool cgen_gen_riae( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_RIAE, (int32_t) varoffs );
}

bool cgen_gen_rsae( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_RSAE, (int32_t) varoffs );
}

bool cgen_gen_wrnv( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_WRNV, (int32_t) varoffs );
}

bool cgen_gen_wriv( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_WRIV, (int32_t) varoffs );
}

bool cgen_gen_wrsv( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_WRSV, (int32_t) varoffs );
}

bool cgen_gen_wrlv( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12( cgen, INS_WRLV, true, true, varoffs );
}

bool cgen_gen_wnae( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_WNAE, (int32_t) varoffs );
}

bool cgen_gen_wiae( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_WIAE, (int32_t) varoffs );
}

bool cgen_gen_wsae( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_WSAE, (int32_t) varoffs );
}

bool cgen_gen_shex( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_SHEX, false, false, UINT16_C(0) );
}

bool cgen_gen_calf( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_CALF, (int32_t) varoffs );
}

bool cgen_gen_retf( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_RETF, false, false, UINT16_C(0) );
}

bool cgen_gen_gadc( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_GADC, (int32_t) varoffs );
}

bool cgen_gen_gfac( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12_imm17( cgen, INS_GFAC, (int32_t) varoffs );
}

// BASIC system function implementations

bool cgen_gen_ti( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_TI, false, false, UINT16_C(0) );
}

bool cgen_gen_inky( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_INKY, false, false, UINT16_C(0) );
}

bool cgen_gen_asc( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_ASC, false, false, UINT16_C(0) );
}

bool cgen_gen_val( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_VAL, false, false, UINT16_C(0) );
}

bool cgen_gen_fre( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_FRE, false, false, UINT16_C(0) );
}

bool cgen_gen_len( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_LEN, false, false, UINT16_C(0) );
}

bool cgen_gen_bins( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_BINS, false, false, UINT16_C(0) );
}

bool cgen_gen_quas( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_QUAS, false, false, UINT16_C(0) );
}

bool cgen_gen_octs( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_OCTS, false, false, UINT16_C(0) );
}

bool cgen_gen_hexs( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_HEXS, false, false, UINT16_C(0) );
}

bool cgen_gen_decs( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_DECS, false, false, UINT16_C(0) );
}

bool cgen_gen_chrs( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CHRS, false, false, UINT16_C(0) );
}

bool cgen_gen_strs( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_STRS, false, false, UINT16_C(0) );
}

bool cgen_gen_lfts( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_LFTS, false, false, UINT16_C(0) );
}

bool cgen_gen_rgts( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_RGTS, false, false, UINT16_C(0) );
}

bool cgen_gen_mids( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_MIDS, false, false, UINT16_C(0) );
}

bool cgen_gen_slft( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12( cgen, INS_SLFT, false, true, varoffs );
}

bool cgen_gen_srgt( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12( cgen, INS_SRGT, false, true, varoffs );
}

bool cgen_gen_smid( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12( cgen, INS_SMID, false, true, varoffs );
}

bool cgen_gen_rdnm( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_RDNM, false, false, UINT16_C(0) );
}

bool cgen_gen_rdst( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_RDST, false, false, UINT16_C(0) );
}

bool cgen_gen_rstr( codegen_t* cgen, bool hasparam, uint32_t dataoffs ) {
    if ( hasparam ) {
        return cgen_gen_ins12_wide( cgen, INS_RSTR, false, dataoffs );      // patched later
    }
    return cgen_gen_ins12( cgen, INS_RSTR, false, false, UINT32_C(0) );
}

bool cgen_gen_eras( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12( cgen, INS_ERAS, false, true, varoffs );
}

// BASIC system command implementations

bool cgen_gen_save( codegen_t* cgen, bool noname ) {
    return cgen_gen_ins12( cgen, INS_SAVE, false, true, noname ? UINT16_C(1) : UINT16_C(0) );
}

bool cgen_gen_load( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_LOAD, false, false, UINT16_C(0) );
}

bool cgen_gen_runp( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_RUNP, false, false, UINT16_C(0) );
}

bool cgen_gen_edit( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_EDIT, false, false, UINT16_C(0) );
}

bool cgen_gen_list( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_LIST, false, false, UINT16_C(0) );
}

bool cgen_gen_mon( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_MON, false, false, UINT16_C(0) );
}

bool cgen_gen_snd( codegen_t* cgen, uint16_t kind ) {
    return cgen_gen_ins12( cgen, INS_SND, false, true, kind );
}

bool cgen_gen_mrg( codegen_t* cgen, bool append ) {
    return cgen_gen_ins12( cgen, INS_MRG, false, true, append ? UINT16_C(1) : UINT16_C(0) );
}

bool cgen_gen_chn( codegen_t* cgen, bool merge ) {
    return cgen_gen_ins12( cgen, INS_CHN, false, true, merge ? UINT16_C(1) : UINT16_C(0) );
}

bool cgen_gen_tmr( codegen_t* cgen, uint16_t flags ) {
    return cgen_gen_ins12( cgen, INS_TMR, false, true, flags );
}

bool cgen_gen_tmro( codegen_t* cgen, uint16_t flags ) {
    return cgen_gen_ins12( cgen, INS_TMRO, false, true, flags );
}

bool cgen_gen_fils( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_FILS, false, false, UINT16_C(0) );
}

bool cgen_gen_wait( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_WAIT, false, false, UINT16_C(0) );
}

bool cgen_gen_open( codegen_t* cgen, uint16_t form ) {
    return cgen_gen_ins12( cgen, INS_OPEN, false, true, form );
}

bool cgen_gen_clos( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CLOS, false, false, UINT16_C(0) );
}

bool cgen_gen_inpw( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_INPW, false, false, UINT16_C(0) );
}

bool cgen_gen_eofn( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_EOFN, false, false, UINT16_C(0) );
}

bool cgen_gen_lofn( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_LOFN, false, false, UINT16_C(0) );
}

bool cgen_gen_locn( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_LOCN, false, false, UINT16_C(0) );
}

bool cgen_gen_inpd( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_INPD, false, false, UINT16_C(0) );
}

bool cgen_gen_addr( codegen_t* cgen, uint16_t swap ) {
    return cgen_gen_ins12( cgen, INS_ADDR, false, true, swap );
}

bool cgen_gen_fop( codegen_t* cgen, uint16_t kind ) {
    return cgen_gen_ins12( cgen, INS_FOP, false, true, kind );
}

bool cgen_gen_fld( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12( cgen, INS_FLD, false, true, varoffs );
}

bool cgen_gen_lrs( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12( cgen, INS_LRS, false, true, varoffs );
}

bool cgen_gen_rec( codegen_t* cgen, uint16_t put ) {
    return cgen_gen_ins12( cgen, INS_REC, false, true, put );
}

bool cgen_gen_errt( codegen_t* cgen, uint16_t param ) {
    return cgen_gen_ins12( cgen, INS_ERRT, false, true, param );
}

bool cgen_gen_erl( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_ERL, false, false, UINT16_C(0) );
}

bool cgen_gen_fram( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_FRAM, false, false, UINT16_C(0) );
}

bool cgen_gen_clpg( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_CLPG, false, false, UINT16_C(0) ); }
bool cgen_gen_tool( codegen_t* cgen, uint16_t hasarg ) { return cgen_gen_ins12( cgen, INS_TOOL, false, true, hasarg ); }
bool cgen_gen_insr( codegen_t* cgen, uint16_t kind ) { return cgen_gen_ins12( cgen, INS_INSR, false, true, kind ); }
bool cgen_gen_rtrp( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_RTRP, false, false, UINT16_C(0) ); }
bool cgen_gen_clps( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_CLPS, false, false, UINT16_C(0) ); }

bool cgen_gen_fmts( codegen_t* cgen, uint16_t isstr ) {
    return cgen_gen_ins12( cgen, INS_FMTS, false, true, isstr );
}

bool cgen_gen_pusg( codegen_t* cgen, uint16_t param ) {
    return cgen_gen_ins12( cgen, INS_PUSG, false, true, param );
}

bool cgen_gen_exst( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_EXST, false, false, UINT16_C(0) );
}

bool cgen_gen_libs( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_LIBS, false, false, UINT16_C(0) );
}

bool cgen_gen_keys( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_KEYS, false, false, UINT16_C(0) );
}

bool cgen_gen_joys( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_JOYS, false, false, UINT16_C(0) );
}

bool cgen_gen_joyq( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_JOYQ, false, false, UINT16_C(0) );
}

bool cgen_gen_joyd( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_JOYD, false, false, UINT16_C(0) );
}

bool cgen_gen_errn( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_ERRN, false, false, UINT16_C(0) );
}

bool cgen_gen_errr( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_ERRR, false, false, UINT16_C(0) );
}

bool cgen_gen_errs( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_ERRS, false, false, UINT16_C(0) );
}

bool cgen_gen_mki( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_PACK, false, true, UINT16_C(1) ); }
bool cgen_gen_mkl( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_PACK, false, true, UINT16_C(2) ); }
bool cgen_gen_mks( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_PACK, false, true, UINT16_C(3) ); }
bool cgen_gen_mkd( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_PACK, false, true, UINT16_C(4) ); }
bool cgen_gen_cvi( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_UNPK, false, true, UINT16_C(1) ); }
bool cgen_gen_cvl( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_UNPK, false, true, UINT16_C(2) ); }
bool cgen_gen_cvs( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_UNPK, false, true, UINT16_C(3) ); }
bool cgen_gen_cvd( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_UNPK, false, true, UINT16_C(4) ); }

bool cgen_gen_gfxc( codegen_t* cgen, uint16_t op ) { return cgen_gen_ins12( cgen, INS_GFXC, false, true, op ); }
bool cgen_gen_gfxq( codegen_t* cgen, uint16_t q ) { return cgen_gen_ins12( cgen, INS_GFXQ, false, true, q ); }
bool cgen_gen_dsgn( codegen_t* cgen, uint16_t param ) { return cgen_gen_ins12( cgen, INS_DSGN, false, true, param ); }
bool cgen_gen_drow( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_DROW, false, false, UINT16_C(0) ); }
bool cgen_gen_colt( codegen_t* cgen, uint16_t param ) { return cgen_gen_ins12( cgen, INS_COLT, false, true, param ); }

bool cgen_gen_idiv( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_IDIV, false, false, UINT16_C(0) ); }
bool cgen_gen_mod( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_MOD, false, false, UINT16_C(0) ); }
bool cgen_gen_math( codegen_t* cgen, uint16_t kind ) { return cgen_gen_ins12( cgen, INS_MATH, false, true, kind ); }
bool cgen_gen_angm( codegen_t* cgen, uint16_t kind ) { return cgen_gen_ins12( cgen, INS_ANGM, false, true, kind ); }
bool cgen_gen_ursh( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_URSH, false, false, UINT16_C(0) ); }
bool cgen_gen_imp( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_IMP, false, false, UINT16_C(0) ); }
bool cgen_gen_nimp( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_NIMP, false, false, UINT16_C(0) ); }
bool cgen_gen_dtim( codegen_t* cgen, uint16_t kind ) { return cgen_gen_ins12( cgen, INS_DTIM, false, true, kind ); }
bool cgen_gen_locl( codegen_t* cgen, uint16_t varoffs ) { return cgen_gen_ins12_imm17( cgen, INS_LOCL, (int32_t) varoffs ); }
bool cgen_gen_rsm( codegen_t* cgen, uint16_t kind ) { return cgen_gen_ins12( cgen, INS_RSM, false, true, kind ); }
bool cgen_gen_stop( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_STOP, false, false, UINT16_C(0) ); }
bool cgen_gen_cont( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_CONT, false, false, UINT16_C(0) ); }
bool cgen_gen_tron( codegen_t* cgen, uint16_t on ) { return cgen_gen_ins12( cgen, INS_TRON, false, true, on ); }
bool cgen_gen_auto( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_AUTO, false, false, UINT16_C(0) ); }
bool cgen_gen_peek( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_PEEK, false, false, UINT16_C(0) ); }
bool cgen_gen_peks( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_PEKS, false, false, UINT16_C(0) ); }
bool cgen_gen_poke( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_POKE, false, false, UINT16_C(0) ); }
bool cgen_gen_bld( codegen_t* cgen, uint16_t kind ) { return cgen_gen_ins12( cgen, INS_BLD, false, true, kind ); }
bool cgen_gen_bye( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_BYE, false, false, UINT16_C(0) ); }
bool cgen_gen_argc( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_ARGC, false, false, UINT16_C(0) ); }
bool cgen_gen_rex( codegen_t* cgen, uint16_t param ) { return cgen_gen_ins12( cgen, INS_REX, false, true, param ); }
bool cgen_gen_strx( codegen_t* cgen, uint16_t param ) { return cgen_gen_ins12( cgen, INS_STRX, false, true, param ); }
bool cgen_gen_inss( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_INSS, false, false, UINT16_C(0) ); }
bool cgen_gen_args( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_ARGS, false, false, UINT16_C(0) ); }
bool cgen_gen_brkm( codegen_t* cgen, uint16_t on ) { return cgen_gen_ins12( cgen, INS_BRKM, false, true, on ); }
bool cgen_gen_envs( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_ENVS, false, false, UINT16_C(0) ); }
bool cgen_gen_mth2( codegen_t* cgen, uint16_t kind ) { return cgen_gen_ins12( cgen, INS_MTH2, false, true, kind ); }
bool cgen_gen_strn( codegen_t* cgen, uint16_t kind ) { return cgen_gen_ins12( cgen, INS_STRN, false, true, kind ); }
bool cgen_gen_keyd( codegen_t* cgen ) { return cgen_gen_ins12( cgen, INS_KEYD, false, false, UINT16_C(0) ); }
bool cgen_gen_acnt( codegen_t* cgen, uint16_t varoffs ) { return cgen_gen_ins12_imm17( cgen, INS_ACNT, (int32_t) varoffs ); }
bool cgen_gen_abnd( codegen_t* cgen, uint16_t varoffs ) { return cgen_gen_ins12_imm17( cgen, INS_ABND, (int32_t) varoffs ); }
bool cgen_gen_albd( codegen_t* cgen, uint16_t varoffs ) { return cgen_gen_ins12_imm17( cgen, INS_ALBD, (int32_t) varoffs ); }
bool cgen_gen_abas( codegen_t* cgen, uint16_t varoffs ) { return cgen_gen_ins12_imm17( cgen, INS_ABAS, (int32_t) varoffs ); }
bool cgen_gen_rdim( codegen_t* cgen, uint16_t varoffs ) { return cgen_gen_ins12_imm17( cgen, INS_RDIM, (int32_t) varoffs ); }
bool cgen_gen_filx( codegen_t* cgen, uint16_t param ) { return cgen_gen_ins12( cgen, INS_FILX, false, true, param ); }
bool cgen_gen_sort( codegen_t* cgen, uint16_t varoffs ) { return cgen_gen_ins12_imm17( cgen, INS_SORT, (int32_t) varoffs ); }
bool cgen_gen_aflt( codegen_t* cgen, uint16_t varoffs ) { return cgen_gen_ins12_imm17( cgen, INS_AFLT, (int32_t) varoffs ); }
bool cgen_gen_rand( codegen_t* cgen, uint16_t hasseed ) { return cgen_gen_ins12( cgen, INS_RAND, false, true, hasseed ); }

bool cgen_gen_adrs( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_ADRS, false, false, UINT16_C(0) );
}

bool cgen_gen_hlt( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_HLT, false, false, UINT16_C(0) );
}

bool cgen_gen_rmn( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_RMN, false, false, UINT16_C(0) );
}

bool cgen_gen_plng( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_PLNG, false, false, UINT16_C(0) );
}

bool cgen_gen_new( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_NEW, false, false, UINT16_C(0) );
}

bool cgen_gen_clr( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_CLR, false, false, UINT16_C(0) );
}

bool cgen_gen_clr1( codegen_t* cgen, uint16_t varoffs ) {
    return cgen_gen_ins12( cgen, INS_CLR, false, true, varoffs );
}

bool cgen_gen_dele( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_DELE, false, false, UINT16_C(0) );
}

bool cgen_gen_renm( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_RENM, false, false, UINT16_C(0) );
}

bool cgen_gen_pchn( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_PCHN, false, false, UINT16_C(0) );
}

bool cgen_gen_pnum( codegen_t* cgen, bool hasparam, uint16_t param ) {
    return cgen_gen_ins12( cgen, INS_PNUM, false, hasparam, param );
}

bool cgen_gen_pstr( codegen_t* cgen, bool hasparam, uint16_t param ) {
    return cgen_gen_ins12( cgen, INS_PSTR, false, hasparam, param );
}

bool cgen_gen_inpl( codegen_t* cgen, uint32_t promptoffs ) {
    return cgen_gen_ins12( cgen, INS_INPL, false, true, promptoffs );
}

bool cgen_gen_inpn( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_INPN, false, false, UINT16_C(0) );
}

bool cgen_gen_inps( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_INPS, false, false, UINT16_C(0) );
}

bool cgen_gen_inpe( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_INPE, false, false, UINT16_C(0) );
}

bool cgen_gen_getk( codegen_t* cgen ) {
    return cgen_gen_ins12( cgen, INS_GETK, false, false, UINT16_C(0) );
}

// generate code from syntax tree nodes

bool cgen_bad_node( compiler_t* comp ) {
    comp_error( comp, "Internal error (bad node)" );
    return false;
}

bool cgen_unexpected_node( compiler_t* comp ) {
    comp_error( comp, "Internal error (unexpected node)" );
    return false;
}

bool cgen_out_of_code_memory( compiler_t* comp ) {
    comp_error( comp, "Out of code memory" );
    return false;
}

bool cgen_out_of_data_memory( compiler_t* comp ) {
    comp_error( comp, "Out of data memory" );
    return false;
}

bool cgen_not_implemented_yet( compiler_t* comp ) {
    comp_error( comp, "Internal error (feature not implemented yet)" );
    return false;
}

bool cgen_from_numlit( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    /*
        NT_NUMLIT       numeric literal
            data:
                - numeric value, 8 bytes in network byte order
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMLIT ) {
UNEXP:  return cgen_unexpected_node( comp );
    }
    uint16_t datalen = node->datalen;
    if ( datalen != UINT16_C(8) ) {
        goto UNEXP;
    }

    // a small integer becomes an immediate, anything else a shared constant in the data segment (PHPA, LAN)
    return cgen_push_number( cgen, comp, comp_extract_float( node->data, 0 ) );
}

bool cgen_from_strlit( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    /*
        NT_STRLIT       string literal
            data:
                - 1 byte of type indicator (can be string, shell, bracket or brace literal)
                - n bytes of text
            branches: none
            note:
                - note that shell/bracket/brace literals aren't evaluated here, just gathered.
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_STRLIT ) {
UNEXP:  return cgen_unexpected_node( comp );
    }
    uint16_t datalen = node->datalen;
    if ( datalen < 1U ) {
        goto UNEXP;
    }
    uint8_t datatype = node->data[0]; --datalen;
    const uint8_t* datap = &node->data[1];
    uint32_t dataoffs = DATAOFFS_NONE;
    if ( datalen == UINT16_MAX || !cgen_data_const( cgen, datap, datalen, true, &dataoffs ) || dataoffs == DATAOFFS_NONE ) {
        return cgen_out_of_data_memory( comp );
    }
    switch ( datatype ) {
        case TOK_STRLIT:
            // generate code to push the data address on the stack then code to load it as string pointer
            if ( !cgen_gen_phpa_d( cgen, dataoffs ) || !cgen_gen_las_d( cgen ) ) {
                return cgen_out_of_code_memory( comp );
            }
            break;
        case TOK_SHLLIT:
            // generate code to push the data address on the stack then code to load it as string pointer and execute it
            if ( !cgen_gen_phpa_d( cgen, dataoffs ) || !cgen_gen_las_d( cgen ) || !cgen_gen_shex( cgen ) ) {
                return cgen_out_of_code_memory( comp );
            }
            break;
        default: // TOK_BRKLIT TOK_BRCLIT
            // NOTE: TOK_BRKLIT is supposed to be the inline assembler -- TODO make this work!
            //       TOK_BRCLIT doesn't have any purpose yet -- TODO define!
            return cgen_not_implemented_yet( comp );
    }
    return true;
}

typedef struct _cbdata_t {
    codegen_t*  cgen;
    compiler_t* comp;
    node_t*     node;       // effectively, the parent node
    uint16_t    count;      // branch counter
    node_t*     found;      // remembered node (variable reference)
} cbdata_t;

static bool from_strlits_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    // put the current string literal on the data stack
    if ( !cgen_from_strlit( pdata->cgen, pdata->comp, node ) ) {
        return false;
    }
    if ( ++pdata->count >= UINT16_C(2) ) {
        // generate CON (concat) instructions after 2 string literals and every new string literal
        if ( !cgen_gen_con( pdata->cgen ) ) {
            return cgen_out_of_code_memory( pdata->comp );
        }
    }
    return true;
}

bool cgen_from_strlits( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_STRLITS ) {
        return cgen_unexpected_node( comp );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    return comp_node_iter_branches( comp, node, &cbdata, from_strlits_cb );
}

static bool from_arraysub_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( pdata->comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype == NT_NUMEXLIST ) {
        return comp_node_iter_branches( pdata->comp, node, pdata, from_arraysub_cb );
    }
    ++pdata->count;
    return cgen_from_numexpr( pdata->cgen, pdata->comp, node );
}

static bool gen_from_arraysub( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    if ( node->numbranches == 1U && node->branches[0] != NODE_NONE && node->branches[0]->type == NT_ARRAYKEY ) {
        // a string subscript (an associative array): the key, then -1 instead of the number of subscripts
        node_t* key = node->branches[0];
        if ( key->numbranches != 1U || !cgen_from_strexpr( cgen, comp, key->branches[0] ) ) {
            return key->numbranches == 1U ? false : cgen_unexpected_node( comp );
        }
        return cgen_gen_phim( cgen, -1 ) || cgen_out_of_code_memory( comp );
    }
    // output code for index expressions
    if ( !comp_node_iter_branches( comp, node, &cbdata, from_arraysub_cb ) ) {
        comp_error( comp, "Internal error (failed to generate code for array subscripts)" );
        return false;
    }
    // output code to put number of expressions on stack
    if ( !cgen_gen_phim( cgen, cbdata.count ) ) {
        return cgen_out_of_code_memory( comp );
    }
    return true;
}

static bool from_fncall_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    if ( node == NODE_NONE ) {  // no arguments
        return true;
    }
    uint8_t nodetype = node->type;
    if ( nodetype == NT_EXPRLIST ) {
        return comp_node_iter_branches( pdata->comp, node, pdata, from_fncall_cb );
    }
    ++pdata->count;
    if ( nodetype == NT_EMPTYARRAYREF ) {
        // an array argument: the variable number of the array (the call makes the parameter that array)
        if ( node->datalen != UINT16_C(3) ) {
            return cgen_unexpected_node( pdata->comp );
        }
        int32_t varoffs = (int32_t)( ( ( (uint16_t) node->data[1] ) << UINT8_C(8) ) | node->data[2] );
        return cgen_gen_phim( pdata->cgen, varoffs ) || cgen_out_of_code_memory( pdata->comp );
    }
    return cgen_from_expr( pdata->cgen, pdata->comp, node );
}

bool cgen_gen_call_args( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    // output code for parameter expressions
    if ( !comp_node_iter_branches( comp, node, &cbdata, from_fncall_cb ) ) {
        comp_error( comp, "Internal error (failed to generate code for function argument expressions)" );
        return false;
    }
    // output code to put number of expressions on stack
    if ( !cgen_gen_phim( cgen, cbdata.count ) ) {
        return cgen_out_of_code_memory( comp );
    }
    return true;
}

static bool gen_from_sysfncall( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    // output code for parameter expressions
    if ( !comp_node_iter_branches( comp, node, &cbdata, from_fncall_cb ) ) {
        comp_error( comp, "Internal error (failed to generate code for function argument expressions)" );
        return false;
    }
    // don't need argument count on stack since it is well-known
    return true;
}

bool cgen_from_varref_rvalue( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // numeric or string variable reference in an rvalue context
    /*
        NT_NUMVARREF        numeric variable reference
        NT_STRVARREF        string  variable reference
            data:
                - 1 byte of type indicator
                - 2 bytes of variable offset
            branches:
                - list of array index expressions
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMVARREF && nodetype != NT_STRVARREF ) {
UNEXP:  return cgen_unexpected_node( comp );
    }
    uint16_t datalen = node->datalen;
    if ( datalen != UINT16_C(3) ) {
        goto UNEXP;
    }
    uint8_t vartype = node->data[0];
    uint16_t varoffs = (uint16_t)( ( ( (uint16_t) node->data[1] ) << UINT8_C(8) ) | node->data[2] );
    uint8_t basetype = vartype & VARTYPEM_BASE;
    if ( vartype & VARTYPEF_ARRAY ) {
        bool (*generator)( codegen_t*, uint16_t ) = 0;
        if ( !gen_from_arraysub( cgen, comp, node ) ) {
            return false;
        }
        switch ( basetype ) {
            case VARTYPEV_FLOAT:
                generator = cgen_gen_rnae;
                break;
            case VARTYPEV_INT:
                generator = cgen_gen_riae;
                break;
            case VARTYPEV_STR:
                generator = cgen_gen_rsae;
                break;
            default:
                break;
        }
        if ( generator == 0 ) {
            goto UNEXP;
        }
        if ( !generator( cgen, varoffs ) ) {
            return cgen_out_of_code_memory( comp );
        }
    } else if ( vartype & VARTYPEF_FUNC ) {
        goto UNEXP;
    } else {
        bool (*generator)( codegen_t*, uint16_t ) = 0;
        switch ( basetype ) {
            case VARTYPEV_FLOAT:
                generator = cgen_gen_rrnv;
                break;
            case VARTYPEV_INT:
                generator = cgen_gen_rriv;
                break;
            case VARTYPEV_STR:
                generator = cgen_gen_rrsv;
                break;
            case VARTYPEV_LABEL:
                generator = cgen_gen_rrlv;
                break;
            default:
                break;
        }
        if ( generator == 0 ) {
            goto UNEXP;
        }
        if ( !generator( cgen, varoffs ) ) {
            return cgen_out_of_code_memory( comp );
        }
    }
    return true;
}

bool cgen_from_usrfncall( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // numeric or string user function call
    /*
        NT_NUMUSRFNCALL     numeric user function call
        NT_STRUSRFNCALL     string user function call
            data:
                - 1 byte of type indicator
                - 2 bytes of variable offset
            branches:
                - argument expression list (can be empty)
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMUSRFNCALL && nodetype != NT_STRUSRFNCALL ) {
UNEXP:  return cgen_unexpected_node( comp );
    }
    uint16_t datalen = node->datalen;
    if ( datalen != UINT16_C(3) ) {
        goto UNEXP;
    }
    uint8_t vartype = node->data[0];
    uint16_t varoffs = (uint16_t)( ( ( (uint16_t) node->data[1] ) << UINT8_C(8) ) | node->data[2] );
    if ( ( vartype & VARTYPEF_FUNC ) == 0 ) {
        goto UNEXP;
    }
    if ( !cgen_check_call_args( comp, varoffs, node ) || !cgen_gen_call_args( cgen, comp, node ) ) {
        return false;
    }
    if ( !cgen_gen_calf( cgen, varoffs ) ) {
        return cgen_out_of_code_memory( comp );
    }
    return true;
}

bool cgen_from_sysfncall( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    /*
        sys-num-fn-1-arg-call := ( TOK_ASC | TOK_VAL | TOK_LEN | TOK_CVI | TOK_CVL | TOK_CVS | TOK_CVD | TOK_KEY ) TOK_LPAREN str-expr TOK_RPAREN |
                                   ( TOK_FRE | TOK_PLAYING | TOK_REMAIN | TOK_EOF | TOK_LOF | TOK_LOC ) TOK_LPAREN num-expr TOK_RPAREN .

        sys-str-fn-2-arg-call := ( TOK_BIN | TOK_QUA | TOK_OCT | TOK_DEC | TOK_HEX ) TOK_STRING TOK_LPAREN num-expr
                                      [ TOK_COMMA num-expr ] TOK_RPAREN |
                                 ( TOK_STR | TOK_CHR | TOK_MKI | TOK_MKL | TOK_MKS | TOK_MKD ) TOK_STRING TOK_LPAREN num-expr TOK_RPAREN |
                                 ( TOK_LEFT | TOK_RIGHT ) TOK_STRING TOK_LPAREN str-expr TOK_COMMA num-expr TOK_RPAREN |
                                 TOK_MID TOK_STRING TOK_LPAREN str-expr TOK_COMMA num-expr [ TOK_COMMA num-expr ] TOK_RPAREN .

        sys-num-fn-arg-call := sys-num-fn-1-arg-call .
        sys-str-fn-arg-call := sys-str-fn-2-arg-call .

        sys-noarg-num-name := TOK_TI .
        sys-noarg-num := sys-noarg-num-name .
        sys-noarg-num-call := sys-no-arg-num .

        sys-noarg-str-name := TOK_INKEY .
        sys-noarg-str := sys-noarg-str-name TOK_STRING .
        sys-noarg-str-call := sys-no-arg-str .

        NT_SYSNUMFUNCARGCALL    numeric system function call with arguments
        NT_SYSSTRFUNCARGCALL    string system function call with arguments
            data:
                - 1 byte of function token (like TOK_VAL)
            branches:
                - 1 or more branches of expression list (depending on function)

        NT_SYSNOARGSTRCALL  system string function call without arguments
        NT_SYSNOARGNUMCALL  system number function call without arguments
            data:
                - 1 byte of function token (like TOK_TI)
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type; bool hasargs = false;
    switch ( nodetype ) {
        case NT_SYSNUMFUNCARGCALL:
        case NT_SYSSTRFUNCARGCALL:
            hasargs = true;
            break;
        case NT_SYSNOARGNUMCALL:
        case NT_SYSNOARGSTRCALL:
            break;
        default:
UNEXP:      return cgen_unexpected_node( comp );
    }
    uint16_t datalen = node->datalen;
    if ( !hasargs && nodetype == NT_SYSNOARGNUMCALL && datalen == UINT16_C(2) && node->data[0] == TOK_XFUNC && node->data[1] == XF_TIMER ) {
        return cgen_gen_math( cgen, 27 ) || cgen_out_of_code_memory( comp );        // TIMER
    }
    if ( !hasargs && nodetype == NT_SYSNOARGNUMCALL && datalen == UINT16_C(2) && node->data[0] == TOK_XFUNC && node->data[1] == XF_REGROUPS ) {
        return cgen_gen_rex( cgen, 3 * 16 ) || cgen_out_of_code_memory( comp );     // REGROUPS
    }
    if ( hasargs && datalen == UINT16_C(2) && node->data[0] == TOK_XFUNC && ( node->data[1] == XF_UBOUND || node->data[1] == XF_LBOUND ) ) {
        // UBOUND(a() [, d]): branches: the NT_EMPTYARRAYREF and the optional dimension
        if ( ( node->numbranches != 1U && node->numbranches != 2U ) || node->branches[0] == NODE_NONE || node->branches[0]->type != NT_EMPTYARRAYREF ||
             node->branches[0]->datalen != UINT16_C(3) ) {
            goto UNEXP;
        }
        uint16_t aoffs = (uint16_t)( ( ( (uint16_t) node->branches[0]->data[1] ) << UINT8_C(8) ) | node->branches[0]->data[2] );
        if ( node->numbranches == 2U ? !cgen_from_numexpr( cgen, comp, node->branches[1] ) : !cgen_gen_phim( cgen, 1 ) ) {
            return node->numbranches == 2U ? false : cgen_out_of_code_memory( comp );
        }
        return ( node->data[1] == XF_LBOUND ? cgen_gen_albd( cgen, aoffs ) : cgen_gen_abnd( cgen, aoffs ) ) || cgen_out_of_code_memory( comp );
    }
    if ( !hasargs && nodetype == NT_SYSNOARGNUMCALL && datalen == UINT16_C(2) && node->data[0] == TOK_XFUNC && node->data[1] == XF_SHELLSTATUS ) {
        return cgen_gen_filx( cgen, 3 ) || cgen_out_of_code_memory( comp );         // SHELLSTATUS
    }
    if ( datalen != UINT16_C(1) && !( hasargs && datalen >= UINT16_C(2) && datalen <= UINT16_C(3) && node->data[0] == TOK_XFUNC ) ) {
        goto UNEXP;
    }
    if ( hasargs && node->numbranches > 0 && !gen_from_sysfncall( cgen, comp, node ) ) {
        return false;
    }
    uint8_t functok = node->data[0];
    if ( functok == TOK_XFUNC && datalen >= UINT16_C(2) ) {     // an extension word (XF_*)
        bool ok = false;
        switch ( node->data[1] ) {
            case XF_MIN:    ok = cgen_gen_mth2( cgen, 1 ); break;
            case XF_MAX:    ok = cgen_gen_mth2( cgen, 2 ); break;
            case XF_ATAN2:  ok = cgen_gen_mth2( cgen, 3 ); break;
            case XF_ROUND:  ok = cgen_gen_mth2( cgen, 4 ); break;
            case XF_READFILE:  ok = cgen_gen_filx( cgen, 0 ); break;
            case XF_EVAL:      ok = cgen_gen_strx( cgen, (uint16_t)( 9 * 16 + node->data[2] ) ); break;
            case XF_UNESCAPE:  ok = cgen_gen_strx( cgen, 8 * 16 + 1 ); break;
            case XF_UPPER: case XF_LOWER: case XF_TRIM: case XF_LTRIM: case XF_RTRIM: case XF_REPLACE: case XF_SEGMENT: case XF_SEGMENTS:
                ok = cgen_gen_strx( cgen, (uint16_t)( ( node->data[1] - XF_UPPER ) * 16 + node->data[2] ) ); break;
            case XF_REMATCH:   ok = cgen_gen_rex( cgen, (uint16_t)( 0 * 16 + node->data[2] ) ); break;
            case XF_REGROUP:   ok = cgen_gen_rex( cgen, (uint16_t)( 1 * 16 + 1 ) ); break;
            case XF_REREPLACE: ok = cgen_gen_rex( cgen, (uint16_t)( 2 * 16 + node->data[2] ) ); break;
            case XF_INSTR:  ok = cgen_gen_insr( cgen, datalen == UINT16_C(3) && node->data[2] ? 1 : 0 ); break;
            case XF_ASN: case XF_ACS: case XF_SINH: case XF_COSH: case XF_TANH: case XF_ASINH: case XF_ACOSH: case XF_ATANH:
                ok = cgen_gen_math( cgen, (uint16_t)( 17 + node->data[1] - XF_ASN ) ); break;     // MATH kinds 17..24
            case XF_CINT:   ok = cgen_gen_math( cgen, 25 ); break;
            case XF_CDBL:   ok = cgen_gen_math( cgen, 26 ); break;
            case XF_SPACE:  ok = cgen_gen_strn( cgen, 2 ); break;
            case XF_STRING: ok = cgen_gen_strn( cgen, datalen == UINT16_C(3) && node->data[2] ? 1 : 0 ); break;
            case XF_JOY:    ok = nodetype == NT_SYSSTRFUNCARGCALL ? cgen_gen_joys( cgen ) : cgen_gen_joyq( cgen ); break;
            case XF_EXISTS: ok = cgen_gen_exst( cgen ); break;
            case XF_CLIPBOARD: ok = cgen_gen_clpg( cgen ); break;
            case XF_FORMAT: ok = cgen_gen_fmts( cgen, datalen == UINT16_C(3) && node->data[2] ? 1 : 0 ); break;
            default:        goto UNEXP;
        }
        return ok || cgen_out_of_code_memory( comp );
    }
    {   // the numeric functions are one instruction with the kind as parameter (its argument is on the stack already)
        uint16_t kind = 0;
        switch ( functok ) {
            case TOK_INT: kind = 1; break;   case TOK_FIX: kind = 2; break;   case TOK_ABS: kind = 3; break;   case TOK_SGN: kind = 4; break;
            case TOK_SQR: kind = 5; break;   case TOK_SIN: kind = 6; break;   case TOK_COS: kind = 7; break;   case TOK_TAN: kind = 8; break;
            case TOK_ATN: kind = 9; break;   case TOK_EXP: kind = 10; break;  case TOK_LOG: kind = 11; break;  case TOK_RND: kind = 12; break;
            case TOK_PI: kind = 13; break;   case TOK_FLOOR: kind = 1; break;  case TOK_CEIL: kind = 14; break;  case TOK_LOG2: kind = 15; break;
            case TOK_LOG10: kind = 16; break;
            default: break;
        }
        if ( kind != 0 ) {
            return cgen_gen_math( cgen, kind ) || cgen_out_of_code_memory( comp );
        }
    }
    bool (*generator)( codegen_t* ) = 0;
    switch ( functok ) {
        case TOK_TI:    generator = cgen_gen_ti; break;
        case TOK_INKEY: generator = cgen_gen_inky; break;
        case TOK_TIME:  return cgen_gen_dtim( cgen, 1 ) || cgen_out_of_code_memory( comp );
        case TOK_DATE:  return cgen_gen_dtim( cgen, 2 ) || cgen_out_of_code_memory( comp );
        case TOK_DATETIME: return cgen_gen_dtim( cgen, 3 ) || cgen_out_of_code_memory( comp );
        case TOK_ASC:   generator = cgen_gen_asc; break;
        case TOK_VAL:   generator = cgen_gen_val; break;
        case TOK_FRE:   generator = cgen_gen_fre; break;
        case TOK_LEN:   generator = cgen_gen_len; break;
        case TOK_BIN:   generator = cgen_gen_bins; break;
        case TOK_QUA:   generator = cgen_gen_quas; break;
        case TOK_OCT:   generator = cgen_gen_octs; break;
        case TOK_HEX:   generator = cgen_gen_hexs; break;
        case TOK_DEC:   generator = cgen_gen_decs; break;
        case TOK_STR:   generator = cgen_gen_strs; break;
        case TOK_CHR:   generator = cgen_gen_chrs; break;
        case TOK_LEFT:  generator = cgen_gen_lfts; break;
        case TOK_RIGHT: generator = cgen_gen_rgts; break;
        case TOK_MID:   generator = cgen_gen_mids; break;
        case TOK_PLAYING: generator = cgen_gen_plng; break;
        case TOK_REMAIN: generator = cgen_gen_rmn; break;
        case TOK_EOF:   generator = cgen_gen_eofn; break;
        case TOK_LOF:   generator = cgen_gen_lofn; break;
        case TOK_LOC:   generator = cgen_gen_locn; break;
        case TOK_INPUT: generator = cgen_gen_inpd; break;
        case TOK_ADDRESS: generator = cgen_gen_adrs; break;
        case TOK_ERR:   generator = nodetype == NT_SYSNOARGNUMCALL ? cgen_gen_errn : cgen_gen_errs; break;
        case TOK_ERL:   generator = cgen_gen_erl; break;
        case TOK_PEEK:  generator = nodetype == NT_SYSSTRFUNCARGCALL ? cgen_gen_peks : cgen_gen_peek; break;
        case TOK_ARGC:  generator = cgen_gen_argc; break;
        case TOK_ARG:   generator = cgen_gen_args; break;
        case TOK_INSTRUMENT: generator = cgen_gen_inss; break;
        case TOK_ENV:   generator = cgen_gen_envs; break;
        case TOK_MKI:   generator = cgen_gen_mki; break;
        case TOK_MKL:   generator = cgen_gen_mkl; break;
        case TOK_MKS:   generator = cgen_gen_mks; break;
        case TOK_MKD:   generator = cgen_gen_mkd; break;
        case TOK_CVI:   generator = cgen_gen_cvi; break;
        case TOK_CVL:   generator = cgen_gen_cvl; break;
        case TOK_CVS:   generator = cgen_gen_cvs; break;
        case TOK_CVD:   generator = cgen_gen_cvd; break;
        case TOK_KEY:   generator = nodetype == NT_SYSSTRFUNCARGCALL ? cgen_gen_keys : cgen_gen_keyd; break;
        default:
            goto UNEXP;
    }
    if ( !generator( cgen ) ) {
        return cgen_out_of_code_memory( comp );
    }
    return true;
}

bool cgen_from_numbaseexpr( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // num-base-expr := num-var-ref | num-lit | num-func-call | num-sub-expr .
    // num-func-call := num-usr-fn-call | sys-num-fn-arg-call | sys-noarg-num-call .
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    switch ( nodetype ) {
        case NT_NUMVARREF:
            return cgen_from_varref_rvalue( cgen, comp, node );
        case NT_NUMLIT:
            return cgen_from_numlit( cgen, comp, node );
        case NT_NUMUSRFNCALL:
            return cgen_from_usrfncall( cgen, comp, node );
        case NT_SYSNUMFUNCARGCALL:
        case NT_SYSNOARGNUMCALL:
            return cgen_from_sysfncall( cgen, comp, node );
        case NT_GFXQUERY:
            return cgen_from_gfxquery( cgen, comp, node );
        default:
            break;
    }
    return cgen_from_numexpr( cgen, comp, node );   // ???
}

bool cgen_from_strbaseexpr( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // str-base-expr := str-var-ref | str-lits | str-func-call .
    // str-func-call := str-usr-fn-call | sys-str-fn-arg-call | sys-noarg-str-call .
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    switch ( nodetype ) {
        case NT_STRVARREF:
            return cgen_from_varref_rvalue( cgen, comp, node );
        case NT_STRLIT:
            return cgen_from_strlit( cgen, comp, node );
        case NT_STRLITS:
            return cgen_from_strlits( cgen, comp, node );
        case NT_STRUSRFNCALL:
            return cgen_from_usrfncall( cgen, comp, node );
        case NT_SYSSTRFUNCARGCALL:
        case NT_SYSNOARGSTRCALL:
            return cgen_from_sysfncall( cgen, comp, node );
        default:
            break;
    }
    return cgen_unexpected_node( comp );
}

static bool from_stradd_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    // put the current string expression on the data stack
    if ( !cgen_from_strbaseexpr( pdata->cgen, pdata->comp, node ) ) {
        return false;
    }
    if ( ++pdata->count >= UINT16_C(2) ) {
        // generate CON (concat) instructions after 2 string literals and every new string literal
        if ( !cgen_gen_con( pdata->cgen ) ) {
            return cgen_out_of_code_memory( pdata->comp );
        }
    }
    return true;
}

bool cgen_from_straddexpr( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // str-add-expr := str-base-expr { TOK_PLUS str-base-expr } .
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_STRADDEXPR ) {
        return cgen_from_strbaseexpr( cgen, comp, node );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    return comp_node_iter_branches( comp, node, &cbdata, from_stradd_cb );
}

static bool from_strexpr_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    // put the first string expression on the data stack
    if ( !cgen_from_straddexpr( pdata->cgen, pdata->comp, node ) ) {
        return false;
    }
    return true;
}

bool cgen_from_strexpr( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // str-expr := str-add-expr .
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype != NT_STREXPR ) {
        return cgen_unexpected_node( comp );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    return comp_node_iter_branches( comp, node, &cbdata, from_strexpr_cb );
}

static bool from_numunary_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    if ( ++pdata->count >= UINT16_C(2) ) {  // not expected to have more than 1 branch
        cgen_unexpected_node( pdata->comp );
        return false;
    }
    // put the current numeric expression on the data stack
    if ( !cgen_from_numbaseexpr( pdata->cgen, pdata->comp, node ) ) {
        return false;
    }
    return true;
}

bool cgen_from_numunaryex( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // num-unary-ex := [ num-unary-op ] num-base-expr .
    // num-unary-op := TOK_MINUS | TOK_PLUS | TOK_NOT .
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMUNARYEX ) {
        return cgen_from_numbaseexpr( cgen, comp, node );
    }
    uint16_t datalen = node->datalen;
    if ( datalen != 1U ) {
UNEXP:  return cgen_unexpected_node( comp );
    }
    uint8_t tok = node->data[0];
    if ( tok != TOK_MINUS && tok != TOK_PLUS && tok != TOK_NOT ) {
        goto UNEXP;
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    if ( !comp_node_iter_branches( comp, node, &cbdata, from_numunary_cb ) ) {
        return false;
    }
    bool (*generator)( codegen_t* ) = 0;
    switch ( tok ) {
        case TOK_MINUS:     generator = cgen_gen_neg; break;
        case TOK_NOT:       generator = cgen_gen_not; break;
        default:            break;
    }
    if ( generator && !generator( cgen ) ) {
        return cgen_out_of_code_memory( comp );
    }
    return true;
}

static bool from_nummult_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    ++pdata->count;
    if ( pdata->count == UINT16_C(1) ) {
        // put the first numeric expression on the data stack
        if ( !cgen_from_numunaryex( pdata->cgen, pdata->comp, node ) ) {
            return false;
        }
    } else {    // NT_OPERATOR node
        //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
        uint8_t nodetype = node->type;
        if ( nodetype != NT_OPERATOR ) {
UNEXP:      return cgen_unexpected_node( pdata->comp );
        }
        uint16_t datalen = node->datalen;
        if ( datalen != 1U ) {
            goto UNEXP;
        }
        uint8_t tok = node->data[0];
        bool (*generator)( codegen_t* ) = 0;
        // num-mult-op  := TOK_MULT | TOK_DIV | TOK_POW .
        switch ( tok ) {
            case TOK_MULT:  generator = cgen_gen_mul; break;
            case TOK_DIV:   generator = cgen_gen_div; break;
            case TOK_POW:   generator = cgen_gen_pow; break;
            case TOK_BACKSL: generator = cgen_gen_idiv; break;
            case TOK_MOD:   generator = cgen_gen_mod; break;
            default:
                break;
        }
        if ( generator == 0 ) {
            goto UNEXP;
        }
        // can safely call myself here since NT_OPERATOR has only one branch
        cbdata_t cbdata = { pdata->cgen, pdata->comp, node, UINT16_C(0) };
        if ( !comp_node_iter_branches( pdata->comp, node, &cbdata, from_nummult_cb ) ) {
            return false;
        }
        // generate the statement to handle the new value pair
        if ( !generator( pdata->cgen ) ) {
            cgen_out_of_code_memory( pdata->comp );
            return false;
        }
    }
    return true;
}

bool cgen_from_nummultex( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // num-mult-op  := TOK_MULT | TOK_DIV | TOK_POW .
    // num-mult-ex  := num-unary-ex { num-mult-op num-unary-ex } .
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMMULTEX ) {
        return cgen_from_numunaryex( cgen, comp, node );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    return comp_node_iter_branches( comp, node, &cbdata, from_nummult_cb );
}

static bool from_numadd_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    ++pdata->count;
    if ( pdata->count == UINT16_C(1) ) {
        // put the first numeric expression on the data stack
        if ( !cgen_from_nummultex( pdata->cgen, pdata->comp, node ) ) {
            return false;
        }
    } else {    // NT_OPERATOR node
        //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
        uint8_t nodetype = node->type;
        if ( nodetype != NT_OPERATOR ) {
UNEXP:      return cgen_unexpected_node( pdata->comp );
        }
        uint16_t datalen = node->datalen;
        if ( datalen != 1U ) {
            goto UNEXP;
        }
        uint8_t tok = node->data[0];
        bool (*generator)( codegen_t* ) = 0;
        // num-add-op   := TOK_PLUS | TOK_MINUS .
        switch ( tok ) {
            case TOK_PLUS:  generator = cgen_gen_add; break;
            case TOK_MINUS: generator = cgen_gen_sub; break;
            default:
                break;
        }
        if ( generator == 0 ) {
            goto UNEXP;
        }
        // can safely call myself here since NT_OPERATOR has only one branch
        cbdata_t cbdata = { pdata->cgen, pdata->comp, node, UINT16_C(0) };
        if ( !comp_node_iter_branches( pdata->comp, node, &cbdata, from_numadd_cb ) ) {
            return false;
        }
        // generate the statement to handle the new value pair
        if ( !generator( pdata->cgen ) ) {
            cgen_out_of_code_memory( pdata->comp );
            return false;
        }
    }
    return true;
}

bool cgen_from_numaddex( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    /*
    num-add-op   := TOK_PLUS | TOK_MINUS .
    num-add-ex   := num-mult-ex { num-add-op num-mult-ex } .
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMADDEX ) {
        return cgen_from_nummultex( cgen, comp, node );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    return comp_node_iter_branches( comp, node, &cbdata, from_numadd_cb );
}

static bool from_numshift_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    ++pdata->count;
    if ( pdata->count == UINT16_C(1) ) {
        // put the first numeric expression on the data stack
        if ( !cgen_from_numaddex( pdata->cgen, pdata->comp, node ) ) {
            return false;
        }
    } else {    // NT_OPERATOR node
        //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
        uint8_t nodetype = node->type;
        if ( nodetype != NT_OPERATOR ) {
UNEXP:      return cgen_unexpected_node( pdata->comp );
        }
        uint16_t datalen = node->datalen;
        if ( datalen != 1U ) {
            goto UNEXP;
        }
        uint8_t tok = node->data[0];
        bool (*generator)( codegen_t* ) = 0;
        // num-shift-op := TOK_LSHIFT | TOK_RSHIFT .
        switch ( tok ) {
            case TOK_LSHIFT: case TOK_SHL: case TOK_ASL:    generator = cgen_gen_lsh; break;
            case TOK_RSHIFT: case TOK_ASR:                  generator = cgen_gen_rsh; break;
            case TOK_SHR:       generator = cgen_gen_ursh; break;
            default:
                break;
        }
        if ( generator == 0 ) {
            goto UNEXP;
        }
        // can safely call myself here since NT_OPERATOR has only one branch
        cbdata_t cbdata = { pdata->cgen, pdata->comp, node, UINT16_C(0) };
        if ( !comp_node_iter_branches( pdata->comp, node, &cbdata, from_numshift_cb ) ) {
            return false;
        }
        // generate the statement to handle the new value pair
        if ( !generator( pdata->cgen ) ) {
            cgen_out_of_code_memory( pdata->comp );
            return false;
        }
    }
    return true;
}

bool cgen_from_numshiftex( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    /*
        num-shift-op := TOK_LSHIFT | TOK_RSHIFT .
        num-shift-ex := num-add-ex [ num-shift-op num-add-ex ] .
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMSHIFTEX ) {
        return cgen_from_numaddex( cgen, comp, node );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    return comp_node_iter_branches( comp, node, &cbdata, from_numshift_cb );
}

static bool from_strcmp_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    ++pdata->count;
    if ( pdata->count == UINT16_C(1) ) {
        // put the first string expression on the data stack
        if ( !cgen_from_strexpr( pdata->cgen, pdata->comp, node ) ) {
            return false;
        }
    } else {    // NT_OPERATOR node
        //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
        uint8_t nodetype = node->type;
        if ( nodetype != NT_OPERATOR ) {
UNEXP:      return cgen_unexpected_node( pdata->comp );
        }
        uint16_t datalen = node->datalen;
        if ( datalen != 1U ) {
            goto UNEXP;
        }
        uint8_t tok = node->data[0];
        bool (*generator)( codegen_t* ) = 0;
        // num-cmp-op := TOK_EQ | TOK_NE | TOK_LE | TOK_GE | TOK_LT | TOK_GT .
        switch ( tok ) {
            case TOK_EQ:    generator = cgen_gen_cseq; break;
            case TOK_NE:    generator = cgen_gen_csne; break;
            case TOK_GE:    generator = cgen_gen_csge; break;
            case TOK_LE:    generator = cgen_gen_csle; break;
            case TOK_GT:    generator = cgen_gen_csgt; break;
            case TOK_LT:    generator = cgen_gen_cslt; break;
            default:
                break;
        }
        if ( generator == 0 ) {
            goto UNEXP;
        }
        // can safely call myself here since NT_OPERATOR has only one branch
        cbdata_t cbdata = { pdata->cgen, pdata->comp, node, UINT16_C(0) };
        if ( !comp_node_iter_branches( pdata->comp, node, &cbdata, from_strcmp_cb ) ) {
            return false;
        }
        // generate the statement to handle the new value pair
        if ( !generator( pdata->cgen ) ) {
            cgen_out_of_code_memory( pdata->comp );
            return false;
        }
    }
    return true;
}

static bool from_numcmp_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    ++pdata->count;
    if ( pdata->count == UINT16_C(1) ) {
        // put the first numeric expression on the data stack
        if ( !cgen_from_numshiftex( pdata->cgen, pdata->comp, node ) ) {
            return false;
        }
    } else {    // NT_OPERATOR node
        //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
        uint8_t nodetype = node->type;
        if ( nodetype != NT_OPERATOR ) {
UNEXP:      return cgen_unexpected_node( pdata->comp );
        }
        uint16_t datalen = node->datalen;
        if ( datalen != 1U ) {
            goto UNEXP;
        }
        uint8_t tok = node->data[0];
        bool (*generator)( codegen_t* ) = 0;
        // num-cmp-op := TOK_EQ | TOK_NE | TOK_LE | TOK_GE | TOK_LT | TOK_GT .
        switch ( tok ) {
            case TOK_EQ:    generator = cgen_gen_cneq; break;
            case TOK_NE:    generator = cgen_gen_cnne; break;
            case TOK_GE:    generator = cgen_gen_cnge; break;
            case TOK_LE:    generator = cgen_gen_cnle; break;
            case TOK_GT:    generator = cgen_gen_cngt; break;
            case TOK_LT:    generator = cgen_gen_cnlt; break;
            default:
                break;
        }
        if ( generator == 0 ) {
            goto UNEXP;
        }
        // can safely call myself here since NT_OPERATOR has only one branch
        cbdata_t cbdata = { pdata->cgen, pdata->comp, node, UINT16_C(0) };
        if ( !comp_node_iter_branches( pdata->comp, node, &cbdata, from_numcmp_cb ) ) {
            return false;
        }
        // generate the statement to handle the new value pair
        if ( !generator( pdata->cgen ) ) {
            cgen_out_of_code_memory( pdata->comp );
            return false;
        }
    }
    return true;
}

bool cgen_from_numcmpex( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    /*
        num-cmp-op   := TOK_EQ | TOK_NE | TOK_LE | TOK_GE | TOK_LT | TOK_GT .
        num-cmp-ex   := num-shift-ex [ num-cmp-op num-shift-ex ] |
                        str-expr num-cmp-op str-expr .
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMCMPEX && nodetype != NT_STRCMPEX ) {
        return cgen_from_numshiftex( cgen, comp, node );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    if ( nodetype == NT_STRCMPEX ) {
        return comp_node_iter_branches( comp, node, &cbdata, from_strcmp_cb );
    }
    return comp_node_iter_branches( comp, node, &cbdata, from_numcmp_cb );
}

static bool from_numand_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    ++pdata->count;
    if ( pdata->count == UINT16_C(1) ) {
        // put the first numeric expression on the data stack
        if ( !cgen_from_numcmpex( pdata->cgen, pdata->comp, node ) ) {
            return false;
        }
    } else {    // NT_OPERATOR node
        //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
        uint8_t nodetype = node->type;
        if ( nodetype != NT_OPERATOR ) {
UNEXP:      return cgen_unexpected_node( pdata->comp );
        }
        uint16_t datalen = node->datalen;
        if ( datalen != 1U ) {
            goto UNEXP;
        }
        uint8_t tok = node->data[0];
        bool (*generator)( codegen_t* ) = 0;
        // num-and-op   := TOK_AND | TOK_NAND .
        switch ( tok ) {
            case TOK_AND:   generator = cgen_gen_and; break;
            case TOK_NAND:  generator = cgen_gen_nand; break;
            default:
                break;
        }
        if ( generator == 0 ) {
            goto UNEXP;
        }
        // can safely call myself here since NT_OPERATOR has only one branch
        cbdata_t cbdata = { pdata->cgen, pdata->comp, node, UINT16_C(0) };
        if ( !comp_node_iter_branches( pdata->comp, node, &cbdata, from_numand_cb ) ) {
            return false;
        }
        // generate the statement to handle the new value pair
        if ( !generator( pdata->cgen ) ) {
            cgen_out_of_code_memory( pdata->comp );
            return false;
        }
    }
    return true;
}

bool cgen_from_numandex( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    /*
        num-and-op   := TOK_AND | TOK_NAND .
        num-and-ex   := num-cmp-ex { num-and-op num-cmp-ex } .
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMANDEX ) {
        return cgen_from_numcmpex( cgen, comp, node );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    return comp_node_iter_branches( comp, node, &cbdata, from_numand_cb );
}

static bool from_numor_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    ++pdata->count;
    if ( pdata->count == UINT16_C(1) ) {
        // put the first numeric expression on the data stack
        if ( !cgen_from_numandex( pdata->cgen, pdata->comp, node ) ) {
            return false;
        }
    } else {    // NT_OPERATOR node
        //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
        uint8_t nodetype = node->type;
        if ( nodetype != NT_OPERATOR ) {
UNEXP:      return cgen_unexpected_node( pdata->comp );
        }
        uint16_t datalen = node->datalen;
        if ( datalen != 1U ) {
            goto UNEXP;
        }
        uint8_t tok = node->data[0];
        bool (*generator)( codegen_t* ) = 0;
        // num-or-op := TOK_OR | TOK_XOR | TOK_NOR | TOK_XNOR .
        switch ( tok ) {
            case TOK_OR:   generator = cgen_gen_or; break;
            case TOK_XOR: case TOK_NEQV:  generator = cgen_gen_xor; break;
            case TOK_NOR:  generator = cgen_gen_nor; break;
            case TOK_XNOR: case TOK_EQV:  generator = cgen_gen_xnor; break;
            case TOK_IMP:  generator = cgen_gen_imp; break;
            case TOK_NIMP: generator = cgen_gen_nimp; break;
            default:
                break;
        }
        if ( generator == 0 ) {
            goto UNEXP;
        }
        // can safely call myself here since NT_OPERATOR has only one branch
        cbdata_t cbdata = { pdata->cgen, pdata->comp, node, UINT16_C(0) };
        if ( !comp_node_iter_branches( pdata->comp, node, &cbdata, from_numor_cb ) ) {
            return false;
        }
        // generate the statement to handle the new value pair
        if ( !generator( pdata->cgen ) ) {
            cgen_out_of_code_memory( pdata->comp );
            return false;
        }
    }
    return true;
}

bool cgen_from_numorex( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    /*
        num-or-op    := TOK_OR | TOK_XOR | TOK_NOR | TOK_XNOR .
        num-or-ex    := num-and-ex { num-or-op num-and-ex } .
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMOREX ) {
        return cgen_from_numandex( cgen, comp, node );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    return comp_node_iter_branches( comp, node, &cbdata, from_numor_cb );
}

static bool from_numexpr_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    // put the first numeric expression on the data stack
    if ( !cgen_from_numorex( pdata->cgen, pdata->comp, node ) ) {
        return false;
    }
    return true;
}

bool cgen_from_numexpr( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // num-expr     := num-or-ex .
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMEXPR ) {
        return cgen_unexpected_node( comp );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    return comp_node_iter_branches( comp, node, &cbdata, from_numexpr_cb );
}

bool cgen_from_expr( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // expr := num-expr | str-expr .
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype == NT_STREXPR ) {
        return cgen_from_strexpr( cgen, comp, node );
    }
    if ( nodetype == NT_NUMEXPR ) {
        return cgen_from_numexpr( cgen, comp, node );
    }
    if ( nodetype == NT_NUMLIT ) {  // the parser supplies the default of an optional argument as a literal
        return cgen_from_numlit( cgen, comp, node );
    }
    return cgen_unexpected_node( comp );
}

static bool from_exprlist_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    // put the expressions on the data stack in order
    if ( node == NODE_NONE ) {
        return cgen_bad_node( pdata->comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype == NT_STREXPR ) {
        return cgen_from_strexpr( pdata->cgen, pdata->comp, node );
    }
    if ( nodetype == NT_NUMEXPR ) {
        return cgen_from_numexpr( pdata->cgen, pdata->comp, node );
    }
    return cgen_unexpected_node( pdata->comp );
}

bool cgen_from_exprlist( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype == NT_STREXPR ) {
        return cgen_from_strexpr( cgen, comp, node );
    }
    if ( nodetype == NT_NUMEXPR ) {
        return cgen_from_numexpr( cgen, comp, node );
    }
    if ( nodetype == NT_EXPRLIST ) {
        cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
        if ( !comp_node_iter_branches( comp, node, &cbdata, from_exprlist_cb ) ) {
            return false;
        }
        return true;
    }
    return cgen_unexpected_node( comp );
}

static bool from_savestmt_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    // put the first string expression on the data stack
    if ( !cgen_from_strexpr( pdata->cgen, pdata->comp, node ) ) {
        return false;
    }
    return true;
}

bool cgen_from_savestmt( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // save-stmt := SAVE str-expr [ TOK_COMMA TOK_NUMIDENT ] .
    /*
        NT_SAVESTMT     SAVE statement
            data:
                - n bytes of save mode (optional)
            branches:
                - 1 branch of string expression
            immediate processing:
                - the SAVE statement is special b/c it uses an identifier as optional second parameter
                  denoting save mode (A for ASCII, B (default) for binary)
                - the file name need not be a string literal
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }

    uint8_t nodetype = node->type;
    if ( nodetype != NT_SAVESTMT ) {
        return cgen_unexpected_node( comp );
    }

    // emit data field as an instruction to load a string to the stack
    uint16_t datalen  = node->datalen;
    uint32_t optoffs  = DATAOFFS_NONE;
    if ( datalen == UINT16_MAX || !cgen_data_const( cgen, node->data, datalen, true, &optoffs ) || optoffs == DATAOFFS_NONE ) {
        return cgen_out_of_data_memory( comp );
    }
    if ( !cgen_gen_phim( cgen, (int32_t) optoffs ) || !cgen_gen_las_d( cgen ) ) {
        return cgen_out_of_code_memory( comp );
    }

    // create code to push file name on stack as a string
    // (no branch: SAVE without a name, the host takes the name of the last LOAD or SAVE; parameter 1 of the instruction)
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    if ( node->numbranches > 0 && !comp_node_iter_branches( comp, node, &cbdata, from_savestmt_cb ) ) {
        return false;
    }

    // create code to run the SAVE statement
    if ( !cgen_gen_save( cgen, node->numbranches == 0 ) ) {
        return cgen_out_of_code_memory( comp );
    }

    return true;
}

static bool from_chanspec_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    // put the first numeric expression on the data stack
    if ( !cgen_from_numexpr( pdata->cgen, pdata->comp, node ) ) {
        return false;
    }
    return true;
}

bool cgen_from_chanspec( codegen_t* cgen, compiler_t* comp, node_t* node, bool (*generator)( codegen_t* ) ) {
    /*
        chan-spec := TOK_LATTICE num-expr .

        NT_CHANSPEC     channel specifier
            branches:
                - 1 branch of numeric expression
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_CHANSPEC ) {
        return cgen_unexpected_node( comp );
    }
    // create code to push file number on stack
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    if ( !comp_node_iter_branches( comp, node, &cbdata, from_chanspec_cb ) ) {
        return false;
    }
    // create instruction that uses the file number
    if ( !generator( cgen ) ) {
        return cgen_out_of_code_memory( comp );
    }
    return true;
}

#define PRTARGV_NUMEXPR UINT16_C(0X0001)
#define PRTARGV_STREXPR UINT16_C(0X0002)
#define PRTARGV_STMT    UINT16_C(0X0003)        // (with both type bits) a statement in the list: AT( x, y )
#define PRTARGM_TYPE    UINT16_C(0X0003)
#define PRTARGV_SEMIC   UINT16_C(0X0004)
#define PRTARGV_COMMA   UINT16_C(0X0008)
#define PRTARGM_SEP     UINT16_C(0X000C)

static bool from_printarg_cb( void* param, node_t* node ) {
    /*
        NT_PRINTARG     print argument
            branches:
                - 1 branch of expression
                - 1 optional branch of separator
    */
    cbdata_t* pdata = (cbdata_t*) param;
    if ( node == NODE_NONE ) {  // optional separator not present
        return true;
    }
    uint8_t nodetype = node->type; uint16_t datalen;
    switch ( nodetype ) {
        case NT_STREXPR:
            if ( !cgen_from_strexpr( pdata->cgen, pdata->comp, node ) ) {
                return false;
            }
            pdata->count |= PRTARGV_STREXPR;
            return true;
        case NT_NUMEXPR:
            if ( !cgen_from_numexpr( pdata->cgen, pdata->comp, node ) ) {
                return false;
            }
            pdata->count |= PRTARGV_NUMEXPR;
            return true;
        case NT_GFXSTMT:                // AT( x, y ): a LOCATE inside the print list
            if ( pdata->cgen->printchan ) {
                comp_error( pdata->comp, "AT works on the screen only (not with PRINT #)" );
                return false;
            }
            if ( !cgen_from_gfxstmt( pdata->cgen, pdata->comp, node ) ) {
                return false;
            }
            pdata->count |= PRTARGV_STMT;
            return true;
        case NT_PRINTSEP:
            datalen = node->datalen;
            if ( datalen == 1U ) {
                if ( node->data[0] == ';' ) {
                    pdata->count |= PRTARGV_SEMIC;
                    return true;
                } else if ( node->data[0] == ',' ) {
                    pdata->count |= PRTARGV_COMMA;
                    return true;
                }
            }
            break;
        default:
            break;
    }
    return cgen_unexpected_node( pdata->comp );
}

bool cgen_from_printarg( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // print-arg := expr [ print-sep ] .
    /*
        NT_PRINTSEP     print separator
            data:
                - 1 byte of separator token

        NT_PRINTARG     print argument
            branches:
                - 1 branch of expression
                - 1 optional branch of separator
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_PRINTARG ) {
UNEXP:  return cgen_unexpected_node( comp );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    if ( !comp_node_iter_branches( comp, node, &cbdata, from_printarg_cb ) ) {
        return false;
    }
    uint16_t param = cbdata.count & PRTARGM_SEP;
    if ( cgen->writemode ) {
        param |= PRTARG_WRITE;
    }
    if ( cgen->usingmode ) {
        param |= PRTARG_USING;
    }
    bool  hasparam = param ? true : false;
    switch ( cbdata.count & PRTARGM_TYPE ) {
        case PRTARGV_STMT:
            return true;                // AT: nothing is printed, the separator after it changes nothing
        case PRTARGV_STREXPR:
            if ( !cgen_gen_pstr( cgen, hasparam, param ) ) {
                return cgen_out_of_code_memory( comp );
            }
            return true;
        case PRTARGV_NUMEXPR:
            if ( !cgen_gen_pnum( cgen, hasparam, param ) ) {
                return cgen_out_of_code_memory( comp );
            }
            return true;
        default:
            break;
    }
    goto UNEXP;
}

static bool from_printarglist_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    // evaluate all the print arguments
    if ( !cgen_from_printarg( pdata->cgen, pdata->comp, node ) ) {
        return false;
    }
    return true;
}

bool cgen_from_printarglist( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    /*
        print-arg := expr [ print-sep ] .
        print-arg-list := print-arg { print-arg } .

        NT_PRINTSEP     print separator
            data:
                - 1 byte of separator token

        NT_PRINTARG     print argument
            branches:
                - 1 branch of expression
                - 1 optional branch of separator

        NT_PRINTARGLIST     print argument
            branches:
                - 2 or more branches of print arguments
            immediate processing:
                - generated only if there's more than one print argument
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_PRINTARGLIST ) {
        return cgen_unexpected_node( comp );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    if ( !comp_node_iter_branches( comp, node, &cbdata, from_printarglist_cb ) ) {
        return false;
    }
    return true;
}

static bool from_printstmt_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    /*
        NT_CHANSPEC     channel specifier
            branches:
                - 1 branch of numeric expression

        NT_PRINTARG     print argument
            branches:
                - 1 branch of expression
                - 1 optional branch of separator

        NT_PRINTARGLIST     print argument
            branches:
                - 2 or more branches of print arguments
            immediate processing:
                - generated only if there's more than one print argument
    */
    if ( node == NODE_NONE ) {  // optional channel and/or argument list not present
        return true;
    }
    uint8_t nodetype = node->type;
    if ( nodetype == NT_CHANSPEC ) {
        if ( !cgen_from_chanspec( pdata->cgen, pdata->comp, node, cgen_gen_pchn ) ) {
            return false;
        }
    } else if ( nodetype == NT_PRINTARG ) {
        pdata->count = UINT16_C(1);
        if ( !cgen_from_printarg( pdata->cgen, pdata->comp, node ) ) {
            return false;
        }
    } else if ( nodetype == NT_PRINTARGLIST ) {
        pdata->count = UINT16_C(1);
        if ( !cgen_from_printarglist( pdata->cgen, pdata->comp, node ) ) {
            return false;
        }
    } else {
        return cgen_unexpected_node( pdata->comp );
    }
    return true;
}

bool cgen_gen_channel0( codegen_t* cgen, compiler_t* comp ) {
    // PCHN is sticky in the VM, so statements without a channel specifier select channel 0 explicitly
    if ( !cgen_push_number( cgen, comp, 0.0 ) ) {
        return false;
    }
    return cgen_gen_pchn( cgen ) || cgen_out_of_code_memory( comp );
}

bool cgen_from_printstmt( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    /*
    chan-spec := TOK_LATTICE num-expr .
    print-sep := TOK_COMMA | TOK_SEMIC .
    print-arg := expr [ print-sep ] .
    print-arg-list := print-arg { print-arg } .
    print-stmt := TOK_PRINT [ chan-spec TOK_COMMA ] [ print-arg-list ] .

        NT_CHANSPEC     channel specifier
            branches:
                - 1 branch of numeric expression

        NT_PRINTSEP     print separator
            data:
                - 1 byte of separator token

        NT_PRINTARG     print argument
            branches:
                - 1 branch of expression
                - 1 optional branch of separator

        NT_PRINTARGLIST     print argument
            branches:
                - 2 or more branches of print arguments
            immediate processing:
                - generated only if there's more than one print argument

        NT_PRINTSTMT    print statement
            branches:
                - 1 optional branch of channel info
                - 1 optional branch of print argument list
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_PRINTSTMT ) {
        return cgen_unexpected_node( comp );
    }
    if ( ( node->numbranches < 1U || node->branches[0] == NODE_NONE ) && !cgen_gen_channel0( cgen, comp ) ) {
        return false;
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    bool usingmode = node->datalen >= UINT16_C(2) && node->data[1] == 1;
    cgen->writemode = node->datalen >= UINT16_C(1) && node->data[0] == 1;
    cgen->usingmode = usingmode;
    cgen->printchan = node->numbranches >= 1U && node->branches[0] != NODE_NONE;
    bool argsok = true;
    for ( uint8_t b = 0; argsok && b < node->numbranches; ++b ) {
        node_t* br = node->branches[b];
        if ( b == 1U ) {                    // PRINT USING: the format string is evaluated after the channel, before the arguments
            if ( usingmode ) {
                if ( br == NODE_NONE || br->type != NT_STREXPR ) {
                    comp_error( comp, "String expression expected as the USING format" );
                    argsok = false;
                } else {
                    argsok = cgen_from_strexpr( cgen, comp, br ) && ( cgen_gen_pusg( cgen, UINT16_C(0) ) || cgen_out_of_code_memory( comp ) );
                }
            }
            continue;
        }
        argsok = from_printstmt_cb( &cbdata, br );
    }
    cgen->writemode = false;
    cgen->usingmode = false;
    cgen->printchan = false;
    if ( !argsok ) {
        return false;
    }
    if ( usingmode ) {
        // prints the text behind the last field (before the newline, if the last value had no separator, it was printed already)
        return cgen_gen_pusg( cgen, UINT16_C(1) ) || cgen_out_of_code_memory( comp );
    }
    if ( cbdata.count == UINT16_C(0) ) {
        // no arguments: just print a newline, by printing an empty string
        uint32_t dataoffs = DATAOFFS_NONE;
        if ( !cgen_data_const( cgen, 0, 0, true, &dataoffs ) || dataoffs == DATAOFFS_NONE ) {
            return cgen_out_of_data_memory( comp );
        }
        if ( !cgen_gen_phpa_d( cgen, dataoffs ) || !cgen_gen_las_d( cgen ) || !cgen_gen_pstr( cgen, false, UINT16_C(0) ) ) {
            return cgen_out_of_code_memory( comp );
        }
    }
    return true;
}

bool cgen_from_varref_lvalue( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // numeric or string variable reference in an lvalue context
    /*
        NT_NUMVARREF        numeric variable reference
        NT_STRVARREF        string  variable reference
            data:
                - 1 byte of type indicator
                - 2 bytes of variable offset
            branches:
                - list of array index expressions
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMVARREF && nodetype != NT_STRVARREF ) {
UNEXP:  return cgen_unexpected_node( comp );
    }
    uint16_t datalen = node->datalen;
    if ( datalen != UINT16_C(3) ) {
        goto UNEXP;
    }
    uint8_t vartype = node->data[0];
    uint16_t varoffs = (uint16_t)( ( ( (uint16_t) node->data[1] ) << UINT8_C(8) ) | node->data[2] );
    uint8_t basetype = vartype & VARTYPEM_BASE;
    if ( vartype & VARTYPEF_ARRAY ) {
        bool (*generator)( codegen_t*, uint16_t ) = 0;
        if ( !gen_from_arraysub( cgen, comp, node ) ) {
            return false;
        }
        switch ( basetype ) {
            case VARTYPEV_FLOAT:
                generator = cgen_gen_wnae;
                break;
            case VARTYPEV_INT:
                generator = cgen_gen_wiae;
                break;
            case VARTYPEV_STR:
                generator = cgen_gen_wsae;
                break;
            default:
                break;
        }
        if ( generator == 0 ) {
            goto UNEXP;
        }
        if ( !generator( cgen, varoffs ) ) {
            return cgen_out_of_code_memory( comp );
        }
    } else if ( vartype & VARTYPEF_FUNC ) {
        goto UNEXP;
    } else {
        bool (*generator)( codegen_t*, uint16_t ) = 0;
        switch ( basetype ) {
            case VARTYPEV_FLOAT:
                generator = cgen_gen_wrnv;
                break;
            case VARTYPEV_INT:
                generator = cgen_gen_wriv;
                break;
            case VARTYPEV_STR:
                generator = cgen_gen_wrsv;
                break;
            case VARTYPEV_LABEL:
                generator = cgen_gen_wrlv;
                break;
            default:
                break;
        }
        if ( generator == 0 ) {
            goto UNEXP;
        }
        if ( !generator( cgen, varoffs ) ) {
            return cgen_out_of_code_memory( comp );
        }
    }
    return true;
}

static bool from_numassign_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    /*
        NT_NUMASSIGN    numeric assignment
            branches:
                - 1 branch of numeric variable reference
                - 1 branch of numeric expression
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( pdata->comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype == NT_NUMVARREF ) {
        // remember the numvarref node
        pdata->found = node;
        return true;
    } else if ( nodetype == NT_NUMEXPR ) {
        // evaluate the numeric expression first
        if ( !cgen_from_numexpr( pdata->cgen, pdata->comp, node ) ) {
            return false;
        }
    } else {
        return cgen_unexpected_node( pdata->comp );
    }
    return true;
}

bool cgen_from_numassign( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // num-assign := num-var-ref TOK_EQ num-expr .
    /*
        NT_NUMASSIGN    numeric assignment
            branches:
                - 1 branch of numeric variable reference
                - 1 branch of numeric expression
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMASSIGN ) {
UNEXP:  return cgen_unexpected_node( comp );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0), NODE_NONE };
    if ( !comp_node_iter_branches( comp, node, &cbdata, from_numassign_cb ) ) {
        return false;
    }
    if ( cbdata.found == NODE_NONE ) {  // didn't have variable reference node?!
        goto UNEXP;
    }
    if ( !cgen_from_varref_lvalue( cgen, comp, cbdata.found ) ) {
        return false;
    }
    return true;
}

static bool from_strassign_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    /*
        NT_STRASSIGN    string assignment
            branches:
                - 1 branch of string variable reference
                - 1 branch of string expression
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( pdata->comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype == NT_STRVARREF ) {
        // remember the strvarref node
        pdata->found = node;
        return true;
    } else if ( nodetype == NT_STREXPR ) {
        // evaluate the string expression first
        if ( !cgen_from_strexpr( pdata->cgen, pdata->comp, node ) ) {
            return false;
        }
    } else {
        return cgen_unexpected_node( pdata->comp );
    }
    return true;
}

bool cgen_from_strassign( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // str-assign := str-var-ref TOK_EQ num-expr .
    /*
        NT_STRASSIGN    string assignment
            branches:
                - 1 branch of string variable reference
                - 1 branch of string expression
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    if ( nodetype != NT_STRASSIGN ) {
UNEXP:  return cgen_unexpected_node( comp );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0), NODE_NONE };
    if ( !comp_node_iter_branches( comp, node, &cbdata, from_strassign_cb ) ) {
        return false;
    }
    if ( cbdata.found == NODE_NONE ) {  // didn't have variable reference node?!
        goto UNEXP;
    }
    if ( !cgen_from_varref_lvalue( cgen, comp, cbdata.found ) ) {
        return false;
    }
    return true;
}

bool cgen_from_substrassign( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // substr-assign := substr-op TOK_STRING TOK_LPAREN expr-list TOK_RPAREN TOK_EQ str-expr .
    /*
        NT_SUBSTRASSIGN     substring assignment
            data:
                - 1 byte of substring operator
            branches:
                - 1 branch of expression list: the string variable (or array element), then the numeric arguments
                - 1 branch of string expression
        Code: <string expression> <arguments> [ <default length> ] <subscripts> <ndim>  SLFT/SRGT/SMID varoffs
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    if ( node->type != NT_SUBSTRASSIGN || node->datalen != UINT16_C(1) || node->numbranches != 2U ) {
        return cgen_unexpected_node( comp );
    }
    uint8_t tok = node->data[0];
    node_t* exprlist = node->branches[0];
    node_t* strexpr  = node->branches[1];
    if ( exprlist == NODE_NONE || strexpr == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    // the items of the expression list: the target and the arguments
    node_t* single = exprlist;
    node_t** items = exprlist->type == NT_EXPRLIST ? exprlist->branches : &single;
    size_t numitems = exprlist->type == NT_EXPRLIST ? exprlist->numbranches : 1U;
    bool (*generator)( codegen_t*, uint16_t ) = 0;
    size_t minitems = 2U, maxitems = 2U;
    switch ( tok ) {
        case TOK_LEFT:  generator = cgen_gen_slft; break;
        case TOK_RIGHT: generator = cgen_gen_srgt; break;
        case TOK_MID:   generator = cgen_gen_smid; maxitems = 3U; break;
        default:        return cgen_unexpected_node( comp );
    }
    if ( numitems < minitems || numitems > maxitems ) {
        comp_error( comp, "Wrong number of arguments for substring assignment" );
        return false;
    }
    // the target must be a string variable or an element of a string array
    node_t* target = items[0];
    if ( target == NODE_NONE || target->type != NT_STREXPR || target->numbranches != 1U ||
         target->branches[0] == NODE_NONE || target->branches[0]->type != NT_STRVARREF ) {
        comp_error( comp, "String variable expected in substring assignment" );
        return false;
    }
    node_t* varref = target->branches[0];
    if ( varref->datalen != UINT16_C(3) ) {
        return cgen_unexpected_node( comp );
    }
    uint8_t  vartype = varref->data[0];
    uint16_t varoffs = (uint16_t)( ( ( (uint16_t) varref->data[1] ) << UINT8_C(8) ) | varref->data[2] );
    if ( ( vartype & VARTYPEF_FUNC ) != 0 ) {
        return cgen_unexpected_node( comp );
    }
    // the new characters, then the numeric arguments
    if ( !cgen_from_strexpr( cgen, comp, strexpr ) ) {
        return false;
    }
    for ( size_t i=1; i < numitems; ++i ) {
        if ( items[i] == NODE_NONE || items[i]->type != NT_NUMEXPR ) {
            comp_error( comp, "Numeric expression expected in substring assignment" );
            return false;
        }
        if ( !cgen_from_numexpr( cgen, comp, items[i] ) ) {
            return false;
        }
    }
    if ( tok == TOK_MID && numitems == 2U && !cgen_gen_phim( cgen, -1 ) ) {    // no length: the rest of the string
        return cgen_out_of_code_memory( comp );
    }
    // the subscripts, if the target is an array element; the number of subscripts is 0 for a regular variable
    if ( vartype & VARTYPEF_ARRAY ) {
        if ( !gen_from_arraysub( cgen, comp, varref ) ) {
            return false;
        }
    } else if ( !cgen_gen_phim( cgen, 0 ) ) {
        return cgen_out_of_code_memory( comp );
    }
    if ( !generator( cgen, varoffs ) ) {
        return cgen_out_of_code_memory( comp );
    }
    return true;
}

bool cgen_from_anyassign( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // any-assign := num-assign | substr-assign | str-assign .
    //  [ NT_ANYASSIGN - not generated ]
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    uint8_t nodetype = node->type;
    switch ( nodetype ) {
        case NT_NUMASSIGN:      return cgen_from_numassign( cgen, comp, node );
        case NT_SUBSTRASSIGN:   return cgen_from_substrassign( cgen, comp, node );
        case NT_STRASSIGN:      return cgen_from_strassign( cgen, comp, node );
        default:                break;
    }
    return cgen_unexpected_node( comp );
}

static bool from_assignlist_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    return cgen_from_anyassign( pdata->cgen, pdata->comp, node );
}

bool cgen_from_assignlist( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // assign-list := any-assign { TOK_COMMA any-assign } .
    /*
        NT_ASSIGNLIST       assignment list
            branches:
                - 2 or more branches of assignment expressions
            immediate processing:
                - not generated if there's only one assignment expression
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    switch ( nodetype ) {
        case NT_NUMASSIGN: case NT_SUBSTRASSIGN: case NT_STRASSIGN:
            return cgen_from_anyassign( cgen, comp, node );
        case NT_ASSIGNLIST: {
            cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
            if ( !comp_node_iter_branches( comp, node, &cbdata, from_assignlist_cb ) ) {
                return false;
            }
            return true;
        }
        default:
            break;
    }
    return cgen_unexpected_node( comp );
}

static bool from_letstmt_cb( void* param, node_t* node ) {
    cbdata_t* pdata = (cbdata_t*) param;
    return cgen_from_assignlist( pdata->cgen, pdata->comp, node );
}

bool cgen_from_letstmt( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // let-stmt := [ TOK_LET ] assign-list .
    /*
        NT_LETSTMT      LET statement
            branches:
                - 1 branch of assignment list
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype != NT_LETSTMT ) {
        return cgen_unexpected_node( comp );
    }
    cbdata_t cbdata = { cgen, comp, node, UINT16_C(0) };
    if ( !comp_node_iter_branches( comp, node, &cbdata, from_letstmt_cb ) ) {
        return false;
    }
    return true;
}

// NOT necessary, b/c compiler already creates array variables
// array-dim-decl := num-expr-list | TOK_DYNAMIC | TOK_ASSOC .
// array-decl := any-base-var-ref TOK_LPAREN array-dim-decl TOK_RPAREN .
// array-decl-list := array-decl { TOK_COMMA array-decl } .

bool cgen_from_erasestmt( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    /*
        NT_ERASESTMT    ERASE statement
            branches:
                - 1 branch of empty array reference list (or a single reference)

        NT_EMPTYARRAYREF    empty array reference, needed for ERASE statement
            data:
                - 1 byte of type indicator, 2 bytes of variable offset
    */
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    if ( node->type != NT_ERASESTMT || node->numbranches != 1U || node->branches[0] == NODE_NONE ) {
        return cgen_unexpected_node( comp );
    }
    node_t* refs = node->branches[0];
    node_t* single = refs;
    node_t** items = refs->type == NT_EMPTYARRAYREFLIST ? refs->branches : &single;
    size_t numitems = refs->type == NT_EMPTYARRAYREFLIST ? refs->numbranches : 1U;
    for ( size_t i=0; i < numitems; ++i ) {
        node_t* ref = items[i];
        if ( ref == NODE_NONE || ref->type != NT_EMPTYARRAYREF || ref->datalen != UINT16_C(3) ) {
            return cgen_unexpected_node( comp );
        }
        uint16_t varoffs = (uint16_t)( ( ( (uint16_t) ref->data[1] ) << UINT8_C(8) ) | ref->data[2] );
        if ( !cgen_gen_eras( cgen, varoffs ) ) {
            return cgen_out_of_code_memory( comp );
        }
    }
    return true;
}

// -- statements and program --------------------------------------------------

static bool cgen_from_stmt_node( codegen_t* cgen, compiler_t* comp, node_t* node );

bool cgen_find_stmt( const codegen_t* cgen, uint32_t pc, uint32_t* pstart, uint32_t* pend ) {
    // the last entry that starts at or before pc, then back to one that contains it
    size_t lo = 0, hi = cgen->numstmts;
    while ( lo < hi ) {
        size_t mid = lo + ( hi - lo ) / 2U;
        if ( cgen->stmts[mid].start <= pc ) {
            lo = mid + 1U;
        } else {
            hi = mid;
        }
    }
    while ( lo > 0 ) {
        const cgen_stmtaddr_t* st = &cgen->stmts[ --lo ];
        if ( pc < st->end ) {
            *pstart = st->start;
            *pend   = st->end;
            return true;
        }
    }
    return false;
}

bool cgen_from_stmt( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // every statement gets an entry in the table of statement addresses (RESUME)
    if ( !cgen_grow( (void**) &cgen->stmts, &cgen->numstmts, &cgen->maxstmts, sizeof(cgen_stmtaddr_t) ) ) {
        comp_error( comp, "Out of memory" );
        return false;
    }
    size_t index = cgen->numstmts++;
    cgen->stmts[index].start = cgen->codesize;
    cgen->stmts[index].end   = UINT32_MAX;
    bool ok = cgen_from_stmt_node( cgen, comp, node );
    cgen->stmts[index].end = cgen->codesize;
    return ok;
}

static bool cgen_from_stmt_node( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    if ( node == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    switch ( node->type ) {
        case NT_LETSTMT:    return cgen_from_letstmt( cgen, comp, node );
        case NT_PRINTSTMT:  return cgen_from_printstmt( cgen, comp, node );
        case NT_SAVESTMT:   return cgen_from_savestmt( cgen, comp, node );
        case NT_LIBRARYSTMT:
                            return cgen_gen_nop( cgen ) || cgen_out_of_code_memory( comp );    // a declaration: nothing happens at run time
        case NT_LOADLIBSTMT:
            if ( comp->iter.hdr.lineno == LINENO_NONE ) {
                comp_error( comp, "LOAD LIBRARY belongs in a program (RUN loads the libraries a program names)" );
                return false;
            }
            return cgen_gen_nop( cgen ) || cgen_out_of_code_memory( comp );
        case NT_LIBRARIESSTMT: return cgen_from_librariesstmt( cgen, comp, node );
        case NT_LOADSTMT:   return cgen_from_loadstmt( cgen, comp, node );
        case NT_RUNSTMT:    return cgen_from_runstmt( cgen, comp, node );
        case NT_LISTSTMT:   return cgen_from_liststmt( cgen, comp, node );
        case NT_NEWSTMT:    return cgen_from_newstmt( cgen, comp, node );
        case NT_CLEARSTMT:  return cgen_from_clearstmt( cgen, comp, node );
        case NT_DELETESTMT: return cgen_from_deletestmt( cgen, comp, node );
        case NT_RENUMSTMT:  return cgen_from_renumstmt( cgen, comp, node );
        case NT_EDITSTMT:   return cgen_from_editstmt( cgen, comp, node );
        case NT_MONITORSTMT: return cgen_from_monitorstmt( cgen, comp, node );
        case NT_SOUNDSTMT:  return cgen_from_soundstmt( cgen, comp, node );
        case NT_WAITSTMT:   return cgen_from_waitstmt( cgen, comp, node );
        case NT_ERRORSTMT:  return cgen_from_errorstmt( cgen, comp, node );
        case NT_JOYSTMT:    return cgen_from_joystmt( cgen, comp, node );
        case NT_FRAMESTMT:  return cgen_from_framestmt( cgen, comp, node );
        case NT_CLIPSTMT:   return cgen_from_clipstmt( cgen, comp, node );
        case NT_TOOLSTMT:   return cgen_from_toolstmt( cgen, comp, node );
        case NT_SORTSTMT:   return cgen_from_sortstmt( cgen, comp, node );
        case NT_REDIMSTMT:  return cgen_from_redimstmt( cgen, comp, node );
        case NT_OPTIONSTMT: return cgen_from_optionstmt( cgen, comp, node );
        case NT_WRITEFILESTMT: return cgen_from_writefilestmt( cgen, comp, node );
        case NT_MERGESTMT:  return cgen_from_mergestmt( cgen, comp, node );
        case NT_CHAINSTMT:  return cgen_from_chainstmt( cgen, comp, node );
        case NT_FILESSTMT:  return cgen_from_filesstmt( cgen, comp, node );
        case NT_BUILDSTMT:  return cgen_from_buildstmt( cgen, comp, node );
        case NT_BYESTMT:    return cgen_from_byestmt( cgen, comp, node );
        case NT_TIMERSTMT:  return cgen_from_timerstmt( cgen, comp, node );
        case NT_ERRTRAPSTMT: return cgen_from_errtrapstmt( cgen, comp, node );
        case NT_ONCOLLSTMT: return cgen_from_oncollstmt( cgen, comp, node );
        case NT_ONMOUSESTMT: return cgen_from_onmousestmt( cgen, comp, node );
        case NT_ONJOYSTMT:  return cgen_from_onjoystmt( cgen, comp, node );
        case NT_ONKEYSTMT:  return cgen_from_onkeystmt( cgen, comp, node );
        case NT_ONUISTMT:   return cgen_from_onuistmt( cgen, comp, node );
        case NT_ONSPRSTMT:  return cgen_from_onsprstmt( cgen, comp, node );
        case NT_GFXSTMT:    return cgen_from_gfxstmt( cgen, comp, node );
        case NT_RANDOMIZESTMT: return cgen_from_randomizestmt( cgen, comp, node );
        case NT_ANGLESTMT:  return cgen_from_anglestmt( cgen, comp, node );
        case NT_FOREACHSTMT: return cgen_from_foreachstmt( cgen, comp, node );
        case NT_PROCSTMT:   return cgen_from_procstmt( cgen, comp, node );
        case NT_CALLSTMT:   return cgen_from_callstmt( cgen, comp, node );
        case NT_LOCALSTMT:  return cgen_from_localstmt( cgen, comp, node );
        case NT_RESUMESTMT: return cgen_from_resumestmt( cgen, comp, node );
        case NT_POKESTMT:   return cgen_from_pokestmt( cgen, comp, node );
        case NT_STOPSTMT: case NT_CONTSTMT: case NT_TRACESTMT: case NT_BREAKSTMT: case NT_AUTOSTMT: return cgen_from_debugstmt( cgen, comp, node );
        case NT_EXITSTMT:   return cgen_from_exitstmt( cgen, comp, node );
        case NT_DESIGNSTMT: return cgen_from_designstmt( cgen, comp, node );
        case NT_DESIGNROW:  return cgen_from_designrow( cgen, comp, node );
        case NT_OPENSTMT:   return cgen_from_openstmt( cgen, comp, node );
        case NT_CLOSESTMT:  return cgen_from_closestmt( cgen, comp, node );
        case NT_ADDRESSSTMT: return cgen_from_addressstmt( cgen, comp, node );
        case NT_FILEOPSTMT: return cgen_from_fileopstmt( cgen, comp, node );
        case NT_RECORDSTMT: return cgen_from_recordstmt( cgen, comp, node );
        case NT_STMTLIST:   return cgen_from_stmtlist( cgen, comp, node );
        case NT_DIMSTMT:    return cgen_from_dimstmt( cgen, comp, node );
        case NT_ERASESTMT:  return cgen_from_erasestmt( cgen, comp, node );
        case NT_DATASTMT:   return cgen_from_datastmt( cgen, comp, node );
        case NT_READSTMT:   return cgen_from_readstmt( cgen, comp, node );
        case NT_RESTORESTMT:    return cgen_from_restorestmt( cgen, comp, node );
        case NT_INPUTSTMT:  return cgen_from_inputstmt( cgen, comp, node );
        case NT_GETSTMT:    return cgen_from_getstmt( cgen, comp, node );
        case NT_DEFSTMT:    return cgen_from_defstmt( cgen, comp, node );
        case NT_FNASSIGNSTMT:   return cgen_from_fnassignstmt( cgen, comp, node );
        case NT_GOTOSTMT:   return cgen_from_gotostmt( cgen, comp, node );
        case NT_RETURNSTMT: return cgen_from_returnstmt( cgen, comp, node );
        case NT_LABELSTMT:  return cgen_from_labelstmt( cgen, comp, node );
        case NT_FORSTMT:    return cgen_from_forstmt( cgen, comp, node );
        case NT_ENDSTMT:    return cgen_from_endstmt( cgen, comp, node );
        case NT_POPSTMT:    return cgen_from_popstmt( cgen, comp, node );
        case NT_AGAINSTMT:  return cgen_from_againstmt( cgen, comp, node );
        case NT_REPEATSTMT: return cgen_from_repeatstmt( cgen, comp, node );
        case NT_UNTILSTMT:  return cgen_from_untilstmt( cgen, comp, node );
        case NT_WHILESTMT:  return cgen_from_whilestmt( cgen, comp, node );
        case NT_WENDSTMT:   return cgen_from_wendstmt( cgen, comp, node );
        case NT_UENDSTMT:   return cgen_from_uendstmt( cgen, comp, node );
        case NT_ONSTMT:     return cgen_from_onstmt( cgen, comp, node );
        case NT_NEXTSTMT:   return cgen_from_nextstmt( cgen, comp, node );
        case NT_SINGLELINEIFSTMT:   return cgen_from_singlelineifstmt( cgen, comp, node );
        case NT_MULTILINEIFSTMT:    return cgen_from_multilineifstmt( cgen, comp, node );
        default:
            break;
    }
    return cgen_not_implemented_yet( comp );
}

bool cgen_from_stmtlist( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // stmt-list := stmt { TOK_COLON stmt } .
    if ( node == NODE_NONE || node->type != NT_STMTLIST ) {
        return cgen_bad_node( comp );
    }
    for ( size_t i=0; i < node->numbranches; ++i ) {
        if ( !cgen_from_stmt( cgen, comp, node->branches[i] ) ) {
            return false;
        }
    }
    return true;
}

bool cgen_from_stmtline( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    /*
        NT_STMTLINE         Statement line
            data:
                - 3 bytes of line number (not present in direct mode)
            branches:
                - 1 branch of statement list (or a single statement); none for a line with only a comment
    */
    if ( node == NODE_NONE || node->type != NT_STMTLINE || node->numbranches > 1U ) {
        return cgen_bad_node( comp );
    }
    // error messages (comp_error) and fixups refer to the line that is being generated, not the last one parsed
    comp->iter.hdr.lineno = LINENO_NONE;
    if ( node->datalen == UINT16_C(3) ) {
        uint32_t lineno = ( ( (uint32_t) node->data[0] ) << UINT8_C(16) ) | ( ( (uint32_t) node->data[1] ) << UINT8_C(8) ) |
            node->data[2];
        comp->iter.hdr.lineno = lineno;
        if ( !cgen_note_line( cgen, comp, lineno ) ) {
            return false;
        }
        if ( !cgen_gen_line( cgen, lineno ) ) {
            return cgen_out_of_code_memory( comp );
        }
    } else if ( node->datalen != UINT16_C(0) ) {
        return cgen_unexpected_node( comp );
    }
    return node->numbranches == 0U || cgen_from_stmt( cgen, comp, node->branches[0] );
}

// Library mode (the compiler is compiling a library): which statements may stand outside of a PROC / FUNC? DEF FN, LABEL, DATA, LIBRARY, LOAD LIBRARY and
// comments always; anything else only inside a labelled code section (from a LABEL to the next RETURN), which GOSUB can enter. Returns false after the error.
static bool cgen_check_library_line( codegen_t* cgen, compiler_t* comp, node_t* line ) {
    if ( line == NODE_NONE || line->type != NT_STMTLINE || line->numbranches == 0U ) {
        return true;
    }
    uint32_t lineno = 0;
    if ( line->datalen == UINT16_C(3) ) {
        lineno = ( ( (uint32_t) line->data[0] ) << UINT8_C(16) ) | ( ( (uint32_t) line->data[1] ) << UINT8_C(8) ) | line->data[2];
    }
    node_t* first = line->branches[0];
    node_t** stmts = &line->branches[0];
    size_t count = 1;
    if ( first != NODE_NONE && first->type == NT_STMTLIST ) {
        stmts = first->branches;
        count = first->numbranches;
    }
    for ( size_t i=0; i < count; ++i ) {
        node_t* st = stmts[i];
        if ( st == NODE_NONE ) {
            continue;
        }
        switch ( st->type ) {
            case NT_PROCSTMT:
                cgen->libincode = false;
                if ( !cgen_check_library_vars( cgen, comp, st, lineno ) ) {
                    return false;
                }
                break;
            case NT_DEFSTMT:
                if ( !cgen_check_library_vars( cgen, comp, st, lineno ) ) {
                    return false;
                }
                break;
            case NT_DATASTMT: case NT_LIBRARYSTMT: case NT_LOADLIBSTMT:
                break;
            case NT_LABELSTMT:
                cgen->libincode = true;
                break;
            case NT_RETURNSTMT:
                if ( !cgen->libincode ) {
                    comp->iter.hdr.lineno = lineno;
                    comp_error( comp, "Not allowed in a library: RETURN outside of a labelled section" );
                    return false;
                }
                cgen->libincode = false;
                break;
            default:
                if ( !cgen->libincode ) {
                    comp->iter.hdr.lineno = lineno;
                    comp_error( comp, "Not allowed in a library: code outside of a PROC, FUNC or labelled section" );
                    return false;
                }
                if ( !cgen_check_library_vars( cgen, comp, st, lineno ) ) {
                    return false;
                }
                break;
        }
    }
    return true;
}

bool cgen_from_stmtlines( codegen_t* cgen, compiler_t* comp, node_t* node ) {
    // stmt-lines := stmt-line { stmt-line } .
    if ( node == NODE_NONE || node->type != NT_STMTLINES ) {
        return cgen_bad_node( comp );
    }
    for ( size_t i=0; i < node->numbranches; ++i ) {
        if ( comp->libname != 0 && !cgen->inproc && !cgen_check_library_line( cgen, comp, node->branches[i] ) ) {
            return false;
        }
        if ( !cgen_from_stmtline( cgen, comp, node->branches[i] ) ) {
            return false;
        }
    }
    return true;
}

bool cgen_from_program( codegen_t* cgen, compiler_t* comp ) {
    // generates code for the syntax tree root, which is either several statement lines, a single one,
    // or the statement line of a direct mode line
    node_t* root = comp->syntree;
    if ( root == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    // a direct mode line (a statement line without a line number) can jump to the lines of the program that was compiled last:
    // the line table stays
    bool direct = root->type == NT_STMTLINE && root->datalen != UINT16_C(3);
    size_t numlines = cgen->numlineaddrs, numstmts = cgen->numstmts;
    // The hidden variables of the FOR loops and ON statements ("@FOR<n>L") are global and named by this serial number: it goes on
    // counting over the libraries and the program (a loop of a library that is under way must not share them with a loop of the
    // program, e.g. one in a timer handler); direct mode lines use a range of their own, so they cannot disturb a program that CONT continues.
    cgen_begin_control( cgen );
    if ( direct ) {
        if ( cgen->forserial < CGEN_SERIAL_DIRECT ) {
            cgen->progserial = cgen->forserial;
        }
        cgen->forserial = CGEN_SERIAL_DIRECT;
    } else if ( cgen->forserial >= CGEN_SERIAL_DIRECT ) {
        cgen->forserial = cgen->progserial;         // (a direct line that failed did not give it back)
    }
    if ( direct ) {
        cgen->numlineaddrs = numlines;
        cgen->numstmts = numstmts;
    } else if ( cgen->keepstmts ) {
        cgen->numstmts = numstmts;      // a library or the program behind libraries: the statements of the modules before stay known (RESUME)
    }
    bool ok = root->type == NT_STMTLINES ? cgen_from_stmtlines( cgen, comp, root ) : cgen_from_stmtline( cgen, comp, root );
    cgen->endaddr = CODEOFFS_NONE;
    if ( ok && !direct ) {
        // The program ends in a HLT. END and the end of the last line lead there; the code of the direct mode lines that
        // follow starts behind it, so a jump from such a line into the program can't run on into the line itself.
        cgen->endaddr = cgen->codesize;
        ok = cgen_gen_hlt( cgen ) || cgen_out_of_code_memory( comp );
        cgen->progsize = cgen->codesize;
    }
    if ( direct ) {
        cgen->forserial = cgen->progserial;
    }
    return ok && cgen_finish_control( cgen, comp );
}

// EVAL: code for the expression tree that run_compiler_expr() made (comp->syntree): it leaves the value on the data stack and ends there (the
// caller runs it up to the end of the code segment and rolls it back). No control structures, no line table: nothing of the program is touched.
bool cgen_from_expression( codegen_t* cgen, compiler_t* comp ) {
    node_t* root = comp->syntree;
    if ( root == NODE_NONE ) {
        return cgen_bad_node( comp );
    }
    if ( root->type == NT_STREXPR ) {
        return cgen_from_strexpr( cgen, comp, root );
    }
    if ( root->type == NT_NUMEXPR ) {
        return cgen_from_numexpr( cgen, comp, root );
    }
    return cgen_unexpected_node( comp );
}
