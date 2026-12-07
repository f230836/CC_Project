/*
 * tac.c — Phase 5: translation of the annotated AST into three-address
 * code (see tac.h and docs/phase5_tac.md).
 *
 * Syntax-directed translation: one gen_* function per construct, following
 * the classic schemes (Aho et al., ch. 6):
 *   gen_expr  returns the operand that holds an expression's value
 *             (E.addr), emitting the instructions that compute it (E.code);
 *   gen_cond  emits jumping code for a ignition expression with the inherited
 *             labels B.true and B.false (0 = "fall through"), so `and`/`or`
 *             short-circuit;
 *   gen_stmt  emits a statement, with the loop's break/continue labels.
 */
#include "tac.h"

#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* State of the translation of one function. */
typedef struct {
    TacProgram *program;
    TacFunction *function;
    int break_label;    /* where brake jumps (0 outside loops) */
    int continue_label; /* where bypass jumps */
} Gen;

/* Stops the compiler on a case that semantic analysis guarantees cannot
 * happen (an AST kind that never reaches Phase 5), instead of emitting
 * silently wrong code. */
static void internal_error(const char *what, int kind)
{
    fflush(stdout);
    fprintf(stderr, "trqc: internal error: %s (node kind %d)\n", what, kind);
    abort();
}

/* ---- operands and instructions ------------------------------------------------- */

static Operand no_operand(void)
{
    Operand operand;
    memset(&operand, 0, sizeof operand);
    operand.kind = OPD_NONE;
    return operand;
}

Operand tac_temp(TacFunction *function, BaseType type)
{
    Operand operand = no_operand();
    operand.kind = OPD_TEMP;
    operand.type = type;
    operand.number = ++function->temp_count;
    return operand;
}

Operand tac_const_int(int32_t value)
{
    Operand operand = no_operand();
    operand.kind = OPD_CONST;
    operand.type = TYPE_RPM;
    operand.value.int_value = value;
    return operand;
}

Operand tac_const_float(double value)
{
    Operand operand = no_operand();
    operand.kind = OPD_CONST;
    operand.type = TYPE_FUEL;
    operand.value.float_value = value;
    return operand;
}

Operand tac_const_bool(int value)
{
    Operand operand = no_operand();
    operand.kind = OPD_CONST;
    operand.type = TYPE_IGNITION;
    operand.value.bool_value = value;
    return operand;
}

static Operand const_char(unsigned char value)
{
    Operand operand = no_operand();
    operand.kind = OPD_CONST;
    operand.type = TYPE_CAR;
    operand.value.char_value = value;
    return operand;
}

Operand tac_label(int number)
{
    Operand operand = no_operand();
    operand.kind = OPD_LABEL;
    operand.number = number;
    return operand;
}

static Operand var_operand(Symbol *symbol)
{
    Operand operand = no_operand();
    operand.kind = OPD_VAR;
    operand.type = symbol->type;
    operand.is_array = symbol->is_array;
    operand.symbol = symbol;
    return operand;
}

static Operand func_operand(Symbol *symbol)
{
    Operand operand = no_operand();
    operand.kind = OPD_FUNC;
    operand.type = symbol->type;
    operand.symbol = symbol;
    return operand;
}

/* Adds a convoy constant to the string pool (equal strings share one entry). */
Operand tac_const_string(TacProgram *program, const char *text, size_t length)
{
    Operand operand = no_operand();
    int index;
    for (index = 0; index < program->string_count; index++) {
        if (program->string_lengths[index] == length && memcmp(program->strings[index], text, length) == 0) {
            break;
        }
    }
    if (index == program->string_count) {
        if (program->string_count == program->string_capacity) {
            program->string_capacity = program->string_capacity == 0 ? 8 : program->string_capacity * 2;
            program->strings = xrealloc(program->strings, sizeof *program->strings * (size_t)program->string_capacity);
            program->string_lengths = xrealloc(program->string_lengths,
                                               sizeof *program->string_lengths * (size_t)program->string_capacity);
        }
        program->strings[index] = xmalloc(length + 1);
        memcpy(program->strings[index], text, length);
        program->strings[index][length] = '\0';
        program->string_lengths[index] = length;
        program->string_count++;
    }
    operand.kind = OPD_CONST;
    operand.type = TYPE_CONVOY;
    operand.string_index = index;
    return operand;
}

void tac_emit(TacFunction *function, TacOp op, Operand result, Operand arg1, Operand arg2, int line,
              int column)
{
    TacInstr *instr;
    if (function->count == function->capacity) {
        function->capacity = function->capacity == 0 ? 32 : function->capacity * 2;
        function->code = xrealloc(function->code, sizeof *function->code * (size_t)function->capacity);
    }
    instr = &function->code[function->count++];
    instr->op = op;
    instr->result = result;
    instr->arg1 = arg1;
    instr->arg2 = arg2;
    instr->line = line;
    instr->column = column;
}

static int new_label(Gen *gen)
{
    return ++gen->program->label_count;
}

static void emit_label(Gen *gen, int label, int line, int column)
{
    tac_emit(gen->function, TAC_LABEL, tac_label(label), no_operand(), no_operand(), line, column);
}

static void emit_goto(Gen *gen, int label, int line, int column)
{
    tac_emit(gen->function, TAC_GOTO, tac_label(label), no_operand(), no_operand(), line, column);
}

/* The default value of a type (LANGUAGE_SPEC.md §3). */
static Operand default_value(TacProgram *program, BaseType type)
{
    switch (type) {
    case TYPE_FUEL: return tac_const_float(0.0);
    case TYPE_CAR: return const_char(0);
    case TYPE_CONVOY: return tac_const_string(program, "", 0);
    case TYPE_IGNITION: return tac_const_bool(0);
    default: return tac_const_int(0);
    }
}

/* "x = value": if value is the temporary that the last instruction just
 * computed, that instruction writes x directly ("x = a + b" instead of
 * "t1 = a + b; x = t1"). */
static void emit_assign(Gen *gen, Operand target, Operand value, int line, int column)
{
    TacFunction *function = gen->function;
    if (value.kind == OPD_TEMP && function->count > 0) {
        TacInstr *last = &function->code[function->count - 1];
        if (tac_defines_result(last) && last->result.kind == OPD_TEMP && last->result.number == value.number
            && value.number == function->temp_count) {
            last->result = target;
            function->temp_count--; /* the temporary is no longer used */
            return;
        }
    }
    tac_emit(function, TAC_COPY, target, value, no_operand(), line, column);
}

/* ---- expressions ------------------------------------------------------------------ */

static Operand gen_expr(Gen *gen, const Node *expr);
static void gen_cond(Gen *gen, const Node *expr, int true_label, int false_label);

/* Whether evaluating expr can call a function (which may change globals). */
static int contains_call(const Node *expr)
{
    if (expr == NULL) {
        return 0;
    }
    switch (expr->kind) {
    case NODE_CALL:
        return 1;
    case NODE_BINARY:
        return contains_call(expr->as.binary.left) || contains_call(expr->as.binary.right);
    case NODE_UNARY:
        return contains_call(expr->as.unary.operand);
    case NODE_CAST:
    case NODE_WIDEN:
        return contains_call(expr->as.cast.operand);
    case NODE_INDEX:
        return contains_call(expr->as.index.index);
    default:
        return 0;
    }
}

/* Left-to-right evaluation (§4.3): an operand that is a global variable is
 * read into a temporary now if a call evaluated later could change it. */
static Operand stabilize(Gen *gen, Operand operand, int later_call, int line, int column)
{
    if (later_call && operand.kind == OPD_VAR && !operand.is_array && operand.symbol->kind == SYM_GLOBAL) {
        Operand temp = tac_temp(gen->function, operand.type);
        tac_emit(gen->function, TAC_COPY, temp, operand, no_operand(), line, column);
        return temp;
    }
    return operand;
}

/* The TAC operation of a binary operator; + on convoys is concatenation
 * (operator overloading resolved by the operand type, Phase 4). */
static TacOp arithmetic_op(Operator op, BaseType type)
{
    switch (op) {
    case OP_ADD: return type == TYPE_CONVOY ? TAC_CONCAT : TAC_ADD;
    case OP_SUB: return TAC_SUB;
    case OP_MUL: return TAC_MUL;
    case OP_DIV: return TAC_DIV;
    case OP_MOD: return TAC_MOD;
    case OP_LT: return TAC_LT;
    case OP_LE: return TAC_LE;
    case OP_GT: return TAC_GT;
    case OP_GE: return TAC_GE;
    case OP_EQ: return TAC_EQ;
    default: return TAC_NE;
    }
}

static int is_relational(Operator op)
{
    return op == OP_LT || op == OP_LE || op == OP_GT || op == OP_GE || op == OP_EQ || op == OP_NE;
}

/* A call: arguments left to right, then one `param` per argument, then
 * `call`. A neutral function's call has no result (want_result = 0). */
static Operand gen_call(Gen *gen, const Node *call, int want_result)
{
    const NodeList *args = &call->as.call.args;
    Operand *values = xmalloc(sizeof *values * (args->count > 0 ? args->count : 1));
    Operand result = no_operand();
    for (size_t index = 0; index < args->count; index++) {
        int later_call = 0;
        for (size_t later = index + 1; later < args->count; later++) {
            later_call = later_call || contains_call(args->items[later]);
        }
        values[index] = stabilize(gen, gen_expr(gen, args->items[index]), later_call, call->line, call->column);
    }
    for (size_t index = 0; index < args->count; index++) {
        tac_emit(gen->function, TAC_PARAM, no_operand(), values[index], no_operand(), call->line, call->column);
    }
    if (want_result && call->symbol->type != TYPE_NEUTRAL) {
        result = tac_temp(gen->function, call->symbol->type);
    }
    tac_emit(gen->function, TAC_CALL, result, func_operand(call->symbol), tac_const_int((int32_t)args->count),
             call->line, call->column);
    free(values);
    return result;
}

/* A ignition value computed by jumping code: t = on/off. */
static Operand gen_bool_value(Gen *gen, const Node *expr)
{
    Operand temp = tac_temp(gen->function, TYPE_IGNITION);
    int false_label = new_label(gen);
    int end_label = new_label(gen);
    gen_cond(gen, expr, 0, false_label);
    tac_emit(gen->function, TAC_COPY, temp, tac_const_bool(1), no_operand(), expr->line, expr->column);
    emit_goto(gen, end_label, expr->line, expr->column);
    emit_label(gen, false_label, expr->line, expr->column);
    tac_emit(gen->function, TAC_COPY, temp, tac_const_bool(0), no_operand(), expr->line, expr->column);
    emit_label(gen, end_label, expr->line, expr->column);
    return temp;
}

/* E.addr for every expression kind; the code is emitted as a side effect. */
static Operand gen_expr(Gen *gen, const Node *expr)
{
    TacFunction *function = gen->function;
    switch (expr->kind) {
    case NODE_INT_LIT:
        return tac_const_int(expr->as.int_value);
    case NODE_FLOAT_LIT:
        return tac_const_float(expr->as.float_value);
    case NODE_CHAR_LIT:
        return const_char(expr->as.char_value);
    case NODE_BOOL_LIT:
        return tac_const_bool(expr->as.bool_value);
    case NODE_STRING_LIT:
        return tac_const_string(gen->program, expr->as.string.text, expr->as.string.length);
    case NODE_VAR_REF:
        return var_operand(expr->symbol);
    case NODE_INDEX: {
        Operand index = gen_expr(gen, expr->as.index.index);
        Operand temp = tac_temp(function, expr->value_type);
        tac_emit(function, TAC_INDEX_LOAD, temp, var_operand(expr->symbol), index, expr->line, expr->column);
        return temp;
    }
    case NODE_WIDEN: {
        Operand value = gen_expr(gen, expr->as.cast.operand);
        Operand temp = tac_temp(function, TYPE_FUEL);
        tac_emit(function, TAC_I2F, temp, value, no_operand(), expr->line, expr->column);
        return temp;
    }
    case NODE_CAST: {
        Operand value = gen_expr(gen, expr->as.cast.operand);
        BaseType from = expr->as.cast.operand->value_type;
        BaseType to = expr->as.cast.target_type;
        TacOp op;
        Operand temp;
        if (from == to) {
            return value; /* rpm(rpm), fuel(fuel), car(car): no code */
        }
        if (to == TYPE_FUEL) {
            op = TAC_I2F;
        } else if (to == TYPE_CAR) {
            op = TAC_I2C;
        } else {
            op = from == TYPE_FUEL ? TAC_F2I : TAC_C2I;
        }
        temp = tac_temp(function, to);
        tac_emit(function, op, temp, value, no_operand(), expr->line, expr->column);
        return temp;
    }
    case NODE_UNARY: {
        Operand value = gen_expr(gen, expr->as.unary.operand);
        Operand temp = tac_temp(function, expr->value_type);
        tac_emit(function, expr->as.unary.op == OP_NEG ? TAC_NEG : TAC_NOT, temp, value, no_operand(), expr->line, expr->column);
        return temp;
    }
    case NODE_BINARY: {
        Operand left;
        Operand right;
        Operand temp;
        if (expr->as.binary.op == OP_AND || expr->as.binary.op == OP_OR) {
            return gen_bool_value(gen, expr); /* short-circuit */
        }
        left = stabilize(gen, gen_expr(gen, expr->as.binary.left), contains_call(expr->as.binary.right), expr->line, expr->column);
        right = gen_expr(gen, expr->as.binary.right);
        temp = tac_temp(function, expr->value_type);
        tac_emit(function, arithmetic_op(expr->as.binary.op, left.type), temp, left, right, expr->line, expr->column);
        return temp;
    }
    case NODE_CALL:
        return gen_call(gen, expr, 1);
    default:
        internal_error("unexpected expression in gen_expr", (int)expr->kind);
        return tac_const_int(0);
    }
}

/* The conditional jump for a comparison, inverted (negate) when the code
 * should jump on the false outcome (jumping code, Phase 5). */
static TacOp jump_op(Operator op, int negate)
{
    switch (op) {
    case OP_LT: return negate ? TAC_IF_GE : TAC_IF_LT;
    case OP_LE: return negate ? TAC_IF_GT : TAC_IF_LE;
    case OP_GT: return negate ? TAC_IF_LE : TAC_IF_GT;
    case OP_GE: return negate ? TAC_IF_LT : TAC_IF_GE;
    case OP_EQ: return negate ? TAC_IF_NE : TAC_IF_EQ;
    default: return negate ? TAC_IF_EQ : TAC_IF_NE;
    }
}

/* Jumping code (short-circuit) for a ignition expression: jump to true_label
 * if it is on, to false_label if it is off; a label of 0 means "continue
 * with the next instruction" (B.true / B.false inherited attributes). */
static void gen_cond(Gen *gen, const Node *expr, int true_label, int false_label)
{
    TacFunction *function = gen->function;
    if (expr->kind == NODE_BOOL_LIT) {
        int target = expr->as.bool_value ? true_label : false_label;
        if (target != 0) {
            emit_goto(gen, target, expr->line, expr->column);
        }
        return;
    }
    if (expr->kind == NODE_UNARY && expr->as.unary.op == OP_NOT) {
        gen_cond(gen, expr->as.unary.operand, false_label, true_label);
        return;
    }
    if (expr->kind == NODE_BINARY && expr->as.binary.op == OP_AND) {
        /* B1.true = fall, B1.false = B.false (or a new label if B.false falls through) */
        int left_false = false_label != 0 ? false_label : new_label(gen);
        gen_cond(gen, expr->as.binary.left, 0, left_false);
        gen_cond(gen, expr->as.binary.right, true_label, false_label);
        if (false_label == 0) {
            emit_label(gen, left_false, expr->line, expr->column);
        }
        return;
    }
    if (expr->kind == NODE_BINARY && expr->as.binary.op == OP_OR) {
        int left_true = true_label != 0 ? true_label : new_label(gen);
        gen_cond(gen, expr->as.binary.left, left_true, 0);
        gen_cond(gen, expr->as.binary.right, true_label, false_label);
        if (true_label == 0) {
            emit_label(gen, left_true, expr->line, expr->column);
        }
        return;
    }
    if (expr->kind == NODE_BINARY && is_relational(expr->as.binary.op)) {
        Operator op = expr->as.binary.op;
        Operand left = stabilize(gen, gen_expr(gen, expr->as.binary.left), contains_call(expr->as.binary.right),
                                 expr->line, expr->column);
        Operand right = gen_expr(gen, expr->as.binary.right);
        /* With NaN, not (a < b) is not a >= b, so a fuel comparison is
         * never inverted: it jumps on true and then jumps to false. */
        int can_negate = left.type != TYPE_FUEL;
        if (true_label != 0) {
            tac_emit(function, jump_op(op, 0), tac_label(true_label), left, right, expr->line, expr->column);
            if (false_label != 0) {
                emit_goto(gen, false_label, expr->line, expr->column);
            }
        } else if (false_label != 0) {
            if (can_negate) {
                tac_emit(function, jump_op(op, 1), tac_label(false_label), left, right, expr->line, expr->column);
            } else {
                int skip = new_label(gen);
                tac_emit(function, jump_op(op, 0), tac_label(skip), left, right, expr->line, expr->column);
                emit_goto(gen, false_label, expr->line, expr->column);
                emit_label(gen, skip, expr->line, expr->column);
            }
        }
        return;
    }
    {
        /* any other ignition value: a variable, element, call or not-of-value */
        Operand value = gen_expr(gen, expr);
        if (true_label != 0) {
            tac_emit(function, TAC_IF_TRUE, tac_label(true_label), value, no_operand(), expr->line, expr->column);
            if (false_label != 0) {
                emit_goto(gen, false_label, expr->line, expr->column);
            }
        } else if (false_label != 0) {
            tac_emit(function, TAC_IF_FALSE, tac_label(false_label), value, no_operand(), expr->line, expr->column);
        }
    }
}

/* ---- statements ------------------------------------------------------------------- */

static void gen_stmt(Gen *gen, const Node *stmt);

/* S.code of a statement list: the code of each statement in order. */
static void gen_stmt_list(Gen *gen, const NodeList *statements)
{
    for (size_t index = 0; index < statements->count; index++) {
        gen_stmt(gen, statements->items[index]);
    }
}

/* A declaration runs every time it is reached (§6.1): scalars get their
 * initializer or the default; arrays are reset, then the listed elements set. */
static void gen_var_decl(Gen *gen, const Node *decl)
{
    for (size_t index = 0; index < decl->as.var_decl.declarators.count; index++) {
        const Node *declarator = decl->as.var_decl.declarators.items[index];
        Operand target = var_operand(declarator->symbol);
        if (declarator->as.declarator.is_array) {
            const NodeList *items = &declarator->as.declarator.init_list;
            tac_emit(gen->function, TAC_ARRAY_DECL, target, tac_const_int(declarator->as.declarator.array_size),
                     no_operand(), declarator->line, declarator->column);
            for (size_t item = 0; item < items->count; item++) {
                Operand value = gen_expr(gen, items->items[item]);
                tac_emit(gen->function, TAC_INDEX_STORE, target, tac_const_int((int32_t)item), value,
                         items->items[item]->line, items->items[item]->column);
            }
        } else if (declarator->as.declarator.init != NULL) {
            emit_assign(gen, target, gen_expr(gen, declarator->as.declarator.init), declarator->line, declarator->column);
        } else {
            tac_emit(gen->function, TAC_COPY, target, default_value(gen->program, declarator->symbol->type),
                     no_operand(), declarator->line, declarator->column);
        }
    }
}

/* The binary operator of a compound assignment: x op= e is x = x op e. */
static Operator binary_of_assign(Operator op)
{
    switch (op) {
    case OP_ADD_ASSIGN: return OP_ADD;
    case OP_SUB_ASSIGN: return OP_SUB;
    case OP_MUL_ASSIGN: return OP_MUL;
    case OP_DIV_ASSIGN: return OP_DIV;
    default: return OP_MOD;
    }
}

/* x = e;  x op= e;  a[i] = e;  a[i] op= e;  (the index is evaluated once, first) */
static void gen_assign(Gen *gen, const Node *assign)
{
    const Node *target = assign->as.assign.target;
    const Node *value_node = assign->as.assign.value;
    int value_calls = contains_call(value_node);
    Operand array = var_operand(target->symbol);
    Operand index = no_operand();
    Operand old_value = no_operand();
    Operand value;
    if (target->kind == NODE_INDEX) {
        index = stabilize(gen, gen_expr(gen, target->as.index.index), value_calls, assign->line, assign->column);
    }
    if (assign->as.assign.op != OP_ASSIGN) {
        if (target->kind == NODE_INDEX) {
            old_value = tac_temp(gen->function, target->value_type);
            tac_emit(gen->function, TAC_INDEX_LOAD, old_value, array, index, assign->line, assign->column);
        } else {
            old_value = stabilize(gen, var_operand(target->symbol), value_calls, assign->line, assign->column);
        }
    }
    value = gen_expr(gen, value_node);
    if (assign->as.assign.op != OP_ASSIGN) {
        Operand result = tac_temp(gen->function, target->value_type);
        tac_emit(gen->function, arithmetic_op(binary_of_assign(assign->as.assign.op), target->value_type), result,
                 old_value, value, assign->line, assign->column);
        value = result;
    }
    if (target->kind == NODE_INDEX) {
        tac_emit(gen->function, TAC_INDEX_STORE, array, index, value, assign->line, assign->column);
    } else {
        emit_assign(gen, array, value, assign->line, assign->column);
    }
}

/* steer (B) S1 [detour S2]:  B.code(fall, Lelse); S1; goto Lend; Lelse: S2; Lend: */
static void gen_if(Gen *gen, const Node *stmt)
{
    int end_label = new_label(gen);
    if (stmt->as.if_stmt.else_branch == NULL) {
        gen_cond(gen, stmt->as.if_stmt.condition, 0, end_label);
        gen_stmt_list(gen, &stmt->as.if_stmt.then_block->as.block.statements);
    } else {
        int else_label = new_label(gen);
        gen_cond(gen, stmt->as.if_stmt.condition, 0, else_label);
        gen_stmt_list(gen, &stmt->as.if_stmt.then_block->as.block.statements);
        emit_goto(gen, end_label, stmt->line, stmt->column);
        emit_label(gen, else_label, stmt->line, stmt->column);
        if (stmt->as.if_stmt.else_branch->kind == NODE_IF) {
            gen_if(gen, stmt->as.if_stmt.else_branch);
        } else {
            gen_stmt_list(gen, &stmt->as.if_stmt.else_branch->as.block.statements);
        }
    }
    emit_label(gen, end_label, stmt->line, stmt->column);
}

/* gearbox: the value is computed once, then compared with each label in
 * source order (a compare chain); no match goes to idle, or to the end. */
static void gen_gearbox(Gen *gen, const Node *stmt)
{
    const NodeList *clauses = &stmt->as.gearbox.clauses;
    Operand subject = gen_expr(gen, stmt->as.gearbox.subject);
    int end_label = new_label(gen);
    int default_label = stmt->as.gearbox.default_clause != NULL ? new_label(gen) : end_label;
    int *labels = xmalloc(sizeof(int) * (clauses->count > 0 ? clauses->count : 1));
    for (size_t index = 0; index < clauses->count; index++) {
        const Node *clause = clauses->items[index];
        Operand label_value = clause->as.gear_clause.label_is_char
                                  ? const_char((unsigned char)clause->as.gear_clause.label_value)
                                  : tac_const_int(clause->as.gear_clause.label_value);
        labels[index] = new_label(gen);
        tac_emit(gen->function, TAC_IF_EQ, tac_label(labels[index]), subject, label_value, clause->line, clause->column);
    }
    emit_goto(gen, default_label, stmt->line, stmt->column);
    for (size_t index = 0; index < clauses->count; index++) {
        emit_label(gen, labels[index], clauses->items[index]->line, clauses->items[index]->column);
        gen_stmt_list(gen, &clauses->items[index]->as.gear_clause.statements);
        emit_goto(gen, end_label, clauses->items[index]->line, clauses->items[index]->column);
    }
    if (stmt->as.gearbox.default_clause != NULL) {
        emit_label(gen, default_label, stmt->as.gearbox.default_clause->line, stmt->as.gearbox.default_clause->column);
        gen_stmt_list(gen, &stmt->as.gearbox.default_clause->as.gear_clause.statements);
    }
    emit_label(gen, end_label, stmt->line, stmt->column);
    free(labels);
}

/* Runs a loop body with new break/continue labels. */
static void gen_loop_body(Gen *gen, const Node *body, int break_label, int continue_label)
{
    int saved_break = gen->break_label;
    int saved_continue = gen->continue_label;
    gen->break_label = break_label;
    gen->continue_label = continue_label;
    gen_stmt_list(gen, &body->as.block.statements);
    gen->break_label = saved_break;
    gen->continue_label = saved_continue;
}

/* laps (init; B; step) S:  init; Lcond: B.code(fall, Lend); S; Lstep: step; goto Lcond; Lend: */
static void gen_for(Gen *gen, const Node *stmt)
{
    int cond_label = new_label(gen);
    int step_label = new_label(gen);
    int end_label = new_label(gen);
    gen_stmt(gen, stmt->as.for_stmt.init);
    emit_label(gen, cond_label, stmt->line, stmt->column);
    gen_cond(gen, stmt->as.for_stmt.condition, 0, end_label);
    gen_loop_body(gen, stmt->as.for_stmt.body, end_label, step_label);
    emit_label(gen, step_label, stmt->line, stmt->column);
    gen_stmt(gen, stmt->as.for_stmt.step);
    emit_goto(gen, cond_label, stmt->line, stmt->column);
    emit_label(gen, end_label, stmt->line, stmt->column);
}

/* cruise (B) S:  Lcond: B.code(fall, Lend); S; goto Lcond; Lend: */
static void gen_while(Gen *gen, const Node *stmt)
{
    int cond_label = new_label(gen);
    int end_label = new_label(gen);
    emit_label(gen, cond_label, stmt->line, stmt->column);
    gen_cond(gen, stmt->as.loop.condition, 0, end_label);
    gen_loop_body(gen, stmt->as.loop.body, end_label, cond_label);
    emit_goto(gen, cond_label, stmt->line, stmt->column);
    emit_label(gen, end_label, stmt->line, stmt->column);
}

/* rev S cruise (B);  Lbody: S; Lcond: B.code(Lbody, fall); Lend: */
static void gen_do_while(Gen *gen, const Node *stmt)
{
    int body_label = new_label(gen);
    int cond_label = new_label(gen);
    int end_label = new_label(gen);
    emit_label(gen, body_label, stmt->line, stmt->column);
    gen_loop_body(gen, stmt->as.loop.body, end_label, cond_label);
    emit_label(gen, cond_label, stmt->line, stmt->column);
    gen_cond(gen, stmt->as.loop.condition, body_label, 0);
    emit_label(gen, end_label, stmt->line, stmt->column);
}

/* honk(e1, ..., en): every argument is evaluated first (§7.9), then printed. */
static void gen_honk(Gen *gen, const Node *stmt)
{
    const NodeList *args = &stmt->as.honk.args;
    Operand *values = xmalloc(sizeof *values * (args->count > 0 ? args->count : 1));
    for (size_t index = 0; index < args->count; index++) {
        int later_call = 0;
        for (size_t later = index + 1; later < args->count; later++) {
            later_call = later_call || contains_call(args->items[later]);
        }
        values[index] = stabilize(gen, gen_expr(gen, args->items[index]), later_call, stmt->line, stmt->column);
    }
    for (size_t index = 0; index < args->count; index++) {
        tac_emit(gen->function, TAC_PRINT, no_operand(), values[index], no_operand(), stmt->line, stmt->column);
    }
    tac_emit(gen->function, TAC_PRINTLN, no_operand(), no_operand(), no_operand(), stmt->line, stmt->column);
    free(values);
}

/* refuel(x): x = read T;  refuel(a[i]): t = read T; a[i] = t */
static void gen_refuel(Gen *gen, const Node *stmt)
{
    const Node *target = stmt->as.refuel.target;
    if (target->kind == NODE_INDEX) {
        Operand index = gen_expr(gen, target->as.index.index);
        Operand value = tac_temp(gen->function, target->value_type);
        tac_emit(gen->function, TAC_READ, value, no_operand(), no_operand(), stmt->line, stmt->column);
        tac_emit(gen->function, TAC_INDEX_STORE, var_operand(target->symbol), index, value, stmt->line, stmt->column);
    } else {
        tac_emit(gen->function, TAC_READ, var_operand(target->symbol), no_operand(), no_operand(), stmt->line, stmt->column);
    }
}

/* S.code for one statement: dispatches to the translation scheme of its
 * kind; brake/bypass jump to the innermost loop's labels (Phase 5). */
static void gen_stmt(Gen *gen, const Node *stmt)
{
    switch (stmt->kind) {
    case NODE_VAR_DECL:
        gen_var_decl(gen, stmt);
        break;
    case NODE_ASSIGN:
        gen_assign(gen, stmt);
        break;
    case NODE_CALL_STMT:
        gen_call(gen, stmt->as.call_stmt.call, 0);
        break;
    case NODE_IF:
        gen_if(gen, stmt);
        break;
    case NODE_GEARBOX:
        gen_gearbox(gen, stmt);
        break;
    case NODE_FOR:
        gen_for(gen, stmt);
        break;
    case NODE_WHILE:
        gen_while(gen, stmt);
        break;
    case NODE_DO_WHILE:
        gen_do_while(gen, stmt);
        break;
    case NODE_BREAK:
        emit_goto(gen, gen->break_label, stmt->line, stmt->column);
        break;
    case NODE_CONTINUE:
        emit_goto(gen, gen->continue_label, stmt->line, stmt->column);
        break;
    case NODE_RETURN:
        if (stmt->as.return_stmt.value != NULL) {
            Operand value = gen_expr(gen, stmt->as.return_stmt.value);
            tac_emit(gen->function, TAC_RETURN, no_operand(), value, no_operand(), stmt->line, stmt->column);
        } else {
            tac_emit(gen->function, TAC_RETURN, no_operand(), no_operand(), no_operand(), stmt->line, stmt->column);
        }
        break;
    case NODE_HONK:
        gen_honk(gen, stmt);
        break;
    case NODE_REFUEL:
        gen_refuel(gen, stmt);
        break;
    default:
        /* blocks only occur as bodies, which are walked by their statement */
        internal_error("unexpected statement in gen_stmt", (int)stmt->kind);
        break;
    }
}

/* ---- functions and the program ------------------------------------------------ */

/* Appends an empty TAC function (its name, parameter count and frame size
 * come from the function's symbol; NULL for $start). */
static TacFunction *add_function(TacProgram *program, const char *name, Symbol *symbol)
{
    TacFunction *function = &program->functions[program->function_count++];
    memset(function, 0, sizeof *function);
    function->name = xstrdup(name);
    function->symbol = symbol;
    if (symbol != NULL) {
        function->param_count = symbol->param_count;
        function->frame_size = symbol->frame_size;
    }
    return function;
}

/* Collects the variables used in a function and marks those that share
 * their name with another used variable (shadowing), so the printout can
 * tell them apart as name#scope. */
void tac_compute_names(TacFunction *function)
{
    Symbol **used = NULL;
    int used_count = 0;
    int used_capacity = 0;
    free(function->renamed);
    function->renamed = NULL;
    function->renamed_count = 0;
    for (int index = 0; index < function->count; index++) {
        const Operand *operands[3];
        operands[0] = &function->code[index].result;
        operands[1] = &function->code[index].arg1;
        operands[2] = &function->code[index].arg2;
        for (int which = 0; which < 3; which++) {
            int seen = 0;
            if (operands[which]->kind != OPD_VAR) {
                continue;
            }
            for (int other = 0; other < used_count && !seen; other++) {
                seen = used[other] == operands[which]->symbol;
            }
            if (!seen) {
                if (used_count == used_capacity) {
                    used_capacity = used_capacity == 0 ? 16 : used_capacity * 2;
                    used = xrealloc(used, sizeof *used * (size_t)used_capacity);
                }
                used[used_count++] = operands[which]->symbol;
            }
        }
    }
    for (int index = 0; index < used_count; index++) {
        for (int other = 0; other < used_count; other++) {
            if (other != index && strcmp(used[index]->name, used[other]->name) == 0) {
                function->renamed = xrealloc(function->renamed,
                                             sizeof *function->renamed * (size_t)(function->renamed_count + 1));
                function->renamed[function->renamed_count++] = used[index];
                break;
            }
        }
    }
    free(used);
}

TacProgram *tac_generate(const Node *program, const SymbolTable *table)
{
    TacProgram *tac = xcalloc(1, sizeof *tac);
    Gen gen;
    int total = symtab_all_function_count(table);
    TacFunction *start;
    tac->functions = xcalloc((size_t)total + 1, sizeof *tac->functions);
    tac->global_count = symtab_global_count(table);
    memset(&gen, 0, sizeof gen);
    gen.program = tac;

    /* $start: every global, in source order, then ignite() */
    start = add_function(tac, "$start", NULL);
    gen.function = start;
    for (size_t index = 0; index < program->as.program.items.count; index++) {
        const Node *item = program->as.program.items.items[index];
        if (item->kind == NODE_VAR_DECL) {
            gen_var_decl(&gen, item);
        }
    }
    for (int index = 0; index < total; index++) {
        Symbol *function = symtab_all_function_at(table, index);
        if (strcmp(function->name, "ignite") == 0) {
            tac_emit(start, TAC_CALL, no_operand(), func_operand(function), tac_const_int(0), program->line, program->column);
        }
    }
    tac_emit(start, TAC_RETURN, no_operand(), no_operand(), no_operand(), program->line, program->column);
    tac_compute_names(start);

    /* every function, in source order */
    for (size_t index = 0; index < program->as.program.items.count; index++) {
        const Node *item = program->as.program.items.items[index];
        TacFunction *function;
        const NodeList *statements;
        if (item->kind != NODE_FUNC_DEF) {
            continue;
        }
        function = add_function(tac, item->symbol->mangled_name, item->symbol);
        gen.function = function;
        gen.break_label = 0;
        gen.continue_label = 0;
        statements = &item->as.func_def.body->as.block.statements;
        gen_stmt_list(&gen, statements);
        if (item->symbol->type == TYPE_NEUTRAL) {
            /* a neutral function returns at its closing } */
            const Node *body = item->as.func_def.body;
            tac_emit(function, TAC_RETURN, no_operand(), no_operand(), no_operand(), body->line, body->column);
        }
        tac_compute_names(function);
    }
    return tac;
}

/* Frees every function's code, the string pool and the program. */
void tac_free(TacProgram *program)
{
    if (program == NULL) {
        return;
    }
    for (int index = 0; index < program->function_count; index++) {
        free(program->functions[index].name);
        free(program->functions[index].code);
        free(program->functions[index].renamed);
    }
    free(program->functions);
    for (int index = 0; index < program->string_count; index++) {
        free(program->strings[index]);
    }
    free(program->strings);
    free(program->string_lengths);
    free(program);
}

/* ---- helpers shared with later phases ---------------------------------------- */

/* Removes the instructions Phase 6 deleted (TAC_NOP), keeping the order. */
void tac_compact(TacFunction *function)
{
    int kept = 0;
    for (int index = 0; index < function->count; index++) {
        if (function->code[index].op != TAC_NOP) {
            function->code[kept++] = function->code[index];
        }
    }
    function->count = kept;
}

int tac_is_conditional_jump(TacOp op)
{
    return (op >= TAC_IF_LT && op <= TAC_IF_NE) || op == TAC_IF_TRUE || op == TAC_IF_FALSE;
}

int tac_is_jump(TacOp op)
{
    return op == TAC_GOTO || tac_is_conditional_jump(op);
}

int tac_defines_result(const TacInstr *instr)
{
    switch (instr->op) {
    case TAC_INDEX_STORE:
    case TAC_ARRAY_DECL:
    case TAC_LABEL:
    case TAC_GOTO:
    case TAC_IF_LT: case TAC_IF_LE: case TAC_IF_GT: case TAC_IF_GE: case TAC_IF_EQ: case TAC_IF_NE:
    case TAC_IF_TRUE:
    case TAC_IF_FALSE:
    case TAC_PARAM:
    case TAC_RETURN:
    case TAC_PRINT:
    case TAC_PRINTLN:
    case TAC_NOP:
        return 0;
    case TAC_CALL:
        return instr->result.kind != OPD_NONE;
    default:
        return 1;
    }
}

int tac_operand_equal(const Operand *left, const Operand *right)
{
    if (left->kind != right->kind) {
        return 0;
    }
    switch (left->kind) {
    case OPD_NONE: return 1;
    case OPD_TEMP:
    case OPD_LABEL: return left->number == right->number;
    case OPD_VAR:
    case OPD_FUNC: return left->symbol == right->symbol;
    case OPD_CONST:
        if (left->type != right->type) {
            return 0;
        }
        switch (left->type) {
        case TYPE_RPM: return left->value.int_value == right->value.int_value;
        case TYPE_FUEL: /* bitwise, so 0.0 and -0.0 (and NaNs) stay distinct */
            return memcmp(&left->value.float_value, &right->value.float_value, sizeof(double)) == 0;
        case TYPE_CAR: return left->value.char_value == right->value.char_value;
        case TYPE_CONVOY: return left->string_index == right->string_index;
        case TYPE_IGNITION: return left->value.bool_value == right->value.bool_value;
        default: return 0;
        }
    }
    return 0;
}

const char *tac_op_symbol(TacOp op)
{
    static const char *const SYMBOLS[] = {
        "=", "+", "-", "*", "/", "%", "concat", "<", "<=", ">", ">=", "==", "!=", "minus", "not",
        "i2f", "f2i", "c2i", "i2c", "=[]", "[]=", "array", "label", "goto",
        "if<", "if<=", "if>", "if>=", "if==", "if!=", "if", "ifFalse",
        "param", "call", "return", "print", "println", "read", "nop"
    };
    _Static_assert(sizeof SYMBOLS / sizeof SYMBOLS[0] == TAC_OP_COUNT, "one symbol per TacOp");
    return SYMBOLS[op];
}

/* ---- printing -------------------------------------------------------------------- */

/* Appends one character of a char/string constant, escaped like source. */
static size_t put_escaped(char *text, size_t size, size_t used, unsigned char character, char quote)
{
    char piece[8];
    switch (character) {
    case '\n': snprintf(piece, sizeof piece, "\\n"); break;
    case '\t': snprintf(piece, sizeof piece, "\\t"); break;
    case '\r': snprintf(piece, sizeof piece, "\\r"); break;
    case '\0': snprintf(piece, sizeof piece, "\\0"); break;
    case '\\': snprintf(piece, sizeof piece, "\\\\"); break;
    default:
        if (character == (unsigned char)quote) {
            snprintf(piece, sizeof piece, "\\%c", quote);
        } else if (character < 32 || character >= 127) {
            snprintf(piece, sizeof piece, "\\x%02X", (unsigned)character);
        } else {
            piece[0] = (char)character;
            piece[1] = '\0';
        }
        break;
    }
    if (used < size) {
        used += (size_t)snprintf(text + used, size - used, "%s", piece);
    }
    return used;
}

/* Shortest round-trip text: the first precision 1..17 whose "%.*g" text
 * strtod reads back as the same double (17 digits always suffice). */
void tac_format_fuel(double value, char *text, size_t size)
{
    for (int precision = 1; precision <= 17; precision++) {
        snprintf(text, size, "%.*g", precision, value);
        if (strtod(text, NULL) == value) {
            break;
        }
    }
    if (strpbrk(text, ".eni") == NULL && strlen(text) + 2 < size) {
        strcat(text, ".0");
    }
}

/* The printed text of one operand: temporaries t<n>, labels L<n>, mangled
 * function names, variables (name#scope when shadowed), and constants in
 * source form. */
void tac_format_operand(const TacProgram *program, const TacFunction *function, const Operand *operand,
                        char *text, size_t size)
{
    switch (operand->kind) {
    case OPD_NONE:
        snprintf(text, size, "-");
        break;
    case OPD_TEMP:
        snprintf(text, size, "t%d", operand->number);
        break;
    case OPD_LABEL:
        snprintf(text, size, "L%d", operand->number);
        break;
    case OPD_FUNC:
        snprintf(text, size, "%s", operand->symbol->mangled_name);
        break;
    case OPD_VAR: {
        int renamed = 0;
        for (int index = 0; function != NULL && index < function->renamed_count && !renamed; index++) {
            renamed = function->renamed[index] == operand->symbol;
        }
        if (renamed) {
            snprintf(text, size, "%s#%d", operand->symbol->name, operand->symbol->scope_id);
        } else {
            snprintf(text, size, "%s", operand->symbol->name);
        }
        break;
    }
    case OPD_CONST:
        switch (operand->type) {
        case TYPE_RPM:
            snprintf(text, size, "%ld", (long)operand->value.int_value);
            break;
        case TYPE_FUEL:
            tac_format_fuel(operand->value.float_value, text, size);
            break;
        case TYPE_CAR: {
            size_t used = (size_t)snprintf(text, size, "'");
            used = put_escaped(text, size, used, operand->value.char_value, '\'');
            if (used < size) {
                snprintf(text + used, size - used, "'");
            }
            break;
        }
        case TYPE_IGNITION:
            snprintf(text, size, "%s", operand->value.bool_value ? "on" : "off");
            break;
        default: { /* convoy: at most 24 characters are shown */
            const char *string = program->strings[operand->string_index];
            size_t length = program->string_lengths[operand->string_index];
            /* room is kept for the longest escape (4) plus the closing ..." (4) */
            size_t used = (size_t)snprintf(text, size, "\"");
            size_t shown = 0;
            while (shown < length && shown < 24 && used + 9 < size) {
                used = put_escaped(text, size, used, (unsigned char)string[shown], '"');
                shown++;
            }
            if (used < size) {
                snprintf(text + used, size - used, shown < length ? "...\"" : "\"");
            }
            break;
        }
        }
        break;
    }
}

static const char *relop_text(TacOp op)
{
    switch (op) {
    case TAC_LT: case TAC_IF_LT: return "<";
    case TAC_LE: case TAC_IF_LE: return "<=";
    case TAC_GT: case TAC_IF_GT: return ">";
    case TAC_GE: case TAC_IF_GE: return ">=";
    case TAC_EQ: case TAC_IF_EQ: return "==";
    default: return "!=";
    }
}

void tac_format(const TacProgram *program, const TacFunction *function, const TacInstr *instr, char *text,
                size_t size)
{
    char result[96];
    char arg1[96];
    char arg2[96];
    tac_format_operand(program, function, &instr->result, result, sizeof result);
    tac_format_operand(program, function, &instr->arg1, arg1, sizeof arg1);
    tac_format_operand(program, function, &instr->arg2, arg2, sizeof arg2);
    switch (instr->op) {
    case TAC_COPY: snprintf(text, size, "%s = %s", result, arg1); break;
    case TAC_ADD: snprintf(text, size, "%s = %s + %s", result, arg1, arg2); break;
    case TAC_SUB: snprintf(text, size, "%s = %s - %s", result, arg1, arg2); break;
    case TAC_MUL: snprintf(text, size, "%s = %s * %s", result, arg1, arg2); break;
    case TAC_DIV: snprintf(text, size, "%s = %s / %s", result, arg1, arg2); break;
    case TAC_MOD: snprintf(text, size, "%s = %s %% %s", result, arg1, arg2); break;
    case TAC_CONCAT: snprintf(text, size, "%s = %s concat %s", result, arg1, arg2); break;
    case TAC_LT: case TAC_LE: case TAC_GT: case TAC_GE: case TAC_EQ: case TAC_NE:
        snprintf(text, size, "%s = %s %s %s", result, arg1, relop_text(instr->op), arg2);
        break;
    case TAC_NEG: snprintf(text, size, "%s = - %s", result, arg1); break;
    case TAC_NOT: snprintf(text, size, "%s = not %s", result, arg1); break;
    case TAC_I2F: snprintf(text, size, "%s = i2f %s", result, arg1); break;
    case TAC_F2I: snprintf(text, size, "%s = f2i %s", result, arg1); break;
    case TAC_C2I: snprintf(text, size, "%s = c2i %s", result, arg1); break;
    case TAC_I2C: snprintf(text, size, "%s = i2c %s", result, arg1); break;
    case TAC_INDEX_LOAD: snprintf(text, size, "%s = %s[%s]", result, arg1, arg2); break;
    case TAC_INDEX_STORE: snprintf(text, size, "%s[%s] = %s", result, arg1, arg2); break;
    case TAC_ARRAY_DECL: snprintf(text, size, "array %s[%s]", result, arg1); break;
    case TAC_LABEL: snprintf(text, size, "%s:", result); break;
    case TAC_GOTO: snprintf(text, size, "goto %s", result); break;
    case TAC_IF_LT: case TAC_IF_LE: case TAC_IF_GT: case TAC_IF_GE: case TAC_IF_EQ: case TAC_IF_NE:
        snprintf(text, size, "if %s %s %s goto %s", arg1, relop_text(instr->op), arg2, result);
        break;
    case TAC_IF_TRUE: snprintf(text, size, "if %s goto %s", arg1, result); break;
    case TAC_IF_FALSE: snprintf(text, size, "ifFalse %s goto %s", arg1, result); break;
    case TAC_PARAM: snprintf(text, size, "param %s", arg1); break;
    case TAC_CALL:
        if (instr->result.kind != OPD_NONE) {
            snprintf(text, size, "%s = call %s, %s", result, arg1, arg2);
        } else {
            snprintf(text, size, "call %s, %s", arg1, arg2);
        }
        break;
    case TAC_RETURN:
        if (instr->arg1.kind != OPD_NONE) {
            snprintf(text, size, "return %s", arg1);
        } else {
            snprintf(text, size, "return");
        }
        break;
    case TAC_PRINT: snprintf(text, size, "print %s", arg1); break;
    case TAC_PRINTLN: snprintf(text, size, "println"); break;
    case TAC_READ: snprintf(text, size, "%s = read %s", result, ast_type_name(instr->result.type)); break;
    case TAC_NOP: snprintf(text, size, "nop"); break;
    case TAC_OP_COUNT: snprintf(text, size, "?"); break; /* not an operation */
    }
}

void tac_print_function(const TacProgram *program, const TacFunction *function, FILE *out)
{
    if (function->symbol == NULL) {
        fprintf(out, "function %s  (sets the globals, then calls ignite)\n", function->name);
    } else {
        fprintf(out, "function %s  (%d param%s, %d frame slot%s, %d temporar%s)\n", function->name,
                function->param_count, function->param_count == 1 ? "" : "s", function->frame_size,
                function->frame_size == 1 ? "" : "s", function->temp_count, function->temp_count == 1 ? "y" : "ies");
    }
    for (int index = 0; index < function->count; index++) {
        const TacInstr *instr = &function->code[index];
        char text[400];
        char result[96];
        char arg1[96];
        char arg2[96];
        tac_format(program, function, instr, text, sizeof text);
        tac_format_operand(program, function, &instr->result, result, sizeof result);
        tac_format_operand(program, function, &instr->arg1, arg1, sizeof arg1);
        tac_format_operand(program, function, &instr->arg2, arg2, sizeof arg2);
        fprintf(out, "  %4d  %-34s (%s, %s, %s, %s)\n", index + 1, text, tac_op_symbol(instr->op), arg1, arg2,
                result);
    }
}

void tac_print(const TacProgram *program, FILE *out)
{
    fprintf(out, "Three-address code (quadruples: op, arg1, arg2, result)\n");
    for (int index = 0; index < program->function_count; index++) {
        fprintf(out, "\n");
        tac_print_function(program, &program->functions[index], out);
    }
}
