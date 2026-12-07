/*
 * util.c — checked allocation and the StrBuf growable buffer (see util.h).
 */
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Stops the compiler when the C library cannot give us memory. */
static void out_of_memory(void)
{
    fflush(stdout);
    fprintf(stderr, "trqc: fatal: out of memory\n");
    exit(2);
}

void *xmalloc(size_t size)
{
    void *pointer = malloc(size == 0 ? 1 : size);
    if (pointer == NULL) {
        out_of_memory();
    }
    return pointer;
}

void *xcalloc(size_t count, size_t size)
{
    void *pointer = calloc(count == 0 ? 1 : count, size == 0 ? 1 : size);
    if (pointer == NULL) {
        out_of_memory();
    }
    return pointer;
}

void *xrealloc(void *pointer, size_t size)
{
    void *resized = realloc(pointer, size == 0 ? 1 : size);
    if (resized == NULL) {
        out_of_memory();
    }
    return resized;
}

char *xstrdup(const char *text)
{
    size_t length = strlen(text);
    char *copy = xmalloc(length + 1);
    memcpy(copy, text, length + 1);
    return copy;
}

void strbuf_init(StrBuf *buffer)
{
    buffer->capacity = 32;
    buffer->length = 0;
    buffer->data = xmalloc(buffer->capacity);
    buffer->data[0] = '\0';
}

/* Appends one character, doubling the allocation when it is full. */
void strbuf_push(StrBuf *buffer, char character)
{
    if (buffer->length + 1 >= buffer->capacity) {
        buffer->capacity *= 2;
        buffer->data = xrealloc(buffer->data, buffer->capacity);
    }
    buffer->data[buffer->length++] = character;
    buffer->data[buffer->length] = '\0';
}

void strbuf_clear(StrBuf *buffer)
{
    buffer->length = 0;
    buffer->data[0] = '\0';
}

char *strbuf_copy(const StrBuf *buffer)
{
    char *copy = xmalloc(buffer->length + 1);
    memcpy(copy, buffer->data, buffer->length + 1);
    return copy;
}

void strbuf_free(StrBuf *buffer)
{
    free(buffer->data);
    buffer->data = NULL;
    buffer->length = 0;
    buffer->capacity = 0;
}
