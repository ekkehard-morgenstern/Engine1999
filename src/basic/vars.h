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

#ifndef VARS_H
#define VARS_H  1

#ifndef STDTYPES_H
#include "stdtypes.h"
#endif

/*
The variable memory holds all the variables of the program (or direct mode line).

Every variable is a separate heap allocation (a var_t) and is addressed by its variable number, an index into
a table of pointers. The variable number is what the code generator stores in the instructions (and what the
compiler stores in the syntax tree), so it stays valid for as long as the variable exists, regardless of what
happens to the heap. The numbers of deleted variables are reused.

There are no fixed memory areas any more: variable names, strings, array elements and function parameter
lists are heap allocated and limited only by available memory. The only limit is the variable number: it is
a 16-bit value (VAROFFS_NONE is reserved), so there can be at most 65535 variables.

Variable types:

        +---+---+---+---++---+---+---+---+
        | . | . | f | s || e | e | e | e |
        +---+---+---+---++---+---+---+---+

        f - user-defined function (supertype 0 only)
        s - supertype (0=regular, 1=array)
        e - element type
            0000 - floating-point (64 bit IEEE)
            0001 - integer (16 bit)
            0010 - string (heap allocated, with a length)
            0011 - label (16 bit offset into code memory)
            0100 .. 1111 reserved

Variables with the same name but a different type are distinct (like A and A$ and A%, or A and A(...)).
A user-defined function variable has a list of parameters (type and name) and a code offset.
Arrays are addressed by one index per dimension, each in 0 .. dimension-1.
New variables are initialized to zero, the empty string, or CODEOFFS_NONE (labels and functions).
*/

#define VARTYPEF_FUNC   UINT8_C(0X20)
#define VARTYPEF_ARRAY  UINT8_C(0X10)
#define VARTYPEM_BASE   UINT8_C(0X03)
#define VARTYPEM_INVAL  UINT8_C(0XCC)
#define VARTYPEV_FLOAT  UINT8_C(0X00)
#define VARTYPEV_INT    UINT8_C(0X01)
#define VARTYPEV_STR    UINT8_C(0X02)
#define VARTYPEV_LABEL  UINT8_C(0X03)

#define VAROFFS_NONE    UINT16_C(0XFFFF)    // no variable (variable numbers are 0 .. 65534)

#define MAXDIM          6U
#define MAXPARAM        8U
#define MAXVARS         65535U              // maximum number of variables
#define MAXELEMS        UINT32_C(0X10000000)    // maximum number of elements of an array

typedef struct _usrparam_t {
    const char* paramname;
    uint8_t     paramtype;
} usrparam_t;

typedef union _varvalue_t {
    struct {
        const char* strptr;     // vmem_get_var(): points into the variable (valid until it is modified), NULL if empty
        size_t      strlen;     // vmem_set_var(): the string is copied, NULL and 0 stand for the empty string
    };
    double      dblval;
    int16_t     intval;
    uint32_t    lbloffs;
    uint32_t    codeoffs;
} varvalue_t;

typedef struct _vstr_t {
    char*       ptr;            // NUL-terminated copy, NULL if empty
    size_t      len;
} vstr_t;

// DIM a(ASSOC): an associative array. The keys are strings (binary safe, case sensitive); the entries are in a hash table of chains that doubles when it holds
// more entries than buckets, so an access takes about the same time however many entries there are.
typedef struct _assoc_entry_t {
    struct _assoc_entry_t*  next;       // next entry in the bucket
    uint32_t                hash;
    uint32_t                keylen;
    union {
        double              dbl;
        int16_t             intval;
        vstr_t              str;
    } v;
    char                    key[1];     // keylen bytes (and a zero byte), allocated with the entry
} assoc_entry_t;

typedef struct _assoc_t {
    assoc_entry_t**         buckets;
    size_t                  numbuckets; // a power of 2
    size_t                  count;
} assoc_t;

typedef struct _var_t {
    struct _var_t*  hashnext;   // next variable in the hash bucket
    uint16_t        num;        // the variable number
    uint8_t         type;
    char*           name;
    union {                     // regular variable, label or function
        double      dbl;
        int16_t     intval;
        vstr_t      str;
        uint32_t    codeoffs;   // label or function
    } v;
    uint8_t         numdims;    // array
    uint32_t        dims[MAXDIM];   // elements per dimension (a dynamic array: the used elements)
    int32_t         lbound[MAXDIM]; // the lowest subscript per dimension (OPTION BASE, 0 by default)
    size_t          slice[MAXDIM];  // elements to skip for one step in the dimension
    size_t          numelems;       // elements in use (all of them in a static array)
    size_t          capelems;       // elements allocated (>= numelems; the rest is zero / empty: a dynamic array grows into it)
    uint16_t        aliassrc;       // array parameter: the number + 1 of the array whose elements it uses
    uint32_t        aliasrefs;      // the array parameters that use this array's elements now (it cannot be moved meanwhile)
    assoc_t*        assoc;          // DIM a(ASSOC): the entries (NULL in any other array); an array parameter shares it
    bool            dynamic;        // DIM a(DYNAMIC): one dimension, grows when an element beyond the used ones is written
    union {
        double*     dbls;
        int16_t*    ints;
        vstr_t*     strs;
        void*       any;
    } elems;
    bool            aliased;    // array: the elements belong to another array (an array parameter during a call)
    uint8_t         numparams;  // function
    struct {
        uint8_t     type;
        char*       name;
        uint16_t    varoffs;    // the variable of this name and type, looked up by the first call (VAROFFS_NONE: not yet)
    } params[MAXPARAM];
} var_t;

typedef struct _varmem_t {
    const char*     errtext;    // why the last vmem_set_var() failed (NULL: the subscript is out of range)
    int32_t         defbase;    // the lower bound of arrays created from now on (OPTION BASE)
    void*           userdata;
    void            (*report)( struct _varmem_t*, void*, const char* );
    void            (*halt)( struct _varmem_t*, void* ) ATTR_NORETURN;
    var_t**         table;      // variable number -> variable (NULL if not in use)
    size_t          numslots;   // used part of the table
    size_t          maxslots;   // allocated size of the table
    size_t          firstfree;  // no free slot below this number
    size_t          numvars;    // number of variables in use
    var_t**         buckets;    // hash table
    size_t          numbuckets;
} varmem_t;

void init_varmem( varmem_t* vmem );         // doesn't free anything: call cleanup_varmem() first if it is in use
void cleanup_varmem( varmem_t* vmem );      // deletes all variables

var_t* vmem_var( varmem_t* vmem, uint16_t varnum );     // NULL if there's no such variable

/*
WARNING: The return value of vmem_lookup_var() doesn't indicate find success.
If it returns true with VAROFFS_NONE, the variable was not found.
*/
bool vmem_lookup_var( varmem_t* vmem, uint8_t vartype, const char* name, uint16_t* poutoffs );
bool vmem_create_var( varmem_t* vmem, uint8_t vartype, const char* name, uint8_t numdims, const uint16_t* dims,
    uint8_t numparams, const usrparam_t* params, uint16_t* poutoffs );
// DIM a(DYNAMIC): an empty array of one dimension with room for VMEM_DYNINIT elements; it grows by writing beyond its end
#define VMEM_DYNINIT    10U
bool vmem_create_dynamic( varmem_t* vmem, uint8_t vartype, const char* name, uint16_t* poutoffs );
// OPTION BASE a(), l: the lower bound of every dimension of one array
bool vmem_set_lbound( varmem_t* vmem, uint16_t varoffs, int32_t lbound );
// REDIM a(n, ...): a dynamic array gets exactly n used elements (new ones 0 / ""), a static one the new dimensions (the elements that
// have a place in both shapes are kept). Returns NULL if it worked, else the error text (an array parameter cannot be resized).
const char* vmem_redim( varmem_t* vmem, uint16_t varoffs, uint8_t numdims, const uint32_t* dims );
// whether a write beyond the end of a dynamic array makes it grow (default yes; ENGINE1999_NOAUTOEXPAND=1 or --no-autoexpand: no)
void vmem_set_autoexpand( bool on );
// DIM a(ASSOC): an empty associative array (keys are strings). A subscript of the wrong kind, an undefined key on reading and REDIM are errors; the text of
// the error is in vmem->errtext when these return false.
bool vmem_create_assoc( varmem_t* vmem, uint8_t vartype, const char* name, uint16_t* poutoffs );
bool vmem_assoc_get( varmem_t* vmem, uint16_t varoffs, uint8_t vartype, const char* key, size_t keylen, varvalue_t* pvalue );
bool vmem_assoc_set( varmem_t* vmem, uint16_t varoffs, uint8_t vartype, const char* key, size_t keylen, const varvalue_t* pvalue );
// CLEAR a, b$, c(): one variable gets 0 / "", an array is emptied (an associative one loses all its entries)
bool vmem_clear_var( varmem_t* vmem, uint16_t varoffs );
bool vmem_delete_var( varmem_t* vmem, uint16_t varoffs );
// CLEAR: sets all numeric variables to 0, all strings to "" and empties all arrays (they keep their dimensions);
// labels, functions and the hidden compiler variables (names starting with '@') are left alone
void vmem_clear_vars( varmem_t* vmem );
// CHAIN: copies the values of the variables of <src> to the variables of <dst> that have the same type and name (arrays only
// if they have the same dimensions); everything else in <dst> stays as it is. Labels, functions and hidden variables are skipped.
void vmem_copy_vars( varmem_t* dst, varmem_t* src );
bool vmem_erase_array( varmem_t* vmem, uint16_t varoffs );

// The storage of an array, as saved while a PROC / FUNC call has the array as its parameter or as a LOCAL variable.
typedef struct _vmem_arraystate_t {
    uint8_t     numdims;
    uint32_t    dims[MAXDIM];
    int32_t     lbound[MAXDIM];
    size_t      slice[MAXDIM];
    size_t      numelems;
    size_t      capelems;
    void*       elems;
    bool        aliased;
    bool        dynamic;
    uint16_t    aliassrc;
    assoc_t*    assoc;
} vmem_arraystate_t;

// dst becomes the same array as src (an array parameter: no copy, both names see the same elements); the old state of dst is saved
bool vmem_array_alias( varmem_t* vmem, uint16_t dstoffs, uint16_t srcoffs, vmem_arraystate_t* saved );
// a LOCAL array: dst gets new zeroed elements of its current shape; the old state is saved
bool vmem_array_fresh( varmem_t* vmem, uint16_t dstoffs, vmem_arraystate_t* saved );
// puts the saved state back and frees the elements that the variable owned meanwhile (a fresh array)
void vmem_array_restore( varmem_t* vmem, uint16_t varoffs, vmem_arraystate_t* saved );     // resets all elements: 0 or the empty string
bool vmem_get_var( varmem_t* vmem, uint16_t varoffs, uint8_t vartype, uint8_t numdims, const int32_t* diminx,
    varvalue_t* pvalue );
bool vmem_set_var( varmem_t* vmem, uint16_t varoffs, uint8_t vartype, uint8_t numdims, const int32_t* diminx,
    const varvalue_t* pvalue );

// user-defined function variables: type (incl. VARTYPEF_FUNC), number of parameters, code offset (CODEOFFS_NONE if undefined)
bool vmem_get_func_info( varmem_t* vmem, uint16_t varoffs, uint8_t* pfunctype, uint8_t* pnumparams, uint32_t* pcodeoffs );
// type and name of a parameter (the name belongs to the variable)
bool vmem_get_var_name( varmem_t* vmem, uint16_t varoffs, const char** pname );   // the name is owned by the variable
bool vmem_get_func_param( varmem_t* vmem, uint16_t varoffs, uint8_t index, uint8_t* pparamtype, const char** pname );
// the same for a call: the type and the variable number of the parameter's variable (VAROFFS_NONE if there is no such variable). The number is
// remembered in the function, so only the first call looks the name up; vmem_delete_var() forgets all remembered numbers.
bool vmem_get_func_paramvar( varmem_t* vmem, uint16_t varoffs, uint8_t index, uint8_t* pparamtype, uint16_t* pparamoffs );

#endif
