/*
 * grammar_lab.c — parsing-theory workbench for the TORQUE project (Phase 3).
 *
 * Reads a context-free grammar written in the notation of docs/grammar.bnf
 * and prints, on request:
 *   --first-follow    FIRST and FOLLOW sets (and nullable non-terminals)
 *   --ll1             the LL(1) predictive parsing table, conflicts flagged
 *   --lr0             LR(0) item sets, GOTO transitions and the LR(0) table
 *   --slr             the SLR(1) table (LR(0) states, reduce on FOLLOW)
 *   --clr             canonical LR(1) item sets and the CLR(1) table
 *   --lalr            the LALR(1) table (CLR(1) states merged by core)
 *   --parse "input"   a step-by-step shift-reduce parse of the input, with
 *                     the table chosen by --with lr0|slr|clr|lalr (default lalr)
 *   --opp             operator-precedence relations (from LEADING/TRAILING)
 *   --opp-parse "in"  an operator-precedence parse trace
 * It is a teaching tool, separate from the compiler: the compiler's own
 * parser is the recursive-descent one in src/parser.c.
 *
 * Grammar notation: <name> non-terminal; "text" or a bare NAME terminal;
 * ::= starts a rule; | separates alternatives; ε (or EPSILON) is the empty
 * string; // starts a comment. The first rule's left side is the start
 * symbol. --section NAME reads only the lines between "// BEGIN NAME" and
 * "// END NAME".
 *
 * Exit codes: 0 success, 1 the --parse / --opp-parse input was rejected,
 * 2 usage error or invalid grammar file.
 */
#include "../../src/util.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SYMBOLS 300
#define MAX_PRODUCTIONS 400
#define MAX_RHS 24
#define NAME_LENGTH 64
#define MAX_STATES 4000
#define MAX_CELL_ACTIONS 4
#define MAX_INPUT_TOKENS 200
#define NO_LOOKAHEAD (-1)
#define PARSE_STACK_SIZE (2 * MAX_INPUT_TOKENS + 8) /* shift-reduce stack entries */
#define MAX_PARSE_STEPS 100000                      /* guards against reduce loops */

/* ======================================================================
 * Grammar representation and reading
 * ====================================================================== */

typedef struct {
    char name[NAME_LENGTH];    /* as written: <expr>, "+", IDENT */
    char display[NAME_LENGTH]; /* in tables and input: <expr>, +, IDENT */
    int is_terminal;
    int defined;               /* a non-terminal that has at least one rule */
} Symbol;

typedef struct {
    int lhs;
    int length;
    int rhs[MAX_RHS];
} Production;

typedef struct {
    Symbol symbols[MAX_SYMBOLS];
    int symbol_count;
    Production productions[MAX_PRODUCTIONS]; /* production 0 is S' ::= S */
    int production_count;
    int start;           /* the grammar's start symbol S */
    int augmented_start; /* S' */
    int end_marker;      /* $ */
    int terminals[MAX_SYMBOLS];    /* column order: terminals as they appear, then $ */
    int terminal_count;
    int nonterminals[MAX_SYMBOLS]; /* definition order, without S' */
    int nonterminal_count;
    unsigned char nullable[MAX_SYMBOLS];
    unsigned char first[MAX_SYMBOLS][MAX_SYMBOLS];  /* first[X][t] = 1 if t ∈ FIRST(X) */
    unsigned char follow[MAX_SYMBOLS][MAX_SYMBOLS]; /* follow[A][t] = 1 if t ∈ FOLLOW(A) */
} Grammar;

/* Reports an error and exits with code 2. stdout is flushed first, so the
 * message appears after the output printed so far. */
static void fatal(const char *message, const char *detail)
{
    fflush(stdout);
    fprintf(stderr, "grammar_lab: error: %s%s%s\n", message, detail[0] != '\0' ? ": " : "", detail);
    exit(2);
}

/* Returns the index of the symbol with this name, adding it if it is new. */
static int intern_symbol(Grammar *grammar, const char *name, int is_terminal)
{
    Symbol *symbol;
    for (int index = 0; index < grammar->symbol_count; index++) {
        if (strcmp(grammar->symbols[index].name, name) == 0) {
            return index;
        }
    }
    if (grammar->symbol_count >= MAX_SYMBOLS) {
        fatal("too many symbols", name);
    }
    if (strlen(name) >= NAME_LENGTH) {
        fatal("symbol name too long", name);
    }
    symbol = &grammar->symbols[grammar->symbol_count];
    strcpy(symbol->name, name);
    strcpy(symbol->display, name);
    if (name[0] == '"') { /* "+" is displayed as + */
        size_t length = strlen(name);
        memcpy(symbol->display, name + 1, length - 2);
        symbol->display[length - 2] = '\0';
    }
    symbol->is_terminal = is_terminal;
    return grammar->symbol_count++;
}

/* Reads the whole file, or only the lines between "// BEGIN section" and
 * "// END section". Returns a heap string. */
static char *read_grammar_text(const char *path, const char *section)
{
    FILE *file = fopen(path, "rb");
    StrBuf text;
    char line[2048];
    char begin_marker[128];
    char end_marker[128];
    int inside = (section == NULL);
    int found = (section == NULL);
    char *result;

    if (file == NULL) {
        fatal("cannot open grammar file", path);
    }
    if (section != NULL) {
        snprintf(begin_marker, sizeof begin_marker, "// BEGIN %s", section);
        snprintf(end_marker, sizeof end_marker, "// END %s", section);
    }
    strbuf_init(&text);
    while (fgets(line, sizeof line, file) != NULL) {
        if (section != NULL && strncmp(line, begin_marker, strlen(begin_marker)) == 0) {
            inside = 1;
            found = 1;
            continue;
        }
        if (section != NULL && strncmp(line, end_marker, strlen(end_marker)) == 0) {
            inside = 0;
            continue;
        }
        if (inside) {
            for (const char *cursor = line; *cursor != '\0'; cursor++) {
                strbuf_push(&text, *cursor);
            }
        }
    }
    fclose(file);
    if (!found) {
        strbuf_free(&text);
        fatal("section not found in grammar file", section);
    }
    result = strbuf_copy(&text);
    strbuf_free(&text);
    return result;
}

/* Grammar-file tokens. */
typedef enum { GT_END, GT_NONTERMINAL, GT_TERMINAL, GT_DEFINES, GT_BAR, GT_EPSILON } GrammarTokenKind;

/* Reads the next grammar-file token starting at *cursor into text. */
static GrammarTokenKind next_grammar_token(const char **cursor, char *text)
{
    const char *at = *cursor;
    size_t length = 0;
    for (;;) {
        while (*at != '\0' && isspace((unsigned char)*at)) {
            at++;
        }
        if (at[0] == '/' && at[1] == '/') { /* comment to end of line */
            while (*at != '\0' && *at != '\n') {
                at++;
            }
            continue;
        }
        break;
    }
    if (*at == '\0') {
        *cursor = at;
        return GT_END;
    }
    if (strncmp(at, "::=", 3) == 0) {
        *cursor = at + 3;
        return GT_DEFINES;
    }
    if (*at == '|') {
        *cursor = at + 1;
        return GT_BAR;
    }
    if (strncmp(at, "\xCE\xB5", 2) == 0) { /* ε in UTF-8 */
        *cursor = at + 2;
        return GT_EPSILON;
    }
    if (*at == '<' || *at == '"') {
        char closer = (*at == '<') ? '>' : '"';
        text[length++] = *at++;
        while (*at != '\0' && *at != closer && *at != '\n' && length < NAME_LENGTH - 2) {
            text[length++] = *at++;
        }
        if (*at != closer && *at != '\0' && *at != '\n') {
            text[length] = '\0';
            fatal("symbol name too long in grammar file", text);
        }
        if (*at != closer) {
            text[length] = '\0';
            fatal("unterminated symbol in grammar file", text);
        }
        text[length++] = *at++;
        text[length] = '\0';
        *cursor = at;
        return closer == '>' ? GT_NONTERMINAL : GT_TERMINAL;
    }
    if (isalpha((unsigned char)*at) || *at == '_') {
        while ((isalnum((unsigned char)*at) || *at == '_') && length < NAME_LENGTH - 1) {
            text[length++] = *at++;
        }
        text[length] = '\0';
        if (isalnum((unsigned char)*at) || *at == '_') {
            fatal("symbol name too long in grammar file", text);
        }
        *cursor = at;
        return strcmp(text, "EPSILON") == 0 ? GT_EPSILON : GT_TERMINAL;
    }
    text[0] = *at;
    text[1] = '\0';
    fatal("unexpected character in grammar file", text);
    return GT_END;
}

/* Parses the grammar text: "<A> ::= alt | alt ...", where a non-terminal
 * followed by ::= starts a new rule. Adds production 0: S' ::= S. */
static void parse_grammar(Grammar *grammar, const char *text)
{
    const char *cursor = text;
    char token[NAME_LENGTH];
    char lookahead_text[NAME_LENGTH];
    Production *current = NULL;
    GrammarTokenKind kind;

    memset(grammar, 0, sizeof *grammar);
    grammar->augmented_start = intern_symbol(grammar, "<S'>", 0);
    grammar->production_count = 1; /* production 0 is filled in below */
    grammar->start = -1;

    kind = next_grammar_token(&cursor, token);
    while (kind != GT_END) {
        if (kind == GT_NONTERMINAL) {
            const char *after = cursor;
            if (next_grammar_token(&after, lookahead_text) == GT_DEFINES) {
                int lhs = intern_symbol(grammar, token, 0);
                grammar->symbols[lhs].defined = 1;
                if (grammar->start < 0) {
                    grammar->start = lhs;
                }
                cursor = after;
                if (grammar->production_count >= MAX_PRODUCTIONS) {
                    fatal("too many productions", token);
                }
                current = &grammar->productions[grammar->production_count++];
                current->lhs = lhs;
                current->length = 0;
                kind = next_grammar_token(&cursor, token);
                continue;
            }
        }
        if (current == NULL) {
            fatal("grammar must start with a rule '<name> ::= ...', found", token);
        }
        if (kind == GT_BAR) {
            if (grammar->production_count >= MAX_PRODUCTIONS) {
                fatal("too many productions", "");
            }
            int lhs = current->lhs;
            current = &grammar->productions[grammar->production_count++];
            current->lhs = lhs;
            current->length = 0;
        } else if (kind == GT_NONTERMINAL || kind == GT_TERMINAL) {
            if (current->length >= MAX_RHS) {
                fatal("right-hand side too long", token);
            }
            current->rhs[current->length++] = intern_symbol(grammar, token, kind == GT_TERMINAL);
        } else if (kind == GT_DEFINES) {
            fatal("'::=' without a non-terminal before it", "");
        }
        /* GT_EPSILON adds nothing: the alternative stays empty */
        kind = next_grammar_token(&cursor, token);
    }
    if (grammar->start < 0) {
        fatal("the grammar has no rules", "");
    }
    for (int index = 0; index < grammar->symbol_count; index++) {
        const Symbol *symbol = &grammar->symbols[index];
        if (!symbol->is_terminal && !symbol->defined && index != grammar->augmented_start) {
            fatal("non-terminal used but never defined", symbol->name);
        }
    }
    grammar->end_marker = intern_symbol(grammar, "$", 1);
    grammar->productions[0].lhs = grammar->augmented_start;
    grammar->productions[0].length = 1;
    grammar->productions[0].rhs[0] = grammar->start;

    for (int index = 0; index < grammar->symbol_count; index++) {
        if (grammar->symbols[index].is_terminal && index != grammar->end_marker) {
            grammar->terminals[grammar->terminal_count++] = index;
        } else if (!grammar->symbols[index].is_terminal && index != grammar->augmented_start) {
            grammar->nonterminals[grammar->nonterminal_count++] = index;
        }
    }
    grammar->terminals[grammar->terminal_count++] = grammar->end_marker;
}

static int is_terminal(const Grammar *grammar, int symbol)
{
    return grammar->symbols[symbol].is_terminal;
}

static void print_production(const Grammar *grammar, int number, FILE *out)
{
    const Production *production = &grammar->productions[number];
    fprintf(out, "%s ::=", grammar->symbols[production->lhs].name);
    if (production->length == 0) {
        fputs(" ε", out);
    }
    for (int index = 0; index < production->length; index++) {
        fprintf(out, " %s", grammar->symbols[production->rhs[index]].name);
    }
}

static void print_productions(const Grammar *grammar)
{
    printf("Productions (%d, plus the augmented production 0):\n", grammar->production_count - 1);
    for (int number = 0; number < grammar->production_count; number++) {
        printf("  %3d  ", number);
        print_production(grammar, number, stdout);
        putchar('\n');
    }
    putchar('\n');
}

/* ======================================================================
 * FIRST and FOLLOW
 * ====================================================================== */

/* FIRST sets by fixed-point iteration: FIRST(t) = {t} for a terminal; for
 * A ::= Y1 … Yk add FIRST(Y1), and FIRST(Y2) if Y1 is nullable, and so on;
 * A is nullable if every Yi is. */
static void compute_first(Grammar *grammar)
{
    int changed = 1;
    for (int symbol = 0; symbol < grammar->symbol_count; symbol++) {
        if (is_terminal(grammar, symbol)) {
            grammar->first[symbol][symbol] = 1;
        }
    }
    while (changed) {
        changed = 0;
        for (int number = 0; number < grammar->production_count; number++) {
            const Production *production = &grammar->productions[number];
            int all_nullable = 1;
            for (int index = 0; index < production->length && all_nullable; index++) {
                int symbol = production->rhs[index];
                for (int terminal = 0; terminal < grammar->symbol_count; terminal++) {
                    if (grammar->first[symbol][terminal] && !grammar->first[production->lhs][terminal]) {
                        grammar->first[production->lhs][terminal] = 1;
                        changed = 1;
                    }
                }
                all_nullable = grammar->nullable[symbol];
            }
            if (all_nullable && !grammar->nullable[production->lhs]) {
                grammar->nullable[production->lhs] = 1;
                changed = 1;
            }
        }
    }
}

/* FIRST of the sequence symbols[0..count-1] followed by the terminal
 * `lookahead` (or by nothing if NO_LOOKAHEAD). Writes the set into out and
 * returns 1 if the whole sequence (without the lookahead) is nullable. */
static int first_of_sequence(const Grammar *grammar, const int *symbols, int count, int lookahead,
                             unsigned char *out)
{
    memset(out, 0, MAX_SYMBOLS);
    for (int index = 0; index < count; index++) {
        for (int terminal = 0; terminal < grammar->symbol_count; terminal++) {
            if (grammar->first[symbols[index]][terminal]) {
                out[terminal] = 1;
            }
        }
        if (!grammar->nullable[symbols[index]]) {
            return 0;
        }
    }
    if (lookahead != NO_LOOKAHEAD) {
        out[lookahead] = 1;
    }
    return 1;
}

/* FOLLOW sets by fixed-point iteration: $ ∈ FOLLOW(S'); for A ::= α B β,
 * FIRST(β) ⊆ FOLLOW(B), and FOLLOW(A) ⊆ FOLLOW(B) if β is nullable. */
static void compute_follow(Grammar *grammar)
{
    unsigned char rest[MAX_SYMBOLS];
    int changed = 1;
    grammar->follow[grammar->augmented_start][grammar->end_marker] = 1;
    while (changed) {
        changed = 0;
        for (int number = 0; number < grammar->production_count; number++) {
            const Production *production = &grammar->productions[number];
            for (int index = 0; index < production->length; index++) {
                int symbol = production->rhs[index];
                int rest_nullable;
                if (is_terminal(grammar, symbol)) {
                    continue;
                }
                rest_nullable = first_of_sequence(grammar, production->rhs + index + 1,
                                                  production->length - index - 1, NO_LOOKAHEAD, rest);
                for (int terminal = 0; terminal < grammar->symbol_count; terminal++) {
                    int add = rest[terminal] || (rest_nullable && grammar->follow[production->lhs][terminal]);
                    if (add && !grammar->follow[symbol][terminal]) {
                        grammar->follow[symbol][terminal] = 1;
                        changed = 1;
                    }
                }
            }
        }
    }
}

static void print_terminal_set(const Grammar *grammar, const unsigned char *set, int with_epsilon)
{
    int first_item = 1;
    fputs("{ ", stdout);
    for (int index = 0; index < grammar->terminal_count; index++) {
        int terminal = grammar->terminals[index];
        if (set[terminal]) {
            printf("%s%s", first_item ? "" : ", ", grammar->symbols[terminal].display);
            first_item = 0;
        }
    }
    if (with_epsilon) {
        printf("%sε", first_item ? "" : ", ");
    }
    fputs(" }", stdout);
}

static void print_first_follow(const Grammar *grammar)
{
    printf("FIRST and FOLLOW sets\n");
    for (int index = 0; index < grammar->nonterminal_count; index++) {
        int symbol = grammar->nonterminals[index];
        printf("  FIRST(%s) = ", grammar->symbols[symbol].name);
        print_terminal_set(grammar, grammar->first[symbol], grammar->nullable[symbol]);
        putchar('\n');
    }
    putchar('\n');
    for (int index = 0; index < grammar->nonterminal_count; index++) {
        int symbol = grammar->nonterminals[index];
        printf("  FOLLOW(%s) = ", grammar->symbols[symbol].name);
        print_terminal_set(grammar, grammar->follow[symbol], 0);
        putchar('\n');
    }
    putchar('\n');
}

/* ======================================================================
 * LL(1) table
 * ====================================================================== */

/* Builds M[A, t] from PREDICT(A ::= α) = FIRST(α) - ε, plus FOLLOW(A) if α
 * is nullable, and prints it. A cell with two productions is a conflict:
 * the grammar is not LL(1) there. Small tables are printed as a grid,
 * large ones row by row. Returns the number of conflicts. */
static int print_ll1_table(const Grammar *grammar)
{
    static int cells[MAX_SYMBOLS][MAX_SYMBOLS][2]; /* up to two productions per cell; -1 = none */
    unsigned char predict[MAX_SYMBOLS];
    int conflicts = 0;

    for (int row = 0; row < MAX_SYMBOLS; row++) {
        for (int column = 0; column < MAX_SYMBOLS; column++) {
            cells[row][column][0] = -1;
            cells[row][column][1] = -1;
        }
    }
    printf("LL(1) parsing table M[A, t]  (cell = production number; a cell with two numbers is a conflict)\n");
    for (int number = 1; number < grammar->production_count; number++) {
        const Production *production = &grammar->productions[number];
        int nullable = first_of_sequence(grammar, production->rhs, production->length, NO_LOOKAHEAD, predict);
        for (int terminal = 0; terminal < grammar->symbol_count; terminal++) {
            if (!(predict[terminal] || (nullable && grammar->follow[production->lhs][terminal]))) {
                continue;
            }
            int *cell = cells[production->lhs][terminal];
            if (cell[0] < 0) {
                cell[0] = number;
            } else if (cell[0] != number) {
                if (cell[1] < 0) {
                    cell[1] = number;
                }
                conflicts++;
                printf("  CONFLICT M[%s, %s]: productions %d and %d\n", grammar->symbols[production->lhs].name,
                       grammar->symbols[terminal].display, cell[0], number);
            }
        }
    }

    if (grammar->terminal_count <= 14) {
        printf("  %-14s", "");
        for (int index = 0; index < grammar->terminal_count; index++) {
            printf("%-8s", grammar->symbols[grammar->terminals[index]].display);
        }
        putchar('\n');
        for (int row = 0; row < grammar->nonterminal_count; row++) {
            int symbol = grammar->nonterminals[row];
            printf("  %-14s", grammar->symbols[symbol].name);
            for (int index = 0; index < grammar->terminal_count; index++) {
                const int *cell = cells[symbol][grammar->terminals[index]];
                char text[24] = "";
                if (cell[1] >= 0) {
                    snprintf(text, sizeof text, "%d/%d", cell[0], cell[1]);
                } else if (cell[0] >= 0) {
                    snprintf(text, sizeof text, "%d", cell[0]);
                }
                printf("%-8s", text);
            }
            putchar('\n');
        }
    } else {
        for (int row = 0; row < grammar->nonterminal_count; row++) {
            int symbol = grammar->nonterminals[row];
            printf("  %s\n", grammar->symbols[symbol].name);
            for (int number = 1; number < grammar->production_count; number++) {
                int any = 0;
                if (grammar->productions[number].lhs != symbol) {
                    continue;
                }
                printf("      %3d on ", number);
                for (int index = 0; index < grammar->terminal_count; index++) {
                    const int *cell = cells[symbol][grammar->terminals[index]];
                    if (cell[0] == number || cell[1] == number) {
                        printf("%s%s", any ? " " : "", grammar->symbols[grammar->terminals[index]].display);
                        any = 1;
                    }
                }
                printf("%s    (", any ? "" : "(never)");
                print_production(grammar, number, stdout);
                printf(")\n");
            }
        }
    }
    printf("  %d conflict%s: the grammar is %sLL(1)\n\n", conflicts, conflicts == 1 ? "" : "s",
           conflicts == 0 ? "" : "NOT ");
    return conflicts;
}

/* ======================================================================
 * LR automata: LR(0) and canonical LR(1) item sets, LALR(1) merging
 * ====================================================================== */

typedef struct {
    int production;
    int dot;       /* position of the dot in the right-hand side */
    int lookahead; /* LR(1) lookahead terminal, or NO_LOOKAHEAD for LR(0) */
} Item;

typedef struct {
    Item *items;
    int count;
    int capacity;
    int *next; /* next[symbol] = state reached by GOTO on symbol, or -1 */
} ItemSet;

typedef struct {
    ItemSet *states;
    int count;
    int capacity;
    int with_lookahead;
} Automaton;

static int compare_items(const void *left_pointer, const void *right_pointer)
{
    const Item *left = left_pointer;
    const Item *right = right_pointer;
    if (left->production != right->production) {
        return left->production - right->production;
    }
    if (left->dot != right->dot) {
        return left->dot - right->dot;
    }
    return left->lookahead - right->lookahead;
}

static int item_set_contains(const ItemSet *set, Item item)
{
    for (int index = 0; index < set->count; index++) {
        if (compare_items(&set->items[index], &item) == 0) {
            return 1;
        }
    }
    return 0;
}

static void item_set_add(ItemSet *set, Item item)
{
    if (item_set_contains(set, item)) {
        return;
    }
    if (set->count == set->capacity) {
        set->capacity = set->capacity == 0 ? 8 : set->capacity * 2;
        set->items = xrealloc(set->items, (size_t)set->capacity * sizeof *set->items);
    }
    set->items[set->count++] = item;
}

static void item_set_free(ItemSet *set)
{
    free(set->items);
    free(set->next);
    set->items = NULL;
    set->next = NULL;
}

/* CLOSURE(I): while an item has the dot before a non-terminal B, add every
 * B ::= . γ. For LR(1) items [A ::= α . B β, a] the new items get each
 * lookahead b in FIRST(β a). The set is then sorted, so equal sets compare
 * equal item by item. */
static void closure(const Grammar *grammar, ItemSet *set)
{
    unsigned char lookaheads[MAX_SYMBOLS];
    for (int index = 0; index < set->count; index++) { /* set->count grows */
        Item item = set->items[index];
        const Production *production = &grammar->productions[item.production];
        int after_dot;
        if (item.dot >= production->length) {
            continue;
        }
        after_dot = production->rhs[item.dot];
        if (is_terminal(grammar, after_dot)) {
            continue;
        }
        if (item.lookahead != NO_LOOKAHEAD) {
            first_of_sequence(grammar, production->rhs + item.dot + 1, production->length - item.dot - 1,
                              item.lookahead, lookaheads);
        }
        for (int number = 0; number < grammar->production_count; number++) {
            if (grammar->productions[number].lhs != after_dot) {
                continue;
            }
            if (item.lookahead == NO_LOOKAHEAD) {
                Item added = { number, 0, NO_LOOKAHEAD };
                item_set_add(set, added);
            } else {
                for (int terminal = 0; terminal < grammar->symbol_count; terminal++) {
                    if (lookaheads[terminal]) {
                        Item added = { number, 0, terminal };
                        item_set_add(set, added);
                    }
                }
            }
        }
    }
    qsort(set->items, (size_t)set->count, sizeof *set->items, compare_items);
}

/* GOTO(I, X): advance the dot over X in every item that has X after the
 * dot, then take the closure. The result may be empty. */
static ItemSet goto_set(const Grammar *grammar, const ItemSet *from, int symbol)
{
    ItemSet result = { NULL, 0, 0, NULL };
    for (int index = 0; index < from->count; index++) {
        Item item = from->items[index];
        const Production *production = &grammar->productions[item.production];
        if (item.dot < production->length && production->rhs[item.dot] == symbol) {
            item.dot++;
            item_set_add(&result, item);
        }
    }
    if (result.count > 0) {
        closure(grammar, &result);
    }
    return result;
}

static int item_sets_equal(const ItemSet *left, const ItemSet *right)
{
    if (left->count != right->count) {
        return 0;
    }
    for (int index = 0; index < left->count; index++) {
        if (compare_items(&left->items[index], &right->items[index]) != 0) {
            return 0;
        }
    }
    return 1;
}

static int add_state(Automaton *automaton, const Grammar *grammar, ItemSet set)
{
    if (automaton->count >= MAX_STATES) {
        fatal("too many LR states (use a smaller sub-grammar)", "");
    }
    if (automaton->count == automaton->capacity) {
        automaton->capacity = automaton->capacity == 0 ? 16 : automaton->capacity * 2;
        automaton->states = xrealloc(automaton->states, (size_t)automaton->capacity * sizeof *automaton->states);
    }
    set.next = xmalloc((size_t)grammar->symbol_count * sizeof *set.next);
    for (int symbol = 0; symbol < grammar->symbol_count; symbol++) {
        set.next[symbol] = -1;
    }
    automaton->states[automaton->count] = set;
    return automaton->count++;
}

/* The canonical collection: start from CLOSURE({[S' ::= . S]}) (with
 * lookahead $ for LR(1)), and add GOTO(I, X) for every state I and every
 * grammar symbol X until no new state appears. */
static Automaton build_automaton(const Grammar *grammar, int with_lookahead)
{
    Automaton automaton = { NULL, 0, 0, with_lookahead };
    ItemSet start = { NULL, 0, 0, NULL };
    Item first_item = { 0, 0, with_lookahead ? grammar->end_marker : NO_LOOKAHEAD };
    item_set_add(&start, first_item);
    closure(grammar, &start);
    add_state(&automaton, grammar, start);

    for (int state = 0; state < automaton.count; state++) {
        for (int symbol = 0; symbol < grammar->symbol_count; symbol++) {
            ItemSet target;
            int found = -1;
            if (symbol == grammar->augmented_start || symbol == grammar->end_marker) {
                continue;
            }
            target = goto_set(grammar, &automaton.states[state], symbol);
            if (target.count == 0) {
                item_set_free(&target);
                continue;
            }
            for (int other = 0; other < automaton.count; other++) {
                if (item_sets_equal(&automaton.states[other], &target)) {
                    found = other;
                    break;
                }
            }
            if (found >= 0) {
                item_set_free(&target);
            } else {
                found = add_state(&automaton, grammar, target);
            }
            automaton.states[state].next[symbol] = found;
        }
    }
    return automaton;
}

static void free_automaton(Automaton *automaton)
{
    for (int state = 0; state < automaton->count; state++) {
        item_set_free(&automaton->states[state]);
    }
    free(automaton->states);
    automaton->states = NULL;
    automaton->count = 0;
}

/* Two LR(1) states have the same core if they have the same LR(0) items
 * (production and dot), whatever the lookaheads. */
static int same_core(const ItemSet *left, const ItemSet *right)
{
    for (int pass = 0; pass < 2; pass++) {
        const ItemSet *from = pass == 0 ? left : right;
        const ItemSet *to = pass == 0 ? right : left;
        for (int index = 0; index < from->count; index++) {
            int found = 0;
            for (int other = 0; other < to->count && !found; other++) {
                found = from->items[index].production == to->items[other].production
                     && from->items[index].dot == to->items[other].dot;
            }
            if (!found) {
                return 0;
            }
        }
    }
    return 1;
}

/* LALR(1): merge the CLR(1) states that have the same core. The merged
 * state's items are the union of the members' items (lookaheads united),
 * and its GOTO on X is the merged state of any member's GOTO on X.
 * group_of[s] receives the LALR state of CLR state s. */
static Automaton merge_cores(const Grammar *grammar, const Automaton *canonical, int *group_of)
{
    Automaton merged = { NULL, 0, 0, 1 };
    for (int state = 0; state < canonical->count; state++) {
        group_of[state] = -1;
        for (int other = 0; other < state; other++) {
            if (same_core(&canonical->states[state], &canonical->states[other])) {
                group_of[state] = group_of[other];
                break;
            }
        }
        if (group_of[state] < 0) {
            ItemSet empty = { NULL, 0, 0, NULL };
            group_of[state] = add_state(&merged, grammar, empty);
        }
        ItemSet *target = &merged.states[group_of[state]];
        for (int index = 0; index < canonical->states[state].count; index++) {
            item_set_add(target, canonical->states[state].items[index]);
        }
    }
    for (int state = 0; state < merged.count; state++) {
        qsort(merged.states[state].items, (size_t)merged.states[state].count, sizeof(Item), compare_items);
    }
    for (int state = 0; state < canonical->count; state++) {
        for (int symbol = 0; symbol < grammar->symbol_count; symbol++) {
            int next = canonical->states[state].next[symbol];
            if (next >= 0) {
                merged.states[group_of[state]].next[symbol] = group_of[next];
            }
        }
    }
    return merged;
}

/* Prints each state's items, grouping LR(1) items of the same core:
 * "A ::= α . β    lookaheads [a b c]". Then the GOTO transitions. */
static void print_item_sets(const Grammar *grammar, const Automaton *automaton, const char *title)
{
    printf("%s: %d states\n", title, automaton->count);
    for (int state = 0; state < automaton->count; state++) {
        const ItemSet *set = &automaton->states[state];
        printf("  I%d:\n", state);
        for (int index = 0; index < set->count; index++) {
            const Item *item = &set->items[index];
            const Production *production = &grammar->productions[item->production];
            if (index > 0 && set->items[index - 1].production == item->production
                && set->items[index - 1].dot == item->dot) {
                continue; /* same core as the previous item: already printed */
            }
            printf("      %s ::=", grammar->symbols[production->lhs].name);
            for (int position = 0; position <= production->length; position++) {
                if (position == item->dot) {
                    fputs(" .", stdout);
                }
                if (position < production->length) {
                    printf(" %s", grammar->symbols[production->rhs[position]].name);
                }
            }
            if (item->lookahead != NO_LOOKAHEAD) {
                fputs("    lookaheads [", stdout);
                for (int other = index; other < set->count; other++) {
                    if (set->items[other].production != item->production || set->items[other].dot != item->dot) {
                        break;
                    }
                    printf("%s%s", other > index ? " " : "", grammar->symbols[set->items[other].lookahead].display);
                }
                putchar(']');
            }
            putchar('\n');
        }
        for (int symbol = 0; symbol < grammar->symbol_count; symbol++) {
            if (set->next[symbol] >= 0) {
                printf("      goto(I%d, %s) = I%d\n", state, grammar->symbols[symbol].display, set->next[symbol]);
            }
        }
    }
    putchar('\n');
}

/* ======================================================================
 * LR parsing tables (LR(0), SLR(1), CLR(1), LALR(1))
 * ====================================================================== */

typedef enum { TABLE_LR0, TABLE_SLR, TABLE_CLR, TABLE_LALR } TableKind;

typedef struct {
    char kind;   /* 's' shift, 'r' reduce, 'a' accept */
    int target;  /* state for shift, production for reduce */
} Action;

typedef struct {
    Action actions[MAX_CELL_ACTIONS]; /* more than one action = conflict; shifts first */
    int count;
} Cell;

typedef struct {
    Cell *cells;     /* state_count × symbol_count ACTION cells (terminals only used) */
    int state_count;
    int symbol_count;
    int conflicts;
} LrTable;

static Cell *table_cell(const LrTable *table, int state, int symbol)
{
    return &table->cells[(size_t)state * (size_t)table->symbol_count + (size_t)symbol];
}

static void add_action(LrTable *table, int state, int symbol, char kind, int target)
{
    Cell *cell = table_cell(table, state, symbol);
    for (int index = 0; index < cell->count; index++) {
        if (cell->actions[index].kind == kind && cell->actions[index].target == target) {
            return;
        }
    }
    if (cell->count > 0 && cell->count < MAX_CELL_ACTIONS) {
        table->conflicts += (cell->count == 1); /* count each conflicting cell once */
    }
    if (cell->count == MAX_CELL_ACTIONS) {
        return;
    }
    if (kind == 's') { /* keep a shift first, so a parse trace prefers it (as yacc does) */
        memmove(&cell->actions[1], &cell->actions[0], (size_t)cell->count * sizeof cell->actions[0]);
        cell->actions[0].kind = kind;
        cell->actions[0].target = target;
    } else {
        cell->actions[cell->count].kind = kind;
        cell->actions[cell->count].target = target;
    }
    cell->count++;
}

/* Fills ACTION: shift on a terminal after the dot; for a complete item
 * A ::= α . reduce on every terminal (LR(0)), on FOLLOW(A) (SLR(1)) or on
 * the item's lookahead (CLR(1), LALR(1)); accept for S' ::= S . on $.
 * GOTO for non-terminals is read from the automaton's transitions. */
static LrTable build_lr_table(const Grammar *grammar, const Automaton *automaton, TableKind kind)
{
    LrTable table;
    table.state_count = automaton->count;
    table.symbol_count = grammar->symbol_count;
    table.conflicts = 0;
    table.cells = xcalloc((size_t)automaton->count * (size_t)grammar->symbol_count, sizeof(Cell));

    for (int state = 0; state < automaton->count; state++) {
        const ItemSet *set = &automaton->states[state];
        for (int index = 0; index < set->count; index++) {
            const Item *item = &set->items[index];
            const Production *production = &grammar->productions[item->production];
            if (item->dot < production->length) {
                int symbol = production->rhs[item->dot];
                if (is_terminal(grammar, symbol)) {
                    add_action(&table, state, symbol, 's', set->next[symbol]);
                }
                continue;
            }
            if (item->production == 0) {
                add_action(&table, state, grammar->end_marker, 'a', 0);
                continue;
            }
            for (int column = 0; column < grammar->terminal_count; column++) {
                int terminal = grammar->terminals[column];
                int reduce = (kind == TABLE_LR0)
                          || (kind == TABLE_SLR && grammar->follow[production->lhs][terminal])
                          || ((kind == TABLE_CLR || kind == TABLE_LALR) && item->lookahead == terminal);
                if (reduce) {
                    add_action(&table, state, terminal, 'r', item->production);
                }
            }
        }
    }
    return table;
}

static void format_cell(const Cell *cell, char *text, size_t size)
{
    size_t used = 0;
    text[0] = '\0';
    for (int index = 0; index < cell->count && used < size; index++) {
        const Action *action = &cell->actions[index];
        int written;
        if (action->kind == 'a') {
            written = snprintf(text + used, size - used, "%sacc", index ? "/" : "");
        } else {
            written = snprintf(text + used, size - used, "%s%c%d", index ? "/" : "", action->kind, action->target);
        }
        if (written < 0) {
            break;
        }
        used += (size_t)written;
    }
}

/* Prints ACTION (terminals) and GOTO (non-terminals) side by side, then
 * lists each conflict in words. */
static void print_lr_table(const Grammar *grammar, const Automaton *automaton, const LrTable *table,
                           const char *title)
{
    char text[64];
    printf("%s parsing table (sN = shift and go to state N, rN = reduce by production N,\n"
           "acc = accept; GOTO columns give the state after reducing to that non-terminal)\n", title);
    printf("  %-6s|", "state");
    for (int index = 0; index < grammar->terminal_count; index++) {
        printf(" %-7s", grammar->symbols[grammar->terminals[index]].display);
    }
    printf("|");
    for (int index = 0; index < grammar->nonterminal_count; index++) {
        printf(" %-*s", (int)strlen(grammar->symbols[grammar->nonterminals[index]].name),
               grammar->symbols[grammar->nonterminals[index]].name);
    }
    putchar('\n');
    for (int state = 0; state < table->state_count; state++) {
        printf("  %-6d|", state);
        for (int index = 0; index < grammar->terminal_count; index++) {
            format_cell(table_cell(table, state, grammar->terminals[index]), text, sizeof text);
            printf(" %-7s", text);
        }
        printf("|");
        for (int index = 0; index < grammar->nonterminal_count; index++) {
            int symbol = grammar->nonterminals[index];
            int next = automaton->states[state].next[symbol];
            text[0] = '\0';
            if (next >= 0) {
                snprintf(text, sizeof text, "%d", next);
            }
            printf(" %-*s", (int)strlen(grammar->symbols[symbol].name), text);
        }
        putchar('\n');
    }
    for (int state = 0; state < table->state_count; state++) {
        for (int index = 0; index < grammar->terminal_count; index++) {
            const Cell *cell = table_cell(table, state, grammar->terminals[index]);
            if (cell->count < 2) {
                continue;
            }
            printf("  CONFLICT in state %d on '%s':", state, grammar->symbols[grammar->terminals[index]].display);
            for (int action = 0; action < cell->count; action++) {
                const Action *entry = &cell->actions[action];
                if (entry->kind == 's') {
                    printf("%s shift %d", action ? " /" : "", entry->target);
                } else if (entry->kind == 'r') {
                    printf("%s reduce %d (", action ? " /" : "", entry->target);
                    print_production(grammar, entry->target, stdout);
                    putchar(')');
                } else {
                    printf("%s accept", action ? " /" : "");
                }
            }
            putchar('\n');
        }
    }
    printf("  %d conflict%s: the grammar is %s%s\n\n", table->conflicts, table->conflicts == 1 ? "" : "s",
           table->conflicts == 0 ? "" : "NOT ", title);
}

/* ======================================================================
 * Input strings for the parse traces
 * ====================================================================== */

/* Splits the input at spaces and maps each word to a terminal by its
 * display name (IDENT, +, steer, ...), then appends $. Returns the count. */
static int read_input(const Grammar *grammar, const char *input, int *tokens)
{
    int count = 0;
    const char *cursor = input;
    char word[NAME_LENGTH];
    for (;;) {
        size_t length = 0;
        int found = -1;
        while (*cursor == ' ' || *cursor == '\t') {
            cursor++;
        }
        if (*cursor == '\0') {
            break;
        }
        while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t' && length < NAME_LENGTH - 1) {
            word[length++] = *cursor++;
        }
        word[length] = '\0';
        if (*cursor != '\0' && *cursor != ' ' && *cursor != '\t') {
            fatal("input word too long", word);
        }
        for (int index = 0; index < grammar->terminal_count - 1; index++) {
            if (strcmp(grammar->symbols[grammar->terminals[index]].display, word) == 0) {
                found = grammar->terminals[index];
            }
        }
        if (found < 0) {
            fatal("input word is not a terminal of the grammar", word);
        }
        if (count >= MAX_INPUT_TOKENS - 1) {
            fatal("input too long", "");
        }
        tokens[count++] = found;
    }
    tokens[count++] = grammar->end_marker;
    return count;
}

static void format_input(const Grammar *grammar, const int *tokens, int from, int count, char *text, size_t size)
{
    size_t used = 0;
    text[0] = '\0';
    for (int index = from; index < count && used + 1 < size; index++) {
        int written = snprintf(text + used, size - used, "%s%s", index > from ? " " : "",
                               grammar->symbols[tokens[index]].display);
        if (written < 0) {
            break;
        }
        used += (size_t)written;
    }
}

/* ======================================================================
 * Shift-reduce parse trace (LR driver)
 * ====================================================================== */

/* The LR driver: the stack holds states (and the symbols between them).
 * Look up ACTION[top state, next input]: shift pushes the token and the
 * new state; reduce by A ::= β pops |β| symbols and pushes A and
 * GOTO[uncovered state, A]; accept ends. In a conflict cell the first
 * action (a shift, if any) is used and the step says so.
 * Returns 0 if the input is accepted, 1 if not. */
static int shift_reduce_trace(const Grammar *grammar, const Automaton *automaton, const LrTable *table,
                              const char *table_name, const char *input)
{
    int tokens[MAX_INPUT_TOKENS];
    int token_count = read_input(grammar, input, tokens);
    int states[PARSE_STACK_SIZE];
    int symbols[PARSE_STACK_SIZE];
    int depth = 0; /* number of symbols on the stack; states has depth + 1 entries */
    int position = 0;
    int step = 1;
    char stack_text[2048];
    char input_text[2048];

    states[0] = 0;
    printf("Shift-reduce parse of \"%s\" with the %s table\n", input, table_name);
    printf("  %-5s %-60s %-40s %s\n", "step", "stack", "input", "action");
    for (;;) {
        const Cell *cell = table_cell(table, states[depth], tokens[position]);
        size_t used = 0;
        used += (size_t)snprintf(stack_text, sizeof stack_text, "%d", states[0]);
        for (int index = 0; index < depth && used < sizeof stack_text; index++) {
            used += (size_t)snprintf(stack_text + used, sizeof stack_text - used, " %s %d",
                                     grammar->symbols[symbols[index]].display, states[index + 1]);
        }
        format_input(grammar, tokens, position, token_count, input_text, sizeof input_text);
        if (step > MAX_PARSE_STEPS) {
            fatal("too many parse steps (the table loops on this input)", "");
        }
        printf("  %-5d %-60s %-40s ", step++, stack_text, input_text);
        if (cell->count == 0) {
            printf("error: no action for state %d on '%s'\n  input REJECTED\n\n", states[depth],
                   grammar->symbols[tokens[position]].display);
            return 1;
        }
        const Action *action = &cell->actions[0];
        if (action->kind == 's') {
            printf("shift %d%s\n", action->target, cell->count > 1 ? "  (conflict: shift chosen)" : "");
            if (depth + 1 >= PARSE_STACK_SIZE) {
                fatal("parse stack overflow", "");
            }
            symbols[depth] = tokens[position++];
            states[++depth] = action->target;
        } else if (action->kind == 'r') {
            const Production *production = &grammar->productions[action->target];
            int next;
            printf("reduce %d: ", action->target);
            print_production(grammar, action->target, stdout);
            printf("%s\n", cell->count > 1 ? "  (conflict: first action chosen)" : "");
            depth -= production->length;
            next = automaton->states[states[depth]].next[production->lhs];
            if (next < 0) {
                printf("  error: no GOTO\n  input REJECTED\n\n");
                return 1;
            }
            if (depth + 1 >= PARSE_STACK_SIZE) {
                fatal("parse stack overflow", "");
            }
            symbols[depth] = production->lhs;
            states[++depth] = next;
        } else {
            printf("accept\n  input ACCEPTED\n\n");
            return 0;
        }
    }
}

/* ======================================================================
 * Operator-precedence parsing
 * ====================================================================== */

enum { RELATION_LESS = 1, RELATION_EQUAL = 2, RELATION_GREATER = 4 };

typedef struct {
    unsigned char leading[MAX_SYMBOLS][MAX_SYMBOLS];
    unsigned char trailing[MAX_SYMBOLS][MAX_SYMBOLS];
    unsigned char relation[MAX_SYMBOLS][MAX_SYMBOLS]; /* bits RELATION_* */
} Precedence;

/* An operator grammar has no ε-production and no two adjacent
 * non-terminals in any right-hand side. */
static int check_operator_grammar(const Grammar *grammar)
{
    for (int number = 1; number < grammar->production_count; number++) {
        const Production *production = &grammar->productions[number];
        if (production->length == 0) {
            printf("  not an operator grammar: production %d is an ε-production\n", number);
            return 0;
        }
        for (int index = 0; index + 1 < production->length; index++) {
            if (!is_terminal(grammar, production->rhs[index]) && !is_terminal(grammar, production->rhs[index + 1])) {
                printf("  not an operator grammar: production %d has two adjacent non-terminals\n", number);
                return 0;
            }
        }
    }
    return 1;
}

/* LEADING(A): terminals a with A ⇒+ γ a δ, γ empty or one non-terminal.
 * TRAILING(A): terminals a with A ⇒+ δ a γ, γ empty or one non-terminal.
 * Both by fixed-point iteration. */
static void compute_leading_trailing(const Grammar *grammar, Precedence *precedence)
{
    int changed = 1;
    while (changed) {
        changed = 0;
        for (int number = 1; number < grammar->production_count; number++) {
            const Production *production = &grammar->productions[number];
            int lhs = production->lhs;
            int first_symbol = production->rhs[0];
            int last_symbol = production->rhs[production->length - 1];
            for (int side = 0; side < 2; side++) {
                unsigned char (*set)[MAX_SYMBOLS] = side == 0 ? precedence->leading : precedence->trailing;
                int edge = side == 0 ? first_symbol : last_symbol;
                int inner = -1; /* the terminal next to an edge non-terminal */
                if (production->length > 1) {
                    inner = side == 0 ? production->rhs[1] : production->rhs[production->length - 2];
                }
                if (is_terminal(grammar, edge)) {
                    if (!set[lhs][edge]) {
                        set[lhs][edge] = 1;
                        changed = 1;
                    }
                    continue;
                }
                if (inner >= 0 && is_terminal(grammar, inner) && !set[lhs][inner]) {
                    set[lhs][inner] = 1;
                    changed = 1;
                }
                for (int terminal = 0; terminal < grammar->symbol_count; terminal++) {
                    if (set[edge][terminal] && !set[lhs][terminal]) {
                        set[lhs][terminal] = 1;
                        changed = 1;
                    }
                }
            }
        }
    }
}

/* The relations: a =· b if a and b are adjacent in a right side, or only a
 * non-terminal separates them; a <· b for b in LEADING(B) when a is
 * followed by non-terminal B; a ·> b for a in TRAILING(B) when B is
 * followed by b; and $ <· LEADING(S), TRAILING(S) ·> $. */
static void compute_relations(const Grammar *grammar, Precedence *precedence)
{
    for (int number = 1; number < grammar->production_count; number++) {
        const Production *production = &grammar->productions[number];
        for (int index = 0; index + 1 < production->length; index++) {
            int here = production->rhs[index];
            int next = production->rhs[index + 1];
            if (is_terminal(grammar, here) && is_terminal(grammar, next)) {
                precedence->relation[here][next] |= RELATION_EQUAL;
            }
            if (index + 2 < production->length && is_terminal(grammar, here) && !is_terminal(grammar, next)
                && is_terminal(grammar, production->rhs[index + 2])) {
                precedence->relation[here][production->rhs[index + 2]] |= RELATION_EQUAL;
            }
            if (is_terminal(grammar, here) && !is_terminal(grammar, next)) {
                for (int terminal = 0; terminal < grammar->symbol_count; terminal++) {
                    if (precedence->leading[next][terminal]) {
                        precedence->relation[here][terminal] |= RELATION_LESS;
                    }
                }
            }
            if (!is_terminal(grammar, here) && is_terminal(grammar, next)) {
                for (int terminal = 0; terminal < grammar->symbol_count; terminal++) {
                    if (precedence->trailing[here][terminal]) {
                        precedence->relation[terminal][next] |= RELATION_GREATER;
                    }
                }
            }
        }
    }
    for (int terminal = 0; terminal < grammar->symbol_count; terminal++) {
        if (precedence->leading[grammar->start][terminal]) {
            precedence->relation[grammar->end_marker][terminal] |= RELATION_LESS;
        }
        if (precedence->trailing[grammar->start][terminal]) {
            precedence->relation[terminal][grammar->end_marker] |= RELATION_GREATER;
        }
    }
}

static const char *relation_text(unsigned char relation)
{
    switch (relation) {
    case 0: return "";
    case RELATION_LESS: return "<.";
    case RELATION_EQUAL: return "=.";
    case RELATION_GREATER: return ".>";
    default: return "CONFLICT";
    }
}

/* Builds and prints LEADING, TRAILING and the relation table. Returns 0 if
 * the grammar is not an operator grammar (precedence is then unusable). */
static int print_operator_precedence(const Grammar *grammar, Precedence *precedence)
{
    int conflicts = 0;
    printf("Operator-precedence relations (<. yields precedence, =. same handle, .> takes precedence)\n");
    if (!check_operator_grammar(grammar)) {
        putchar('\n');
        return 0;
    }
    compute_leading_trailing(grammar, precedence);
    compute_relations(grammar, precedence);
    for (int index = 0; index < grammar->nonterminal_count; index++) {
        int symbol = grammar->nonterminals[index];
        printf("  LEADING(%s) = ", grammar->symbols[symbol].name);
        print_terminal_set(grammar, precedence->leading[symbol], 0);
        printf("   TRAILING(%s) = ", grammar->symbols[symbol].name);
        print_terminal_set(grammar, precedence->trailing[symbol], 0);
        putchar('\n');
    }
    printf("  %-8s", "");
    for (int column = 0; column < grammar->terminal_count; column++) {
        printf("%-9s", grammar->symbols[grammar->terminals[column]].display);
    }
    putchar('\n');
    for (int row = 0; row < grammar->terminal_count; row++) {
        int left = grammar->terminals[row];
        printf("  %-8s", grammar->symbols[left].display);
        for (int column = 0; column < grammar->terminal_count; column++) {
            unsigned char relation = precedence->relation[left][grammar->terminals[column]];
            if (relation != 0 && relation != RELATION_LESS && relation != RELATION_EQUAL
                && relation != RELATION_GREATER) {
                conflicts++;
            }
            printf("%-9s", relation_text(relation));
        }
        putchar('\n');
    }
    printf("  %d conflict%s\n\n", conflicts, conflicts == 1 ? "" : "s");
    return 1;
}

/* Operator-precedence parsing: compare the topmost terminal a on the stack
 * with the next input b. a <. b or a =. b: shift b. a .> b: reduce — pop
 * until the terminal on top is <. the terminal popped last, take a
 * non-terminal just below the handle too, and push one non-terminal N
 * (a skeletal parse: which production applied is not recorded).
 * Returns 0 if accepted, 1 if not. */
static int operator_precedence_trace(const Grammar *grammar, const Precedence *precedence, const char *input)
{
    enum { NONTERMINAL_MARK = -2 };
    int tokens[MAX_INPUT_TOKENS];
    int token_count = read_input(grammar, input, tokens);
    int stack[MAX_INPUT_TOKENS + 2];
    int depth = 1;
    int position = 0;
    int step = 1;
    char stack_text[1024];
    char input_text[1024];

    stack[0] = grammar->end_marker;
    printf("Operator-precedence parse of \"%s\"\n", input);
    printf("  %-5s %-30s %-40s %-9s %s\n", "step", "stack", "input", "relation", "action");
    for (;;) {
        int top_terminal_index = depth - 1;
        int top;
        int next = tokens[position];
        unsigned char relation;
        size_t used = 0;

        while (stack[top_terminal_index] == NONTERMINAL_MARK) {
            top_terminal_index--;
        }
        top = stack[top_terminal_index];
        relation = precedence->relation[top][next];
        stack_text[0] = '\0';
        for (int index = 0; index < depth && used < sizeof stack_text; index++) {
            used += (size_t)snprintf(stack_text + used, sizeof stack_text - used, "%s%s", index ? " " : "",
                                     stack[index] == NONTERMINAL_MARK ? "N" : grammar->symbols[stack[index]].display);
        }
        format_input(grammar, tokens, position, token_count, input_text, sizeof input_text);
        printf("  %-5d %-30s %-40s ", step++, stack_text, input_text);

        if (top == grammar->end_marker && next == grammar->end_marker) {
            printf("%-9s accept\n  input ACCEPTED\n\n", "");
            return 0;
        }
        if (relation == RELATION_LESS || relation == RELATION_EQUAL) {
            printf("%-9s shift\n", relation_text(relation));
            if (depth >= MAX_INPUT_TOKENS + 1) {
                fatal("parse stack overflow", "");
            }
            stack[depth++] = next;
            position++;
        } else if (relation == RELATION_GREATER) {
            char handle[256] = "";
            size_t handle_used = 0;
            int popped_terminal;
            int start = top_terminal_index;
            /* find the left end of the handle */
            for (;;) {
                int below = start - 1;
                popped_terminal = stack[start];
                while (below >= 0 && stack[below] == NONTERMINAL_MARK) {
                    below--;
                }
                if (below < 0 || (precedence->relation[stack[below]][popped_terminal] & RELATION_LESS)) {
                    break;
                }
                start = below;
            }
            if (start > 0 && stack[start - 1] == NONTERMINAL_MARK) {
                start--; /* the non-terminal left of the handle's first terminal */
            }
            for (int index = start; index < depth; index++) {
                int written = snprintf(handle + handle_used, sizeof handle - handle_used, "%s%s",
                                       index > start ? " " : "",
                                       stack[index] == NONTERMINAL_MARK ? "N" : grammar->symbols[stack[index]].display);
                if (written < 0 || (size_t)written >= sizeof handle - handle_used) {
                    break;
                }
                handle_used += (size_t)written;
            }
            printf("%-9s reduce handle '%s' to N\n", relation_text(relation), handle);
            depth = start;
            stack[depth++] = NONTERMINAL_MARK;
        } else {
            printf("%-9s error: no relation between '%s' and '%s'\n  input REJECTED\n\n",
                   relation == 0 ? "none" : "CONFLICT", grammar->symbols[top].display, grammar->symbols[next].display);
            return 1;
        }
    }
}

/* ======================================================================
 * Command line
 * ====================================================================== */

static void print_usage(FILE *out)
{
    fprintf(out,
            "usage: grammar_lab <grammar-file> [--section NAME] <command>...\n"
            "commands (any number, printed in this order):\n"
            "  --first-follow        FIRST and FOLLOW sets\n"
            "  --ll1                 LL(1) parsing table, conflicts flagged\n"
            "  --lr0                 LR(0) item sets, transitions and table\n"
            "  --slr                 SLR(1) table\n"
            "  --clr                 CLR(1) item sets and table\n"
            "  --lalr                LALR(1) table (CLR(1) states merged by core)\n"
            "  --parse \"input\"       shift-reduce parse trace; table chosen with\n"
            "  --with lr0|slr|clr|lalr   (default lalr)\n"
            "  --opp                 operator-precedence relation table\n"
            "  --opp-parse \"input\"   operator-precedence parse trace\n"
            "  --all                 every table (no parse traces)\n"
            "Input words are terminal names as shown in the tables, e.g. \"IDENT + IDENT\".\n");
}

int main(int argc, char **argv)
{
    const char *path = NULL;
    const char *section = NULL;
    const char *parse_input = NULL;
    const char *opp_input = NULL;
    const char *with = "lalr";
    int want_first_follow = 0, want_ll1 = 0, want_lr0 = 0, want_slr = 0, want_clr = 0, want_lalr = 0;
    int want_opp = 0;
    int exit_code = 0;
    Grammar *grammar;
    char *text;

    for (int index = 1; index < argc; index++) {
        const char *arg = argv[index];
        int needs_value = strcmp(arg, "--section") == 0 || strcmp(arg, "--parse") == 0
                       || strcmp(arg, "--opp-parse") == 0 || strcmp(arg, "--with") == 0;
        if (needs_value && index + 1 >= argc) {
            fprintf(stderr, "grammar_lab: error: %s needs a value\n", arg);
            return 2;
        }
        if (strcmp(arg, "--help") == 0) {
            print_usage(stdout);
            return 0;
        } else if (strcmp(arg, "--section") == 0) {
            section = argv[++index];
        } else if (strcmp(arg, "--parse") == 0) {
            parse_input = argv[++index];
        } else if (strcmp(arg, "--opp-parse") == 0) {
            opp_input = argv[++index];
        } else if (strcmp(arg, "--with") == 0) {
            with = argv[++index];
        } else if (strcmp(arg, "--first-follow") == 0) {
            want_first_follow = 1;
        } else if (strcmp(arg, "--ll1") == 0) {
            want_ll1 = 1;
        } else if (strcmp(arg, "--lr0") == 0) {
            want_lr0 = 1;
        } else if (strcmp(arg, "--slr") == 0) {
            want_slr = 1;
        } else if (strcmp(arg, "--clr") == 0) {
            want_clr = 1;
        } else if (strcmp(arg, "--lalr") == 0) {
            want_lalr = 1;
        } else if (strcmp(arg, "--opp") == 0) {
            want_opp = 1;
        } else if (strcmp(arg, "--all") == 0) {
            want_first_follow = want_ll1 = want_lr0 = want_slr = want_clr = want_lalr = want_opp = 1;
        } else if (arg[0] == '-') {
            fprintf(stderr, "grammar_lab: error: unknown option '%s'\n", arg);
            print_usage(stderr);
            return 2;
        } else if (path == NULL) {
            path = arg;
        } else {
            fprintf(stderr, "grammar_lab: error: only one grammar file is allowed\n");
            return 2;
        }
    }
    if (path == NULL) {
        print_usage(stderr);
        return 2;
    }
    if (strcmp(with, "lr0") != 0 && strcmp(with, "slr") != 0 && strcmp(with, "clr") != 0
        && strcmp(with, "lalr") != 0) {
        fprintf(stderr, "grammar_lab: error: --with must be lr0, slr, clr or lalr\n");
        return 2;
    }

    grammar = xcalloc(1, sizeof *grammar);
    text = read_grammar_text(path, section);
    parse_grammar(grammar, text);
    free(text);
    compute_first(grammar);
    compute_follow(grammar);

    printf("Grammar: %s%s%s — %d non-terminals, %d terminals (+ $), start symbol %s\n\n", path,
           section ? " section " : "", section ? section : "", grammar->nonterminal_count,
           grammar->terminal_count - 1, grammar->symbols[grammar->start].name);
    print_productions(grammar);

    if (want_first_follow) {
        print_first_follow(grammar);
    }
    if (want_ll1) {
        print_ll1_table(grammar);
    }
    if (want_lr0 || want_slr || (parse_input && (!strcmp(with, "lr0") || !strcmp(with, "slr")))) {
        Automaton lr0 = build_automaton(grammar, 0);
        if (want_lr0) {
            LrTable table = build_lr_table(grammar, &lr0, TABLE_LR0);
            print_item_sets(grammar, &lr0, "LR(0) item sets (canonical collection)");
            print_lr_table(grammar, &lr0, &table, "LR(0)");
            free(table.cells);
        }
        if (want_slr) {
            LrTable table = build_lr_table(grammar, &lr0, TABLE_SLR);
            print_lr_table(grammar, &lr0, &table, "SLR(1)");
            free(table.cells);
        }
        if (parse_input && (!strcmp(with, "lr0") || !strcmp(with, "slr"))) {
            TableKind kind = !strcmp(with, "lr0") ? TABLE_LR0 : TABLE_SLR;
            LrTable table = build_lr_table(grammar, &lr0, kind);
            exit_code |= shift_reduce_trace(grammar, &lr0, &table, kind == TABLE_LR0 ? "LR(0)" : "SLR(1)", parse_input);
            free(table.cells);
        }
        free_automaton(&lr0);
    }
    if (want_clr || want_lalr || (parse_input && (!strcmp(with, "clr") || !strcmp(with, "lalr")))) {
        Automaton canonical = build_automaton(grammar, 1);
        int *group_of = xmalloc((size_t)canonical.count * sizeof *group_of);
        Automaton lalr = merge_cores(grammar, &canonical, group_of);
        if (want_clr) {
            LrTable table = build_lr_table(grammar, &canonical, TABLE_CLR);
            print_item_sets(grammar, &canonical, "CLR(1) item sets (canonical LR(1) collection)");
            print_lr_table(grammar, &canonical, &table, "CLR(1)");
            free(table.cells);
        }
        if (want_lalr) {
            LrTable table = build_lr_table(grammar, &lalr, TABLE_LALR);
            printf("LALR(1): the %d CLR(1) states merge into %d states with distinct cores:\n", canonical.count, lalr.count);
            for (int state = 0; state < lalr.count; state++) {
                int listed = 0;
                printf("  L%d = ", state);
                for (int member = 0; member < canonical.count; member++) {
                    if (group_of[member] == state) {
                        printf("%sI%d", listed ? " + " : "", member);
                        listed = 1;
                    }
                }
                putchar('\n');
            }
            putchar('\n');
            print_lr_table(grammar, &lalr, &table, "LALR(1)");
            free(table.cells);
        }
        if (parse_input && (!strcmp(with, "clr") || !strcmp(with, "lalr"))) {
            int use_clr = !strcmp(with, "clr");
            const Automaton *automaton = use_clr ? &canonical : &lalr;
            LrTable table = build_lr_table(grammar, automaton, use_clr ? TABLE_CLR : TABLE_LALR);
            exit_code |= shift_reduce_trace(grammar, automaton, &table, use_clr ? "CLR(1)" : "LALR(1)", parse_input);
            free(table.cells);
        }
        free(group_of);
        free_automaton(&lalr);
        free_automaton(&canonical);
    }
    if (want_opp || opp_input != NULL) {
        Precedence *precedence = xcalloc(1, sizeof *precedence);
        int usable;
        if (want_opp) {
            usable = print_operator_precedence(grammar, precedence);
        } else {
            usable = check_operator_grammar(grammar);
            if (usable) {
                compute_leading_trailing(grammar, precedence);
                compute_relations(grammar, precedence);
            }
        }
        if (opp_input != NULL) {
            if (usable) {
                exit_code |= operator_precedence_trace(grammar, precedence, opp_input);
            } else {
                fflush(stdout);
                fprintf(stderr, "grammar_lab: error: --opp-parse needs an operator grammar\n");
                exit_code = 2;
            }
        }
        free(precedence);
    }
    free(grammar);
    return exit_code;
}
