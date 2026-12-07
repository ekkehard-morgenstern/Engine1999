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

#include <unistd.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <dirent.h>
#include "iodev.h"

/*
Automated test of the I/O subsystem layer (iodev.c) without a screen or a VM: name resolution, the null, mem and file drivers, whole
files and the channel table. Exit status = number of failures.
*/

static int checks = 0, failures = 0;

static void check( const char* name, bool ok ) {
    ++checks;
    if ( !ok ) {
        ++failures;
        printf( "FAIL  %s\n", name );
    }
}

static bool open_chan( iotab_t* t, int ch, const char* name, unsigned mode, const char** perr ) {
    return iotab_open( t, ch, name, "file", mode, perr );
}

static void test_resolve( void ) {
    iodrv_t* d = 0; const char* path = 0; const char* e = 0;
    check( "plain name -> default driver", iodev_resolve( "foo.txt", "file", &d, &path, &e ) && d == iodev_find( "file" ) && strcmp( path, "foo.txt" ) == 0 );
    check( "mem:name", iodev_resolve( "mem:scores", "file", &d, &path, &e ) && d == iodev_find( "mem" ) && strcmp( path, "scores" ) == 0 );
    check( "prefix is case insensitive", iodev_resolve( "MEM:x", "file", &d, &path, &e ) && d == iodev_find( "mem" ) );
    check( "the default driver is used without a prefix", iodev_resolve( "x", "mem", &d, &path, &e ) && d == iodev_find( "mem" ) );
    check( "an explicit prefix wins", iodev_resolve( "file:x", "mem", &d, &path, &e ) && d == iodev_find( "file" ) );
    check( "unknown driver is an error", !iodev_resolve( "nodev:x", "file", &d, &path, &e ) && strcmp( e, "Device not found" ) == 0 );
    check( "a one letter prefix is no driver", iodev_resolve( "c:x", "file", &d, &path, &e ) && d == iodev_find( "file" ) && strcmp( path, "c:x" ) == 0 );
    check( "a prefix has to start with a letter", iodev_resolve( "1mem:x", "file", &d, &path, &e ) && strcmp( path, "1mem:x" ) == 0 );
    check( "a colon later in the name is no prefix", iodev_resolve( "dir/a:b", "file", &d, &path, &e ) && strcmp( path, "dir/a:b" ) == 0 );
    check( "file: forces a disk file with a colon", iodev_resolve( "file:a:b", "mem", &d, &path, &e ) && d == iodev_find( "file" ) && strcmp( path, "a:b" ) == 0 );
    check( "empty path after the prefix", iodev_resolve( "mem:", "file", &d, &path, &e ) && path[0] == '\0' );
    check( "unknown default driver", !iodev_resolve( "x", "nodev", &d, &path, &e ) );
    check( "a name that is too long is no prefix", iodev_resolve( "abcdefghijklmnopqr:x", "file", &d, &path, &e ) && strcmp( path, "abcdefghijklmnopqr:x" ) == 0 );
}

static void test_mem_whole( void ) {
    const char* e = 0; uint8_t* data = 0; size_t len = 0;
    iodev_mem_clear();
    check( "write a whole mem file", iodev_write_all( "mem:a.txt", "file", "hello", 5, &e ) );
    check( "it exists", iodev_exists( "mem:a.txt", "file" ) );
    check( "another one does not", !iodev_exists( "mem:b.txt", "file" ) );
    check( "read it back", iodev_read_all( "mem:a.txt", "file", &data, &len, &e ) && len == 5 && memcmp( data, "hello", 5 ) == 0 );
    free( data );
    check( "read a missing file", !iodev_read_all( "mem:nothing", "file", &data, &len, &e ) && strcmp( e, "File not found" ) == 0 );
    check( "rewriting truncates", iodev_write_all( "mem:a.txt", "file", "x", 1, &e ) && iodev_read_all( "mem:a.txt", "file", &data, &len, &e ) && len == 1 );
    free( data );
    check( "an empty file", iodev_write_all( "mem:empty", "file", "", 0, &e ) && iodev_read_all( "mem:empty", "file", &data, &len, &e ) && len == 0 );
    free( data );
    check( "a large file", true );
    {
        size_t big = 300000;
        uint8_t* buf = (uint8_t*) malloc( big );
        for ( size_t i=0; i < big; ++i ) buf[i] = (uint8_t)( i * 7U );
        bool ok = iodev_write_all( "mem:big", "file", buf, big, &e ) && iodev_read_all( "mem:big", "file", &data, &len, &e ) && len == big &&
            memcmp( data, buf, big ) == 0;
        check( "300000 bytes round trip", ok );
        free( buf ); free( data );
    }
    iodev_mem_clear();
}

static void test_channels_mem( void ) {
    iotab_t t; iotab_init( &t );
    const char* e = 0;
    iodev_mem_clear();
    check( "open for output", iotab_open( &t, 1, "mem:f", "file", IOMODE_WRITE, &e ) );
    check( "open again is an error", !iotab_open( &t, 1, "mem:g", "file", IOMODE_WRITE, &e ) && strcmp( e, "File already open" ) == 0 );
    check( "channel 0 can't be opened", !iotab_open( &t, 0, "mem:g", "file", IOMODE_WRITE, &e ) && strcmp( e, "Bad file number" ) == 0 );
    check( "channel 256 can't be opened", !iotab_open( &t, 256, "mem:g", "file", IOMODE_WRITE, &e ) );
    check( "write lines", iotab_write( &t, 1, "one\ntwo\r\nthree", 15, &e ) );
    int64_t n = 0;
    check( "LOC of an output file", iotab_loc( &t, 1, &n, &e ) && n == 15 );
    check( "LOF of an output file", iotab_lof( &t, 1, &n, &e ) && n == 15 );
    check( "reading from an output file is a bad mode", iotab_getc( &t, 1, &e ) == -2 && strcmp( e, "Bad file mode" ) == 0 );
    check( "close", iotab_close( &t, 1, &e ) );
    check( "closing a closed channel is fine", iotab_close( &t, 1, &e ) );
    check( "writing to a closed channel", !iotab_write( &t, 1, "x", 1, &e ) && strcmp( e, "File not open" ) == 0 );

    check( "open for input", iotab_open( &t, 2, "mem:f", "file", IOMODE_READ, &e ) );
    char* line = 0;
    bool eof = true;
    check( "not at the end", iotab_eof( &t, 2, &eof, &e ) && !eof );
    check( "writing to an input file is a bad mode", !iotab_write( &t, 2, "x", 1, &e ) && strcmp( e, "Bad file mode" ) == 0 );
    check( "line 1", iotab_readline( &t, 2, &line, &e ) && strcmp( line, "one" ) == 0 );
    free( line );
    check( "line 2 loses the CR", iotab_readline( &t, 2, &line, &e ) && strcmp( line, "two" ) == 0 );
    free( line );
    check( "LOC counts the bytes read", iotab_loc( &t, 2, &n, &e ) && n == 9 );
    check( "a last line without a newline", iotab_readline( &t, 2, &line, &e ) && strcmp( line, "three" ) == 0 );
    free( line );
    check( "now at the end", iotab_eof( &t, 2, &eof, &e ) && eof );
    check( "no more lines (no error)", !iotab_readline( &t, 2, &line, &e ) && e == 0 );
    check( "getc at the end", iotab_getc( &t, 2, &e ) == -1 );
    check( "LOF of an input file", iotab_lof( &t, 2, &n, &e ) && n == 15 );
    iotab_close( &t, 2, &e );

    check( "append", iotab_open( &t, 3, "mem:f", "file", IOMODE_WRITE | IOMODE_APPEND, &e ) && iotab_write( &t, 3, "\nfour\n", 6, &e ) );
    check( "LOC of an append file starts at the end", iotab_loc( &t, 3, &n, &e ) && n == 21 );
    iotab_close( &t, 3, &e );
    uint8_t* data = 0; size_t len = 0;
    check( "appended text", iodev_read_all( "mem:f", "file", &data, &len, &e ) && len == 21 && memcmp( data + 15, "\nfour\n", 6 ) == 0 );
    free( data );
    check( "open a missing file for input", !iotab_open( &t, 4, "mem:nothing", "file", IOMODE_READ, &e ) && strcmp( e, "File not found" ) == 0 );
    check( "open on an unknown device", !iotab_open( &t, 4, "nodev:x", "file", IOMODE_READ, &e ) && strcmp( e, "Device not found" ) == 0 );
    check( "the failed opens left no channel", !iotab_isopen( &t, 4 ) );

    check( "the empty line", iotab_open( &t, 5, "mem:lines", "file", IOMODE_WRITE, &e ) && iotab_write( &t, 5, "\n\nx\n", 4, &e ) );
    iotab_close( &t, 5, &e );
    iotab_open( &t, 5, "mem:lines", "file", IOMODE_READ, &e );
    bool ok = iotab_readline( &t, 5, &line, &e ) && line[0] == '\0';
    free( line );
    ok = ok && iotab_readline( &t, 5, &line, &e ) && line[0] == '\0';
    free( line );
    ok = ok && iotab_readline( &t, 5, &line, &e ) && strcmp( line, "x" ) == 0;
    free( line );
    check( "empty lines are lines", ok );
    check( "closeall", ( iotab_closeall( &t ), !iotab_isopen( &t, 5 ) ) );

    // a long line over the buffer size
    {
        size_t n2 = 10000;
        char* big = (char*) malloc( n2 + 2U );
        memset( big, 'a', n2 ); big[n2] = '\n'; big[n2 + 1U] = 'b';
        iodev_write_all( "mem:long", "file", big, n2 + 2U, &e );
        iotab_open( &t, 1, "mem:long", "file", IOMODE_READ, &e );
        bool ok2 = iotab_readline( &t, 1, &line, &e ) && strlen( line ) == n2;
        free( line );
        ok2 = ok2 && iotab_readline( &t, 1, &line, &e ) && strcmp( line, "b" ) == 0;
        free( line );
        check( "a line longer than the read buffer", ok2 );
        free( big );
        iotab_closeall( &t );
    }
    // a file that is removed while it is open stays readable
    iodev_write_all( "mem:gone", "file", "abc", 3, &e );
    iotab_open( &t, 1, "mem:gone", "file", IOMODE_READ, &e );
    iodev_mem_clear();
    check( "a removed mem file stays readable while open", iotab_getc( &t, 1, &e ) == 'a' );
    iotab_closeall( &t );
    iodev_mem_clear();
}

static void test_null( void ) {
    iotab_t t; iotab_init( &t );
    const char* e = 0;
    check( "open null for output", iotab_open( &t, 1, "null:", "file", IOMODE_WRITE, &e ) && iotab_write( &t, 1, "anything", 8, &e ) );
    iotab_close( &t, 1, &e );
    bool eof = false;
    check( "null is always at the end", iotab_open( &t, 2, "null:", "file", IOMODE_READ, &e ) && iotab_eof( &t, 2, &eof, &e ) && eof );
    iotab_closeall( &t );
}

// the standard streams as channels: the modes and names are checked here; what they read and write is checked through the console host (contest1)
static void test_std( void ) {
    iotab_t t; iotab_init( &t );
    const char* e = 0;
    check( "the three drivers exist", iodev_find( "stdin" ) != 0 && iodev_find( "stdout" ) != 0 && iodev_find( "stderr" ) != 0 );
    check( "stdout: can't be read", !iotab_open( &t, 1, "stdout:", "file", IOMODE_READ, &e ) && strcmp( e, "Bad file mode" ) == 0 );
    check( "stderr: can't be read", !iotab_open( &t, 1, "stderr:", "file", IOMODE_READ, &e ) && strcmp( e, "Bad file mode" ) == 0 );
    check( "stdin: can't be written", !iotab_open( &t, 1, "stdin:", "file", IOMODE_WRITE, &e ) && strcmp( e, "Bad file mode" ) == 0 );
    check( "stdin: can't be a random file", !iotab_open( &t, 1, "stdin:", "file", IOMODE_READ | IOMODE_WRITE | IOMODE_RANDOM, &e ) );
    check( "no name behind the colon", !iotab_open( &t, 1, "stdout:x", "file", IOMODE_WRITE, &e ) && strcmp( e, "Bad file name" ) == 0 );
    check( "stdout: opens for output", iotab_open( &t, 1, "stdout:", "file", IOMODE_WRITE, &e ) && iotab_write( &t, 1, "", 0, &e ) && iotab_close( &t, 1, &e ) );
    check( "stderr: opens for output", iotab_open( &t, 2, "stderr:", "file", IOMODE_WRITE, &e ) && iotab_close( &t, 2, &e ) );
    check( "stdout: opens for append, too", iotab_open( &t, 3, "stdout:", "file", IOMODE_WRITE | IOMODE_APPEND, &e ) && iotab_close( &t, 3, &e ) );
    check( "stdin: opens for input", iotab_open( &t, 4, "stdin:", "file", IOMODE_READ, &e ) && iotab_close( &t, 4, &e ) );
    iotab_closeall( &t );
}

static void test_file( void ) {
    iotab_t t; iotab_init( &t );
    const char* e = 0;
    const char* name = "iotest1.tmp";
    remove( name );
    check( "file: output", open_chan( &t, 1, name, IOMODE_WRITE, &e ) && iotab_write( &t, 1, "disk\nfile\n", 10, &e ) );
    int64_t n = 0;
    check( "LOF flushes", iotab_lof( &t, 1, &n, &e ) && n == 10 );
    iotab_close( &t, 1, &e );
    char* line = 0;
    check( "file: input", open_chan( &t, 2, name, IOMODE_READ, &e ) && iotab_readline( &t, 2, &line, &e ) && strcmp( line, "disk" ) == 0 );
    free( line );
    iotab_close( &t, 2, &e );
    check( "file: append", open_chan( &t, 3, name, IOMODE_WRITE | IOMODE_APPEND, &e ) && iotab_loc( &t, 3, &n, &e ) && n == 10 );
    iotab_closeall( &t );
    check( "file: missing", !open_chan( &t, 1, "iotest1.nothing", IOMODE_READ, &e ) && strcmp( e, "File not found" ) == 0 );
    check( "file: a directory", !open_chan( &t, 1, ".", IOMODE_READ, &e ) && strcmp( e, "Is a directory" ) == 0 );
    check( "file: no such directory for output", !open_chan( &t, 1, "no/such/dir/x", IOMODE_WRITE, &e ) );
    check( "file: exists", iodev_exists( name, "file" ) && !iodev_exists( ".", "file" ) );
    check( "file: prefix", iodev_exists( "file:iotest1.tmp", "mem" ) );
    iodrv_t* fd = iodev_find( "file" );
    char err[80];
    check( "file: remove", fd->remove( fd, name, err, sizeof(err) ) && !iodev_exists( name, "file" ) );
    check( "file: remove again", !fd->remove( fd, name, err, sizeof(err) ) );
}

static bool collect( void* ud, const char* line ) {
    char* buf = (char*) ud;
    strcat( buf, line );
    strcat( buf, "\n" );
    return true;
}

static void test_list( void ) {
    const char* e = 0;
    char err[80], out[2000];
    iodev_mem_clear();
    iodev_write_all( "mem:b.txt", "file", "12345", 5, &e );
    iodev_write_all( "mem:a.bas", "file", "10", 2, &e );
    out[0] = '\0';
    check( "list mem:", iodev_list( "mem:", "file", 0, 0, collect, out, err, sizeof(err) ) );
    check( "both files are listed", strstr( out, "b.txt" ) != 0 && strstr( out, "a.bas" ) != 0 && strstr( out, "5 20" ) != 0 );
    out[0] = '\0';
    check( "list a pattern", iodev_list( "mem:*.bas", "file", 0, 0, collect, out, err, sizeof(err) ) && strstr( out, "a.bas" ) != 0 && strstr( out, "b.txt" ) == 0 );
    check( "list without a match", !iodev_list( "mem:*.zzz", "file", 0, 0, collect, out, err, sizeof(err) ) && strcmp( err, "File not found" ) == 0 );
    check( "list on an unknown device", !iodev_list( "nodev:", "file", 0, 0, collect, out, err, sizeof(err) ) && strcmp( err, "Device not found" ) == 0 );
    check( "null can't list", !iodev_list( "null:", "file", 0, 0, collect, out, err, sizeof(err) ) && strcmp( err, "Not supported by device" ) == 0 );
    iodev_mem_clear();
}

static char conout[256];
static size_t conlen = 0;
static const char* conkeys = "ab";
static bool con_write_hook( void* ud, const char* text, size_t len ) { (void) ud; memcpy( conout + conlen, text, len ); conlen += len; conout[conlen] = '\0'; return true; }
static int con_key_hook( void* ud ) { (void) ud; return *conkeys ? (unsigned char) *conkeys++ : 0; }

// runs a shell command and ignores its status (a cast to void does not silence warn_unused_result of glibc's system() in GCC)
static int dir_has( const char* d, size_t l, const char* s ) {
    size_t n = strlen( s );
    for ( size_t i=0; i + n <= l; ++i ) {
        if ( memcmp( d + i, s, n ) == 0 ) {
            return 1;
        }
    }
    return 0;
}

static void run_shell( const char* cmd ) {
    if ( system( cmd ) != 0 ) {
        // (the commands only clean up; a failure shows in the checks that follow)
    }
}

static void test_phase2( void ) {
    const char* e = 0;
    iotab_t t; iotab_init( &t );
    // mem: rename, kill, seek
    iodev_mem_clear();
    iodev_write_all( "mem:a", "file", "0123456789", 10, &e );
    check( "rename a mem file", iodev_rename( "mem:a", "mem:b", "file", &e ) && iodev_exists( "mem:b", "file" ) && !iodev_exists( "mem:a", "file" ) );
    iodev_write_all( "mem:c", "file", "x", 1, &e );
    check( "rename onto an existing file fails", !iodev_rename( "mem:b", "mem:c", "file", &e ) && strcmp( e, "File already exists" ) == 0 );
    check( "rename a missing file", !iodev_rename( "mem:zz", "mem:y", "file", &e ) && strcmp( e, "File not found" ) == 0 );
    check( "rename across devices", !iodev_rename( "mem:b", "file:b", "file", &e ) && strcmp( e, "Not the same device" ) == 0 );
    check( "rename uses the default driver", iodev_rename( "b", "d", "mem", &e ) && iodev_exists( "mem:d", "file" ) );
    check( "kill a mem file", iodev_remove( "mem:d", "file", &e ) && !iodev_exists( "mem:d", "file" ) );
    check( "kill a missing file", !iodev_remove( "mem:d", "file", &e ) && strcmp( e, "File not found" ) == 0 );
    iodev_write_all( "mem:s", "file", "0123456789", 10, &e );
    check( "seek and read", iotab_open( &t, 1, "mem:s", "file", IOMODE_READ, &e ) && iotab_seek( &t, 1, 7, &e ) && iotab_getc( &t, 1, &e ) == '7' );
    int64_t n = 0;
    check( "seek sets LOC", iotab_loc( &t, 1, &n, &e ) && n == 8 );
    check( "seek back after buffering", iotab_seek( &t, 1, 2, &e ) && iotab_getc( &t, 1, &e ) == '2' );
    check( "seek past the end of a mem file", !iotab_seek( &t, 1, 11, &e ) && strcmp( e, "Bad position" ) == 0 );
    check( "seek to the very end", iotab_seek( &t, 1, 10, &e ) && iotab_getc( &t, 1, &e ) == -1 );
    check( "negative seek", !iotab_seek( &t, 1, -1, &e ) && strcmp( e, "Bad position" ) == 0 );
    check( "seek on a closed channel", !iotab_seek( &t, 2, 0, &e ) && strcmp( e, "File not open" ) == 0 );
    iotab_close( &t, 1, &e );
    check( "overwrite in the middle", iotab_open( &t, 1, "mem:s", "file", IOMODE_WRITE | IOMODE_APPEND, &e ) && iotab_seek( &t, 1, 3, &e ) &&
        iotab_write( &t, 1, "ab", 2, &e ) );
    iotab_close( &t, 1, &e );
    uint8_t* data = 0; size_t len = 0;
    check( "the file was changed in place", iodev_read_all( "mem:s", "file", &data, &len, &e ) && len == 10 && memcmp( data, "012ab56789", 10 ) == 0 );
    free( data );
    check( "mem has no directories", !iodev_mkdir( "mem:d", "file", &e ) && strcmp( e, "Not supported by device" ) == 0 &&
        !iodev_chdir( "mem:d", "file", &e ) && strcmp( e, "Not supported by device" ) == 0 );
    check( "null seeks", iotab_open( &t, 1, "null:", "file", IOMODE_READ, &e ) && iotab_seek( &t, 1, 100, &e ) );
    iotab_closeall( &t );

    // file: mkdir, chdir, rename, kill, seek in a scratch directory
    char cwd[512];
    check( "getcwd", getcwd( cwd, sizeof(cwd) ) != 0 );
    const char* dir = "iotest1.d2";
    run_shell( "rm -rf iotest1.d2" );
    check( "mkdir", iodev_mkdir( dir, "file", &e ) );
    check( "mkdir again", !iodev_mkdir( dir, "file", &e ) && strcmp( e, "File already exists" ) == 0 );
    check( "chdir", iodev_chdir( dir, "file", &e ) );
    check( "chdir into a missing directory", !iodev_chdir( "nowhere", "file", &e ) && strcmp( e, "File not found" ) == 0 );
    iodev_write_all( "f.txt", "file", "hello world", 11, &e );
    iodev_write_all( "g.txt", "file", "x", 1, &e );
    check( "chdir into a file", !iodev_chdir( "f.txt", "file", &e ) && strcmp( e, "Not a directory" ) == 0 );
    check( "file rename", iodev_rename( "f.txt", "h.txt", "file", &e ) && iodev_exists( "h.txt", "file" ) && !iodev_exists( "f.txt", "file" ) );
    check( "file rename keeps an existing target", !iodev_rename( "h.txt", "g.txt", "file", &e ) && strcmp( e, "File already exists" ) == 0 );
    check( "file seek", iotab_open( &t, 1, "h.txt", "file", IOMODE_READ, &e ) && iotab_seek( &t, 1, 6, &e ) && iotab_getc( &t, 1, &e ) == 'w' );
    iotab_closeall( &t );
    check( "kill", iodev_remove( "g.txt", "file", &e ) && !iodev_exists( "g.txt", "file" ) );
    check( "kill a missing file", !iodev_remove( "g.txt", "file", &e ) && strcmp( e, "File not found" ) == 0 );

    // sh: a command as a file
    check( "sh input", iotab_open( &t, 1, "sh:echo hi; echo there", "file", IOMODE_READ, &e ) );
    char* line = 0;
    check( "sh reads the output", iotab_readline( &t, 1, &line, &e ) && strcmp( line, "hi" ) == 0 );
    free( line );
    check( "sh second line", iotab_readline( &t, 1, &line, &e ) && strcmp( line, "there" ) == 0 );
    free( line );
    check( "sh end", !iotab_readline( &t, 1, &line, &e ) && e == 0 );
    iotab_close( &t, 1, &e );
    check( "sh output feeds the command", iotab_open( &t, 1, "sh:cat > sh.out", "file", IOMODE_WRITE, &e ) && iotab_write( &t, 1, "piped\n", 6, &e ) );
    iotab_close( &t, 1, &e );
    check( "sh output arrived", iodev_read_all( "sh.out", "file", &data, &len, &e ) && len == 6 && memcmp( data, "piped\n", 6 ) == 0 );
    free( data );
    check( "sh can't append", !iotab_open( &t, 1, "sh:cat", "file", IOMODE_WRITE | IOMODE_APPEND, &e ) && strcmp( e, "Bad file mode" ) == 0 );
    check( "sh without LOF", iotab_open( &t, 1, "sh:true", "file", IOMODE_READ, &e ) && !iotab_lof( &t, 1, &n, &e ) );
    iotab_closeall( &t );

    // res: read-only assets in ./res
    check( "res: mkdir", mkdir( "res", 0777 ) == 0 );
    iodev_write_all( "res/snd.txt", "file", "asset\n", 6, &e );
    check( "res read", iodev_read_all( "res:snd.txt", "file", &data, &len, &e ) && len == 6 );
    free( data );
    check( "res can't write", !iotab_open( &t, 1, "res:new.txt", "file", IOMODE_WRITE, &e ) && strcmp( e, "Permission denied" ) == 0 );
    check( "res stays inside its directory", !iotab_open( &t, 1, "res:../h.txt", "file", IOMODE_READ, &e ) && strcmp( e, "Permission denied" ) == 0 &&
        !iotab_open( &t, 1, "res:/etc/passwd", "file", IOMODE_READ, &e ) && strcmp( e, "Permission denied" ) == 0 );
    check( "res missing", !iotab_open( &t, 1, "res:none", "file", IOMODE_READ, &e ) && strcmp( e, "File not found" ) == 0 );
    check( "res can't kill", !iodev_remove( "res:snd.txt", "file", &e ) && strcmp( e, "Not supported by device" ) == 0 );

    // dir: a directory as a text file (the file requester)
    run_shell( "mkdir -p dirt/sub dirt/Alpha dirt/.hid; : > dirt/b.bas; : > dirt/A.txt; : > dirt/c.BAS; : > dirt/.dot" );
    {
        char* d1 = 0; size_t l1 = 0;
        check( "dir lists dirs first", iodev_read_all( "dir:dirt", "file", (uint8_t**) &d1, &l1, &e ) && l1 > 0 );
        char* nl = d1 ? memchr( d1, '\n', l1 ) : 0;
        check( "dir first line is the full name", nl != 0 && nl - d1 >= 5 && d1[0] == '/' && memcmp( nl - 5, "/dirt", 5 ) == 0 );
        check( "dir order", nl != 0 && (size_t)( l1 - ( nl + 1 - d1 ) ) == 30U && memcmp( nl + 1, "Alpha/\nsub/\nA.txt\nb.bas\nc.BAS\n", 30U ) == 0 );
        free( d1 );
        check( "dir pattern", iodev_read_all( "dir:dirt/*.bas;*.txt", "file", (uint8_t**) &d1, &l1, &e ) && (dir_has( d1, l1, "\nAlpha/\nsub/\nA.txt\nb.bas\n" ) != 0) && (dir_has( d1, l1, "c.BAS" ) == 0) && (dir_has( d1, l1, ".dot" ) == 0) );
        free( d1 );
        check( "dir hidden on request", iodev_read_all( "dir:dirt/.*", "file", (uint8_t**) &d1, &l1, &e ) && (dir_has( d1, l1, ".dot\n" ) != 0) && (dir_has( d1, l1, ".hid/\n" ) != 0) );
        free( d1 );
        check( "dir missing", !iodev_read_all( "dir:dirt/nope", "file", (uint8_t**) &d1, &l1, &e ) && strcmp( e, "File not found" ) == 0 );
        check( "dir is read only", !iotab_open( &t, 1, "dir:dirt", "file", IOMODE_WRITE, &e ) && strcmp( e, "Permission denied" ) == 0 );
        check( "dir current directory", iodev_read_all( "dir:", "file", (uint8_t**) &d1, &l1, &e ) && (dir_has( d1, l1, "\ndirt/\n" ) != 0) );
        free( d1 );
        run_shell( "rm -rf dirt" );
    }

    // con: the screen and the keyboard
    check( "con without a host", !iotab_open( &t, 1, "con:", "file", IOMODE_WRITE, &e ) && strcmp( e, "Not supported by device" ) == 0 );
    iocon_t con = { con_write_hook, con_key_hook, 0 };
    iodev_set_console( &con );
    conout[0] = '\0';
    check( "con output", iotab_open( &t, 1, "con:", "file", IOMODE_WRITE, &e ) && iotab_write( &t, 1, "screen", 6, &e ) && strcmp( conout, "screen" ) == 0 );
    check( "con input", iotab_open( &t, 2, "con:", "file", IOMODE_READ, &e ) && iotab_getc( &t, 2, &e ) == 'a' && iotab_getc( &t, 2, &e ) == 'b' &&
        iotab_getc( &t, 2, &e ) == -1 );
    iotab_closeall( &t );
    iodev_set_console( 0 );

    run_shell( "rm -f sh.out; rm -rf res" );
    check( "chdir back", chdir( cwd ) == 0 );
    run_shell( "rm -rf iotest1.d2" );
    iodev_mem_clear();
}

static char playlog[256];
static bool play_hook( void* ud, int voice, const char* mml, char* err, size_t n ) {
    (void) ud;
    if ( strchr( mml, 'Z' ) != 0 ) { snprintf( err, n, "Unknown music command 'Z'" ); return false; }
    size_t l = strlen( playlog );
    snprintf( playlog + l, sizeof(playlog) - l, "[%d:%s]", voice, mml );
    return true;
}

static void test_phase3( void ) {
    const char* e = 0;
    iotab_t t; iotab_init( &t );
    iodev_mem_clear();
    // random files on mem:
    check( "random open", iotab_open_ex( &t, 1, "mem:r", "file", IOMODE_READ | IOMODE_WRITE | IOMODE_RANDOM, 8U, &e ) );
    size_t rl = 0;
    uint8_t* rb = iotab_recbuf( &t, 1, &rl );
    check( "record buffer", rb != 0 && rl == 8U && rb[0] == ' ' );
    memcpy( rb, "record-1", 8 );
    check( "putrec 1", iotab_putrec( &t, 1, 1, &e ) );
    memcpy( rb, "record-3", 8 );
    check( "putrec 3 leaves a gap", iotab_putrec( &t, 1, 3, &e ) );
    int64_t n = 0;
    check( "LOF is 3 records, LOC is the record number", iotab_lof( &t, 1, &n, &e ) && n == 24 && iotab_loc( &t, 1, &n, &e ) && n == 3 );
    check( "getrec 1", iotab_getrec( &t, 1, 1, &e ) && memcmp( rb, "record-1", 8 ) == 0 );
    check( "getrec 0 = the next record (the gap)", iotab_getrec( &t, 1, 0, &e ) && rb[0] == 0 );
    check( "getrec behind the end", !iotab_getrec( &t, 1, 4, &e ) && strcmp( e, "Input past end" ) == 0 );
    check( "record 0 is next, record numbers are bounded", iotab_getrec( &t, 1, 3, &e ) && memcmp( rb, "record-3", 8 ) == 0 );
    check( "a sequential channel is no random file", iotab_open( &t, 2, "mem:r", "file", IOMODE_READ, &e ) && !iotab_getrec( &t, 2, 1, &e ) && strcmp( e, "Bad file mode" ) == 0 );
    check( "recbuf of a sequential channel", iotab_recbuf( &t, 2, 0 ) == 0 );
    check( "record length limit", !iotab_open_ex( &t, 3, "mem:r2", "file", IOMODE_READ | IOMODE_WRITE | IOMODE_RANDOM, 40000U, &e ) );
    iotab_closeall( &t );
    check( "UPDATE does not truncate", iotab_open( &t, 1, "mem:r", "file", IOMODE_READ | IOMODE_WRITE, &e ) && iotab_lof( &t, 1, &n, &e ) && n == 24 );
    iotab_closeall( &t );
    // random files on disk
    char cwd[512];
    check( "getcwd", getcwd( cwd, sizeof(cwd) ) != 0 );
    run_shell( "rm -rf iotest1.d3; mkdir iotest1.d3" );
    check( "chdir", chdir( "iotest1.d3" ) == 0 );
    check( "file random open (creates)", iotab_open_ex( &t, 1, "rec.dat", "file", IOMODE_READ | IOMODE_WRITE | IOMODE_RANDOM, 4U, &e ) );
    rb = iotab_recbuf( &t, 1, 0 );
    memcpy( rb, "aaaa", 4 ); check( "file putrec 2", iotab_putrec( &t, 1, 2, &e ) );
    memcpy( rb, "bbbb", 4 ); check( "file putrec 1", iotab_putrec( &t, 1, 1, &e ) );
    check( "file getrec 2", iotab_getrec( &t, 1, 2, &e ) && memcmp( rb, "aaaa", 4 ) == 0 );
    check( "file getrec 1", iotab_getrec( &t, 1, 1, &e ) && memcmp( rb, "bbbb", 4 ) == 0 );
    check( "file LOF", iotab_lof( &t, 1, &n, &e ) && n == 8 );
    iotab_closeall( &t );
    check( "file random open again keeps the data", iotab_open_ex( &t, 1, "rec.dat", "file", IOMODE_READ | IOMODE_WRITE | IOMODE_RANDOM, 4U, &e ) &&
        iotab_getrec( &t, 1, 2, &e ) && memcmp( iotab_recbuf( &t, 1, 0 ), "aaaa", 4 ) == 0 );
    iotab_closeall( &t );
    check( "chdir back", chdir( cwd ) == 0 );
    run_shell( "rm -rf iotest1.d3" );

    // play: lines are played when complete
    check( "play without a host", !iotab_open( &t, 1, "play:", "file", IOMODE_WRITE, &e ) && strcmp( e, "Not supported by device" ) == 0 );
    iomusic_t mus = { play_hook, 0 };
    iodev_set_music( &mus );
    playlog[0] = '\0';
    check( "play open", iotab_open( &t, 1, "play:3", "file", IOMODE_WRITE, &e ) );
    check( "play: half a line is not played", iotab_write( &t, 1, "C D", 3, &e ) && playlog[0] == '\0' );
    check( "play: the end of the line plays it", iotab_write( &t, 1, " E\nG\n", 5, &e ) && strcmp( playlog, "[3:C D E][3:G]" ) == 0 );
    check( "play: close plays the rest", iotab_write( &t, 1, "A", 1, &e ) && iotab_close( &t, 1, &e ) && strcmp( playlog, "[3:C D E][3:G][3:A]" ) == 0 );
    check( "play: a bad line is an error with the parser's message", iotab_open( &t, 1, "play:", "file", IOMODE_WRITE, &e ) &&
        !iotab_write( &t, 1, "Z\n", 2, &e ) && strcmp( e, "Unknown music command 'Z'" ) == 0 );
    iotab_closeall( &t );
    check( "play: voice 9", !iotab_open( &t, 1, "play:9", "file", IOMODE_WRITE, &e ) && strcmp( e, "Bad file name" ) == 0 );
    check( "play: not readable", !iotab_open( &t, 1, "play:", "file", IOMODE_READ, &e ) && strcmp( e, "Bad file mode" ) == 0 );
    iodev_set_music( 0 );

    // tcp on the loopback interface
    int ls = socket( AF_INET, SOCK_STREAM, 0 );
    struct sockaddr_in sa;
    memset( &sa, 0, sizeof(sa) );
    sa.sin_family = AF_INET; sa.sin_addr.s_addr = htonl( INADDR_LOOPBACK ); sa.sin_port = 0;
    socklen_t sl = sizeof(sa);
    check( "listen", ls >= 0 && bind( ls, (struct sockaddr*) &sa, sizeof(sa) ) == 0 && listen( ls, 2 ) == 0 && getsockname( ls, (struct sockaddr*) &sa, &sl ) == 0 );
    char name[64];
    snprintf( name, sizeof(name), "tcp:127.0.0.1:%d", (int) ntohs( sa.sin_port ) );
    check( "tcp open", iotab_open( &t, 1, name, "file", IOMODE_READ | IOMODE_WRITE, &e ) );
    int cs = accept( ls, 0, 0 );
    check( "accept", cs >= 0 );
    check( "tcp write", iotab_write( &t, 1, "ping\n", 5, &e ) );
    char buf[16];
    ssize_t got = recv( cs, buf, sizeof(buf), 0 );
    check( "the server got it", got == 5 && memcmp( buf, "ping\n", 5 ) == 0 );
    check( "server answers", send( cs, "pong\nrest", 9, 0 ) == 9 );
    char* line = 0;
    check( "tcp readline", iotab_readline( &t, 1, &line, &e ) && strcmp( line, "pong" ) == 0 );
    free( line );
    check( "tcp getc", iotab_getc( &t, 1, &e ) == 'r' );
    close( cs );
    check( "tcp: the rest, then the end of the connection", iotab_getc( &t, 1, &e ) == 'e' && iotab_getc( &t, 1, &e ) == 's' && iotab_getc( &t, 1, &e ) == 't' &&
        iotab_getc( &t, 1, &e ) == -1 );
    check( "tcp: no LOF", !iotab_lof( &t, 1, &n, &e ) );
    iotab_closeall( &t );
    close( ls );
    check( "tcp: connection refused", !iotab_open( &t, 1, name, "file", IOMODE_READ | IOMODE_WRITE, &e ) && strcmp( e, "Connection refused" ) == 0 );
    check( "tcp: bad name", !iotab_open( &t, 1, "tcp:nohost", "file", IOMODE_READ | IOMODE_WRITE, &e ) && strcmp( e, "Bad file name" ) == 0 );
    check( "tcp: unknown host", !iotab_open( &t, 1, "tcp:no-such-host.invalid:80", "file", IOMODE_READ | IOMODE_WRITE, &e ) && strcmp( e, "Host not found" ) == 0 );
    iodev_mem_clear();
}

static bool user_ok = false;
static void* user_open( iodrv_t* d, const char* p, unsigned m, char* e, size_t n ) { (void) d; (void) p; (void) m; (void) e; (void) n; user_ok = true; return malloc( 1 ); }
static ssize_t user_read( void* h, void* b, size_t n ) { (void) h; (void) b; (void) n; return 0; }
static bool user_close( void* h ) { free( h ); return true; }
static iodrv_t user_driver = { "usr_test", user_open, user_read, 0, 0, user_close, 0, 0, 0 };

static void test_register( void ) {
    check( "register a driver", iodev_register( &user_driver ) );
    check( "register twice", !iodev_register( &user_driver ) );
    iodrv_t bad = { "x", user_open, 0, 0, 0, 0, 0, 0, 0 };
    check( "a name of one character is invalid", !iodev_register( &bad ) );
    iotab_t t; iotab_init( &t );
    const char* e = 0;
    check( "use the registered driver", iotab_open( &t, 1, "usr_test:anything", "file", IOMODE_READ, &e ) && user_ok );
    check( "a driver without write is a bad mode", !iotab_write( &t, 1, "x", 1, &e ) );
    check( "a driver without size", ( iotab_open( &t, 2, "usr_test:x", "file", IOMODE_READ, &e ), true ) );
    int64_t n = 0;
    check( "LOF without size is not supported", !iotab_lof( &t, 2, &n, &e ) && strcmp( e, "Not supported by device" ) == 0 );
    iotab_closeall( &t );
}

static void rm_tree( const char* dir ) {
    DIR* d = opendir( dir );
    if ( d != 0 ) {
        struct dirent* de;
        while ( ( de = readdir( d ) ) != 0 ) {
            if ( strcmp( de->d_name, "." ) == 0 || strcmp( de->d_name, ".." ) == 0 ) {
                continue;
            }
            char p[700];
            snprintf( p, sizeof(p), "%s/%s", dir, de->d_name );
            struct stat st;
            if ( lstat( p, &st ) == 0 && S_ISDIR( st.st_mode ) ) {
                rm_tree( p );
            } else {
                unlink( p );
            }
        }
        closedir( d );
    }
    rmdir( dir );
}

static bool slurp_is( const char* name, const char* text ) {
    const char* e = 0; uint8_t* d = 0; size_t n = 0;
    bool ok = iodev_read_all( name, "file", &d, &n, &e ) && n == strlen( text ) && memcmp( d, text, n ) == 0;
    free( d );
    return ok;
}

// the config: and local: drivers
// the folder for scratch files: $TMPDIR if it is an absolute path, else the tmp/ folder of the current folder (never /tmp: owner's rule, CLAUDE.md)
static const char* test_tmproot( char* buf, size_t size ) {
    const char* t = getenv( "TMPDIR" );
    if ( t != 0 && t[0] == '/' ) {
        return t;
    }
    if ( getcwd( buf, size - 5U ) == 0 ) {
        return "tmp";
    }
    strcat( buf, "/tmp" );
    return buf;
}

static void test_own( void ) {
    char root[300];
    char troot[PATH_MAX];
    snprintf( root, sizeof(root), "%s/iotest-own-XXXXXX", test_tmproot( troot, sizeof(troot) ) );
    if ( mkdtemp( root ) == 0 ) {
        check( "scratch directory", false );
        return;
    }
    char cfg[320], dat[320], path[700];
    snprintf( cfg, sizeof(cfg), "%s/cfg", root );
    snprintf( dat, sizeof(dat), "%s/dat", root );
    setenv( "XDG_CONFIG_HOME", cfg, 1 );
    setenv( "XDG_DATA_HOME", dat, 1 );
    const char* e = 0;
    struct stat st;

    iodev_set_program_name( "/games/engine1999-rustinpeace" );
    check( "name: prefix engine1999- is dropped", strcmp( iodev_program_name(), "rustinpeace" ) == 0 );
    iodev_set_program_name( "demos/Rust.Ball.bas" );
    check( "name: the last extension is dropped", strcmp( iodev_program_name(), "Rust.Ball" ) == 0 );
    iodev_set_program_name( "x/engine1999" );
    check( "name: engine1999 is reserved", iodev_program_name()[0] == '\0' );
    iodev_set_program_name( "x/ENGINE1999.bas" );
    check( "name: reserved without regard to case", iodev_program_name()[0] == '\0' );
    iodev_set_program_name( "x/.hidden" );
    check( "name: no leading dot", iodev_program_name()[0] == '\0' );
    iodev_set_program_name( "x/a b.bas" );
    check( "name: no blanks", iodev_program_name()[0] == '\0' );
    iodev_set_program_name( 0 );
    check( "name: none", iodev_program_name()[0] == '\0' );

    iodev_set_program_name( "demos/game.bas" );
    snprintf( path, sizeof(path), "%s/game", cfg );
    check( "folder is created on demand", stat( path, &st ) != 0 );
    check( "config: write", iodev_write_all( "config:opts.txt", "file", "A=1", 3, &e ) );
    check( "the folder exists now", stat( path, &st ) == 0 && S_ISDIR( st.st_mode ) && ( st.st_mode & 0077 ) == 0 );
    snprintf( path, sizeof(path), "%s/game/opts.txt", cfg );
    check( "config: file is below XDG_CONFIG_HOME/<name>", slurp_is( path, "A=1" ) );
    check( "config: read", slurp_is( "config:opts.txt", "A=1" ) );
    check( "local: write", iodev_write_all( "local:hi.txt", "file", "99", 2, &e ) );
    snprintf( path, sizeof(path), "%s/game/hi.txt", dat );
    check( "local: file is below XDG_DATA_HOME/<name>", slurp_is( path, "99" ) );
    check( "the two trees are apart", !iodev_exists( "config:hi.txt", "file" ) && !iodev_exists( "local:opts.txt", "file" ) );
    check( "EXISTS", iodev_exists( "local:hi.txt", "file" ) && !iodev_exists( "local:nothere", "file" ) );
    uint8_t* d = 0; size_t n = 0;
    check( "missing file is an error", !iodev_read_all( "local:nothere", "file", &d, &n, &e ) && strcmp( e, "File not found" ) == 0 );

    check( "no absolute names", !iodev_write_all( "config:/etc/x", "file", "x", 1, &e ) && strcmp( e, "Permission denied" ) == 0 );
    check( "no ..", !iodev_write_all( "local:../x", "file", "x", 1, &e ) && strcmp( e, "Permission denied" ) == 0 );
    check( "no .. in the middle", !iodev_write_all( "local:a/../../x", "file", "x", 1, &e ) && strcmp( e, "Permission denied" ) == 0 );
    snprintf( path, sizeof(path), "%s/x", dat );
    check( "nothing was written outside", stat( path, &st ) != 0 );

    // sub folders: MKDIR, a file inside, a list
    check( "MKDIR", iodev_mkdir( "local:sub", "file", &e ) );
    check( "a file in the sub folder", iodev_write_all( "local:sub/a.txt", "file", "s", 1, &e ) && slurp_is( "local:sub/a.txt", "s" ) );
    check( "no sub folder, no file", !iodev_write_all( "local:nosub/a.txt", "file", "s", 1, &e ) );
    check( "RENAME", iodev_rename( "local:sub/a.txt", "local:sub/b.txt", "file", &e ) && iodev_exists( "local:sub/b.txt", "file" ) );
    check( "KILL", iodev_remove( "local:sub/b.txt", "file", &e ) && !iodev_exists( "local:sub/b.txt", "file" ) );
    check( "CHDIR is not supported", !iodev_chdir( "local:sub", "file", &e ) && strcmp( e, "Not supported by device" ) == 0 );

    // symbolic links must not lead out
    char outside[400];
    snprintf( outside, sizeof(outside), "%s/outside", root );
    mkdir( outside, 0700 );
    snprintf( path, sizeof(path), "%s/secret", outside );
    FILE* f = fopen( path, "w" );
    if ( f != 0 ) { fputs( "top", f ); fclose( f ); }
    snprintf( path, sizeof(path), "%s/game/link", dat );
    check( "symlink to a folder", symlink( outside, path ) == 0 );
    check( "no read through a folder link", !iodev_read_all( "local:link/secret", "file", &d, &n, &e ) && strcmp( e, "Permission denied" ) == 0 );
    check( "no write through a folder link", !iodev_write_all( "local:link/new", "file", "x", 1, &e ) && strcmp( e, "Permission denied" ) == 0 );
    snprintf( path, sizeof(path), "%s/new", outside );
    check( "nothing was written through the link", stat( path, &st ) != 0 );
    snprintf( path, sizeof(path), "%s/game/flink", dat );
    snprintf( outside, sizeof(outside), "%s/outside/secret", root );
    check( "symlink to a file", symlink( outside, path ) == 0 );
    check( "no read of a file link", !iodev_read_all( "local:flink", "file", &d, &n, &e ) && strcmp( e, "Permission denied" ) == 0 );
    check( "no write to a file link", !iodev_write_all( "local:flink", "file", "x", 1, &e ) && strcmp( e, "Permission denied" ) == 0 );

    // the limit
    iodev_set_own_limit( 100 );
    check( "a file within the limit", iodev_write_all( "local:big", "file", "0123456789", 10, &e ) );
    char blob[200];
    memset( blob, 'x', sizeof(blob) );
    check( "a write over the limit fails", !iodev_write_all( "config:blob", "file", blob, sizeof(blob), &e ) );
    iodev_set_own_limit( 0 );
    check( "with the default limit it fits", iodev_write_all( "config:blob", "file", blob, sizeof(blob), &e ) );

    // another program has its own folders, the reserved name is never a folder
    iodev_set_program_name( "x/other.bas" );
    check( "another program does not see the files", !iodev_exists( "local:hi.txt", "file" ) );
    snprintf( path, sizeof(path), "%s/engine1999", cfg );
    iodev_set_program_name( "x/engine1999" );
    check( "the reserved name: no folder is made", iodev_write_all( "config:grants", "file", "", 0, &e ) || true );
    check( "the reserved name made no folder", stat( path, &st ) != 0 );
    unlink( "grants" );                 // (the name was used as a plain file in the current directory)
    iodev_set_program_name( 0 );

    // no program name: the plain name is a file name in the current directory
    char olddir[400];
    if ( getcwd( olddir, sizeof(olddir) ) != 0 && chdir( root ) == 0 ) {
        check( "no name: config:x is the file x", iodev_write_all( "config:plain.txt", "file", "p", 1, &e ) && iodev_exists( "plain.txt", "file" ) );
        check( "no name: local:x reads it", slurp_is( "local:plain.txt", "p" ) );
        check( "no name: the sub folder rules are the file driver's", iodev_exists( "local:plain.txt", "file" ) );
        if ( chdir( olddir ) != 0 ) { check( "back", false ); }
    }

    rm_tree( root );
    unsetenv( "XDG_CONFIG_HOME" );
    unsetenv( "XDG_DATA_HOME" );
}

int main( void ) {
    iodev_init();
    test_resolve();
    test_mem_whole();
    test_channels_mem();
    test_null();
    test_std();
    test_file();
    test_list();
    test_register();
    test_phase2();
    test_phase3();
    test_own();
    printf( "%d checks, %d failure(s)\n", checks, failures );
    return failures;
}
