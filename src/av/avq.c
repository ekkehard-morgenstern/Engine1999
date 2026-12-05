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

#include "avq.h"

uint64_t avq_now( void ) {
    struct timespec ts;
    memset( &ts, 0, sizeof(ts) );
    clock_gettime( CLOCK_MONOTONIC, &ts );
    return (uint64_t) ts.tv_sec * UINT64_C(1000000000) + (uint64_t) ts.tv_nsec;
}

void avq_init( avq_t* q ) {
    __atomic_store_n( &q->head, (avmsg_t*) 0, __ATOMIC_RELEASE );
    __atomic_store_n( &q->seq, UINT64_C(0), __ATOMIC_RELEASE );
}

uint64_t avq_push( avq_t* q, avmsg_t* m ) {
    uint64_t seq = __atomic_fetch_add( &q->seq, UINT64_C(1), __ATOMIC_RELAXED );
    m->seq = seq;
    avmsg_t* h = __atomic_load_n( &q->head, __ATOMIC_RELAXED );
    do {
        m->next = h;
    } while ( !__atomic_compare_exchange_n( &q->head, &h, m, true, __ATOMIC_RELEASE, __ATOMIC_RELAXED ) );
    return seq;
}

static bool avq_before( const avmsg_t* a, const avmsg_t* b ) {
    return a->t < b->t || ( a->t == b->t && a->seq < b->seq );
}

avmsg_t* avq_sort( avmsg_t* list ) {
    if ( list == 0 || list->next == 0 ) {
        return list;
    }
    // split into halves (slow / fast pointers)
    avmsg_t* slow = list; avmsg_t* fast = list->next;
    while ( fast != 0 && fast->next != 0 ) {
        slow = slow->next;
        fast = fast->next->next;
    }
    avmsg_t* b = slow->next;
    slow->next = 0;
    avmsg_t* a = avq_sort( list );
    b = avq_sort( b );
    avmsg_t head; avmsg_t* tail = &head;
    memset( &head, 0, sizeof(head) );
    while ( a != 0 && b != 0 ) {
        if ( avq_before( b, a ) ) {
            tail->next = b; b = b->next;
        } else {
            tail->next = a; a = a->next;
        }
        tail = tail->next;
    }
    tail->next = a != 0 ? a : b;
    return head.next;
}

avmsg_t* avq_take( avq_t* q ) {
    avmsg_t* l = __atomic_exchange_n( &q->head, (avmsg_t*) 0, __ATOMIC_ACQUIRE );
    return avq_sort( l );
}

avmsg_t* avmsg_new( avmsg_kind_t kind ) {
    avmsg_t* m = (avmsg_t*) calloc( 1U, sizeof(avmsg_t) );
    if ( m != 0 ) {
        m->kind = kind;
        m->t = avq_now();
    }
    return m;
}

void avpool_put( avpool_t* p, avmsg_t* m ) {
    avmsg_t* h = __atomic_load_n( &p->head, __ATOMIC_RELAXED );
    do {
        m->next = h;
    } while ( !__atomic_compare_exchange_n( &p->head, &h, m, true, __ATOMIC_RELEASE, __ATOMIC_RELAXED ) );
}

avmsg_t* avpool_get( avpool_t* p, avmsg_kind_t kind ) {
    // (only one thread pops: between the load and the CAS no other thread can take h, so h->next is still its successor)
    avmsg_t* h = __atomic_load_n( &p->head, __ATOMIC_ACQUIRE );
    while ( h != 0 && !__atomic_compare_exchange_n( &p->head, &h, h->next, true, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE ) ) {
    }
    if ( h == 0 ) {
        return 0;
    }
    void* data = h->data; size_t cap = h->cap; avpool_t* pool = h->pool;
    memset( h, 0, sizeof(*h) );
    h->data = data; h->cap = cap; h->pool = pool;
    h->kind = kind;
    h->t = avq_now();
    return h;
}

bool avpool_fill( avpool_t* p, int n, size_t cap ) {
    if ( p->cap == 0 ) {
        p->cap = cap;
    }
    for ( int i=0; i < n; ++i ) {
        avmsg_t* m = (avmsg_t*) calloc( 1U, sizeof(avmsg_t) );
        void* d = malloc( p->cap );
        if ( m == 0 || d == 0 ) {
            free( m ); free( d );
            return false;
        }
        m->data = d; m->cap = p->cap; m->pool = p;
        __atomic_add_fetch( &p->count, 1, __ATOMIC_ACQ_REL );
        avpool_put( p, m );
    }
    return true;
}

static void avmsg_free_plain( avmsg_t* m ) {
    free( m->name );
    free( m->data );
    free( m );
}

void avpool_retire( avpool_t* p ) {
    __atomic_store_n( &p->retired, 1, __ATOMIC_SEQ_CST );
    avmsg_t* l = __atomic_exchange_n( &p->head, (avmsg_t*) 0, __ATOMIC_ACQ_REL );
    while ( l != 0 ) {
        avmsg_t* n = l->next;
        avmsg_free_plain( l );
        l = n;
    }
}

void avmsg_free( avmsg_t* m ) {
    if ( m != 0 && m->pool != 0 && __atomic_load_n( &m->pool->retired, __ATOMIC_SEQ_CST ) ) {
        avmsg_free_plain( m );
        return;
    }
    if ( m != 0 && m->pool != 0 ) {
        free( m->name );
        m->name = 0;
        avpool_put( m->pool, m );
        return;
    }
    if ( m != 0 ) {
        free( m->name );
        free( m->data );
        free( m );
    }
}

void avmsg_freelist( avmsg_t* list ) {
    while ( list != 0 ) {
        avmsg_t* n = list->next;
        avmsg_free( list );
        list = n;
    }
}
