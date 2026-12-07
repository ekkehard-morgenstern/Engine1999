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

#include "bascomp.h"
#include "gfxops.h"
#include "runtime.h"
#include "basdebug.h"
#include <ctype.h>

static void comp_set_numlit( uint8_t* data, double val );

void init_compiler( compiler_t* comp, struct _runtime_t* rt, program_t* pgm, bool keepmemory ) {
    comp->rt = rt;
    clear_iter( &comp->iter, pgm );
    comp->tokp     = 0;
    comp->tokend   = 0;
    comp->param    = 0;
    comp->number   = 0.0;
    comp->currtok  = TOK_NONE;
    comp->name     = 0;
    comp->namealloc = 0;
    comp->curfn    = NODE_NONE;
    comp->ctxstk   = 0;
    comp->libname  = 0;
    // CAUTION: Set the "keepmemory" flag only if you know what you're doing!
    if ( keepmemory ) {
        return;
    }
    comp->report   = 0;
    comp->halt     = 0;
    comp->userdata = 0;
    comp->nodes    = 0;
    comp->syntree  = NODE_NONE;
}

void cleanup_compiler( compiler_t* comp ) {
    while ( comp->ctxstk ) {
        comp_ctxstk_t* ctx = comp->ctxstk;
        comp->ctxstk = ctx->prev;
        free( ctx->param );
        free( ctx );
    }
    free( comp->param );
    comp->param = 0;
    free( comp->name );
    comp->name = 0;
    comp->namealloc = 0;
    comp_free_tree( comp );
}

const char* comp_prefixed_name( compiler_t* comp, const char* prefix, const void* name, size_t len ) {
    size_t plen = strlen( prefix );
    if ( plen + len + 1U > comp->namealloc ) {
        size_t alloc = plen + len + 1U < 64U ? 64U : plen + len + 1U;
        char* p = (char*) realloc( comp->name, alloc );
        if ( p == 0 ) {
            comp_error( comp, "Out of memory" );
        }
        comp->name = p;
        comp->namealloc = alloc;
    }
    memmove( comp->name + plen, name, len );    // the name may be in the buffer already
    memcpy( comp->name, prefix, plen );
    comp->name[ plen + len ] = '\0';
    return comp->name;
}

const char* comp_node_name( compiler_t* comp, const node_t* node, size_t skip ) {
    size_t len = node->datalen > skip ? node->datalen - skip : 0;
    return comp_prefixed_name( comp, "", node->data + skip, len );
}

void comp_set_tokens( compiler_t* comp, const uint8_t* tokens, size_t size ) {
    comp->tokp   = (uint8_t*) tokens;
    comp->tokend = tokens + size;
}

void comp_error( compiler_t* comp, const char* text ) {
    char buf[256];
    if ( comp->iter.hdr.lineno != LINENO_NONE && comp->libname != 0 ) {
        snprintf( buf, sizeof(buf), "? %s in line %u of the library %s\n", text, (unsigned) comp->iter.hdr.lineno, comp->libname );
    } else if ( comp->iter.hdr.lineno != LINENO_NONE ) {
        snprintf( buf, sizeof(buf), "? %s in line %u\n", text, (unsigned) comp->iter.hdr.lineno );
    } else {
        snprintf( buf, sizeof(buf), "? %s\n", text );
    }
    if ( comp->report ) {
        comp->report( comp, comp->userdata, buf );
    } else {
        fprintf( stderr, "%s", buf );
    }
    if ( comp->halt ) {
        comp->halt( comp, comp->userdata );
    } else {
        exit( EXIT_FAILURE );
    }
}

static void out_of_memory( compiler_t* comp ) ATTR_NORETURN;

static void out_of_memory( compiler_t* comp ) {
    comp_error( comp, "Out of memory" );
}

static char* dup_param( compiler_t* comp, const char* text ) {
    size_t len = strlen( text );
    char* copy = (char*) malloc( len + 1U );
    if ( copy == 0 ) {
        out_of_memory( comp );
    }
    memcpy( copy, text, len + 1U );
    return copy;
}

// builds node data from the current token's text: <type.8> <text...> (no terminator)
// the caller frees the result.
static uint8_t* comp_param_data( compiler_t* comp, uint8_t type, uint16_t* pdatalen ) {
    size_t len = comp->param ? strlen( comp->param ) : 0;
    if ( len > UINT16_MAX - 1U ) {
        comp_error( comp, "Name or literal too long" );
        return 0;
    }
    uint8_t* data = (uint8_t*) malloc( 1U + len );
    if ( data == 0 ) {
        out_of_memory( comp );
        return 0;
    }
    data[0] = type;
    if ( len ) {
        memcpy( &data[1], comp->param, len );
    }
    *pdatalen = (uint16_t)( 1U + len );
    return data;
}

void comp_push_context( compiler_t* comp ) {
    comp_ctxstk_t* ctx = (comp_ctxstk_t*) malloc( sizeof(comp_ctxstk_t) );
    if ( ctx == 0 ) {
        comp_error( comp, "Out of memory" );
        return;
    }
    ctx->prev = comp->ctxstk; comp->ctxstk = ctx;
    memcpy( &ctx->iter, &comp->iter, sizeof(pgmiter_t) );
    ctx->tokp = comp->tokp; ctx->tokend = comp->tokend; ctx->currtok = comp->currtok; ctx->currext = comp->currext;
    ctx->param = 0; ctx->number = comp->number;
    switch ( ctx->currtok ) {
        case TOK_HEXLIT: case TOK_DECLIT: case TOK_OCTLIT: case TOK_QUALIT: case TOK_BINLIT:
            ctx->number = comp->number;
            break;
        case TOK_IDENT: case TOK_NUMIDENT: case TOK_STRIDENT: case TOK_INTIDENT:
        case TOK_STRLIT: case TOK_SHLLIT: case TOK_QUOLIT: case TOK_BRKLIT: case TOK_BRCLIT:
            if ( comp->param ) {
                ctx->param = dup_param( comp, comp->param );
            }
            break;
    }
}

void comp_commit_context( compiler_t* comp ) {
    comp_ctxstk_t* ctx = comp->ctxstk;
    if ( ctx == 0 ) {
        return;
    }
    comp->ctxstk = ctx->prev;
    free( ctx->param );
    free( ctx );
}

void comp_pop_context( compiler_t* comp ) {
    comp_ctxstk_t* ctx = comp->ctxstk;
    if ( ctx == 0 ) {
        return;
    }
    comp->ctxstk = ctx->prev;
    memcpy( &comp->iter, &ctx->iter, sizeof(pgmiter_t) );
    comp->tokp = ctx->tokp; comp->tokend = ctx->tokend; comp->currtok = ctx->currtok; comp->currext = ctx->currext;
    switch ( comp->currtok ) {
        case TOK_HEXLIT: case TOK_DECLIT: case TOK_OCTLIT: case TOK_QUALIT: case TOK_BINLIT:
            comp->number = ctx->number;
            break;
        case TOK_IDENT: case TOK_NUMIDENT: case TOK_STRIDENT: case TOK_INTIDENT:
        case TOK_STRLIT: case TOK_SHLLIT: case TOK_QUOLIT: case TOK_BRKLIT: case TOK_BRCLIT:
            if ( ctx->param ) {
                free( comp->param );
                comp->param = ctx->param;   // ownership moves back to the compiler
                ctx->param = 0;
            }
            break;
    }
    free( ctx->param );
    free( ctx );
}

void comp_free_tree( compiler_t* comp ) {
    node_t* node = comp->nodes;
    while ( node ) {
        node_t* next = node->chain;
        free( node->branches );
        free( node );
        node = next;
    }
    comp->nodes = 0;
    comp->syntree = NODE_NONE;
}

bool comp_create_node( compiler_t* comp, node_t** pnode, uint8_t nodetype, uint8_t numbranches, uint16_t datalen,
    const void* pdata, ... ) {
    if ( comp == 0 || pnode == 0 || nodetype == NT_UNKNOWN || ( datalen != UINT16_C(0) && pdata == 0 ) ) {
        return false;
    }
    node_t* node = (node_t*) malloc( sizeof(node_t) + datalen );
    if ( node == 0 ) {
        return false;
    }
    node->branches = 0;
    node->numbranches = 0;
    node->maxbranches = 0;
    node->datalen = datalen;
    node->type = nodetype;
    if ( datalen ) {
        memcpy( node->data, pdata, datalen );
    }
    // chain the node, so that it is freed with the tree even if it gets abandoned
    node->chain = comp->nodes;
    comp->nodes = node;
    if ( numbranches ) {
        va_list ap; va_start( ap, pdata );
        bool ok = true;
        while ( numbranches-- ) {
            node_t* branch = va_arg( ap, node_t* );
            if ( !comp_add_branch( comp, node, branch ) ) {
                ok = false;
                break;
            }
        }
        va_end( ap );
        if ( !ok ) {
            return false;
        }
    }
    *pnode = node;
    return true;
}

bool comp_add_branch( compiler_t* comp, node_t* node, node_t* branch ) {
    // NOTE: a branch may be NODE_NONE, which stands for an optional branch that isn't present
    if ( node == NODE_NONE ) {
        return false;
    }
    if ( node->numbranches == node->maxbranches ) {
        size_t newmax = node->maxbranches ? node->maxbranches * 2U : 4U;
        node_t** newbranches = (node_t**) realloc( node->branches, newmax * sizeof(node_t*) );
        if ( newbranches == 0 ) {
            return false;
        }
        node->branches = newbranches;
        node->maxbranches = newmax;
    }
    node->branches[ node->numbranches++ ] = branch;
    return true;
}

bool comp_eat_list( compiler_t* comp, node_t** pnode, uint8_t nodetype, comp_eatfn_t element_eater, uint8_t septok,
    const char* errortext ) {
    // list := element { SEPTOK element } .  -- if SEPTOK is TOK_EOL, there's no separator token
    node_t* expr1 = NODE_NONE;
    if ( !element_eater( comp, &expr1 ) || expr1 == NODE_NONE ) {
        return false;
    }
    node_t* node = NODE_NONE;
    for (;;) {
        bool mandatory = false; node_t* expr2 = NODE_NONE;
        if ( septok != TOK_EOL && comp->currtok == septok ) {
            // read next token
            if ( !comp_fetchtok( comp ) ) {
                // stop processing
                break;
            }
            mandatory = true;   // the following expression is mandatory
        } else if ( septok != TOK_EOL ) {
            // have a separator, but it's not present
            break;
        }
        if ( !element_eater( comp, &expr2 ) || expr2 == NODE_NONE ) {
            // (a separator may also be followed by a comment: "PRINT 1: 'note")
            if ( mandatory && !( septok == TOK_COLON && comp->currtok == TOK_QUOLIT ) ) {  // mandatory expression missing: stop
                comp_error( comp, errortext );
            }
            // stop processing
            break;
        }
        // we have now a new branch; first see if we already have a node or need to create one
        if ( node == NODE_NONE ) {
            if ( !comp_create_node( comp, &node, nodetype, UINT8_C(2), UINT16_C(0), 0, expr1, expr2 ) ||
                 node == NODE_NONE ) {
                // failed to create node: cancel operation
OOM:            out_of_memory( comp );
                break;
            }
        } else {
            // the node already exists: add a new branch
            if ( !comp_add_branch( comp, node, expr2 ) ) {
                // something went wrong: cancel
                goto OOM;
            }
        }
        // successful, continue
    }
    // either return node with what we already have, or just the first branch
    *pnode = node != NODE_NONE ? node : expr1;
    return true;
}

bool comp_eat_numexlist( compiler_t* comp, node_t** pnode ) {
    // num-ex-list := num-expr { TOK_COMMA num-expr } .
    return comp_eat_list( comp, pnode, NT_NUMEXLIST, comp_eat_numexpr, TOK_COMMA, "Numeric expression expected" );
}

bool comp_eat_strexlist( compiler_t* comp, node_t** pnode ) {
    // str-ex-list := str-expr { TOK_COMMA str-expr } .
    return comp_eat_list( comp, pnode, NT_STREXLIST, comp_eat_strexpr, TOK_COMMA, "String expression expected" );
}

bool comp_eat_exprlist( compiler_t* comp, node_t** pnode ) {
    // expr-list := expr { TOK_COMMA expr } .
    return comp_eat_list( comp, pnode, NT_EXPRLIST, comp_eat_expr, TOK_COMMA, "Expression expected" );
}

bool comp_eat_arrayindex( compiler_t* comp, node_t** pnode ) {
    // array-index := num-ex-list | str-expr .
    if ( comp_eat_numexlist( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    node_t* key = NODE_NONE;
    if ( comp_eat_strexpr( comp, &key ) && key != NODE_NONE ) {
        // a string in parentheses behind a name: the key of an associative array (a name that is no such array: comp_eat_varref() says so)
        if ( !comp_create_node( comp, pnode, NT_ARRAYKEY, UINT8_C(1), UINT16_C(0), 0, key ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    return false;
}

bool comp_eat_arraysub( compiler_t* comp, node_t** pnode ) {
    /*
        NT_ARRAYSUB     array subscript
            data: none
            branches: 1
                - points to either NT_NUMEXLIST or string expression
            immediate processing: none
    */
    // array-sub := TOK_LPAREN array-index TOK_RPAREN .
    if ( comp->currtok == TOK_LPAREN ) {
        if ( !comp_fetchtok( comp ) ) {
ERROR:      comp_error( comp, "Array index expected" );
            return false;
        }
        node_t* arrayindexnode = NODE_NONE;
        if ( !comp_eat_arrayindex( comp, &arrayindexnode ) || arrayindexnode == NODE_NONE ) {
            goto ERROR;
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        if ( !comp_create_node( comp, pnode, NT_ARRAYSUB, UINT8_C(1), UINT16_C(0), 0, arrayindexnode ) ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    return false;
}

bool comp_node_iter_branches( compiler_t* comp, node_t* node, void* userdata, bool (*callback)( void*, node_t* ) ) {
    if ( node == NODE_NONE || node->numbranches == 0 || callback == 0 ) {
        return false;
    }
    for ( size_t i=0; i < node->numbranches; ++i ) {
        if ( !callback( userdata, node->branches[i] ) ) {
            return false;
        }
    }
    return true;
}

double comp_extract_float( const uint8_t* mem, uint16_t offs ) {
    uint64_t val =
        ( ( (uint64_t) mem[ offs      ] ) << UINT8_C(56) ) |
        ( ( (uint64_t) mem[ offs + 1U ] ) << UINT8_C(48) ) |
        ( ( (uint64_t) mem[ offs + 2U ] ) << UINT8_C(40) ) |
        ( ( (uint64_t) mem[ offs + 3U ] ) << UINT8_C(32) ) |
        ( ( (uint32_t) mem[ offs + 4U ] ) << UINT8_C(24) ) |
        ( ( (uint32_t) mem[ offs + 5U ] ) << UINT8_C(16) ) |
        ( ( (uint16_t) mem[ offs + 6U ] ) << UINT8_C( 8) ) |
                       mem[ offs + 7U ]                    ;
    union {
        uint64_t ui64;
        double   dbl;
    } u;
    u.ui64 = val;
    return u.dbl;
}

/*
static void comp_write_float( uint8_t* mem, uint16_t offs, double val ) {
    union {
        uint64_t ui64;
        double   dbl;
    } u;
    u.dbl = val;
    mem[ offs      ] = (uint8_t)( u.ui64 >> UINT8_C(56) );
    mem[ offs + 1U ] = (uint8_t)( u.ui64 >> UINT8_C(48) );
    mem[ offs + 2U ] = (uint8_t)( u.ui64 >> UINT8_C(40) );
    mem[ offs + 3U ] = (uint8_t)( u.ui64 >> UINT8_C(32) );
    mem[ offs + 4U ] = (uint8_t)( u.ui64 >> UINT8_C(24) );
    mem[ offs + 5U ] = (uint8_t)( u.ui64 >> UINT8_C(16) );
    mem[ offs + 6U ] = (uint8_t)( u.ui64 >> UINT8_C( 8) );
    mem[ offs + 7U ] = (uint8_t)( u.ui64                );
}
*/

static bool comp_gather_dims( void* userdata, node_t* node ) {
    compiler_t* comp = (compiler_t*) userdata;
    if ( comp->numdim >= MAXDIM ) {
        comp_error( comp, "Too many dimensions" );
        return false;
    }
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = node->type;
    if ( nodetype != NT_NUMLIT ) {
        if ( nodetype == NT_NUMEXPR ) {
            if ( !comp_node_iter_branches( comp, node, comp, comp_gather_dims ) ) {
                return false;
            }
            return true;
        }
        comp_error( comp, "Number expected" );
        return false;
    }
    uint16_t datalen = node->datalen;
    if ( datalen != UINT16_C(8) ) {
        comp_error( comp, "Bad number" );
        return false;
    }
    double val = comp_extract_float( node->data, 0 );
    if ( val < 1.0 || val >= 65536.0 ) {
        comp_error( comp, "Dimension out of range" );
        return false;
    }
    uint16_t v16 = (uint16_t)( (int64_t) val );
    comp->arraydim[ comp->numdim++ ] = v16;
    return true;
}

bool comp_eat_arraydimdecl( compiler_t* comp, node_t** pnode ) {
    /*
    NT_ARRAYDIMDECL array dimension declaration
        data:
            - 1 byte (TOK_DYNAMIC or TOK_ASSOC), if specified
            - 2 bytes per dimension of size information, if specified
        branches: none
        immediate processing:
            - if given, the numeric expressions are evaluated to
              see if they're constant. it's an error if they aren't.
            - the total size of the expected array is computed
              it's an error if it's too small or too large.
            - this computes the list of output dimensions
    */
    // array-dim-decl := num-expr-list | TOK_DYNAMIC | TOK_ASSOC .
    uint8_t data = TOK_EOL; uint16_t datalen = UINT16_C(0);
    if ( comp->currtok == TOK_DYNAMIC || comp->currtok == TOK_ASSOC ) {
        data = comp->currtok; ++datalen;
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( !comp_create_node( comp, pnode, NT_ARRAYDIMDECL, UINT8_C(0), datalen, &data ) || *pnode == NODE_NONE ) {
OOM:        out_of_memory( comp );
            return false;
        }
        return true;
    }
    node_t* numexpr = NODE_NONE;
    if ( !comp_eat_numexlist( comp, &numexpr ) || numexpr == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    comp->numdim = UINT8_C(0);
    if ( numexpr->type == NT_NUMEXLIST ) {
        // multiple dimensions
        if ( !comp_node_iter_branches( comp, numexpr, comp, comp_gather_dims ) ) {
            return false;
        }
    } else if ( !comp_gather_dims( comp, numexpr ) ) { // single dimension
        return false;
    }
    // make sure we have at least one dimension
    if ( comp->numdim == UINT8_C(0) ) {
        comp_error( comp, "Internal error (zero dimensions)" );
        return false;
    }
    // finally, create the node
    uint16_t datalen2 = ( (uint16_t) comp->numdim ) * UINT16_C(2);
    uint8_t  data2[ MAXDIM * 2U ];
    size_t   totalsize = 0;
    for ( uint8_t i=UINT8_C(0); i < comp->numdim; ++i ) {
        if ( totalsize == 0 ) {
            totalsize += comp->arraydim[i];
        } else if ( comp->arraydim[i] && totalsize > SIZE_MAX / comp->arraydim[i] ) {
LARGE:      comp_error( comp, "Array too large" );
            return false;
        } else {
            totalsize *= comp->arraydim[i];
        }
        data2[ i * 2U      ] = (uint8_t)( comp->arraydim[i] >> UINT8_C(8) );
        data2[ i * 2U + 1U ] = (uint8_t)  comp->arraydim[i];
    }
    if ( totalsize == 0 || totalsize > MAXELEMS ) {
        goto LARGE;
    }
    if ( !comp_create_node( comp, pnode, NT_ARRAYDIMDECL, UINT8_C(0), datalen2, data2 ) || *pnode == NODE_NONE ) {
        goto OOM;
    }
    return true;
}

bool comp_eat_arraydecl( compiler_t* comp, node_t** pnode ) {
    /*
     NT_ARRAYDECL    array declaration
        data:
            - 1 byte of type indicator, 2 bytes of variable offset
        branches: none
        immediate processing:
            - the variable is looked up, to see if it exists
            - if it does, it's an error
            - if it doesn't, the variable is created, and the type and
              offset stored in the data field
    */
    // array-decl := any-base-var-ref TOK_LPAREN array-dim-decl TOK_RPAREN .
    node_t* varnode = NODE_NONE;
    if ( !comp_eat_anybasevarref( comp, &varnode ) || varnode == NODE_NONE ) {
        return false;
    }
    if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Opening parenthesis '(' expected" );
        return false;
    }
    node_t* declnode = NODE_NONE;
    if ( !comp_eat_arraydimdecl( comp, &declnode ) || declnode == NODE_NONE ) {
        comp_error( comp, "Array dimension declaration expected" );
        return false;
    }
    if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Closing parenthesis ')' expected" );
        return false;
    }

    // read dimension declaration
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    if ( declnode->type != NT_ARRAYDIMDECL || declnode->numbranches != 0 ) {
        comp_error( comp, "Internal error (NT_ARRAYDIMDECL expected)" );
        return false;
    }

    uint16_t datalen = declnode->datalen;
    bool dynamic = false;
    bool assoc = datalen == UINT16_C(1) && declnode->data[0] == TOK_ASSOC;
    if ( datalen <= UINT16_C(1) ) { // DYNAMIC or ASSOC
        if ( datalen != UINT16_C(1) ) {
            comp_error( comp, "Internal error (array dimension declaration)" );
            return false;
        }
        dynamic = declnode->data[0] == TOK_DYNAMIC;
    }

    const uint8_t* datap = declnode->data;
    uint16_t numdims = dynamic || assoc ? UINT16_C(1) : datalen / UINT16_C(2);
    if ( numdims > MAXDIM ) {
        comp_error( comp, "Internal error (unexpected number of dimensions)" );
        return false;
    }
    uint16_t dims[MAXDIM];
    for ( uint16_t i=0; i < numdims && !dynamic && !assoc; ++i ) {
        dims[i] = (uint16_t)( ( ( (uint16_t) datap[0] ) << UINT8_C(8) ) | datap[1] );
        datap += UINT16_C(2);
    }

    /*
        NT_NUMBASEVARREF    numeric base variable reference
        NT_STRBASEVARREF    string base variable reference
            data:
                - 1 byte of type indicator, n bytes of name
    */
    // read variable reference
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    datalen  = varnode->datalen;
    datap = varnode->data;
    const char* name = 0;
    uint8_t vartype = VARTYPEF_ARRAY;
    if ( varnode->type == NT_NUMBASEVARREF || varnode->type == NT_STRBASEVARREF ) {
        if ( datalen < UINT16_C(2) ) {
            comp_error( comp, "Internal error (fault in variable reference)" );
            return false;
        }
        // data:
        //    - 1 byte of type indicator, n bytes of name
        vartype |= datap[0] & VARTYPEM_BASE;
        name = comp_node_name( comp, varnode, 1U );
    } else {
        comp_error( comp, "Internal error (base variable reference expected)" );
        return false;
    }

    uint16_t varoffs = VAROFFS_NONE;
    bool ok = assoc ? vmem_create_assoc( &comp->rt->varmem, vartype, name, &varoffs ) :
              dynamic ? vmem_create_dynamic( &comp->rt->varmem, vartype, name, &varoffs ) :
              vmem_create_var( &comp->rt->varmem, vartype, name, numdims, dims, UINT8_C(0), 0, &varoffs );
    if ( !ok || varoffs == VAROFFS_NONE ) {
        comp_error( comp, "Failed to create variable" );
        return false;
    }

    uint8_t data[3];
    data[0] = vartype;
    data[1] = (uint8_t)( varoffs >> UINT8_C(8) );
    data[2] = (uint8_t)  varoffs;

    if ( !comp_create_node( comp, pnode, NT_ARRAYDECL, UINT8_C(0), UINT16_C(3), data ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }

    return true;
}

bool comp_eat_arraydecllist( compiler_t* comp, node_t** pnode ) {
    /*
        NT_ARRAYDECLLIST    array declaration list
            data: none
            branches: the NT_ARRAYDECL nodes
    */
    // array-decl-list := array-decl { TOK_COMMA array-decl } .
    return comp_eat_list( comp, pnode, NT_ARRAYDECLLIST, comp_eat_arraydecl, TOK_COMMA, "Array declaration expected" );
}

bool comp_eat_emptyarrayref( compiler_t* comp, node_t** pnode ) {
    /*
        NT_EMPTYARRAYREF    empty array reference, needed for ERASE statement
            data:
                - 1 byte of type indicator, 2 bytes of variable offset
            branches: none
            immediate processing:
                - the array is looked up, it's an error if it doesn't exist
                - the variable offset is encoded in the data field

        ATTENTION:
            - there's a problem when generated code erases a variable that is subsequently used or redefined.
            - this needs to be solved TBD FIXME
    */
    // empty-array-ref := any-base-var-ref TOK_LPAREN TOK_RPAREN .
    node_t* varnode = NODE_NONE;
    if ( !comp_eat_anybasevarref( comp, &varnode ) || varnode == NODE_NONE ) {
        return false;
    }
    if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Opening parenthesis '(' expected" );
        return false;
    }
    if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Closing parenthesis ')' expected" );
        return false;
    }
    /*
        NT_NUMBASEVARREF    numeric base variable reference
        NT_STRBASEVARREF    string base variable reference
            data:
                - 1 byte of type indicator, n bytes of name
    */
    // read variable reference
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint16_t datalen  = varnode->datalen;
    const uint8_t* datap = varnode->data;
    const char* name = 0;
    uint8_t vartype = VARTYPEF_ARRAY;
    if ( varnode->type == NT_NUMBASEVARREF || varnode->type == NT_STRBASEVARREF ) {
        if ( datalen < UINT16_C(2) ) {
            comp_error( comp, "Internal error (fault in variable reference)" );
            return false;
        }
        // data:
        //    - 1 byte of type indicator, n bytes of name
        vartype |= datap[0] & VARTYPEM_BASE;
        name = comp_node_name( comp, varnode, 1U );
    } else {
        comp_error( comp, "Internal error (base variable reference expected)" );
        return false;
    }
    uint16_t varoffs = VAROFFS_NONE;
    bool ok = vmem_lookup_var( &comp->rt->varmem, vartype, name, &varoffs );
    if ( !ok || varoffs == VAROFFS_NONE ) {
        comp_error( comp, "Undefined variable" );
        return false;
    }
    /*
            data:
                - 1 byte of type indicator, 2 bytes of variable offset
            branches: none
            immediate processing:
                - the array is looked up, it's an error if it doesn't exist
                - the variable offset is encoded in the data field
    */
    uint8_t data[3];
    data[0] = vartype;
    data[1] = (uint8_t)( varoffs >> UINT8_C(8) );
    data[2] = (uint8_t)  varoffs;
    if ( !comp_create_node( comp, pnode, NT_EMPTYARRAYREF, UINT8_C(0), UINT16_C(3), data ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }

    return true;
}

bool comp_eat_emptyarrayreflist( compiler_t* comp, node_t** pnode ) {
    /*
        NT_EMPTYARRAYREFLIST    empty array reference list
            data: none
            branches: the NT_EMPTYARRAYREF nodes
    */
    // empty-array-ref-list := empty-array-ref { TOK_COMMA empty-array-ref } .
    return comp_eat_list( comp, pnode, NT_EMPTYARRAYREFLIST, comp_eat_emptyarrayref, TOK_COMMA, "Array reference expected" );
}

bool comp_eat_numbasevarref( compiler_t* comp, node_t** pnode ) {
    /*
        NT_NUMBASEVARREF    numeric base variable reference
            data:
                - 1 byte of type indicator, n bytes of name
            branches: none
            immediate processing: none (!)
            note:
                - because it's used in compound contexts, the variable reference
                  cannot be resolved here.
    */
    // num-base-var-ref := TOK_NUMIDENT | TOK_INTIDENT .

    if ( comp->currtok != TOK_NUMIDENT && comp->currtok != TOK_INTIDENT ) {
        return false;
    }
    uint16_t datalen = 0;
    uint8_t* data = comp_param_data( comp, comp->currtok == TOK_NUMIDENT ? VARTYPEV_FLOAT : VARTYPEV_INT, &datalen );
    if ( data == 0 ) {
        return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        free( data );
        return false;
    }

    bool ok = comp_create_node( comp, pnode, NT_NUMBASEVARREF, UINT8_C(0), datalen, data ) && *pnode != NODE_NONE;
    free( data );
    if ( !ok ) {
        out_of_memory( comp );
        return false;
    }

    return true;
}

static bool comp_eat_varref( compiler_t* comp, node_t** pnode, uint8_t basetype,
    bool (*baseeater)( compiler_t*, node_t** ), uint8_t nodetype ) {

    /*
        NT_NUMVARREF        numeric variable reference
        NT_STRVARREF        string variable reference
            data:
                - 1 byte of type indicator
                - 2 bytes of variable offset
            branches:
                - list of array index expressions
    */
    // num-var-ref      := num-base-var-ref [ array-sub ] .
    node_t* varnode = NODE_NONE;
    if ( !baseeater( comp, &varnode ) || varnode == NODE_NONE ) {
        return false;
    }
    node_t* arraysubnode = NODE_NONE; node_t* arrayindexnode = NODE_NONE;
    if ( !comp_eat_arraysub( comp, &arraysubnode ) || varnode == NODE_NONE ) {
        arrayindexnode = NODE_NONE;
    } else {    // NT_ARRAYSUB
        /*
            NT_ARRAYSUB     array subscript
                data: none
                branches: 1
                    - points to either NT_NUMEXLIST or string expression
                immediate processing: none
        */
        //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
        //  <nodepos.16> <nextbranch.16>
        if ( arraysubnode->type != NT_ARRAYSUB ) {
NOSUB:      comp_error( comp, "Internal error (array subscript expected)" );
            return false;
        }
        if ( arraysubnode->numbranches == 0 ) {
            goto NOSUB;
        }
        arrayindexnode = arraysubnode->branches[0];
        if ( arrayindexnode == NODE_NONE ) {
            goto NOSUB;
        }
    }

    /*
        NT_NUMBASEVARREF    numeric base variable reference
        NT_STRBASEVARREF    string base variable reference
            data:
                - 1 byte of type indicator, n bytes of name
    */
    // read variable reference
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint16_t datalen  = varnode->datalen;
    const uint8_t* datap = varnode->data;
    const char* name = 0;
    uint8_t vartype = arraysubnode != NODE_NONE ? VARTYPEF_ARRAY : UINT8_C(0);
    if ( varnode->type == basetype ) {
        if ( datalen < UINT16_C(2) ) {
            comp_error( comp, "Internal error (fault in variable reference)" );
            return false;
        }
        // data:
        //    - 1 byte of type indicator, n bytes of name
        vartype |= datap[0] & VARTYPEM_BASE;
        name = comp_node_name( comp, varnode, 1U );
    } else {
        comp_error( comp, "Internal error (base variable reference expected)" );
        return false;
    }

    // lookup or create variable
    uint16_t varoffs = VAROFFS_NONE;
    bool ok = vmem_lookup_var( &comp->rt->varmem, vartype, name, &varoffs );
    if ( ( !ok || varoffs == VAROFFS_NONE ) && arrayindexnode != NODE_NONE && arrayindexnode->type == NT_ARRAYKEY ) {
        // a string subscript of a name that is not an array (roadmap item 113): not a function the Engine has either
        comp_error( comp, "Unknown function or array with a string subscript" );
        return false;
    }
    if ( !ok || varoffs == VAROFFS_NONE ) {
        // variable not found: create it
        if ( vartype & VARTYPEF_ARRAY ) {
            // default array: single dimension, 10 elements
            uint16_t dim = UINT16_C(10);
            ok = vmem_create_var( &comp->rt->varmem, vartype, name, UINT8_C(1), &dim, UINT8_C(0), 0, &varoffs );
        } else {
            // default regular variable, initialized to 0 or empty string
            ok = vmem_create_var( &comp->rt->varmem, vartype, name, UINT8_C(0), 0, UINT8_C(0), 0, &varoffs );
        }
        if ( !ok || varoffs == VAROFFS_NONE ) {
            out_of_memory( comp );
            return false;
        }
    }

    // create result node
    /*
            data:
                - 1 byte of type indicator
                - 2 bytes of variable offset
            branches:
                - list of array index expressions
    */
    uint8_t data[3];
    data[0] = vartype;
    data[1] = (uint8_t)( varoffs >> UINT8_C(8) );
    data[2] = (uint8_t)  varoffs;

    if ( arrayindexnode != NODE_NONE ) {
        ok = comp_create_node( comp, pnode, nodetype, UINT8_C(1), UINT8_C(3), data, arrayindexnode );
    } else {
        ok = comp_create_node( comp, pnode, nodetype, UINT8_C(0), UINT8_C(3), data );
    }
    if ( !ok || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }

    return true;
}

bool comp_eat_numvarref( compiler_t* comp, node_t** pnode ) {
    return comp_eat_varref( comp, pnode, NT_NUMBASEVARREF, comp_eat_numbasevarref, NT_NUMVARREF );
}

bool comp_eat_strbasevarref( compiler_t* comp, node_t** pnode ) {
    /*
        NT_STRBASEVARREF    string base variable reference
            data:
                - 1 byte of type indicator, n bytes of name
            branches: none
            immediate processing: none (!)
            note:
                - because it's used in compound contexts, the variable reference
                  cannot be resolved here.
    */
    // str-base-var-ref := TOK_STRIDENT .

    if ( comp->currtok != TOK_STRIDENT ) {
        return false;
    }
    uint16_t datalen = 0;
    uint8_t* data = comp_param_data( comp, VARTYPEV_STR, &datalen );
    if ( data == 0 ) {
        return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        free( data );
        return false;
    }

    bool ok = comp_create_node( comp, pnode, NT_STRBASEVARREF, UINT8_C(0), datalen, data ) && *pnode != NODE_NONE;
    free( data );
    if ( !ok ) {
        out_of_memory( comp );
        return false;
    }

    return true;
}

bool comp_eat_strvarref( compiler_t* comp, node_t** pnode ) {
    return comp_eat_varref( comp, pnode, NT_STRBASEVARREF, comp_eat_strbasevarref, NT_STRVARREF );
}

bool comp_eat_anybasevarref( compiler_t* comp, node_t** pnode ) {
    /*
        NT_NUMBASEVARREF    numeric base variable reference
        NT_STRBASEVARREF    string base variable reference
            data:
                - 1 byte of type indicator, n bytes of name
            branches: none
            immediate processing: none (!)
            note:
                - because it's used in compound contexts, the variable reference
                  cannot be resolved here.
    */
    // any-base-var-ref := TOK_NUMIDENT | TOK_INTIDENT | TOK_STRIDENT .

    if ( comp->currtok != TOK_NUMIDENT && comp->currtok != TOK_INTIDENT && comp->currtok != TOK_STRIDENT ) {
        return false;
    }
    uint8_t vartype = VARTYPEV_FLOAT;
    if ( comp->currtok == TOK_STRIDENT ) {
        vartype = VARTYPEV_STR;
    } else if ( comp->currtok == TOK_INTIDENT ) {
        vartype = VARTYPEV_INT;
    }
    uint16_t datalen = 0;
    uint8_t* data = comp_param_data( comp, vartype, &datalen );
    if ( data == 0 ) {
        return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        free( data );
        return false;
    }

    uint8_t nodetype = vartype == VARTYPEV_STR ? NT_STRBASEVARREF : NT_NUMBASEVARREF;

    bool ok = comp_create_node( comp, pnode, nodetype, UINT8_C(0), datalen, data ) && *pnode != NODE_NONE;
    free( data );
    if ( !ok ) {
        out_of_memory( comp );
        return false;
    }

    return true;
}

bool comp_eat_numlit( compiler_t* comp, node_t** pnode ) {
    // dec-lit := TOK_DECLIT | TOK_DEC0 .. TOK_DEC9 .
    // num-lit := dec-lit | TOK_HEXLIT | TOK_OCTLIT | TOK_QUALIT | TOK_BINLIT .
    double num = 0;
    uint8_t tok = comp->currtok;
    switch ( tok ) {
        case TOK_DECLIT: case TOK_HEXLIT: case TOK_OCTLIT: case TOK_QUALIT: case TOK_BINLIT:
            num = comp->number;
            break;
        case TOK_DEC0: case TOK_DEC1: case TOK_DEC2: case TOK_DEC3: case TOK_DEC4:
        case TOK_DEC5: case TOK_DEC6: case TOK_DEC7: case TOK_DEC8: case TOK_DEC9:
            num = tok - TOK_DEC0;
            break;
        default:
            return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    /*
        NT_DECLIT       decimal literal
            data:
                - numeric value, 8 bytes in network byte order
            immediate processing:
                - consumes TOK_DECLIT or TOK_DEC0..DEC9, and generates a floating-point representation,
                  which is then stored into the data field.

        NT_NUMLIT       numeric literal
            data:
                - numeric value, 8 bytes in network byte order
            immediate processing:
                - attempts NT_DECLIT first, and if successful, returns it as a NT_NUMLIT node.
                - otherwise, attempts the other number base literals (hex, oct, quad and bin)
    */
    union {
        uint64_t    ui64;
        double      dbl;
    } u;
    u.dbl = num;
    uint8_t data[8];
    data[0] = (uint8_t)( u.ui64 >> UINT8_C(56) );
    data[1] = (uint8_t)( u.ui64 >> UINT8_C(48) );
    data[2] = (uint8_t)( u.ui64 >> UINT8_C(40) );
    data[3] = (uint8_t)( u.ui64 >> UINT8_C(32) );
    data[4] = (uint8_t)( u.ui64 >> UINT8_C(24) );
    data[5] = (uint8_t)( u.ui64 >> UINT8_C(16) );
    data[6] = (uint8_t)( u.ui64 >> UINT8_C( 8) );
    data[7] = (uint8_t)( u.ui64                );
    if ( !comp_create_node( comp, pnode, NT_NUMLIT, UINT8_C(0), UINT16_C(8), data ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_strlit( compiler_t* comp, node_t** pnode ) {
    // str-lit := TOK_STRLIT | TOK_SHLLIT | TOK_BRKLIT | TOK_BRCLIT .
    /*
       NT_STRLIT       string literal
        data:
            - 1 byte of type indicator (can be string, shell, bracket or brace literal)
            - n bytes of text
        branches: none
        note:
            - note that shell/bracket/brace literals aren't evaluated here, just gathered.
    */
    switch ( comp->currtok ) {
        case TOK_STRLIT:
        case TOK_SHLLIT:
        case TOK_BRKLIT:
        case TOK_BRCLIT:
            break;
        default:
            return false;
    }
    uint16_t datalen = 0;
    uint8_t* data = comp_param_data( comp, comp->currtok, &datalen );
    if ( data == 0 ) {
        return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        free( data );
        return false;
    }
    bool ok = comp_create_node( comp, pnode, NT_STRLIT, UINT8_C(0), datalen, data ) && *pnode != NODE_NONE;
    free( data );
    if ( !ok ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_strlits( compiler_t* comp, node_t** pnode ) {
    // str-lits := str-lit { str-lit } .
    /*
        NT_STRLITS      string literals
            data: none
            branches:
                - list of string literals (NT_STRLIT)
    */
    return comp_eat_list( comp, pnode, NT_STRLITS, comp_eat_strlit, TOK_EOL, "String literal expected" );
}

bool comp_eat_numusrfnname( compiler_t* comp, node_t** pnode ) {
    // num-usr-fn-name := TOK_FN ( TOK_NUMIDENT | TOK_INTIDENT ) .
    if ( comp->currtok != TOK_FN ) {
        return false;
    }
    comp_push_context( comp );
    uint8_t tok = TOK_EOL;
    if ( !comp_fetchtok( comp ) || ( tok = comp->currtok, ( tok != TOK_NUMIDENT && tok != TOK_INTIDENT ) ) ||
         !comp_fetchtok( comp ) ) {
        comp_pop_context( comp );
        return false;
    }
    comp_commit_context( comp );

    /*
        NT_NUMUSRFNNAME     numeric user function name
            data:
                - 1 byte of type indicator
                - n bytes of name
    */
    uint16_t datalen = 0;
    uint8_t* data = comp_param_data( comp, tok == TOK_NUMIDENT ? VARTYPEV_FLOAT : VARTYPEV_INT, &datalen );
    if ( data == 0 ) {
        return false;
    }

    bool ok = comp_create_node( comp, pnode, NT_NUMUSRFNNAME, UINT8_C(0), datalen, data ) && *pnode != NODE_NONE;
    free( data );
    if ( !ok ) {
        out_of_memory( comp );
        return false;
    }

    return true;
}

bool comp_eat_strusrfnname( compiler_t* comp, node_t** pnode ) {
    // str-usr-fn-name := TOK_FN TOK_STRIDENT .
    if ( comp->currtok != TOK_FN ) {
        return false;
    }
    comp_push_context( comp );
    uint8_t tok = TOK_EOL;
    if ( !comp_fetchtok( comp ) || ( tok = comp->currtok, tok != TOK_STRIDENT ) ||
         !comp_fetchtok( comp ) ) {
        comp_pop_context( comp );
        return false;
    }
    comp_commit_context( comp );

    /*
        NT_STRUSRFNNAME     string user function name
            data:
                - 1 byte of type indicator
                - n bytes of name
    */
    uint16_t datalen = 0;
    uint8_t* data = comp_param_data( comp, VARTYPEV_STR, &datalen );
    if ( data == 0 ) {
        return false;
    }

    bool ok = comp_create_node( comp, pnode, NT_STRUSRFNNAME, UINT8_C(0), datalen, data ) && *pnode != NODE_NONE;
    free( data );
    if ( !ok ) {
        out_of_memory( comp );
        return false;
    }

    return true;
}

bool comp_eat_usrfnarg( compiler_t* comp, node_t** pnode ) {
    // usr-fn-arg := any-base-var-ref [ TOK_LPAREN TOK_RPAREN ] .
    /*
        NT_USRFNARG         user function argument
            data:
                - 1 byte of type indicator
                - n bytes of name (NUL-terminated)
    */
    node_t* namenode = NODE_NONE;
    if ( !comp_eat_anybasevarref( comp, &namenode ) || namenode == NODE_NONE ) {
        return false;
    }
    bool is_array = false;
    if ( comp->currtok == TOK_LPAREN && comp_fetchtok( comp ) ) {
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
        }
        is_array = true;
    }
    /*
        NT_NUMBASEVARREF    numeric base variable reference
        NT_STRBASEVARREF    numeric base variable reference
            data:
                - 1 byte of type indicator, n bytes of name
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nodetype = namenode->type;
    if ( nodetype != NT_NUMBASEVARREF && nodetype != NT_STRBASEVARREF ) {
UNEXP:  comp_error( comp, "Internal error (unexpected node type)" );
        return false;
    }
    uint16_t datalen = namenode->datalen;
    if ( datalen < 2U || datalen == UINT16_MAX ) {
        goto UNEXP;
    }
    const uint8_t* datap = namenode->data;
    // data is the type indicator, the name and a NUL terminator
    uint8_t* data = (uint8_t*) malloc( (size_t) datalen + 1U );
    if ( data == 0 ) {
        out_of_memory( comp );
        return false;
    }
    data[0] = datap[0] & VARTYPEM_BASE;
    if ( is_array ) {
        data[0] |= VARTYPEF_ARRAY;
    }
    memcpy( &data[1], &datap[1], datalen - 1U );
    data[ datalen ] = '\0';
    bool ok = comp_create_node( comp, pnode, NT_USRFNARG, UINT8_C(0), (uint16_t)( datalen + 1U ), data ) && *pnode != NODE_NONE;
    free( data );
    if ( !ok ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_usrfnarglist( compiler_t* comp, node_t** pnode ) {
    // usr-fn-arg-list := usr-fn-arg { TOK_COMMA usr-fn-arg } .
    /*
    NT_USERFNARGLIST    user function argument list
        branches:
            - 2 or more branches of user function argument declarations
        immediate processing:
            - generated only if there are more than 2 arguments
    */
    return comp_eat_list( comp, pnode, NT_USERFNARGLIST, comp_eat_usrfnarg, TOK_COMMA, "User function argument expected" );
}

bool comp_eat_anyusrfnname( compiler_t* comp, node_t** pnode ) {
    // any-usr-fn-name := num-usr-fn-name | str-usr-fn-name .
    if ( comp_eat_numusrfnname( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_strusrfnname( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

bool comp_eat_singlelineusrfnbody( compiler_t* comp, node_t** pnode ) {
    // singleline-usr-fn-body := TOK_EQ expr .
    if ( comp->currtok != TOK_EQ ) {
        return false;
    }
    node_t* exprnode = NODE_NONE;
    if ( !comp_fetchtok( comp ) || !comp_eat_expr( comp, &exprnode ) || exprnode == NODE_NONE ) {
        comp_error( comp, "Expression expected" );
        return false;
    }
    /*
        NT_SINGLELINEUSRFNBODY  single-line user function body
            branches:
                - 1 branch of expression
    */
    if ( !comp_create_node( comp, pnode, NT_SINGLELINEUSERFNBODY, UINT8_C(1), UINT8_C(0), 0, exprnode ) ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_multilineusrfnbody( compiler_t* comp, node_t** pnode ) {
    // multiline-usr-fn-body := TOK_EOL stmt-lines TOK_END TOK_FN .
    if ( comp->currtok != TOK_EOL ) {
        return false;
    }
    node_t* stmtlines = NODE_NONE;
    if ( !comp_fetchtok( comp ) || !comp_eat_stmtlines( comp, &stmtlines ) || stmtlines == NODE_NONE ) {
        comp_error( comp, "Function body expected" );
        return false;
    }
    if ( comp->currtok != TOK_END || !comp_fetchtok( comp ) ) {
        comp_error( comp, "END expected" );
        return false;
    }
    if ( comp->currtok != TOK_FN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "FN expected" );
        return false;
    }
    /*
        NT_MULTILINEUSERFNBODY  multi-line user function body
            branches:
                - 0 or more branches of statement lines
    */
    if ( !comp_create_node( comp, pnode, NT_MULTILINEUSERFNBODY, UINT8_C(1), UINT8_C(0), 0, stmtlines ) ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_usrfnbody( compiler_t* comp, node_t** pnode ) {
    // usr-fn-body := singleline-usr-fn-body | multiline-usr-fn-body .
    // [ NT_USRFNBODY - not generated ]
    if ( comp_eat_singlelineusrfnbody( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_multilineusrfnbody( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

typedef struct _cgbargs_t {
    compiler_t* comp;
    node_t**    branches;
    size_t      maxbranches;
    size_t      numbranches;
} cgbargs_t;

static bool cgb_worker( void* userdata, node_t* nodepos ) {
    cgbargs_t* args = (cgbargs_t*) userdata;
    if ( args->numbranches >= args->maxbranches ) {
        comp_error( args->comp, "Too many arguments" );
        return false;
    }
    args->branches[ args->numbranches++ ] = nodepos;
    return true;
}

static bool comp_gather_branches( compiler_t* comp, node_t* node, uint8_t listtype, node_t** branches, size_t maxbranches,
    size_t* pnumbranches ) {
    if ( node == NODE_NONE ) {  // no arguments at all
        *pnumbranches = 0U;
        return true;
    }
    if ( node->type == listtype ) {
        cgbargs_t args = { comp, branches, maxbranches, 0 };
        if ( !comp_node_iter_branches( comp, node, &args, cgb_worker ) ) {
            return false;
        }
        *pnumbranches = args.numbranches;
    } else if ( maxbranches >= 1U ) {
        branches[0] = node;
        *pnumbranches = 1U;
    } else {
        comp_error( comp, "Internal error (invalid argument)" );
        return false;
    }
    return true;
}

static bool comp_get_func_params( compiler_t* comp, node_t* paramoffs[MAXPARAM], size_t numparams, usrparam_t params[MAXPARAM] ) {
    // usr-fn-arg := any-base-var-ref [ TOK_LPAREN TOK_RPAREN ] .
    //
    /*
        NT_USRFNARG         user function argument
        data:
            - 1 byte of type indicator
            - n bytes of name (NUL-terminated)
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    for ( size_t i=0; i < numparams && i < MAXPARAM; ++i ) {
        node_t* nodepos = paramoffs[i];
        if ( nodepos->type != NT_USRFNARG ) {
UNEXP:      comp_error( comp, "Internal error (unexpected parameter node)" );
            return false;
        }
        uint16_t datalen = nodepos->datalen;
        if ( datalen < 2U ) {
            goto UNEXP;
        }
        params[i].paramtype = nodepos->data[0];
        params[i].paramname = (char*)( &nodepos->data[1] );
    }
    return true;
}

// an array parameter needs an array to exist while the body is parsed: it is a one element placeholder that becomes the array
// of the argument during a call (an array of that name that exists already is used as it is)
static bool comp_make_param_arrays( compiler_t* comp, const usrparam_t* params, size_t numparams ) {
    for ( size_t i=0; i < numparams; ++i ) {
        if ( !( params[i].paramtype & VARTYPEF_ARRAY ) ) {
            continue;
        }
        uint16_t offs = VAROFFS_NONE;
        if ( vmem_lookup_var( &comp->rt->varmem, params[i].paramtype, params[i].paramname, &offs ) && offs != VAROFFS_NONE ) {
            continue;
        }
        uint16_t dims[1] = { 1 };
        if ( !vmem_create_var( &comp->rt->varmem, params[i].paramtype, params[i].paramname, UINT8_C(1), dims, UINT8_C(0), 0, &offs ) ||
             offs == VAROFFS_NONE ) {
            out_of_memory( comp );
            return false;
        }
    }
    return true;
}

bool comp_eat_usrfndecl( compiler_t* comp, node_t** pnode ) {
    // usr-fn-decl := any-usr-fn-name [ TOK_LPAREN [ usr-fn-arg-list ] TOK_RPAREN ] usr-fn-body .
    node_t* fnname = NODE_NONE;
    if ( !comp_eat_anyusrfnname( comp, &fnname ) || fnname == NODE_NONE ) {
        return false;
    }
    /*
        NT_NUMUSRFNNAME     numeric user function name
        NT_STRUSRFNNAME     string  user function name
            data:
                - 1 byte of type indicator
                - n bytes of name
    */
    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    // get name
    if ( fnname->type != NT_NUMUSRFNNAME && fnname->type != NT_STRUSRFNNAME ) {
UNEXP:  comp_error( comp, "Internal error (unexpected name node)" );
        return false;
    }
    uint16_t datalen = fnname->datalen;
    if ( datalen < 2U ) {
        goto UNEXP;
    }
    const uint8_t* datap = fnname->data;
    uint8_t functype = ( datap[0] & VARTYPEM_BASE ) | VARTYPEF_FUNC;

    // get arguments
    node_t* fnarglist = NODE_NONE;
    node_t* paramoffs[MAXPARAM];
    if ( comp->currtok == TOK_LPAREN ) {
        if ( !comp_fetchtok( comp ) ) {
            comp_error( comp, "Function argument list expected" );
            return false;
        }
        comp_eat_usrfnarglist( comp, &fnarglist );
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
    }
    usrparam_t params[MAXPARAM];
    size_t numparams = 0U;
    if ( !comp_gather_branches( comp, fnarglist, NT_USERFNARGLIST, paramoffs, MAXPARAM, &numparams ) ) {
        return false;
    }
    if ( numparams ) {
        if ( !comp_get_func_params( comp, paramoffs, numparams, params ) ) {
            return false;
        }
    }
    if ( !comp_make_param_arrays( comp, params, numparams ) ) {
        return false;
    }
    node_t* fnbody = NODE_NONE;
    node_t* outerfn = comp->curfn;
    comp->curfn = fnname;       // the body may assign the result of a multi-line function
    bool bodyok = comp_eat_usrfnbody( comp, &fnbody ) && fnbody != NODE_NONE;
    comp->curfn = outerfn;
    if ( !bodyok ) {
        comp_error( comp, "User function body expected" );
        return false;
    }

    // create variable
    uint16_t varoffs = VAROFFS_NONE;
    // (the name is made only now, since parsing the body uses the name buffer)
    if ( !vmem_create_var( &comp->rt->varmem, functype, comp_node_name( comp, fnname, 1U ), UINT8_C(0), 0, (uint8_t) numparams, params, &varoffs ) ||
        varoffs == VAROFFS_NONE ) {
        out_of_memory( comp );
        return false;
    }

    // create node
    /*
        NT_USRFNDECL
            data:
                - 1 byte of function type
                - 2 bytes of variable offset
            branches:
                - 1 branch of expression or statement list
    */

    uint8_t data[3];
    data[0] = functype;
    data[1] = (uint8_t)( varoffs >> UINT8_C(8) );
    data[2] = (uint8_t)  varoffs;

    if ( !comp_create_node( comp, pnode, NT_USRFNDECL, UINT8_C(1), UINT16_C(3), data, fnbody ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

// call-arg := empty-array-ref | expr .     (the array form passes an array to an array parameter: A())
static bool comp_at_emptyarray( compiler_t* comp ) {
    uint8_t t = comp->currtok;
    if ( t != TOK_NUMIDENT && t != TOK_INTIDENT && t != TOK_STRIDENT ) {
        return false;
    }
    comp_push_context( comp );
    bool r = comp_fetchtok( comp ) && comp->currtok == TOK_LPAREN && comp_fetchtok( comp ) && comp->currtok == TOK_RPAREN;
    comp_pop_context( comp );
    return r;
}

static bool comp_eat_callarg( compiler_t* comp, node_t** pnode ) {
    if ( comp_at_emptyarray( comp ) ) {
        return comp_eat_emptyarrayref( comp, pnode );
    }
    return comp_eat_expr( comp, pnode );
}

bool comp_eat_callargs( compiler_t* comp, node_t** pnode ) {
    // call-args := call-arg { TOK_COMMA call-arg } .
    return comp_eat_list( comp, pnode, NT_EXPRLIST, comp_eat_callarg, TOK_COMMA, "Expression expected" );
}

static bool comp_eat_usrfncall( compiler_t* comp, node_t** pnode, uint8_t nodetype,
    uint8_t nametype, bool (*eater_func)( compiler_t*, node_t** ) ) {
    // num-usr-fn-call := num-usr-fn-name [ TOK_LPAREN [ expr-list ] TOK_RPAREN ] .
    // str-usr-fn-call := str-usr-fn-name [ TOK_LPAREN [ expr-list ] TOK_RPAREN ] .
    node_t* fnname = NODE_NONE;
    if ( !eater_func( comp, &fnname ) || fnname == NODE_NONE ) {
        return false;
    }
    node_t* exprlist = NODE_NONE;
    if ( comp->currtok == TOK_LPAREN && comp_fetchtok( comp ) ) {
        comp_eat_callargs( comp, &exprlist );
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
        }
    }

    //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
    uint8_t nametype2 = fnname->type;
    if ( nametype2 != nametype ) {
UNEXP:  comp_error( comp, "Internal error (unexpected name type)" );
        return false;
    }
    uint16_t datalen  = fnname->datalen;
    const uint8_t* datap = fnname->data;
    if ( datalen < 2U ) {
        goto UNEXP;
    }
    // data is type + name
    uint8_t functype = ( datap[0] & VARTYPEM_BASE ) | VARTYPEF_FUNC;
    const char* name = comp_node_name( comp, fnname, 1U );

    // lookup variable
    uint16_t varoffs = VAROFFS_NONE;
    if ( !vmem_lookup_var( &comp->rt->varmem, functype, name, &varoffs ) || varoffs == VAROFFS_NONE ) {
UNDEF:  comp_error( comp, "Undefined function" );
        return false;
    }

    uint8_t ftype = 0, numargs = 0; uint32_t codeoffs = CODEOFFS_NONE;
    if ( !vmem_get_func_info( &comp->rt->varmem, varoffs, &ftype, &numargs, &codeoffs ) ) {
        goto UNDEF;
    }

    // check argument count
    if ( numargs == UINT8_C(0) && exprlist == NODE_NONE ) {
        // OK, no arguments
    } else if ( numargs == UINT8_C(0) || exprlist == NODE_NONE ) {
MISM:   comp_error( comp, "Argument count mismatch" );
        return false;
    } else {
        //  <nodetype.8> <numbranches.8> <datalen.16> <firstbranch.16> <lastbranch.16> <data...>
        if ( exprlist->type == NT_EXPRLIST ) {
            // several branches
            size_t numbranches = exprlist->numbranches;
            if ( numbranches != numargs ) {
                goto MISM;
            }
        } else {
            // 1 branch
            if ( numargs != 1U ) {
                goto MISM;
            }
        }
    }

    // not checking argument types at this point (TODO: Fix?)

    // we're all good: output node

    /*
        NT_NUMUSRFNCALL     numeric user function call
        NT_STRUSRFNCALL     string user function call
            data:
                - 1 byte of function type
                - 2 bytes of variable offset
            branches:
                - argument expression list (can be empty)
    */
    uint8_t data[3];
    data[0] = functype;
    data[1] = (uint8_t)( varoffs >> UINT8_C(8) );
    data[2] = (uint8_t)  varoffs;

    if ( !comp_create_node( comp, pnode, nodetype, UINT8_C(1), UINT16_C(3), data, exprlist ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_numusrfncall( compiler_t* comp, node_t** pnode ) {
    // num-usr-fn-call := num-usr-fn-name TOK_LPAREN expr-list TOK_RPAREN .
    return comp_eat_usrfncall( comp, pnode, NT_NUMUSRFNCALL, NT_NUMUSRFNNAME, comp_eat_numusrfnname );
}

bool comp_eat_strusrfncall( compiler_t* comp, node_t** pnode ) {
    // str-usr-fn-call := str-usr-fn-name TOK_LPAREN expr-list TOK_RPAREN .
    return comp_eat_usrfncall( comp, pnode, NT_STRUSRFNCALL, NT_STRUSRFNNAME, comp_eat_strusrfnname );
}

bool comp_eat_sysnumfn1argcall( compiler_t* comp, node_t** pnode ) {
    /*
        sys-num-fn-1-arg-call := ( TOK_ASC | TOK_VAL | TOK_LEN | TOK_CVI | TOK_CVL | TOK_CVS | TOK_CVD | TOK_KEY ) TOK_LPAREN str-expr TOK_RPAREN |
                                 ( TOK_FRE | TOK_PLAYING | TOK_REMAIN | TOK_EOF | TOK_LOF | TOK_LOC ) TOK_LPAREN num-expr TOK_RPAREN .
        NT_SYSNUMFUNCARGCALL    numeric system function call with arguments
            data:
                - 1 byte of function token (like TOK_VAL)
            branches:
                - 1 or more branches of expression list (depending on function)
    */
    uint8_t tok = comp->currtok;
    if ( tok == TOK_PEEK ) {
        // TOK_PEEK TOK_LPAREN num-expr [ TOK_COMMA num-expr ] TOK_RPAREN      (PEEK(addr [, size]), size 1 by default)
        comp_push_context( comp );
        if ( !comp_fetchtok( comp ) || comp->currtok == TOK_STRING ) {
            comp_pop_context( comp );       // PEEK$ is a string function: back to the word
            return false;
        }
        comp_commit_context( comp );
        if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Opening parenthesis '(' expected" );
            return false;
        }
        node_t* addr = NODE_NONE, *size = NODE_NONE;
        if ( !comp_eat_numexpr( comp, &addr ) || addr == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
        if ( comp->currtok == TOK_COMMA && comp_fetchtok( comp ) ) {
            if ( !comp_eat_numexpr( comp, &size ) || size == NODE_NONE ) {
                comp_error( comp, "Numeric expression expected" );
                return false;
            }
        } else {
            uint8_t one[8];
            comp_set_numlit( one, 1.0 );
            if ( !comp_create_node( comp, &size, NT_NUMLIT, UINT8_C(0), UINT16_C(8), one ) || size == NODE_NONE ) {
                out_of_memory( comp );
                return false;
            }
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        if ( !comp_create_node( comp, pnode, NT_SYSNUMFUNCARGCALL, UINT8_C(2), UINT16_C(1), &tok, addr, size ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( tok == TOK_ASC || tok == TOK_VAL || tok == TOK_LEN || tok == TOK_CVI || tok == TOK_CVL || tok == TOK_CVS || tok == TOK_CVD || tok == TOK_KEY ) {
        if ( tok == TOK_KEY ) {                 // KEY( ... ) is the number function, KEY$( ... ) the string function: look at what follows the word
            comp_push_context( comp );
            if ( !comp_fetchtok( comp ) || comp->currtok == TOK_STRING ) {
                comp_pop_context( comp );
                return false;
            }
            comp_commit_context( comp );
        } else if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
OPEN:       comp_error( comp, "Opening parenthesis '(' expected" );
            return false;
        }
        node_t* arg1 = NODE_NONE;
        if ( !comp_eat_strexpr( comp, &arg1 ) || arg1 == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
CLOSE:      comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        if ( !comp_create_node( comp, pnode, NT_SYSNUMFUNCARGCALL, UINT8_C(1), UINT16_C(1), &tok, arg1 ) ||
            *pnode == NODE_NONE ) {
OOM:        out_of_memory( comp );
            return false;
        }
        return true;
    } else if ( tok == TOK_FRE || tok == TOK_PLAYING || tok == TOK_REMAIN || tok == TOK_EOF || tok == TOK_LOF || tok == TOK_LOC ||
                tok == TOK_INT || tok == TOK_FIX || tok == TOK_ABS || tok == TOK_SGN || tok == TOK_SQR || tok == TOK_SIN || tok == TOK_COS ||
                tok == TOK_TAN || tok == TOK_ATN || tok == TOK_EXP || tok == TOK_LOG || tok == TOK_RND || tok == TOK_FLOOR || tok == TOK_CEIL ||
                tok == TOK_LOG2 || tok == TOK_LOG10 ) {
        bool fetched = false;
        if ( tok == TOK_RND ) {
            // RND, RND(x): without an argument it is RND(1)
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
            if ( comp->currtok != TOK_LPAREN ) {
                uint8_t one[8];
                comp_set_numlit( one, 1.0 );
                node_t* lit = NODE_NONE;
                if ( !comp_create_node( comp, &lit, NT_NUMLIT, UINT8_C(0), UINT16_C(8), one ) || lit == NODE_NONE ||
                     !comp_create_node( comp, pnode, NT_SYSNUMFUNCARGCALL, UINT8_C(1), UINT16_C(1), &tok, lit ) || *pnode == NODE_NONE ) {
                    goto OOM;
                }
                return true;
            }
            fetched = true;
        }
        if ( !fetched && !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
            goto OPEN;
        }
        node_t* arg1 = NODE_NONE;
        if ( !comp_eat_numexpr( comp, &arg1 ) || arg1 == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            goto CLOSE;
        }
        if ( !comp_create_node( comp, pnode, NT_SYSNUMFUNCARGCALL, UINT8_C(1), UINT16_C(1), &tok, arg1 ) ||
            *pnode == NODE_NONE ) {
            goto OOM;
        }
        return true;
    } else {
        return false;
    }
}

bool comp_eat_sysstrfn2argcall( compiler_t* comp, node_t** pnode ) {
    /*
        sys-str-fn-2-arg-call := ( TOK_BIN | TOK_QUA | TOK_OCT | TOK_DEC | TOK_HEX ) TOK_STRING TOK_LPAREN num-expr
                                    [ TOK_COMMA num-expr ] TOK_RPAREN |
                                 ( TOK_STR | TOK_CHR | TOK_MKI | TOK_MKL | TOK_MKS | TOK_MKD ) TOK_STRING TOK_LPAREN num-expr TOK_RPAREN |
                                 ( TOK_LEFT | TOK_RIGHT ) TOK_STRING TOK_LPAREN str-expr TOK_COMMA num-expr TOK_RPAREN |
                                 TOK_MID TOK_STRING TOK_LPAREN str-expr TOK_COMMA num-expr [ TOK_COMMA num-expr ] TOK_RPAREN .

        NT_SYSSTRFUNCARGCALL    string system function call with arguments
            data:
                - 1 byte of function token (like TOK_VAL)
            branches:
                - 1 or more branches of expression list (depending on function)
    */
    uint8_t tok = comp->currtok;
    if ( tok == TOK_BIN || tok == TOK_QUA || tok == TOK_OCT || tok == TOK_DEC || tok == TOK_HEX || tok == TOK_PEEK ) {
        // ( TOK_PEEK ( addr, length: both needed ) | TOK_BIN | TOK_QUA | TOK_OCT | TOK_DEC | TOK_HEX ) TOK_STRING TOK_LPAREN num-expr [ TOK_COMMA num-expr ] TOK_RPAREN
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( comp->currtok != TOK_STRING || !comp_fetchtok( comp ) ) {
STRSIG:     comp_error( comp, "String sigil '$' expected" );
            return false;
        }
        if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
OPEN:       comp_error( comp, "Opening parenthesis '(' expected" );
            return false;
        }
        node_t* arg1 = NODE_NONE, *arg2 = NODE_NONE;
        if ( !comp_eat_numexpr( comp, &arg1 ) || arg1 == NODE_NONE ) {
NUMEX:      comp_error( comp, "Numeric expression expected" );
            return false;
        }
        if ( comp->currtok == TOK_COMMA && comp_fetchtok( comp ) ) {
            if ( !comp_eat_numexpr( comp, &arg2 ) || arg2 == NODE_NONE ) {
                goto NUMEX;
            }
        } else {
            union {
                uint64_t    ui64;
                double      dbl;
            } u;
            u.dbl = -1.0;
            uint8_t data[8];
            data[0] = (uint8_t)( u.ui64 >> UINT8_C(56) );
            data[1] = (uint8_t)( u.ui64 >> UINT8_C(48) );
            data[2] = (uint8_t)( u.ui64 >> UINT8_C(40) );
            data[3] = (uint8_t)( u.ui64 >> UINT8_C(32) );
            data[4] = (uint8_t)( u.ui64 >> UINT8_C(24) );
            data[5] = (uint8_t)( u.ui64 >> UINT8_C(16) );
            data[6] = (uint8_t)( u.ui64 >> UINT8_C( 8) );
            data[7] = (uint8_t)( u.ui64                );
            if ( !comp_create_node( comp, &arg2, NT_NUMLIT, UINT8_C(0), UINT16_C(8), data ) || arg2 == NODE_NONE ) {
                goto OOM;
            }
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
CLOSE:      comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        if ( !comp_create_node( comp, pnode, NT_SYSSTRFUNCARGCALL, UINT8_C(2), UINT16_C(1), &tok, arg1, arg2 ) ||
            *pnode == NODE_NONE ) {
OOM:        out_of_memory( comp );
            return false;
        }
        return true;
    } else if ( tok == TOK_STR || tok == TOK_CHR || tok == TOK_MKI || tok == TOK_MKL || tok == TOK_MKS || tok == TOK_MKD || tok == TOK_ARG || tok == TOK_INSTRUMENT ) {
        // ( TOK_INSTRUMENT | TOK_ARG | TOK_STR | TOK_CHR | TOK_MKI | TOK_MKL | TOK_MKS | TOK_MKD ) TOK_STRING TOK_LPAREN num-expr TOK_RPAREN
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( comp->currtok != TOK_STRING || !comp_fetchtok( comp ) ) {
            goto STRSIG;
        }
        if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
            goto OPEN;
        }
        node_t* arg1 = NODE_NONE;
        if ( !comp_eat_numexpr( comp, &arg1 ) || arg1 == NODE_NONE ) {
            goto NUMEX;
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            goto CLOSE;
        }
        if ( !comp_create_node( comp, pnode, NT_SYSSTRFUNCARGCALL, UINT8_C(1), UINT16_C(1), &tok, arg1 ) ||
            *pnode == NODE_NONE ) {
            goto OOM;
        }
        return true;
    } else if ( tok == TOK_ENV || tok == TOK_KEY ) {
        // ( TOK_ENV | TOK_KEY ) TOK_STRING TOK_LPAREN str-expr TOK_RPAREN .      (ENV$(name$): an environment variable; KEY$("EVENT"): the next key event)
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( comp->currtok != TOK_STRING || !comp_fetchtok( comp ) ) {
            goto STRSIG;
        }
        if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
            goto OPEN;
        }
        node_t* arg1 = NODE_NONE;
        if ( !comp_eat_strexpr( comp, &arg1 ) || arg1 == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            goto CLOSE;
        }
        if ( !comp_create_node( comp, pnode, NT_SYSSTRFUNCARGCALL, UINT8_C(1), UINT16_C(1), &tok, arg1 ) ||
            *pnode == NODE_NONE ) {
            goto OOM;
        }
        return true;
    } else if ( tok == TOK_INPUT ) {
        // TOK_INPUT TOK_STRING TOK_LPAREN num-expr [ TOK_COMMA chan-spec ] TOK_RPAREN .      (INPUT$(count [, #n]))
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( comp->currtok != TOK_STRING || !comp_fetchtok( comp ) ) {
            goto STRSIG;
        }
        if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
            goto OPEN;
        }
        node_t* arg1 = NODE_NONE, *arg2 = NODE_NONE;
        if ( !comp_eat_numexpr( comp, &arg1 ) || arg1 == NODE_NONE ) {
            goto NUMEX;
        }
        if ( comp->currtok == TOK_COMMA && comp_fetchtok( comp ) ) {
            if ( comp->currtok != TOK_LATTICE || !comp_fetchtok( comp ) ) {
                comp_error( comp, "Channel '#n' expected" );
                return false;
            }
            if ( !comp_eat_numexpr( comp, &arg2 ) || arg2 == NODE_NONE ) {
                goto NUMEX;
            }
        } else {
            uint8_t zero[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
            if ( !comp_create_node( comp, &arg2, NT_NUMLIT, UINT8_C(0), UINT16_C(8), zero ) || arg2 == NODE_NONE ) {
                goto OOM;
            }
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            goto CLOSE;
        }
        if ( !comp_create_node( comp, pnode, NT_SYSSTRFUNCARGCALL, UINT8_C(2), UINT16_C(1), &tok, arg1, arg2 ) ||
            *pnode == NODE_NONE ) {
            goto OOM;
        }
        return true;
    } else if ( tok == TOK_LEFT || tok == TOK_RIGHT ) {
        // ( TOK_LEFT | TOK_RIGHT ) TOK_STRING TOK_LPAREN str-expr TOK_COMMA num-expr TOK_RPAREN |
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( comp->currtok != TOK_STRING || !comp_fetchtok( comp ) ) {
            goto STRSIG;
        }
        if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
            goto OPEN;
        }
        node_t* arg1 = NODE_NONE, *arg2 = NODE_NONE;
        if ( !comp_eat_strexpr( comp, &arg1 ) || arg1 == NODE_NONE ) {
STREX:      comp_error( comp, "String expression expected" );
            return false;
        }
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
COMMA:      comp_error( comp, "Comma ',' expected" );
            return false;
        }
        if ( !comp_eat_numexpr( comp, &arg2 ) || arg2 == NODE_NONE ) {
            goto NUMEX;
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            goto CLOSE;
        }
        if ( !comp_create_node( comp, pnode, NT_SYSSTRFUNCARGCALL, UINT8_C(2), UINT16_C(1), &tok, arg1, arg2 ) ||
            *pnode == NODE_NONE ) {
            goto OOM;
        }
        return true;
    } else if ( tok == TOK_MID ) {
        // TOK_MID TOK_STRING TOK_LPAREN str-expr TOK_COMMA num-expr [ TOK_COMMA num-expr ] TOK_RPAREN .
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( comp->currtok != TOK_STRING || !comp_fetchtok( comp ) ) {
            goto STRSIG;
        }
        if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
            goto OPEN;
        }
        node_t* arg1 = NODE_NONE, *arg2 = NODE_NONE, *arg3 = NODE_NONE;
        if ( !comp_eat_strexpr( comp, &arg1 ) || arg1 == NODE_NONE ) {
            goto STREX;
        }
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            goto COMMA;
        }
        if ( !comp_eat_numexpr( comp, &arg2 ) || arg2 == NODE_NONE ) {
            goto NUMEX;
        }
        if ( comp->currtok == TOK_COMMA && comp_fetchtok( comp ) ) {
            if ( !comp_eat_numexpr( comp, &arg3 ) || arg3 == NODE_NONE ) {
                goto NUMEX;
            }
        } else {
            union {
                uint64_t    ui64;
                double      dbl;
            } u;
            u.dbl = -1.0;
            uint8_t data[8];
            data[0] = (uint8_t)( u.ui64 >> UINT8_C(56) );
            data[1] = (uint8_t)( u.ui64 >> UINT8_C(48) );
            data[2] = (uint8_t)( u.ui64 >> UINT8_C(40) );
            data[3] = (uint8_t)( u.ui64 >> UINT8_C(32) );
            data[4] = (uint8_t)( u.ui64 >> UINT8_C(24) );
            data[5] = (uint8_t)( u.ui64 >> UINT8_C(16) );
            data[6] = (uint8_t)( u.ui64 >> UINT8_C( 8) );
            data[7] = (uint8_t)( u.ui64                );
            if ( !comp_create_node( comp, &arg3, NT_NUMLIT, UINT8_C(0), UINT16_C(8), data ) || arg3 == NODE_NONE ) {
                goto OOM;
            }
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            goto CLOSE;
        }
        if ( !comp_create_node( comp, pnode, NT_SYSSTRFUNCARGCALL, UINT8_C(3), UINT16_C(1), &tok, arg1, arg2,
            arg3 ) || *pnode == NODE_NONE ) {
            goto OOM;
        }
        return true;
    }
    return false;
}

// -- extension words (TOK_XFUNC) -------------------------------------------

static bool comp_eat_xfunccall( compiler_t* comp, node_t** pnode, bool wantstr ) {
    /*
        xfunc-call := TOK_XFUNC(SPACE) TOK_STRING TOK_LPAREN num-expr TOK_RPAREN |
                      TOK_XFUNC(STRING) TOK_STRING TOK_LPAREN num-expr TOK_COMMA expr TOK_RPAREN |
                      ( TOK_XFUNC(MIN) | TOK_XFUNC(MAX) | TOK_XFUNC(ATAN2) ) TOK_LPAREN num-expr TOK_COMMA num-expr TOK_RPAREN |
                      TOK_XFUNC(ROUND) TOK_LPAREN num-expr [ TOK_COMMA num-expr ] TOK_RPAREN |
                      ( TOK_XFUNC(ASN) | ... | TOK_XFUNC(CDBL) ) TOK_LPAREN num-expr TOK_RPAREN .

        NT_SYSNUMFUNCARGCALL / NT_SYSSTRFUNCARGCALL with the data TOK_XFUNC, the XF_* id and, for STRING$, 1 when the second
        argument is a string (0 = a character code).
    */
    if ( comp->currtok != TOK_XFUNC ) {
        return false;
    }
    uint8_t xid = comp->currext;
    bool isstr = xid == XF_SPACE || xid == XF_STRING || xid == XF_FORMAT || xid == XF_CLIPBOARD || xid == XF_REGROUP || xid == XF_REREPLACE || xid == XF_READFILE || xid == XF_UNESCAPE ||
                 xid == XF_UPPER || xid == XF_LOWER || xid == XF_TRIM || xid == XF_LTRIM || xid == XF_RTRIM || xid == XF_REPLACE || xid == XF_SEGMENT;
    if ( xid == XF_AT || xid == XF_HTAB || xid == XF_VTAB || xid == XF_SCREENSHOT || xid == XF_JSON || xid == XF_TIMER ||
         xid == XF_ASSERT || xid == XF_SORT || xid == XF_REDIM || xid == XF_OPTION || xid == XF_WRITEFILE || xid == XF_SHELLSTATUS || xid == XF_REGROUPS || xid == XF_BEGIN || xid == XF_CAPTURE || xid == XF_AUDIO || xid == XF_VIDEO ) {
        return false;                       // statements (AT inside a PRINT list), not functions
    }
    if ( xid == XF_EVAL ) {
        // EVAL ( str-expr ) | EVAL TOK_INTEGER ( str-expr ) | EVAL TOK_STRING ( str-expr )      the number, the integer, the string value of the expression in the string
        // NT_SYSNUMFUNCARGCALL / NT_SYSSTRFUNCARGCALL with the data TOK_XFUNC, XF_EVAL and the kind (0 number, 1 integer, 2 string)
        comp_push_context( comp );
        if ( !comp_fetchtok( comp ) ) {
            comp_pop_context( comp );
            return false;
        }
        uint8_t kind = comp->currtok == TOK_STRING ? UINT8_C(2) : comp->currtok == TOK_INTEGER ? UINT8_C(1) : UINT8_C(0);
        if ( ( kind == UINT8_C(2) ) != wantstr ) {
            comp_pop_context( comp );
            return false;
        }
        comp_commit_context( comp );
        if ( kind != UINT8_C(0) && !comp_fetchtok( comp ) ) {
            comp_error( comp, "Opening parenthesis '(' expected" );
            return false;
        }
        if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Opening parenthesis '(' expected" );
            return false;
        }
        node_t* earg = NODE_NONE;
        if ( !comp_eat_strexpr( comp, &earg ) || earg == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        uint8_t edata[3] = { TOK_XFUNC, xid, kind };
        if ( !comp_create_node( comp, pnode, kind == UINT8_C(2) ? NT_SYSSTRFUNCARGCALL : NT_SYSNUMFUNCARGCALL, UINT8_C(1), UINT16_C(3), edata, earg ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( xid == XF_JOY ) {
        // JOY( ... ) is the number function, JOY$( ... ) the string function (the pad's name): look at what follows the word
        comp_push_context( comp );
        if ( !comp_fetchtok( comp ) ) {
            comp_pop_context( comp );
            return false;
        }
        isstr = comp->currtok == TOK_STRING;
        if ( isstr != wantstr ) {
            comp_pop_context( comp );
            return false;
        }
        comp_commit_context( comp );
        if ( isstr && !comp_fetchtok( comp ) ) {
            comp_error( comp, "Opening parenthesis '(' expected" );
            return false;
        }
    } else {
        if ( isstr != wantstr ) {
            return false;
        }
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( isstr ) {
            if ( comp->currtok != TOK_STRING || !comp_fetchtok( comp ) ) {
                comp_error( comp, "String sigil '$' expected" );
                return false;
            }
        }
    }
    if ( xid == XF_CLIPBOARD ) {                // CLIPBOARD$ has no argument
        uint8_t cdata[2] = { TOK_XFUNC, xid };
        if ( !comp_create_node( comp, pnode, NT_SYSSTRFUNCARGCALL, UINT8_C(0), UINT16_C(2), cdata ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Opening parenthesis '(' expected" );
        return false;
    }
    node_t* arg1 = NODE_NONE, *arg2 = NODE_NONE;
    if ( xid == XF_EXISTS ) {
        // EXISTS ( str-expr )
        if ( !comp_eat_strexpr( comp, &arg1 ) || arg1 == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        uint8_t edata[2] = { TOK_XFUNC, xid };
        if ( !comp_create_node( comp, pnode, NT_SYSNUMFUNCARGCALL, UINT8_C(1), UINT16_C(2), edata, arg1 ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( xid == XF_INSTR ) {
        // INSTR ( [ num-expr TOK_COMMA ] str-expr TOK_COMMA str-expr )     the start position (1 by default), the string to search in and the string to look for
        node_t* arg3 = NODE_NONE;
        if ( !comp_eat_expr( comp, &arg1 ) || arg1 == NODE_NONE ) {
            comp_error( comp, "Expression expected" );
            return false;
        }
        bool withstart = arg1->type != NT_STREXPR;
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Comma ',' expected" );
            return false;
        }
        if ( !comp_eat_strexpr( comp, &arg2 ) || arg2 == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
        if ( withstart ) {
            if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
                comp_error( comp, "Comma ',' expected" );
                return false;
            }
            if ( !comp_eat_strexpr( comp, &arg3 ) || arg3 == NODE_NONE ) {
                comp_error( comp, "String expression expected" );
                return false;
            }
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        uint8_t idata[3] = { TOK_XFUNC, xid, (uint8_t)( withstart ? 1 : 0 ) };
        bool iok = withstart ? comp_create_node( comp, pnode, NT_SYSNUMFUNCARGCALL, UINT8_C(3), UINT16_C(3), idata, arg1, arg2, arg3 ) :
                               comp_create_node( comp, pnode, NT_SYSNUMFUNCARGCALL, UINT8_C(2), UINT16_C(3), idata, arg1, arg2 );
        if ( !iok || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( xid == XF_UBOUND || xid == XF_LBOUND ) {
        // UBOUND ( empty-array-ref [ , num-expr ] ), LBOUND the same
        node_t* aref = NODE_NONE; node_t* dim = NODE_NONE;
        if ( !comp_eat_emptyarrayref( comp, &aref ) || aref == NODE_NONE ) {
            comp_error( comp, "Array reference expected" );
            return false;
        }
        if ( comp->currtok == TOK_COMMA ) {
            if ( !comp_fetchtok( comp ) || !comp_eat_numexpr( comp, &dim ) || dim == NODE_NONE ) {
                comp_error( comp, "Numeric expression expected" );
                return false;
            }
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        uint8_t udata[2] = { TOK_XFUNC, xid };
        if ( !( dim != NODE_NONE ? comp_create_node( comp, pnode, NT_SYSNUMFUNCARGCALL, UINT8_C(2), UINT16_C(2), udata, aref, dim ) :
                comp_create_node( comp, pnode, NT_SYSNUMFUNCARGCALL, UINT8_C(1), UINT16_C(2), udata, aref ) ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( xid == XF_REMATCH || xid == XF_REREPLACE || ( xid >= XF_UPPER && xid <= XF_SEGMENTS ) || xid == XF_READFILE || xid == XF_UNESCAPE ) {
        // REMATCH ( str-expr , str-expr [ , num-expr [ , str-expr ] ] )     the subject, the pattern, the start position, the flags
        // REREPLACE$ ( str-expr , str-expr , str-expr [ , str-expr ] )     the subject, the pattern, the replacement, the flags
        node_t* kids[4] = { NODE_NONE, NODE_NONE, NODE_NONE, NODE_NONE };
        // the argument counts and which argument is a number ('N') or a string ('S'), per word
        int minargs = 3, maxargs = 4, n = 0;
        const char* kinds = "SSSS";
        switch ( xid ) {
            case XF_REMATCH:  minargs = 2; kinds = "SSNS"; break;
            case XF_UPPER: case XF_LOWER: case XF_TRIM: case XF_LTRIM: case XF_RTRIM: case XF_READFILE: case XF_UNESCAPE: minargs = maxargs = 1; break;
            case XF_REPLACE:  kinds = "SSSN"; break;
            case XF_SEGMENT:    minargs = maxargs = 3; kinds = "SNS"; break;
            case XF_SEGMENTS:   minargs = maxargs = 2; break;
            default: break;
        }
        for ( ;; ) {
            bool numarg = kinds[n] == 'N';
            bool eok = numarg ? comp_eat_numexpr( comp, &kids[n] ) : comp_eat_strexpr( comp, &kids[n] );
            if ( !eok || kids[n] == NODE_NONE ) {
                comp_error( comp, numarg ? "Numeric expression expected" : "String expression expected" );
                return false;
            }
            ++n;
            if ( n >= maxargs || comp->currtok != TOK_COMMA ) {
                break;
            }
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
        }
        if ( comp->currtok == TOK_COMMA && n >= maxargs ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        if ( n < minargs ) {
            comp_error( comp, "Comma ',' expected" );
            return false;
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        uint8_t rdata[3] = { TOK_XFUNC, xid, (uint8_t) n };
        bool strres = xid == XF_REREPLACE || xid == XF_READFILE || xid == XF_UNESCAPE || ( xid >= XF_UPPER && xid <= XF_SEGMENT );
        uint8_t rtype = strres ? NT_SYSSTRFUNCARGCALL : NT_SYSNUMFUNCARGCALL;
        bool rok = n == 1 ? comp_create_node( comp, pnode, rtype, UINT8_C(1), UINT16_C(3), rdata, kids[0] ) :
                   n == 2 ? comp_create_node( comp, pnode, rtype, UINT8_C(2), UINT16_C(3), rdata, kids[0], kids[1] ) :
                   n == 3 ? comp_create_node( comp, pnode, rtype, UINT8_C(3), UINT16_C(3), rdata, kids[0], kids[1], kids[2] ) :
                            comp_create_node( comp, pnode, rtype, UINT8_C(4), UINT16_C(3), rdata, kids[0], kids[1], kids[2], kids[3] );
        if ( !rok || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( xid == XF_JOY ) {
        // JOY ( str-expr [ TOK_COMMA num-expr ] ) and JOY TOK_STRING ( str-expr [ TOK_COMMA num-expr ] )     the name of the value, the player (1 by default)
        if ( !comp_eat_strexpr( comp, &arg1 ) || arg1 == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
        if ( comp->currtok == TOK_COMMA && comp_fetchtok( comp ) ) {
            if ( !comp_eat_numexpr( comp, &arg2 ) || arg2 == NODE_NONE ) {
                comp_error( comp, "Numeric expression expected" );
                return false;
            }
        } else {
            uint8_t one[8];
            comp_set_numlit( one, 1.0 );
            if ( !comp_create_node( comp, &arg2, NT_NUMLIT, UINT8_C(0), UINT16_C(8), one ) || arg2 == NODE_NONE ) {
                out_of_memory( comp );
                return false;
            }
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        uint8_t jdata[2] = { TOK_XFUNC, xid };
        if ( !comp_create_node( comp, pnode, wantstr ? NT_SYSSTRFUNCARGCALL : NT_SYSNUMFUNCARGCALL, UINT8_C(2), UINT16_C(2), jdata, arg1, arg2 ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( xid == XF_FORMAT ) {
        // FORMAT$ ( expr , str-expr )     a number or a string, and the format
        if ( !comp_eat_expr( comp, &arg1 ) || arg1 == NODE_NONE ) {
            comp_error( comp, "Expression expected" );
            return false;
        }
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Comma ',' expected" );
            return false;
        }
        if ( !comp_eat_strexpr( comp, &arg2 ) || arg2 == NODE_NONE ) {
            comp_error( comp, "Format string expected" );
            return false;
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        uint8_t fdata[3] = { TOK_XFUNC, xid, (uint8_t)( arg1->type == NT_STREXPR ? 1 : 0 ) };
        if ( !comp_create_node( comp, pnode, NT_SYSSTRFUNCARGCALL, UINT8_C(2), UINT16_C(3), fdata, arg1, arg2 ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( !comp_eat_numexpr( comp, &arg1 ) || arg1 == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    uint8_t data[3] = { TOK_XFUNC, xid, 0 };
    uint16_t datalen = 2;
    bool unary = xid >= XF_ASN && xid <= XF_ATANH;
    unary = unary || xid == XF_CINT || xid == XF_CDBL || xid == XF_REGROUP;
    if ( xid == XF_ROUND && comp->currtok != TOK_COMMA ) {
        // ROUND(x) is ROUND(x,0)
        uint8_t zero[8];
        comp_set_numlit( zero, 0.0 );
        if ( !comp_create_node( comp, &arg2, NT_NUMLIT, UINT8_C(0), UINT16_C(8), zero ) || arg2 == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
    } else if ( xid != XF_SPACE && !unary ) {
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Comma ',' expected" );
            return false;
        }
        if ( xid == XF_STRING ) {
            if ( !comp_eat_expr( comp, &arg2 ) || arg2 == NODE_NONE ) {
                comp_error( comp, "Expression expected" );
                return false;
            }
            data[2] = arg2->type == NT_STREXPR ? 1 : 0;
            datalen = 3;
        } else if ( !comp_eat_numexpr( comp, &arg2 ) || arg2 == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
    }
    if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Closing parenthesis ')' expected" );
        return false;
    }
    uint8_t type = wantstr ? NT_SYSSTRFUNCARGCALL : NT_SYSNUMFUNCARGCALL;
    bool ok = arg2 == NODE_NONE ? comp_create_node( comp, pnode, type, UINT8_C(1), datalen, data, arg1 ) :
                                  comp_create_node( comp, pnode, type, UINT8_C(2), datalen, data, arg1, arg2 );
    if ( !ok || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_sysnumfuncargcall( compiler_t* comp, node_t** pnode ) {
    // sys-num-fn-arg-call := sys-num-fn-1-arg-call | xfunc-call .
    if ( comp->currtok == TOK_XFUNC ) {
        return comp_eat_xfunccall( comp, pnode, false );
    }
    return comp_eat_sysnumfn1argcall( comp, pnode );
}

bool comp_eat_sysstrfuncargcall( compiler_t* comp, node_t** pnode ) {
    // sys-str-fn-arg-call := sys-str-fn-2-arg-call | xfunc-call .
    if ( comp->currtok == TOK_XFUNC ) {
        return comp_eat_xfunccall( comp, pnode, true );
    }
    return comp_eat_sysstrfn2argcall( comp, pnode );
}

bool comp_eat_sysnoargnumcall( compiler_t* comp, node_t** pnode ) {
    // sys-noarg-num-name := TOK_TI .
    // sys-noarg-num := sys-noarg-num-name .
    // sys-noarg-num-call := sys-no-arg-num .
    uint8_t tok = comp->currtok;
    if ( tok == TOK_XFUNC && ( comp->currext == XF_TIMER || comp->currext == XF_REGROUPS || comp->currext == XF_SHELLSTATUS ) ) {      // TIMER, REGROUPS: no argument; the node's data are TOK_XFUNC and the extension id
        uint8_t td[2] = { TOK_XFUNC, comp->currext };
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( !comp_create_node( comp, pnode, NT_SYSNOARGNUMCALL, UINT8_C(0), UINT16_C(2), td ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( tok == TOK_ERR ) {         // ERR (the number of the last error); ERR$ is the string function
        comp_push_context( comp );
        if ( !comp_fetchtok( comp ) || comp->currtok == TOK_STRING ) {
            comp_pop_context( comp );
            return false;
        }
        comp_commit_context( comp );
        if ( !comp_create_node( comp, pnode, NT_SYSNOARGNUMCALL, UINT8_C(0), UINT16_C(1), &tok ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( ( tok != TOK_TI && tok != TOK_ERL && tok != TOK_PI && tok != TOK_ARGC ) || !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( !comp_create_node( comp, pnode, NT_SYSNOARGNUMCALL, UINT8_C(0), UINT16_C(1), &tok ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_sysnoargstrcall( compiler_t* comp, node_t** pnode ) {
    // sys-noarg-str-name := TOK_INKEY .
    // sys-noarg-str := sys-noarg-str-name TOK_STRING .
    // sys-noarg-str-call := sys-no-arg-str .
    uint8_t tok = comp->currtok;
    if ( ( tok != TOK_INKEY && tok != TOK_ADDRESS && tok != TOK_ERR && tok != TOK_TIME && tok != TOK_DATE && tok != TOK_DATETIME ) ||
         !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( comp->currtok != TOK_STRING || !comp_fetchtok( comp ) ) {
        comp_error( comp, "String sigil '$' expected" );
        return false;
    }
    if ( !comp_create_node( comp, pnode, NT_SYSNOARGSTRCALL, UINT8_C(0), UINT16_C(1), &tok ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_numfunccall( compiler_t* comp, node_t** pnode ) {
    // num-func-call := num-usr-fn-call | sys-num-fn-arg-call | sys-noarg-num-call | gfx-query-call .
    if ( comp_eat_gfxquerycall( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_numusrfncall( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_sysnumfuncargcall( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_sysnoargnumcall( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

bool comp_eat_strfunccall( compiler_t* comp, node_t** pnode ) {
    // str-func-call := str-usr-fn-call | sys-str-fn-arg-call | sys-noarg-str-call .
    if ( comp_eat_strusrfncall( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_sysstrfuncargcall( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_sysnoargstrcall( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

bool comp_eat_strbaseexpr( compiler_t* comp, node_t** pnode ) {
    // str-base-expr := str-var-ref | str-lits | str-func-call .
    if ( comp_eat_strvarref( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_strlits( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_strfunccall( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

bool comp_eat_straddexpr( compiler_t* comp, node_t** pnode ) {
    // str-add-expr := str-base-expr { TOK_PLUS str-base-expr } .
    return comp_eat_list( comp, pnode, NT_STRADDEXPR, comp_eat_strbaseexpr, TOK_PLUS, "String expression expected" );
}

bool comp_eat_strexpr( compiler_t* comp, node_t** pnode ) {
    // str-expr := str-add-expr .
    /*
        NT_STREXPR
            branches:
                - 1 branch of string expression
            immediate processing:
                - generated as a hint to the code generator
    */
    node_t* straddex = NODE_NONE;
    if ( !comp_eat_straddexpr( comp, &straddex ) || straddex == NODE_NONE ) {
        return false;
    }
    if ( !comp_create_node( comp, pnode, NT_STREXPR, UINT8_C(1), UINT16_C(0), 0, straddex ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_numsubexpr( compiler_t* comp, node_t** pnode ) {
    // num-sub-expr := TOK_LPAREN num-expr TOK_RPAREN .
    if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* subexpr = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &subexpr ) || subexpr == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Closing parenthesis ')' expected" );
        return false;
    }
    *pnode = subexpr;
    return true;
}

bool comp_eat_numbaseexpr( compiler_t* comp, node_t** pnode ) {
    // num-base-expr := num-var-ref | num-lit | num-func-call | num-sub-expr .
    if ( comp_eat_numvarref( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_numlit( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_numfunccall( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_numsubexpr( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

bool comp_eat_list2( compiler_t* comp, node_t** pnode, uint8_t nodetype, comp_eatfn_t element_eater, const uint8_t* septoks,
    const char* errortext, bool oneoperator, bool forceexpr ) {
    /*
        The meaning of the "oneoperator" flag: Sometimes we wish that no more than one NT_OPERATOR node is present.
        The meaning of the "forceexpr" flag: Sometimes we wish to enforce that an expression with two operands is present.
        If only the first expression is present, this results in a rollback of state before the first expression was read.
    */
    // list := element { SEPTOK element } .  -- if SEPTOK is TOK_EOL, there's no separator token
    if ( forceexpr ) {
        // push current context
        comp_push_context( comp );
    }
    node_t* expr1 = NODE_NONE;
    if ( !element_eater( comp, &expr1 ) || expr1 == NODE_NONE ) {
        if ( forceexpr ) {
            // make sure first expression has not been read
            comp_pop_context( comp );
        }
        return false;
    }
    node_t* node = NODE_NONE;
    for (;;) {
        bool mandatory = false; node_t* expr2 = NODE_NONE;
        const uint8_t* sep = septoks; uint8_t septok = TOK_EOL;
        while ( *sep ) {
            if ( comp->currtok == *sep ) {
                septok = *sep;
                break;
            }
            ++sep;
        }
        if ( septok != TOK_EOL ) {
            // read next token
            if ( !comp_fetchtok( comp ) ) {
                // stop processing
                break;
            }
            mandatory = true;   // the following expression is mandatory
        } else {
            // operator not found: stop
            break;
        }
        if ( !element_eater( comp, &expr2 ) || expr2 == NODE_NONE ) {
            if ( mandatory ) {  // mandatory expression missing: stop
                if ( forceexpr ) {
                    // commit to changes before generating error
                    comp_commit_context( comp );
                }
                comp_error( comp, errortext );
            }
            // stop processing
            break;
        }
        // expr2 does contain a new branch now, but we need a node to tell what operation is to be done to it
        // create a new node that contains that token as data
        node_t* operand = NODE_NONE;
        if ( !comp_create_node( comp, &operand, NT_OPERATOR, UINT8_C(1), UINT16_C(1), &septok, expr2 ) ||
            operand == NODE_NONE ) {
OOM:        if ( forceexpr ) {
                // commit to changes before generating error
                comp_commit_context( comp );
            }
            out_of_memory( comp );
            return false;
        }
        // we have now a new branch; first see if we already have a node or need to create one
        if ( node == NODE_NONE ) {
            if ( !comp_create_node( comp, &node, nodetype, UINT8_C(2), UINT16_C(0), 0, expr1, operand ) ||
                 node == NODE_NONE ) {
                // failed to create node: cancel operation
                goto OOM;
            }
        } else {
            // the node already exists: add a new branch
            if ( !comp_add_branch( comp, node, operand ) ) {
                // something went wrong: cancel
                goto OOM;
            }
        }
        // successful, continue, unless only one additional operand is allowed
        if ( oneoperator ) {
            break;
        }
    }
    if ( node == NODE_NONE && forceexpr ) {
        // rewind so that the first expression has not been read
        comp_pop_context( comp );
        return false;
    } else if ( forceexpr ) {
        // all fine, commit to it
        comp_commit_context( comp );
    }
    // either return node with what we already have, or just the first branch
    *pnode = node != NODE_NONE ? node : expr1;
    return true;
}

bool comp_eat_numunaryex( compiler_t* comp, node_t** pnode ) {
    // num-unary-op := TOK_MINUS | TOK_PLUS | TOK_NOT .
    // num-unary-ex := [ num-unary-op ] num-base-expr .
    uint8_t tok = comp->currtok;
    switch ( tok ) {
        case TOK_MINUS: case TOK_PLUS: case TOK_NOT:
            break;
        default:
            tok = TOK_EOL;
            break;
    }
    if ( tok != TOK_EOL && !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* baseexpr = NODE_NONE;
    if ( !comp_eat_numbaseexpr( comp, &baseexpr ) || baseexpr == NODE_NONE ) {
        if ( tok != TOK_EOL ) { // mandatory expression when operator present
            comp_error( comp, "Numeric expression expected" );
        }
        return false;
    }
    /*
        NT_NUMUNARYEX   numeric unary expression
            data:
                - 1 byte of operator token
            branches:
                - 1 branch of operand
            immediate processing:
                - generated only if a unary expression was used
    */
    if ( tok == TOK_EOL ) {
        // no operator present: return expression directly
        *pnode = baseexpr;
        return true;
    }
    // operator present: create new node
    if ( !comp_create_node( comp, pnode, NT_NUMUNARYEX, UINT8_C(1), UINT16_C(1), &tok, baseexpr ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_nummultex( compiler_t* comp, node_t** pnode ) {
    // num-mult-op := TOK_MULT | TOK_DIV | TOK_POW | TOK_BACKSL | TOK_MOD .
    // num-mult-ex := num-unary-ex { num-mult-op num-unary-ex } .
    static const uint8_t septoks[] = { TOK_MULT, TOK_DIV, TOK_POW, TOK_BACKSL, TOK_MOD, 0 };
    /*
        NT_NUMMULTEX   numeric multiplication expression
            branches:
                - 1 branch of first operand
                - at least 1 branch of NT_OPERATOR
            immediate processing:
                - generated only if a multiplication operator was used
    */
    return comp_eat_list2( comp, pnode, NT_NUMMULTEX, comp_eat_numunaryex, septoks, "Multiplication expression expected",
        false, false );
}

bool comp_eat_numaddex( compiler_t* comp, node_t** pnode ) {
    // num-add-op := TOK_PLUS | TOK_MINUS .
    // num-add-ex := num-mult-ex { num-add-op num-mult-ex } .
    static const uint8_t septoks[] = { TOK_PLUS, TOK_MINUS, 0 };
    /*
        NT_NUMADDEX   numeric addition expression
            branches:
                - 1 branch of first operand
                - at least 1 branch of NT_OPERATOR
            immediate processing:
                - generated only if an addition operator was used
    */
    return comp_eat_list2( comp, pnode, NT_NUMADDEX, comp_eat_nummultex, septoks, "Add expression expected",
        false, false );
}

bool comp_eat_numshiftex( compiler_t* comp, node_t** pnode ) {
    // num-shift-op := TOK_LSHIFT | TOK_RSHIFT .
    // num-shift-ex := num-add-ex [ num-shift-op num-add-ex ] .
    static const uint8_t septoks[] = { TOK_LSHIFT, TOK_RSHIFT, TOK_SHL, TOK_SHR, TOK_ASL, TOK_ASR, 0 };
    /*
        NT_NUMSHIFTEX   numeric shift expression
            branches:
                - 1 branch of first operand
                - at least 1 branch of NT_OPERATOR
            immediate processing:
                - generated only if a shift operator was used
    */
    return comp_eat_list2( comp, pnode, NT_NUMSHIFTEX, comp_eat_numaddex, septoks, "Shift expression expected",
        true, false );
}

bool comp_eat_numcmpex( compiler_t* comp, node_t** pnode ) {
    // num-cmp-op := TOK_EQ | TOK_NE | TOK_LE | TOK_GE | TOK_LT | TOK_GT .
    // num-cmp-ex := num-shift-ex [ num-cmp-op num-shift-ex ] |
    //               str-expr num-cmp-op str-expr .
    static const uint8_t septoks[] = { TOK_EQ, TOK_NE, TOK_LE, TOK_GE, TOK_LT, TOK_GT, 0 };
    // numeric version
    /*
        NT_NUMCMPEX   numeric comparison expression
        NT_STRCMPEX   string  comparison expression
            branches:
                - 1 branch of first operand
                - at least 1 branch of NT_OPERATOR
            immediate processing:
                - generated only if a comparison operator was used
    */
    if ( comp_eat_list2( comp, pnode, NT_NUMCMPEX, comp_eat_numshiftex, septoks, "Comparison expression expected",
        true, false ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_list2( comp, pnode, NT_STRCMPEX, comp_eat_strexpr, septoks, "Comparison expression expected",
        true, true ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

bool comp_eat_numandex( compiler_t* comp, node_t** pnode ) {
    // num-and-op := TOK_AND | TOK_NAND .
    // num-and-ex := num-cmp-ex { num-and-op num-cmp-ex } .
    static const uint8_t septoks[] = { TOK_AND, TOK_NAND, 0 };
    /*
        NT_NUMANDEX   numeric AND expression
            branches:
                - 1 branch of first operand
                - at least 1 branch of NT_OPERATOR
            immediate processing:
                - generated only if a multiplication operator was used
    */
    return comp_eat_list2( comp, pnode, NT_NUMANDEX, comp_eat_numcmpex, septoks, "AND expression expected",
        false, false );
}

bool comp_eat_numorex( compiler_t* comp, node_t** pnode ) {
    // num-or-op := TOK_OR | TOK_XOR | TOK_NOR | TOK_XNOR .
    // num-or-ex := num-and-ex { num-or-op num-and-ex } .
    static const uint8_t septoks[] = { TOK_OR, TOK_XOR, TOK_NOR, TOK_XNOR, TOK_EQV, TOK_NEQV, TOK_IMP, TOK_NIMP, 0 };
    /*
        NT_NUMOREX   numeric OR expression
            branches:
                - 1 branch of first operand
                - at least 1 branch of NT_OPERATOR
            immediate processing:
                - generated only if a multiplication operator was used
    */
    return comp_eat_list2( comp, pnode, NT_NUMOREX, comp_eat_numandex, septoks, "OR expression expected",
        false, false );
}

bool comp_eat_numexpr( compiler_t* comp, node_t** pnode ) {
    // num-expr := num-or-ex .
    /*
        NT_NUMEXPR
            branches:
                - 1 branch of numeric expression
            immediate processing:
                - generated as a hint to the code generator
    */
    node_t* numorex = NODE_NONE;
    if ( !comp_eat_numorex( comp, &numorex ) || numorex == NODE_NONE ) {
        return false;
    }
    if ( !comp_create_node( comp, pnode, NT_NUMEXPR, UINT8_C(1), UINT16_C(0), 0, numorex ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_expr( compiler_t* comp, node_t** pnode ) {
    // expr := num-expr | str-expr .
    // [ NT_EXPR - not generated ]
    if ( comp_eat_numexpr( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_strexpr( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

bool comp_eat_savestmt( compiler_t* comp, node_t** pnode ) {
    // save-stmt := SAVE [ LIBRARY ] [ str-expr ] [ TOK_COMMA TOK_NUMIDENT ] .      (without a name: the file of the last LOAD or SAVE; LIBRARY: write the library extensions)
    if ( comp->currtok != TOK_SAVE || !comp_fetchtok( comp ) ) {
        return false;
    }
    bool savelib = false;
    if ( comp->currtok == TOK_XFUNC && comp->currext == XF_LIBRARY ) {
        savelib = true;
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
    }
    node_t* strexpr = NODE_NONE;
    bool noname = comp->currtok == TOK_COMMA || comp->currtok == TOK_EOL || comp->currtok == TOK_COLON || comp->currtok == TOK_ELSE;
    if ( !noname && ( !comp_eat_strexpr( comp, &strexpr ) || strexpr == NODE_NONE ) ) {
        comp_error( comp, "String expression expected" );
        return false;
    }
    char* saveopt = 0;
    if ( comp->currtok == TOK_COMMA && comp_fetchtok( comp ) ) {
        if ( comp->currtok != TOK_NUMIDENT ) {
            comp_error( comp, "SAVE options expected" );
            return false;
        }
        saveopt = dup_param( comp, comp->param );   // copy before fetching the next token
        if ( !comp_fetchtok( comp ) ) {
            free( saveopt );
            comp_error( comp, "SAVE options expected" );
            return false;
        }
    }
    if ( savelib ) {                    // the mode string of a library save starts with L
        size_t n = saveopt ? strlen( saveopt ) : 0;
        char* lib = (char*) malloc( n + 2U );
        if ( lib == 0 ) {
            free( saveopt );
            out_of_memory( comp );
            return false;
        }
        lib[0] = 'L';
        memcpy( lib + 1, saveopt ? saveopt : "", n + 1U );
        free( saveopt );
        saveopt = lib;
    }
    size_t saveoptlen = saveopt ? strlen( saveopt ) : 0;
    if ( saveoptlen > UINT16_MAX ) {
        free( saveopt );
        comp_error( comp, "SAVE options too long" );
        return false;
    }
    /*
        NT_SAVESTMT     SAVE statement
            data:
                - n bytes of save mode (optional)
            branches:
                - 1 branch of string expression
            immediate processing:
                - the SAVE statement is special b/c it uses an identifier as optional second parameter
                  denoting save mode (A for ASCII (default), B for binary)
                - the file name need not be a string literal
    */
    bool ok = ( noname ? comp_create_node( comp, pnode, NT_SAVESTMT, UINT8_C(0), (uint16_t) saveoptlen, saveopt ? saveopt : "" ) :
                         comp_create_node( comp, pnode, NT_SAVESTMT, UINT8_C(1), (uint16_t) saveoptlen, saveopt ? saveopt : "", strexpr ) ) &&
              *pnode != NODE_NONE;
    free( saveopt );
    if ( !ok ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

// a plain quoted string literal (library names): not an expression, not a shell literal
static bool comp_eat_quoted( compiler_t* comp, node_t** pnode, const char* what ) {
    if ( comp->currtok != TOK_STRLIT || !comp_eat_strlit( comp, pnode ) || *pnode == NODE_NONE ) {
        comp_error( comp, what );
        return false;
    }
    return true;
}

bool comp_eat_librariesstmt( compiler_t* comp, node_t** pnode ) {
    // libraries-stmt := LIBRARIES [ str-expr ] .      (LIBRARIES is an extension word)
    if ( comp->currtok != TOK_XFUNC || comp->currext != XF_LIBRARIES || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* name = NODE_NONE;
    if ( comp->currtok != TOK_EOL && comp->currtok != TOK_COLON && comp->currtok != TOK_ELSE ) {
        if ( !comp_eat_strexpr( comp, &name ) || name == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
    }
    // NT_LIBRARIESSTMT  LIBRARIES statement (no data; no branch, or 1 branch of string expression: a library name)
    if ( !( name != NODE_NONE ? comp_create_node( comp, pnode, NT_LIBRARIESSTMT, UINT8_C(1), UINT16_C(0), 0, name ) :
            comp_create_node( comp, pnode, NT_LIBRARIESSTMT, UINT8_C(0), UINT16_C(0), 0 ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_librarystmt( compiler_t* comp, node_t** pnode ) {
    // library-stmt := LIBRARY str-lit [ TOK_COMMA str-lit ] .      (LIBRARY is an extension word; the first statement of a library)
    if ( comp->currtok != TOK_XFUNC || comp->currext != XF_LIBRARY || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* name = NODE_NONE;
    if ( !comp_eat_quoted( comp, &name, "Library name in quotes expected" ) ) {
        return false;
    }
    node_t* prefix = NODE_NONE;
    if ( comp->currtok == TOK_COMMA ) {
        if ( !comp_fetchtok( comp ) || !comp_eat_quoted( comp, &prefix, "Library prefix in quotes expected" ) ) {
            return false;
        }
    }
    // NT_LIBRARYSTMT  LIBRARY statement (no data; 1 branch: the name, or 2: the name and the prefix; both string literals)
    if ( !( prefix != NODE_NONE ? comp_create_node( comp, pnode, NT_LIBRARYSTMT, UINT8_C(2), UINT16_C(0), 0, name, prefix ) :
            comp_create_node( comp, pnode, NT_LIBRARYSTMT, UINT8_C(1), UINT16_C(0), 0, name ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_loadstmt( compiler_t* comp, node_t** pnode ) {
    // load-stmt := TOK_LOAD ( str-expr | LIBRARY str-lit ) .      (LOAD LIBRARY: a declaration that the compiler resolves, see docs/library-support.md)
    if ( comp->currtok != TOK_LOAD || !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( comp->currtok == TOK_XFUNC && comp->currext == XF_LIBRARY ) {
        node_t* name = NODE_NONE;
        if ( !comp_fetchtok( comp ) || !comp_eat_quoted( comp, &name, "Library name in quotes expected" ) ) {
            return false;
        }
        // NT_LOADLIBSTMT  LOAD LIBRARY statement (no data; 1 branch: the name, a string literal)
        if ( !comp_create_node( comp, pnode, NT_LOADLIBSTMT, UINT8_C(1), UINT16_C(0), 0, name ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    node_t* strexpr = NODE_NONE;
    if ( !comp_eat_strexpr( comp, &strexpr ) || strexpr == NODE_NONE ) {
        comp_error( comp, "String expression expected" );
        return false;
    }
    /*
        NT_LOADSTMT     LOAD statement
            branches:
                - 1 branch of string expression (file name)
    */
    if ( !comp_create_node( comp, pnode, NT_LOADSTMT, UINT8_C(1), UINT16_C(0), 0, strexpr ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_runstmt( compiler_t* comp, node_t** pnode ) {
    // run-stmt := TOK_RUN [ goto-target ] .
    if ( comp->currtok != TOK_RUN || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* target = NODE_NONE;
    bool hastarget = comp_eat_gototarget( comp, &target ) && target != NODE_NONE;
    /*
        NT_RUNSTMT      RUN statement
            branches:
                - none, or 1 branch of goto target (NT_GOTOTARGET: a line number or a label)
    */
    if ( !( hastarget ? comp_create_node( comp, pnode, NT_RUNSTMT, UINT8_C(1), UINT16_C(0), 0, target ) :
            comp_create_node( comp, pnode, NT_RUNSTMT, UINT8_C(0), UINT16_C(0), 0 ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_mergestmt( compiler_t* comp, node_t** pnode ) {
    // merge-stmt := TOK_MERGE str-expr [ TOK_COMMA identifier ] .      (the identifier must be APPEND)
    if ( comp->currtok != TOK_MERGE || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* strexpr = NODE_NONE;
    if ( !comp_eat_strexpr( comp, &strexpr ) || strexpr == NODE_NONE ) {
        comp_error( comp, "String expression expected" );
        return false;
    }
    uint8_t append = 0;
    if ( comp->currtok == TOK_COMMA ) {
        if ( !comp_fetchtok( comp ) || comp->currtok != TOK_NUMIDENT || strcmp( comp->param, "APPEND" ) != 0 ) {
            comp_error( comp, "APPEND expected" );
            return false;
        }
        append = 1;
        if ( !comp_fetchtok( comp ) ) {
            comp_error( comp, "Unexpected end of statement" );
            return false;
        }
    }
    /*
        NT_MERGESTMT    MERGE statement
            data:
                - 1 byte: 1 = APPEND given
            branches:
                - 1 branch of string expression (file name)
            immediate processing:
                - APPEND is an identifier that is recognized here, not a keyword (like the SAVE options)
    */
    if ( !comp_create_node( comp, pnode, NT_MERGESTMT, UINT8_C(1), UINT16_C(1), &append, strexpr ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_chainstmt( compiler_t* comp, node_t** pnode ) {
    // chain-stmt := TOK_CHAIN [ TOK_MERGE ] str-expr [ TOK_COMMA goto-target ] .
    if ( comp->currtok != TOK_CHAIN || !comp_fetchtok( comp ) ) {
        return false;
    }
    uint8_t merge = 0;
    if ( comp->currtok == TOK_MERGE ) {
        merge = 1;
        if ( !comp_fetchtok( comp ) ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
    }
    node_t* strexpr = NODE_NONE;
    if ( !comp_eat_strexpr( comp, &strexpr ) || strexpr == NODE_NONE ) {
        comp_error( comp, "String expression expected" );
        return false;
    }
    node_t* target = NODE_NONE;
    if ( comp->currtok == TOK_COMMA ) {
        if ( !comp_fetchtok( comp ) || !comp_eat_gototarget( comp, &target ) || target == NODE_NONE ) {
            comp_error( comp, "Line number or label expected" );
            return false;
        }
    }
    /*
        NT_CHAINSTMT    CHAIN statement
            data:
                - 1 byte: 1 = MERGE given
            branches:
                - 1 branch of string expression (file name), then optionally 1 goto target (where the program starts)
    */
    if ( !( target != NODE_NONE ? comp_create_node( comp, pnode, NT_CHAINSTMT, UINT8_C(2), UINT16_C(1), &merge, strexpr, target ) :
            comp_create_node( comp, pnode, NT_CHAINSTMT, UINT8_C(1), UINT16_C(1), &merge, strexpr ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_openstmt( compiler_t* comp, node_t** pnode ) {
    // open-stmt := TOK_OPEN str-expr ( TOK_FOR open-mode identifier-AS chan-spec | TOK_COMMA chan-spec TOK_COMMA str-expr ) .
    // open-mode := TOK_INPUT | OUTPUT | APPEND .       (OUTPUT, APPEND and AS are identifiers recognized here)
    if ( comp->currtok != TOK_OPEN || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* first = NODE_NONE;
    if ( !comp_eat_strexpr( comp, &first ) || first == NODE_NONE ) {
        comp_error( comp, "String expression expected" );
        return false;
    }
    uint8_t data[2] = { 0, 0 };
    node_t* chan = NODE_NONE; node_t* name = NODE_NONE; node_t* reclen = NODE_NONE;
    if ( comp->currtok == TOK_FOR ) {
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( comp->currtok == TOK_INPUT ) {
            data[1] = 'I';
        } else if ( comp->currtok == TOK_NUMIDENT && strcmp( comp->param, "OUTPUT" ) == 0 ) {
            data[1] = 'O';
        } else if ( comp->currtok == TOK_NUMIDENT && strcmp( comp->param, "APPEND" ) == 0 ) {
            data[1] = 'A';
        } else if ( comp->currtok == TOK_NUMIDENT && strcmp( comp->param, "RANDOM" ) == 0 ) {
            data[1] = 'R';
        } else if ( comp->currtok == TOK_NUMIDENT && strcmp( comp->param, "UPDATE" ) == 0 ) {
            data[1] = 'U';
        } else {
            comp_error( comp, "INPUT, OUTPUT, APPEND, RANDOM or UPDATE expected" );
            return false;
        }
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( comp->currtok != TOK_NUMIDENT || strcmp( comp->param, "AS" ) != 0 || !comp_fetchtok( comp ) ) {
            comp_error( comp, "AS expected" );
            return false;
        }
        if ( !comp_eat_chanspec( comp, &chan ) || chan == NODE_NONE ) {
            comp_error( comp, "Channel '#n' expected" );
            return false;
        }
        if ( comp->currtok == TOK_LEN ) {           // LEN = record length
            if ( !comp_fetchtok( comp ) || comp->currtok != TOK_EQ || !comp_fetchtok( comp ) ) {
                comp_error( comp, "'=' expected" );
                return false;
            }
            if ( !comp_eat_numexpr( comp, &reclen ) || reclen == NODE_NONE ) {
                comp_error( comp, "Numeric expression expected" );
                return false;
            }
        }
    } else if ( comp->currtok == TOK_COMMA ) {
        data[0] = 1;
        if ( !comp_fetchtok( comp ) || !comp_eat_chanspec( comp, &chan ) || chan == NODE_NONE ) {
            comp_error( comp, "Channel '#n' expected" );
            return false;
        }
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Comma ',' expected" );
            return false;
        }
        if ( !comp_eat_strexpr( comp, &name ) || name == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
        if ( comp->currtok == TOK_COMMA ) {         // the record length
            if ( !comp_fetchtok( comp ) || !comp_eat_numexpr( comp, &reclen ) || reclen == NODE_NONE ) {
                comp_error( comp, "Numeric expression expected" );
                return false;
            }
        }
    } else {
        comp_error( comp, "FOR or comma expected" );
        return false;
    }
    /*
        NT_OPENSTMT     OPEN statement
            data:
                - 1 byte of form (0: OPEN name FOR mode AS #n, 1: OPEN mode, #n, name) and 1 byte of mode letter I / O / A (form 0)
            branches:
                - form 0: the name (string expression), the channel specifier
                - form 1: the mode (string expression), the channel specifier, the name (string expression)
                - then, if given, the record length (numeric expression)
    */
    bool ok = data[0] == 0 ? comp_create_node( comp, pnode, NT_OPENSTMT, UINT8_C(2), UINT16_C(2), data, first, chan ) :
        comp_create_node( comp, pnode, NT_OPENSTMT, UINT8_C(3), UINT16_C(2), data, first, chan, name );
    if ( !ok || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    if ( reclen != NODE_NONE && !comp_add_branch( comp, *pnode, reclen ) ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_closestmt( compiler_t* comp, node_t** pnode ) {
    // close-stmt := TOK_CLOSE [ chan-spec { TOK_COMMA chan-spec } ] .
    if ( comp->currtok != TOK_CLOSE || !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( !comp_create_node( comp, pnode, NT_CLOSESTMT, UINT8_C(0), UINT16_C(0), 0 ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    if ( comp->currtok == TOK_LATTICE ) {
        for (;;) {
            node_t* chan = NODE_NONE;
            if ( !comp_eat_chanspec( comp, &chan ) || chan == NODE_NONE ) {
                comp_error( comp, "Channel '#n' expected" );
                return false;
            }
            if ( !comp_add_branch( comp, *pnode, chan ) ) {
                out_of_memory( comp );
                return false;
            }
            if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
                break;
            }
        }
    }
    return true;
}

bool comp_eat_recordstmt( compiler_t* comp, node_t** pnode ) {
    // record-stmt := see bascomp.ebnf
    uint8_t kind = 0;
    switch ( comp->currtok ) {
        case TOK_FIELD:     kind = RECK_FIELD; break;
        case TOK_LSET:      kind = RECK_LSET; break;
        case TOK_RSET:      kind = RECK_RSET; break;
        case TOK_GETREC:    kind = RECK_GETREC; break;
        case TOK_PUTREC:    kind = RECK_PUTREC; break;
        default:            return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    /*
        NT_RECORDSTMT   FIELD / LSET / RSET / GETREC / PUTREC statement
            data: 1 byte, RECK_* kind
            branches: FIELD: the channel specifier, then pairs (numeric expression, string variable reference)
                      LSET, RSET: the string variable reference, the string expression
                      GETREC, PUTREC: the channel specifier, optionally a numeric expression (the record number)
    */
    if ( !comp_create_node( comp, pnode, NT_RECORDSTMT, UINT8_C(0), UINT16_C(1), &kind ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    node_t* b = NODE_NONE;
    if ( kind == RECK_LSET || kind == RECK_RSET ) {
        if ( !comp_eat_strvarref( comp, &b ) || b == NODE_NONE ) {
            comp_error( comp, "String variable expected" );
            return false;
        }
        if ( !comp_add_branch( comp, *pnode, b ) ) {
            out_of_memory( comp );
            return false;
        }
        if ( comp->currtok != TOK_EQ || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Assignment operator '=' expected" );
            return false;
        }
        b = NODE_NONE;
        if ( !comp_eat_strexpr( comp, &b ) || b == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
        if ( !comp_add_branch( comp, *pnode, b ) ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( !comp_eat_chanspec( comp, &b ) || b == NODE_NONE ) {
        comp_error( comp, "Channel '#n' expected" );
        return false;
    }
    if ( !comp_add_branch( comp, *pnode, b ) ) {
        out_of_memory( comp );
        return false;
    }
    if ( kind == RECK_FIELD ) {
        for (;;) {
            if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
                comp_error( comp, "Comma ',' expected" );
                return false;
            }
            node_t* len = NODE_NONE; node_t* var = NODE_NONE;
            if ( !comp_eat_numexpr( comp, &len ) || len == NODE_NONE ) {
                comp_error( comp, "Numeric expression expected" );
                return false;
            }
            if ( comp->currtok != TOK_NUMIDENT || strcmp( comp->param, "AS" ) != 0 || !comp_fetchtok( comp ) ) {
                comp_error( comp, "AS expected" );
                return false;
            }
            if ( !comp_eat_strvarref( comp, &var ) || var == NODE_NONE ) {
                comp_error( comp, "String variable expected" );
                return false;
            }
            if ( !comp_add_branch( comp, *pnode, len ) || !comp_add_branch( comp, *pnode, var ) ) {
                out_of_memory( comp );
                return false;
            }
            if ( comp->currtok != TOK_COMMA ) {
                break;
            }
        }
        return true;
    }
    if ( comp->currtok == TOK_COMMA ) {
        b = NODE_NONE;
        if ( !comp_fetchtok( comp ) || !comp_eat_numexpr( comp, &b ) || b == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
        if ( !comp_add_branch( comp, *pnode, b ) ) {
            out_of_memory( comp );
            return false;
        }
    }
    return true;
}

// -- graphics statements and functions (table driven, see gfxops.h) --------------------------------

// the current token as an upper case word: an identifier or a keyword
static bool comp_word( compiler_t* comp, char* buf, size_t sz ) {
    const char* t = 0;
    switch ( comp->currtok ) {
        case TOK_IDENT: case TOK_NUMIDENT:
            t = comp->param;
            break;
        case TOK_XFUNC:
            t = xkeyword_name( comp->currext );
            break;
        default:
            t = keyword_name( comp->currtok );
            break;
    }
    if ( t == 0 || strlen( t ) >= sz ) {
        return false;
    }
    size_t i = 0;
    for ( ; t[i]; ++i ) {
        buf[i] = (char) toupper( (unsigned char) t[i] );
    }
    buf[i] = '\0';
    return true;
}

static bool comp_at_stmt_end( compiler_t* comp ) {
    return comp->currtok == TOK_EOL || comp->currtok == TOK_COLON || comp->currtok == TOK_ELSE;
}

static bool comp_add_numlit( compiler_t* comp, node_t* stmt, double val ) {
    uint8_t data[8];
    comp_set_numlit( data, val );
    node_t* lit = NODE_NONE;
    if ( !comp_create_node( comp, &lit, NT_NUMLIT, UINT8_C(0), UINT16_C(8), data ) || lit == NODE_NONE || !comp_add_branch( comp, stmt, lit ) ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

// the arguments of a statement according to a signature (the first one follows the word at once, the others a comma)
static bool comp_gfx_args( compiler_t* comp, const gfxcmd_t* cmd, const char* sig, node_t* stmt ) {
    int slot = 0;
    bool first = true;
    for ( const char* p = sig; *p; ++p ) {
        char kind = *p;
        bool optional = kind == 'o' || kind == 'W' || kind == 'S';
        if ( first ) {
            if ( optional && comp_at_stmt_end( comp ) ) {
                break;
            }
        } else if ( comp->currtok == TOK_COMMA ) {
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
        } else if ( optional ) {
            break;
        } else {
            comp_error( comp, "Comma ',' expected" );
            return false;
        }
        first = false;
        node_t* arg = NODE_NONE;
        switch ( kind ) {
            case 'o':
            case 'W':
                if ( comp->currtok == TOK_COMMA || comp_at_stmt_end( comp ) ) {
                    if ( !comp_add_numlit( comp, stmt, GFX_NONE ) ) {
                        return false;
                    }
                    if ( kind == 'W' ) {
                        ++slot;
                    }
                    continue;
                }
                if ( kind == 'o' ) {
                    goto NUM;
                }
                goto WORD;
            case 'n':
NUM:            if ( !comp_eat_numexpr( comp, &arg ) || arg == NODE_NONE ) {
                    comp_error( comp, "Numeric expression expected" );
                    return false;
                }
                break;
            case 'S':               // an optional string: the empty string when it is omitted
                if ( comp->currtok == TOK_COMMA || comp_at_stmt_end( comp ) ) {
                    uint8_t sd[1] = { TOK_STRLIT };
                    node_t* lit = NODE_NONE;
                    if ( !comp_create_node( comp, &lit, NT_STRLIT, UINT8_C(0), UINT16_C(1), sd ) || lit == NODE_NONE || !comp_add_branch( comp, stmt, lit ) ) {
                        out_of_memory( comp );
                        return false;
                    }
                    continue;
                }
                // fall through
            case 's':
                if ( !comp_eat_strexpr( comp, &arg ) || arg == NODE_NONE ) {
                    comp_error( comp, "String expression expected" );
                    return false;
                }
                break;
            case 'v':
                if ( !comp_eat_strvarref( comp, &arg ) || arg == NODE_NONE ) {
                    comp_error( comp, "String variable expected" );
                    return false;
                }
                break;
            case 'w':
WORD:       {
                char w[32];
                if ( !comp_word( comp, w, sizeof(w) ) ) {
                    comp_error( comp, "Keyword expected" );
                    return false;
                }
                int v = gfxops_word( cmd->words, slot++, w );
                if ( v < 0 ) {
                    char msg[96];
                    snprintf( msg, sizeof(msg), "Unknown word '%s' in %s %s", w, cmd->group, cmd->name );
                    comp_error( comp, msg );
                    return false;
                }
                if ( !comp_fetchtok( comp ) || !comp_add_numlit( comp, stmt, (double) v ) ) {
                    return false;
                }
                continue;
            }
            default:
                comp_error( comp, "Internal error (bad graphics signature)" );
                return false;
        }
        if ( !comp_add_branch( comp, stmt, arg ) ) {
            out_of_memory( comp );
            return false;
        }
    }
    return true;
}

// -- captures (roadmap item 83) -----------------------------------------------------------------------------------

static bool comp_isxword( compiler_t* comp, uint8_t xid ) {
    return comp->currtok == TOK_XFUNC && comp->currext == xid;
}

// capture-kind := TOK_XFUNC(AUDIO) [ TOK_XFUNC(VIDEO) ] | TOK_XFUNC(VIDEO) .   1 audio, 2 video, 3 both; 0 when there is none
static int comp_capkind( compiler_t* comp ) {
    int kind = 0;
    if ( comp_isxword( comp, XF_AUDIO ) ) {
        kind = 1;
        if ( !comp_fetchtok( comp ) ) {
            return -1;
        }
    }
    if ( comp_isxword( comp, XF_VIDEO ) ) {
        kind |= 2;
        if ( !comp_fetchtok( comp ) ) {
            return -1;
        }
    }
    return kind;
}

static bool comp_capnode( compiler_t* comp, node_t** pnode, uint16_t op, int kind ) {
    uint8_t data[2] = { (uint8_t)( op >> UINT8_C(8) ), (uint8_t) op };
    if ( !comp_create_node( comp, pnode, NT_GFXSTMT, UINT8_C(0), UINT16_C(2), data ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return comp_add_numlit( comp, *pnode, (double) kind );
}

// the CAPTURE that ends BEGIN ... / END ...
static bool comp_capword( compiler_t* comp ) {
    if ( !comp_isxword( comp, XF_CAPTURE ) ) {
        comp_error( comp, "CAPTURE expected" );
        return false;
    }
    return comp_fetchtok( comp );
}

// capture-stmt := TOK_XFUNC(BEGIN) capture-kind TOK_XFUNC(CAPTURE) [ str-expr ] |
//                 ( TOK_XFUNC(AUDIO) | TOK_XFUNC(VIDEO) ) TOK_XFUNC(FORMAT) str-expr .
// (END [ capture-kind | ALL ] CAPTURE: comp_eat_endcapture(), called by comp_eat_endstmt() after the END)
static bool comp_eat_capturestmt( compiler_t* comp, node_t** pnode ) {
    if ( comp_isxword( comp, XF_BEGIN ) ) {
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        int kind = comp_capkind( comp );
        if ( kind < 0 ) {
            return false;
        }
        if ( kind == 0 ) {
            comp_error( comp, "AUDIO or VIDEO expected" );
            return false;
        }
        if ( !comp_capword( comp ) || !comp_capnode( comp, pnode, GFXOP_CAPBEGIN, kind ) ) {
            return false;
        }
        return comp_gfx_args( comp, gfxops_find( "CAPTURE", "BEGIN" ), "S", *pnode );
    }
    int kind = comp_isxword( comp, XF_AUDIO ) ? 1 : 2;
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( !comp_isxword( comp, XF_FORMAT ) ) {
        comp_error( comp, "FORMAT expected" );
        return false;
    }
    if ( !comp_fetchtok( comp ) || !comp_capnode( comp, pnode, GFXOP_CAPFORMAT, kind ) ) {
        return false;
    }
    return comp_gfx_args( comp, gfxops_find( "CAPTURE", "FORMAT" ), "s", *pnode );
}

// after END: [ capture-kind | ALL ] TOK_XFUNC(CAPTURE); false (nothing eaten) when the words are not there
static bool comp_eat_endcapture( compiler_t* comp, node_t** pnode ) {
    char w[8];
    if ( !comp_isxword( comp, XF_AUDIO ) && !comp_isxword( comp, XF_VIDEO ) && !comp_isxword( comp, XF_CAPTURE ) &&
         !( ( comp->currtok == TOK_IDENT || comp->currtok == TOK_NUMIDENT ) && comp_word( comp, w, sizeof(w) ) && strcmp( w, "ALL" ) == 0 ) ) {
        return false;
    }
    int kind = 3;
    if ( comp->currtok == TOK_IDENT || comp->currtok == TOK_NUMIDENT ) {
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
    } else if ( !comp_isxword( comp, XF_CAPTURE ) ) {
        kind = comp_capkind( comp );
        if ( kind <= 0 ) {
            return false;
        }
    }
    if ( !comp_capword( comp ) ) {
        return false;
    }
    return comp_capnode( comp, pnode, GFXOP_CAPEND, kind );
}

bool comp_eat_gfxstmt( compiler_t* comp, node_t** pnode ) {
    // gfx-stmt := ( TOK_GFX | TOK_TXT | TOK_TILE | TOK_MOUSE | TOK_XFUNC(UI) | TOK_XFUNC(W3D) ) word args | TOK_SPRITE ( word args | num-expr TOK_COMMA ( word args | args ) ) |
    //             ( TOK_CLS | TOK_LOCATE | TOK_COLOR | TOK_SYMBOL ) args .
    uint8_t tok = comp->currtok;
    if ( tok == TOK_XFUNC && ( comp->currext == XF_BEGIN || comp->currext == XF_AUDIO || comp->currext == XF_VIDEO ) ) {
        return comp_eat_capturestmt( comp, pnode );
    }
    const char* group = "";
    switch ( tok ) {
        case TOK_GFX:       group = "GFX"; break;
        case TOK_TXT:       group = "TXT"; break;
        case TOK_TILE:      group = "TILE"; break;
        case TOK_MOUSE:     group = "MOUSE"; break;
        case TOK_SPRITE:    group = "SPRITE"; break;
        case TOK_XFUNC:                                     // the extension word UI; HTAB and VTAB are statements without a group word
            if ( comp->currext == XF_HTAB || comp->currext == XF_VTAB || comp->currext == XF_SCREENSHOT || comp->currext == XF_ASSERT ) {
                break;
            }
            if ( comp->currext != XF_UI && comp->currext != XF_W3D && comp->currext != XF_JSON && comp->currext != XF_M3D ) {
                return false;
            }
            group = comp->currext == XF_UI ? "UI" : comp->currext == XF_JSON ? "JSON" : comp->currext == XF_M3D ? "M3D" : "W3D";
            break;
        case TOK_CLS: case TOK_LOCATE: case TOK_COLOR: case TOK_SYMBOL:
            break;
        default:
            return false;
    }
    const char* ownname = tok == TOK_XFUNC && group[0] == '\0' ? xkeyword_name( comp->currext ) : 0;
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    const gfxcmd_t* cmd = 0;
    node_t* lead = NODE_NONE;
    char w[32];
    if ( group[0] == '\0' ) {
        cmd = gfxops_find( "", ownname != 0 ? ownname : keyword_name( tok ) );
    } else if ( tok == TOK_SPRITE ) {
        if ( comp_word( comp, w, sizeof(w) ) && ( cmd = gfxops_find( "SPRITE", w ) ) != 0 && !cmd->lead && cmd->name[0] != '\0' ) {
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
        } else {
            cmd = 0;
            if ( !comp_eat_numexpr( comp, &lead ) || lead == NODE_NONE ) {
                comp_error( comp, "SPRITE DEF, GET, SEQ or a sprite number expected" );
                return false;
            }
            if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
                comp_error( comp, "Comma ',' expected" );
                return false;
            }
            if ( comp_word( comp, w, sizeof(w) ) && ( cmd = gfxops_find( "SPRITE", w ) ) != 0 && cmd->lead && cmd->name[0] != '\0' ) {
                if ( !comp_fetchtok( comp ) ) {
                    return false;
                }
            } else {
                cmd = gfxops_find( "SPRITE", "" );      // SPRITE n, x, y [, image]
            }
        }
    } else {
        if ( !comp_word( comp, w, sizeof(w) ) || ( cmd = gfxops_find( group, w ) ) == 0 ) {
            char msg[80];
            snprintf( msg, sizeof(msg), "Unknown %s command", group );
            comp_error( comp, msg );
            return false;
        }
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( cmd->op == GFXOP_M3DTEXTURE && comp_word( comp, w, sizeof(w) ) && strcmp( w, "LOAD" ) == 0 ) {
            cmd = gfxops_find( "M3D", "TEXLOAD" );          // M3D TEXTURE LOAD n, file$ [, PALETTE]
            if ( cmd == 0 || !comp_fetchtok( comp ) ) {
                return false;
            }
        }
    }
    if ( cmd == 0 ) {
        comp_error( comp, "Unknown statement" );
        return false;
    }
    uint8_t data[2] = { (uint8_t)( cmd->op >> UINT8_C(8) ), (uint8_t) cmd->op };
    /*
        NT_GFXSTMT      graphics, tile, sprite and text screen statements
            data: 2 bytes, the GFXOP_* number
            branches: the arguments in the order of the signature in gfxops.c (words as numeric literals, a leading sprite number first)
    */
    if ( !comp_create_node( comp, pnode, NT_GFXSTMT, UINT8_C(0), UINT16_C(2), data ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    if ( lead != NODE_NONE && !comp_add_branch( comp, *pnode, lead ) ) {
        out_of_memory( comp );
        return false;
    }
    return comp_gfx_args( comp, cmd, lead != NODE_NONE ? cmd->sig + 1 : cmd->sig, *pnode );
}

bool comp_eat_gfxquerycall( compiler_t* comp, node_t** pnode ) {
    // gfx-query-call := ( TOK_RGB | TOK_POINT | TOK_TILE ) TOK_LPAREN num-expr { TOK_COMMA num-expr } TOK_RPAREN |
    //                   ( TOK_GFX | TOK_TXT | TOK_SPRITE | TOK_MOUSE | TOK_XFUNC(UI) | TOK_XFUNC(W3D) ) TOK_LPAREN TOK_STRLIT { TOK_COMMA num-expr } TOK_RPAREN .
    uint8_t tok = comp->currtok;
    uint8_t xid = comp->currext;                            // (the extension word; currext changes with the next token)
    const char* group = "";
    switch ( tok ) {
        case TOK_RGB: case TOK_POINT: case TOK_TILE: break;
        case TOK_GFX:       group = "GFX"; break;
        case TOK_TXT:       group = "TXT"; break;
        case TOK_SPRITE:    group = "SPRITE"; break;
        case TOK_MOUSE:     group = "MOUSE"; break;
        case TOK_XFUNC:                                     // UI("EVENT"), W3D("X"); HASH(...), NOISE(...), FBM(...) take numbers only
            if ( comp->currext == XF_HASH || comp->currext == XF_NOISE || comp->currext == XF_FBM || comp->currext == XF_RIDGED ) {
                break;
            }
            if ( comp->currext != XF_UI && comp->currext != XF_W3D && comp->currext != XF_M3D ) {
                return false;
            }
            group = comp->currext == XF_UI ? "UI" : comp->currext == XF_M3D ? "M3D" : "W3D";
            break;
        default:            return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Opening parenthesis '(' expected" );
        return false;
    }
    const gfxquery_t* q = 0;
    bool needcomma = false;
    if ( group[0] == '\0' ) {
        q = gfxops_findquery( "", tok == TOK_XFUNC ? xkeyword_name( xid ) : keyword_name( tok ) );
        if ( q == 0 ) {
            comp_error( comp, "Unknown function" );
            return false;
        }
    } else {
        if ( comp->currtok != TOK_STRLIT ) {
            comp_error( comp, "String literal expected (the name of the value)" );
            return false;
        }
        q = gfxops_findquery( group, comp->param );
        if ( q == 0 ) {
            char msg[96];
            snprintf( msg, sizeof(msg), "Unknown %s value '%s'", group, comp->param );
            comp_error( comp, msg );
            return false;
        }
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        needcomma = true;
    }
    uint8_t data[2] = { (uint8_t)( q->q >> UINT8_C(8) ), (uint8_t) q->q };
    if ( !comp_create_node( comp, pnode, NT_GFXQUERY, UINT8_C(0), UINT16_C(2), data ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    int count = 0;
    for (;;) {
        if ( needcomma ) {
            if ( comp->currtok != TOK_COMMA ) {
                break;
            }
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
        }
        needcomma = true;
        if ( count == 0 && group[0] != '\0' && q->maxargs == 0 ) {
            break;
        }
        node_t* arg = NODE_NONE;
        if ( !comp_eat_numexpr( comp, &arg ) || arg == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
        if ( !comp_add_branch( comp, *pnode, arg ) ) {
            out_of_memory( comp );
            return false;
        }
        ++count;
        if ( count > q->maxargs ) {
            comp_error( comp, "Too many arguments" );
            return false;
        }
        if ( group[0] == '\0' && comp->currtok != TOK_COMMA ) {
            break;
        }
    }
    if ( count < q->minargs ) {
        comp_error( comp, "Too few arguments" );
        return false;
    }
    if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Closing parenthesis ')' expected" );
        return false;
    }
    return true;
}

bool comp_eat_designstmt( compiler_t* comp, node_t** pnode ) {
    // design-stmt := TOK_DESIGN ( TOK_SPRITE | TOK_TILE | CHAR ) num-expr [ TOK_COMMA num-expr ] .
    // design-row  := TOK_ADDROF str-expr .
    if ( comp->currtok == TOK_ADDROF ) {
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        node_t* row = NODE_NONE;
        if ( !comp_eat_strexpr( comp, &row ) || row == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
        if ( !comp_create_node( comp, pnode, NT_DESIGNROW, UINT8_C(1), UINT16_C(0), 0, row ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( comp->currtok != TOK_DESIGN || !comp_fetchtok( comp ) ) {
        return false;
    }
    char w[32];
    uint8_t kind = 0;
    if ( comp_word( comp, w, sizeof(w) ) ) {
        kind = strcmp( w, "SPRITE" ) == 0 ? DESK_SPRITE : strcmp( w, "TILE" ) == 0 ? DESK_TILE : strcmp( w, "CHAR" ) == 0 ? DESK_CHAR : 0;
    }
    if ( kind == 0 || !comp_fetchtok( comp ) ) {
        comp_error( comp, "SPRITE, TILE or CHAR expected" );
        return false;
    }
    node_t* num = NODE_NONE; node_t* base = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &num ) || num == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    if ( comp->currtok == TOK_COMMA ) {
        if ( !comp_fetchtok( comp ) || !comp_eat_numexpr( comp, &base ) || base == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
    }
    /*
        NT_DESIGNSTMT   DESIGN statement
            data: 1 byte, DESK_* kind       branches: the number, optionally the color base
    */
    if ( !( base == NODE_NONE ? comp_create_node( comp, pnode, NT_DESIGNSTMT, UINT8_C(1), UINT16_C(1), &kind, num ) :
            comp_create_node( comp, pnode, NT_DESIGNSTMT, UINT8_C(2), UINT16_C(1), &kind, num, base ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_anglestmt( compiler_t* comp, node_t** pnode ) {
    // angle-stmt := TOK_DEG | TOK_RAD | TOK_GRAD .
    uint8_t kind = comp->currtok == TOK_DEG ? 1 : comp->currtok == TOK_RAD ? 2 : comp->currtok == TOK_GRAD ? 3 : 0;
    if ( kind == 0 || !comp_fetchtok( comp ) ) {
        return false;
    }
    // NT_ANGLESTMT: data 1 byte (1 degrees, 2 radians, 3 gradians), no branches
    if ( !comp_create_node( comp, pnode, NT_ANGLESTMT, UINT8_C(0), UINT16_C(1), &kind ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_randomizestmt( compiler_t* comp, node_t** pnode ) {
    // randomize-stmt := TOK_RANDOMIZE [ num-expr ] .
    if ( comp->currtok != TOK_RANDOMIZE || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* seed = NODE_NONE;
    if ( !comp_at_stmt_end( comp ) ) {
        if ( !comp_eat_numexpr( comp, &seed ) || seed == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
    }
    // NT_RANDOMIZESTMT: 0 or 1 branch of numeric expression (the seed)
    if ( !( seed == NODE_NONE ? comp_create_node( comp, pnode, NT_RANDOMIZESTMT, UINT8_C(0), UINT16_C(0), 0 ) :
            comp_create_node( comp, pnode, NT_RANDOMIZESTMT, UINT8_C(1), UINT16_C(0), 0, seed ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_fileopstmt( compiler_t* comp, node_t** pnode ) {
    // fileop-stmt := ( TOK_KILL | TOK_MKDIR | TOK_CHDIR ) str-expr | TOK_RENAME str-expr TOK_TO str-expr |
    //                TOK_SEEK chan-spec TOK_COMMA num-expr .
    uint8_t kind = 0;
    switch ( comp->currtok ) {
        case TOK_KILL:      kind = FOPK_KILL; break;
        case TOK_RENAME:    kind = FOPK_RENAME; break;
        case TOK_MKDIR:     kind = FOPK_MKDIR; break;
        case TOK_CHDIR:     kind = FOPK_CHDIR; break;
        case TOK_SEEK:      kind = FOPK_SEEK; break;
        default:            return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* first = NODE_NONE;
    node_t* second = NODE_NONE;
    if ( kind == FOPK_SEEK ) {
        if ( !comp_eat_chanspec( comp, &first ) || first == NODE_NONE ) {
            comp_error( comp, "Channel '#n' expected" );
            return false;
        }
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Comma ',' expected" );
            return false;
        }
        if ( !comp_eat_numexpr( comp, &second ) || second == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
    } else {
        if ( !comp_eat_strexpr( comp, &first ) || first == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
        if ( kind == FOPK_RENAME ) {
            if ( comp->currtok != TOK_TO || !comp_fetchtok( comp ) ) {
                comp_error( comp, "TO expected" );
                return false;
            }
            if ( !comp_eat_strexpr( comp, &second ) || second == NODE_NONE ) {
                comp_error( comp, "String expression expected" );
                return false;
            }
        }
    }
    /*
        NT_FILEOPSTMT   KILL / RENAME / MKDIR / CHDIR / SEEK statement
            data: 1 byte, FOPK_* kind
            branches: KILL, MKDIR, CHDIR: the name; RENAME: the old and the new name; SEEK: the channel specifier, the position
    */
    bool ok = second == NODE_NONE ? comp_create_node( comp, pnode, NT_FILEOPSTMT, UINT8_C(1), UINT16_C(1), &kind, first ) :
        comp_create_node( comp, pnode, NT_FILEOPSTMT, UINT8_C(2), UINT16_C(1), &kind, first, second );
    if ( !ok || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_addressstmt( compiler_t* comp, node_t** pnode ) {
    // address-stmt := TOK_ADDRESS [ identifier | str-expr ] .
    if ( comp->currtok != TOK_ADDRESS || !comp_fetchtok( comp ) ) {
        return false;
    }
    /*
        NT_ADDRESSSTMT  ADDRESS statement
            data:
                - 1 byte: 0 = no operand (swap with the previous driver), 1 = a string expression branch, 2 = a bare name
                  (the name follows in the data)
            branches:
                - none, or 1 string expression
    */
    node_t* expr = NODE_NONE;
    if ( comp->currtok == TOK_EOL || comp->currtok == TOK_COLON || comp->currtok == TOK_ELSE ) {
        uint8_t kind = 0;
        if ( !comp_create_node( comp, pnode, NT_ADDRESSSTMT, UINT8_C(0), UINT16_C(1), &kind ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( comp->currtok == TOK_NUMIDENT ) {
        size_t len = strlen( comp->param );
        if ( len == 0 || len > 60U ) {
            comp_error( comp, "Driver name expected" );
            return false;
        }
        uint8_t data[64];
        data[0] = 2;
        memcpy( &data[1], comp->param, len );
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( !comp_create_node( comp, pnode, NT_ADDRESSSTMT, UINT8_C(0), (uint16_t)( len + 1U ), data ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( !comp_eat_strexpr( comp, &expr ) || expr == NODE_NONE ) {
        comp_error( comp, "Driver name expected" );
        return false;
    }
    uint8_t kind = 1;
    if ( !comp_create_node( comp, pnode, NT_ADDRESSSTMT, UINT8_C(1), UINT16_C(1), &kind, expr ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

static bool comp_eat_gotokw( compiler_t* comp, uint8_t* ptok );

bool comp_eat_timerstmt( compiler_t* comp, node_t** pnode ) {
    // timer-stmt := ( TOK_AFTER | TOK_EVERY ) ( TOK_OFF [ num-expr ] | num-expr [ TOK_COMMA num-expr ] goto-kw goto-target ) .
    uint8_t flags = 0;
    if ( comp->currtok == TOK_EVERY ) {
        flags |= TMRF_EVERY;
    } else if ( comp->currtok != TOK_AFTER ) {
        return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* delay = NODE_NONE; node_t* timer = NODE_NONE; node_t* target = NODE_NONE;
    if ( comp->currtok == TOK_OFF ) {
        flags |= TMRF_OFF;
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( comp->currtok != TOK_EOL && comp->currtok != TOK_COLON && comp->currtok != TOK_ELSE ) {
            if ( !comp_eat_numexpr( comp, &timer ) || timer == NODE_NONE ) {
                comp_error( comp, "Numeric expression expected" );
                return false;
            }
            flags |= TMRF_TIMER;
        }
    } else {
        if ( !comp_eat_numexpr( comp, &delay ) || delay == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
        if ( comp->currtok == TOK_COMMA ) {
            if ( !comp_fetchtok( comp ) || !comp_eat_numexpr( comp, &timer ) || timer == NODE_NONE ) {
                comp_error( comp, "Numeric expression expected" );
                return false;
            }
            flags |= TMRF_TIMER;
        }
        uint8_t gotok = TOK_EOL;
        if ( !comp_eat_gotokw( comp, &gotok ) ) {
            comp_error( comp, "GOTO or GOSUB expected" );
            return false;
        }
        if ( gotok == TOK_GOTO ) {
            flags |= TMRF_GOTO;
        }
        if ( !comp_eat_gototarget( comp, &target ) || target == NODE_NONE ) {
            comp_error( comp, "Jump target expected" );
            return false;
        }
    }
    /*
        NT_TIMERSTMT    AFTER / EVERY statement
            data:
                - 1 byte of TMRF_* flags
            branches:
                - the delay (numeric expression; not with TMRF_OFF)
                - the timer number (numeric expression; only with TMRF_TIMER)
                - the handler's goto target (not with TMRF_OFF)
    */
    if ( !comp_create_node( comp, pnode, NT_TIMERSTMT, UINT8_C(0), UINT16_C(1), &flags ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    node_t* parts[3] = { delay, timer, target };
    for ( int i=0; i < 3; ++i ) {
        if ( parts[i] != NODE_NONE && !comp_add_branch( comp, *pnode, parts[i] ) ) {
            out_of_memory( comp );
            return false;
        }
    }
    return true;
}

bool comp_eat_filesstmt( compiler_t* comp, node_t** pnode ) {
    // files-stmt := TOK_FILES [ str-expr ] .
    if ( comp->currtok != TOK_FILES || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* strexpr = NODE_NONE;
    if ( comp->currtok != TOK_EOL && comp->currtok != TOK_COLON && comp->currtok != TOK_ELSE ) {
        if ( !comp_eat_strexpr( comp, &strexpr ) || strexpr == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
    }
    /*
        NT_FILESSTMT    FILES statement
            branches:
                - none, or 1 branch of string expression (a directory, a file name or a pattern)
    */
    if ( !( strexpr != NODE_NONE ? comp_create_node( comp, pnode, NT_FILESSTMT, UINT8_C(1), UINT16_C(0), 0, strexpr ) :
            comp_create_node( comp, pnode, NT_FILESSTMT, UINT8_C(0), UINT16_C(0), 0 ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_buildstmt( compiler_t* comp, node_t** pnode ) {
    // build-stmt := TOK_BUILD str-expr [ TOK_COMMA TOK_NUMIDENT ] .       (the identifier is WINDOW or CONSOLE)
    if ( comp->currtok != TOK_BUILD || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* strexpr = NODE_NONE;
    if ( !comp_eat_strexpr( comp, &strexpr ) || strexpr == NODE_NONE ) {
        comp_error( comp, "String expression expected" );
        return false;
    }
    char* kind = 0;
    if ( comp->currtok == TOK_COMMA && comp_fetchtok( comp ) ) {
        if ( comp->currtok != TOK_NUMIDENT ) {
            comp_error( comp, "WINDOW or CONSOLE expected" );
            return false;
        }
        kind = dup_param( comp, comp->param );      // copy before fetching the next token
        if ( !comp_fetchtok( comp ) ) {
            free( kind );
            comp_error( comp, "WINDOW or CONSOLE expected" );
            return false;
        }
    }
    size_t kindlen = kind ? strlen( kind ) : 0;
    if ( kindlen > UINT16_MAX ) {
        free( kind );
        comp_error( comp, "Bad BUILD option" );
        return false;
    }
    /*
        NT_BUILDSTMT    BUILD statement
            data:
                - n bytes of the kind of runtime (optional): WINDOW or CONSOLE (an identifier, not a keyword)
            branches:
                - 1 branch of string expression (the name of the executable)
    */
    bool ok = comp_create_node( comp, pnode, NT_BUILDSTMT, UINT8_C(1), (uint16_t) kindlen, kind ? kind : "", strexpr ) && *pnode != NODE_NONE;
    free( kind );
    if ( !ok ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_byestmt( compiler_t* comp, node_t** pnode ) {
    // bye-stmt := ( TOK_BYE | TOK_QUIT ) [ num-expr ] .
    if ( ( comp->currtok != TOK_BYE && comp->currtok != TOK_QUIT ) || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* code = NODE_NONE;
    if ( comp->currtok != TOK_EOL && comp->currtok != TOK_COLON && comp->currtok != TOK_ELSE ) {
        if ( !comp_eat_numexpr( comp, &code ) || code == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
    }
    /*
        NT_BYESTMT      BYE statement
            branches:
                - none, or 1 branch of numeric expression (the exit code of the process)
    */
    if ( !( code != NODE_NONE ? comp_create_node( comp, pnode, NT_BYESTMT, UINT8_C(1), UINT16_C(0), 0, code ) :
            comp_create_node( comp, pnode, NT_BYESTMT, UINT8_C(0), UINT16_C(0), 0 ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_editstmt( compiler_t* comp, node_t** pnode ) {
    // edit-stmt := TOK_EDIT [ WINDOW | goto-target ] .
    if ( comp->currtok != TOK_EDIT || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* target = NODE_NONE;
    uint8_t window = 0;
    if ( comp->currtok == TOK_NUMIDENT && strcmp( comp->param, "WINDOW" ) == 0 ) {      // EDIT WINDOW: the editor window (a word of its own here, not a label)
        window = 1;
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
    }
    bool hastarget = window == 0 && comp_eat_gototarget( comp, &target ) && target != NODE_NONE;
    /*
        NT_EDITSTMT     EDIT statement
            data:
                - none, or 1 byte with the value 1 for EDIT WINDOW
            branches:
                - none, or 1 branch of goto target (NT_GOTOTARGET: a line number or a label)
    */
    if ( !( hastarget ? comp_create_node( comp, pnode, NT_EDITSTMT, UINT8_C(1), UINT16_C(0), 0, target ) :
            window ? comp_create_node( comp, pnode, NT_EDITSTMT, UINT8_C(0), UINT16_C(1), &window ) :
            comp_create_node( comp, pnode, NT_EDITSTMT, UINT8_C(0), UINT16_C(0), 0 ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

// [ goto-target ] [ TOK_MINUS [ goto-target ] ]: the line range of LIST, DELETE and RENUM
static bool comp_eat_linerange( compiler_t* comp, uint8_t* pflags, node_t** pfirst, node_t** plast ) {
    *pflags = 0; *pfirst = NODE_NONE; *plast = NODE_NONE;
    if ( comp_eat_gototarget( comp, pfirst ) && *pfirst != NODE_NONE ) {
        *pflags |= LISTF_FIRST;
    }
    if ( comp->currtok == TOK_MINUS ) {
        *pflags |= LISTF_RANGE;
        if ( !comp_fetchtok( comp ) ) {
            comp_error( comp, "Line number or label expected" );
            return false;
        }
        if ( comp_eat_gototarget( comp, plast ) && *plast != NODE_NONE ) {
            *pflags |= LISTF_LAST;
        }
    }
    return true;
}

// creates a node with a flags byte and the range targets (and optionally one more branch) as branches
static bool comp_make_rangenode( compiler_t* comp, node_t** pnode, uint8_t nodetype, uint8_t flags, node_t* first,
    node_t* last, node_t* extra ) {
    if ( !comp_create_node( comp, pnode, nodetype, UINT8_C(0), UINT16_C(1), &flags ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    if ( ( first != NODE_NONE && !comp_add_branch( comp, *pnode, first ) ) ||
         ( last  != NODE_NONE && !comp_add_branch( comp, *pnode, last ) ) ||
         ( extra != NODE_NONE && !comp_add_branch( comp, *pnode, extra ) ) ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_liststmt( compiler_t* comp, node_t** pnode ) {
    // list-stmt := TOK_LIST [ chan-spec [ TOK_COMMA ] ] [ goto-target ] [ TOK_MINUS [ goto-target ] ] .
    if ( comp->currtok != TOK_LIST || !comp_fetchtok( comp ) ) {
        return false;
    }
    uint8_t flags = 0; node_t* first = NODE_NONE; node_t* last = NODE_NONE; node_t* chan = NODE_NONE;
    /*
        NT_LISTSTMT     LIST statement
            data:
                - 1 byte of flags: LISTF_FIRST, LISTF_LAST (the targets that are present), LISTF_RANGE (minus given), LISTF_CHAN (a channel)
            branches:
                - the channel specifier (NT_CHANSPEC) if LISTF_CHAN, then the start target if LISTF_FIRST, then the end target if LISTF_LAST (NT_GOTOTARGET)
    */
    if ( comp->currtok == TOK_LATTICE ) {
        if ( !comp_eat_chanspec( comp, &chan ) || chan == NODE_NONE ) {
            return false;
        }
        if ( comp->currtok == TOK_COMMA && !comp_fetchtok( comp ) ) {
            return false;
        }
    }
    if ( !comp_eat_linerange( comp, &flags, &first, &last ) ) {
        return false;
    }
    if ( chan != NODE_NONE ) {
        flags |= LISTF_CHAN;            // (comp_eat_linerange starts with no flags)
    }
    if ( !comp_make_rangenode( comp, pnode, NT_LISTSTMT, flags, chan, NODE_NONE, NODE_NONE ) ) {
        return false;
    }
    if ( ( first != NODE_NONE && !comp_add_branch( comp, *pnode, first ) ) || ( last != NODE_NONE && !comp_add_branch( comp, *pnode, last ) ) ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_deletestmt( compiler_t* comp, node_t** pnode ) {
    // delete-stmt := TOK_DELETE ( goto-target [ TOK_MINUS [ goto-target ] ] | TOK_MINUS goto-target ) .
    if ( comp->currtok != TOK_DELETE || !comp_fetchtok( comp ) ) {
        return false;
    }
    uint8_t flags = 0; node_t* first = NODE_NONE; node_t* last = NODE_NONE;
    /*
        NT_DELETESTMT   DELETE statement (same layout as NT_LISTSTMT; at least one target is present)
    */
    if ( !comp_eat_linerange( comp, &flags, &first, &last ) ) {
        return false;
    }
    if ( ( flags & ( LISTF_FIRST | LISTF_LAST ) ) == 0 ) {
        comp_error( comp, "Line number or label expected" );
        return false;
    }
    return comp_make_rangenode( comp, pnode, NT_DELETESTMT, flags, first, last, NODE_NONE );
}

bool comp_eat_renumstmt( compiler_t* comp, node_t** pnode ) {
    // renum-stmt := TOK_RENUM [ goto-target ] [ TOK_MINUS [ goto-target ] ] [ TOK_COMMA num-expr ] .
    if ( comp->currtok != TOK_RENUM || !comp_fetchtok( comp ) ) {
        return false;
    }
    uint8_t flags = 0; node_t* first = NODE_NONE; node_t* last = NODE_NONE;
    if ( !comp_eat_linerange( comp, &flags, &first, &last ) ) {
        return false;
    }
    node_t* step = NODE_NONE;
    if ( comp->currtok == TOK_COMMA ) {
        if ( !comp_fetchtok( comp ) || !comp_eat_numexpr( comp, &step ) || step == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
        flags |= LISTF_STEP;
    }
    /*
        NT_RENUMSTMT    RENUM statement
            data:
                - 1 byte of flags: LISTF_FIRST, LISTF_LAST, LISTF_RANGE as for LIST, LISTF_STEP (step present)
            branches:
                - the start target if LISTF_FIRST, the end target if LISTF_LAST (NT_GOTOTARGET),
                  then the step (numeric expression) if LISTF_STEP
    */
    return comp_make_rangenode( comp, pnode, NT_RENUMSTMT, flags, first, last, step );
}

bool comp_eat_newstmt( compiler_t* comp, node_t** pnode ) {
    // new-stmt := TOK_NEW .
    if ( comp->currtok != TOK_NEW || !comp_fetchtok( comp ) ) {
        return false;
    }
    // NT_NEWSTMT      NEW statement (no data, no branches)
    if ( !comp_create_node( comp, pnode, NT_NEWSTMT, UINT8_C(0), UINT16_C(0), 0 ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_monitorstmt( compiler_t* comp, node_t** pnode ) {
    // monitor-stmt := TOK_MONITOR .
    if ( comp->currtok != TOK_MONITOR || !comp_fetchtok( comp ) ) {
        return false;
    }
    // NT_MONITORSTMT  MONITOR statement (no data, no branches)
    if ( !comp_create_node( comp, pnode, NT_MONITORSTMT, UINT8_C(0), UINT16_C(0), 0 ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_soundstmt( compiler_t* comp, node_t** pnode ) {
    // sound-stmt := TOK_SOUND num-expr TOK_COMMA num-expr TOK_COMMA num-expr [ TOK_COMMA num-expr [ TOK_COMMA num-expr ] ] |
    //               TOK_SOUND TOK_OFF [ num-expr ] | TOK_SOUND TOK_SYNC num-expr { TOK_COMMA num-expr } |
    //               TOK_PLAY str-expr { TOK_COMMA str-expr } | TOK_WAVE num-expr TOK_COMMA num-expr | TOK_TEMPO num-expr |
    //               ( TOK_PITCH | TOK_VOLUME ) num-expr TOK_COMMA num-expr |
    //               TOK_ENVELOPE num-expr [ TOK_COMMA num-expr TOK_COMMA num-expr TOK_COMMA num-expr TOK_COMMA num-expr ] |
    //               ( TOK_VIBRATO | TOK_TREMOLO ) num-expr TOK_COMMA num-expr TOK_COMMA num-expr |
    //               TOK_SFX num-expr TOK_COMMA str-expr | TOK_SFX num-expr [ TOK_COMMA num-expr ] |
    //               TOK_INSTRUMENT num-expr [ TOK_COMMA str-expr ] | TOK_CUTOFF num-expr TOK_COMMA num-expr [ TOK_COMMA num-expr ] |
    //               TOK_PAN num-expr TOK_COMMA num-expr .
    uint8_t tok = comp->currtok;
    if ( tok != TOK_SOUND && tok != TOK_PLAY && tok != TOK_WAVE && tok != TOK_TEMPO && tok != TOK_PITCH && tok != TOK_VOLUME &&
         tok != TOK_ENVELOPE && tok != TOK_VIBRATO && tok != TOK_TREMOLO && tok != TOK_SFX && tok != TOK_INSTRUMENT && tok != TOK_CUTOFF && tok != TOK_PAN ) {
        return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    uint8_t kind = SNDK_SOUND; int minargs = 3, maxargs = 5;
    bool strargs = false, optional = false;
    switch ( tok ) {
        case TOK_SOUND:
            if ( comp->currtok == TOK_OFF ) {
                kind = SNDK_OFF; minargs = 0; maxargs = 1; optional = true;
                comp_fetchtok( comp );
            } else if ( comp->currtok == TOK_SYNC ) {
                kind = SNDK_SYNC; minargs = 1; maxargs = SND_NCHAN;
                comp_fetchtok( comp );
            }
            break;
        case TOK_PLAY:      kind = SNDK_PLAY; minargs = 1; maxargs = SND_MAXVOICES; strargs = true; break;
        case TOK_WAVE:      kind = SNDK_WAVE; minargs = maxargs = 2; break;
        case TOK_TEMPO:     kind = SNDK_TEMPO; minargs = maxargs = 1; break;
        case TOK_PITCH:     kind = SNDK_PITCH; minargs = maxargs = 2; break;
        case TOK_VOLUME:    kind = SNDK_VOLUME; minargs = maxargs = 2; break;
        case TOK_ENVELOPE:  kind = SNDK_ENVELOPE; minargs = 1; maxargs = 5; break;
        case TOK_VIBRATO:   kind = SNDK_VIBRATO; minargs = maxargs = 3; break;
        case TOK_TREMOLO:   kind = SNDK_TREMOLO; minargs = maxargs = 3; break;
        case TOK_SFX:       kind = SNDK_SFXPLAY; minargs = 1; maxargs = 2; break;
        case TOK_INSTRUMENT: kind = SNDK_INSTRESET; minargs = 1; maxargs = 2; break;
        case TOK_CUTOFF:    kind = SNDK_CUTOFF; minargs = 2; maxargs = 3; break;
        case TOK_PAN:       kind = SNDK_PAN; minargs = maxargs = 2; break;
        default:            break;
    }
    /*
        NT_SOUNDSTMT    SOUND / PLAY / WAVE / TEMPO / PITCH / ... / SFX statement
            data:
                - 1 byte of SNDK_* (what the statement is)
            branches:
                - the argument expressions (numeric, or string for PLAY and the second one of SFX n, a$): the number
                  depends on the kind (see nodetype.h)
    */
    if ( !comp_create_node( comp, pnode, NT_SOUNDSTMT, UINT8_C(0), UINT16_C(1), &kind ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    int n = 0;
    while ( n < maxargs ) {
        if ( n > 0 ) {
            if ( comp->currtok != TOK_COMMA ) {
                break;
            }
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
        }
        node_t* arg = NODE_NONE;
        bool got = false;
        if ( tok == TOK_SFX && n == 1 ) {       // SFX n, a$ defines an effect, SFX n, ch plays it
            got = comp_eat_strexpr( comp, &arg ) && arg != NODE_NONE;
            if ( got ) {
                (*pnode)->data[0] = SNDK_SFXDEF;
                kind = SNDK_SFXDEF;
            }
        }
        if ( tok == TOK_INSTRUMENT && n == 1 ) {    // INSTRUMENT n, a$ defines an instrument, INSTRUMENT n restores the factory one
            got = comp_eat_strexpr( comp, &arg ) && arg != NODE_NONE;
            if ( got ) {
                (*pnode)->data[0] = SNDK_INSTDEF;
                kind = SNDK_INSTDEF;
            }
        }
        if ( !got ) {
            got = strargs ? comp_eat_strexpr( comp, &arg ) : comp_eat_numexpr( comp, &arg );
        }
        if ( !got || arg == NODE_NONE ) {
            if ( optional && n == 0 ) {
                break;
            }
            comp_error( comp, strargs ? "String expression expected" : "Numeric expression expected" );
            return false;
        }
        if ( !comp_add_branch( comp, *pnode, arg ) ) {
            out_of_memory( comp );
            return false;
        }
        ++n;
    }
    if ( n < minargs || ( kind == SNDK_ENVELOPE && n != 1 && n != 5 ) ) {
        comp_error( comp, "Comma ',' expected" );
        return false;
    }
    return true;
}

bool comp_eat_errorstmt( compiler_t* comp, node_t** pnode ) {
    // error-stmt := ERROR num-expr .       (ERROR is an extension word)
    if ( comp->currtok != TOK_XFUNC || comp->currext != XF_ERROR || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* number = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &number ) || number == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    // NT_ERRORSTMT    ERROR statement (no data, 1 branch of numeric expression: the error number 1..255)
    if ( !comp_create_node( comp, pnode, NT_ERRORSTMT, UINT8_C(1), UINT16_C(0), 0, number ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_framestmt( compiler_t* comp, node_t** pnode ) {
    // frame-stmt := FRAME [ num-expr ] .       (FRAME is an extension word)
    if ( comp->currtok != TOK_XFUNC || comp->currext != XF_FRAME || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* count = NODE_NONE;
    if ( comp->currtok != TOK_EOL && comp->currtok != TOK_COLON && comp->currtok != TOK_ELSE ) {
        if ( !comp_eat_numexpr( comp, &count ) || count == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
    }
    // NT_FRAMESTMT    FRAME statement (no data; no branch or 1 branch of numeric expression: the number of frames, 1 by default)
    if ( !( count != NODE_NONE ? comp_create_node( comp, pnode, NT_FRAMESTMT, UINT8_C(1), UINT16_C(0), 0, count ) :
            comp_create_node( comp, pnode, NT_FRAMESTMT, UINT8_C(0), UINT16_C(0), 0 ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_clipstmt( compiler_t* comp, node_t** pnode ) {
    // clip-stmt := CLIPBOARD str-expr .       (CLIPBOARD is an extension word; CLIPBOARD$ is the function)
    if ( comp->currtok != TOK_XFUNC || comp->currext != XF_CLIPBOARD ) {
        return false;
    }
    comp_push_context( comp );
    if ( !comp_fetchtok( comp ) || comp->currtok == TOK_STRING ) {
        comp_pop_context( comp );               // CLIPBOARD$: the function
        return false;
    }
    comp_commit_context( comp );
    node_t* text = NODE_NONE;
    if ( !comp_eat_strexpr( comp, &text ) || text == NODE_NONE ) {
        comp_error( comp, "String expression expected" );
        return false;
    }
    if ( !comp_create_node( comp, pnode, NT_CLIPSTMT, UINT8_C(1), UINT16_C(0), 0, text ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_writefilestmt( compiler_t* comp, node_t** pnode ) {
    // writefile-stmt := WRITEFILE str-expr TOK_COMMA str-expr [ TOK_COMMA num-expr ] .       (WRITEFILE is an extension word)
    if ( comp->currtok != TOK_XFUNC || comp->currext != XF_WRITEFILE || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* name = NODE_NONE; node_t* text = NODE_NONE; node_t* app = NODE_NONE;
    if ( !comp_eat_strexpr( comp, &name ) || name == NODE_NONE ) {
        comp_error( comp, "String expression expected" );
        return false;
    }
    if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) || !comp_eat_strexpr( comp, &text ) || text == NODE_NONE ) {
        comp_error( comp, "String expression expected" );
        return false;
    }
    if ( comp->currtok == TOK_COMMA ) {
        if ( !comp_fetchtok( comp ) || !comp_eat_numexpr( comp, &app ) || app == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
    }
    if ( !( app != NODE_NONE ? comp_create_node( comp, pnode, NT_WRITEFILESTMT, UINT8_C(3), UINT16_C(0), 0, name, text, app ) :
            comp_create_node( comp, pnode, NT_WRITEFILESTMT, UINT8_C(2), UINT16_C(0), 0, name, text ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_sortstmt( compiler_t* comp, node_t** pnode ) {
    // sort-stmt := SORT empty-array-ref [ TOK_COMMA num-expr [ TOK_COMMA num-expr [ TOK_COMMA num-expr ] ] ] .       (SORT is an extension word)
    if ( comp->currtok != TOK_XFUNC || comp->currext != XF_SORT || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* kids[4] = { NODE_NONE, NODE_NONE, NODE_NONE, NODE_NONE };
    if ( !comp_eat_emptyarrayref( comp, &kids[0] ) || kids[0] == NODE_NONE ) {
        comp_error( comp, "Array reference expected" );
        return false;
    }
    int n = 1;
    while ( n < 4 && comp->currtok == TOK_COMMA ) {
        if ( !comp_fetchtok( comp ) || !comp_eat_numexpr( comp, &kids[n] ) || kids[n] == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
        ++n;
    }
    bool ok = n == 1 ? comp_create_node( comp, pnode, NT_SORTSTMT, UINT8_C(1), UINT16_C(0), 0, kids[0] ) :
              n == 2 ? comp_create_node( comp, pnode, NT_SORTSTMT, UINT8_C(2), UINT16_C(0), 0, kids[0], kids[1] ) :
              n == 3 ? comp_create_node( comp, pnode, NT_SORTSTMT, UINT8_C(3), UINT16_C(0), 0, kids[0], kids[1], kids[2] ) :
                       comp_create_node( comp, pnode, NT_SORTSTMT, UINT8_C(4), UINT16_C(0), 0, kids[0], kids[1], kids[2], kids[3] );
    if ( !ok || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

// the NT_EMPTYARRAYREF node of an array that is declared already (varnode: the base variable reference)
static bool comp_arrayref_of( compiler_t* comp, node_t* varnode, node_t** pnode ) {
    if ( ( varnode->type != NT_NUMBASEVARREF && varnode->type != NT_STRBASEVARREF ) || varnode->datalen < UINT16_C(2) ) {
        comp_error( comp, "Internal error (base variable reference expected)" );
        return false;
    }
    uint8_t vartype = VARTYPEF_ARRAY | ( varnode->data[0] & VARTYPEM_BASE );
    uint16_t varoffs = VAROFFS_NONE;
    if ( !vmem_lookup_var( &comp->rt->varmem, vartype, comp_node_name( comp, varnode, 1U ), &varoffs ) || varoffs == VAROFFS_NONE ) {
        comp_error( comp, "Undefined variable" );
        return false;
    }
    uint8_t data[3] = { vartype, (uint8_t)( varoffs >> UINT8_C(8) ), (uint8_t) varoffs };
    if ( !comp_create_node( comp, pnode, NT_EMPTYARRAYREF, UINT8_C(0), UINT16_C(3), data ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_redimstmt( compiler_t* comp, node_t** pnode ) {
    // redim-stmt := REDIM any-base-var-ref TOK_LPAREN num-expr-list TOK_RPAREN .       (REDIM is an extension word)
    if ( comp->currtok != TOK_XFUNC || comp->currext != XF_REDIM || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* varnode = NODE_NONE; node_t* aref = NODE_NONE; node_t* sizes = NODE_NONE;
    if ( !comp_eat_anybasevarref( comp, &varnode ) || varnode == NODE_NONE ) {
        comp_error( comp, "Array name expected" );
        return false;
    }
    if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Opening parenthesis '(' expected" );
        return false;
    }
    if ( !comp_eat_numexlist( comp, &sizes ) || sizes == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Closing parenthesis ')' expected" );
        return false;
    }
    if ( !comp_arrayref_of( comp, varnode, &aref ) ) {
        return false;
    }
    if ( !comp_create_node( comp, pnode, NT_REDIMSTMT, UINT8_C(2), UINT16_C(0), 0, aref, sizes ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_optionstmt( compiler_t* comp, node_t** pnode ) {
    // option-stmt := OPTION BASE [ empty-array-ref TOK_COMMA ] int-const .       (OPTION is an extension word, BASE a plain word)
    if ( comp->currtok != TOK_XFUNC || comp->currext != XF_OPTION || !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( comp->currtok != TOK_NUMIDENT || comp->param == 0 || strcmp( comp->param, "BASE" ) != 0 || !comp_fetchtok( comp ) ) {
        comp_error( comp, "BASE expected after OPTION" );
        return false;
    }
    node_t* aref = NODE_NONE;
    if ( comp->currtok == TOK_NUMIDENT || comp->currtok == TOK_INTIDENT || comp->currtok == TOK_STRIDENT ) {
        if ( !comp_eat_emptyarrayref( comp, &aref ) || aref == NODE_NONE ) {
            return false;
        }
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Comma ',' expected" );
            return false;
        }
    }
    bool neg = false;
    if ( comp->currtok == TOK_MINUS ) {
        neg = true;
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
    }
    node_t* lit = NODE_NONE;
    if ( !comp_eat_numlit( comp, &lit ) || lit == NODE_NONE || lit->type != NT_NUMLIT || lit->datalen != UINT16_C(8) ) {
        comp_error( comp, "Integer constant expected" );
        return false;
    }
    double v = comp_extract_float( lit->data, 0 );
    if ( neg ) {
        v = -v;
    }
    if ( !( v >= -1000000000.0 && v <= 1000000000.0 ) || v != (double)(int32_t) v ) {
        comp_error( comp, "Integer constant expected" );
        return false;
    }
    uint32_t u = (uint32_t)(int32_t) v;
    uint8_t ud[4] = { (uint8_t)( u >> 24 ), (uint8_t)( u >> 16 ), (uint8_t)( u >> 8 ), (uint8_t) u };
    if ( aref == NODE_NONE ) {      // the arrays declared from now on (done now: DIM creates the arrays when it is compiled)
        comp->rt->varmem.defbase = (int32_t) v;
    }
    if ( !( aref != NODE_NONE ? comp_create_node( comp, pnode, NT_OPTIONSTMT, UINT8_C(1), UINT16_C(4), ud, aref ) :
            comp_create_node( comp, pnode, NT_OPTIONSTMT, UINT8_C(0), UINT16_C(0), 0 ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_toolstmt( compiler_t* comp, node_t** pnode ) {
    // tool-stmt := TOOL str-expr [ TOK_COMMA str-expr ] .       (TOOL is an extension word)
    if ( comp->currtok != TOK_XFUNC || comp->currext != XF_TOOL || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* name = NODE_NONE;
    if ( !comp_eat_strexpr( comp, &name ) || name == NODE_NONE ) {
        comp_error( comp, "String expression expected" );
        return false;
    }
    node_t* arg = NODE_NONE;
    if ( comp->currtok == TOK_COMMA ) {
        if ( !comp_fetchtok( comp ) || !comp_eat_strexpr( comp, &arg ) || arg == NODE_NONE ) {
            comp_error( comp, "String expression expected" );
            return false;
        }
    }
    // NT_TOOLSTMT  TOOL statement (no data; 1 branch of string expression: the tool's name, or 2: the name and the argument)
    if ( !( arg != NODE_NONE ? comp_create_node( comp, pnode, NT_TOOLSTMT, UINT8_C(2), UINT16_C(0), 0, name, arg ) :
            comp_create_node( comp, pnode, NT_TOOLSTMT, UINT8_C(1), UINT16_C(0), 0, name ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_joystmt( compiler_t* comp, node_t** pnode ) {
    // joy-stmt := JOY DEADZONE num-expr .       (JOY is an extension word; with a parenthesis it is the function)
    if ( comp->currtok != TOK_XFUNC || comp->currext != XF_JOY ) {
        return false;
    }
    comp_push_context( comp );
    if ( !comp_fetchtok( comp ) || comp->currtok != TOK_NUMIDENT || strcmp( comp->param, "DEADZONE" ) != 0 ) {
        comp_pop_context( comp );
        return false;
    }
    comp_commit_context( comp );
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* value = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &value ) || value == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    // NT_JOYSTMT      JOY statement (data: 1 byte of kind, 1 = DEADZONE; 1 branch of numeric expression)
    uint8_t kind = 1;
    if ( !comp_create_node( comp, pnode, NT_JOYSTMT, UINT8_C(1), UINT16_C(1), &kind, value ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_waitstmt( compiler_t* comp, node_t** pnode ) {
    // wait-stmt := TOK_WAIT num-expr .
    if ( comp->currtok != TOK_WAIT || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* ticks = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &ticks ) || ticks == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    // NT_WAITSTMT     WAIT statement (no data, 1 branch of numeric expression: the time in 1/60 seconds)
    if ( !comp_create_node( comp, pnode, NT_WAITSTMT, UINT8_C(1), UINT16_C(0), 0, ticks ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_clearstmt( compiler_t* comp, node_t** pnode ) {
    // clear-stmt := TOK_CLEAR [ clear-item { TOK_COMMA clear-item } ] .       clear-item := any-base-var-ref [ TOK_LPAREN TOK_RPAREN ] .
    if ( comp->currtok != TOK_CLEAR || !comp_fetchtok( comp ) ) {
        return false;
    }
    // NT_CLEARSTMT    CLEAR statement (no branches; data: 3 bytes for each variable of the list - the type and the variable number - or none: everything)
    uint8_t items[ 3U * 64U ]; uint16_t n = 0;
    while ( comp->currtok == TOK_NUMIDENT || comp->currtok == TOK_STRIDENT || comp->currtok == TOK_INTIDENT ) {
        node_t* varnode = NODE_NONE;
        if ( !comp_eat_anybasevarref( comp, &varnode ) || varnode == NODE_NONE ) {
            return false;
        }
        bool isarray = false;
        if ( comp->currtok == TOK_LPAREN ) {
            if ( !comp_fetchtok( comp ) || comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
                comp_error( comp, "Closing parenthesis ')' expected" );
                return false;
            }
            isarray = true;
        }
        if ( ( varnode->type != NT_NUMBASEVARREF && varnode->type != NT_STRBASEVARREF ) || varnode->datalen < UINT16_C(2) ) {
            comp_error( comp, "Internal error (base variable reference expected)" );
            return false;
        }
        uint8_t vartype = ( isarray ? VARTYPEF_ARRAY : UINT8_C(0) ) | ( varnode->data[0] & VARTYPEM_BASE );
        uint16_t varoffs = VAROFFS_NONE;
        if ( !vmem_lookup_var( &comp->rt->varmem, vartype, comp_node_name( comp, varnode, 1U ), &varoffs ) || varoffs == VAROFFS_NONE ) {
            if ( isarray ) {
                comp_error( comp, "Undefined variable" );
                return false;
            }
        } else if ( n < 64U ) {         // (a variable that does not exist has nothing to clear)
            items[ n * 3U ] = vartype;
            items[ n * 3U + 1U ] = (uint8_t)( varoffs >> UINT8_C(8) );
            items[ n * 3U + 2U ] = (uint8_t) varoffs;
            ++n;
        } else {
            comp_error( comp, "Too many variables" );
            return false;
        }
        if ( comp->currtok != TOK_COMMA ) {
            break;
        }
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
    }
    uint16_t datalen = (uint16_t)( n * 3U );
    if ( !comp_create_node( comp, pnode, NT_CLEARSTMT, UINT8_C(0), datalen, items ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_progstmt( compiler_t* comp, node_t** pnode ) {
    // prog-stmt := load-stmt | run-stmt | merge-stmt | chain-stmt | files-stmt | build-stmt | bye-stmt | open-stmt | close-stmt | address-stmt | timer-stmt | list-stmt | new-stmt | clear-stmt | delete-stmt | renum-stmt | edit-stmt | monitor-stmt |
    //              sound-stmt | wait-stmt .
    // [ NT_PROGSTMT - not generated ]
    if ( comp_eat_loadstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_runstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_mergestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_chainstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_filesstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_buildstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_byestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_openstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_closestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_addressstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_fileopstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_recordstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_gfxstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_randomizestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_anglestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_designstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_timerstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_liststmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_newstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_clearstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_deletestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_renumstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_editstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_monitorstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_soundstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_waitstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_errorstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_joystmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_framestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_clipstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_toolstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_sortstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_writefilestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_redimstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_optionstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_librarystmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_librariesstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

bool comp_eat_chanspec( compiler_t* comp, node_t** pnode ) {
    // chan-spec := TOK_LATTICE num-expr .
    if ( comp->currtok != TOK_LATTICE || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* numexpr = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &numexpr ) || numexpr == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    /*
        NT_CHANSPEC     channel specifier
            branches:
                - 1 branch of numeric expression
    */
    if ( !comp_create_node( comp, pnode, NT_CHANSPEC, UINT8_C(1), UINT16_C(0), 0, numexpr ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_printsep( compiler_t* comp, node_t** pnode ) {
    // print-sep := TOK_COMMA | TOK_SEMIC .
    uint8_t tok = comp->currtok;
    if ( tok != TOK_COMMA && tok != TOK_SEMIC ) {
        return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    /*
        NT_PRINTSEP     print separator
            data:
                - 1 byte of separator token
    */
    if ( !comp_create_node( comp, pnode, NT_PRINTSEP, UINT8_C(0), UINT16_C(1), &tok ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_printarg( compiler_t* comp, node_t** pnode ) {
    // print-arg := ( expr | AT TOK_LPAREN num-expr TOK_COMMA num-expr TOK_RPAREN ) [ print-sep ] .       (AT is an extension word)
    node_t* expr = NODE_NONE;
    if ( comp->currtok == TOK_XFUNC && comp->currext == XF_AT ) {
        // AT ( x, y ): moves the cursor like LOCATE x, y; prints nothing, and the separator after it changes nothing
        if ( !comp_fetchtok( comp ) || comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Opening parenthesis '(' expected" );
            return false;
        }
        node_t *ax = NODE_NONE, *ay = NODE_NONE;
        if ( !comp_eat_numexpr( comp, &ax ) || ax == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Comma ',' expected" );
            return false;
        }
        if ( !comp_eat_numexpr( comp, &ay ) || ay == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
        uint8_t atdata[2] = { (uint8_t)( GFXOP_LOCATE >> UINT8_C(8) ), (uint8_t) GFXOP_LOCATE };
        if ( !comp_create_node( comp, &expr, NT_GFXSTMT, UINT8_C(0), UINT16_C(2), atdata ) || expr == NODE_NONE ||
             !comp_add_branch( comp, expr, ax ) || !comp_add_branch( comp, expr, ay ) ) {
            out_of_memory( comp );
            return false;
        }
    } else if ( !comp_eat_expr( comp, &expr ) || expr == NODE_NONE ) {
        return false;
    }
    node_t* sep = NODE_NONE;
    comp_eat_printsep( comp, &sep );
    /*
        NT_PRINTARG     print argument
            branches:
                - 1 branch of expression
                - 1 optional branch of separator
    */
    if ( !comp_create_node( comp, pnode, NT_PRINTARG, UINT8_C(2), UINT16_C(0), 0, expr, sep ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_printarglist( compiler_t* comp, node_t** pnode ) {
    // print-arg-list := print-arg { print-arg } .
    /*
        NT_PRINTARGLIST     print argument
            branches:
                - 2 or more branches of print arguments
            immediate processing:
                - generated only if there's more than one print argument
    */
    return comp_eat_list( comp, pnode, NT_PRINTARGLIST, comp_eat_printarg, TOK_EOL, "PRINT argument expected" );
}

bool comp_eat_printstmt( compiler_t* comp, node_t** pnode ) {
    // print-stmt := ( TOK_PRINT | TOK_WRITE ) [ chan-spec TOK_COMMA ] [ print-arg-list ] .
    uint8_t writemode = comp->currtok == TOK_WRITE ? 1 : 0;       // WRITE: strings in quotes, items separated by commas
    if ( ( comp->currtok != TOK_PRINT && comp->currtok != TOK_WRITE ) || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* chan = NODE_NONE;
    if ( comp_eat_chanspec( comp, &chan ) && chan != NODE_NONE ) {
        if ( comp->currtok == TOK_EOL || comp->currtok == TOK_COLON || comp->currtok == TOK_ELSE ) {
            // PRINT #n alone: just a newline
        } else if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Comma ',' expected" );
            return false;
        }
    }
    // PRINT [#n,] USING format$ ; list   (USING is an extension word)
    node_t* fmt = NODE_NONE;
    uint8_t pdata[2] = { writemode, 0 };
    if ( !writemode && comp->currtok == TOK_XFUNC && comp->currext == XF_USING ) {
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( !comp_eat_expr( comp, &fmt ) || fmt == NODE_NONE ) {
            comp_error( comp, "Format string expected after USING" );
            return false;
        }
        if ( comp->currtok != TOK_SEMIC && comp->currtok != TOK_COMMA ) {
            comp_error( comp, "Semicolon ';' expected after the USING format" );
            return false;
        }
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        pdata[1] = 1;
    }
    node_t* args = NODE_NONE;
    comp_eat_printarglist( comp, &args );
    /*
        NT_PRINTSTMT    print statement
            data:
                - none, or 2 bytes: 1 for WRITE, 1 for USING
            branches:
                - 1 optional branch of channel info
                - 1 optional branch of the PRINT USING format (a string expression)
                - 1 optional branch of print argument list
    */
    if ( !comp_create_node( comp, pnode, NT_PRINTSTMT, UINT8_C(3), ( writemode || pdata[1] ) ? UINT16_C(2) : UINT16_C(0), pdata, chan, fmt, args ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

// stores a number in the 8 data bytes of a NT_NUMLIT node (big endian)
static void comp_set_numlit( uint8_t* data, double val ) {
    union {
        uint64_t    ui64;
        double      dbl;
    } u;
    u.dbl = val;
    for ( unsigned i=0; i < 8U; ++i ) {
        data[i] = (uint8_t)( u.ui64 >> ( 8U * ( 7U - i ) ) );
    }
}

// data-item := [ TOK_PLUS | TOK_MINUS ] num-lit | TOK_STRLIT .
static bool comp_eat_dataitem( compiler_t* comp, node_t** pnode ) {
    bool negate = false, signd = false;
    if ( comp->currtok == TOK_PLUS || comp->currtok == TOK_MINUS ) {
        negate = comp->currtok == TOK_MINUS;
        signd = true;
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
    }
    if ( comp_eat_numlit( comp, pnode ) && *pnode != NODE_NONE ) {
        if ( negate ) {
            comp_set_numlit( (*pnode)->data, -comp_extract_float( (*pnode)->data, 0 ) );
        }
        return true;
    }
    if ( signd ) {
        comp_error( comp, "Number expected after sign" );
        return false;
    }
    if ( comp->currtok != TOK_STRLIT ) {
        return false;
    }
    return comp_eat_strlit( comp, pnode ) && *pnode != NODE_NONE;
}

bool comp_eat_datastmt( compiler_t* comp, node_t** pnode ) {
    // data-stmt := TOK_DATA data-item { TOK_COMMA data-item } .
    if ( comp->currtok != TOK_DATA || !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( !comp_create_node( comp, pnode, NT_DATASTMT, UINT8_C(0), UINT16_C(0), 0 ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    for (;;) {
        node_t* item = NODE_NONE;
        if ( !comp_eat_dataitem( comp, &item ) || item == NODE_NONE ) {
            comp_error( comp, "Data item expected" );
            return false;
        }
        if ( !comp_add_branch( comp, *pnode, item ) ) {
            out_of_memory( comp );
            return false;
        }
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            break;
        }
    }
    return true;
}

bool comp_eat_readstmt( compiler_t* comp, node_t** pnode ) {
    // read-stmt := TOK_READ ( num-var-ref | str-var-ref ) { TOK_COMMA ( num-var-ref | str-var-ref ) } .
    if ( comp->currtok != TOK_READ || !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( !comp_create_node( comp, pnode, NT_READSTMT, UINT8_C(0), UINT16_C(0), 0 ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    for (;;) {
        node_t* ref = NODE_NONE;
        if ( !( comp_eat_numvarref( comp, &ref ) && ref != NODE_NONE ) && !( comp_eat_strvarref( comp, &ref ) && ref != NODE_NONE ) ) {
            comp_error( comp, "Variable expected" );
            return false;
        }
        if ( !comp_add_branch( comp, *pnode, ref ) ) {
            out_of_memory( comp );
            return false;
        }
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            break;
        }
    }
    return true;
}

bool comp_eat_restorestmt( compiler_t* comp, node_t** pnode ) {
    // restore-stmt := TOK_RESTORE [ goto-target ] .
    if ( comp->currtok != TOK_RESTORE || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* target = NODE_NONE;
    bool hastarget = comp_eat_gototarget( comp, &target ) && target != NODE_NONE;
    if ( !( hastarget ? comp_create_node( comp, pnode, NT_RESTORESTMT, UINT8_C(1), UINT16_C(0), 0, target ) :
            comp_create_node( comp, pnode, NT_RESTORESTMT, UINT8_C(0), UINT16_C(0), 0 ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

// input-var := num-var-ref | str-var-ref .
static bool comp_eat_inputvars( compiler_t* comp, node_t* stmt, const char* what ) {
    for (;;) {
        node_t* ref = NODE_NONE;
        if ( !( comp_eat_numvarref( comp, &ref ) && ref != NODE_NONE ) && !( comp_eat_strvarref( comp, &ref ) && ref != NODE_NONE ) ) {
            comp_error( comp, what );
            return false;
        }
        if ( !comp_add_branch( comp, stmt, ref ) ) {
            out_of_memory( comp );
            return false;
        }
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            return true;
        }
    }
}

bool comp_eat_inputstmt( compiler_t* comp, node_t** pnode ) {
    // input-stmt := [ TOK_LINE ] TOK_INPUT [ chan-spec TOK_COMMA ] [ str-lits ( TOK_SEMIC | TOK_COMMA ) ] input-var { TOK_COMMA input-var } .
    /*
        NT_INPUTSTMT        INPUT statement
            data:
                - 1 byte of flags: INPUTF_CHAN (channel branch present), INPUTF_PROMPT (prompt branch present),
                  INPUTF_NOQUEST (the prompt was followed by a comma: no "? " is shown)
            branches:
                - optional branch of channel info (NT_CHANSPEC)
                - optional branch of prompt (NT_STRLITS or NT_STRLIT)
                - 1 or more branches of variable references (NT_NUMVARREF or NT_STRVARREF)
    */
    uint8_t flags = 0;
    if ( comp->currtok == TOK_LINE ) {          // LINE INPUT [#n,] ["prompt";] string-variable
        if ( !comp_fetchtok( comp ) || comp->currtok != TOK_INPUT ) {
            comp_error( comp, "INPUT expected after LINE" );
            return false;
        }
        flags |= INPUTF_LINE | INPUTF_NOQUEST;
    }
    if ( comp->currtok != TOK_INPUT || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* chan = NODE_NONE;
    if ( comp_eat_chanspec( comp, &chan ) && chan != NODE_NONE ) {
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Comma ',' expected" );
            return false;
        }
        flags |= INPUTF_CHAN;
    }
    node_t* prompt = NODE_NONE;
    if ( comp_eat_strlits( comp, &prompt ) && prompt != NODE_NONE ) {
        if ( comp->currtok != TOK_SEMIC && comp->currtok != TOK_COMMA ) {
            comp_error( comp, "Semicolon ';' or comma ',' expected after prompt" );
            return false;
        }
        if ( comp->currtok == TOK_COMMA ) {
            flags |= INPUTF_NOQUEST;
        }
        flags |= INPUTF_PROMPT;
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
    }
    if ( !comp_create_node( comp, pnode, NT_INPUTSTMT, UINT8_C(0), UINT16_C(1), &flags ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    if ( ( chan != NODE_NONE && !comp_add_branch( comp, *pnode, chan ) ) ||
         ( prompt != NODE_NONE && !comp_add_branch( comp, *pnode, prompt ) ) ) {
        out_of_memory( comp );
        return false;
    }
    if ( !comp_eat_inputvars( comp, *pnode, "Variable expected" ) ) {
        return false;
    }
    if ( flags & INPUTF_LINE ) {
        size_t first = ( ( flags & INPUTF_CHAN ) ? 1U : 0U ) + ( ( flags & INPUTF_PROMPT ) ? 1U : 0U );
        node_t* var = (*pnode)->numbranches == first + 1U ? (*pnode)->branches[first] : NODE_NONE;
        if ( var == NODE_NONE || var->type != NT_STRVARREF ) {
            comp_error( comp, "LINE INPUT needs one string variable" );
            return false;
        }
    }
    return true;
}

bool comp_eat_getstmt( compiler_t* comp, node_t** pnode ) {
    // get-stmt := TOK_GET [ chan-spec TOK_COMMA ] input-var { TOK_COMMA input-var } .
    /*
        NT_GETSTMT          GET statement
            data:
                - 1 byte of flags: INPUTF_CHAN (channel branch present)
            branches:
                - optional branch of channel info (NT_CHANSPEC)
                - 1 or more branches of variable references (NT_NUMVARREF or NT_STRVARREF)
    */
    if ( comp->currtok != TOK_GET || !comp_fetchtok( comp ) ) {
        return false;
    }
    uint8_t flags = 0;
    node_t* chan = NODE_NONE;
    if ( comp_eat_chanspec( comp, &chan ) && chan != NODE_NONE ) {
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Comma ',' expected" );
            return false;
        }
        flags |= INPUTF_CHAN;
    }
    if ( !comp_create_node( comp, pnode, NT_GETSTMT, UINT8_C(0), UINT16_C(1), &flags ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    if ( chan != NODE_NONE && !comp_add_branch( comp, *pnode, chan ) ) {
        out_of_memory( comp );
        return false;
    }
    return comp_eat_inputvars( comp, *pnode, "Variable expected" );
}

bool comp_eat_iostmt( compiler_t* comp, node_t** pnode ) {
    // io-stmt := save-stmt | print-stmt | input-stmt | get-stmt | data-stmt | read-stmt | restore-stmt .
    // [ NT_IOSTMT - not generated ]
    if ( comp_eat_savestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_printstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_inputstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_getstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_datastmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_readstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_restorestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

bool comp_eat_numassign( compiler_t* comp, node_t** pnode ) {
    // num-assign := num-var-ref TOK_EQ num-expr .
    node_t* varref = NODE_NONE;
    if ( !comp_eat_numvarref( comp, &varref ) || varref == NODE_NONE ) {
        return false;
    }
    if ( comp->currtok != TOK_EQ || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Assignment operator '=' expected" );
        return false;
    }
    node_t* numexpr = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &numexpr ) || numexpr == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    /*
        NT_NUMASSIGN    numeric assignment
            branches:
                - 1 branch of numeric variable reference
                - 1 branch of numeric expression
    */
    if ( !comp_create_node( comp, pnode, NT_NUMASSIGN, UINT8_C(2), UINT16_C(0), 0, varref, numexpr ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_strassign( compiler_t* comp, node_t** pnode ) {
    // str-assign := str-var-ref TOK_EQ str-expr .
    node_t* varref = NODE_NONE;
    if ( !comp_eat_strvarref( comp, &varref ) || varref == NODE_NONE ) {
        return false;
    }
    if ( comp->currtok != TOK_EQ || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Assignment operator '=' expected" );
        return false;
    }
    node_t* strexpr = NODE_NONE;
    if ( !comp_eat_strexpr( comp, &strexpr ) || strexpr == NODE_NONE ) {
        comp_error( comp, "String expression expected" );
        return false;
    }
    /*
        NT_STRASSIGN    string assignment
            branches:
                - 1 branch of string variable reference
                - 1 branch of string expression
    */
    if ( !comp_create_node( comp, pnode, NT_STRASSIGN, UINT8_C(2), UINT16_C(0), 0, varref, strexpr ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_substrassign( compiler_t* comp, node_t** pnode ) {
    // substr-op := TOK_LEFT | TOK_MID | TOK_RIGHT .
    // substr-assign := substr-op TOK_STRING TOK_LPAREN expr-list TOK_RPAREN TOK_EQ str-expr .
    uint8_t tok = comp->currtok;
    switch ( tok ) {
        case TOK_LEFT: case TOK_MID: case TOK_RIGHT:
            break;
        default:
            return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( comp->currtok != TOK_STRING || !comp_fetchtok( comp ) ) {
        comp_error( comp, "String sigil '$' expected" );
        return false;
    }
    if ( comp->currtok != TOK_LPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Opening parenthesis '(' expected" );
        return false;
    }
    node_t* exprlist = NODE_NONE;
    if ( !comp_eat_exprlist( comp, &exprlist ) || exprlist == NODE_NONE ) {
        comp_error( comp, "Expression list expected" );
        return false;
    }
    if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Closing parenthesis ')' expected" );
        return false;
    }
    if ( comp->currtok != TOK_EQ || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Assignment operator '=' expected" );
        return false;
    }
    node_t* strexpr = NODE_NONE;
    if ( !comp_eat_strexpr( comp, &strexpr ) || strexpr == NODE_NONE ) {
        comp_error( comp, "String expression expected after '='" );
        return false;
    }
    /*
        NT_SUBSTRASSIGN     substring assignment
            data:
                - 1 byte of substring operator
            branches:
                - 1 branch of expression list
                - 1 branch of string expression
    */
    if ( !comp_create_node( comp, pnode, NT_SUBSTRASSIGN, UINT8_C(2), UINT16_C(1), &tok, exprlist, strexpr ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_anyassign( compiler_t* comp, node_t** pnode ) {
    // any-assign := num-assign | substr-assign | str-assign .
    // [ NT_ANYASSIGN - not generated ]
    if ( comp_eat_numassign( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_substrassign( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_strassign( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

bool comp_eat_assignlist( compiler_t* comp, node_t** pnode ) {
    // assign-list := any-assign { TOK_COMMA any-assign } .
    /*
        NT_ASSIGNLIST       assignment list
            branches:
                - 2 or more branches of assignment expressions
            immediate processing:
                - not generated if there's only one assignment expression
    */
    return comp_eat_list( comp, pnode, NT_ASSIGNLIST, comp_eat_anyassign, TOK_COMMA, "Assignment expected" );
}

bool comp_eat_letstmt( compiler_t* comp, node_t** pnode ) {
    // let-stmt := [ TOK_LET ] assign-list .
    bool mandatory = false;
    if ( comp->currtok == TOK_LET ) {
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        // if LET is given, assignment list must be too.
        mandatory = true;
    }
    node_t* assignlist = NODE_NONE;
    if ( !comp_eat_assignlist( comp, &assignlist ) || assignlist == NODE_NONE ) {
        if ( mandatory ) {
            comp_error( comp, "Assignment list expected after LET" );
        }
        return false;
    }
    /*
        NT_LETSTMT      LET statement
            branches:
                - 1 branch of assignment list
    */
    if ( !comp_create_node( comp, pnode, NT_LETSTMT, UINT8_C(1), UINT16_C(0), 0, assignlist ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_dimstmt( compiler_t* comp, node_t** pnode ) {
    // dim-stmt := TOK_DIM array-decl-list .
    if ( comp->currtok != TOK_DIM || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* decllist = NODE_NONE;
    if ( !comp_eat_arraydecllist( comp, &decllist ) || decllist == NODE_NONE ) {
        comp_error( comp, "Array declaration list expected" );
        return false;
    }
    /*
        NT_DIMSTMT      DIM statement
            branches:
                - 1 branch of array declarator list
    */
    if ( !comp_create_node( comp, pnode, NT_DIMSTMT, UINT8_C(1), UINT16_C(0), 0, decllist ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_erasestmt( compiler_t* comp, node_t** pnode ) {
    // erase-stmt := TOK_ERASE empty-array-ref-list .
    if ( comp->currtok != TOK_ERASE || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* reflist = NODE_NONE;
    if ( !comp_eat_emptyarrayreflist( comp, &reflist ) || reflist == NODE_NONE ) {
        comp_error( comp, "Empty array reference list expected" );
        return false;
    }
    /*
        NT_ERASESTMT    ERASE statement
            branches:
                - 1 branch of empty array reference list
    */
    if ( !comp_create_node( comp, pnode, NT_ERASESTMT, UINT8_C(1), UINT16_C(0), 0, reflist ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_defstmt( compiler_t* comp, node_t** pnode ) {
    // def-stmt := TOK_DEF usr-fn-decl .
    if ( comp->currtok != TOK_DEF || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* fndecl = NODE_NONE;
    if ( !comp_eat_usrfndecl( comp, &fndecl ) || fndecl == NODE_NONE ) {
        comp_error( comp, "User function declaration expected" );
        return false;
    }
    /*
        NT_DEFSTMT      DEF statement
            branches:
                - 1 branch of user function declaration
    */
    if ( !comp_create_node( comp, pnode, NT_DEFSTMT, UINT8_C(1), UINT16_C(0), 0, fndecl ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_fnassignstmt( compiler_t* comp, node_t** pnode ) {
    // fn-assign-stmt := any-usr-fn-name TOK_EQ expr .
    /*
        NT_FNASSIGNSTMT     assignment of the result of a multi-line user function
            data:
                - 1 byte of type indicator, n bytes of function name
            branches:
                - 1 branch of expression
    */
    if ( comp->currtok != TOK_FN || comp->curfn == NODE_NONE ) {
        return false;
    }
    node_t* fnname = NODE_NONE;
    if ( !comp_eat_anyusrfnname( comp, &fnname ) || fnname == NODE_NONE ) {
        return false;
    }
    if ( fnname->type != comp->curfn->type || fnname->datalen != comp->curfn->datalen ||
         memcmp( fnname->data, comp->curfn->data, fnname->datalen ) != 0 ) {
        comp_error( comp, "Only the function being defined can be assigned" );
        return false;
    }
    if ( comp->currtok != TOK_EQ || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Assignment operator '=' expected" );
        return false;
    }
    node_t* expr = NODE_NONE;
    bool isstr = ( fnname->data[0] & VARTYPEM_BASE ) == VARTYPEV_STR;
    if ( !( isstr ? comp_eat_strexpr( comp, &expr ) : comp_eat_numexpr( comp, &expr ) ) || expr == NODE_NONE ) {
        comp_error( comp, isstr ? "String expression expected" : "Numeric expression expected" );
        return false;
    }
    if ( !comp_create_node( comp, pnode, NT_FNASSIGNSTMT, UINT8_C(1), fnname->datalen, fnname->data, expr ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_assignstmt( compiler_t* comp, node_t** pnode ) {
    // assign-stmt := let-stmt | dim-stmt | erase-stmt | def-stmt | fn-assign-stmt .
    // [ NT_ASSIGNSTMT - not generated ]
    if ( comp_eat_letstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_dimstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_erasestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_defstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_fnassignstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

// for-each-stmt := TOK_FOR EACH any-base-var-ref [ TOK_COMMA any-base-var-ref ] IN empty-array-ref .
// (called with FOR EACH read; EACH and IN are identifiers that are recognized here)
static bool comp_eat_foreach( compiler_t* comp, node_t** pnode ) {
    node_t* first = NODE_NONE;
    if ( !comp_eat_anybasevarref( comp, &first ) || first == NODE_NONE ) {
        comp_error( comp, "Variable expected" );
        return false;
    }
    node_t* second = NODE_NONE;
    if ( comp->currtok == TOK_COMMA ) {
        if ( !comp_fetchtok( comp ) || !comp_eat_anybasevarref( comp, &second ) || second == NODE_NONE ) {
            comp_error( comp, "Variable expected" );
            return false;
        }
    }
    if ( comp->currtok != TOK_NUMIDENT || strcmp( comp->param, "IN" ) != 0 || !comp_fetchtok( comp ) ) {
        comp_error( comp, "IN expected" );
        return false;
    }
    node_t* arr = NODE_NONE;
    if ( !comp_eat_emptyarrayref( comp, &arr ) || arr == NODE_NONE ) {
        return false;
    }
    /*
        NT_FOREACHSTMT      FOR EACH [key,] value IN array() statement
            branches:
                - 1 branch of the value variable reference (the last variable before IN)
                - 1 branch of the key variable reference (may be empty)
                - 1 branch of the array reference (NT_EMPTYARRAYREF)
    */
    node_t* value = second != NODE_NONE ? second : first;
    node_t* key   = second != NODE_NONE ? first : NODE_NONE;
    if ( !comp_create_node( comp, pnode, NT_FOREACHSTMT, UINT8_C(3), UINT16_C(0), 0, value, key, arr ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_forstmt( compiler_t* comp, node_t** pnode ) {
    // for-stmt := TOK_FOR num-base-var-ref TOK_EQ num-expr TOK_TO num-expr [ TOK_STEP num-expr ] .
    if ( comp->currtok != TOK_FOR || !comp_fetchtok( comp ) ) {
        return false;
    }
    // loop variable
    node_t* varref = NODE_NONE;
    if ( !comp_eat_numbasevarref( comp, &varref ) || varref == NODE_NONE ) {
        comp_error( comp, "Numeric variable expected" );
        return false;
    }
    if ( comp->currtok != TOK_EQ && varref->type == NT_NUMBASEVARREF && ( varref->data[0] & VARTYPEM_BASE ) == VARTYPEV_FLOAT &&
         strcmp( comp_node_name( comp, varref, 1U ), "EACH" ) == 0 ) {
        // FOR EACH: EACH is recognized here, it is not a keyword (FOR EACH = 1 TO 3 still works)
        return comp_eat_foreach( comp, pnode );
    }
    if ( comp->currtok != TOK_EQ || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Assignment operator '=' expected" );
        return false;
    }
    // from expression
    node_t* fromexp = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &fromexp ) || fromexp == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    // TO, or DOWNTO (an identifier that is recognized here)
    uint8_t downto = 0;
    if ( comp->currtok == TOK_NUMIDENT && strcmp( comp->param, "DOWNTO" ) == 0 ) {
        downto = 1;
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
    } else if ( comp->currtok != TOK_TO || !comp_fetchtok( comp ) ) {
        comp_error( comp, "TO keyword expected" );
        return false;
    }
    // TO expression
    node_t* toexp = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &toexp ) || toexp == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    node_t* stepexp = NODE_NONE;
    if ( comp->currtok == TOK_STEP && comp_fetchtok( comp ) ) {
        // STEP expression
        if ( !comp_eat_numexpr( comp, &stepexp ) || stepexp == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
    }
    /*
        NT_FORSTMT      FOR statement
            branches:
                - 1 branch of variable reference
                - 1 branch of FROM expression
                - 1 branch of TO expression
                - 1 branch of STEP expression (may be empty)
            data (optional):
                - 1 byte: 1 = DOWNTO (counts down by the STEP value, default 1)
    */
    // create node
    if ( !comp_create_node( comp, pnode, NT_FORSTMT, UINT8_C(4), downto ? UINT16_C(1) : UINT16_C(0), &downto,
        varref, fromexp, toexp, stepexp ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_nextstmt( compiler_t* comp, node_t** pnode ) {
    // next-stmt := TOK_NEXT [ num-base-var-ref { TOK_COMMA num-base-var-ref } ] .
    if ( comp->currtok != TOK_NEXT || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* reflist = NODE_NONE;
    comp_eat_list( comp, &reflist, NT_NUMBASEVARREFLIST, comp_eat_numbasevarref, TOK_COMMA, "Numeric variable reference expected" );
    /*
        NT_NEXTSTMT     NEXT statement
            branches:
                - 1 branch of variable reference list
    */
    // create node
    if ( !comp_create_node( comp, pnode, NT_NEXTSTMT, UINT8_C(1), UINT16_C(0), 0, reflist ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_gototarget( compiler_t* comp, node_t** pnode ) {
    // dec-lit := TOK_DECLIT | TOK_DEC0 .. TOK_DEC9 .
    // goto-target := dec-lit | TOK_NUMIDENT .
    double num = 0; char* label = 0;
    uint8_t tok = comp->currtok;
    switch ( tok ) {
        case TOK_DECLIT:
            num = comp->number;
            break;
        case TOK_DEC0: case TOK_DEC1: case TOK_DEC2: case TOK_DEC3: case TOK_DEC4:
        case TOK_DEC5: case TOK_DEC6: case TOK_DEC7: case TOK_DEC8: case TOK_DEC9:
            num = tok - TOK_DEC0;
            break;
        case TOK_NUMIDENT:
            label = dup_param( comp, comp->param );
            break;
        default:
            return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        free( label );
        return false;
    }
    uint8_t data[4];
    if ( label == 0 ) {
        // line number
        int64_t ival = (int64_t) num;
        if ( ival < (int64_t) LINENO_MIN || ival > (int64_t) LINENO_MAX ) {
            comp_error( comp, "Invalid line number" );
            return false;
        }
        uint32_t lnum = (uint32_t) ival;
        data[0] = VARTYPEV_INT;
        data[1] = (uint8_t)( lnum >> UINT8_C(16) );
        data[2] = (uint8_t)( lnum >> UINT8_C(8) );
        data[3] = (uint8_t)  lnum;
    } else {
        // label: lookup or create
        uint16_t lvar = VAROFFS_NONE;
        if ( !vmem_lookup_var( &comp->rt->varmem, VARTYPEV_LABEL, label, &lvar ) || lvar == VAROFFS_NONE ) {
            lvar = VAROFFS_NONE;
            if ( !vmem_create_var( &comp->rt->varmem, VARTYPEV_LABEL, label, UINT8_C(0), 0, UINT8_C(0), 0, &lvar ) ||
                lvar == VAROFFS_NONE ) {
                free( label );
                out_of_memory( comp );
                return false;
            }
        }
        free( label );
        // create node
        data[0] = VARTYPEV_LABEL;
        data[1] = UINT8_C(0);
        data[2] = (uint8_t)( lvar >> UINT8_C(8) );
        data[3] = (uint8_t)  lvar;
    }
    /*
        NT_GOTOTARGET   GOTO/GOSUB target
            data:
                - 1 byte of type (integer or label)
                - 3 bytes of line number or variable offset (label!, high byte zero)
    */
    if ( !comp_create_node( comp, pnode, NT_GOTOTARGET, UINT8_C(0), UINT16_C(4), data ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_gotostmt( compiler_t* comp, node_t** pnode ) {
    // goto-kw := TOK_GOTO | TOK_GOSUB | TOK_GO ( TOK_TO | TOK_SUB ) .
    // goto-stmt := goto-kw goto-target .
    uint8_t tok = TOK_EOL;
    if ( comp->currtok == TOK_GO && comp_fetchtok( comp ) ) {
        if ( comp->currtok == TOK_TO ) {
            tok = TOK_GOTO;
        } else if ( comp->currtok == TOK_SUB ) {
            tok = TOK_GOSUB;
        } else {
UNEXP:      comp_error( comp, "TO or SUB expected after GO" );
            return false;
        }
        if ( !comp_fetchtok( comp ) ) {
            goto UNEXP;
        }
    } else if ( comp->currtok == TOK_GOTO || comp->currtok == TOK_GOSUB ) {
        tok = comp->currtok;
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
    } else {
        return false;
    }
    node_t* target = NODE_NONE;
    if ( !comp_eat_gototarget( comp, &target ) || target == NODE_NONE ) {
        comp_error( comp, "Jump target expected" );
        return false;
    }
    /*
        NT_GOTOSTMT     GOTO/GOSUB statement
            data:
                - 1 byte of GOTO/GOSUB token
            branches:
                - 1 branch of goto/gosub target
    */
    if ( !comp_create_node( comp, pnode, NT_GOTOSTMT, UINT8_C(1), UINT16_C(1), &tok, target ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_returnstmt( compiler_t* comp, node_t** pnode ) {
    // return-stmt := TOK_RETURN [ expr ] .       (with a value only in the body of a FUNC or a multi-line DEF FN)
    if ( comp->currtok != TOK_RETURN || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* value = NODE_NONE;
    if ( !comp_at_stmt_end( comp ) ) {
        if ( comp->curfn == NODE_NONE ) {
            comp_error( comp, "RETURN with a value outside a FUNC" );
            return false;
        }
        bool isstr = ( comp->curfn->data[0] & VARTYPEM_BASE ) == VARTYPEV_STR;
        if ( !( isstr ? comp_eat_strexpr( comp, &value ) : comp_eat_numexpr( comp, &value ) ) || value == NODE_NONE ) {
            comp_error( comp, isstr ? "String expression expected" : "Numeric expression expected" );
            return false;
        }
    }
    if ( !( value == NODE_NONE ? comp_create_node( comp, pnode, NT_RETURNSTMT, UINT8_C(0), UINT16_C(0), 0 ) :
            comp_create_node( comp, pnode, NT_RETURNSTMT, UINT8_C(1), UINT16_C(0), 0, value ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_labelstmt( compiler_t* comp, node_t** pnode ) {
    // label-stmt := TOK_LABEL TOK_NUMIDENT .
    if ( comp->currtok != TOK_LABEL || !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( comp->currtok != TOK_NUMIDENT ) {
UNEXP:  comp_error( comp, "Numeric identifier expected" );
        return false;
    }
    char* label = dup_param( comp, comp->param );
    if ( !comp_fetchtok( comp ) ) {
        free( label );
        goto UNEXP;
    }
    uint16_t labvar = VAROFFS_NONE;
    if ( !vmem_lookup_var( &comp->rt->varmem, VARTYPEV_LABEL, label, &labvar ) || labvar == VAROFFS_NONE ) {
        labvar = VAROFFS_NONE;
        if ( !vmem_create_var( &comp->rt->varmem, VARTYPEV_LABEL, label, UINT8_C(0), 0, UINT16_C(0), 0, &labvar ) ||
            labvar == VAROFFS_NONE ) {
            free( label );
            out_of_memory( comp );
            return false;
        }
    }
    free( label );
    /*
        NT_LABELSTMT    LABEL statement
            data:
                - 2 bytes of label variable offset
    */
    uint8_t data[2];
    data[0] = (uint8_t)( labvar >> UINT8_C(8) );
    data[1] = (uint8_t)  labvar;
    if ( !comp_create_node( comp, pnode, NT_LABELSTMT, UINT8_C(0), UINT16_C(2), data ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_thenorgoto( compiler_t* comp, uint8_t* ptok ) {
    // goto-kw := TOK_GOTO | TOK_GOSUB | TOK_GO ( TOK_TO | TOK_SUB ) .
    // then-kw := TOK_THEN [ goto-kw ] .
    uint8_t tok = TOK_EOL;
    if ( comp->currtok == TOK_THEN && comp_fetchtok( comp ) ) {
        tok = TOK_THEN;
    }
    if ( comp->currtok == TOK_GO && comp_fetchtok( comp ) ) {
        if ( comp->currtok == TOK_TO ) {
            tok = TOK_GOTO;
        } else if ( comp->currtok == TOK_SUB ) {
            tok = TOK_GOSUB;
        } else {
UNEXP:      comp_error( comp, "TO or SUB expected after GO" );
            return false;
        }
        if ( !comp_fetchtok( comp ) ) {
            goto UNEXP;
        }
    } else if ( comp->currtok == TOK_GOTO || comp->currtok == TOK_GOSUB ) {
        tok = comp->currtok;
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
    } else if ( tok == TOK_EOL ) {
        return false;
    }
    *ptok = tok;
    return true;
}

bool comp_eat_singlelineifstmt( compiler_t* comp, node_t** pnode ) {
    // singleline-if-stmt := ( TOK_IF | TOK_UNLESS ) num-expr
    //                       ( then-kw  goto-target [ TOK_ELSE goto-target ] |
    //                         then-kw  goto-target TOK_COLON stmt-list [ TOK_ELSE stmt-list ] |
    //                         TOK_THEN stmt-list   [ TOK_ELSE stmt-list   ] ) .
    if ( comp->currtok != TOK_IF && comp->currtok != TOK_UNLESS ) {
        return false;
    }
    uint8_t iftok = comp->currtok;
    // -- first marker: at IF/UNLESS token
    comp_push_context( comp );
    if ( !comp_fetchtok( comp ) ) {
POP:    comp_pop_context( comp );
        return false;
    }
    node_t* numexpr = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &numexpr ) || numexpr == NODE_NONE ) {
        goto POP;
    }
    uint8_t gotok = TOK_EOL;
    if ( !comp_eat_thenorgoto( comp, &gotok ) || gotok == TOK_EOL ) {
        goto POP;
    }
    // -- second marker: at THEN or GOTO keyword
    comp_push_context( comp );
    node_t* target1 = NODE_NONE, *target2 = NODE_NONE;
    bool istarget = comp_eat_gototarget( comp, &target1 ) && target1 != NODE_NONE;
    if ( istarget && gotok == TOK_THEN && comp->currtok != TOK_EOL && comp->currtok != TOK_COLON && comp->currtok != TOK_ELSE ) {
        // THEN A=1 or THEN A(1)=2: the identifier looked like a label, but something else follows it, so it is an assignment
        istarget = false;
        target1 = NODE_NONE;
    }
    if ( istarget ) {
        // 1st variant, using one or two goto targets
        comp_commit_context( comp );
        comp_commit_context( comp );
        if ( comp->currtok == TOK_COLON ) {
            // IF c THEN GOSUB 100 : PRINT "x" -- the rest of the line belongs to the THEN branch (it is not run when the
            // condition is false): the jump becomes the first statement of a statement list (the 2nd variant)
            uint8_t jumptok = gotok == TOK_THEN ? TOK_GOTO : gotok;
            node_t* jump = NODE_NONE;
            if ( !comp_create_node( comp, &jump, NT_GOTOSTMT, UINT8_C(1), UINT16_C(1), &jumptok, target1 ) || jump == NODE_NONE ) {
                out_of_memory( comp );
                return false;
            }
            node_t* rest = NODE_NONE;
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
            if ( comp_eat_stmtlist( comp, &rest ) && rest != NODE_NONE ) {
                if ( !comp_create_node( comp, &target1, NT_STMTLIST, UINT8_C(2), UINT16_C(0), 0, jump, rest ) || target1 == NODE_NONE ) {
                    out_of_memory( comp );
                    return false;
                }
            } else {
                target1 = jump;     // nothing but a comment follows the colon
            }
            gotok = TOK_THEN;
            if ( comp->currtok == TOK_ELSE && comp_fetchtok( comp ) ) {
                if ( !comp_eat_stmtlist( comp, &target2 ) || target2 == NODE_NONE ) {
                    comp_error( comp, "Statement list expected" );
                    return false;
                }
            }
        } else if ( comp->currtok == TOK_ELSE && comp_fetchtok( comp ) ) {
            // ELSE branch on 1st variant: Must also be GOTO target
            if ( !comp_eat_gototarget( comp, &target2 ) || target2 == NODE_NONE ) {
                comp_error( comp, "Jump target expected" );
                return false;
            }
        }
    } else if ( gotok == TOK_THEN ) {
        // 2nd variant, using two statement lists: make sure we're at the right position
        comp_pop_context( comp );
        target1 = NODE_NONE;
        if ( !comp_eat_stmtlist( comp, &target1 ) || target1 == NODE_NONE ) {
            // doesn't satisfy statement list, could be multiline IF/UNLESS, rewind
            goto POP;
        }
        // commit to the context
        comp_commit_context( comp );
        // check for ELSE branch
        if ( comp->currtok == TOK_ELSE && comp_fetchtok( comp ) ) {
            // ELSE branch on 1st variant: Must also be GOTO target
            if ( !comp_eat_stmtlist( comp, &target2 ) || target2 == NODE_NONE ) {
                comp_error( comp, "Statement list expected" );
                return false;
            }
        }
    } else {
        // unknown variant: rewind
        comp_pop_context( comp );
        goto POP;
    }
    /*
        NT_SINGLELINEIFSTMT     Single-line IF statement
            data:
                - 1 token byte: IF/UNLESS
                - 1 token byte: THEN/GOTO/GOSUB
            branches:
                - 1 branch of IF numeric expression
                - 1 branch of THEN gosub/goto target or statement list
                - 1 optional branch of ELSE gosub/goto target or statement list
            immediate processing:
                - THEN/ELSE branches are either both gosub/goto targets or
                  both statement lists
    */
    // at this point, we have our one or two targets
    uint8_t data[2];
    data[0] = iftok;
    data[1] = gotok;
    if ( !comp_create_node( comp, pnode, NT_SINGLELINEIFSTMT, UINT8_C(3), UINT16_C(2), data,
        numexpr, target1, target2 ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

static bool comp_get_endiftoken( compiler_t* comp, uint8_t iftok, uint8_t* pendiftok ) {
    // endif-kw := TOK_END TOK_IF | TOK_ENDIF .
    // endunless-kw := TOK_END TOK_UNLESS | TOK_ENDUNLESS .
    uint8_t endtok = TOK_EOL;
    switch ( iftok ) {
        case TOK_IF:        endtok = TOK_ENDIF; break;
        case TOK_UNLESS:    endtok = TOK_ENDUNLESS; break;
        default:
            comp_error( comp, "Internal error (invalid IF token)" );
            return false;
    }
    if ( comp->currtok == TOK_END && comp_fetchtok( comp ) ) {
        // END IF/UNLESS
        if ( comp->currtok != iftok || !comp_fetchtok( comp ) ) {
            comp_error( comp, "END IF/UNLESS expected" );
            return false;
        }
OK:     if ( pendiftok ) {
            *pendiftok = endtok;
        }
        return true;
    }
    if ( comp->currtok == endtok && comp_fetchtok( comp ) ) {
        goto OK;
    }
    return false;
}

bool comp_eat_multilineifstmt( compiler_t* comp, node_t** pnode ) {
    /*
        endif-kw := TOK_END TOK_IF | TOK_ENDIF .
        endunless-kw := TOK_END TOK_UNLESS | TOK_ENDUNLESS .
        multiline-if-stmt := TOK_IF num-expr TOK_THEN TOK_EOL
                             stmt-lines
                             [ TOK_ELSE stmt-lines ]
                             endif-kw |
                             TOK_UNLESS num-expr TOK_THEN TOK_EOL
                             stmt-lines
                             [ TOK_ELSE stmt-lines ]
                             endunless-kw TOK_EOL .
    */
    if ( comp->currtok != TOK_IF && comp->currtok != TOK_UNLESS ) {
        return false;
    }
    uint8_t iftok = comp->currtok;
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* numexpr = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &numexpr ) || numexpr == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    if ( comp->currtok != TOK_THEN || !comp_fetchtok( comp ) ) {
        comp_error( comp, "THEN expected" );
        return false;
    }
    if ( comp->currtok != TOK_EOL || !comp_fetchtok( comp ) ) {
        comp_error( comp, "End of line expected" );
        return false;
    }
    node_t* target1 = NODE_NONE, *target2 = NODE_NONE;
    if ( !comp_eat_stmtlines( comp, &target1 ) || target1 == NODE_NONE ) {
        comp_error( comp, "Statement list expected" );
    }
    if ( comp->currtok == TOK_ELSE && comp_fetchtok( comp ) ) {
        if ( comp->currtok != TOK_EOL || !comp_fetchtok( comp ) ) {
            comp_error( comp, "End of line expected" );
            return false;
        }
        if ( !comp_eat_stmtlines( comp, &target2 ) || target2 == NODE_NONE ) {
            comp_error( comp, "Statement list expected" );
        }
    }
    if ( !comp_get_endiftoken( comp, iftok, 0 ) ) {
        comp_error( comp, "END IF / END UNLESS / ENDIF / ENDUNLESS expected" );
        return false;
    }
    /*
        NT_MULTILINEIFSTMT      Multi-line IF statement
            data:
                - 1 byte of IF/UNLESS token
            branches:
                - 1 branch of IF numeric expression
                - 1 branch of statement lines
                - 1 optional branch of ELSE statement lines
    */
    if ( !comp_create_node( comp, pnode, NT_MULTILINEIFSTMT, UINT8_C(3), UINT16_C(1), &iftok,
        numexpr, target1, target2 ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

// goto-kw := TOK_GOTO | TOK_GOSUB | TOK_GO ( TOK_TO | TOK_SUB ) .
static bool comp_eat_gotokw( compiler_t* comp, uint8_t* ptok ) {
    if ( comp->currtok == TOK_GO && comp_fetchtok( comp ) ) {
        if ( comp->currtok == TOK_TO ) {
            *ptok = TOK_GOTO;
        } else if ( comp->currtok == TOK_SUB ) {
            *ptok = TOK_GOSUB;
        } else {
            comp_error( comp, "TO or SUB expected after GO" );
            return false;
        }
        return comp_fetchtok( comp );
    }
    if ( comp->currtok == TOK_GOTO || comp->currtok == TOK_GOSUB ) {
        *ptok = comp->currtok;
        return comp_fetchtok( comp );
    }
    return false;
}

// creates a statement node without data and branches
static bool comp_make_simple_stmt( compiler_t* comp, node_t** pnode, uint8_t nodetype ) {
    if ( !comp_create_node( comp, pnode, nodetype, UINT8_C(0), UINT16_C(0), 0 ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

// creates a statement node that has a numeric expression as its only branch
static bool comp_make_expr_stmt( compiler_t* comp, node_t** pnode, uint8_t nodetype, node_t* expr ) {
    if ( !comp_create_node( comp, pnode, nodetype, UINT8_C(1), UINT16_C(0), 0, expr ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_endstmt( compiler_t* comp, node_t** pnode ) {
    // end-stmt := TOK_END [ [ capture-kind | ALL ] TOK_XFUNC(CAPTURE) ] .  -- not followed by IF, UNLESS or FN (those end a block, see comp_get_endiftoken())
    if ( comp->currtok != TOK_END ) {
        return false;
    }
    comp_push_context( comp );
    if ( !comp_fetchtok( comp ) || comp->currtok == TOK_IF || comp->currtok == TOK_UNLESS || comp->currtok == TOK_FN ||
         comp->currtok == TOK_PROC || comp->currtok == TOK_FUNC ) {
        comp_pop_context( comp );
        return false;
    }
    comp_commit_context( comp );
    if ( comp_eat_endcapture( comp, pnode ) ) {         // END [AUDIO | VIDEO | AUDIO VIDEO | ALL] CAPTURE
        return *pnode != NODE_NONE;
    }
    return comp_make_simple_stmt( comp, pnode, NT_ENDSTMT );
}

bool comp_eat_popstmt( compiler_t* comp, node_t** pnode ) {
    // pop-stmt := TOK_POP .
    if ( comp->currtok != TOK_POP || !comp_fetchtok( comp ) ) {
        return false;
    }
    return comp_make_simple_stmt( comp, pnode, NT_POPSTMT );
}

bool comp_eat_againstmt( compiler_t* comp, node_t** pnode ) {
    // again-stmt := TOK_AGAIN [ dec-lit ] .
    if ( comp->currtok != TOK_AGAIN || !comp_fetchtok( comp ) ) {
        return false;
    }
    double num = 1.0;
    uint8_t tok = comp->currtok;
    if ( tok == TOK_DECLIT || ( tok >= TOK_DEC0 && tok <= TOK_DEC9 ) ) {
        num = tok == TOK_DECLIT ? comp->number : (double)( tok - TOK_DEC0 );
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( !( num >= 1.0 && num <= 65535.0 ) ) {
            comp_error( comp, "Invalid loop number" );
            return false;
        }
    }
    /*
        NT_AGAINSTMT        AGAIN statement
            data:
                - 2 bytes of loop number
    */
    uint16_t loopnum = (uint16_t) num;
    uint8_t data[2];
    data[0] = (uint8_t)( loopnum >> UINT8_C(8) );
    data[1] = (uint8_t)  loopnum;
    if ( !comp_create_node( comp, pnode, NT_AGAINSTMT, UINT8_C(0), UINT16_C(2), data ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

// proc-stmt := TOK_PROC ident [ TOK_LPAREN [ usr-fn-arg-list ] TOK_RPAREN ] TOK_EOL stmt-lines TOK_END TOK_PROC .
// func-stmt := TOK_FUNC any-ident [ TOK_LPAREN [ usr-fn-arg-list ] TOK_RPAREN ] TOK_EOL stmt-lines TOK_END TOK_FUNC .
// The function variable is created before the body is parsed, so that the body can call itself (FN name). A FUNC is called
// like a user function (FN name(...)), a PROC with CALL; the value of a FUNC is what "FN name = expr" or "RETURN expr" last set.
bool comp_eat_pokestmt( compiler_t* comp, node_t** pnode ) {
    // poke-stmt := TOK_POKE num-expr TOK_COMMA expr [ TOK_COMMA num-expr ] .     (the value is a number or a string)
    if ( comp->currtok != TOK_POKE || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* addr = NODE_NONE, *value = NODE_NONE, *size = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &addr ) || addr == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
        comp_error( comp, "Comma expected" );
        return false;
    }
    if ( !comp_eat_expr( comp, &value ) || value == NODE_NONE ) {
        comp_error( comp, "Expression expected" );
        return false;
    }
    bool hassize = false;
    if ( comp->currtok == TOK_COMMA && comp_fetchtok( comp ) ) {
        if ( !comp_eat_numexpr( comp, &size ) || size == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
        hassize = true;
    }
    if ( !( hassize ? comp_create_node( comp, pnode, NT_POKESTMT, UINT8_C(3), UINT16_C(0), 0, addr, value, size ) :
                      comp_create_node( comp, pnode, NT_POKESTMT, UINT8_C(2), UINT16_C(0), 0, addr, value ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_debugstmt( compiler_t* comp, node_t** pnode ) {
    // stop-stmt := TOK_STOP .   cont-stmt := TOK_CONT .   trace-stmt := TOK_TRACE ( TOK_ON | TOK_OFF ) .   break-stmt := TOK_BREAK ( TOK_ON | TOK_OFF ) .
    // auto-stmt := TOK_AUTO [ num-expr [ TOK_COMMA num-expr ] ] .
    uint8_t tok = comp->currtok;
    if ( ( tok != TOK_STOP && tok != TOK_CONT && tok != TOK_TRACE && tok != TOK_BREAK && tok != TOK_AUTO ) || !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( tok == TOK_STOP || tok == TOK_CONT ) {
        return comp_make_simple_stmt( comp, pnode, tok == TOK_STOP ? NT_STOPSTMT : NT_CONTSTMT );
    }
    if ( tok == TOK_TRACE || tok == TOK_BREAK ) {
        uint8_t on = 0;
        if ( comp->currtok == TOK_ON ) {
            on = 1;
        } else if ( comp->currtok != TOK_OFF ) {
            comp_error( comp, "ON or OFF expected" );
            return false;
        }
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( !comp_create_node( comp, pnode, tok == TOK_TRACE ? NT_TRACESTMT : NT_BREAKSTMT, UINT8_C(0), UINT16_C(1), &on ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( !comp_create_node( comp, pnode, NT_AUTOSTMT, UINT8_C(0), UINT16_C(0), 0 ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    for ( int n=0; n < 2 && !comp_at_stmt_end( comp ); ++n ) {
        if ( n == 1 && ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) ) {
            break;
        }
        node_t* arg = NODE_NONE;
        if ( !comp_eat_numexpr( comp, &arg ) || arg == NODE_NONE ) {
            comp_error( comp, "Numeric expression expected" );
            return false;
        }
        if ( !comp_add_branch( comp, *pnode, arg ) ) {
            out_of_memory( comp );
            return false;
        }
    }
    return true;
}

bool comp_eat_resumestmt( compiler_t* comp, node_t** pnode ) {
    // resume-stmt := TOK_RESUME [ TOK_NEXT | goto-target ] .
    if ( comp->currtok != TOK_RESUME || !comp_fetchtok( comp ) ) {
        return false;
    }
    uint8_t kind = 0;
    node_t* target = NODE_NONE;
    if ( comp->currtok == TOK_NEXT ) {
        kind = 1;
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
    } else if ( !comp_at_stmt_end( comp ) ) {
        kind = 2;
        if ( !comp_eat_gototarget( comp, &target ) || target == NODE_NONE ) {
            comp_error( comp, "NEXT or a jump target expected" );
            return false;
        }
    }
    if ( !( target == NODE_NONE ? comp_create_node( comp, pnode, NT_RESUMESTMT, UINT8_C(0), UINT16_C(1), &kind ) :
            comp_create_node( comp, pnode, NT_RESUMESTMT, UINT8_C(1), UINT16_C(1), &kind, target ) ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_procstmt( compiler_t* comp, node_t** pnode ) {
    uint8_t keyword = comp->currtok;
    bool isfunc = keyword == TOK_FUNC;
    if ( ( keyword != TOK_PROC && !isfunc ) || !comp_fetchtok( comp ) ) {
        return false;
    }
    uint8_t tok = comp->currtok;
    if ( tok != TOK_NUMIDENT && !( isfunc && ( tok == TOK_INTIDENT || tok == TOK_STRIDENT ) ) ) {
        comp_error( comp, isfunc ? "Function name expected" : "Procedure name expected" );
        return false;
    }
    uint8_t basetype = tok == TOK_NUMIDENT ? VARTYPEV_FLOAT : tok == TOK_INTIDENT ? VARTYPEV_INT : VARTYPEV_STR;
    uint16_t namelen = 0;
    uint8_t* namedata = comp_param_data( comp, basetype, &namelen );
    if ( namedata == 0 ) {
        return false;
    }
    node_t* fnname = NODE_NONE;
    bool ok = comp_create_node( comp, &fnname, basetype == VARTYPEV_STR ? NT_STRUSRFNNAME : NT_NUMUSRFNNAME, UINT8_C(0), namelen, namedata ) &&
              fnname != NODE_NONE;
    free( namedata );
    if ( !ok ) {
        out_of_memory( comp );
        return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* fnarglist = NODE_NONE;
    node_t* paramoffs[MAXPARAM];
    if ( comp->currtok == TOK_LPAREN ) {
        if ( !comp_fetchtok( comp ) ) {
            comp_error( comp, "Parameter list expected" );
            return false;
        }
        comp_eat_usrfnarglist( comp, &fnarglist );
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
    }
    usrparam_t params[MAXPARAM];
    size_t numparams = 0U;
    if ( !comp_gather_branches( comp, fnarglist, NT_USERFNARGLIST, paramoffs, MAXPARAM, &numparams ) ) {
        return false;
    }
    if ( numparams && !comp_get_func_params( comp, paramoffs, numparams, params ) ) {
        return false;
    }
    if ( !comp_make_param_arrays( comp, params, numparams ) ) {
        return false;
    }
    // the function variable (a PROC is a function of the label type, so that it has a name of its own)
    uint8_t functype = isfunc ? (uint8_t)( basetype | VARTYPEF_FUNC ) : (uint8_t)( VARTYPEV_LABEL | VARTYPEF_FUNC );
    uint16_t varoffs = VAROFFS_NONE;
    const char* name = comp_node_name( comp, fnname, 1U );
    if ( vmem_lookup_var( &comp->rt->varmem, functype, name, &varoffs ) && varoffs != VAROFFS_NONE ) {
        uint8_t ftype = 0, nparams = 0; uint32_t codeoffs = CODEOFFS_NONE;
        if ( !vmem_get_func_info( &comp->rt->varmem, varoffs, &ftype, &nparams, &codeoffs ) || nparams != numparams ) {
            comp_error( comp, "Already defined with other parameters" );
            return false;
        }
    } else if ( !vmem_create_var( &comp->rt->varmem, functype, name, UINT8_C(0), 0, (uint8_t) numparams, params, &varoffs ) ||
                varoffs == VAROFFS_NONE ) {
        out_of_memory( comp );
        return false;
    }
    if ( comp->currtok != TOK_EOL ) {
        comp_error( comp, "End of line expected after the header" );
        return false;
    }
    node_t* stmtlines = NODE_NONE;
    node_t* outerfn = comp->curfn;
    comp->curfn = isfunc ? fnname : NODE_NONE;
    bool bodyok = comp_fetchtok( comp );
    if ( bodyok && comp->currtok == TOK_END ) {
        // END PROC / END FUNC at once: an empty body
        comp_push_context( comp );
        bool empty = comp_fetchtok( comp ) && comp->currtok == keyword;
        comp_pop_context( comp );
        if ( empty ) {
            goto ENDKW;
        }
    }
    bodyok = bodyok && comp_eat_stmtlines( comp, &stmtlines ) && stmtlines != NODE_NONE;
ENDKW:
    comp->curfn = outerfn;
    if ( !bodyok ) {
        comp_error( comp, "Body expected" );
        return false;
    }
    if ( comp->currtok != TOK_END || !comp_fetchtok( comp ) || comp->currtok != keyword || !comp_fetchtok( comp ) ) {
        comp_error( comp, isfunc ? "END FUNC expected" : "END PROC expected" );
        return false;
    }
    /*
        NT_PROCSTMT     PROC / FUNC definition
            data:
                - 1 byte of function type (VARTYPEF_FUNC | VARTYPEV_LABEL for a PROC, VARTYPEF_FUNC | the value type for a FUNC)
                - 2 bytes of variable offset
            branches:
                - 1 branch of statement lines
    */
    uint8_t data[3];
    data[0] = functype;
    data[1] = (uint8_t)( varoffs >> UINT8_C(8) );
    data[2] = (uint8_t)  varoffs;
    if ( !comp_create_node( comp, pnode, NT_PROCSTMT, UINT8_C(1), UINT16_C(3), data, stmtlines ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_callstmt( compiler_t* comp, node_t** pnode ) {
    // call-stmt := TOK_CALL ident [ TOK_LPAREN [ expr-list ] TOK_RPAREN ] .
    if ( comp->currtok != TOK_CALL || !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( comp->currtok != TOK_NUMIDENT ) {
        comp_error( comp, "Procedure name expected" );
        return false;
    }
    uint16_t namelen = 0;
    uint8_t* namedata = comp_param_data( comp, VARTYPEV_FLOAT, &namelen );
    if ( namedata == 0 ) {
        return false;
    }
    if ( !comp_fetchtok( comp ) ) {
        free( namedata );
        return false;
    }
    node_t* exprlist = NODE_NONE;
    if ( comp->currtok == TOK_LPAREN && comp_fetchtok( comp ) ) {
        if ( comp->currtok != TOK_RPAREN ) {
            comp_eat_callargs( comp, &exprlist );
        }
        if ( comp->currtok != TOK_RPAREN || !comp_fetchtok( comp ) ) {
            free( namedata );
            comp_error( comp, "Closing parenthesis ')' expected" );
            return false;
        }
    }
    /*
        NT_CALLSTMT     CALL statement
            data:
                - 1 byte of type indicator, n bytes of the procedure name (resolved by the code generator: the PROC may follow)
            branches:
                - argument expression list (can be empty)
    */
    bool ok = comp_create_node( comp, pnode, NT_CALLSTMT, UINT8_C(1), namelen, namedata, exprlist ) && *pnode != NODE_NONE;
    free( namedata );
    if ( !ok ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

// local-item := any-base-var-ref | empty-array-ref | array-decl .
static bool comp_eat_localitem( compiler_t* comp, node_t** pnode ) {
    if ( comp_at_emptyarray( comp ) ) {
        return comp_eat_emptyarrayref( comp, pnode );        // LOCAL A(): a local copy of the array A, same shape, zeroed
    }
    uint8_t t = comp->currtok;
    if ( t == TOK_NUMIDENT || t == TOK_INTIDENT || t == TOK_STRIDENT ) {
        comp_push_context( comp );
        bool decl = comp_fetchtok( comp ) && comp->currtok == TOK_LPAREN;
        comp_pop_context( comp );
        if ( decl ) {
            return comp_eat_arraydecl( comp, pnode );        // LOCAL A(10): a new array
        }
    }
    return comp_eat_anybasevarref( comp, pnode );
}

bool comp_eat_localstmt( compiler_t* comp, node_t** pnode ) {
    // local-stmt := TOK_LOCAL local-item { TOK_COMMA local-item } .
    if ( comp->currtok != TOK_LOCAL || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* var = NODE_NONE;
    if ( !comp_eat_localitem( comp, &var ) || var == NODE_NONE ) {
        comp_error( comp, "Variable expected" );
        return false;
    }
    if ( !comp_create_node( comp, pnode, NT_LOCALSTMT, UINT8_C(1), UINT16_C(0), 0, var ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    while ( comp->currtok == TOK_COMMA ) {
        var = NODE_NONE;
        if ( !comp_fetchtok( comp ) || !comp_eat_localitem( comp, &var ) || var == NODE_NONE ) {
            comp_error( comp, "Variable expected" );
            return false;
        }
        if ( !comp_add_branch( comp, *pnode, var ) ) {
            out_of_memory( comp );
            return false;
        }
    }
    return true;
}

bool comp_eat_exitstmt( compiler_t* comp, node_t** pnode ) {
    // exit-stmt := ( TOK_EXIT | TOK_LEAVE | TOK_ITERATE ) [ dec-lit ] .
    uint8_t kind = comp->currtok == TOK_ITERATE ? 2 : ( comp->currtok == TOK_EXIT || comp->currtok == TOK_LEAVE ) ? 1 : 0;
    if ( kind == 0 || !comp_fetchtok( comp ) ) {
        return false;
    }
    double num = 1.0;
    uint8_t tok = comp->currtok;
    if ( kind == 1 && ( tok == TOK_PROC || tok == TOK_FUNC || tok == TOK_FN ) ) {
        // EXIT PROC, EXIT FUNC, EXIT FN: leave the procedure / function (kind 3)
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        uint8_t data3[3] = { 3, 0, 0 };
        if ( !comp_create_node( comp, pnode, NT_EXITSTMT, UINT8_C(0), UINT16_C(3), data3 ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( tok == TOK_DECLIT || ( tok >= TOK_DEC0 && tok <= TOK_DEC9 ) ) {
        num = tok == TOK_DECLIT ? comp->number : (double)( tok - TOK_DEC0 );
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        if ( !( num >= 1.0 && num <= 65535.0 ) ) {
            comp_error( comp, "Invalid loop number" );
            return false;
        }
    }
    /*
        NT_EXITSTMT         EXIT / LEAVE / ITERATE statement
            data:
                - 1 byte of kind (1 = EXIT or LEAVE, 2 = ITERATE, 3 = EXIT PROC / FUNC / FN), 2 bytes of loop number (0 for kind 3)
    */
    uint16_t loopnum = (uint16_t) num;
    uint8_t data[3];
    data[0] = kind;
    data[1] = (uint8_t)( loopnum >> UINT8_C(8) );
    data[2] = (uint8_t)  loopnum;
    if ( !comp_create_node( comp, pnode, NT_EXITSTMT, UINT8_C(0), UINT16_C(3), data ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_repeatstmt( compiler_t* comp, node_t** pnode ) {
    // repeat-stmt := TOK_REPEAT .
    if ( comp->currtok != TOK_REPEAT || !comp_fetchtok( comp ) ) {
        return false;
    }
    return comp_make_simple_stmt( comp, pnode, NT_REPEATSTMT );
}

// until-stmt := TOK_UNTIL num-expr .   while-stmt := TOK_WHILE num-expr .
static bool comp_eat_condstmt( compiler_t* comp, node_t** pnode, uint8_t tok, uint8_t nodetype ) {
    if ( comp->currtok != tok || !comp_fetchtok( comp ) ) {
        return false;
    }
    node_t* expr = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &expr ) || expr == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    return comp_make_expr_stmt( comp, pnode, nodetype, expr );
}

bool comp_eat_untilstmt( compiler_t* comp, node_t** pnode ) {
    return comp_eat_condstmt( comp, pnode, TOK_UNTIL, NT_UNTILSTMT );
}

bool comp_eat_whilestmt( compiler_t* comp, node_t** pnode ) {
    return comp_eat_condstmt( comp, pnode, TOK_WHILE, NT_WHILESTMT );
}

bool comp_eat_wendstmt( compiler_t* comp, node_t** pnode ) {
    // wend-stmt := TOK_WEND .
    if ( comp->currtok != TOK_WEND || !comp_fetchtok( comp ) ) {
        return false;
    }
    return comp_make_simple_stmt( comp, pnode, NT_WENDSTMT );
}

bool comp_eat_uendstmt( compiler_t* comp, node_t** pnode ) {
    // uend-stmt := TOK_UEND .
    if ( comp->currtok != TOK_UEND || !comp_fetchtok( comp ) ) {
        return false;
    }
    return comp_make_simple_stmt( comp, pnode, NT_UENDSTMT );
}

bool comp_eat_onstmt( compiler_t* comp, node_t** pnode ) {
    // on-stmt := TOK_ON num-expr goto-kw goto-target { TOK_COMMA goto-target } .
    if ( comp->currtok != TOK_ON || !comp_fetchtok( comp ) ) {
        return false;
    }
    if ( ( comp->currtok == TOK_NUMIDENT && strcmp( comp->param, "ERROR" ) == 0 ) || ( comp->currtok == TOK_XFUNC && comp->currext == XF_ERROR ) ) {
        // ON ERROR GOTO target | ON ERROR GOSUB target | ON ERROR GOTO 0 | ON ERROR OFF  (ERROR is an extension word; the old identifier form still reads)
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        uint8_t kind = ERRT_OFF;
        node_t* target = NODE_NONE;
        if ( comp->currtok == TOK_OFF ) {
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
        } else {
            uint8_t gotok = TOK_EOL;
            if ( !comp_eat_gotokw( comp, &gotok ) ) {
                comp_error( comp, "GOTO, GOSUB or OFF expected" );
                return false;
            }
            kind = gotok == TOK_GOTO ? ERRT_GOTO : ERRT_GOSUB;
            if ( gotok == TOK_GOTO && comp->currtok == TOK_DEC0 ) {     // ON ERROR GOTO 0: the same as OFF (as in other BASICs)
                kind = ERRT_OFF;
                if ( !comp_fetchtok( comp ) ) {
                    return false;
                }
            } else if ( !comp_eat_gototarget( comp, &target ) || target == NODE_NONE ) {
                comp_error( comp, "Jump target expected" );
                return false;
            }
        }
        /*
            NT_ERRTRAPSTMT  ON ERROR statement
                data: 1 byte, ERRT_* kind
                branches: the goto target (not with ERRT_OFF)
        */
        if ( !( target == NODE_NONE ? comp_create_node( comp, pnode, NT_ERRTRAPSTMT, UINT8_C(0), UINT16_C(1), &kind ) :
                comp_create_node( comp, pnode, NT_ERRTRAPSTMT, UINT8_C(1), UINT16_C(1), &kind, target ) ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( comp->currtok == TOK_MOUSE ) {
        // ON MOUSE GOTO target | ON MOUSE GOSUB target | ON MOUSE OFF
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        uint8_t kind = ERRT_OFF;
        node_t* target = NODE_NONE;
        if ( comp->currtok == TOK_OFF ) {
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
        } else {
            uint8_t gotok = TOK_EOL;
            if ( !comp_eat_gotokw( comp, &gotok ) ) {
                comp_error( comp, "GOTO, GOSUB or OFF expected" );
                return false;
            }
            kind = gotok == TOK_GOTO ? ERRT_GOTO : ERRT_GOSUB;
            if ( !comp_eat_gototarget( comp, &target ) || target == NODE_NONE ) {
                comp_error( comp, "Jump target expected" );
                return false;
            }
        }
        if ( !( target == NODE_NONE ? comp_create_node( comp, pnode, NT_ONMOUSESTMT, UINT8_C(0), UINT16_C(1), &kind ) :
                comp_create_node( comp, pnode, NT_ONMOUSESTMT, UINT8_C(1), UINT16_C(1), &kind, target ) ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( comp->currtok == TOK_KEY ) {
        // ON KEY GOTO target | ON KEY GOSUB target | ON KEY OFF     (a key went down or was let go: KEY$("EVENT") tells which)
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        uint8_t kind = ERRT_OFF;
        node_t* target = NODE_NONE;
        if ( comp->currtok == TOK_OFF ) {
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
        } else {
            uint8_t gotok = TOK_EOL;
            if ( !comp_eat_gotokw( comp, &gotok ) ) {
                comp_error( comp, "GOTO, GOSUB or OFF expected" );
                return false;
            }
            kind = gotok == TOK_GOTO ? ERRT_GOTO : ERRT_GOSUB;
            if ( !comp_eat_gototarget( comp, &target ) || target == NODE_NONE ) {
                comp_error( comp, "Jump target expected" );
                return false;
            }
        }
        if ( !( target == NODE_NONE ? comp_create_node( comp, pnode, NT_ONKEYSTMT, UINT8_C(0), UINT16_C(1), &kind ) :
                comp_create_node( comp, pnode, NT_ONKEYSTMT, UINT8_C(1), UINT16_C(1), &kind, target ) ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( comp->currtok == TOK_XFUNC && comp->currext == XF_JOY ) {
        // ON JOY GOTO target | ON JOY GOSUB target | ON JOY OFF     (a button was pressed or released, a pad was plugged in or out)
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        uint8_t kind = ERRT_OFF;
        node_t* target = NODE_NONE;
        if ( comp->currtok == TOK_OFF ) {
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
        } else {
            uint8_t gotok = TOK_EOL;
            if ( !comp_eat_gotokw( comp, &gotok ) ) {
                comp_error( comp, "GOTO, GOSUB or OFF expected" );
                return false;
            }
            kind = gotok == TOK_GOTO ? ERRT_GOTO : ERRT_GOSUB;
            if ( !comp_eat_gototarget( comp, &target ) || target == NODE_NONE ) {
                comp_error( comp, "Jump target expected" );
                return false;
            }
        }
        if ( !( target == NODE_NONE ? comp_create_node( comp, pnode, NT_ONJOYSTMT, UINT8_C(0), UINT16_C(1), &kind ) :
                comp_create_node( comp, pnode, NT_ONJOYSTMT, UINT8_C(1), UINT16_C(1), &kind, target ) ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( comp->currtok == TOK_SPRITE ) {
        // ON SPRITE GOTO target | ON SPRITE GOSUB target | ON SPRITE OFF     (a sprite path has reached E n: SPRITE("EVENT") fetches it)
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        uint8_t kind = ERRT_OFF;
        node_t* target = NODE_NONE;
        if ( comp->currtok == TOK_OFF ) {
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
        } else {
            uint8_t gotok = TOK_EOL;
            if ( !comp_eat_gotokw( comp, &gotok ) ) {
                comp_error( comp, "GOTO, GOSUB or OFF expected" );
                return false;
            }
            kind = gotok == TOK_GOTO ? ERRT_GOTO : ERRT_GOSUB;
            if ( !comp_eat_gototarget( comp, &target ) || target == NODE_NONE ) {
                comp_error( comp, "Jump target expected" );
                return false;
            }
        }
        if ( !( target == NODE_NONE ? comp_create_node( comp, pnode, NT_ONSPRSTMT, UINT8_C(0), UINT16_C(1), &kind ) :
                comp_create_node( comp, pnode, NT_ONSPRSTMT, UINT8_C(1), UINT16_C(1), &kind, target ) ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( comp->currtok == TOK_XFUNC && comp->currext == XF_UI ) {
        // ON UI GOTO target | ON UI GOSUB target | ON UI OFF     (a widget has queued an event: UI("EVENT") fetches it)
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        uint8_t kind = ERRT_OFF;
        node_t* target = NODE_NONE;
        if ( comp->currtok == TOK_OFF ) {
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
        } else {
            uint8_t gotok = TOK_EOL;
            if ( !comp_eat_gotokw( comp, &gotok ) ) {
                comp_error( comp, "GOTO, GOSUB or OFF expected" );
                return false;
            }
            kind = gotok == TOK_GOTO ? ERRT_GOTO : ERRT_GOSUB;
            if ( !comp_eat_gototarget( comp, &target ) || target == NODE_NONE ) {
                comp_error( comp, "Jump target expected" );
                return false;
            }
        }
        if ( !( target == NODE_NONE ? comp_create_node( comp, pnode, NT_ONUISTMT, UINT8_C(0), UINT16_C(1), &kind ) :
                comp_create_node( comp, pnode, NT_ONUISTMT, UINT8_C(1), UINT16_C(1), &kind, target ) ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    if ( comp->currtok == TOK_NUMIDENT && strcmp( comp->param, "COLLISION" ) == 0 ) {
        // ON COLLISION GOTO target | ON COLLISION GOSUB target | ON COLLISION OFF
        if ( !comp_fetchtok( comp ) ) {
            return false;
        }
        uint8_t kind = ERRT_OFF;
        node_t* target = NODE_NONE;
        if ( comp->currtok == TOK_OFF ) {
            if ( !comp_fetchtok( comp ) ) {
                return false;
            }
        } else {
            uint8_t gotok = TOK_EOL;
            if ( !comp_eat_gotokw( comp, &gotok ) ) {
                comp_error( comp, "GOTO, GOSUB or OFF expected" );
                return false;
            }
            kind = gotok == TOK_GOTO ? ERRT_GOTO : ERRT_GOSUB;
            if ( !comp_eat_gototarget( comp, &target ) || target == NODE_NONE ) {
                comp_error( comp, "Jump target expected" );
                return false;
            }
        }
        if ( !( target == NODE_NONE ? comp_create_node( comp, pnode, NT_ONCOLLSTMT, UINT8_C(0), UINT16_C(1), &kind ) :
                comp_create_node( comp, pnode, NT_ONCOLLSTMT, UINT8_C(1), UINT16_C(1), &kind, target ) ) || *pnode == NODE_NONE ) {
            out_of_memory( comp );
            return false;
        }
        return true;
    }
    node_t* expr = NODE_NONE;
    if ( !comp_eat_numexpr( comp, &expr ) || expr == NODE_NONE ) {
        comp_error( comp, "Numeric expression expected" );
        return false;
    }
    uint8_t gotok = TOK_EOL;
    if ( !comp_eat_gotokw( comp, &gotok ) ) {
        comp_error( comp, "GOTO or GOSUB expected" );
        return false;
    }
    /*
        NT_ONSTMT           ON statement
            data:
                - 1 byte of GOTO/GOSUB token
            branches:
                - 1 branch of numeric expression
                - 1 or more branches of goto/gosub targets
    */
    if ( !comp_create_node( comp, pnode, NT_ONSTMT, UINT8_C(1), UINT16_C(1), &gotok, expr ) || *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    for (;;) {
        node_t* target = NODE_NONE;
        if ( !comp_eat_gototarget( comp, &target ) || target == NODE_NONE ) {
            comp_error( comp, "Jump target expected" );
            return false;
        }
        if ( !comp_add_branch( comp, *pnode, target ) ) {
            out_of_memory( comp );
            return false;
        }
        if ( comp->currtok != TOK_COMMA || !comp_fetchtok( comp ) ) {
            break;
        }
    }
    return true;
}

bool comp_eat_controlflowstmt( compiler_t* comp, node_t** pnode ) {
    // control-flow-stmt := for-stmt | next-stmt | goto-stmt | return-stmt | label-stmt | end-stmt | pop-stmt |
    //                      again-stmt | repeat-stmt | until-stmt | while-stmt | wend-stmt | uend-stmt | on-stmt |
    //                      singleline-if-stmt | multiline-if-stmt .
    // [ NT_CONTROLFLOWSTMT - not generated ]
    if ( comp_eat_forstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_nextstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_gotostmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_returnstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_labelstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_endstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_popstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_againstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_exitstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_procstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_resumestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_debugstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_pokestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_callstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_localstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_repeatstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_untilstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_whilestmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_wendstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_uendstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_onstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_singlelineifstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_multilineifstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

bool comp_eat_stmt( compiler_t* comp, node_t** pnode ) {
    // stmt := io-stmt | prog-stmt | assign-stmt | control-flow-stmt .
    // [ NT_STMT - not generated ]
    if ( comp_eat_iostmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_progstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_assignstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    if ( comp_eat_controlflowstmt( comp, pnode ) && *pnode != NODE_NONE ) {
        return true;
    }
    return false;
}

bool comp_eat_stmtlist( compiler_t* comp, node_t** pnode ) {
    // stmt-list := stmt { TOK_COLON stmt } .
    /*
        NT_STMTLIST         Statement list
            branches:
                - 2 or more statements
            immediate processing:
                - generated only if more than 1 statement
    */
    return comp_eat_list( comp, pnode, NT_STMTLIST, comp_eat_stmt, TOK_COLON, "Statement expected" );
}

bool comp_eat_stmtline( compiler_t* comp, node_t** pnode ) {
    // stmt-line := [ stmt-list ] [ TOK_QUOLIT ] TOK_EOL .   -- a line with nothing but a comment has no statement list
    uint32_t lnum = comp->iter.hdr.lineno;
    node_t* stmtlist = NODE_NONE;
    if ( !comp_eat_stmtlist( comp, &stmtlist ) || stmtlist == NODE_NONE ) {
        if ( comp->currtok != TOK_QUOLIT ) {
            return false;
        }
    }
    if ( comp->currtok == TOK_QUOLIT ) {
        comp_fetchtok( comp );
    }
    if ( comp->currtok != TOK_EOL ) {
        comp_error( comp, "End of line expected" );
        return false;
    }
    // ATTN: May return false at the end of text!
    comp_fetchtok( comp );
    /*
        NT_STMTLINE         Statement line
            data:
                - 3 bytes of line number (not present in direct mode)
            branches:
                - 1 branch of statement list (none if the line contains only a comment)
                - this is the root node for direct mode
    */
    uint8_t data[3];
    data[0] = (uint8_t)( lnum >> UINT8_C(16) );
    data[1] = (uint8_t)( lnum >> UINT8_C(8) );
    data[2] = (uint8_t)  lnum;
    uint16_t datalen = lnum == LINENO_DEL ? UINT16_C(0) : UINT16_C(3);
    // create node
    if ( !comp_create_node( comp, pnode, NT_STMTLINE, stmtlist != NODE_NONE ? UINT8_C(1) : UINT8_C(0), datalen, data, stmtlist ) ||
        *pnode == NODE_NONE ) {
        out_of_memory( comp );
        return false;
    }
    return true;
}

bool comp_eat_stmtlines( compiler_t* comp, node_t** pnode ) {
    // stmt-lines := stmt-line { stmt-line } .
    /*
        NT_STMTLINES        Statement lines
            branches:
                - 2 or more statement lines
            immediate processing:
                - generated only if more than 1 statement
                - this is the root node for program mode
    */
    return comp_eat_list( comp, pnode, NT_STMTLINES, comp_eat_stmtline, TOK_EOL, "Statement line expected" );
}

bool comp_nextline( compiler_t* comp ) {
    if ( !step_iterate_program( &comp->iter ) ) {
        return false;
    }
    comp->tokp = comp->iter.tok;
    comp->tokend = comp->tokp + iter_remaining( &comp->iter, comp->tokp );
    comp->currtok = TOK_NONE;
    return true;
}

bool comp_fetchtok( compiler_t* comp ) {
NEXTTOK:
    if ( comp->tokp == 0 ) {
        return false;
    }
    if ( comp->currtok == TOK_EOL ) {
        if ( comp->iter.hdr.lineno != LINENO_NONE ) {
            if ( !comp_nextline( comp ) ) {
                return false;
            }
            goto NEXTTOK;
        }
        return false;
    }
SKIPTOK:;       // (a label can only precede a statement, not a declaration, before C23: clang and older GCC reject it)
    uint8_t tok = comp->currtok = *comp->tokp++;
if ( basdbg_on( BASDBG_PARSE ) ) {
        printf( "[parse] token %02" PRIX8 "\n", tok );
    }
    if ( tok == TOK_EOL ) {
        --comp->tokp;
        return true;
    }
    if ( tok == TOK_SPACE ) {
        goto SKIPTOK;
    }
    static const struct {
        uint8_t tok;
        bool (*read_fn)( rbuf_t*, char** );
    } littbl[] = {
        { TOK_IDENT, read_ident }, { TOK_NUMIDENT, read_ident }, { TOK_STRIDENT, read_ident }, { TOK_INTIDENT, read_ident },
        { TOK_STRLIT, read_strlit }, { TOK_HEXLIT, read_hexlit }, { TOK_DECLIT, read_declit }, { TOK_OCTLIT, read_octlit },
        { TOK_QUALIT, read_qualit }, { TOK_BINLIT, read_binlit }, { TOK_SHLLIT, read_shllit }, { TOK_QUOLIT, read_quolit },
        { TOK_BRKLIT, read_brklit }, { TOK_BRCLIT, read_brclit }, { 0, 0 }
    };
    ri_sigil = false;    // for identifiers, we DON'T want the sigil to be returned
    for ( int i=0; littbl[i].tok; ++i ) {
        if ( littbl[i].tok == tok ) {
            --comp->tokp;
            rbuf_t rbuf;
            init_rbuf( &rbuf, comp->tokp, comp->tokend > comp->tokp ? (size_t)( comp->tokend - comp->tokp ) : 0 );
            if ( !littbl[i].read_fn( &rbuf, &comp->param ) ) {
                return false;
            }
            comp->tokp += rbuf.rpos;
            int base = 0;
            switch ( tok ) {
                case TOK_HEXLIT: base = 16; goto NONDEC;
                case TOK_OCTLIT: base = 8; goto NONDEC;
                case TOK_QUALIT: base = 4; goto NONDEC;
                case TOK_BINLIT: base = 2; goto NONDEC;
                default:
                    break;
                case TOK_DECLIT:
                    comp->number = strtod( comp->param, 0 );
                    break;
                NONDEC:
                    comp->number = (double)((int64_t)(strtoull( comp->param, 0, base )));
                    break;
            }
            return true;
        }
    }
    if ( is_sngchrtok( tok ) || ( tok >= TOK_DEC0 && tok <= TOK_DEC9 ) ) {
        return true;
    } else if ( is_keyword2( tok ) ) {
        return true;
    } else if ( tok == TOK_XFUNC ) {                // an extension word: one more byte names it
        if ( comp->tokp >= comp->tokend || xkeyword_name( *comp->tokp ) == 0 ) {
            --comp->tokp;
            return false;
        }
        comp->currext = *comp->tokp++;
        return true;
    }
    // unknown token, back up
    --comp->tokp;
    return false;
}

bool begin_comp( compiler_t* comp ) {

    if ( comp->syntree != NODE_NONE ) {
        comp_error( comp, "Internal error (syntax tree already exists)" );
        return false;
    }

    // fetch first token
    if ( !comp_fetchtok( comp ) ) {
if ( basdbg_on( BASDBG_PARSE ) ) {
            printf( "[parse] empty line\n" );
        }
        return false;
    }

    return true;
}

void run_compiler( compiler_t* comp ) {

    // begin compilation
    if ( !begin_comp( comp ) ) {
        return;
    }

    // compile statement lines
    if ( !comp_eat_stmtlines( comp, &comp->syntree ) || comp->syntree == NODE_NONE ) {
        comp_error( comp, "Statement lines expected" );
        return;
    }

    if ( comp->currtok != TOK_EOL ) {
        comp_error( comp, "Internal error (not at end of text)" );
        return;
    }
}

// EVAL: compiles the tokens of ONE expression (a number expression, or a string expression when wantstr) to a syntax tree whose root is the
// NT_NUMEXPR / NT_STREXPR node. Errors end in comp_error() like those of run_compiler().
void run_compiler_expr( compiler_t* comp, bool wantstr ) {
    if ( !begin_comp( comp ) || comp->currtok == TOK_EOL ) {
        comp_error( comp, wantstr ? "String expression expected" : "Numeric expression expected" );
        return;
    }
    node_t* expr = NODE_NONE;
    bool ok = wantstr ? comp_eat_strexpr( comp, &expr ) : comp_eat_numexpr( comp, &expr );
    if ( !ok || expr == NODE_NONE ) {
        comp_error( comp, wantstr ? "String expression expected" : "Numeric expression expected" );
        return;
    }
    if ( comp->currtok != TOK_EOL ) {
        comp_error( comp, "Syntax error" );
        return;
    }
    comp->syntree = expr;
}
