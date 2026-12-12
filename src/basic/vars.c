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

#include "vars.h"
#include "codegen.h"

void init_varmem( varmem_t* vmem ) {
    vmem->report     = 0;
    vmem->halt       = 0;
    vmem->userdata   = 0;
    vmem->table      = 0;
    vmem->numslots   = 0;
    vmem->maxslots   = 0;
    vmem->firstfree  = 0;
    vmem->numvars    = 0;
    vmem->buckets    = 0;
    vmem->numbuckets = 0;
    vmem->defbase    = 0;
}

static void vmem_error( varmem_t* vmem, const char* text ) {
    char buf[128];
    snprintf( buf, 128U, "? %s\n", text );
    if ( vmem->report ) {
        vmem->report( vmem, vmem->userdata, buf );
    } else {
        fprintf( stderr, "%s", buf );
    }
    if ( vmem->halt ) {
        vmem->halt( vmem, vmem->userdata );
    } else {
        exit( EXIT_FAILURE );
    }
}

// -- variables ---------------------------------------------------------------

// -- associative arrays -------------------------------------------------------

#define ASSOC_INITBUCKETS   16U

static uint32_t assoc_hash( const char* key, size_t len ) {
    uint32_t h = UINT32_C(2166136261);          // FNV-1a
    for ( size_t i=0; i < len; ++i ) {
        h = ( h ^ (uint8_t) key[i] ) * UINT32_C(16777619);
    }
    h ^= h >> 15;
    return h;
}

static assoc_t* assoc_new( void ) {
    assoc_t* a = (assoc_t*) calloc( 1U, sizeof(assoc_t) );
    if ( a == 0 ) {
        return 0;
    }
    a->buckets = (assoc_entry_t**) calloc( ASSOC_INITBUCKETS, sizeof(assoc_entry_t*) );
    if ( a->buckets == 0 ) {
        free( a );
        return 0;
    }
    a->numbuckets = ASSOC_INITBUCKETS;
    return a;
}

static void assoc_free_entry( uint8_t basetype, assoc_entry_t* e ) {
    if ( basetype == VARTYPEV_STR ) {
        free( e->v.str.ptr );
    }
    free( e );
}

// removes all entries; the table goes back to its first size
static void assoc_empty( assoc_t* a, uint8_t basetype ) {
    for ( size_t i=0; i < a->numbuckets; ++i ) {
        assoc_entry_t* e = a->buckets[i];
        while ( e ) {
            assoc_entry_t* next = e->next;
            assoc_free_entry( basetype, e );
            e = next;
        }
        a->buckets[i] = 0;
    }
    a->count = 0;
    if ( a->numbuckets > ASSOC_INITBUCKETS ) {
        assoc_entry_t** nb = (assoc_entry_t**) calloc( ASSOC_INITBUCKETS, sizeof(assoc_entry_t*) );
        if ( nb != 0 ) {
            free( a->buckets );
            a->buckets = nb;
            a->numbuckets = ASSOC_INITBUCKETS;
        }
    }
}

static assoc_entry_t* assoc_find( const assoc_t* a, const char* key, size_t keylen ) {
    uint32_t h = assoc_hash( key, keylen );
    for ( assoc_entry_t* e = a->buckets[ h & ( a->numbuckets - 1U ) ]; e; e = e->next ) {
        if ( e->hash == h && e->keylen == keylen && memcmp( e->key, key, keylen ) == 0 ) {
            return e;
        }
    }
    return 0;
}

// doubles the number of buckets (the chains stay short): false if out of memory (the table is left as it was)
static bool assoc_grow( assoc_t* a ) {
    size_t nn = a->numbuckets * 2U;
    assoc_entry_t** nb = (assoc_entry_t**) calloc( nn, sizeof(assoc_entry_t*) );
    if ( nb == 0 ) {
        return false;
    }
    for ( size_t i=0; i < a->numbuckets; ++i ) {
        assoc_entry_t* e = a->buckets[i];
        while ( e ) {
            assoc_entry_t* next = e->next;
            size_t b = e->hash & ( nn - 1U );
            e->next = nb[b];
            nb[b] = e;
            e = next;
        }
    }
    free( a->buckets );
    a->buckets = nb;
    a->numbuckets = nn;
    return true;
}

// the entry of a key; a new one (value 0 / "") if there is none; NULL if out of memory
static assoc_entry_t* assoc_entry( assoc_t* a, const char* key, size_t keylen ) {
    assoc_entry_t* e = assoc_find( a, key, keylen );
    if ( e ) {
        return e;
    }
    if ( a->count >= a->numbuckets ) {
        assoc_grow( a );        // (if that fails the chains just get longer)
    }
    e = (assoc_entry_t*) calloc( 1U, sizeof(assoc_entry_t) + keylen );
    if ( e == 0 ) {
        return 0;
    }
    e->hash = assoc_hash( key, keylen );
    e->keylen = (uint32_t) keylen;
    memcpy( e->key, key, keylen );
    size_t b = e->hash & ( a->numbuckets - 1U );
    e->next = a->buckets[b];
    a->buckets[b] = e;
    ++a->count;
    return e;
}

static void assoc_free( var_t* var ) {
    if ( var->assoc ) {
        assoc_empty( var->assoc, var->type & VARTYPEM_BASE );
        free( var->assoc->buckets );
        free( var->assoc );
        var->assoc = 0;
    }
}

static void vmem_free_var( var_t* var ) {
    if ( var->type & VARTYPEF_ARRAY ) {
        if ( !var->aliased ) {
            if ( ( var->type & VARTYPEM_BASE ) == VARTYPEV_STR && var->elems.strs ) {
                for ( size_t i=0; i < var->numelems; ++i ) {
                    free( var->elems.strs[i].ptr );
                }
            }
            free( var->elems.any );
            assoc_free( var );
        }
    } else if ( var->type & VARTYPEF_FUNC ) {
        for ( uint8_t i=0; i < var->numparams; ++i ) {
            free( var->params[i].name );
        }
    } else if ( ( var->type & VARTYPEM_BASE ) == VARTYPEV_STR ) {
        free( var->v.str.ptr );
    }
    free( var->name );
    free( var );
}

void cleanup_varmem( varmem_t* vmem ) {
    for ( size_t i=0; i < vmem->numslots; ++i ) {
        if ( vmem->table[i] ) {
            vmem_free_var( vmem->table[i] );
        }
    }
    free( vmem->table );
    free( vmem->buckets );
    vmem->table      = 0;
    vmem->numslots   = 0;
    vmem->maxslots   = 0;
    vmem->firstfree  = 0;
    vmem->numvars    = 0;
    vmem->buckets    = 0;
    vmem->numbuckets = 0;
    vmem->defbase    = 0;
}

var_t* vmem_var( varmem_t* vmem, uint16_t varnum ) {
    return varnum < vmem->numslots ? vmem->table[ varnum ] : 0;
}

// -- hash table --------------------------------------------------------------

static size_t vmem_hash( uint8_t type, const char* name ) {
    size_t h = (size_t) 14695981039346656037ULL ^ type;
    for ( const char* p = name; *p; ++p ) {
        h = ( h ^ (uint8_t) *p ) * (size_t) 1099511628211ULL;
    }
    return h;
}

static bool vmem_rehash( varmem_t* vmem, size_t newbuckets ) {
    var_t** buckets = (var_t**) calloc( newbuckets, sizeof(var_t*) );
    if ( buckets == 0 ) {
        return false;
    }
    for ( size_t i=0; i < vmem->numslots; ++i ) {
        var_t* var = vmem->table[i];
        if ( var ) {
            size_t b = vmem_hash( var->type, var->name ) & ( newbuckets - 1U );
            var->hashnext = buckets[b];
            buckets[b] = var;
        }
    }
    free( vmem->buckets );
    vmem->buckets = buckets;
    vmem->numbuckets = newbuckets;
    return true;
}

static var_t* vmem_find( varmem_t* vmem, uint8_t vartype, const char* name ) {
    if ( vmem->numbuckets == 0 ) {
        return 0;
    }
    size_t b = vmem_hash( vartype, name ) & ( vmem->numbuckets - 1U );
    for ( var_t* var = vmem->buckets[b]; var; var = var->hashnext ) {
        // (in BASIC, it's permitted to have variables with same name but different type, like 'a$' and 'a' are distinct)
        if ( var->type == vartype && strcmp( var->name, name ) == 0 ) {
            return var;
        }
    }
    return 0;
}

bool vmem_lookup_var( varmem_t* vmem, uint8_t vartype, const char* name, uint16_t* poutoffs ) {
    if ( name == 0 || name[0] == '\0' ) {
        // it's an error to have a zero-length name
        return false;
    }
    var_t* var = vmem_find( vmem, vartype, name );
    *poutoffs = var ? var->num : VAROFFS_NONE;
    return true;
}

// -- creating and deleting ---------------------------------------------------

static size_t get_elemsize( uint8_t vartype ) {
    switch ( vartype & VARTYPEM_BASE ) {
        case VARTYPEV_FLOAT:    return sizeof(double);
        case VARTYPEV_INT:      return sizeof(int16_t);
        case VARTYPEV_STR:      return sizeof(vstr_t);
    }
    return 0;
}

static bool vmem_create_impl( varmem_t* vmem, uint8_t vartype, const char* name, uint8_t numdims, const uint16_t* dims,
    uint8_t numparams, const usrparam_t* params, uint16_t* poutoffs, bool dynamic, bool assoc ) {
    // some sanity checks
    if ( ( vartype & VARTYPEM_INVAL ) != 0 || name == 0 || name[0] == '\0' || ( numdims != 0 && dims == 0 ) ||
        numdims > MAXDIM || ( numparams != 0 && params == 0 ) || numparams > MAXPARAM || poutoffs == 0 ) {
INTERR: vmem_error( vmem, "Internal error (invalid parameter to vmem_create_var())" );
        return false;
    }
    if ( ( vartype & ( VARTYPEF_ARRAY | VARTYPEF_FUNC ) ) == ( VARTYPEF_ARRAY | VARTYPEF_FUNC ) ) {
        // cannot be array and function at the same time
        goto INTERR;
    }
    bool isarray = ( vartype & VARTYPEF_ARRAY ) != 0;
    if ( isarray != ( numdims != 0 ) ) {
        goto INTERR;
    }
    if ( isarray && ( vartype & VARTYPEM_BASE ) == VARTYPEV_LABEL ) {
        goto INTERR;    // arrays of labels aren't supported
    }
    size_t numelems = 1;
    for ( uint8_t i=0; i < numdims && !dynamic && !assoc; ++i ) {
        if ( dims[i] == 0 ) {
            goto INTERR;
        }
        if ( numelems > MAXELEMS / dims[i] ) {
TOOLARGE:   vmem_error( vmem, "Array too large" );
            return false;
        }
        numelems *= dims[i];
    }
    for ( uint8_t i=0; i < numparams; ++i ) {
        if ( params[i].paramname == 0 || params[i].paramname[0] == '\0' || ( params[i].paramtype & VARTYPEM_INVAL ) != 0 ) {
            goto INTERR;
        }
    }
    // parameters seem OK, attempt to look up the variable
    if ( vmem_find( vmem, vartype, name ) ) {
        vmem_error( vmem, "Variable already exists" );
        return false;
    }
    // find a variable number
    size_t num = vmem->firstfree;
    while ( num < vmem->numslots && vmem->table[ num ] ) {
        ++num;
    }
    if ( num >= MAXVARS ) {
        vmem_error( vmem, "Too many variables" );
        return false;
    }
    if ( num == vmem->numslots && vmem->numslots == vmem->maxslots ) {
        size_t newmax = vmem->maxslots ? vmem->maxslots * 2U : 64U;
        var_t** table = (var_t**) realloc( vmem->table, newmax * sizeof(var_t*) );
        if ( table == 0 ) {
OOM:        vmem_error( vmem, "Out of memory" );
            return false;
        }
        vmem->table = table;
        vmem->maxslots = newmax;
    }
    if ( vmem->numbuckets == 0 || vmem->numvars >= vmem->numbuckets * 2U ) {
        if ( !vmem_rehash( vmem, vmem->numbuckets ? vmem->numbuckets * 2U : 64U ) ) {
            goto OOM;
        }
    }

    // create the variable
    var_t* var = (var_t*) calloc( 1U, sizeof(var_t) );
    if ( var == 0 ) {
        goto OOM;
    }
    var->type = vartype;
    var->num  = (uint16_t) num;
    var->name = strdup( name );
    if ( var->name == 0 ) {
        free( var );
        goto OOM;
    }
    if ( isarray ) {
        var->numdims  = numdims;
        var->dynamic  = dynamic;
        var->numelems = dynamic || assoc ? 0 : numelems;
        var->capelems = assoc ? 0 : dynamic ? (size_t) VMEM_DYNINIT : numelems;
        size_t slice = 1;
        for ( uint8_t i = numdims; i > 0; --i ) {
            var->dims[ i - 1U ]   = dynamic || assoc ? 0U : dims[ i - 1U ];
            var->lbound[ i - 1U ] = vmem->defbase;
            var->slice[ i - 1U ]  = slice;
            slice *= dims[ i - 1U ];
        }
        size_t elemsize = get_elemsize( vartype );
        if ( var->capelems > SIZE_MAX / elemsize ) {
            free( var->name );
            free( var );
            goto TOOLARGE;
        }
        if ( assoc ) {
            var->assoc = assoc_new();
        }
        var->elems.any = assoc ? 0 : calloc( var->capelems, elemsize );  // zero, 0.0, empty strings
        if ( assoc ? var->assoc == 0 : var->elems.any == 0 ) {
            free( var->name );
            free( var );
            goto OOM;
        }
    } else if ( vartype & VARTYPEF_FUNC ) {
        var->v.codeoffs = CODEOFFS_NONE;
        for ( uint8_t i=0; i < numparams; ++i ) {
            var->params[i].type = params[i].paramtype;
            var->params[i].varoffs = VAROFFS_NONE;
            var->params[i].name = strdup( params[i].paramname );
            if ( var->params[i].name == 0 ) {
                var->numparams = i;
                vmem_free_var( var );
                goto OOM;
            }
        }
        var->numparams = numparams;
    } else if ( ( vartype & VARTYPEM_BASE ) == VARTYPEV_LABEL ) {
        var->v.codeoffs = CODEOFFS_NONE;
    }

    // enter it into the table and the hash table
    vmem->table[ num ] = var;
    if ( num == vmem->numslots ) {
        ++vmem->numslots;
    }
    vmem->firstfree = num + 1U;
    ++vmem->numvars;
    size_t b = vmem_hash( vartype, name ) & ( vmem->numbuckets - 1U );
    var->hashnext = vmem->buckets[b];
    vmem->buckets[b] = var;

    *poutoffs = (uint16_t) num;
    return true;
}

bool vmem_create_var( varmem_t* vmem, uint8_t vartype, const char* name, uint8_t numdims, const uint16_t* dims,
    uint8_t numparams, const usrparam_t* params, uint16_t* poutoffs ) {
    return vmem_create_impl( vmem, vartype, name, numdims, dims, numparams, params, poutoffs, false, false );
}

bool vmem_create_assoc( varmem_t* vmem, uint8_t vartype, const char* name, uint16_t* poutoffs ) {
    uint16_t dims[1] = { 1 };       // (an associative array has no sizes)
    return vmem_create_impl( vmem, vartype | VARTYPEF_ARRAY, name, 1, dims, 0, 0, poutoffs, false, true );
}

bool vmem_create_dynamic( varmem_t* vmem, uint8_t vartype, const char* name, uint16_t* poutoffs ) {
    uint16_t dims[1] = { 1 };       // (the size of a dynamic array is not given)
    return vmem_create_impl( vmem, vartype | VARTYPEF_ARRAY, name, 1, dims, 0, 0, poutoffs, true, false );
}

bool vmem_set_lbound( varmem_t* vmem, uint16_t varoffs, int32_t lbound ) {
    var_t* var = vmem_var( vmem, varoffs );
    if ( var == 0 || !( var->type & VARTYPEF_ARRAY ) ) {
        return false;
    }
    for ( uint8_t i=0; i < var->numdims; ++i ) {
        var->lbound[i] = lbound;
    }
    return true;
}

bool vmem_delete_var( varmem_t* vmem, uint16_t varoffs ) {
    var_t* var = vmem_var( vmem, varoffs );
    if ( var == 0 ) {
        return false;
    }
    // unlink from the hash table
    size_t b = vmem_hash( var->type, var->name ) & ( vmem->numbuckets - 1U );
    for ( var_t** pp = &vmem->buckets[b]; *pp; pp = &(*pp)->hashnext ) {
        if ( *pp == var ) {
            *pp = var->hashnext;
            break;
        }
    }
    vmem->table[ varoffs ] = 0;
    if ( varoffs < vmem->firstfree ) {
        vmem->firstfree = varoffs;
    }
    --vmem->numvars;
    vmem_free_var( var );
    // the number may be given to another variable: forget what the functions remember of their parameters
    for ( size_t i=0; i < vmem->numslots; ++i ) {
        var_t* f = vmem->table[i];
        if ( f != 0 && ( f->type & VARTYPEF_FUNC ) != 0 ) {
            for ( uint8_t j=0; j < f->numparams; ++j ) {
                f->params[j].varoffs = VAROFFS_NONE;
            }
        }
    }
    return true;
}

// -- values ------------------------------------------------------------------

static int vmem_autoexpand = -1;        // -1: not known yet (ENGINE1999_NOAUTOEXPAND), 0 off, 1 on

void vmem_set_autoexpand( bool on ) {
    vmem_autoexpand = on ? 1 : 0;
}

static bool vmem_autoexpand_on( void ) {
    if ( vmem_autoexpand < 0 ) {
        const char* e = getenv( "ENGINE1999_NOAUTOEXPAND" );
        vmem_autoexpand = e != 0 && e[0] != '\0' && e[0] != '0' ? 0 : 1;
    }
    return vmem_autoexpand != 0;
}

// the offset of a subscript from the lower bound, -1 if it lies outside the used part
static inline int64_t vmem_sub_offset( const var_t* var, uint8_t dim, int32_t sub ) {
    int64_t off = (int64_t) sub - (int64_t) var->lbound[dim];
    return off >= 0 && off < (int64_t) var->dims[dim] ? off : -1;
}

// returns the address of the element
static bool vmem_elem_index( const var_t* var, uint8_t numdims, const int32_t* diminx, size_t* pindex ) {
    if ( var->numdims != numdims || diminx == 0 ) {
        return false;
    }
    size_t index = 0;
    for ( uint8_t i=0; i < numdims; ++i ) {
        int64_t off = vmem_sub_offset( var, i, diminx[i] );
        if ( off < 0 ) {
            return false;
        }
        index += (size_t) off * var->slice[i];
    }
    *pindex = index;
    return true;
}

// frees the strings of the elements first .. end-1 of a string array and clears the elements
static void vmem_clear_elems( var_t* var, size_t first, size_t end ) {
    if ( end <= first ) {
        return;
    }
    if ( ( var->type & VARTYPEM_BASE ) == VARTYPEV_STR ) {
        for ( size_t i=first; i < end; ++i ) {
            free( var->elems.strs[i].ptr );
        }
    }
    size_t es = get_elemsize( var->type );
    memset( (char*) var->elems.any + first * es, 0, ( end - first ) * es );
}

// a dynamic array: gets <n> used elements (the new ones are zero / empty; the storage grows to <capneeded> elements at least)
static bool vmem_dyn_resize( var_t* var, size_t n, size_t capwanted ) {
    if ( n > MAXELEMS ) {
        return false;
    }
    if ( capwanted < n ) {
        capwanted = n;
    }
    if ( capwanted > MAXELEMS ) {
        capwanted = MAXELEMS;
    }
    if ( n < var->numelems ) {
        vmem_clear_elems( var, n, var->numelems );      // what lies beyond the used elements stays zero / empty
    }
    if ( capwanted > var->capelems ) {
        size_t es = get_elemsize( var->type );
        void* p = realloc( var->elems.any, capwanted * es );
        if ( p == 0 ) {
            return false;
        }
        memset( (char*) p + var->capelems * es, 0, ( capwanted - var->capelems ) * es );
        var->elems.any = p;
        var->capelems = capwanted;
    }
    var->numelems = n;
    var->dims[0] = (uint32_t) n;
    return true;
}

bool vmem_get_var( varmem_t* vmem, uint16_t varoffs, uint8_t vartype, uint8_t numdims, const int32_t* diminx,
    varvalue_t* pvalue ) {
    if ( pvalue == 0 || ( vartype & VARTYPEM_INVAL ) != 0 ) {
        return false;
    }
    var_t* var = vmem_var( vmem, varoffs );
    vmem->errtext = 0;
    if ( var == 0 || var->type != vartype ) {
        return false;
    }
    if ( vartype & VARTYPEF_ARRAY ) {
        size_t index = 0;
        if ( var->assoc ) {
            vmem->errtext = "Type mismatch (string subscript expected)";
            return false;
        }
        if ( !vmem_elem_index( var, numdims, diminx, &index ) ) {
            return false;
        }
        switch ( vartype & VARTYPEM_BASE ) {
            case VARTYPEV_FLOAT:
                pvalue->dblval = var->elems.dbls[ index ];
                return true;
            case VARTYPEV_INT:
                pvalue->intval = var->elems.ints[ index ];
                return true;
            case VARTYPEV_STR:
                pvalue->strptr = var->elems.strs[ index ].ptr;
                pvalue->strlen = var->elems.strs[ index ].len;
                return true;
        }
        return false;
    }
    if ( vartype & VARTYPEF_FUNC ) {
        pvalue->codeoffs = var->v.codeoffs;
        return true;
    }
    switch ( vartype & VARTYPEM_BASE ) {
        case VARTYPEV_FLOAT:
            pvalue->dblval = var->v.dbl;
            break;
        case VARTYPEV_INT:
            pvalue->intval = var->v.intval;
            break;
        case VARTYPEV_STR:
            pvalue->strptr = var->v.str.ptr;
            pvalue->strlen = var->v.str.len;
            break;
        case VARTYPEV_LABEL:
            pvalue->lbloffs = var->v.codeoffs;
            break;
    }
    return true;
}

static void vmem_set_str( varmem_t* vmem, vstr_t* dest, const char* ptr, size_t len ) {
    char* copy = 0;
    if ( ptr && len ) {
        copy = (char*) malloc( len + 1U );
        if ( copy == 0 ) {
            vmem_error( vmem, "Out of memory" );    // doesn't return normally
            return;
        }
        memcpy( copy, ptr, len );
        copy[ len ] = '\0';
    } else {
        len = 0;
    }
    free( dest->ptr );
    dest->ptr = copy;
    dest->len = len;
}

bool vmem_set_var( varmem_t* vmem, uint16_t varoffs, uint8_t vartype, uint8_t numdims, const int32_t* diminx,
    const varvalue_t* pvalue ) {
    if ( pvalue == 0 || ( vartype & VARTYPEM_INVAL ) != 0 ) {
        return false;
    }
    var_t* var = vmem_var( vmem, varoffs );
    vmem->errtext = 0;
    if ( var == 0 || var->type != vartype ) {
        return false;
    }
    if ( vartype & VARTYPEF_ARRAY ) {
        size_t index = 0;
        if ( var->assoc ) {
            vmem->errtext = "Type mismatch (string subscript expected)";
            return false;
        }
        if ( !vmem_elem_index( var, numdims, diminx, &index ) ) {
            // a write beyond the used elements of a dynamic array makes it grow (gaps are zero / empty)
            if ( !var->dynamic || numdims != 1U || diminx == 0 || !vmem_autoexpand_on() ) {
                return false;
            }
            if ( var->aliased && (int64_t) diminx[0] - (int64_t) var->lbound[0] >= 0 ) {
                vmem->errtext = "Cannot resize an array that is a parameter now";
                return false;
            }
            if ( var->aliased ) {
                return false;
            }
            if ( var->aliasrefs > 0 && (int64_t) diminx[0] - (int64_t) var->lbound[0] >= 0 ) {
                vmem->errtext = "Cannot resize an array that is a parameter now";
                return false;
            }
            int64_t off = (int64_t) diminx[0] - (int64_t) var->lbound[0];
            if ( off < 0 ) {
                return false;
            }
            if ( off >= (int64_t) MAXELEMS ) {
                vmem->errtext = "Array too large";
                return false;
            }
            size_t need = (size_t) off + 1U;
            size_t cap = var->capelems >= need ? var->capelems : var->capelems * 2U;
            if ( cap < need ) {
                cap = need;
            }
            if ( !vmem_dyn_resize( var, need, cap ) ) {
                vmem->errtext = "Out of memory";
                return false;
            }
            index = (size_t) off;
        }
        switch ( vartype & VARTYPEM_BASE ) {
            case VARTYPEV_FLOAT:
                var->elems.dbls[ index ] = pvalue->dblval;
                return true;
            case VARTYPEV_INT:
                var->elems.ints[ index ] = pvalue->intval;
                return true;
            case VARTYPEV_STR:
                vmem_set_str( vmem, &var->elems.strs[ index ], pvalue->strptr, pvalue->strlen );
                return true;
        }
        return false;
    }
    if ( vartype & VARTYPEF_FUNC ) {
        var->v.codeoffs = pvalue->codeoffs;
        return true;
    }
    switch ( vartype & VARTYPEM_BASE ) {
        case VARTYPEV_FLOAT:
            var->v.dbl = pvalue->dblval;
            break;
        case VARTYPEV_INT:
            var->v.intval = pvalue->intval;
            break;
        case VARTYPEV_STR:
            vmem_set_str( vmem, &var->v.str, pvalue->strptr, pvalue->strlen );
            break;
        case VARTYPEV_LABEL:
            var->v.codeoffs = pvalue->lbloffs;
            break;
    }
    return true;
}

bool vmem_assoc_get( varmem_t* vmem, uint16_t varoffs, uint8_t vartype, const char* key, size_t keylen, varvalue_t* pvalue ) {
    var_t* var = vmem_var( vmem, varoffs );
    vmem->errtext = 0;
    if ( pvalue == 0 || key == 0 || var == 0 || var->type != vartype || !( vartype & VARTYPEF_ARRAY ) ) {
        return false;
    }
    if ( var->assoc == 0 ) {
        vmem->errtext = "Type mismatch (numeric subscript expected)";
        return false;
    }
    const assoc_entry_t* e = assoc_find( var->assoc, key, keylen );
    if ( e == 0 ) {
        vmem->errtext = "Undefined index";
        return false;
    }
    switch ( vartype & VARTYPEM_BASE ) {
        case VARTYPEV_FLOAT: pvalue->dblval = e->v.dbl; return true;
        case VARTYPEV_INT:   pvalue->intval = e->v.intval; return true;
        case VARTYPEV_STR:   pvalue->strptr = e->v.str.ptr; pvalue->strlen = e->v.str.len; return true;
    }
    return false;
}

bool vmem_assoc_set( varmem_t* vmem, uint16_t varoffs, uint8_t vartype, const char* key, size_t keylen, const varvalue_t* pvalue ) {
    var_t* var = vmem_var( vmem, varoffs );
    vmem->errtext = 0;
    if ( pvalue == 0 || key == 0 || var == 0 || var->type != vartype || !( vartype & VARTYPEF_ARRAY ) ) {
        return false;
    }
    if ( var->assoc == 0 ) {
        vmem->errtext = "Type mismatch (numeric subscript expected)";
        return false;
    }
    assoc_entry_t* e = assoc_entry( var->assoc, key, keylen );
    if ( e == 0 ) {
        vmem->errtext = "Out of memory";
        return false;
    }
    switch ( vartype & VARTYPEM_BASE ) {
        case VARTYPEV_FLOAT: e->v.dbl = pvalue->dblval; return true;
        case VARTYPEV_INT:   e->v.intval = pvalue->intval; return true;
        case VARTYPEV_STR:   vmem_set_str( vmem, &e->v.str, pvalue->strptr, pvalue->strlen ); return true;
    }
    return false;
}

// -- user-defined function variables -------------------------------------------

bool vmem_get_func_info( varmem_t* vmem, uint16_t varoffs, uint8_t* pfunctype, uint8_t* pnumparams, uint32_t* pcodeoffs ) {
    var_t* var = vmem_var( vmem, varoffs );
    if ( var == 0 || ( var->type & VARTYPEF_FUNC ) == 0 ) {
        return false;
    }
    *pfunctype  = var->type;
    *pnumparams = var->numparams;
    *pcodeoffs  = var->v.codeoffs;
    return true;
}

bool vmem_get_func_param( varmem_t* vmem, uint16_t varoffs, uint8_t index, uint8_t* pparamtype, const char** pname ) {
    var_t* var = vmem_var( vmem, varoffs );
    if ( var == 0 || ( var->type & VARTYPEF_FUNC ) == 0 || index >= var->numparams ) {
        return false;
    }
    *pparamtype = var->params[ index ].type;
    *pname      = var->params[ index ].name;
    return true;
}

bool vmem_get_func_paramvar( varmem_t* vmem, uint16_t varoffs, uint8_t index, uint8_t* pparamtype, uint16_t* pparamoffs ) {
    var_t* var = vmem_var( vmem, varoffs );
    if ( var == 0 || ( var->type & VARTYPEF_FUNC ) == 0 || index >= var->numparams ) {
        return false;
    }
    *pparamtype = var->params[ index ].type;
    uint16_t offs = var->params[ index ].varoffs;
    if ( offs == VAROFFS_NONE ) {
        if ( !vmem_lookup_var( vmem, *pparamtype, var->params[ index ].name, &offs ) ) {
            offs = VAROFFS_NONE;
        }
        var->params[ index ].varoffs = offs;
    }
    *pparamoffs = offs;
    return true;
}

bool vmem_get_var_name( varmem_t* vmem, uint16_t varoffs, const char** pname ) {
    var_t* var = vmem_var( vmem, varoffs );
    if ( var == 0 ) {
        return false;
    }
    *pname = var->name;
    return true;
}

void vmem_clear_vars( varmem_t* vmem ) {
    for ( size_t i=0; i < vmem->numslots; ++i ) {
        var_t* var = vmem->table[i];
        if ( var == 0 || var->name[0] == '@' || ( var->type & VARTYPEF_FUNC ) != 0 ||
             ( var->type & VARTYPEM_BASE ) == VARTYPEV_LABEL ) {
            continue;
        }
        if ( var->type & VARTYPEF_ARRAY ) {
            vmem_erase_array( vmem, var->num );
        } else if ( ( var->type & VARTYPEM_BASE ) == VARTYPEV_STR ) {
            free( var->v.str.ptr );
            var->v.str.ptr = 0;
            var->v.str.len = 0;
        } else if ( ( var->type & VARTYPEM_BASE ) == VARTYPEV_INT ) {
            var->v.intval = 0;
        } else {
            var->v.dbl = 0.0;
        }
    }
}

bool vmem_erase_array( varmem_t* vmem, uint16_t varoffs ) {
    var_t* var = vmem_var( vmem, varoffs );
    if ( var == 0 || ( var->type & VARTYPEF_ARRAY ) == 0 ) {
        return false;
    }
    if ( var->assoc ) {
        assoc_empty( var->assoc, var->type & VARTYPEM_BASE );
        return true;
    }
    vmem_clear_elems( var, 0, var->numelems );
    if ( var->dynamic && !var->aliased ) {
        var->numelems = 0;
        var->dims[0] = 0;
    }
    return true;
}

static void vmem_array_save( const var_t* var, vmem_arraystate_t* st ) {
    st->numdims = var->numdims;
    memcpy( st->dims, var->dims, sizeof(st->dims) );
    memcpy( st->lbound, var->lbound, sizeof(st->lbound) );
    memcpy( st->slice, var->slice, sizeof(st->slice) );
    st->numelems = var->numelems;
    st->capelems = var->capelems;
    st->elems = var->elems.any;
    st->aliased = var->aliased;
    st->dynamic = var->dynamic;
    st->aliassrc = var->aliassrc;
    st->assoc = var->assoc;
}

static void vmem_array_load( var_t* var, const vmem_arraystate_t* st ) {
    var->numdims = st->numdims;
    memcpy( var->dims, st->dims, sizeof(var->dims) );
    memcpy( var->lbound, st->lbound, sizeof(var->lbound) );
    memcpy( var->slice, st->slice, sizeof(var->slice) );
    var->numelems = st->numelems;
    var->capelems = st->capelems;
    var->elems.any = st->elems;
    var->aliased = st->aliased;
    var->dynamic = st->dynamic;
    var->aliassrc = st->aliassrc;
    var->assoc = st->assoc;
}

bool vmem_array_alias( varmem_t* vmem, uint16_t dstoffs, uint16_t srcoffs, vmem_arraystate_t* saved ) {
    var_t* dst = vmem_var( vmem, dstoffs );
    var_t* src = vmem_var( vmem, srcoffs );
    if ( dst == 0 || src == 0 || !( dst->type & VARTYPEF_ARRAY ) || dst->type != src->type ) {
        return false;
    }
    vmem_arraystate_t from;
    vmem_array_save( src, &from );      // (first: dst may be src)
    vmem_array_save( dst, saved );
    vmem_array_load( dst, &from );
    dst->aliased = true;
    uint16_t root = src->aliased && src->aliassrc ? src->aliassrc : (uint16_t)( src->num + 1U );
    dst->aliassrc = root;
    var_t* rv = vmem_var( vmem, (uint16_t)( root - 1U ) );
    if ( rv != 0 ) {
        ++rv->aliasrefs;
    }
    return true;
}

bool vmem_array_fresh( varmem_t* vmem, uint16_t dstoffs, vmem_arraystate_t* saved ) {
    var_t* dst = vmem_var( vmem, dstoffs );
    if ( dst == 0 || !( dst->type & VARTYPEF_ARRAY ) ) {
        return false;
    }
    size_t cap = dst->dynamic ? (size_t) VMEM_DYNINIT : ( dst->numelems ? dst->numelems : 1U );
    void* elems = 0;
    assoc_t* na = 0;
    if ( dst->assoc ) {         // a local associative array starts empty
        na = assoc_new();
        if ( na == 0 ) {
            return false;
        }
    } else {
        elems = calloc( cap, get_elemsize( dst->type ) );
        if ( elems == 0 ) {
            return false;
        }
    }
    vmem_array_save( dst, saved );
    dst->elems.any = elems;
    dst->assoc = na;
    dst->aliased = false;
    if ( dst->dynamic ) {       // a local dynamic array starts empty
        dst->numelems = 0;
        dst->dims[0] = 0;
        dst->capelems = cap;
    } else {
        dst->capelems = cap;
    }
    return true;
}

void vmem_array_restore( varmem_t* vmem, uint16_t varoffs, vmem_arraystate_t* saved ) {
    var_t* var = vmem_var( vmem, varoffs );
    if ( var == 0 ) {
        return;
    }
    if ( var->aliased && var->aliassrc ) {
        var_t* rv = vmem_var( vmem, (uint16_t)( var->aliassrc - 1U ) );
        if ( rv != 0 && rv->aliasrefs > 0 ) {
            --rv->aliasrefs;
        }
    }
    if ( !var->aliased && ( var->elems.any != saved->elems || var->assoc != saved->assoc ) ) {
        if ( ( var->type & VARTYPEM_BASE ) == VARTYPEV_STR && var->elems.strs ) {
            for ( size_t i=0; i < var->numelems; ++i ) {
                free( var->elems.strs[i].ptr );
            }
        }
        free( var->elems.any );
        assoc_free( var );
    }
    vmem_array_load( var, saved );
}

const char* vmem_redim( varmem_t* vmem, uint16_t varoffs, uint8_t numdims, const uint32_t* dims ) {
    (void) vmem;
    var_t* var = vmem_var( vmem, varoffs );
    if ( var == 0 || !( var->type & VARTYPEF_ARRAY ) ) {
        return "Not an array";
    }
    if ( var->assoc ) {
        return "Cannot REDIM an associative array";
    }
    if ( var->aliased || var->aliasrefs > 0 ) {
        return "Cannot resize an array that is a parameter now";
    }
    if ( numdims != var->numdims ) {
        return "Wrong number of subscripts";
    }
    size_t total = 1;
    for ( uint8_t i=0; i < numdims; ++i ) {
        if ( dims[i] == 0 && !var->dynamic ) {
            return "Illegal argument";
        }
        if ( dims[i] != 0 && total > MAXELEMS / dims[i] ) {
            return "Array too large";
        }
        total *= dims[i];
    }
    if ( total > MAXELEMS ) {
        return "Array too large";
    }
    if ( var->dynamic ) {
        return vmem_dyn_resize( var, total, total ) ? 0 : "Out of memory";
    }
    // a static array: a new block, the elements that exist in both shapes are moved over
    size_t es = get_elemsize( var->type );
    void* block = calloc( total, es );
    if ( block == 0 ) {
        return "Out of memory";
    }
    size_t newslice[MAXDIM]; size_t sl = 1;
    for ( uint8_t i = numdims; i > 0; --i ) {
        newslice[ i - 1U ] = sl;
        sl *= dims[ i - 1U ];
    }
    uint32_t idx[MAXDIM] = { 0 };
    for ( size_t n=0; n < var->numelems; ++n ) {
        // idx = the subscripts (from 0) of old element n; it keeps its place if it fits in the new shape
        bool fits = true; size_t dst = 0;
        for ( uint8_t i=0; i < numdims; ++i ) {
            if ( idx[i] >= dims[i] ) {
                fits = false;
                break;
            }
            dst += idx[i] * newslice[i];
        }
        if ( fits ) {
            memcpy( (char*) block + dst * es, (char*) var->elems.any + n * es, es );
            memset( (char*) var->elems.any + n * es, 0, es );       // the new array owns it now
        }
        for ( uint8_t i = numdims; i > 0; --i ) {       // next index, row-major
            if ( ++idx[ i - 1U ] < var->dims[ i - 1U ] ) {
                break;
            }
            idx[ i - 1U ] = 0;
        }
    }
    vmem_clear_elems( var, 0, var->numelems );      // strings that did not fit
    free( var->elems.any );
    var->elems.any = block;
    for ( uint8_t i=0; i < numdims; ++i ) {
        var->dims[i] = dims[i];
        var->slice[i] = newslice[i];
    }
    var->numelems = total;
    var->capelems = total;
    return 0;
}

// copies a string value (the empty string is NULL / 0); false if out of memory
static bool vmem_copy_vstr( vstr_t* dst, const vstr_t* src ) {
    char* copy = 0;
    if ( src->ptr != 0 ) {
        copy = (char*) malloc( src->len + 1U );
        if ( copy == 0 ) {
            return false;
        }
        memcpy( copy, src->ptr, src->len );
        copy[ src->len ] = '\0';
    }
    free( dst->ptr );
    dst->ptr = copy;
    dst->len = copy ? src->len : 0U;
    return true;
}

void vmem_copy_vars( varmem_t* dst, varmem_t* src ) {
    for ( size_t i=0; i < src->numslots; ++i ) {
        const var_t* s = src->table[i];
        if ( s == 0 || ( s->type & VARTYPEF_FUNC ) != 0 || ( s->type & VARTYPEM_BASE ) == VARTYPEV_LABEL ||
             s->name == 0 || s->name[0] == '@' ) {
            continue;
        }
        uint16_t offs = VAROFFS_NONE;
        if ( !vmem_lookup_var( dst, s->type, s->name, &offs ) || offs == VAROFFS_NONE ) {
            continue;
        }
        var_t* d = vmem_var( dst, offs );
        if ( d == 0 ) {
            continue;
        }
        uint8_t base = s->type & VARTYPEM_BASE;
        if ( ( s->type & VARTYPEF_ARRAY ) == 0 ) {
            switch ( base ) {
                case VARTYPEV_FLOAT: d->v.dbl = s->v.dbl; break;
                case VARTYPEV_INT:   d->v.intval = s->v.intval; break;
                case VARTYPEV_STR:   vmem_copy_vstr( &d->v.str, &s->v.str ); break;
                default: break;
            }
            continue;
        }
        if ( ( d->assoc != 0 ) != ( s->assoc != 0 ) ) {
            continue;
        }
        if ( s->assoc ) {       // the destination gets a copy of the entries
            if ( d->aliased ) {
                continue;
            }
            assoc_empty( d->assoc, base );
            for ( size_t b=0; b < s->assoc->numbuckets; ++b ) {
                for ( const assoc_entry_t* e = s->assoc->buckets[b]; e; e = e->next ) {
                    assoc_entry_t* ne = assoc_entry( d->assoc, e->key, e->keylen );
                    if ( ne == 0 ) {
                        break;
                    }
                    switch ( base ) {
                        case VARTYPEV_FLOAT: ne->v.dbl = e->v.dbl; break;
                        case VARTYPEV_INT:   ne->v.intval = e->v.intval; break;
                        case VARTYPEV_STR:   vmem_copy_vstr( &ne->v.str, &e->v.str ); break;
                        default: break;
                    }
                }
            }
            continue;
        }
        if ( d->dynamic != s->dynamic || d->numdims != s->numdims || memcmp( d->lbound, s->lbound, sizeof(d->lbound) ) != 0 ) {
            continue;
        }
        if ( d->dynamic ) {     // the destination gets as many used elements as the source has
            if ( d->aliased || d->aliasrefs > 0 || !vmem_dyn_resize( d, s->numelems, s->numelems ) ) {
                continue;
            }
        } else if ( d->numelems != s->numelems || memcmp( d->dims, s->dims, sizeof(d->dims) ) != 0 ) {
            continue;
        }
        switch ( base ) {
            case VARTYPEV_FLOAT: memcpy( d->elems.dbls, s->elems.dbls, s->numelems * sizeof(double) ); break;
            case VARTYPEV_INT:   memcpy( d->elems.ints, s->elems.ints, s->numelems * sizeof(int16_t) ); break;
            case VARTYPEV_STR:
                for ( size_t k=0; k < s->numelems; ++k ) {
                    vmem_copy_vstr( &d->elems.strs[k], &s->elems.strs[k] );
                }
                break;
            default: break;
        }
    }
}

bool vmem_clear_var( varmem_t* vmem, uint16_t varoffs ) {
    var_t* var = vmem_var( vmem, varoffs );
    if ( var == 0 || ( var->type & VARTYPEF_FUNC ) != 0 || ( var->type & VARTYPEM_BASE ) == VARTYPEV_LABEL ) {
        return false;
    }
    if ( var->type & VARTYPEF_ARRAY ) {
        return vmem_erase_array( vmem, varoffs );
    }
    switch ( var->type & VARTYPEM_BASE ) {
        case VARTYPEV_STR:
            free( var->v.str.ptr );
            var->v.str.ptr = 0;
            var->v.str.len = 0;
            break;
        case VARTYPEV_INT:
            var->v.intval = 0;
            break;
        default:
            var->v.dbl = 0.0;
            break;
    }
    return true;
}
