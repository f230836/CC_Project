/*
 * lexer.h — Phase 2: lexical analysis of TORQUE source (LANGUAGE_SPEC.md §2).
 *
 * The lexer reads the source file through a two-buffer input scheme with
 * sentinels and turns it into tokens on demand, one per lexer_next() call.
 * Lexical errors are reported through diag.c with error[LEX]; the lexer then
 * recovers and keeps scanning, so one run reports every lexical error.
 */
#ifndef TRQ_LEXER_H
#define TRQ_LEXER_H

#include "token.h"

typedef struct Lexer Lexer; /* opaque: the buffers and scan position */

/* Opens path for reading. Returns NULL if the file cannot be opened
 * (errno tells why). */
Lexer *lexer_create(const char *path);

/* Returns the next token; the caller owns it (token_free). At the end of
 * the input it returns TOK_EOF, again on every later call. */
Token lexer_next(Lexer *lexer);

void lexer_destroy(Lexer *lexer);

#endif
