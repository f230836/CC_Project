/*
 * semantic.h — Phase 4: semantic analysis (type checking, scopes, overloads).
 *
 * semantic_analyze walks the AST built by the parser, builds the symbol
 * table and annotates the tree (docs/phase4_semantics.md):
 *   - every expression node gets its type (value_type) and, when it is a
 *     compile-time constant, its value (S-attributed attributes);
 *   - every name use (VAR_REF, INDEX, CALL) and declaration (DECLARATOR,
 *     PARAM, FUNC_DEF) gets a link to its Symbol;
 *   - every implicit rpm -> fuel conversion becomes an explicit
 *     NODE_WIDEN node in the tree.
 * Every semantic error is reported as file:line:col: error[SEM]: message.
 */
#ifndef TRQ_SEMANTIC_H
#define TRQ_SEMANTIC_H

#include "ast.h"
#include "symtab.h"

/* Analyzes the whole program. Returns the symbol table (the caller frees
 * it with symtab_destroy); the number of errors is diag_error_count(). */
SymbolTable *semantic_analyze(Node *program);

#endif
