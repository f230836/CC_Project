/*
 * optimizer.c — Phase 6: machine-independent optimization of the TAC (see
 * optimizer.h and docs/phase6_optimization.md).
 *
 * A "location" is something a TAC instruction can read or write as one
 * scalar value: a temporary, or a scalar variable (global, local or
 * parameter). Array elements are never tracked: every array access stays.
 *
 * Correctness rules kept by every pass:
 *   - an instruction that can stop the program with a runtime error
 *     (division, f2i, i2c, array access, read) is never removed or moved
 *     unless its operands are constants that make the error impossible;
 *   - a call may read and change every global variable;
 *   - stores to global variables are never removed (another function may
 *     read them).
 */
#include "optimizer.h"

#include "cfg.h"
#include "util.h"

#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ROUNDS 50          /* safety net: passes repeat until nothing changes */
#define MAX_FLOW_BITS 16000000 /* data-flow tables larger than this are not built */

static const char *const PASS_NAMES[PASS_COUNT] = {
    "fold", "constprop", "copyprop", "cse", "dce", "licm", "jumps"
};
static const char *const PASS_TITLES[PASS_COUNT] = {
    "constant folding", "constant propagation", "copy propagation", "common subexpressions (DAG)",
    "dead-code elimination", "loop-invariant code motion", "jump optimization"
};

const char *opt_pass_name(OptPass pass)
{
    return PASS_NAMES[pass];
}

const char *opt_pass_title(OptPass pass)
{
    return PASS_TITLES[pass];
}

void opt_default_options(OptOptions *options)
{
    for (int pass = 0; pass < PASS_COUNT; pass++) {
        options->enabled[pass] = 1;
    }
}

int opt_parse_passes(const char *list, OptOptions *options)
{
    OptOptions parsed;
    const char *start = list;
    if (strcmp(list, "all") == 0) {
        opt_default_options(options);
        return 1;
    }
    memset(&parsed, 0, sizeof parsed);
    if (strcmp(list, "none") == 0) {
        *options = parsed;
        return 1;
    }
    if (*start == '\0') {
        return 0; /* "--passes=" with no list */
    }
    while (*start != '\0') {
        const char *end = strchr(start, ',');
        size_t length = end != NULL ? (size_t)(end - start) : strlen(start);
        int found = 0;
        for (int pass = 0; pass < PASS_COUNT; pass++) {
            if (strlen(PASS_NAMES[pass]) == length && strncmp(start, PASS_NAMES[pass], length) == 0) {
                parsed.enabled[pass] = 1;
                found = 1;
            }
        }
        if (!found) {
            return 0;
        }
        if (end == NULL) {
            break;
        }
        start = end + 1;
        if (*start == '\0') {
            return 0; /* trailing comma */
        }
    }
    *options = parsed;
    return 1;
}

/* ---- context and logging ----------------------------------------------------- */

typedef struct {
    TacProgram *program;
    TacFunction *function;
    int function_index;
    OptLog *log;
    OptPass pass;
    int changes; /* changes made by the current pass */
} Opt;

/* Records one change of the current pass. */
static void log_change(Opt *opt, const char *format, ...)
{
    char text[700];
    va_list args;
    opt->changes++;
    if (opt->log == NULL) {
        return;
    }
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    if (opt->log->count == opt->log->capacity) {
        opt->log->capacity = opt->log->capacity == 0 ? 64 : opt->log->capacity * 2;
        opt->log->entries = xrealloc(opt->log->entries, sizeof *opt->log->entries * (size_t)opt->log->capacity);
    }
    opt->log->entries[opt->log->count].pass = opt->pass;
    opt->log->entries[opt->log->count].function = opt->function_index;
    opt->log->entries[opt->log->count].text = xstrdup(text);
    opt->log->count++;
    opt->log->changes[opt->pass]++;
}

static void instr_text(const Opt *opt, const TacInstr *instr, char *text, size_t size)
{
    tac_format(opt->program, opt->function, instr, text, size);
}

static void operand_text(const Opt *opt, const Operand *operand, char *text, size_t size)
{
    tac_format_operand(opt->program, opt->function, operand, text, size);
}

static Operand none_operand(void)
{
    Operand operand;
    memset(&operand, 0, sizeof operand);
    return operand;
}

/* Turns an instruction into "result = value" (a copy). */
static void make_copy(TacInstr *instr, Operand value)
{
    instr->op = TAC_COPY;
    instr->arg1 = value;
    instr->arg2 = none_operand();
}

static void make_nop(TacInstr *instr)
{
    instr->op = TAC_NOP;
    instr->result = none_operand();
    instr->arg1 = none_operand();
    instr->arg2 = none_operand();
}

/* ---- bit sets (for the data-flow analyses) ----------------------------------- */

typedef uint64_t Word;

static int words_for(int bits)
{
    return (bits + 63) / 64;
}

static int bit_test(const Word *set, int bit)
{
    return (int)((set[bit >> 6] >> (bit & 63)) & 1u);
}

static void bit_set(Word *set, int bit)
{
    set[bit >> 6] |= (Word)1 << (bit & 63);
}

static void bit_clear(Word *set, int bit)
{
    set[bit >> 6] &= ~((Word)1 << (bit & 63));
}

/* ---- locations --------------------------------------------------------------- */

typedef struct {
    int temp_count;
    Symbol **symbols;  /* scalar variables used in the function */
    int symbol_count;
    int *table;        /* open-addressing hash: symbol index or -1 */
    int table_size;    /* power of two */
} Locations;

static size_t pointer_hash(const void *pointer, int table_size)
{
    uintptr_t value = (uintptr_t)pointer;
    value ^= value >> 15;
    value *= (uintptr_t)2654435761u;
    value ^= value >> 13;
    return (size_t)value & (size_t)(table_size - 1);
}

static int find_symbol(const Locations *locations, const Symbol *symbol)
{
    size_t slot = pointer_hash(symbol, locations->table_size);
    while (locations->table[slot] >= 0) {
        if (locations->symbols[locations->table[slot]] == symbol) {
            return locations->table[slot];
        }
        slot = (slot + 1) & (size_t)(locations->table_size - 1);
    }
    return -1;
}

/* Adds a variable to the location hash table (open addressing). */
static void insert_symbol(Locations *locations, Symbol *symbol)
{
    size_t slot;
    if (find_symbol(locations, symbol) >= 0) {
        return;
    }
    if ((locations->symbol_count + 1) * 2 > locations->table_size) {
        int new_size = locations->table_size * 2;
        locations->table = xrealloc(locations->table, sizeof(int) * (size_t)new_size);
        locations->table_size = new_size;
        for (int index = 0; index < new_size; index++) {
            locations->table[index] = -1;
        }
        for (int index = 0; index < locations->symbol_count; index++) {
            slot = pointer_hash(locations->symbols[index], new_size);
            while (locations->table[slot] >= 0) {
                slot = (slot + 1) & (size_t)(new_size - 1);
            }
            locations->table[slot] = index;
        }
    }
    locations->symbols = xrealloc(locations->symbols, sizeof *locations->symbols * (size_t)(locations->symbol_count + 1));
    locations->symbols[locations->symbol_count] = symbol;
    slot = pointer_hash(symbol, locations->table_size);
    while (locations->table[slot] >= 0) {
        slot = (slot + 1) & (size_t)(locations->table_size - 1);
    }
    locations->table[slot] = locations->symbol_count++;
}

/* Numbers every temporary and scalar variable of the function as a
 * "location", so data-flow facts can be stored as bit sets. */
static void locations_build(Locations *locations, const TacFunction *function)
{
    memset(locations, 0, sizeof *locations);
    locations->temp_count = function->temp_count;
    locations->table_size = 64;
    locations->table = xmalloc(sizeof(int) * 64);
    for (int index = 0; index < 64; index++) {
        locations->table[index] = -1;
    }
    for (int index = 0; index < function->count; index++) {
        const TacInstr *instr = &function->code[index];
        const Operand *operands[3] = { &instr->result, &instr->arg1, &instr->arg2 };
        for (int which = 0; which < 3; which++) {
            if (operands[which]->kind == OPD_VAR && !operands[which]->is_array) {
                insert_symbol(locations, operands[which]->symbol);
            }
        }
    }
}

static void locations_free(Locations *locations)
{
    free(locations->symbols);
    free(locations->table);
}

static int location_count(const Locations *locations)
{
    return locations->temp_count + locations->symbol_count;
}

/* The location of an operand, or -1 (constant, label, array, nothing). */
static int location_of(const Locations *locations, const Operand *operand)
{
    if (operand->kind == OPD_TEMP && operand->number >= 1 && operand->number <= locations->temp_count) {
        return operand->number - 1;
    }
    if (operand->kind == OPD_VAR && !operand->is_array) {
        int index = find_symbol(locations, operand->symbol);
        return index >= 0 ? locations->temp_count + index : -1;
    }
    return -1;
}

static int is_global_location(const Locations *locations, int location)
{
    return location >= locations->temp_count
           && locations->symbols[location - locations->temp_count]->kind == SYM_GLOBAL;
}

/* The location an instruction writes, or -1. */
static int defined_location(const Locations *locations, const TacInstr *instr)
{
    return tac_defines_result(instr) ? location_of(locations, &instr->result) : -1;
}

/* ---- evaluation of constant operations (fold) --------------------------------- */

/* rpm arithmetic with the VM's semantics (LANGUAGE_SPEC.md §4.3). Returns 0
 * for a division by zero, which must stay a runtime error. */
static int fold_rpm(TacOp op, int32_t left, int32_t right, int32_t *result)
{
    uint32_t unsigned_left = (uint32_t)left;
    uint32_t unsigned_right = (uint32_t)right;
    switch (op) {
    case TAC_ADD: *result = (int32_t)(unsigned_left + unsigned_right); return 1;
    case TAC_SUB: *result = (int32_t)(unsigned_left - unsigned_right); return 1;
    case TAC_MUL: *result = (int32_t)(unsigned_left * unsigned_right); return 1;
    case TAC_DIV:
    case TAC_MOD:
        if (right == 0) {
            return 0;
        }
        if (left == INT32_MIN && right == -1) {
            *result = op == TAC_DIV ? INT32_MIN : 0;
            return 1;
        }
        *result = op == TAC_DIV ? left / right : left % right;
        return 1;
    default:
        return 0;
    }
}

/* Compares two constants of the same type: returns 1 and sets *result. */
static int compare_constants(const TacProgram *program, TacOp relop, const Operand *left, const Operand *right,
                             int *result)
{
    int compare = 0; /* <0, 0, >0 for ordered types */
    if (left->type != right->type) {
        return 0;
    }
    switch (left->type) {
    case TYPE_RPM:
        compare = (left->value.int_value > right->value.int_value) - (left->value.int_value < right->value.int_value);
        break;
    case TYPE_CAR:
        compare = (left->value.char_value > right->value.char_value) - (left->value.char_value < right->value.char_value);
        break;
    case TYPE_FUEL: {
        double a = left->value.float_value;
        double b = right->value.float_value;
        switch (relop) { /* IEEE: every comparison with NaN is false, except != */
        case TAC_LT: *result = a < b; break;
        case TAC_LE: *result = a <= b; break;
        case TAC_GT: *result = a > b; break;
        case TAC_GE: *result = a >= b; break;
        case TAC_EQ: *result = a == b; break;
        default: *result = a != b; break;
        }
        return 1;
    }
    case TYPE_IGNITION:
        compare = (left->value.bool_value != 0) - (right->value.bool_value != 0);
        break;
    case TYPE_CONVOY: {
        size_t left_length = program->string_lengths[left->string_index];
        size_t right_length = program->string_lengths[right->string_index];
        int equal = left_length == right_length
                    && memcmp(program->strings[left->string_index], program->strings[right->string_index],
                              left_length) == 0;
        if (relop != TAC_EQ && relop != TAC_NE) {
            return 0;
        }
        *result = relop == TAC_EQ ? equal : !equal;
        return 1;
    }
    default:
        return 0;
    }
    switch (relop) {
    case TAC_LT: *result = compare < 0; break;
    case TAC_LE: *result = compare <= 0; break;
    case TAC_GT: *result = compare > 0; break;
    case TAC_GE: *result = compare >= 0; break;
    case TAC_EQ: *result = compare == 0; break;
    default: *result = compare != 0; break;
    }
    return 1;
}

/* The constant value of a value-producing instruction whose operands are
 * all constants. Returns 0 if it cannot (or must not) be computed now. */
static int evaluate(TacProgram *program, const TacInstr *instr, Operand *value)
{
    const Operand *left = &instr->arg1;
    const Operand *right = &instr->arg2;
    switch (instr->op) {
    case TAC_ADD: case TAC_SUB: case TAC_MUL: case TAC_DIV: case TAC_MOD:
        if (left->kind != OPD_CONST || right->kind != OPD_CONST || left->type != right->type) {
            return 0;
        }
        if (left->type == TYPE_RPM) {
            int32_t result;
            if (!fold_rpm(instr->op, left->value.int_value, right->value.int_value, &result)) {
                return 0;
            }
            *value = tac_const_int(result);
            return 1;
        }
        if (left->type == TYPE_FUEL) {
            double a = left->value.float_value;
            double b = right->value.float_value;
            double result;
            switch (instr->op) {
            case TAC_ADD: result = a + b; break;
            case TAC_SUB: result = a - b; break;
            case TAC_MUL: result = a * b; break;
            case TAC_DIV:
                if (b == 0.0) {
                    return 0; /* runtime error */
                }
                result = a / b;
                break;
            default:
                return 0;
            }
            *value = tac_const_float(result);
            return 1;
        }
        return 0;
    case TAC_CONCAT: {
        size_t left_length;
        size_t right_length;
        char *joined;
        if (left->kind != OPD_CONST || right->kind != OPD_CONST) {
            return 0;
        }
        left_length = program->string_lengths[left->string_index];
        right_length = program->string_lengths[right->string_index];
        joined = xmalloc(left_length + right_length + 1);
        memcpy(joined, program->strings[left->string_index], left_length);
        memcpy(joined + left_length, program->strings[right->string_index], right_length);
        joined[left_length + right_length] = '\0';
        *value = tac_const_string(program, joined, left_length + right_length);
        free(joined);
        return 1;
    }
    case TAC_LT: case TAC_LE: case TAC_GT: case TAC_GE: case TAC_EQ: case TAC_NE: {
        int result;
        if (left->kind != OPD_CONST || right->kind != OPD_CONST
            || !compare_constants(program, instr->op, left, right, &result)) {
            return 0;
        }
        *value = tac_const_bool(result);
        return 1;
    }
    case TAC_NEG:
        if (left->kind != OPD_CONST) {
            return 0;
        }
        if (left->type == TYPE_RPM) {
            *value = tac_const_int((int32_t)(0u - (uint32_t)left->value.int_value));
        } else {
            *value = tac_const_float(-left->value.float_value);
        }
        return 1;
    case TAC_NOT:
        if (left->kind != OPD_CONST) {
            return 0;
        }
        *value = tac_const_bool(!left->value.bool_value);
        return 1;
    case TAC_I2F:
        if (left->kind != OPD_CONST) {
            return 0;
        }
        *value = tac_const_float((double)left->value.int_value);
        return 1;
    case TAC_F2I: {
        double truncated;
        if (left->kind != OPD_CONST) {
            return 0;
        }
        truncated = trunc(left->value.float_value);
        if (!isfinite(truncated) || truncated < -2147483648.0 || truncated > 2147483647.0) {
            return 0; /* runtime error */
        }
        *value = tac_const_int((int32_t)truncated);
        return 1;
    }
    case TAC_C2I:
        if (left->kind != OPD_CONST) {
            return 0;
        }
        *value = tac_const_int(left->value.char_value);
        return 1;
    case TAC_I2C:
        if (left->kind != OPD_CONST || left->value.int_value < 0 || left->value.int_value > 255) {
            return 0; /* runtime error */
        }
        value->kind = OPD_CONST;
        value->type = TYPE_CAR;
        value->is_array = 0;
        value->number = 0;
        value->symbol = NULL;
        value->string_index = 0;
        value->value.char_value = (unsigned char)left->value.int_value;
        return 1;
    default:
        return 0;
    }
}

static int is_int_const(const Operand *operand, int32_t value)
{
    return operand->kind == OPD_CONST && operand->type == TYPE_RPM && operand->value.int_value == value;
}

static int is_float_one(const Operand *operand)
{
    return operand->kind == OPD_CONST && operand->type == TYPE_FUEL && operand->value.float_value == 1.0;
}

static int is_empty_string(const TacProgram *program, const Operand *operand)
{
    return operand->kind == OPD_CONST && operand->type == TYPE_CONVOY
           && program->string_lengths[operand->string_index] == 0;
}

/* Algebraic identities: x+0, 0+x, x-0, x*1, 1*x, x/1 -> x; x*0, 0*x -> 0
 * (rpm only: for fuel, x+0.0 is not x when x is -0.0); x*1.0, x/1.0
 * -> x; s concat "" -> s. Returns 1 and sets *value if one applies. */
static int simplify(const TacProgram *program, const TacInstr *instr, Operand *value)
{
    const Operand *left = &instr->arg1;
    const Operand *right = &instr->arg2;
    switch (instr->op) {
    case TAC_ADD:
        if (left->type != TYPE_RPM) {
            return 0;
        }
        if (is_int_const(right, 0)) { *value = *left; return 1; }
        if (is_int_const(left, 0)) { *value = *right; return 1; }
        return 0;
    case TAC_SUB:
        if (left->type == TYPE_RPM && is_int_const(right, 0)) { *value = *left; return 1; }
        return 0;
    case TAC_MUL:
        if (left->type == TYPE_RPM) {
            if (is_int_const(right, 1)) { *value = *left; return 1; }
            if (is_int_const(left, 1)) { *value = *right; return 1; }
            if (is_int_const(right, 0) || is_int_const(left, 0)) { *value = tac_const_int(0); return 1; }
            return 0;
        }
        if (is_float_one(right)) { *value = *left; return 1; }
        if (is_float_one(left)) { *value = *right; return 1; }
        return 0;
    case TAC_DIV:
        if (is_int_const(right, 1) || is_float_one(right)) { *value = *left; return 1; }
        return 0;
    case TAC_CONCAT:
        if (is_empty_string(program, right)) { *value = *left; return 1; }
        if (is_empty_string(program, left)) { *value = *right; return 1; }
        return 0;
    default:
        return 0;
    }
}

/* PASS fold: constant folding and algebraic simplification, one
 * instruction at a time; constant conditional jumps become goto or vanish. */
static void pass_fold(Opt *opt)
{
    TacFunction *function = opt->function;
    for (int index = 0; index < function->count; index++) {
        TacInstr *instr = &function->code[index];
        char before[400];
        char after[400];
        Operand value;
        instr_text(opt, instr, before, sizeof before);
        if (instr->op >= TAC_IF_LT && instr->op <= TAC_IF_NE) {
            int result;
            TacOp relop = (TacOp)(TAC_LT + (instr->op - TAC_IF_LT));
            if (instr->arg1.kind == OPD_CONST && instr->arg2.kind == OPD_CONST
                && compare_constants(opt->program, relop, &instr->arg1, &instr->arg2, &result)) {
                if (result) {
                    instr->op = TAC_GOTO;
                    instr->arg1 = none_operand();
                    instr->arg2 = none_operand();
                    instr_text(opt, instr, after, sizeof after);
                    log_change(opt, "line %d: %s  =>  %s (condition always on)", instr->line, before, after);
                } else {
                    make_nop(instr);
                    log_change(opt, "line %d: %s  =>  removed (condition always off)", instr->line, before);
                }
            }
            continue;
        }
        if ((instr->op == TAC_IF_TRUE || instr->op == TAC_IF_FALSE) && instr->arg1.kind == OPD_CONST) {
            int jumps = instr->op == TAC_IF_TRUE ? instr->arg1.value.bool_value != 0 : instr->arg1.value.bool_value == 0;
            if (jumps) {
                const char *always = instr->arg1.value.bool_value != 0 ? "on" : "off";
                instr->op = TAC_GOTO;
                instr->arg1 = none_operand();
                instr_text(opt, instr, after, sizeof after);
                log_change(opt, "line %d: %s  =>  %s (condition always %s)", instr->line, before, after, always);
            } else {
                make_nop(instr);
                log_change(opt, "line %d: %s  =>  removed (never jumps)", instr->line, before);
            }
            continue;
        }
        if (instr->op == TAC_COPY || !tac_defines_result(instr)) {
            continue;
        }
        if (evaluate(opt->program, instr, &value)) {
            make_copy(instr, value);
            instr_text(opt, instr, after, sizeof after);
            log_change(opt, "line %d: %s  =>  %s", instr->line, before, after);
        } else if (simplify(opt->program, instr, &value)) {
            make_copy(instr, value);
            instr_text(opt, instr, after, sizeof after);
            log_change(opt, "line %d: %s  =>  %s (algebraic identity)", instr->line, before, after);
        }
    }
}

/* ---- PASS constprop: global constant propagation by reaching definitions ---- */

typedef struct {
    int location;
    int is_constant; /* a copy "location = constant" */
    Operand value;
} Definition;

/* PASS constprop: global constant propagation. Reaching definitions over
 * the CFG (in = union of predecessors' out, out = gen + (in - kill)); a use
 * whose reaching definitions all assign the same constant becomes it. */
static void pass_constprop(Opt *opt)
{
    TacFunction *function = opt->function;
    Locations locations;
    Cfg *cfg;
    int count;
    Definition *defs = NULL;
    int def_count = 0;
    int def_capacity = 0;
    int *first_def;     /* per instruction: index of its first definition */
    int *instr_defs;    /* per instruction: how many definitions it makes */
    int *defs_of_start; /* per location: start in defs_of */
    int *defs_of;       /* definitions grouped by location */
    int *fill;
    int words;
    Word *gen;
    Word *kill;
    Word *in;
    Word *out;
    Word *current;
    int changed;

    locations_build(&locations, function);
    count = location_count(&locations);
    cfg = cfg_build(function);
    first_def = xcalloc((size_t)function->count + 1, sizeof(int));
    instr_defs = xcalloc((size_t)function->count + 1, sizeof(int));

    /* definitions: one "unknown value at entry" per location, then one per
     * instruction that writes a location, and per call one for every global */
    def_capacity = count + function->count + 16;
    defs = xmalloc(sizeof *defs * (size_t)def_capacity);
    for (int location = 0; location < count; location++) {
        defs[def_count].location = location;
        defs[def_count].is_constant = 0;
        defs[def_count].value = none_operand();
        def_count++;
    }
    for (int index = 0; index < function->count; index++) {
        const TacInstr *instr = &function->code[index];
        int location = defined_location(&locations, instr);
        first_def[index] = def_count;
        if (location >= 0) {
            if (def_count == def_capacity) {
                def_capacity *= 2;
                defs = xrealloc(defs, sizeof *defs * (size_t)def_capacity);
            }
            defs[def_count].location = location;
            defs[def_count].is_constant = instr->op == TAC_COPY && instr->arg1.kind == OPD_CONST;
            defs[def_count].value = instr->arg1;
            def_count++;
        }
        if (instr->op == TAC_CALL) {
            for (int global = locations.temp_count; global < count; global++) {
                if (!is_global_location(&locations, global)) {
                    continue;
                }
                if (def_count == def_capacity) {
                    def_capacity *= 2;
                    defs = xrealloc(defs, sizeof *defs * (size_t)def_capacity);
                }
                defs[def_count].location = global;
                defs[def_count].is_constant = 0;
                defs[def_count].value = none_operand();
                def_count++;
            }
        }
        instr_defs[index] = def_count - first_def[index];
    }
    if ((long long)def_count * (long long)(cfg->block_count + 1) > MAX_FLOW_BITS) {
        free(defs);
        free(first_def);
        free(instr_defs);
        cfg_free(cfg);
        locations_free(&locations);
        return; /* too large to analyse: left unoptimized */
    }

    /* definitions grouped by location */
    defs_of_start = xcalloc((size_t)count + 1, sizeof(int));
    defs_of = xmalloc(sizeof(int) * (size_t)(def_count > 0 ? def_count : 1));
    fill = xcalloc((size_t)count + 1, sizeof(int));
    for (int def = 0; def < def_count; def++) {
        defs_of_start[defs[def].location + 1]++;
    }
    for (int location = 0; location < count; location++) {
        defs_of_start[location + 1] += defs_of_start[location];
    }
    for (int def = 0; def < def_count; def++) {
        int location = defs[def].location;
        defs_of[defs_of_start[location] + fill[location]++] = def;
    }

    /* gen and kill of every block */
    words = words_for(def_count);
    gen = xcalloc((size_t)words * (size_t)cfg->block_count + 1, sizeof(Word));
    kill = xcalloc((size_t)words * (size_t)cfg->block_count + 1, sizeof(Word));
    in = xcalloc((size_t)words * (size_t)cfg->block_count + 1, sizeof(Word));
    out = xcalloc((size_t)words * (size_t)cfg->block_count + 1, sizeof(Word));
    current = xcalloc((size_t)words + 1, sizeof(Word));
    for (int block = 0; block < cfg->block_count; block++) {
        Word *block_gen = gen + (size_t)block * (size_t)words;
        Word *block_kill = kill + (size_t)block * (size_t)words;
        for (int index = cfg->blocks[block].first; index <= cfg->blocks[block].last; index++) {
            for (int def = first_def[index]; def < first_def[index] + instr_defs[index]; def++) {
                int location = defs[def].location;
                for (int other = defs_of_start[location]; other < defs_of_start[location + 1]; other++) {
                    bit_set(block_kill, defs_of[other]);
                    bit_clear(block_gen, defs_of[other]);
                }
                bit_set(block_gen, def);
            }
        }
    }
    /* iterate IN[B] = union of OUT[P]; OUT[B] = gen[B] + (IN[B] - kill[B]) */
    do {
        changed = 0;
        for (int block = 0; block < cfg->block_count; block++) {
            Word *block_in = in + (size_t)block * (size_t)words;
            Word *block_out = out + (size_t)block * (size_t)words;
            const Word *block_gen = gen + (size_t)block * (size_t)words;
            const Word *block_kill = kill + (size_t)block * (size_t)words;
            memset(block_in, 0, sizeof(Word) * (size_t)words);
            if (block == 0) {
                for (int location = 0; location < count; location++) {
                    bit_set(block_in, location); /* entry definitions */
                }
            }
            for (int pred = 0; pred < cfg->blocks[block].predecessor_count; pred++) {
                const Word *pred_out = out + (size_t)cfg->blocks[block].predecessors[pred] * (size_t)words;
                for (int word = 0; word < words; word++) {
                    block_in[word] |= pred_out[word];
                }
            }
            for (int word = 0; word < words; word++) {
                Word value = block_gen[word] | (block_in[word] & ~block_kill[word]);
                if (value != block_out[word]) {
                    block_out[word] = value;
                    changed = 1;
                }
            }
        }
    } while (changed);

    /* replace every use whose reaching definitions all give the same constant */
    for (int block = 0; block < cfg->block_count; block++) {
        if (!cfg->blocks[block].reachable) {
            continue;
        }
        memcpy(current, in + (size_t)block * (size_t)words, sizeof(Word) * (size_t)words);
        for (int index = cfg->blocks[block].first; index <= cfg->blocks[block].last; index++) {
            TacInstr *instr = &function->code[index];
            Operand *uses[2] = { &instr->arg1, &instr->arg2 };
            for (int which = 0; which < 2; which++) {
                int location = location_of(&locations, uses[which]);
                const Operand *constant = NULL;
                int reaching = 0;
                int all_constant = 1;
                if (location < 0) {
                    continue;
                }
                for (int other = defs_of_start[location]; other < defs_of_start[location + 1] && all_constant;
                     other++) {
                    const Definition *def = &defs[defs_of[other]];
                    if (!bit_test(current, defs_of[other])) {
                        continue;
                    }
                    reaching++;
                    if (!def->is_constant) {
                        all_constant = 0;
                    } else if (constant == NULL) {
                        constant = &def->value;
                    } else if (!tac_operand_equal(constant, &def->value)) {
                        all_constant = 0;
                    }
                }
                if (reaching > 0 && all_constant && constant != NULL) {
                    char name[96];
                    char value_text[96];
                    char after[400];
                    operand_text(opt, uses[which], name, sizeof name);
                    operand_text(opt, constant, value_text, sizeof value_text);
                    *uses[which] = *constant;
                    instr_text(opt, instr, after, sizeof after);
                    log_change(opt, "line %d: %s is always %s here  =>  %s", instr->line, name, value_text, after);
                }
            }
            for (int def = first_def[index]; def < first_def[index] + instr_defs[index]; def++) {
                int location = defs[def].location;
                for (int other = defs_of_start[location]; other < defs_of_start[location + 1]; other++) {
                    bit_clear(current, defs_of[other]);
                }
                bit_set(current, def);
            }
        }
    }

    free(current);
    free(gen);
    free(kill);
    free(in);
    free(out);
    free(fill);
    free(defs_of);
    free(defs_of_start);
    free(defs);
    free(first_def);
    free(instr_defs);
    cfg_free(cfg);
    locations_free(&locations);
}

/* ---- PASS copyprop: copy propagation inside each basic block ----------------- */

typedef struct {
    int target;     /* location that holds a copy */
    int source;     /* location it was copied from */
    Operand value;  /* the source operand */
} Copy;

/* Forgets every copy that involves the location (it was just changed). */
static void kill_copies(Copy *copies, int *count, int location)
{
    int kept = 0;
    for (int index = 0; index < *count; index++) {
        if (copies[index].target != location && copies[index].source != location) {
            copies[kept++] = copies[index];
        }
    }
    *count = kept;
}

/* After a call: forgets every copy that involves a global (the callee may
 * have changed it). */
static void kill_global_copies(const Locations *locations, Copy *copies, int *count)
{
    int kept = 0;
    for (int index = 0; index < *count; index++) {
        if (!is_global_location(locations, copies[index].target)
            && !is_global_location(locations, copies[index].source)) {
            copies[kept++] = copies[index];
        }
    }
    *count = kept;
}

/* PASS copyprop: local copy propagation. Inside each block, after b = a,
 * uses of b read a until a or b is assigned again. */
static void pass_copyprop(Opt *opt)
{
    TacFunction *function = opt->function;
    Locations locations;
    Cfg *cfg = cfg_build(function);
    Copy *copies = xmalloc(sizeof *copies * (size_t)(function->count + 1));
    locations_build(&locations, function);
    for (int block = 0; block < cfg->block_count; block++) {
        int copy_count = 0;
        for (int index = cfg->blocks[block].first; index <= cfg->blocks[block].last; index++) {
            TacInstr *instr = &function->code[index];
            Operand *uses[2] = { &instr->arg1, &instr->arg2 };
            int defined;
            for (int which = 0; which < 2; which++) {
                int location = location_of(&locations, uses[which]);
                if (location < 0) {
                    continue;
                }
                for (int copy = 0; copy < copy_count; copy++) {
                    if (copies[copy].target == location) {
                        char name[96];
                        char replacement[96];
                        char after[400];
                        operand_text(opt, uses[which], name, sizeof name);
                        operand_text(opt, &copies[copy].value, replacement, sizeof replacement);
                        *uses[which] = copies[copy].value;
                        instr_text(opt, instr, after, sizeof after);
                        log_change(opt, "line %d: %s holds a copy of %s  =>  %s", instr->line, name, replacement,
                                   after);
                        break;
                    }
                }
            }
            if (instr->op == TAC_COPY && tac_operand_equal(&instr->result, &instr->arg1)) {
                char before[400];
                instr_text(opt, instr, before, sizeof before);
                make_nop(instr);
                log_change(opt, "line %d: %s  =>  removed (copies a value to itself)", instr->line, before);
                continue;
            }
            defined = defined_location(&locations, instr);
            if (defined >= 0) {
                kill_copies(copies, &copy_count, defined);
            }
            if (instr->op == TAC_CALL) {
                kill_global_copies(&locations, copies, &copy_count);
            }
            if (instr->op == TAC_COPY && defined >= 0) {
                int source = location_of(&locations, &instr->arg1);
                if (source >= 0) {
                    copies[copy_count].target = defined;
                    copies[copy_count].source = source;
                    copies[copy_count].value = instr->arg1;
                    copy_count++;
                }
            }
        }
    }
    free(copies);
    locations_free(&locations);
    cfg_free(cfg);
}

/* ---- PASS cse: DAG-based common-subexpression elimination per block -------- */

/* Operations whose value depends only on their operands. */
static int is_pure_value_op(TacOp op)
{
    switch (op) {
    case TAC_ADD: case TAC_SUB: case TAC_MUL: case TAC_DIV: case TAC_MOD: case TAC_CONCAT:
    case TAC_LT: case TAC_LE: case TAC_GT: case TAC_GE: case TAC_EQ: case TAC_NE:
    case TAC_NEG: case TAC_NOT: case TAC_I2F: case TAC_F2I: case TAC_C2I: case TAC_I2C:
        return 1;
    default:
        return 0;
    }
}

static int is_commutative(TacOp op, BaseType type)
{
    return ((op == TAC_ADD || op == TAC_MUL) && type != TYPE_CONVOY) || op == TAC_EQ || op == TAC_NE;
}

/* A total order on operands, used to put the operands of a commutative
 * operation in a fixed order, so a + b and b + a are the same DAG node. */
static int operand_rank(const Operand *operand)
{
    switch (operand->kind) {
    case OPD_TEMP: return 1000000 + operand->number;
    case OPD_VAR: return 2000000 + operand->symbol->scope_id * 1000 + operand->symbol->offset;
    default: return 0;
    }
}

typedef struct {
    TacOp op;
    Operand left;
    Operand right;
    Operand holder;  /* the location that holds the value */
    int locations[3];/* left, right, holder locations (-1 if none) */
} Expression;

/* PASS cse: local common-subexpression elimination by value numbering
 * (the block DAG); a repeated operation becomes a copy of the name that
 * still holds the earlier result. */
static void pass_cse(Opt *opt)
{
    TacFunction *function = opt->function;
    Locations locations;
    Cfg *cfg = cfg_build(function);
    Expression *available = xmalloc(sizeof *available * (size_t)(function->count + 1));
    locations_build(&locations, function);
    for (int block = 0; block < cfg->block_count; block++) {
        int available_count = 0;
        for (int index = cfg->blocks[block].first; index <= cfg->blocks[block].last; index++) {
            TacInstr *instr = &function->code[index];
            int defined = defined_location(&locations, instr);
            int found = -1;
            if (is_pure_value_op(instr->op) && defined >= 0) {
                Operand left = instr->arg1;
                Operand right = instr->arg2;
                if (is_commutative(instr->op, left.type) && operand_rank(&left) > operand_rank(&right)) {
                    Operand swap = left;
                    left = right;
                    right = swap;
                }
                for (int entry = 0; entry < available_count && found < 0; entry++) {
                    if (available[entry].op == instr->op && tac_operand_equal(&available[entry].left, &left)
                        && tac_operand_equal(&available[entry].right, &right)) {
                        found = entry;
                    }
                }
                if (found >= 0) {
                    char before[400];
                    char after[400];
                    instr_text(opt, instr, before, sizeof before);
                    make_copy(instr, available[found].holder);
                    instr_text(opt, instr, after, sizeof after);
                    log_change(opt, "line %d: %s  =>  %s (same DAG node: value already computed)", instr->line,
                               before, after);
                }
                /* this instruction's value becomes a DAG node, unless it overwrites an operand */
                if (defined >= 0) {
                    int kept = 0;
                    for (int entry = 0; entry < available_count; entry++) {
                        const Expression *expression = &available[entry];
                        if (expression->locations[0] != defined && expression->locations[1] != defined
                            && expression->locations[2] != defined) {
                            available[kept++] = available[entry];
                        }
                    }
                    available_count = kept;
                }
                if (found < 0 && location_of(&locations, &left) != defined
                    && location_of(&locations, &right) != defined) {
                    Expression *expression = &available[available_count++];
                    expression->op = instr->op;
                    expression->left = left;
                    expression->right = right;
                    expression->holder = instr->result;
                    expression->locations[0] = location_of(&locations, &left);
                    expression->locations[1] = location_of(&locations, &right);
                    expression->locations[2] = defined;
                }
                continue;
            }
            if (defined >= 0) {
                int kept = 0;
                for (int entry = 0; entry < available_count; entry++) {
                    const Expression *expression = &available[entry];
                    if (expression->locations[0] != defined && expression->locations[1] != defined
                        && expression->locations[2] != defined) {
                        available[kept++] = available[entry];
                    }
                }
                available_count = kept;
            }
            if (instr->op == TAC_CALL) {
                int kept = 0;
                for (int entry = 0; entry < available_count; entry++) {
                    const Expression *expression = &available[entry];
                    int global = 0;
                    for (int which = 0; which < 3; which++) {
                        global = global || (expression->locations[which] >= 0
                                            && is_global_location(&locations, expression->locations[which]));
                    }
                    if (!global) {
                        available[kept++] = available[entry];
                    }
                }
                available_count = kept;
            }
        }
    }
    free(available);
    locations_free(&locations);
    cfg_free(cfg);
}

/* ---- PASS dce: unreachable code and dead assignments (liveness) ------------- */

/* An instruction that writes a location and has no other effect, so it can
 * be removed when its value is never used. Operations that may stop the
 * program with a runtime error are kept unless the error is impossible. */
static int is_removable(const TacInstr *instr)
{
    switch (instr->op) {
    case TAC_COPY: case TAC_ADD: case TAC_SUB: case TAC_MUL: case TAC_CONCAT:
    case TAC_LT: case TAC_LE: case TAC_GT: case TAC_GE: case TAC_EQ: case TAC_NE:
    case TAC_NEG: case TAC_NOT: case TAC_I2F: case TAC_C2I:
        return 1;
    case TAC_DIV:
    case TAC_MOD:
        if (instr->arg2.kind != OPD_CONST) {
            return 0;
        }
        return instr->arg2.type == TYPE_RPM ? instr->arg2.value.int_value != 0
                                              : instr->arg2.value.float_value != 0.0;
    case TAC_F2I: {
        double truncated;
        if (instr->arg1.kind != OPD_CONST) {
            return 0;
        }
        truncated = trunc(instr->arg1.value.float_value);
        return isfinite(truncated) && truncated >= -2147483648.0 && truncated <= 2147483647.0;
    }
    case TAC_I2C:
        return instr->arg1.kind == OPD_CONST && instr->arg1.value.int_value >= 0
               && instr->arg1.value.int_value <= 255;
    default:
        return 0; /* calls, reads, array accesses, jumps, output */
    }
}

/* Unreachable-code elimination: deletes every block that no path from the
 * entry block reaches (CFG reachability). */
static void remove_unreachable(Opt *opt)
{
    TacFunction *function = opt->function;
    Cfg *cfg = cfg_build(function);
    for (int block = 0; block < cfg->block_count; block++) {
        const BasicBlock *basic = &cfg->blocks[block];
        int removed = 0;
        int first_line = 0;
        if (basic->reachable) {
            continue;
        }
        for (int index = basic->first; index <= basic->last; index++) {
            if (function->code[index].op != TAC_NOP) {
                if (removed == 0) {
                    first_line = function->code[index].line;
                }
                make_nop(&function->code[index]);
                removed++;
            }
        }
        if (removed > 0) {
            log_change(opt, "line %d: unreachable block (instructions %d-%d) removed: %d instruction%s",
                       first_line, basic->first + 1, basic->last + 1, removed, removed == 1 ? "" : "s");
        }
    }
    cfg_free(cfg);
}

/* PASS dce: global dead-code elimination. Removes unreachable blocks, then
 * solves liveness backwards (in = use + (out - def)) and deletes
 * removable assignments whose value is never used. */
static void pass_dce(Opt *opt)
{
    TacFunction *function = opt->function;
    Locations locations;
    Cfg *cfg;
    int count;
    int words;
    Word *use;
    Word *def;
    Word *in;
    Word *out;
    Word *live;
    int changed;

    remove_unreachable(opt);
    cfg = cfg_build(function);
    locations_build(&locations, function);
    count = location_count(&locations);
    if ((long long)count * (long long)(cfg->block_count + 1) > MAX_FLOW_BITS) {
        cfg_free(cfg);
        locations_free(&locations);
        return;
    }
    words = words_for(count);
    use = xcalloc((size_t)words * (size_t)cfg->block_count + 1, sizeof(Word));
    def = xcalloc((size_t)words * (size_t)cfg->block_count + 1, sizeof(Word));
    in = xcalloc((size_t)words * (size_t)cfg->block_count + 1, sizeof(Word));
    out = xcalloc((size_t)words * (size_t)cfg->block_count + 1, sizeof(Word));
    live = xcalloc((size_t)words + 1, sizeof(Word));

    /* use[B]: read before written in B; def[B]: written in B */
    for (int block = 0; block < cfg->block_count; block++) {
        Word *block_use = use + (size_t)block * (size_t)words;
        Word *block_def = def + (size_t)block * (size_t)words;
        for (int index = cfg->blocks[block].first; index <= cfg->blocks[block].last; index++) {
            const TacInstr *instr = &function->code[index];
            int locations_used[2] = { location_of(&locations, &instr->arg1), location_of(&locations, &instr->arg2) };
            int defined = defined_location(&locations, instr);
            for (int which = 0; which < 2; which++) {
                if (locations_used[which] >= 0 && !bit_test(block_def, locations_used[which])) {
                    bit_set(block_use, locations_used[which]);
                }
            }
            if (defined >= 0) {
                bit_set(block_def, defined);
            }
        }
    }
    /* backward: OUT[B] = union of IN[S]; IN[B] = use[B] + (OUT[B] - def[B]) */
    do {
        changed = 0;
        for (int block = cfg->block_count - 1; block >= 0; block--) {
            Word *block_in = in + (size_t)block * (size_t)words;
            Word *block_out = out + (size_t)block * (size_t)words;
            const Word *block_use = use + (size_t)block * (size_t)words;
            const Word *block_def = def + (size_t)block * (size_t)words;
            memset(block_out, 0, sizeof(Word) * (size_t)words);
            for (int succ = 0; succ < cfg->blocks[block].successor_count; succ++) {
                const Word *succ_in = in + (size_t)cfg->blocks[block].successors[succ] * (size_t)words;
                for (int word = 0; word < words; word++) {
                    block_out[word] |= succ_in[word];
                }
            }
            for (int word = 0; word < words; word++) {
                Word value = block_use[word] | (block_out[word] & ~block_def[word]);
                if (value != block_in[word]) {
                    block_in[word] = value;
                    changed = 1;
                }
            }
        }
    } while (changed);

    /* walk each block backwards with the live set; remove dead assignments */
    for (int block = 0; block < cfg->block_count; block++) {
        memcpy(live, out + (size_t)block * (size_t)words, sizeof(Word) * (size_t)words);
        for (int index = cfg->blocks[block].last; index >= cfg->blocks[block].first; index--) {
            TacInstr *instr = &function->code[index];
            int defined = defined_location(&locations, instr);
            int used[2];
            if (defined >= 0 && !is_global_location(&locations, defined) && !bit_test(live, defined)
                && is_removable(instr)) {
                char before[400];
                char name[96];
                instr_text(opt, instr, before, sizeof before);
                operand_text(opt, &instr->result, name, sizeof name);
                make_nop(instr);
                log_change(opt, "line %d: %s  =>  removed (%s is never used afterwards)", instr->line, before, name);
                continue;
            }
            if (defined >= 0) {
                bit_clear(live, defined);
            }
            used[0] = location_of(&locations, &instr->arg1);
            used[1] = location_of(&locations, &instr->arg2);
            for (int which = 0; which < 2; which++) {
                if (used[which] >= 0) {
                    bit_set(live, used[which]);
                }
            }
        }
    }
    free(live);
    free(use);
    free(def);
    free(in);
    free(out);
    locations_free(&locations);
    cfg_free(cfg);
}

/* ---- PASS licm: loop-invariant code motion ---------------------------------- */

/* Pure operations that can never stop the program (safe to run even when
 * the loop body would not have run). */
static int is_safe_to_hoist(const TacInstr *instr)
{
    return instr->op != TAC_COPY && is_removable(instr);
}

/* PASS licm: loop optimization by loop-invariant code motion. Dominators,
 * back edges and natural loops; invariant instructions that cannot fail
 * move into a new preheader before the loop header. */
static void pass_licm(Opt *opt)
{
    TacFunction *function = opt->function;
    Cfg *cfg = cfg_build(function);
    int blocks = cfg->block_count;
    int words = words_for(blocks);
    Word *dominators;
    Locations locations;
    int changed;

    if ((long long)blocks * (long long)blocks > MAX_FLOW_BITS || blocks == 0) {
        cfg_free(cfg);
        return;
    }
    locations_build(&locations, function);
    /* dominators: dom(entry) = {entry}; dom(B) = {B} + intersection of dom(P) */
    dominators = xmalloc(sizeof(Word) * (size_t)words * (size_t)blocks + sizeof(Word));
    for (int block = 0; block < blocks; block++) {
        Word *set = dominators + (size_t)block * (size_t)words;
        if (block == 0) {
            memset(set, 0, sizeof(Word) * (size_t)words);
            bit_set(set, 0);
        } else {
            memset(set, 0xFF, sizeof(Word) * (size_t)words);
        }
    }
    do {
        changed = 0;
        for (int block = 1; block < blocks; block++) {
            Word *set = dominators + (size_t)block * (size_t)words;
            Word *next = xmalloc(sizeof(Word) * (size_t)words);
            int any = 0;
            if (!cfg->blocks[block].reachable) {
                free(next);
                continue;
            }
            memset(next, 0xFF, sizeof(Word) * (size_t)words);
            for (int pred = 0; pred < cfg->blocks[block].predecessor_count; pred++) {
                int from = cfg->blocks[block].predecessors[pred];
                const Word *pred_set = dominators + (size_t)from * (size_t)words;
                if (!cfg->blocks[from].reachable) {
                    continue;
                }
                any = 1;
                for (int word = 0; word < words; word++) {
                    next[word] &= pred_set[word];
                }
            }
            if (!any) {
                memset(next, 0, sizeof(Word) * (size_t)words);
            }
            bit_set(next, block);
            if (memcmp(next, set, sizeof(Word) * (size_t)words) != 0) {
                memcpy(set, next, sizeof(Word) * (size_t)words);
                changed = 1;
            }
            free(next);
        }
    } while (changed);

    /* each header with its back edges (B -> H where H dominates B) */
    for (int header = 0; header < blocks; header++) {
        char *in_loop = xcalloc((size_t)blocks, 1);
        int *stack = xmalloc(sizeof(int) * (size_t)blocks);
        int top = 0;
        int has_loop = 0;
        int *defs_total;
        int *defs_in_loop;
        int call_in_loop = 0;
        char *invariant;
        int hoisted = 0;
        int count;
        for (int pred = 0; pred < cfg->blocks[header].predecessor_count; pred++) {
            int tail = cfg->blocks[header].predecessors[pred];
            if (!cfg->blocks[tail].reachable || !bit_test(dominators + (size_t)tail * (size_t)words, header)) {
                continue;
            }
            /* natural loop of the back edge tail -> header */
            has_loop = 1;
            in_loop[header] = 1;
            if (!in_loop[tail]) {
                in_loop[tail] = 1;
                stack[top++] = tail;
            }
            while (top > 0) {
                int block = stack[--top];
                for (int up = 0; up < cfg->blocks[block].predecessor_count; up++) {
                    int from = cfg->blocks[block].predecessors[up];
                    if (!in_loop[from]) {
                        in_loop[from] = 1;
                        stack[top++] = from;
                    }
                }
            }
        }
        free(stack);
        if (!has_loop || function->code[cfg->blocks[header].first].op != TAC_LABEL) {
            free(in_loop);
            continue;
        }
        /* which locations are written inside the loop, and how often in total */
        count = location_count(&locations);
        defs_total = xcalloc((size_t)count + 1, sizeof(int));
        defs_in_loop = xcalloc((size_t)count + 1, sizeof(int));
        for (int index = 0; index < function->count; index++) {
            int defined = defined_location(&locations, &function->code[index]);
            int inside = in_loop[cfg->block_of[index]];
            if (defined >= 0) {
                defs_total[defined]++;
                if (inside) {
                    defs_in_loop[defined]++;
                }
            }
            if (inside && function->code[index].op == TAC_CALL) {
                call_in_loop = 1;
            }
        }
        /* mark invariant instructions until nothing changes */
        invariant = xcalloc((size_t)function->count + 1, 1);
        do {
            changed = 0;
            for (int index = 0; index < function->count; index++) {
                const TacInstr *instr = &function->code[index];
                const Operand *args[2] = { &instr->arg1, &instr->arg2 };
                int ok;
                int defined;
                if (invariant[index] || !in_loop[cfg->block_of[index]] || !is_safe_to_hoist(instr)) {
                    continue;
                }
                defined = defined_location(&locations, instr);
                if (instr->result.kind != OPD_TEMP || defined < 0 || defs_total[defined] != 1) {
                    continue;
                }
                ok = 1;
                for (int which = 0; which < 2 && ok; which++) {
                    int location = location_of(&locations, args[which]);
                    if (args[which]->kind == OPD_NONE || args[which]->kind == OPD_CONST) {
                        continue;
                    }
                    if (location < 0) {
                        ok = 0;
                    } else if (defs_in_loop[location] == 0) {
                        ok = !(call_in_loop && is_global_location(&locations, location));
                    } else if (args[which]->kind == OPD_TEMP && defs_total[location] == 1) {
                        /* its only definition must itself be invariant */
                        int definer_invariant = 0;
                        for (int other = 0; other < function->count; other++) {
                            if (invariant[other] && defined_location(&locations, &function->code[other]) == location) {
                                definer_invariant = 1;
                                break;
                            }
                        }
                        ok = definer_invariant;
                    } else {
                        ok = 0;
                    }
                }
                if (ok) {
                    invariant[index] = 1;
                    hoisted++;
                    changed = 1;
                }
            }
        } while (changed);

        if (hoisted > 0) {
            /* insert a preheader "Lp:" with the hoisted instructions before the header */
            int header_index = cfg->blocks[header].first;
            int header_label = function->code[header_index].result.number;
            int preheader_label = ++opt->program->label_count;
            int needs_goto = 0;
            int new_count;
            TacInstr *code;
            int position = 0;
            char header_text[400];
            instr_text(opt, &function->code[header_index], header_text, sizeof header_text);
            if (header_index > 0) {
                const TacInstr *previous = &function->code[header_index - 1];
                needs_goto = in_loop[cfg->block_of[header_index - 1]] && previous->op != TAC_GOTO
                             && previous->op != TAC_RETURN;
            }
            /* jumps from outside the loop now enter through the preheader */
            for (int index = 0; index < function->count; index++) {
                TacInstr *instr = &function->code[index];
                if (tac_is_jump(instr->op) && instr->result.number == header_label && !in_loop[cfg->block_of[index]]) {
                    instr->result.number = preheader_label;
                }
            }
            new_count = function->count + hoisted + 1 + needs_goto;
            code = xmalloc(sizeof *code * (size_t)new_count);
            for (int index = 0; index < header_index; index++) {
                code[position] = function->code[index];
                if (invariant[index]) {   /* an in-loop block placed before the header */
                    make_nop(&code[position]);
                }
                position++;
            }
            if (needs_goto) {
                code[position].op = TAC_GOTO;
                code[position].result = tac_label(header_label);
                code[position].arg1 = none_operand();
                code[position].arg2 = none_operand();
                code[position].line = function->code[header_index].line;
                code[position].column = function->code[header_index].column;
                position++;
            }
            code[position].op = TAC_LABEL;
            code[position].result = tac_label(preheader_label);
            code[position].arg1 = none_operand();
            code[position].arg2 = none_operand();
            code[position].line = function->code[header_index].line;
            code[position].column = function->code[header_index].column;
            position++;
            for (int index = 0; index < function->count; index++) {
                if (invariant[index]) {
                    char text[400];
                    code[position++] = function->code[index];
                    instr_text(opt, &function->code[index], text, sizeof text);
                    log_change(opt, "line %d: %s  =>  moved out of the loop at %s into preheader L%d",
                               function->code[index].line, text, header_text, preheader_label);
                }
            }
            for (int index = header_index; index < function->count; index++) {
                code[position] = function->code[index];
                if (invariant[index]) {
                    make_nop(&code[position]);
                }
                position++;
            }
            free(function->code);
            function->code = code;
            function->count = new_count;
            function->capacity = new_count;
        }
        free(invariant);
        free(defs_total);
        free(defs_in_loop);
        free(in_loop);
        if (hoisted > 0) {
            break; /* the CFG changed: other loops are handled in the next round */
        }
    }
    free(dominators);
    locations_free(&locations);
    cfg_free(cfg);
}

/* ---- PASS jumps: jump optimization ---------------------------------------------- */

/* True if label is among the labels that directly follow instruction index. */
static int label_follows(const TacFunction *function, int index, int label)
{
    for (int next = index + 1; next < function->count; next++) {
        const TacInstr *instr = &function->code[next];
        if (instr->op == TAC_NOP) {
            continue;
        }
        if (instr->op != TAC_LABEL) {
            return 0;
        }
        if (instr->result.number == label) {
            return 1;
        }
    }
    return 0;
}

static TacOp inverted_jump(TacOp op)
{
    switch (op) {
    case TAC_IF_LT: return TAC_IF_GE;
    case TAC_IF_LE: return TAC_IF_GT;
    case TAC_IF_GT: return TAC_IF_LE;
    case TAC_IF_GE: return TAC_IF_LT;
    case TAC_IF_EQ: return TAC_IF_NE;
    case TAC_IF_NE: return TAC_IF_EQ;
    case TAC_IF_TRUE: return TAC_IF_FALSE;
    default: return TAC_IF_TRUE;
    }
}

/* PASS jumps: flow-of-control optimization. Reverses "if c goto L1; goto
 * L2; L1:", threads jumps to gotos, removes jumps to the next instruction
 * and labels that no jump uses. */
static void pass_jumps(Opt *opt)
{
    TacFunction *function = opt->function;
    int label_limit = opt->program->label_count;
    int *label_index = xmalloc(sizeof(int) * (size_t)(label_limit + 1));
    char *targeted;

    for (int label = 0; label <= label_limit; label++) {
        label_index[label] = -1;
    }
    for (int index = 0; index < function->count; index++) {
        if (function->code[index].op == TAC_LABEL) {
            label_index[function->code[index].result.number] = index;
        }
    }
    for (int index = 0; index < function->count; index++) {
        TacInstr *instr = &function->code[index];
        char before[400];
        if (!tac_is_jump(instr->op)) {
            continue;
        }
        instr_text(opt, instr, before, sizeof before);
        /* 1. a jump to the next instruction does nothing */
        if (label_follows(function, index, instr->result.number)) {
            make_nop(instr);
            log_change(opt, "line %d: %s  =>  removed (jumps to the next instruction)", instr->line, before);
            continue;
        }
        /* 2. jump to a goto: jump straight to its target */
        {
            int hops = 0;
            int target = instr->result.number;
            int visited[17];
            visited[0] = target;
            while (hops < 16) {
                int at = label_index[target];
                int next = at + 1;
                while (next < function->count
                       && (function->code[next].op == TAC_LABEL || function->code[next].op == TAC_NOP)) {
                    next++;
                }
                if (at < 0 || next >= function->count || function->code[next].op != TAC_GOTO
                    || function->code[next].result.number == target) {
                    break;
                }
                target = function->code[next].result.number;
                for (int seen = 0; seen <= hops; seen++) {
                    if (visited[seen] == target) {
                        target = instr->result.number; /* a cycle of gotos: leave the jump as it is */
                        hops = 16;
                        break;
                    }
                }
                if (hops < 16) {
                    visited[++hops] = target;
                }
            }
            if (target != instr->result.number) {
                char after[400];
                instr->result.number = target;
                instr_text(opt, instr, after, sizeof after);
                log_change(opt, "line %d: %s  =>  %s (its target only jumps on)", instr->line, before, after);
                instr_text(opt, instr, before, sizeof before);
            }
        }
        /* 3. "if c goto L1; goto L2; L1:"  =>  "ifNot c goto L2; L1:" */
        if (tac_is_conditional_jump(instr->op)) {
            int next = index + 1;
            int reversible = instr->op == TAC_IF_TRUE || instr->op == TAC_IF_FALSE || instr->op == TAC_IF_EQ
                             || instr->op == TAC_IF_NE || instr->arg1.type != TYPE_FUEL;
            while (next < function->count && function->code[next].op == TAC_NOP) {
                next++;
            }
            if (reversible && next < function->count && function->code[next].op == TAC_GOTO
                && label_follows(function, next, instr->result.number)) {
                char after[400];
                char skipped[400];
                instr_text(opt, &function->code[next], skipped, sizeof skipped);
                instr->op = inverted_jump(instr->op);
                instr->result.number = function->code[next].result.number;
                make_nop(&function->code[next]);
                instr_text(opt, instr, after, sizeof after);
                log_change(opt, "line %d: %s; %s  =>  %s (condition reversed)", instr->line, before, skipped, after);
            }
        }
    }
    /* 4. labels that no jump uses */
    targeted = xcalloc((size_t)label_limit + 1, 1);
    for (int index = 0; index < function->count; index++) {
        if (tac_is_jump(function->code[index].op)) {
            targeted[function->code[index].result.number] = 1;
        }
    }
    for (int index = 0; index < function->count; index++) {
        TacInstr *instr = &function->code[index];
        if (instr->op == TAC_LABEL && !targeted[instr->result.number]) {
            log_change(opt, "line %d: L%d:  =>  removed (no jump uses this label)", instr->line, instr->result.number);
            make_nop(instr);
        }
    }
    free(targeted);
    free(label_index);
}

/* ---- driver ------------------------------------------------------------------- */

typedef void (*PassFunction)(Opt *opt);

static const PassFunction PASSES[PASS_COUNT] = {
    pass_fold, pass_constprop, pass_copyprop, pass_cse, pass_dce, pass_licm, pass_jumps
};

/* Runs the enabled passes on every function, in order, and repeats the
 * whole sequence until no pass changes anything (at most MAX_ROUNDS). */
void optimize_program(TacProgram *program, const OptOptions *options, OptLog *log)
{
    for (int index = 0; index < program->function_count; index++) {
        TacFunction *function = &program->functions[index];
        int round_number;
        for (round_number = 1; round_number <= MAX_ROUNDS; round_number++) {
            int changed = 0;
            for (int pass = 0; pass < PASS_COUNT; pass++) {
                Opt opt;
                int before = function->count;
                if (!options->enabled[pass]) {
                    continue;
                }
                opt.program = program;
                opt.function = function;
                opt.function_index = index;
                opt.log = log;
                opt.pass = (OptPass)pass;
                opt.changes = 0;
                PASSES[pass](&opt);
                tac_compact(function);
                if (log != NULL) {
                    log->removed[pass] += before - function->count;
                }
                changed = changed || opt.changes > 0;
            }
            if (!changed) {
                break;
            }
        }
        if (log != NULL && round_number > log->rounds) {
            log->rounds = round_number > MAX_ROUNDS ? MAX_ROUNDS : round_number;
        }
        tac_compute_names(function);
    }
}

void opt_log_free(OptLog *log)
{
    for (int index = 0; index < log->count; index++) {
        free(log->entries[index].text);
    }
    free(log->entries);
    memset(log, 0, sizeof *log);
}

/* --opt-report: original vs optimized TAC side by side per function, every
 * logged change, and the per-technique table (changes, instructions removed). */
void opt_print_report(const TacProgram *original, const TacProgram *optimized, const OptOptions *options,
                      const OptLog *log, FILE *out)
{
    int total_before = 0;
    int total_after = 0;
    int total_changes = 0;
    int total_removed = 0;
    int any_enabled = 0;
    fprintf(out, "Optimization report\npasses:");
    for (int pass = 0; pass < PASS_COUNT; pass++) {
        if (options->enabled[pass]) {
            fprintf(out, " %s", PASS_NAMES[pass]);
            any_enabled = 1;
        }
    }
    if (!any_enabled) {
        fprintf(out, " none");
    }
    fprintf(out, "\n(\"line N\" in a change is the source line of the instruction)\n");
    for (int index = 0; index < original->function_count && index < optimized->function_count; index++) {
        const TacFunction *before = &original->functions[index];
        const TacFunction *after = &optimized->functions[index];
        int rows = before->count > after->count ? before->count : after->count;
        int printed = 0;
        total_before += before->count;
        total_after += after->count;
        fprintf(out, "\nfunction %s: %d -> %d instructions\n", before->name, before->count, after->count);
        fprintf(out, "  %-46s | %s\n", "original TAC", "optimized TAC");
        for (int row = 0; row < rows; row++) {
            char left[400] = "";
            char right[400] = "";
            char cell[460];
            if (row < before->count) {
                tac_format(original, before, &before->code[row], left, sizeof left);
                snprintf(cell, sizeof cell, "%4d  %s", row + 1, left);
            } else {
                cell[0] = '\0';
            }
            if (row < after->count) {
                tac_format(optimized, after, &after->code[row], right, sizeof right);
                fprintf(out, "  %-46s | %4d  %s\n", cell, row + 1, right);
            } else {
                fprintf(out, "  %s\n", cell);
            }
        }
        fprintf(out, "  changes:\n");
        for (int entry = 0; entry < log->count; entry++) {
            if (log->entries[entry].function == index) {
                fprintf(out, "    [%s] %s\n", PASS_NAMES[log->entries[entry].pass], log->entries[entry].text);
                printed++;
            }
        }
        if (printed == 0) {
            fprintf(out, "    (none)\n");
        }
    }
    fprintf(out, "\nSummary per technique\n");
    fprintf(out, "  %-30s %8s %22s\n", "technique", "changes", "instructions removed");
    for (int pass = 0; pass < PASS_COUNT; pass++) {
        if (!options->enabled[pass]) {
            fprintf(out, "  %-30s %8s %22s\n", PASS_TITLES[pass], "off", "-");
            continue;
        }
        fprintf(out, "  %-30s %8d %22d\n", PASS_TITLES[pass], log->changes[pass], log->removed[pass]);
        total_changes += log->changes[pass];
        total_removed += log->removed[pass];
    }
    fprintf(out, "  %-30s %8d %22d\n", "total", total_changes, total_removed);
    fprintf(out, "instructions: %d -> %d", total_before, total_after);
    if (total_before > 0 && total_after <= total_before) {
        fprintf(out, " (%d%% fewer)", (total_before - total_after) * 100 / total_before);
    } else if (total_before > 0) {
        fprintf(out, " (%d%% more)", (total_after - total_before) * 100 / total_before);
    }
    fprintf(out, "\n");
}
