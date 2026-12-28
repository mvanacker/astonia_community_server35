/*
 * Part of Astonia Server 3.5 (c) Daniel Brockhaus. Please read license.txt.
 *
 * Bounded string formatting helpers.
 */

#ifndef STRBUF_H
#define STRBUF_H

#include <stdarg.h>
#include <stdio.h>

// sizeof(a), but a compile error if a is a pointer rather than an array.
#define ASIZE(a) (sizeof(a) + 0 * sizeof(char[1 - 2 * __builtin_types_compatible_p(__typeof__(a), __typeof__(&(a)[0]))]))

// Append formatted text at offset len of a buffer of the given size and
// return the new length. Never writes past the buffer and never returns more
// than size - 1, so it is safe to chain: len = sapp(buf, ASIZE(buf), len, ...).
static inline __attribute__((format(printf, 4, 5))) int sapp(char *buf, size_t size, int len, const char *format, ...) {
    va_list args;
    int n;

    if (len < 0) len = 0;
    if ((size_t)len >= size) return size ? (int)size - 1 : 0;

    va_start(args, format);
    n = vsnprintf(buf + len, size - len, format, args);
    va_end(args);

    if (n < 0) return len;
    if ((size_t)(len + n) >= size) return (int)size - 1;
    return len + n;
}

#endif
