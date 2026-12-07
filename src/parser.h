/*
 * parser.h — Phase 3: syntax analysis of TORQUE.
 *
 * A hand-written recursive-descent parser for the LL(1) grammar in
 * docs/grammar.bnf PART C: one function per non-terminal, one token of
 * lookahead. Binary expressions are parsed by precedence climbing (an
 * equivalent, shorter form of the <or_expr> … <mul_expr> chain).
 * It pulls tokens from the lexer on demand and builds the AST (ast.h).
 *
 * Syntax errors are reported as error[SYN] through diag.c. The parser then
 * recovers (panic mode, plus two phrase-level insertions) and continues, so
 * one run reports several syntax errors.
 */
#ifndef TRQ_PARSER_H
#define TRQ_PARSER_H

#include "ast.h"
#include "lexer.h"

#include <stdio.h>

/* Maximum nesting of blocks, gearboxes, parentheses, unary operators and
 * else-if chains (counted together). Deeper input is a syntax error instead
 * of a stack overflow. */
#define PARSER_MAX_NESTING 500

/* Parses a whole program and returns its AST (never NULL; parts that had
 * syntax errors are NODE_ERROR or missing). If trace is not NULL, every
 * production chosen and every token matched is written to it
 * (trqc --parse-trace). */
Node *parse_program(Lexer *lexer, FILE *trace);

#endif
