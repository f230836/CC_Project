/*
 * vm.c — Phase 7: the TORQUE virtual machine (see vm.h and
 * docs/phase7_target.md).
 *
 * vm_run is a fetch-decode-execute loop over the instructions of the
 * current function. Calls push a Frame on an explicit frame stack (no C
 * recursion), so deep TORQUE recursion cannot overflow the C stack; more
 * than VM_MAX_CALL_DEPTH active calls is the run-time error "stack
 * overflow". Every run-time error is reported as
 *     file:line:col: error[RUN]: message
 * with the position of the operation that failed, and stops the program.
 */
#include "vm.h"

#include "diag.h"
#include "tac.h"
#include "util.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---- instruction set: names and costs --------------------------------------- */

const char *vm_op_name(VmOp op)
{
    static const char *const NAMES[] = {
        "LDC", "LD", "LDG", "ST", "STG", "MOV",
        "ADD", "SUB", "MUL", "DIV", "MOD", "ADDI", "SUBI", "MULI", "NEG",
        "FADD", "FSUB", "FMUL", "FDIV", "FNEG",
        "CAT", "NOT",
        "ITOF", "FTOI", "CTOI", "ITOC",
        "CLT", "CLE", "CGT", "CGE", "CEQ", "CNE",
        "JMP", "BLT", "BLE", "BGT", "BGE", "BEQ", "BNE", "BT", "BF",
        "ANEW", "ANEWG", "ALD", "AST",
        "ARG", "CALL", "RET",
        "PRINT", "PRINTLN", "READ", "HALT"
    };
    _Static_assert(sizeof NAMES / sizeof NAMES[0] == VM_OP_COUNT, "one name per VmOp");
    return NAMES[op];
}

/* Instruction cost (Aho et al. §8.2.2 cost model: 1 for the instruction plus
 * 1 for each extra word, i.e. a memory address, constant or jump target),
 * with + 1 for a multiplication and + 3 for a division or remainder, which
 * take longer on a real machine. */
int vm_cost(const VmInstr *instr)
{
    switch (instr->op) {
    case VM_MOV: case VM_ADD: case VM_SUB: case VM_NEG: case VM_FADD: case VM_FSUB: case VM_FNEG:
    case VM_NOT: case VM_ITOF: case VM_FTOI: case VM_CTOI: case VM_ITOC:
    case VM_CLT: case VM_CLE: case VM_CGT: case VM_CGE: case VM_CEQ: case VM_CNE:
    case VM_ARG: case VM_RET: case VM_PRINT: case VM_PRINTLN: case VM_HALT:
        return 1;
    case VM_LDC: case VM_LD: case VM_LDG: case VM_ST: case VM_STG:
    case VM_ADDI: case VM_SUBI:
    case VM_JMP: case VM_BLT: case VM_BLE: case VM_BGT: case VM_BGE: case VM_BEQ: case VM_BNE:
    case VM_BT: case VM_BF: case VM_CALL: case VM_READ: case VM_CAT:
        return 2;
    case VM_MUL: case VM_FMUL: case VM_ALD: case VM_AST:
        return 2;
    case VM_MULI: case VM_ANEW: case VM_ANEWG:
        return 3;
    case VM_DIV: case VM_MOD: case VM_FDIV:
        return 4;
    case VM_OP_COUNT:
        break;
    }
    return 1;
}

/* ---- the program: constants and instructions ------------------------------ */

static VmString *new_string(VmString **list, const char *text, size_t length)
{
    VmString *string = xmalloc(sizeof *string + length + 1);
    if (length > 0) {
        memcpy(string->text, text, length);
    }
    string->text[length] = '\0';
    string->length = length;
    string->next = *list;
    *list = string;
    return string;
}

/* Two pool values are the same constant (fuel compared bit for bit, so
 * 0.0 and -0.0 stay different). */
static int same_constant(const Value *left, const Value *right)
{
    if (left->kind != right->kind) {
        return 0;
    }
    switch (left->kind) {
    case VAL_FUEL:
        return memcmp(&left->as.float_value, &right->as.float_value, sizeof(double)) == 0;
    case VAL_CONVOY:
        return left->as.string->length == right->as.string->length
               && memcmp(left->as.string->text, right->as.string->text, left->as.string->length) == 0;
    case VAL_RPM: case VAL_CAR: case VAL_IGNITION:
        return left->as.int_value == right->as.int_value;
    default:
        return 0;
    }
}

int vm_add_constant(VmProgram *program, Value value)
{
    for (int index = 0; index < program->constant_count; index++) {
        if (same_constant(&program->constants[index], &value)) {
            return index;
        }
    }
    if (program->constant_count == program->constant_capacity) {
        program->constant_capacity = program->constant_capacity == 0 ? 16 : program->constant_capacity * 2;
        program->constants = xrealloc(program->constants, sizeof(Value) * (size_t)program->constant_capacity);
    }
    program->constants[program->constant_count] = value;
    return program->constant_count++;
}

int vm_add_string_constant(VmProgram *program, const char *text, size_t length)
{
    Value value;
    for (int index = 0; index < program->constant_count; index++) {
        const Value *old = &program->constants[index];
        if (old->kind == VAL_CONVOY && old->as.string->length == length
            && (length == 0 || memcmp(old->as.string->text, text, length) == 0)) {
            return index;
        }
    }
    value.kind = VAL_CONVOY;
    value.as.string = new_string(&program->strings, text, length);
    return vm_add_constant(program, value);
}

void vm_emit(VmFunction *function, VmInstr instr)
{
    if (function->count == function->capacity) {
        function->capacity = function->capacity == 0 ? 32 : function->capacity * 2;
        function->code = xrealloc(function->code, sizeof(VmInstr) * (size_t)function->capacity);
    }
    function->code[function->count++] = instr;
}

void vm_program_free(VmProgram *program)
{
    if (program == NULL) {
        return;
    }
    for (int index = 0; index < program->function_count; index++) {
        free(program->functions[index].name);
        free(program->functions[index].code);
    }
    free(program->functions);
    free(program->constants);
    while (program->strings != NULL) {
        VmString *next = program->strings->next;
        free(program->strings);
        program->strings = next;
    }
    free(program);
}

/* ---- printing ----------------------------------------------------------------- */

/* Appends text to a fixed buffer without overflowing it. */
static size_t append(char *text, size_t size, size_t used, const char *piece)
{
    if (used < size) {
        used += (size_t)snprintf(text + used, size - used, "%s", piece);
    }
    return used;
}

void vm_format_constant(const Value *value, char *text, size_t size)
{
    switch (value->kind) {
    case VAL_RPM:
        snprintf(text, size, "%ld", (long)value->as.int_value);
        break;
    case VAL_FUEL:
        tac_format_fuel(value->as.float_value, text, size);
        break;
    case VAL_IGNITION:
        snprintf(text, size, "%s", value->as.int_value ? "on" : "off");
        break;
    case VAL_CAR:
    case VAL_CONVOY: {
        /* shown like a source literal; a convoy is cut after 24 characters */
        char quote = value->kind == VAL_CAR ? '\'' : '"';
        const unsigned char single = (unsigned char)value->as.int_value;
        const unsigned char *chars = value->kind == VAL_CAR ? &single
                                                              : (const unsigned char *)value->as.string->text;
        size_t length = value->kind == VAL_CAR ? 1 : value->as.string->length;
        size_t used = (size_t)snprintf(text, size, "%c", quote);
        size_t shown = 0;
        char piece[8];
        while (shown < length && shown < 24 && used + 9 < size) {
            unsigned char character = chars[shown++];
            if (character == '\n') snprintf(piece, sizeof piece, "\\n");
            else if (character == '\t') snprintf(piece, sizeof piece, "\\t");
            else if (character == '\r') snprintf(piece, sizeof piece, "\\r");
            else if (character == '\0') snprintf(piece, sizeof piece, "\\0");
            else if (character == '\\') snprintf(piece, sizeof piece, "\\\\");
            else if (character == (unsigned char)quote) snprintf(piece, sizeof piece, "\\%c", quote);
            else if (character < 32 || character >= 127) snprintf(piece, sizeof piece, "\\x%02X", (unsigned)character);
            else snprintf(piece, sizeof piece, "%c", (char)character);
            used = append(text, size, used, piece);
        }
        if (shown < length) {
            used = append(text, size, used, "...");
        }
        snprintf(piece, sizeof piece, "%c", quote);
        append(text, size, used, piece);
        break;
    }
    default:
        snprintf(text, size, "?");
        break;
    }
}

void vm_format(const VmProgram *program, const VmInstr *instr, char *text, size_t size)
{
    char constant[96];
    const char *name = vm_op_name(instr->op);
    switch (instr->op) {
    case VM_LDC:
        vm_format_constant(&program->constants[instr->imm], constant, sizeof constant);
        snprintf(text, size, "%-7s R%d, %s", name, instr->dst, constant);
        break;
    case VM_LD:
        snprintf(text, size, "%-7s R%d, [fp+%d]", name, instr->dst, (int)instr->imm);
        break;
    case VM_LDG:
        snprintf(text, size, "%-7s R%d, [g+%d]", name, instr->dst, (int)instr->imm);
        break;
    case VM_ST:
        snprintf(text, size, "%-7s [fp+%d], R%d", name, (int)instr->imm, instr->src_a);
        break;
    case VM_STG:
        snprintf(text, size, "%-7s [g+%d], R%d", name, (int)instr->imm, instr->src_a);
        break;
    case VM_MOV: case VM_NEG: case VM_FNEG: case VM_NOT:
    case VM_ITOF: case VM_FTOI: case VM_CTOI: case VM_ITOC:
        snprintf(text, size, "%-7s R%d, R%d", name, instr->dst, instr->src_a);
        break;
    case VM_ADDI: case VM_SUBI: case VM_MULI:
        snprintf(text, size, "%-7s R%d, R%d, #%ld", name, instr->dst, instr->src_a, (long)instr->imm);
        break;
    case VM_JMP:
        snprintf(text, size, "%-7s %d", name, (int)instr->imm);
        break;
    case VM_BLT: case VM_BLE: case VM_BGT: case VM_BGE: case VM_BEQ: case VM_BNE:
        snprintf(text, size, "%-7s R%d, R%d, %d", name, instr->src_a, instr->src_b, (int)instr->imm);
        break;
    case VM_BT: case VM_BF:
        snprintf(text, size, "%-7s R%d, %d", name, instr->src_a, (int)instr->imm);
        break;
    case VM_ANEW:
        snprintf(text, size, "%-7s [fp+%d], %d x %s", name, (int)instr->imm, instr->src_b,
                 ast_type_name(instr->type));
        break;
    case VM_ANEWG:
        snprintf(text, size, "%-7s [g+%d], %d x %s", name, (int)instr->imm, instr->src_b,
                 ast_type_name(instr->type));
        break;
    case VM_ALD:
        snprintf(text, size, "%-7s R%d, R%d[R%d]", name, instr->dst, instr->src_a, instr->src_b);
        break;
    case VM_AST:
        snprintf(text, size, "%-7s R%d[R%d], R%d", name, instr->src_a, instr->src_b, instr->dst);
        break;
    case VM_ARG: case VM_PRINT:
        snprintf(text, size, "%-7s R%d", name, instr->src_a);
        break;
    case VM_CALL:
        if (instr->dst >= 0) {
            snprintf(text, size, "%-7s R%d, %s, %d", name, instr->dst,
                     program->functions[instr->imm].name, instr->src_b);
        } else {
            snprintf(text, size, "%-7s %s, %d", name, program->functions[instr->imm].name, instr->src_b);
        }
        break;
    case VM_RET:
        if (instr->src_a >= 0) {
            snprintf(text, size, "%-7s R%d", name, instr->src_a);
        } else {
            snprintf(text, size, "%s", name);
        }
        break;
    case VM_READ:
        snprintf(text, size, "%-7s R%d, %s", name, instr->dst, ast_type_name(instr->type));
        break;
    case VM_PRINTLN: case VM_HALT:
        snprintf(text, size, "%s", name);
        break;
    default: /* three-register operations */
        snprintf(text, size, "%-7s R%d, R%d, R%d", name, instr->dst, instr->src_a, instr->src_b);
        break;
    }
}

/* ---- execution ------------------------------------------------------------------ */

typedef struct {
    const VmFunction *function;
    int pc;               /* next instruction */
    Value *slots;
    VmArray *owned;       /* arrays created by this activation */
    long serial;          /* unique activation number (array ownership) */
    int result_register;  /* caller's CALL destination, or -1 */
} Frame;

typedef struct {
    const VmProgram *program;
    Value registers[VM_REGISTER_COUNT];
    Value *globals;
    VmArray *global_arrays;
    Frame frames[VM_MAX_CALL_DEPTH + 2]; /* $start + 1000 TORQUE calls + 1 */
    int depth;            /* number of active frames */
    long next_serial;
    Value *arguments;     /* pushed by ARG, taken by CALL */
    int argument_count;
    int argument_capacity;
    VmString *strings;    /* convoys created at run time */
    const VmString *empty;/* the one "" used as the default convoy */
    int failed;
} Machine;

/* Reports a run-time error at the instruction's position and stops the VM. */
static void runtime_error(Machine *machine, const VmInstr *instr, const char *format, const char *detail)
{
    char message[256];
    snprintf(message, sizeof message, format, detail);
    diag_error(PHASE_RUN, instr->line, instr->column, "%s", message);
    machine->failed = 1;
}

/* 32-bit two's-complement wrap-around without relying on implementation-
 * defined unsigned-to-signed conversion (LANGUAGE_SPEC §4.3). */
static int32_t wrap(uint32_t bits)
{
    if (bits <= (uint32_t)INT32_MAX) {
        return (int32_t)bits;
    }
    return (int32_t)(bits - (uint32_t)INT32_MAX - 1u) + INT32_MIN;
}

static Value make_int(ValueKind kind, int32_t number)
{
    Value value;
    value.kind = kind;
    value.as.int_value = number;
    return value;
}

static Value make_float(double number)
{
    Value value;
    value.kind = VAL_FUEL;
    value.as.float_value = number;
    return value;
}

static Value make_string(Machine *machine, const char *text, size_t length)
{
    Value value;
    value.kind = VAL_CONVOY;
    value.as.string = new_string(&machine->strings, text, length);
    return value;
}

/* The default value of a type (LANGUAGE_SPEC §3). */
static Value default_value(Machine *machine, BaseType type)
{
    switch (type) {
    case TYPE_FUEL: return make_float(0.0);
    case TYPE_CAR: return make_int(VAL_CAR, 0);
    case TYPE_IGNITION: return make_int(VAL_IGNITION, 0);
    case TYPE_CONVOY: {
        Value value;
        if (machine->empty == NULL) {
            machine->empty = new_string(&machine->strings, "", 0);
        }
        value.kind = VAL_CONVOY;
        value.as.string = machine->empty;
        return value;
    }
    default: return make_int(VAL_RPM, 0);
    }
}

/* Integer arithmetic with the spec's semantics: wrap-around, truncating
 * division, INT_MIN / -1 = INT_MIN, INT_MIN % -1 = 0. Returns 0 on
 * division by zero. */
static int int_arithmetic(VmOp op, int32_t left, int32_t right, int32_t *result)
{
    switch (op) {
    case VM_ADD: case VM_ADDI: *result = wrap((uint32_t)left + (uint32_t)right); return 1;
    case VM_SUB: case VM_SUBI: *result = wrap((uint32_t)left - (uint32_t)right); return 1;
    case VM_MUL: case VM_MULI: *result = wrap((uint32_t)left * (uint32_t)right); return 1;
    case VM_DIV:
        if (right == 0) return 0;
        *result = (left == INT32_MIN && right == -1) ? INT32_MIN : left / right;
        return 1;
    case VM_MOD:
        if (right == 0) return 0;
        *result = (right == -1) ? 0 : left % right;
        return 1;
    default:
        *result = 0;
        return 1;
    }
}

/* Compares two values of the same type; fuel follows IEEE (every
 * comparison with NaN is false except !=); convoys compare their contents. */
static int compare(VmOp op, const Value *left, const Value *right)
{
    int less, equal;
    if (left->kind == VAL_FUEL) {
        double a = left->as.float_value, b = right->as.float_value;
        switch (op) {
        case VM_CLT: case VM_BLT: return a < b;
        case VM_CLE: case VM_BLE: return a <= b;
        case VM_CGT: case VM_BGT: return a > b;
        case VM_CGE: case VM_BGE: return a >= b;
        case VM_CEQ: case VM_BEQ: return a == b;
        default: return a != b;
        }
    }
    if (left->kind == VAL_CONVOY) {
        const VmString *a = left->as.string, *b = right->as.string;
        equal = a->length == b->length && memcmp(a->text, b->text, a->length) == 0;
        less = 0; /* convoys are only compared with == and != (spec §4.2) */
    } else {
        equal = left->as.int_value == right->as.int_value;
        less = left->as.int_value < right->as.int_value;
    }
    switch (op) {
    case VM_CLT: case VM_BLT: return less;
    case VM_CLE: case VM_BLE: return less || equal;
    case VM_CGT: case VM_BGT: return !less && !equal;
    case VM_CGE: case VM_BGE: return !less;
    case VM_CEQ: case VM_BEQ: return equal;
    default: return !equal;
    }
}

/* honk's print formats (LANGUAGE_SPEC §7.9). */
static void print_value(const Value *value)
{
    char text[64];
    switch (value->kind) {
    case VAL_RPM:
        printf("%ld", (long)value->as.int_value);
        break;
    case VAL_FUEL: {
        double number = value->as.float_value;
        if (isnan(number)) {
            fputs("nan", stdout);
        } else if (isinf(number)) {
            fputs(number > 0 ? "inf" : "-inf", stdout);
        } else {
            snprintf(text, sizeof text, "%.6g", number);
            if (strspn(text, "-0123456789") == strlen(text)) {
                strcat(text, ".0");
            }
            fputs(text, stdout);
        }
        break;
    }
    case VAL_CAR:
        if (value->as.int_value != 0) {
            putchar(value->as.int_value);
        }
        break;
    case VAL_CONVOY:
        fwrite(value->as.string->text, 1, value->as.string->length, stdout);
        break;
    case VAL_IGNITION:
        fputs(value->as.int_value ? "on" : "off", stdout);
        break;
    default:
        break;
    }
}

/* ---- input (refuel, LANGUAGE_SPEC §7.10) ---------------------------------------- */

static void skip_whitespace(void)
{
    int character;
    do {
        character = getchar();
    } while (character != EOF && isspace(character));
    if (character != EOF) {
        ungetc(character, stdin);
    }
}

/* Reads the next whitespace-delimited word into buffer (the buffer grows
 * as needed, so a word of any length is read whole). Returns 0 at end of
 * input. */
static int read_word(StrBuf *buffer)
{
    int character;
    skip_whitespace();
    character = getchar();
    if (character == EOF) {
        return 0;
    }
    while (character != EOF && !isspace(character)) {
        strbuf_push(buffer, (char)character);
        character = getchar();
    }
    if (character != EOF) {
        ungetc(character, stdin);
    }
    return 1;
}

/* -?[0-9]+ that fits in 32 bits. */
static int parse_rpm(const char *text, int32_t *result)
{
    int negative = text[0] == '-';
    const char *digits = text + negative;
    int64_t value = 0;
    if (*digits == '\0') {
        return 0;
    }
    for (const char *scan = digits; *scan != '\0'; scan++) {
        if (!isdigit((unsigned char)*scan)) {
            return 0;
        }
        value = value * 10 + (*scan - '0');
        if (value > (int64_t)INT32_MAX + 1) {
            return 0;
        }
    }
    if (negative) {
        value = -value;
    }
    if (value > INT32_MAX || value < INT32_MIN) {
        return 0;
    }
    *result = (int32_t)value;
    return 1;
}

/* -?[0-9]+(\.[0-9]+)? */
static int parse_fuel(const char *text, double *result)
{
    const char *scan = text + (text[0] == '-');
    if (!isdigit((unsigned char)*scan)) {
        return 0;
    }
    while (isdigit((unsigned char)*scan)) {
        scan++;
    }
    if (*scan == '.') {
        scan++;
        if (!isdigit((unsigned char)*scan)) {
            return 0;
        }
        while (isdigit((unsigned char)*scan)) {
            scan++;
        }
    }
    if (*scan != '\0') {
        return 0;
    }
    *result = strtod(text, NULL);
    return 1;
}

/* Executes READ: one value of the given type from standard input. */
static int read_value(Machine *machine, const VmInstr *instr, Value *result)
{
    StrBuf word;
    const char *type_name = ast_type_name(instr->type);
    int ok = 1;
    strbuf_init(&word);
    fflush(stdout);
    if (instr->type == TYPE_CONVOY) {
        int character;
        skip_whitespace();
        character = getchar();
        if (character == EOF) {
            ok = 0;
        }
        while (character != EOF && character != '\n') {
            strbuf_push(&word, (char)character);
            character = getchar();
        }
        if (ok) {
            if (word.length > 0 && word.data[word.length - 1] == '\r') {
                word.data[--word.length] = '\0';
            }
            *result = make_string(machine, word.data, word.length);
        }
    } else if (instr->type == TYPE_CAR) {
        int character;
        skip_whitespace();
        character = getchar();
        if (character == EOF) {
            ok = 0;
        } else {
            *result = make_int(VAL_CAR, (unsigned char)character);
        }
    } else if (!read_word(&word)) {
        ok = 0;
    } else {
        int32_t number = 0;
        double real = 0.0;
        int valid;
        switch (instr->type) {
        case TYPE_RPM:
            valid = parse_rpm(word.data, &number);
            *result = make_int(VAL_RPM, number);
            break;
        case TYPE_FUEL:
            valid = parse_fuel(word.data, &real);
            *result = make_float(real);
            break;
        default: /* ignition */
            valid = strcmp(word.data, "on") == 0 || strcmp(word.data, "off") == 0;
            *result = make_int(VAL_IGNITION, strcmp(word.data, "on") == 0);
            break;
        }
        if (!valid) {
            char message[160];
            snprintf(message, sizeof message, "invalid input for %s: '%.40s%s'", type_name, word.data,
                     word.length > 40 ? "..." : "");
            runtime_error(machine, instr, "%s", message);
            strbuf_free(&word);
            return 0;
        }
    }
    strbuf_free(&word);
    if (!ok) {
        runtime_error(machine, instr, "end of input: expected a %s value", type_name);
        return 0;
    }
    return 1;
}

/* ---- frames and arrays ------------------------------------------------------- */

static void free_arrays(VmArray *array)
{
    while (array != NULL) {
        VmArray *next = array->next_owned;
        free(array->elements);
        free(array);
        array = next;
    }
}

/* ANEW: a declaration of an array (re)creates it with every element set to
 * the default. If the slot already holds an array this activation created
 * (the declaration runs again, e.g. in a loop), it is reset in place. */
static void new_array(Machine *machine, Value *slot, int32_t length, BaseType type, long owner,
                      VmArray **owned_list)
{
    VmArray *array;
    if (slot->kind == VAL_ARRAY && slot->as.array->owner == owner && slot->as.array->length == length) {
        array = slot->as.array;
    } else {
        array = xmalloc(sizeof *array);
        array->owner = owner;
        array->length = length;
        array->elements = xmalloc(sizeof(Value) * (size_t)length);
        array->next_owned = *owned_list;
        *owned_list = array;
    }
    for (int32_t index = 0; index < length; index++) {
        array->elements[index] = default_value(machine, type);
    }
    slot->kind = VAL_ARRAY;
    slot->as.array = array;
}

/* Starts an activation of function `callee` with the last `count` pushed
 * arguments as its first slots. Returns 0 on stack overflow. */
static int push_frame(Machine *machine, int callee, int count, int result_register)
{
    const VmFunction *function = &machine->program->functions[callee];
    Frame *frame;
    if (machine->depth > VM_MAX_CALL_DEPTH) { /* frames[0] is $start, not a TORQUE call */
        return 0;
    }
    frame = &machine->frames[machine->depth++];
    frame->function = function;
    frame->pc = 0;
    frame->slots = xcalloc((size_t)(function->slot_count > 0 ? function->slot_count : 1), sizeof(Value));
    frame->owned = NULL;
    frame->serial = machine->next_serial++;
    frame->result_register = result_register;
    for (int index = 0; index < count; index++) {
        frame->slots[index] = machine->arguments[machine->argument_count - count + index];
    }
    machine->argument_count -= count;
    return 1;
}

static void pop_frame(Machine *machine)
{
    Frame *frame = &machine->frames[--machine->depth];
    free_arrays(frame->owned);
    free(frame->slots);
}

/* Bounds check of an array access; reports the error. */
static int check_index(Machine *machine, const VmInstr *instr, const Value *array, const Value *index)
{
    if (index->as.int_value < 0 || index->as.int_value >= array->as.array->length) {
        char detail[96];
        snprintf(detail, sizeof detail, "array index %ld is out of bounds (size %ld)",
                 (long)index->as.int_value, (long)array->as.array->length);
        runtime_error(machine, instr, "%s", detail);
        return 0;
    }
    return 1;
}

/* Executes one instruction of the current frame. */
static void step(Machine *machine)
{
    Frame *frame = &machine->frames[machine->depth - 1];
    const VmInstr *instr;
    if (frame->pc >= frame->function->count) {
        /* safety net: running past the last instruction is a return */
        pop_frame(machine);
        return;
    }
    instr = &frame->function->code[frame->pc++];
    Value *reg = machine->registers;
    const Value *a = instr->src_a >= 0 ? &reg[instr->src_a] : NULL;
    const Value *b = (instr->src_b >= 0 && instr->op != VM_CALL && instr->op != VM_ANEW && instr->op != VM_ANEWG)
                         ? &reg[instr->src_b] : NULL;
    int32_t number;
    switch (instr->op) {
    case VM_LDC: reg[instr->dst] = machine->program->constants[instr->imm]; break;
    case VM_LD: reg[instr->dst] = frame->slots[instr->imm]; break;
    case VM_LDG: reg[instr->dst] = machine->globals[instr->imm]; break;
    case VM_ST: frame->slots[instr->imm] = *a; break;
    case VM_STG: machine->globals[instr->imm] = *a; break;
    case VM_MOV: reg[instr->dst] = *a; break;
    case VM_ADD: case VM_SUB: case VM_MUL: case VM_DIV: case VM_MOD:
        if (!int_arithmetic(instr->op, a->as.int_value, b->as.int_value, &number)) {
            runtime_error(machine, instr, "%s", "division by zero");
            return;
        }
        reg[instr->dst] = make_int(VAL_RPM, number);
        break;
    case VM_ADDI: case VM_SUBI: case VM_MULI:
        int_arithmetic(instr->op, a->as.int_value, instr->imm, &number);
        reg[instr->dst] = make_int(VAL_RPM, number);
        break;
    case VM_NEG: reg[instr->dst] = make_int(VAL_RPM, wrap(0u - (uint32_t)a->as.int_value)); break;
    case VM_FADD: reg[instr->dst] = make_float(a->as.float_value + b->as.float_value); break;
    case VM_FSUB: reg[instr->dst] = make_float(a->as.float_value - b->as.float_value); break;
    case VM_FMUL: reg[instr->dst] = make_float(a->as.float_value * b->as.float_value); break;
    case VM_FDIV:
        if (b->as.float_value == 0.0) {
            runtime_error(machine, instr, "%s", "division by zero");
            return;
        }
        reg[instr->dst] = make_float(a->as.float_value / b->as.float_value);
        break;
    case VM_FNEG: reg[instr->dst] = make_float(-a->as.float_value); break;
    case VM_CAT: {
        size_t length = a->as.string->length + b->as.string->length;
        Value joined;
        char *text = xmalloc(length + 1);
        memcpy(text, a->as.string->text, a->as.string->length);
        memcpy(text + a->as.string->length, b->as.string->text, b->as.string->length);
        joined = make_string(machine, text, length);
        free(text);
        reg[instr->dst] = joined;
        break;
    }
    case VM_NOT: reg[instr->dst] = make_int(VAL_IGNITION, !a->as.int_value); break;
    case VM_ITOF: reg[instr->dst] = make_float((double)a->as.int_value); break;
    case VM_FTOI: {
        double truncated = trunc(a->as.float_value);
        if (isnan(truncated) || truncated < (double)INT32_MIN || truncated > (double)INT32_MAX) {
            char value_text[40];
            if (isnan(truncated)) snprintf(value_text, sizeof value_text, "nan");
            else if (isinf(truncated)) snprintf(value_text, sizeof value_text, truncated > 0 ? "inf" : "-inf");
            else tac_format_fuel(a->as.float_value, value_text, sizeof value_text);
            runtime_error(machine, instr, "rpm(%s) is out of range", value_text);
            return;
        }
        reg[instr->dst] = make_int(VAL_RPM, (int32_t)truncated);
        break;
    }
    case VM_CTOI: reg[instr->dst] = make_int(VAL_RPM, a->as.int_value); break;
    case VM_ITOC:
        if (a->as.int_value < 0 || a->as.int_value > 255) {
            char value_text[16];
            snprintf(value_text, sizeof value_text, "%ld", (long)a->as.int_value);
            runtime_error(machine, instr, "car(%s) is out of range (0..255)", value_text);
            return;
        }
        reg[instr->dst] = make_int(VAL_CAR, a->as.int_value);
        break;
    case VM_CLT: case VM_CLE: case VM_CGT: case VM_CGE: case VM_CEQ: case VM_CNE:
        reg[instr->dst] = make_int(VAL_IGNITION, compare(instr->op, a, b));
        break;
    case VM_JMP: frame->pc = instr->imm; break;
    case VM_BLT: case VM_BLE: case VM_BGT: case VM_BGE: case VM_BEQ: case VM_BNE:
        if (compare(instr->op, a, b)) {
            frame->pc = instr->imm;
        }
        break;
    case VM_BT: if (a->as.int_value) frame->pc = instr->imm; break;
    case VM_BF: if (!a->as.int_value) frame->pc = instr->imm; break;
    case VM_ANEW:
        new_array(machine, &frame->slots[instr->imm], instr->src_b, instr->type, frame->serial, &frame->owned);
        break;
    case VM_ANEWG:
        new_array(machine, &machine->globals[instr->imm], instr->src_b, instr->type, -1, &machine->global_arrays);
        break;
    case VM_ALD:
        if (!check_index(machine, instr, a, b)) return;
        reg[instr->dst] = a->as.array->elements[b->as.int_value];
        break;
    case VM_AST:
        if (!check_index(machine, instr, a, b)) return;
        a->as.array->elements[b->as.int_value] = reg[instr->dst];
        break;
    case VM_ARG:
        if (machine->argument_count == machine->argument_capacity) {
            machine->argument_capacity = machine->argument_capacity == 0 ? 16 : machine->argument_capacity * 2;
            machine->arguments = xrealloc(machine->arguments, sizeof(Value) * (size_t)machine->argument_capacity);
        }
        machine->arguments[machine->argument_count++] = *a;
        break;
    case VM_CALL:
        if (!push_frame(machine, instr->imm, instr->src_b, instr->dst)) {
            char limit[16];
            snprintf(limit, sizeof limit, "%d", VM_MAX_CALL_DEPTH);
            runtime_error(machine, instr, "stack overflow: more than %s active function calls", limit);
        }
        break;
    case VM_RET: {
        Value result = a != NULL ? *a : make_int(VAL_NONE, 0);
        int target = frame->result_register;
        pop_frame(machine);
        if (target >= 0) {
            reg[target] = result;
        }
        break;
    }
    case VM_PRINT: print_value(a); break;
    case VM_PRINTLN: putchar('\n'); break;
    case VM_READ: {
        Value value;
        if (read_value(machine, instr, &value)) {
            reg[instr->dst] = value;
        }
        break;
    }
    case VM_HALT:
    case VM_OP_COUNT:
        while (machine->depth > 0) {
            pop_frame(machine);
        }
        break;
    }
}

int vm_run(const VmProgram *program)
{
    Machine *machine = xcalloc(1, sizeof *machine);
    int result;
    machine->program = program;
    machine->globals = xcalloc((size_t)(program->global_count > 0 ? program->global_count : 1), sizeof(Value));
    push_frame(machine, 0, 0, -1);
    while (machine->depth > 0 && !machine->failed) {
        step(machine);
    }
    fflush(stdout);
    result = machine->failed ? EXIT_RUNTIME_ERROR : EXIT_OK;
    while (machine->depth > 0) {
        pop_frame(machine);
    }
    free_arrays(machine->global_arrays);
    free(machine->globals);
    free(machine->arguments);
    while (machine->strings != NULL) {
        VmString *next = machine->strings->next;
        free(machine->strings);
        machine->strings = next;
    }
    free(machine);
    return result;
}
