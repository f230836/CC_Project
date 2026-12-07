/*
 * codegen.c — Phase 7: from TAC to TORQUE VM code (see codegen.h and
 * docs/phase7_target.md).
 */
#include "codegen.h"

#include "cfg.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>

/* State of the translation of one function. */
typedef struct {
    VmProgram *program;
    const TacProgram *tac;
    const TacFunction *function;
    VmFunction *out;
    FunctionReport *report;
    RegAlloc ra;
    Symbol **variables;     /* the named variables the function uses */
    int variable_count;
    int *constant_value;    /* constant-pool index -> value id (-1: not used here) */
    int constant_limit;
    int value_count;
    int *label_at;          /* label number -> VM instruction index */
} Gen;

/* ---- values: variables, temporaries and constants ------------------------- */

/* The constant-pool entry of a TAC constant. */
static int pool_index(Gen *gen, const Operand *operand)
{
    Value value;
    memset(&value, 0, sizeof value);
    switch (operand->type) {
    case TYPE_FUEL:
        value.kind = VAL_FUEL;
        value.as.float_value = operand->value.float_value;
        break;
    case TYPE_CAR:
        value.kind = VAL_CAR;
        value.as.int_value = operand->value.char_value;
        break;
    case TYPE_IGNITION:
        value.kind = VAL_IGNITION;
        value.as.int_value = operand->value.bool_value != 0;
        break;
    case TYPE_CONVOY:
        return vm_add_string_constant(gen->program, gen->tac->strings[operand->string_index],
                                      gen->tac->string_lengths[operand->string_index]);
    default:
        value.kind = VAL_RPM;
        value.as.int_value = operand->value.int_value;
        break;
    }
    return vm_add_constant(gen->program, value);
}

/* The value id of a variable (its position in gen->variables), or -1. */
static int variable_index(const Gen *gen, const Symbol *symbol)
{
    for (int index = 0; index < gen->variable_count; index++) {
        if (gen->variables[index] == symbol) {
            return index;
        }
    }
    return -1;
}

/* The value id of an operand (variable, temporary or constant), or -1. */
static int value_of(Gen *gen, const Operand *operand)
{
    switch (operand->kind) {
    case OPD_VAR:
        return variable_index(gen, operand->symbol);
    case OPD_TEMP:
        return gen->variable_count + operand->number - 1;
    case OPD_CONST: {
        int pool = pool_index(gen, operand);
        return pool < gen->constant_limit ? gen->constant_value[pool] : -1;
    }
    default:
        return -1;
    }
}

/* The operands an instruction reads (uses) and the one it writes (def), as
 * value ids (-1 where there is none). */
static void uses_and_def(Gen *gen, const TacInstr *instr, int uses[3], int *def)
{
    uses[0] = uses[1] = uses[2] = -1;
    *def = -1;
    switch (instr->op) {
    case TAC_LABEL: case TAC_GOTO: case TAC_PRINTLN: case TAC_NOP: case TAC_OP_COUNT:
        return;
    case TAC_ARRAY_DECL:
        *def = value_of(gen, &instr->result);
        return;
    case TAC_INDEX_STORE:
        uses[0] = value_of(gen, &instr->result);
        uses[1] = value_of(gen, &instr->arg1);
        uses[2] = value_of(gen, &instr->arg2);
        return;
    case TAC_CALL:
        if (instr->result.kind != OPD_NONE) {
            *def = value_of(gen, &instr->result);
        }
        return;
    case TAC_READ:
        *def = value_of(gen, &instr->result);
        return;
    default:
        uses[0] = value_of(gen, &instr->arg1);
        uses[1] = value_of(gen, &instr->arg2);
        if (tac_defines_result(instr)) {
            *def = value_of(gen, &instr->result);
        }
        return;
    }
}

/* A constant operand that is a run-time value (slot 0 result, 1 arg1,
 * 2 arg2); an array size and a call's argument count are not. */
static int is_value_constant(const TacInstr *instr, int slot)
{
    return !(instr->op == TAC_ARRAY_DECL && slot == 1) && !(instr->op == TAC_CALL && slot == 2);
}

/* Collects the variables and constants of the function and fills in the
 * home of every value (address descriptor at the start of a block). */
static void collect_values(Gen *gen, const Cfg *cfg)
{
    const TacFunction *function = gen->function;
    int *first_block;
    int capacity = 8;
    gen->variables = xmalloc(sizeof(Symbol *) * (size_t)capacity);
    for (int index = 0; index < function->count; index++) {
        const TacInstr *instr = &function->code[index];
        const Operand *operands[3] = { &instr->result, &instr->arg1, &instr->arg2 };
        for (int slot = 0; slot < 3; slot++) {
            if (operands[slot]->kind == OPD_VAR && variable_index(gen, operands[slot]->symbol) < 0) {
                if (gen->variable_count == capacity) {
                    capacity *= 2;
                    gen->variables = xrealloc(gen->variables, sizeof(Symbol *) * (size_t)capacity);
                }
                gen->variables[gen->variable_count++] = operands[slot]->symbol;
            } else if (operands[slot]->kind == OPD_CONST && is_value_constant(instr, slot)) {
                pool_index(gen, operands[slot]);
            }
        }
    }
    /* constant-pool entries used by this function become values too */
    gen->constant_limit = gen->program->constant_count;
    gen->constant_value = xmalloc(sizeof(int) * (size_t)(gen->constant_limit > 0 ? gen->constant_limit : 1));
    for (int index = 0; index < gen->constant_limit; index++) {
        gen->constant_value[index] = -1;
    }
    gen->value_count = gen->variable_count + function->temp_count;
    for (int index = 0; index < function->count; index++) {
        const TacInstr *instr = &function->code[index];
        const Operand *operands[3] = { &instr->result, &instr->arg1, &instr->arg2 };
        for (int slot = 0; slot < 3; slot++) {
            if (operands[slot]->kind == OPD_CONST && is_value_constant(instr, slot)) {
                int pool = pool_index(gen, operands[slot]);
                if (gen->constant_value[pool] < 0) {
                    gen->constant_value[pool] = gen->value_count++;
                }
            }
        }
    }
    ra_init(&gen->ra, gen->out, gen->tac, function, gen->value_count, &gen->report->spills);
    for (int index = 0; index < gen->variable_count; index++) {
        RaValue *value = &gen->ra.values[index];
        const Symbol *symbol = gen->variables[index];
        value->operand.kind = OPD_VAR;
        value->operand.symbol = gen->variables[index];
        value->home = symbol->kind == SYM_GLOBAL ? HOME_GLOBAL : HOME_FRAME;
        value->slot = symbol->offset;
        value->live_out = 1;
    }
    for (int number = 1; number <= function->temp_count; number++) {
        RaValue *value = &gen->ra.values[gen->variable_count + number - 1];
        value->operand.kind = OPD_TEMP;
        value->operand.number = number;
        value->home = HOME_FRAME;
        value->slot = function->frame_size + number - 1;
    }
    for (int pool = 0; pool < gen->constant_limit; pool++) {
        if (gen->constant_value[pool] >= 0) {
            RaValue *value = &gen->ra.values[gen->constant_value[pool]];
            value->home = HOME_CONST;
            value->slot = pool;
            value->operand.kind = OPD_CONST;
        }
    }
    /* constants: the operand text is taken from their first use */
    for (int index = 0; index < function->count; index++) {
        const TacInstr *instr = &function->code[index];
        const Operand *operands[2] = { &instr->arg1, &instr->arg2 };
        for (int slot = 0; slot < 2; slot++) {
            int value = operands[slot]->kind == OPD_CONST && is_value_constant(instr, slot + 1)
                            ? value_of(gen, operands[slot]) : -1;
            if (value >= 0) {
                gen->ra.values[value].operand = *operands[slot];
            }
        }
    }
    for (int value = 0; value < gen->value_count; value++) {
        gen->ra.values[value].in_memory = 1;
        gen->ra.values[value].next_use = RA_NO_USE;
    }
    /* a temporary used in more than one block must be kept in its home */
    first_block = xmalloc(sizeof(int) * (size_t)(function->temp_count + 1));
    for (int number = 0; number <= function->temp_count; number++) {
        first_block[number] = -1;
    }
    for (int index = 0; index < function->count; index++) {
        const TacInstr *instr = &function->code[index];
        const Operand *operands[3] = { &instr->result, &instr->arg1, &instr->arg2 };
        for (int slot = 0; slot < 3; slot++) {
            if (operands[slot]->kind == OPD_TEMP) {
                int number = operands[slot]->number;
                if (first_block[number] < 0) {
                    first_block[number] = cfg->block_of[index];
                } else if (first_block[number] != cfg->block_of[index]) {
                    gen->ra.values[gen->variable_count + number - 1].live_out = 1;
                }
            }
        }
    }
    free(first_block);
}

/* ---- DAG-based ordering: Sethi-Ullman labelling of expression trees ---------- */

/* Pure instructions that can never fail, so evaluating them in another
 * order cannot change what the program does. */
static int is_pure(TacOp op)
{
    switch (op) {
    case TAC_ADD: case TAC_SUB: case TAC_MUL: case TAC_CONCAT:
    case TAC_LT: case TAC_LE: case TAC_GT: case TAC_GE: case TAC_EQ: case TAC_NE:
    case TAC_NEG: case TAC_NOT: case TAC_I2F: case TAC_C2I: case TAC_COPY:
        return 1;
    default:
        return 0;
    }
}

typedef struct {
    const TacFunction *function;
    int *internal;   /* instruction is an inner node of a tree (single-use temporary) */
    int *def_at;     /* temporary number -> defining instruction (or -1) */
    int *label;      /* Ershov number (registers needed), 0 = not computed */
    int run_first, run_last;
} Trees;

/* The child instruction that computes an operand inside the run, or -1. */
static int child_of(const Trees *trees, const Operand *operand)
{
    int at;
    if (operand->kind != OPD_TEMP) {
        return -1;
    }
    at = trees->def_at[operand->number];
    if (at < trees->run_first || at > trees->run_last || !trees->internal[at]) {
        return -1;
    }
    return at;
}

/* Sethi-Ullman (Ershov) number of the tree rooted at instruction `node`:
 * a leaf operand needs 1 register; two children with labels l1, l2 need
 * l1 + 1 if l1 == l2, else max(l1, l2). */
static int ershov(Trees *trees, int node)
{
    const TacInstr *instr = &trees->function->code[node];
    int left_child, right_child, left, right;
    if (trees->label[node] != 0) {
        return trees->label[node];
    }
    left_child = child_of(trees, &instr->arg1);
    right_child = child_of(trees, &instr->arg2);
    left = left_child >= 0 ? ershov(trees, left_child) : 1;
    right = instr->arg2.kind == OPD_NONE ? 0 : (right_child >= 0 ? ershov(trees, right_child) : 1);
    trees->label[node] = left == right ? left + 1 : (left > right ? left : right);
    return trees->label[node];
}

/* Appends the instructions of a tree to order[]: the child with the larger
 * label first (it needs more registers), then the other child, then the
 * node itself. */
static void emit_tree(Trees *trees, int node, int *order, int *count)
{
    const TacInstr *instr = &trees->function->code[node];
    int left = child_of(trees, &instr->arg1);
    int right = child_of(trees, &instr->arg2);
    if (left >= 0 && right >= 0 && ershov(trees, right) > ershov(trees, left)) {
        emit_tree(trees, right, order, count);
        emit_tree(trees, left, order, count);
    } else {
        if (left >= 0) emit_tree(trees, left, order, count);
        if (right >= 0) emit_tree(trees, right, order, count);
    }
    order[(*count)++] = node;
}

/* Fills order[first..last] with the block's instructions, each run of pure
 * instructions rearranged tree by tree in Sethi-Ullman order. */
static void order_block(Gen *gen, int first, int last, int *order, const int *use_count, const int *def_count,
                        const int *use_at, Trees *trees)
{
    const TacFunction *function = gen->function;
    int index = first;
    while (index <= last) {
        int run_last = index;
        int count = 0;
        if (!is_pure(function->code[index].op)) {
            order[index] = index;
            index++;
            continue;
        }
        /* a run: pure instructions, all but the last writing a temporary */
        while (run_last + 1 <= last && function->code[run_last].result.kind == OPD_TEMP
               && is_pure(function->code[run_last + 1].op)) {
            run_last++;
        }
        trees->run_first = index;
        trees->run_last = run_last;
        for (int at = index; at <= run_last; at++) {
            const Operand *result = &function->code[at].result;
            trees->internal[at] = result->kind == OPD_TEMP && def_count[result->number] == 1
                                  && use_count[result->number] == 1 && use_at[result->number] > at
                                  && use_at[result->number] <= run_last;
            trees->label[at] = 0;
        }
        for (int at = index; at <= run_last; at++) {
            if (!trees->internal[at]) {
                int start = count;
                int changed = 0;
                emit_tree(trees, at, order + index, &count);
                for (int position = start; position < count; position++) {
                    changed |= order[index + position] != index + position;
                }
                if (count - start >= 2) {
                    char text[200];
                    tac_format(gen->tac, function, &function->code[at], text, sizeof text);
                    gen->report->trees++;
                    if (changed) {
                        StrBuf list;
                        strbuf_init(&list);
                        for (int position = start; position < count; position++) {
                            char number[16];
                            snprintf(number, sizeof number, " #%d", order[index + position] + 1);
                            for (const char *scan = number; *scan != '\0'; scan++) {
                                strbuf_push(&list, *scan);
                            }
                        }
                        gen->report->reordered_trees++;
                        text_list_add(&gen->report->ordering,
                                      "tree of #%d (%s) needs %d registers; evaluated as%s", at + 1, text,
                                      ershov(trees, at), list.data);
                        strbuf_free(&list);
                    }
                }
            }
        }
        index = run_last + 1;
    }
}

/* ---- instruction selection ------------------------------------------------------- */

static void emit(Gen *gen, VmOp op, int dst, int src_a, int src_b, int32_t imm)
{
    VmInstr instr;
    memset(&instr, 0, sizeof instr);
    instr.op = op;
    instr.dst = dst;
    instr.src_a = src_a;
    instr.src_b = src_b;
    instr.imm = imm;
    instr.line = gen->ra.line;
    instr.column = gen->ra.column;
    instr.tac_index = gen->ra.tac_index;
    vm_emit(gen->out, instr);
}

/* After the instruction has read its operands: their next use is now the
 * one after this instruction. */
static void advance(Gen *gen, const int uses[3], const int next[3])
{
    for (int slot = 0; slot < 3; slot++) {
        if (uses[slot] >= 0) {
            gen->ra.values[uses[slot]].next_use = next[slot];
        }
    }
}

/* Instruction selection for a binary TAC operator: the rpm, fuel or
 * convoy VM instruction for the result type (pattern table, phase7_target §6). */
static VmOp arithmetic(TacOp op, BaseType type)
{
    int real = type == TYPE_FUEL;
    switch (op) {
    case TAC_ADD: return real ? VM_FADD : VM_ADD;
    case TAC_SUB: return real ? VM_FSUB : VM_SUB;
    case TAC_MUL: return real ? VM_FMUL : VM_MUL;
    case TAC_DIV: return real ? VM_FDIV : VM_DIV;
    case TAC_MOD: return VM_MOD;
    case TAC_CONCAT: return VM_CAT;
    case TAC_LT: return VM_CLT;
    case TAC_LE: return VM_CLE;
    case TAC_GT: return VM_CGT;
    case TAC_GE: return VM_CGE;
    case TAC_EQ: return VM_CEQ;
    default: return VM_CNE;
    }
}

/* The conditional-branch instruction (BLT ... BNE) for an "if relop" TAC jump. */
static VmOp branch(TacOp op)
{
    switch (op) {
    case TAC_IF_LT: return VM_BLT;
    case TAC_IF_LE: return VM_BLE;
    case TAC_IF_GT: return VM_BGT;
    case TAC_IF_GE: return VM_BGE;
    case TAC_IF_EQ: return VM_BEQ;
    default: return VM_BNE;
    }
}

/* The index of a function in the VM program, found by its mangled name. */
static int function_index(const Gen *gen, const char *name)
{
    for (int index = 0; index < gen->program->function_count; index++) {
        if (strcmp(gen->program->functions[index].name, name) == 0) {
            return index;
        }
    }
    return 0;
}

/* Instruction selection for one TAC instruction (pattern table of
 * docs/phase7_target.md §6), with registers from getReg. */
static void select_instruction(Gen *gen, const TacInstr *instr, const int uses[3], const int next[3], int def,
                               int def_next)
{
    RegAlloc *ra = &gen->ra;
    int left, right, target, value;
    switch (instr->op) {
    case TAC_ADD: case TAC_SUB: case TAC_MUL: case TAC_DIV: case TAC_MOD: case TAC_CONCAT:
    case TAC_LT: case TAC_LE: case TAC_GT: case TAC_GE: case TAC_EQ: case TAC_NE: {
        const Operand *first = &instr->arg1;
        const Operand *second = &instr->arg2;
        int first_value = uses[0], second_value = uses[1];
        int immediate = (instr->op == TAC_ADD || instr->op == TAC_SUB || instr->op == TAC_MUL)
                        && instr->result.type == TYPE_RPM;
        if (immediate && first->kind == OPD_CONST && second->kind != OPD_CONST && instr->op != TAC_SUB) {
            const Operand *swap = first;      /* x = 5 + y  ->  ADDI x, y, #5 */
            first = second;
            second = swap;
            first_value = uses[1];
            second_value = uses[0];
        }
        if (immediate && second->kind == OPD_CONST) {
            VmOp op = instr->op == TAC_ADD ? VM_ADDI : instr->op == TAC_SUB ? VM_SUBI : VM_MULI;
            left = ra_use(ra, first_value, 0);
            advance(gen, uses, next);
            target = ra_result(ra, 0);
            emit(gen, op, target, left, -1, second->value.int_value);
        } else {
            left = ra_use(ra, first_value, 0);
            right = ra_use(ra, second_value, 1u << left);
            advance(gen, uses, next);
            target = ra_result(ra, 0);
            emit(gen, arithmetic(instr->op, instr->result.type), target, left, right, 0);
        }
        ra_define(ra, target, def);
        break;
    }
    case TAC_COPY:
        left = ra_use(ra, uses[0], 0);
        advance(gen, uses, next);
        if (def != uses[0]) {
            ra_define_copy(ra, left, def);   /* no instruction: the register now also holds x */
        }
        break;
    case TAC_NEG: case TAC_NOT: case TAC_I2F: case TAC_F2I: case TAC_C2I: case TAC_I2C: {
        VmOp op = instr->op == TAC_NEG ? (instr->result.type == TYPE_FUEL ? VM_FNEG : VM_NEG)
                  : instr->op == TAC_NOT ? VM_NOT
                  : instr->op == TAC_I2F ? VM_ITOF
                  : instr->op == TAC_F2I ? VM_FTOI
                  : instr->op == TAC_C2I ? VM_CTOI : VM_ITOC;
        left = ra_use(ra, uses[0], 0);
        advance(gen, uses, next);
        target = ra_result(ra, 0);
        emit(gen, op, target, left, -1, 0);
        ra_define(ra, target, def);
        break;
    }
    case TAC_INDEX_LOAD:
        left = ra_use(ra, uses[0], 0);
        right = ra_use(ra, uses[1], 1u << left);
        advance(gen, uses, next);
        target = ra_result(ra, 0);
        emit(gen, VM_ALD, target, left, right, 0);
        ra_define(ra, target, def);
        break;
    case TAC_INDEX_STORE:
        left = ra_use(ra, uses[0], 0);
        right = ra_use(ra, uses[1], 1u << left);
        value = ra_use(ra, uses[2], (1u << left) | (1u << right));
        advance(gen, uses, next);
        emit(gen, VM_AST, value, left, right, 0);
        break;
    case TAC_ARRAY_DECL: {
        const RaValue *array = &ra->values[def];
        ra_forget_value(ra, def);
        emit(gen, array->home == HOME_GLOBAL ? VM_ANEWG : VM_ANEW, -1, -1, instr->arg1.value.int_value,
             array->slot);
        gen->out->code[gen->out->count - 1].type = instr->result.type;
        break;
    }
    case TAC_GOTO:
        ra_store_needed(ra, 0);
        emit(gen, VM_JMP, -1, -1, -1, instr->result.number);
        break;
    case TAC_IF_LT: case TAC_IF_LE: case TAC_IF_GT: case TAC_IF_GE: case TAC_IF_EQ: case TAC_IF_NE:
        left = ra_use(ra, uses[0], 0);
        right = ra_use(ra, uses[1], 1u << left);
        advance(gen, uses, next);
        ra_store_needed(ra, 0);
        emit(gen, branch(instr->op), -1, left, right, instr->result.number);
        break;
    case TAC_IF_TRUE: case TAC_IF_FALSE:
        left = ra_use(ra, uses[0], 0);
        advance(gen, uses, next);
        ra_store_needed(ra, 0);
        emit(gen, instr->op == TAC_IF_TRUE ? VM_BT : VM_BF, -1, left, -1, instr->result.number);
        break;
    case TAC_PARAM:
        left = ra_use(ra, uses[0], 0);
        advance(gen, uses, next);
        emit(gen, VM_ARG, -1, left, -1, 0);
        break;
    case TAC_CALL:
        /* every register may be changed by the callee: save what is still
         * needed, then forget all register contents */
        ra_store_needed(ra, 0);
        ra_clear(ra);
        target = def >= 0 ? 0 : -1;
        emit(gen, VM_CALL, target, -1, instr->arg2.value.int_value,
             function_index(gen, instr->arg1.symbol->mangled_name));
        if (def >= 0) {
            ra_define(ra, target, def);
        }
        break;
    case TAC_RETURN:
        left = uses[0] >= 0 ? ra_use(ra, uses[0], 0) : -1;
        advance(gen, uses, next);
        ra_store_needed(ra, 1);          /* globals must be in memory for the caller */
        emit(gen, VM_RET, -1, left, -1, 0);
        break;
    case TAC_PRINT:
        left = ra_use(ra, uses[0], 0);
        advance(gen, uses, next);
        emit(gen, VM_PRINT, -1, left, -1, 0);
        break;
    case TAC_PRINTLN:
        emit(gen, VM_PRINTLN, -1, -1, -1, 0);
        break;
    case TAC_READ:
        target = ra_result(ra, 0);
        emit(gen, VM_READ, target, -1, -1, 0);
        gen->out->code[gen->out->count - 1].type = instr->result.type;
        ra_define(ra, target, def);
        break;
    case TAC_LABEL: case TAC_NOP: case TAC_OP_COUNT:
        break;
    }
    if (def >= 0) {
        ra->values[def].next_use = def_next;
    }
}

/* ---- one basic block -------------------------------------------------------------- */

/* Next-use information (Aho et al. §8.5.3), by a backward scan of the block
 * in its final order: for every instruction, the next use after it of each
 * operand and of its result. */
static void generate_block(Gen *gen, const int *order, int first, int last)
{
    const TacFunction *function = gen->function;
    int length = last - first + 1;
    int (*uses)[3] = xmalloc(sizeof(int[3]) * (size_t)length);
    int (*next)[3] = xmalloc(sizeof(int[3]) * (size_t)length);
    int *defs = xmalloc(sizeof(int) * (size_t)length);
    int *def_next = xmalloc(sizeof(int) * (size_t)length);
    RaValue *values = gen->ra.values;
    const TacInstr *final;
    int ends_with_return = function->code[order[last]].op == TAC_RETURN;

    /* liveness at the block end: after a return no local variable or
     * parameter is needed again; a global stays live (the caller reads it) */
    for (int index = 0; index < gen->variable_count; index++) {
        values[index].live_out = !ends_with_return || values[index].home == HOME_GLOBAL;
    }
    /* start: every value of the block "used only after the block" or never */
    for (int position = 0; position < length; position++) {
        uses_and_def(gen, &function->code[order[first + position]], uses[position], &defs[position]);
        for (int slot = 0; slot < 3; slot++) {
            if (uses[position][slot] >= 0) {
                values[uses[position][slot]].next_use =
                    values[uses[position][slot]].live_out ? RA_LIVE_OUT : RA_NO_USE;
            }
        }
        if (defs[position] >= 0) {
            values[defs[position]].next_use = values[defs[position]].live_out ? RA_LIVE_OUT : RA_NO_USE;
        }
    }
    for (int position = length - 1; position >= 0; position--) {
        if (defs[position] >= 0) {
            def_next[position] = values[defs[position]].next_use;
            values[defs[position]].next_use = RA_NO_USE;
        }
        for (int slot = 0; slot < 3; slot++) {
            if (uses[position][slot] >= 0) {
                next[position][slot] = values[uses[position][slot]].next_use;
            }
        }
        for (int slot = 0; slot < 3; slot++) {
            if (uses[position][slot] >= 0) {
                values[uses[position][slot]].next_use = position;
            }
        }
    }
    /* forward: select instructions */
    for (int position = 0; position < length; position++) {
        int index = order[first + position];
        const TacInstr *instr = &function->code[index];
        gen->ra.line = instr->line;
        gen->ra.column = instr->column;
        gen->ra.tac_index = index;
        if (instr->op == TAC_LABEL) {
            gen->label_at[instr->result.number] = gen->out->count;
            continue;
        }
        select_instruction(gen, instr, uses[position], next[position], defs[position],
                           defs[position] >= 0 ? def_next[position] : RA_NO_USE);
    }
    /* end of the block: values needed later go to their homes */
    final = &function->code[order[last]];
    if (!tac_is_jump(final->op) && final->op != TAC_RETURN) {
        ra_store_needed(&gen->ra, 0);
    }
    ra_clear(&gen->ra);
    free(uses);
    free(next);
    free(defs);
    free(def_next);
}

/* ---- machine-dependent optimization: peephole ------------------------------------ */

static int is_vm_jump(VmOp op)
{
    return op == VM_JMP || (op >= VM_BLT && op <= VM_BF);
}

/* The first kept instruction at or after index (count if none). */
static int next_kept(const int *deleted, int count, int index)
{
    while (index < count && deleted[index]) {
        index++;
    }
    return index;
}

/* True if some label currently lands on instruction `index` (a label whose
 * own instruction was deleted lands on the next kept one), i.e. control can
 * arrive there from a jump. Computed on demand, so deletions are seen. */
static int is_jump_target(const Gen *gen, const int *deleted, int count, int index)
{
    for (int label = 1; label <= gen->tac->label_count; label++) {
        if (gen->label_at[label] >= 0 && next_kept(deleted, count, gen->label_at[label]) == index) {
            return 1;
        }
    }
    return 0;
}

/* Peephole optimization over the function's VM code (Aho et al. §8.7):
 * jumps still name label numbers, so deleting instructions only needs a
 * final renumbering. */
static void peephole(Gen *gen)
{
    VmFunction *out = gen->out;
    int count = out->count;
    int label_count = gen->tac->label_count;
    int *deleted = xcalloc((size_t)(count + 1), sizeof(int));
    int *new_index = xmalloc(sizeof(int) * (size_t)(count + 1));
    TextList *log = &gen->report->peephole;
    int changed = 1;
    char before[96], after[96];

    while (changed) {
        changed = 0;
        for (int index = 0; index < count; index++) {
            VmInstr *instr = &out->code[index];
            int following;
            if (deleted[index]) {
                continue;
            }
            following = next_kept(deleted, count, index + 1);
            /* algebraic simplification / strength reduction */
            if (instr->op == VM_MULI && instr->imm == 2) {
                vm_format(gen->program, instr, before, sizeof before);
                instr->op = VM_ADD;
                instr->src_b = instr->src_a;
                vm_format(gen->program, instr, after, sizeof after);
                text_list_add(log, "strength reduction: %s  ->  %s", before, after);
                changed = 1;
            } else if ((instr->op == VM_MULI && instr->imm == 1)
                       || ((instr->op == VM_ADDI || instr->op == VM_SUBI) && instr->imm == 0)) {
                vm_format(gen->program, instr, before, sizeof before);
                instr->op = VM_MOV;
                vm_format(gen->program, instr, after, sizeof after);
                text_list_add(log, "algebraic identity: %s  ->  %s", before, after);
                changed = 1;
            }
            if (instr->op == VM_MOV && instr->dst == instr->src_a) {
                vm_format(gen->program, instr, before, sizeof before);
                deleted[index] = 1;
                text_list_add(log, "useless move removed: %s", before);
                changed = 1;
                continue;
            }
            /* redundant load right after a store of the same slot */
            if ((instr->op == VM_ST || instr->op == VM_STG) && following < count && !is_jump_target(gen, deleted, count, following)) {
                VmInstr *load = &out->code[following];
                VmOp matching = instr->op == VM_ST ? VM_LD : VM_LDG;
                if (load->op == matching && load->imm == instr->imm) {
                    vm_format(gen->program, load, before, sizeof before);
                    if (load->dst == instr->src_a) {
                        deleted[following] = 1;
                        text_list_add(log, "redundant load removed: %s (the register already holds it)", before);
                    } else {
                        load->op = VM_MOV;
                        load->src_a = instr->src_a;
                        vm_format(gen->program, load, after, sizeof after);
                        text_list_add(log, "load after store: %s  ->  %s", before, after);
                    }
                    changed = 1;
                }
            }
            if (is_vm_jump(instr->op)) {
                /* jump to a jump: go straight to the final target */
                for (int hops = 0; hops < 8; hops++) {
                    int at = gen->label_at[instr->imm];
                    int landing = at >= 0 ? next_kept(deleted, count, at) : count;
                    if (landing < count && out->code[landing].op == VM_JMP && out->code[landing].imm != instr->imm) {
                        text_list_add(log, "jump to jump: %s to L%d now goes to L%d", vm_op_name(instr->op),
                                      (int)instr->imm, (int)out->code[landing].imm);
                        instr->imm = out->code[landing].imm;
                        changed = 1;
                    } else {
                        break;
                    }
                }
                /* jump to the next instruction */
                if (instr->op == VM_JMP && gen->label_at[instr->imm] >= 0
                    && next_kept(deleted, count, gen->label_at[instr->imm]) == following) {
                    deleted[index] = 1;
                    text_list_add(log, "jump to the next instruction removed: JMP to L%d", (int)instr->imm);
                    changed = 1;
                    continue;
                }
            }
            /* unreachable code after an unconditional jump or a return */
            if (instr->op == VM_JMP || instr->op == VM_RET || instr->op == VM_HALT) {
                int removed = 0;
                for (int at = index + 1; at < count && !is_jump_target(gen, deleted, count, at); at++) {
                    if (!deleted[at]) {
                        deleted[at] = 1;
                        removed++;
                    }
                }
                if (removed > 0) {
                    text_list_add(log, "unreachable code removed: %d instruction%s after %s", removed,
                                  removed == 1 ? "" : "s", vm_op_name(instr->op));
                    changed = 1;
                }
            }
        }
    }
    /* renumber: a label moves to the first kept instruction at or after it */
    {
        int kept = 0;
        for (int index = 0; index < count; index++) {
            new_index[index] = kept;
            if (!deleted[index]) {
                out->code[kept++] = out->code[index];
            }
        }
        new_index[count] = kept;
        out->count = kept;
        for (int label = 1; label <= label_count; label++) {
            if (gen->label_at[label] >= 0) {
                gen->label_at[label] = new_index[gen->label_at[label]];
            }
        }
    }
    free(deleted);
    free(new_index);
}

/* ---- functions and the program --------------------------------------------------- */

static int function_cost(const VmFunction *function)
{
    int cost = 0;
    for (int index = 0; index < function->count; index++) {
        cost += vm_cost(&function->code[index]);
    }
    return cost;
}

/* Generates the code of one function. */
static void generate_function(VmProgram *program, const TacProgram *tac, int function_number,
                              FunctionReport *report)
{
    Gen gen;
    const TacFunction *function = &tac->functions[function_number];
    Cfg *cfg = cfg_build(function);
    int count = function->count;
    int *order = xmalloc(sizeof(int) * (size_t)(count > 0 ? count : 1));
    int *use_count = xcalloc((size_t)function->temp_count + 1, sizeof(int));
    int *def_count = xcalloc((size_t)function->temp_count + 1, sizeof(int));
    int *use_at = xcalloc((size_t)function->temp_count + 1, sizeof(int));
    Trees trees;

    memset(&gen, 0, sizeof gen);
    gen.program = program;
    gen.tac = tac;
    gen.function = function;
    gen.out = &program->functions[function_number];
    gen.report = report;
    gen.label_at = xmalloc(sizeof(int) * (size_t)(tac->label_count + 1));
    for (int label = 0; label <= tac->label_count; label++) {
        gen.label_at[label] = -1;
    }
    gen.out->param_count = function->param_count;
    gen.out->slot_count = function->frame_size + function->temp_count;
    collect_values(&gen, cfg);

    /* how often each temporary is defined and used (for the trees) */
    for (int index = 0; index < count; index++) {
        const TacInstr *instr = &function->code[index];
        const Operand *reads[3] = { &instr->arg1, &instr->arg2, NULL };
        if (instr->op == TAC_INDEX_STORE) {
            reads[2] = &instr->result;
        }
        for (int slot = 0; slot < 3; slot++) {
            if (reads[slot] != NULL && reads[slot]->kind == OPD_TEMP) {
                use_count[reads[slot]->number]++;
                use_at[reads[slot]->number] = index;
            }
        }
        if (tac_defines_result(instr) && instr->result.kind == OPD_TEMP) {
            def_count[instr->result.number]++;
        }
    }
    trees.function = function;
    trees.internal = xcalloc((size_t)(count > 0 ? count : 1), sizeof(int));
    trees.label = xcalloc((size_t)(count > 0 ? count : 1), sizeof(int));
    trees.def_at = xmalloc(sizeof(int) * (size_t)(function->temp_count + 1));
    for (int number = 0; number <= function->temp_count; number++) {
        trees.def_at[number] = -1;
    }
    for (int index = 0; index < count; index++) {
        const TacInstr *instr = &function->code[index];
        if (tac_defines_result(instr) && instr->result.kind == OPD_TEMP) {
            trees.def_at[instr->result.number] = index;
        }
    }

    for (int block = 0; block < cfg->block_count; block++) {
        int first = cfg->blocks[block].first;
        int last = cfg->blocks[block].last;
        order_block(&gen, first, last, order, use_count, def_count, use_at, &trees);
        generate_block(&gen, order, first, last);
    }
    /* a function whose end cannot be reached still ends safely */
    if (gen.out->count == 0 || (gen.out->code[gen.out->count - 1].op != VM_RET
                                && gen.out->code[gen.out->count - 1].op != VM_JMP)) {
        gen.ra.tac_index = -1;
        emit(&gen, VM_RET, -1, -1, -1, 0);
    }

    report->cost_before = function_cost(gen.out);
    report->count_before = gen.out->count;
    peephole(&gen);
    report->cost_after = function_cost(gen.out);
    report->count_after = gen.out->count;
    /* jumps: label number -> instruction index */
    for (int index = 0; index < gen.out->count; index++) {
        VmInstr *instr = &gen.out->code[index];
        if (is_vm_jump(instr->op)) {
            instr->imm = gen.label_at[instr->imm];
        }
    }

    /* the register allocation of every variable and temporary */
    for (int value = 0; value < gen.variable_count + function->temp_count; value++) {
        const RaValue *entry = &gen.ra.values[value];
        if (entry->ever != 0) {
            char name[96];
            char registers[64] = "";
            size_t used = 0;
            for (int reg = 0; reg < VM_REGISTER_COUNT; reg++) {
                if (entry->ever & (1u << reg)) {
                    used += (size_t)snprintf(registers + used, sizeof registers - used, "%sR%d",
                                             used == 0 ? "" : ", ", reg);
                }
            }
            ra_value_text(&gen.ra, value, name, sizeof name);
            text_list_add(&report->allocation, "%s -> %s%s", name, registers,
                          entry->spilled ? " (spilled)" : "");
        }
    }
    report->loads = gen.ra.loads;
    report->stores = gen.ra.stores;
    report->spills_count = gen.ra.spills;
    report->label_at = gen.label_at;

    ra_free(&gen.ra);
    free(gen.variables);
    free(gen.constant_value);
    free(order);
    free(use_count);
    free(def_count);
    free(use_at);
    free(trees.internal);
    free(trees.label);
    free(trees.def_at);
    cfg_free(cfg);
}

VmProgram *codegen_generate(const TacProgram *tac, CodegenReport *report)
{
    VmProgram *program = xcalloc(1, sizeof *program);
    CodegenReport local;
    CodegenReport *use = report != NULL ? report : &local;
    program->global_count = tac->global_count;
    program->function_count = tac->function_count;
    program->functions = xcalloc((size_t)tac->function_count, sizeof(VmFunction));
    for (int index = 0; index < tac->function_count; index++) {
        program->functions[index].name = xstrdup(tac->functions[index].name);
    }
    use->function_count = tac->function_count;
    use->label_count = tac->label_count;
    use->functions = xcalloc((size_t)tac->function_count, sizeof(FunctionReport));
    for (int index = 0; index < tac->function_count; index++) {
        generate_function(program, tac, index, &use->functions[index]);
    }
    if (report == NULL) {
        codegen_report_free(&local);
    }
    return program;
}

void codegen_report_free(CodegenReport *report)
{
    for (int index = 0; index < report->function_count; index++) {
        FunctionReport *function = &report->functions[index];
        text_list_free(&function->allocation);
        text_list_free(&function->spills);
        text_list_free(&function->ordering);
        text_list_free(&function->peephole);
        free(function->label_at);
    }
    free(report->functions);
    report->functions = NULL;
    report->function_count = 0;
}

/* ---- printing (trqc --asm) --------------------------------------------------------- */

static void print_list(const char *title, const TextList *list, FILE *out)
{
    fprintf(out, "  %s:", title);
    if (list->count == 0) {
        fprintf(out, " none\n");
        return;
    }
    fprintf(out, "\n");
    for (int index = 0; index < list->count; index++) {
        fprintf(out, "    %s\n", list->lines[index]);
    }
}

void codegen_print(const VmProgram *program, const TacProgram *tac, const CodegenReport *report, FILE *out)
{
    int total_before = 0, total_after = 0;
    fprintf(out, "TORQUE VM code (registers R0-R%d; [fp+n] = frame slot, [g+n] = global slot;\n",
            VM_REGISTER_COUNT - 1);
    fprintf(out, "cost model and instruction set: docs/phase7_target.md)\n");
    for (int index = 0; index < program->function_count; index++) {
        const VmFunction *function = &program->functions[index];
        const TacFunction *source = &tac->functions[index];
        const FunctionReport *info = &report->functions[index];
        int last_tac = -2;
        fprintf(out, "\nfunction %s  (%d param%s, %d frame slot%s: %d for variables + %d temporary homes)\n",
                function->name, function->param_count, function->param_count == 1 ? "" : "s",
                function->slot_count, function->slot_count == 1 ? "" : "s", source->frame_size,
                source->temp_count);
        fprintf(out, "  addr  instruction                 cost  from TAC\n");
        for (int at = 0; at < function->count; at++) {
            const VmInstr *instr = &function->code[at];
            char text[128];
            char tac_text[200] = "";
            for (int label = 1; label <= report->label_count; label++) {
                if (info->label_at[label] == at) {
                    fprintf(out, "  L%d:\n", label);
                }
            }
            if (instr->tac_index >= 0 && instr->tac_index != last_tac) {
                char body[180];
                tac_format(tac, source, &source->code[instr->tac_index], body, sizeof body);
                snprintf(tac_text, sizeof tac_text, "%d: %s", instr->tac_index + 1, body);
            }
            last_tac = instr->tac_index;
            vm_format(program, instr, text, sizeof text);
            fprintf(out, "  %4d  %-28s %3d  %s\n", at, text, vm_cost(instr), tac_text);
        }
        print_list("register allocation (value -> registers it was given)", &info->allocation, out);
        fprintf(out, "  loads %d, stores %d, spills %d\n", info->loads, info->stores, info->spills_count);
        print_list("spills", &info->spills, out);
        fprintf(out, "  DAG-based ordering (Sethi-Ullman): %d expression tree%s, %d reordered\n", info->trees,
                info->trees == 1 ? "" : "s", info->reordered_trees);
        for (int line = 0; line < info->ordering.count; line++) {
            fprintf(out, "    %s\n", info->ordering.lines[line]);
        }
        print_list("peephole (machine-dependent optimization)", &info->peephole, out);
        fprintf(out, "  cost: %d before peephole, %d after (%d -> %d instructions)\n", info->cost_before,
                info->cost_after, info->count_before, info->count_after);
        total_before += info->cost_before;
        total_after += info->cost_after;
    }
    fprintf(out, "\nprogram cost: %d before peephole, %d after\n", total_before, total_after);
}
