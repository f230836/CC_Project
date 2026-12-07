/*
 * util.h — small helpers shared by every phase: checked allocation and a
 * growable character buffer (StrBuf).
 *
 * If memory runs out, the checked allocators print
 * "trqc: fatal: out of memory" and exit with code 2, so callers never
 * receive NULL and never need their own NULL checks.
 */
#ifndef TRQ_UTIL_H
#define TRQ_UTIL_H

#include <stddef.h>

void *xmalloc(size_t size);
void *xcalloc(size_t count, size_t size);
void *xrealloc(void *pointer, size_t size);
char *xstrdup(const char *text);

/* A growable, always NUL-terminated character buffer. */
typedef struct {
    char *data;      /* the characters, followed by a '\0' */
    size_t length;   /* number of characters, not counting the '\0' */
    size_t capacity; /* bytes allocated for data */
} StrBuf;

void strbuf_init(StrBuf *buffer);
void strbuf_push(StrBuf *buffer, char character);
void strbuf_clear(StrBuf *buffer);
char *strbuf_copy(const StrBuf *buffer); /* new heap copy of the contents */
void strbuf_free(StrBuf *buffer);

#endif
