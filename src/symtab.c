/*
 * symtab.c — Phase 4: symbol table with a scope stack (see symtab.h).
 *
 * Data layout: every scope ever opened is kept in `scopes` (in creation
 * order) and owns a linked list of its symbols; `current` is the top of
 * the scope stack (the parent links form the stack). Functions are also
 * kept in `functions` (declaration order) for overload resolution.
 */
#include "symtab.h"

#include "util.h"

#include <stdlib.h>
#include <string.h>

struct SymbolTable {
    Scope **scopes;       /* every scope, in creation order; scopes[0] is global */
    int scope_count;
    int scope_capacity;
    Scope *current;       /* top of the scope stack */
    Symbol **functions;   /* every function symbol, in declaration order */
    int function_count;
    int function_capacity;
    int global_count;     /* global variable slots handed out */
};

/* Appends a symbol to the end of a scope's list. */
static void scope_append(Scope *scope, Symbol *symbol)
{
    if (scope->last == NULL) {
        scope->first = symbol;
    } else {
        scope->last->next_in_scope = symbol;
    }
    scope->last = symbol;
}

SymbolTable *symtab_create(void)
{
    SymbolTable *table = xcalloc(1, sizeof *table);
    symtab_open_scope(table, "global");
    return table;
}

static void free_symbol(Symbol *symbol)
{
    free(symbol->name);
    free(symbol->param_types);
    free(symbol->param_is_array);
    free(symbol->mangled_name);
    free(symbol);
}

void symtab_destroy(SymbolTable *table)
{
    if (table == NULL) {
        return;
    }
    for (int index = 0; index < table->scope_count; index++) {
        Scope *scope = table->scopes[index];
        Symbol *symbol = scope->first;
        while (symbol != NULL) {
            Symbol *next = symbol->next_in_scope;
            free_symbol(symbol);
            symbol = next;
        }
        free(scope->description);
        free(scope);
    }
    free(table->scopes);
    free(table->functions);
    free(table);
}

/* Scope management: push a new scope on the scope stack (Phase 4). */
Scope *symtab_open_scope(SymbolTable *table, const char *description)
{
    Scope *scope = xcalloc(1, sizeof *scope);
    scope->id = table->scope_count;
    scope->parent = table->current;
    scope->level = (table->current == NULL) ? 0 : table->current->level + 1;
    scope->description = xstrdup(description);
    if (table->scope_count == table->scope_capacity) {
        table->scope_capacity = table->scope_capacity == 0 ? 16 : table->scope_capacity * 2;
        table->scopes = xrealloc(table->scopes, (size_t)table->scope_capacity * sizeof *table->scopes);
    }
    table->scopes[table->scope_count++] = scope;
    table->current = scope;
    return scope;
}

/* Pops the scope stack. The global scope is never popped. */
void symtab_close_scope(SymbolTable *table)
{
    if (table->current != NULL && table->current->parent != NULL) {
        table->current = table->current->parent;
    }
}

Scope *symtab_current_scope(const SymbolTable *table)
{
    return table->current;
}

Symbol *symtab_declare(SymbolTable *table, const char *name, SymbolKind kind, BaseType type,
                       int line, int column)
{
    Symbol *symbol = xcalloc(1, sizeof *symbol);
    symbol->name = xstrdup(name);
    symbol->kind = kind;
    symbol->type = type;
    symbol->scope_id = table->current->id;
    symbol->scope_level = table->current->level;
    symbol->line = line;
    symbol->column = column;
    if (kind == SYM_GLOBAL) {
        symbol->offset = table->global_count++;
    }
    scope_append(table->current, symbol);
    return symbol;
}

/* Searches one scope's list for a variable/parameter (not a function). */
static Symbol *find_in_scope(const Scope *scope, const char *name)
{
    for (Symbol *symbol = scope->first; symbol != NULL; symbol = symbol->next_in_scope) {
        if (symbol->kind != SYM_FUNCTION && strcmp(symbol->name, name) == 0) {
            return symbol;
        }
    }
    return NULL;
}

/* Name lookup with static scoping: innermost scope outwards (Phase 4). */
Symbol *symtab_lookup(const SymbolTable *table, const char *name)
{
    for (const Scope *scope = table->current; scope != NULL; scope = scope->parent) {
        Symbol *symbol = find_in_scope(scope, name);
        if (symbol != NULL) {
            return symbol;
        }
    }
    return NULL;
}

Symbol *symtab_lookup_current(const SymbolTable *table, const char *name)
{
    return find_in_scope(table->current, name);
}

char symtab_type_code(BaseType type, int is_array)
{
    static const char codes[] = { 'r', 'f', 'c', 'v', 'i', 'n', '?' };
    char code = codes[type <= TYPE_ERROR ? type : TYPE_ERROR];
    return is_array ? (char)(code - 'a' + 'A') : code;
}

/* Name mangling for overloading: "<name>$<one code per parameter>", e.g.
 * average(rpm, rpm) -> "average$rr", sum(rpm a[]) -> "sum$R". */
static char *mangle(const char *name, int param_count, const BaseType *param_types,
                    const int *param_is_array)
{
    size_t length = strlen(name);
    char *mangled = xmalloc(length + 2 + (size_t)param_count);
    memcpy(mangled, name, length);
    mangled[length] = '$';
    for (int index = 0; index < param_count; index++) {
        mangled[length + 1 + (size_t)index] = symtab_type_code(param_types[index], param_is_array[index]);
    }
    mangled[length + 1 + (size_t)param_count] = '\0';
    return mangled;
}

Symbol *symtab_declare_function(SymbolTable *table, const char *name, BaseType return_type,
                                int param_count, const BaseType *param_types,
                                const int *param_is_array, Node *definition, int line, int column)
{
    Scope *global = table->scopes[0];
    Symbol *symbol = xcalloc(1, sizeof *symbol);
    symbol->name = xstrdup(name);
    symbol->kind = SYM_FUNCTION;
    symbol->type = return_type;
    symbol->scope_id = 0;
    symbol->scope_level = 0;
    symbol->line = line;
    symbol->column = column;
    symbol->param_count = param_count;
    symbol->param_types = xmalloc(sizeof(BaseType) * (size_t)(param_count > 0 ? param_count : 1));
    symbol->param_is_array = xmalloc(sizeof(int) * (size_t)(param_count > 0 ? param_count : 1));
    for (int index = 0; index < param_count; index++) {
        symbol->param_types[index] = param_types[index];
        symbol->param_is_array[index] = param_is_array[index];
    }
    symbol->mangled_name = mangle(name, param_count, param_types, param_is_array);
    symbol->definition = definition;
    scope_append(global, symbol);
    if (table->function_count == table->function_capacity) {
        table->function_capacity = table->function_capacity == 0 ? 8 : table->function_capacity * 2;
        table->functions = xrealloc(table->functions,
                                    (size_t)table->function_capacity * sizeof *table->functions);
    }
    table->functions[table->function_count++] = symbol;
    return symbol;
}

int symtab_function_count(const SymbolTable *table, const char *name)
{
    int count = 0;
    for (int index = 0; index < table->function_count; index++) {
        if (strcmp(table->functions[index]->name, name) == 0) {
            count++;
        }
    }
    return count;
}

Symbol *symtab_function_at(const SymbolTable *table, const char *name, int wanted)
{
    int seen = 0;
    for (int index = 0; index < table->function_count; index++) {
        if (strcmp(table->functions[index]->name, name) == 0) {
            if (seen == wanted) {
                return table->functions[index];
            }
            seen++;
        }
    }
    return NULL;
}

int symtab_all_function_count(const SymbolTable *table)
{
    return table->function_count;
}

Symbol *symtab_all_function_at(const SymbolTable *table, int index)
{
    return (index >= 0 && index < table->function_count) ? table->functions[index] : NULL;
}

int symtab_global_count(const SymbolTable *table)
{
    return table->global_count;
}

static const char *kind_name(const Symbol *symbol)
{
    switch (symbol->kind) {
    case SYM_GLOBAL: return symbol->is_bolted ? "global const" : "global var";
    case SYM_LOCAL: return symbol->is_bolted ? "local const" : "local var";
    case SYM_PARAM: return "param";
    case SYM_FUNCTION: return "function";
    }
    return "?";
}

/* The type column: "rpm", "rpm[3]", "rpm[]" (array parameter), or a
 * function's signature "(rpm, fuel) -> neutral". */
static void format_type(const Symbol *symbol, char *text, size_t size)
{
    if (symbol->kind == SYM_FUNCTION) {
        size_t used = (size_t)snprintf(text, size, "(");
        for (int index = 0; index < symbol->param_count && used < size; index++) {
            used += (size_t)snprintf(text + used, size - used, "%s%s%s", index > 0 ? ", " : "",
                                     ast_type_name(symbol->param_types[index]),
                                     symbol->param_is_array[index] ? "[]" : "");
        }
        if (used < size) {
            snprintf(text + used, size - used, ") -> %s", ast_type_name(symbol->type));
        }
    } else if (symbol->is_array && symbol->kind == SYM_PARAM) {
        snprintf(text, size, "%s[]", ast_type_name(symbol->type));
    } else if (symbol->is_array) {
        snprintf(text, size, "%s[%ld]", ast_type_name(symbol->type), (long)symbol->array_size);
    } else {
        snprintf(text, size, "%s", ast_type_name(symbol->type));
    }
}

/* trqc --symbols: every scope (with its level and parent), then one line
 * per symbol: name, kind, type, storage slot, declaration position. */
void symtab_print(const SymbolTable *table, FILE *out)
{
    fprintf(out, "Symbol table (%d scopes)\n", table->scope_count);
    for (int index = 0; index < table->scope_count; index++) {
        const Scope *scope = table->scopes[index];
        fprintf(out, "\nscope %d: %s  (level %d", scope->id, scope->description, scope->level);
        if (scope->parent != NULL) {
            fprintf(out, ", inside scope %d", scope->parent->id);
        }
        fprintf(out, ")\n");
        if (scope->first == NULL) {
            fprintf(out, "  (no symbols)\n");
            continue;
        }
        fprintf(out, "  %-16s %-13s %-32s %-14s %s\n", "name", "kind", "type", "storage", "declared");
        for (const Symbol *symbol = scope->first; symbol != NULL; symbol = symbol->next_in_scope) {
            char type_text[160];
            char storage[48];
            format_type(symbol, type_text, sizeof type_text);
            switch (symbol->kind) {
            case SYM_GLOBAL:
                snprintf(storage, sizeof storage, "global %d", symbol->offset);
                break;
            case SYM_FUNCTION:
                snprintf(storage, sizeof storage, "%s", symbol->mangled_name);
                break;
            default:
                snprintf(storage, sizeof storage, "frame %d", symbol->offset);
                break;
            }
            fprintf(out, "  %-16s %-13s %-32s %-14s %d:%d", symbol->name, kind_name(symbol), type_text,
                    storage, symbol->line, symbol->column);
            if (symbol->kind == SYM_FUNCTION) {
                fprintf(out, "  (frame size %d)", symbol->frame_size);
            }
            fprintf(out, "\n");
        }
    }
}
