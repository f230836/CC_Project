/*
 * symtab.h — Phase 4: the symbol table (scopes and symbols).
 *
 * A scope stack: entering a block pushes a scope, leaving it pops back to
 * the parent. Closed scopes are kept (not freed) so that --symbols can print
 * every scope of the program afterwards. Lookup walks from the current scope
 * to the global scope, so an inner declaration shadows an outer one.
 *
 * Functions live in one global function namespace (LANGUAGE_SPEC.md §6.4)
 * that allows overloading: several functions may share a name if their
 * parameter type lists differ (§8). Each overload gets a unique mangled name.
 */
#ifndef TRQ_SYMTAB_H
#define TRQ_SYMTAB_H

#include "ast.h"

#include <stdio.h>

typedef enum {
    SYM_GLOBAL,   /* global variable or constant */
    SYM_LOCAL,    /* local variable or constant (function or block scope) */
    SYM_PARAM,    /* function parameter */
    SYM_FUNCTION  /* function (one symbol per overload) */
} SymbolKind;

typedef struct Symbol Symbol;

struct Symbol {
    char *name;
    SymbolKind kind;
    BaseType type;        /* a variable's (element) type, or a function's return type */
    int is_array;         /* array variable or array parameter */
    int32_t array_size;   /* declared size; 0 for an array parameter (size comes from the caller) */
    int is_bolted;        /* bolted constant */
    int scope_id;         /* the scope it was declared in */
    int scope_level;      /* 0 global, 1 function, 2+ nested blocks */
    int offset;           /* globals: slot in the global area; params and locals: frame slot */
    int line, column;     /* where it was declared */
    /* functions only */
    int param_count;
    BaseType *param_types;
    int *param_is_array;
    char *mangled_name;   /* unique name of this overload, e.g. "average$rr" */
    int frame_size;       /* frame slots used by parameters and locals */
    Node *definition;     /* the FUNC_DEF node */
    Symbol *next_in_scope;/* list of the symbols of one scope, in declaration order */
};

typedef struct Scope Scope;

struct Scope {
    int id;               /* 0 for the global scope, then in order of creation */
    int level;            /* nesting depth: 0 global, 1 function, 2+ blocks */
    char *description;    /* e.g. "global", "function ignite()", "block @5:9" */
    Scope *parent;
    Symbol *first, *last; /* the symbols declared in this scope, in order */
};

typedef struct SymbolTable SymbolTable;

SymbolTable *symtab_create(void);
void symtab_destroy(SymbolTable *table);

/* Opens a new scope nested in the current one and makes it current.
 * description is copied. Returns the new scope. */
Scope *symtab_open_scope(SymbolTable *table, const char *description);
/* Makes the parent of the current scope current again (the closed scope
 * stays in the table for printing). */
void symtab_close_scope(SymbolTable *table);
Scope *symtab_current_scope(const SymbolTable *table);

/* Adds a variable/parameter symbol to the current scope (the caller has
 * checked for redeclaration) and returns it. name is copied. */
Symbol *symtab_declare(SymbolTable *table, const char *name, SymbolKind kind, BaseType type,
                       int line, int column);
/* The variable/parameter visible under this name: innermost scope first.
 * NULL if there is none. Functions are not found by this lookup. */
Symbol *symtab_lookup(const SymbolTable *table, const char *name);
/* A variable/parameter with this name in the current scope only, or NULL. */
Symbol *symtab_lookup_current(const SymbolTable *table, const char *name);

/* Adds a function (overload) symbol to the global scope; param arrays are
 * copied. The mangled name is built from the parameter types. */
Symbol *symtab_declare_function(SymbolTable *table, const char *name, BaseType return_type,
                                int param_count, const BaseType *param_types,
                                const int *param_is_array, Node *definition, int line, int column);
/* Number of functions named name, and the i-th of them (declaration order). */
int symtab_function_count(const SymbolTable *table, const char *name);
Symbol *symtab_function_at(const SymbolTable *table, const char *name, int index);
/* All functions in declaration order (for later phases). */
int symtab_all_function_count(const SymbolTable *table);
Symbol *symtab_all_function_at(const SymbolTable *table, int index);
/* Number of global variable slots. */
int symtab_global_count(const SymbolTable *table);

/* One-letter code of a parameter type in a mangled name: r f c v i
 * (rpm fuel car con-v-oy ignition; n = neutral), upper case for an array. */
char symtab_type_code(BaseType type, int is_array);

/* Prints every scope with its symbols (trqc --symbols). */
void symtab_print(const SymbolTable *table, FILE *out);

#endif
