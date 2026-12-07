/*
 * semantic.c — Phase 4: semantic analysis of TORQUE (see semantic.h).
 *
 * Two passes over the AST (LANGUAGE_SPEC.md §6.4, §8):
 *   pass 1  collect every function signature (overloads, entry point), then
 *           every global variable, so that both are visible everywhere;
 *   pass 2  check every function body: scopes, declarations, statements and
 *           expressions, return paths.
 *
 * Attribute grammar view (docs/phase4_semantics.md):
 *   - check_expr computes the synthesized attributes `type` and `val` of an
 *     expression from those of its children (S-attributed definition);
 *   - check_declarator receives the declared type and `bolted` flag of its
 *     declaration list as inherited attributes (L-attributed definition).
 */
#include "semantic.h"

#include "diag.h"
#include "util.h"

#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* State of the analysis while walking one function body. */
typedef struct {
    SymbolTable *table;
    Symbol *function;  /* the function whose body is being checked */
    int loop_depth;    /* enclosing laps/cruise/rev bodies (for brake/bypass) */
    int next_slot;     /* next free frame slot of the current function */
} Checker;

static void semantic_error(const Node *node, const char *format, ...)
{
    char message[512];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof message, format, args);
    va_end(args);
    diag_error(PHASE_SEM, node->line, node->column, "%s", message);
}

/* ---- type helpers -------------------------------------------------------------- */

static int is_numeric(BaseType type)
{
    return type == TYPE_RPM || type == TYPE_FUEL;
}

/* Sets the synthesized attributes of an expression node. */
static void set_type(Node *node, BaseType type, int is_array)
{
    node->is_typed = 1;
    node->value_type = type;
    node->value_is_array = is_array;
}

static void set_constant_int(Node *node, int32_t value)
{
    node->has_constant = 1;
    node->constant.int_value = value;
}

static void set_constant_float(Node *node, double value)
{
    node->has_constant = 1;
    node->constant.float_value = value;
}

static void set_constant_bool(Node *node, int value)
{
    node->has_constant = 1;
    node->constant.bool_value = value != 0;
}

/* The value of a numeric constant as a double (for fuel folding). */
static double constant_as_double(const Node *node)
{
    return node->value_type == TYPE_FUEL ? node->constant.float_value
                                            : (double)node->constant.int_value;
}

/* "rpm", "rpm[]" (whole array) or "<error>" for messages. */
static const char *type_text(const Node *node)
{
    static char buffers[4][32];
    static int next = 0;
    char *text = buffers[next];
    next = (next + 1) % 4;
    snprintf(text, sizeof buffers[0], "%s%s", ast_type_name(node->value_type),
             node->value_is_array ? "[]" : "");
    return text;
}

/* Type conversion (§5.1): if the target is fuel and the expression is a
 * rpm scalar, wraps it in an explicit NODE_WIDEN node (rpm -> fuel).
 * slot is the parent's pointer to the expression, so the tree is rewritten
 * in place. */
static void widen_if_needed(Node **slot, BaseType target)
{
    Node *expr = *slot;
    Node *widen;
    if (target != TYPE_FUEL || expr->value_type != TYPE_RPM || expr->value_is_array) {
        return;
    }
    widen = ast_new(NODE_WIDEN, expr->line, expr->column);
    widen->as.cast.target_type = TYPE_FUEL;
    widen->as.cast.operand = expr;
    set_type(widen, TYPE_FUEL, 0);
    if (expr->has_constant) {
        set_constant_float(widen, (double)expr->constant.int_value);
    }
    *slot = widen;
}

/* Assignment compatibility (§5.4): V can be stored in T if V = T, or if T
 * is fuel and V is rpm. Error type is compatible with everything (the
 * error was already reported). */
static int assignable(BaseType target, const Node *value)
{
    if (value->value_type == TYPE_ERROR || target == TYPE_ERROR) {
        return 1;
    }
    if (value->value_is_array) {
        return 0;
    }
    return value->value_type == target || (target == TYPE_FUEL && value->value_type == TYPE_RPM);
}

/* ---- expressions (S-attributed: type and val are synthesized) ------------------ */

static void check_expr(Checker *checker, Node **slot);

/* Checks an expression that must be a scalar value (not a whole array). */
static void check_value(Checker *checker, Node **slot)
{
    Node *expr;
    check_expr(checker, slot);
    expr = *slot;
    if (expr->value_is_array) {
        semantic_error(expr, "array '%s' used where a single value is needed",
                       expr->kind == NODE_VAR_REF ? expr->as.var_ref.name : "?");
        set_type(expr, TYPE_ERROR, 0);
    }
}

/* A `ignition` condition (steer, loops). */
static void check_condition(Checker *checker, Node **slot, const char *construct)
{
    check_value(checker, slot);
    if ((*slot)->value_type != TYPE_IGNITION && (*slot)->value_type != TYPE_ERROR) {
        semantic_error(*slot, "the condition of '%s' must be ignition, not %s", construct, type_text(*slot));
    }
}

static void check_literal(Node *node)
{
    switch (node->kind) {
    case NODE_INT_LIT:
        set_type(node, TYPE_RPM, 0);
        set_constant_int(node, node->as.int_value);
        break;
    case NODE_FLOAT_LIT:
        set_type(node, TYPE_FUEL, 0);
        set_constant_float(node, node->as.float_value);
        break;
    case NODE_CHAR_LIT:
        set_type(node, TYPE_CAR, 0);
        node->has_constant = 1;
        node->constant.char_value = node->as.char_value;
        break;
    case NODE_STRING_LIT:
        set_type(node, TYPE_CONVOY, 0); /* strings are not folded */
        break;
    case NODE_BOOL_LIT:
        set_type(node, TYPE_IGNITION, 0);
        set_constant_bool(node, node->as.bool_value);
        break;
    default:
        break;
    }
}

/* Name use: links the node to the visible variable (static scoping). */
static Symbol *resolve_variable(Checker *checker, Node *node, const char *name)
{
    Symbol *symbol = symtab_lookup(checker->table, name);
    if (symbol == NULL) {
        if (symtab_function_count(checker->table, name) > 0) {
            semantic_error(node, "'%s' is a function, not a variable", name);
        } else {
            semantic_error(node, "'%s' is not declared", name);
        }
        return NULL;
    }
    node->symbol = symbol;
    return symbol;
}

static void check_var_ref(Checker *checker, Node *node)
{
    Symbol *symbol = resolve_variable(checker, node, node->as.var_ref.name);
    if (symbol == NULL) {
        set_type(node, TYPE_ERROR, 0);
        return;
    }
    set_type(node, symbol->type, symbol->is_array);
}

static void check_index(Checker *checker, Node *node)
{
    Symbol *symbol = resolve_variable(checker, node, node->as.index.name);
    check_value(checker, &node->as.index.index);
    if (node->as.index.index->value_type != TYPE_RPM && node->as.index.index->value_type != TYPE_ERROR) {
        semantic_error(node->as.index.index, "an array index must be rpm, not %s",
                       type_text(node->as.index.index));
    }
    if (symbol == NULL) {
        set_type(node, TYPE_ERROR, 0);
        return;
    }
    if (!symbol->is_array) {
        semantic_error(node, "'%s' is not an array, so it cannot be indexed", symbol->name);
        set_type(node, TYPE_ERROR, 0);
        return;
    }
    set_type(node, symbol->type, 0);
}

/* Overload resolution (§8): cost 0 per exact match, 1 per rpm -> fuel
 * widening; the unique cheapest candidate wins. Returns the cost, or -1 if
 * the candidate cannot accept these arguments. */
static int call_cost(const Symbol *function, const NodeList *args)
{
    int cost = 0;
    for (size_t index = 0; index < args->count; index++) {
        const Node *arg = args->items[index];
        BaseType param_type = function->param_types[index];
        if (function->param_is_array[index]) {
            if (!arg->value_is_array || arg->value_type != param_type) {
                return -1;
            }
        } else if (arg->value_is_array) {
            return -1;
        } else if (arg->value_type == param_type) {
            /* exact match: cost 0 */
        } else if (param_type == TYPE_FUEL && arg->value_type == TYPE_RPM) {
            cost++;
        } else {
            return -1;
        }
    }
    return cost;
}

/* "f(rpm, fuel[])" for messages. */
static void format_call(const Node *call, char *text, size_t size)
{
    size_t used = (size_t)snprintf(text, size, "%s(", call->as.call.name);
    for (size_t index = 0; index < call->as.call.args.count && used < size; index++) {
        used += (size_t)snprintf(text + used, size - used, "%s%s", index > 0 ? ", " : "",
                                 type_text(call->as.call.args.items[index]));
    }
    if (used < size) {
        snprintf(text + used, size - used, ")");
    }
}

/* Checks a call: arguments first (left to right), then overload resolution,
 * then widening of the arguments that need it. allow_neutral: a call statement
 * may call a neutral function; a call inside an expression may not. */
static void check_call(Checker *checker, Node *node, int allow_neutral)
{
    NodeList *args = &node->as.call.args;
    int candidates = symtab_function_count(checker->table, node->as.call.name);
    int total = symtab_all_function_count(checker->table);
    Symbol *only = NULL; /* the candidate, when there is exactly one */
    Symbol *best = NULL;
    int best_cost = -1;
    int ties = 0;
    int argument_error = 0;
    char signature[256];

    for (size_t index = 0; index < args->count; index++) {
        check_expr(checker, &args->items[index]);
        if (args->items[index]->value_type == TYPE_ERROR) {
            argument_error = 1;
        }
    }
    set_type(node, TYPE_ERROR, 0);
    if (candidates == 0) {
        if (symtab_lookup(checker->table, node->as.call.name) != NULL) {
            semantic_error(node, "'%s' is a variable, not a function", node->as.call.name);
        } else {
            semantic_error(node, "function '%s' is not declared", node->as.call.name);
        }
        return;
    }
    if (argument_error) {
        return; /* the argument's error was reported; don't guess an overload */
    }
    /* one pass over all functions (not symtab_function_at per candidate,
     * which would make thousands of overloads slow) */
    for (int index = 0; index < total; index++) {
        Symbol *candidate = symtab_all_function_at(checker->table, index);
        int cost;
        if (strcmp(candidate->name, node->as.call.name) != 0) {
            continue;
        }
        only = candidate;
        if ((size_t)candidate->param_count != args->count) {
            continue;
        }
        cost = call_cost(candidate, args);
        if (cost < 0) {
            continue;
        }
        if (best == NULL || cost < best_cost) {
            best = candidate;
            best_cost = cost;
            ties = 0;
        } else if (cost == best_cost) {
            ties++;
        }
    }
    format_call(node, signature, sizeof signature);
    if (best == NULL) {
        if (candidates == 1 && only != NULL) {
            if ((size_t)only->param_count != args->count) {
                semantic_error(node, "'%s' expects %d argument%s, but %lu %s given", node->as.call.name,
                               only->param_count, only->param_count == 1 ? "" : "s",
                               (unsigned long)args->count, args->count == 1 ? "was" : "were");
                return;
            }
        }
        semantic_error(node, "no matching function for call %s", signature);
        return;
    }
    if (ties > 0) {
        semantic_error(node, "ambiguous call %s: %d functions match equally well", signature, ties + 1);
        return;
    }
    node->symbol = best;
    for (size_t index = 0; index < args->count; index++) {
        if (!best->param_is_array[index]) {
            widen_if_needed(&args->items[index], best->param_types[index]);
        }
    }
    if (best->type == TYPE_NEUTRAL && !allow_neutral) {
        semantic_error(node, "'%s' returns neutral, so it has no value to use here", node->as.call.name);
        return;
    }
    set_type(node, best->type, 0);
}

static void check_unary(Checker *checker, Node *node)
{
    Node *operand;
    check_value(checker, &node->as.unary.operand);
    operand = node->as.unary.operand;
    if (operand->value_type == TYPE_ERROR) {
        set_type(node, TYPE_ERROR, 0);
        return;
    }
    if (node->as.unary.op == OP_NEG) {
        if (!is_numeric(operand->value_type)) {
            semantic_error(node, "unary '-' needs a rpm or fuel operand, not %s", type_text(operand));
            set_type(node, TYPE_ERROR, 0);
            return;
        }
        set_type(node, operand->value_type, 0);
        if (operand->has_constant) {
            if (operand->value_type == TYPE_RPM) {
                /* wraps: -(-2147483648) == -2147483648 (§4.3) */
                set_constant_int(node, (int32_t)(0u - (uint32_t)operand->constant.int_value));
            } else {
                set_constant_float(node, -operand->constant.float_value);
            }
        }
    } else { /* OP_NOT */
        if (operand->value_type != TYPE_IGNITION) {
            semantic_error(node, "'not' needs a ignition operand, not %s", type_text(operand));
            set_type(node, TYPE_ERROR, 0);
            return;
        }
        set_type(node, TYPE_IGNITION, 0);
        if (operand->has_constant) {
            set_constant_bool(node, !operand->constant.bool_value);
        }
    }
}

/* Compile-time evaluation (the `val` attribute) of rpm arithmetic, with
 * the runtime semantics of §4.3: wrap-around, truncating division. Returns
 * 0 (no constant) for division by zero, which is a runtime error. */
static int fold_rpm(Operator op, int32_t left, int32_t right, int32_t *result)
{
    uint32_t unsigned_left = (uint32_t)left;
    uint32_t unsigned_right = (uint32_t)right;
    switch (op) {
    case OP_ADD: *result = (int32_t)(unsigned_left + unsigned_right); return 1;
    case OP_SUB: *result = (int32_t)(unsigned_left - unsigned_right); return 1;
    case OP_MUL: *result = (int32_t)(unsigned_left * unsigned_right); return 1;
    case OP_DIV:
    case OP_MOD:
        if (right == 0) {
            return 0;
        }
        if (left == INT32_MIN && right == -1) {
            *result = (op == OP_DIV) ? INT32_MIN : 0;
            return 1;
        }
        *result = (op == OP_DIV) ? left / right : left % right;
        return 1;
    default:
        return 0;
    }
}

/* Folds a binary operation whose operands are both constants. */
static void fold_binary(Node *node, const Node *left, const Node *right)
{
    Operator op = node->as.binary.op;
    if (!left->has_constant || !right->has_constant) {
        return;
    }
    if (op == OP_AND || op == OP_OR) {
        int value = (op == OP_AND) ? (left->constant.bool_value && right->constant.bool_value)
                                   : (left->constant.bool_value || right->constant.bool_value);
        set_constant_bool(node, value);
        return;
    }
    if (left->value_type == TYPE_IGNITION || left->value_type == TYPE_CAR) {
        int left_value = left->value_type == TYPE_IGNITION ? left->constant.bool_value : left->constant.char_value;
        int right_value = right->value_type == TYPE_IGNITION ? right->constant.bool_value : right->constant.char_value;
        switch (op) {
        case OP_EQ: set_constant_bool(node, left_value == right_value); break;
        case OP_NE: set_constant_bool(node, left_value != right_value); break;
        case OP_LT: set_constant_bool(node, left_value < right_value); break;
        case OP_LE: set_constant_bool(node, left_value <= right_value); break;
        case OP_GT: set_constant_bool(node, left_value > right_value); break;
        case OP_GE: set_constant_bool(node, left_value >= right_value); break;
        default: break;
        }
        return;
    }
    if (left->value_type == TYPE_RPM && right->value_type == TYPE_RPM) {
        int32_t a = left->constant.int_value;
        int32_t b = right->constant.int_value;
        int32_t result;
        switch (op) {
        case OP_LT: set_constant_bool(node, a < b); return;
        case OP_LE: set_constant_bool(node, a <= b); return;
        case OP_GT: set_constant_bool(node, a > b); return;
        case OP_GE: set_constant_bool(node, a >= b); return;
        case OP_EQ: set_constant_bool(node, a == b); return;
        case OP_NE: set_constant_bool(node, a != b); return;
        default:
            if (fold_rpm(op, a, b, &result)) {
                set_constant_int(node, result);
            }
            return;
        }
    }
    {
        double a = constant_as_double(left);
        double b = constant_as_double(right);
        switch (op) {
        case OP_ADD: set_constant_float(node, a + b); break;
        case OP_SUB: set_constant_float(node, a - b); break;
        case OP_MUL: set_constant_float(node, a * b); break;
        case OP_DIV:
            if (b != 0.0) {
                set_constant_float(node, a / b);
            }
            break;
        case OP_LT: set_constant_bool(node, a < b); break;
        case OP_LE: set_constant_bool(node, a <= b); break;
        case OP_GT: set_constant_bool(node, a > b); break;
        case OP_GE: set_constant_bool(node, a >= b); break;
        case OP_EQ: set_constant_bool(node, a == b); break;
        case OP_NE: set_constant_bool(node, a != b); break;
        default: break;
        }
    }
}

/* Type checking of a binary operator (the table of §4.2). */
static void check_binary(Checker *checker, Node *node)
{
    Operator op = node->as.binary.op;
    Node *left;
    Node *right;
    BaseType left_type;
    BaseType right_type;
    BaseType result = TYPE_ERROR;
    int ok = 0;

    check_value(checker, &node->as.binary.left);
    check_value(checker, &node->as.binary.right);
    left = node->as.binary.left;
    right = node->as.binary.right;
    left_type = left->value_type;
    right_type = right->value_type;
    if (left_type == TYPE_ERROR || right_type == TYPE_ERROR) {
        set_type(node, TYPE_ERROR, 0);
        return;
    }
    switch (op) {
    case OP_ADD:
        if (left_type == TYPE_CONVOY && right_type == TYPE_CONVOY) {
            ok = 1;
            result = TYPE_CONVOY;
            break;
        }
        /* fall through - numeric + */
    case OP_SUB:
    case OP_MUL:
    case OP_DIV:
        if (is_numeric(left_type) && is_numeric(right_type)) {
            ok = 1;
            result = (left_type == TYPE_RPM && right_type == TYPE_RPM) ? TYPE_RPM : TYPE_FUEL;
        }
        break;
    case OP_MOD:
        ok = left_type == TYPE_RPM && right_type == TYPE_RPM;
        result = TYPE_RPM;
        break;
    case OP_LT:
    case OP_LE:
    case OP_GT:
    case OP_GE:
        ok = (is_numeric(left_type) && is_numeric(right_type))
             || (left_type == TYPE_CAR && right_type == TYPE_CAR);
        result = TYPE_IGNITION;
        break;
    case OP_EQ:
    case OP_NE:
        ok = left_type == right_type || (is_numeric(left_type) && is_numeric(right_type));
        result = TYPE_IGNITION;
        break;
    case OP_AND:
    case OP_OR:
        ok = left_type == TYPE_IGNITION && right_type == TYPE_IGNITION;
        result = TYPE_IGNITION;
        break;
    default:
        break;
    }
    if (!ok) {
        semantic_error(node, "operator '%s' cannot be applied to %s and %s", ast_operator_text(op),
                       type_text(left), type_text(right));
        set_type(node, TYPE_ERROR, 0);
        return;
    }
    /* mixed rpm/fuel: the rpm side is widened (§5.1) */
    if (is_numeric(left_type) && is_numeric(right_type) && left_type != right_type) {
        widen_if_needed(&node->as.binary.left, TYPE_FUEL);
        widen_if_needed(&node->as.binary.right, TYPE_FUEL);
    }
    set_type(node, result, 0);
    fold_binary(node, node->as.binary.left, node->as.binary.right);
}

/* Explicit casts (§5.3). */
static void check_cast(Checker *checker, Node *node)
{
    BaseType target = node->as.cast.target_type;
    Node *operand;
    BaseType from;
    int ok;
    check_value(checker, &node->as.cast.operand);
    operand = node->as.cast.operand;
    from = operand->value_type;
    if (from == TYPE_ERROR) {
        set_type(node, TYPE_ERROR, 0);
        return;
    }
    ok = (target == TYPE_RPM && (from == TYPE_RPM || from == TYPE_FUEL || from == TYPE_CAR))
         || (target == TYPE_FUEL && (from == TYPE_RPM || from == TYPE_FUEL))
         || (target == TYPE_CAR && (from == TYPE_CAR || from == TYPE_RPM));
    if (!ok) {
        semantic_error(node, "cannot convert %s to %s", type_text(operand), ast_type_name(target));
        set_type(node, TYPE_ERROR, 0);
        return;
    }
    set_type(node, target, 0);
    if (!operand->has_constant) {
        return;
    }
    if (target == TYPE_RPM) {
        if (from == TYPE_RPM) {
            set_constant_int(node, operand->constant.int_value);
        } else if (from == TYPE_CAR) {
            set_constant_int(node, operand->constant.char_value);
        } else {
            double truncated = trunc(operand->constant.float_value);
            if (isfinite(truncated) && truncated >= -2147483648.0 && truncated <= 2147483647.0) {
                set_constant_int(node, (int32_t)truncated);
            } /* else: runtime error, not a constant */
        }
    } else if (target == TYPE_FUEL) {
        set_constant_float(node, constant_as_double(operand));
    } else if (from == TYPE_CAR) {
        node->has_constant = 1;
        node->constant.char_value = operand->constant.char_value;
    } else if (operand->constant.int_value >= 0 && operand->constant.int_value <= 255) {
        node->has_constant = 1;
        node->constant.char_value = (unsigned char)operand->constant.int_value;
    }
}

/* Synthesizes type (and val) for an expression; *slot may be replaced by a
 * NODE_WIDEN wrapper inside the children, never the node itself. */
static void check_expr(Checker *checker, Node **slot)
{
    Node *node = *slot;
    switch (node->kind) {
    case NODE_INT_LIT:
    case NODE_FLOAT_LIT:
    case NODE_CHAR_LIT:
    case NODE_STRING_LIT:
    case NODE_BOOL_LIT:
        check_literal(node);
        break;
    case NODE_VAR_REF:
        check_var_ref(checker, node);
        break;
    case NODE_INDEX:
        check_index(checker, node);
        break;
    case NODE_CALL:
        check_call(checker, node, 0);
        break;
    case NODE_UNARY:
        check_unary(checker, node);
        break;
    case NODE_BINARY:
        check_binary(checker, node);
        break;
    case NODE_CAST:
        check_cast(checker, node);
        break;
    default:
        set_type(node, TYPE_ERROR, 0); /* not reached: no syntax errors get here */
        break;
    }
}

/* ---- declarations (L-attributed: type and bolted are inherited) ---------------- */

/* A variable, parameter or global may not share its name with a function
 * (§6.4). Returns 1 if the name is free. */
static int check_not_function_name(Checker *checker, const Node *node, const char *name)
{
    if (symtab_function_count(checker->table, name) > 0) {
        semantic_error(node, "'%s' is already the name of a function", name);
        return 0;
    }
    return 1;
}

/* Reports a redeclaration in the current scope. Returns 1 if the name is new. */
static int check_not_redeclared(Checker *checker, const Node *node, const char *name)
{
    Symbol *previous = symtab_lookup_current(checker->table, name);
    if (previous != NULL) {
        semantic_error(node, "'%s' is already declared in this scope (at %d:%d)", name, previous->line,
                       previous->column);
        return 0;
    }
    return 1;
}

/* True for a literal, or '-' applied to a numeric literal: what a global
 * initializer may be (§6.4). */
static int is_literal_initializer(const Node *expr)
{
    if (expr->kind == NODE_UNARY && expr->as.unary.op == OP_NEG) {
        expr = expr->as.unary.operand;
        return expr->kind == NODE_INT_LIT || expr->kind == NODE_FLOAT_LIT;
    }
    return expr->kind == NODE_INT_LIT || expr->kind == NODE_FLOAT_LIT || expr->kind == NODE_CHAR_LIT
           || expr->kind == NODE_STRING_LIT || expr->kind == NODE_BOOL_LIT;
}

/* Checks one initializer value against the declared (inherited) type and
 * inserts the widening conversion if needed. */
static void check_initializer(Checker *checker, Node **slot, BaseType type, int global, const char *name)
{
    if (global && !is_literal_initializer(*slot)) {
        semantic_error(*slot, "the initializer of global '%s' must be a literal", name);
        return; /* not checked further: one error for one mistake */
    }
    check_value(checker, slot);
    if (!assignable(type, *slot)) {
        semantic_error(*slot, "cannot initialize %s '%s' with a value of type %s", ast_type_name(type), name,
                       type_text(*slot));
        return;
    }
    widen_if_needed(slot, type);
}

/* <declarator> with inherited attributes type, is_bolted (from the
 * enclosing <var_decl>) and kind (global or local). The name is declared
 * only after its initializer has been checked (§6.1). */
static void check_declarator(Checker *checker, Node *declarator, BaseType type, int is_bolted, SymbolKind kind)
{
    const char *name = declarator->as.declarator.name;
    int global = kind == SYM_GLOBAL;
    Symbol *symbol;
    int name_ok;

    if (declarator->as.declarator.is_array) {
        if (is_bolted) {
            semantic_error(declarator, "'bolted' applies to scalars only; '%s' is an array", name);
        }
        if (declarator->as.declarator.array_size < 1) {
            semantic_error(declarator, "the size of array '%s' must be at least 1", name);
        }
        if (declarator->as.declarator.has_init_list) {
            NodeList *items = &declarator->as.declarator.init_list;
            if (declarator->as.declarator.array_size >= 1
                && items->count > (size_t)declarator->as.declarator.array_size) {
                semantic_error(items->items[declarator->as.declarator.array_size],
                               "too many initializers for '%s[%ld]' (%lu given)", name,
                               (long)declarator->as.declarator.array_size, (unsigned long)items->count);
            }
            for (size_t index = 0; index < items->count; index++) {
                check_initializer(checker, &items->items[index], type, global, name);
            }
        }
    } else if (declarator->as.declarator.init != NULL) {
        check_initializer(checker, &declarator->as.declarator.init, type, global, name);
    } else if (is_bolted) {
        semantic_error(declarator, "bolted '%s' must be initialized", name);
    }

    name_ok = check_not_redeclared(checker, declarator, name);
    name_ok = check_not_function_name(checker, declarator, name) && name_ok;
    if (!name_ok) {
        return;
    }
    symbol = symtab_declare(checker->table, name, kind, type, declarator->line, declarator->column);
    symbol->is_array = declarator->as.declarator.is_array;
    symbol->array_size = declarator->as.declarator.array_size;
    symbol->is_bolted = is_bolted && !declarator->as.declarator.is_array; /* a bolted array was reported above */
    if (!global) {
        symbol->offset = checker->next_slot++;
    }
    declarator->symbol = symbol;
}

/* <var_decl>: passes its type and bolted flag down to every declarator. */
static void check_var_decl(Checker *checker, Node *decl, SymbolKind kind)
{
    for (size_t index = 0; index < decl->as.var_decl.declarators.count; index++) {
        check_declarator(checker, decl->as.var_decl.declarators.items[index], decl->as.var_decl.type,
                         decl->as.var_decl.is_bolted, kind);
    }
}

/* ---- statements ------------------------------------------------------------------ */

static int check_stmt(Checker *checker, Node *stmt);

/* Checks a statement list in the current scope. Returns 1 if it always
 * returns (some statement in it always returns, §8). */
static int check_stmt_list(Checker *checker, NodeList *statements)
{
    int returns = 0;
    for (size_t index = 0; index < statements->count; index++) {
        if (check_stmt(checker, statements->items[index])) {
            returns = 1;
        }
    }
    return returns;
}

/* A { } body in a new block scope. */
static int check_block(Checker *checker, Node *block, const char *what)
{
    char description[96];
    int returns;
    snprintf(description, sizeof description, "%s @%d:%d", what, block->line, block->column);
    symtab_open_scope(checker->table, description);
    returns = check_stmt_list(checker, &block->as.block.statements);
    symtab_close_scope(checker->table);
    return returns;
}

/* The target of an assignment or refuel: a non-bolted scalar variable or an
 * array element. Returns the target's type (TYPE_ERROR after an error). */
static BaseType check_target(Checker *checker, Node *target, const char *action)
{
    Symbol *symbol;
    if (target->kind == NODE_INDEX) {
        check_index(checker, target);
        symbol = target->symbol;
    } else {
        check_var_ref(checker, target);
        symbol = target->symbol;
        if (symbol != NULL && symbol->is_array) {
            semantic_error(target, "cannot %s a whole array '%s'", action, symbol->name);
            return TYPE_ERROR;
        }
    }
    if (symbol != NULL && symbol->is_bolted) {
        semantic_error(target, "cannot %s bolted '%s'", action, symbol->name);
        return TYPE_ERROR;
    }
    return target->value_type;
}

/* The operator of a compound assignment: += is +, ... */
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

/* x = e  and  x op= e  (§6.2). For op=, the type of "x op e" must be
 * valid and assignable to x. */
static void check_assign(Checker *checker, Node *assign)
{
    BaseType target_type = check_target(checker, assign->as.assign.target, "assign to");
    Node *value;
    check_value(checker, &assign->as.assign.value);
    value = assign->as.assign.value;
    if (target_type == TYPE_ERROR || value->value_type == TYPE_ERROR) {
        return;
    }
    if (assign->as.assign.op == OP_ASSIGN) {
        if (!assignable(target_type, value)) {
            semantic_error(assign, "cannot assign a value of type %s to %s '%s'", type_text(value),
                           ast_type_name(target_type), assign->as.assign.target->symbol->name);
            return;
        }
    } else {
        Operator op = binary_of_assign(assign->as.assign.op);
        int ok;
        BaseType result;
        if (op == OP_ADD && target_type == TYPE_CONVOY && value->value_type == TYPE_CONVOY) {
            ok = 1;
            result = TYPE_CONVOY;
        } else if (op == OP_MOD) {
            ok = target_type == TYPE_RPM && value->value_type == TYPE_RPM;
            result = TYPE_RPM;
        } else {
            ok = is_numeric(target_type) && is_numeric(value->value_type);
            result = (target_type == TYPE_RPM && value->value_type == TYPE_RPM) ? TYPE_RPM : TYPE_FUEL;
        }
        if (!ok) {
            semantic_error(assign, "operator '%s' cannot be applied to %s and %s",
                           ast_operator_text(assign->as.assign.op), ast_type_name(target_type), type_text(value));
            return;
        }
        if (result != target_type) {
            semantic_error(assign, "the result of '%s' is %s, which cannot be stored in %s '%s'",
                           ast_operator_text(assign->as.assign.op), ast_type_name(result),
                           ast_type_name(target_type), assign->as.assign.target->symbol->name);
            return;
        }
    }
    widen_if_needed(&assign->as.assign.value, target_type);
}

static int check_if(Checker *checker, Node *node)
{
    int then_returns;
    int else_returns = 0;
    check_condition(checker, &node->as.if_stmt.condition, "steer");
    then_returns = check_block(checker, node->as.if_stmt.then_block, "steer block");
    if (node->as.if_stmt.else_branch != NULL) {
        if (node->as.if_stmt.else_branch->kind == NODE_IF) {
            else_returns = check_if(checker, node->as.if_stmt.else_branch);
        } else {
            else_returns = check_block(checker, node->as.if_stmt.else_branch, "detour block");
        }
    }
    /* always returns only with a final detour and every branch returning */
    return then_returns && else_returns;
}

/* A gear/idle clause: its own block scope (§7.3). */
static int check_clause(Checker *checker, Node *clause)
{
    char description[96];
    int returns;
    if (clause->as.gear_clause.is_default) {
        snprintf(description, sizeof description, "idle clause @%d:%d", clause->line, clause->column);
    } else {
        snprintf(description, sizeof description, "gear clause @%d:%d", clause->line, clause->column);
    }
    symtab_open_scope(checker->table, description);
    returns = check_stmt_list(checker, &clause->as.gear_clause.statements);
    symtab_close_scope(checker->table);
    return returns;
}

/* The text of a char as in source (\n, \x01, A), so a message stays on one line. */
static void escape_char(unsigned char character, char *text, size_t size)
{
    switch (character) {
    case '\n': snprintf(text, size, "\\n"); break;
    case '\t': snprintf(text, size, "\\t"); break;
    case '\r': snprintf(text, size, "\\r"); break;
    case '\0': snprintf(text, size, "\\0"); break;
    case '\\': snprintf(text, size, "\\\\"); break;
    case '\'': snprintf(text, size, "\\'"); break;
    default:
        if (character < 32 || character >= 127) {
            snprintf(text, size, "\\x%02X", (unsigned)character);
        } else {
            snprintf(text, size, "%c", character);
        }
        break;
    }
}

/* gearbox: subject rpm or car; labels of the same type, no duplicates. */
static int check_gearbox(Checker *checker, Node *node)
{
    Node *subject;
    BaseType subject_type;
    int all_return = 1;
    check_value(checker, &node->as.gearbox.subject);
    subject = node->as.gearbox.subject;
    subject_type = subject->value_type;
    if (subject_type != TYPE_RPM && subject_type != TYPE_CAR && subject_type != TYPE_ERROR) {
        semantic_error(subject, "a gearbox needs a rpm or car value, not %s", type_text(subject));
        subject_type = TYPE_ERROR;
    }
    for (size_t index = 0; index < node->as.gearbox.clauses.count; index++) {
        Node *clause = node->as.gearbox.clauses.items[index];
        int is_char = clause->as.gear_clause.label_is_char;
        if (subject_type == TYPE_RPM && is_char) {
            char label[8];
            escape_char((unsigned char)clause->as.gear_clause.label_value, label, sizeof label);
            semantic_error(clause, "gear label '%s' is a car, but the gearbox value is rpm", label);
        } else if (subject_type == TYPE_CAR && !is_char) {
            semantic_error(clause, "gear label %ld is a rpm, but the gearbox value is car",
                           (long)clause->as.gear_clause.label_value);
        }
        for (size_t earlier = 0; earlier < index; earlier++) {
            Node *other = node->as.gearbox.clauses.items[earlier];
            if (other->as.gear_clause.label_is_char == is_char
                && other->as.gear_clause.label_value == clause->as.gear_clause.label_value) {
                semantic_error(clause, "duplicate gear label (first used at %d:%d)", other->line, other->column);
                break;
            }
        }
        if (!check_clause(checker, clause)) {
            all_return = 0;
        }
    }
    if (node->as.gearbox.default_clause == NULL) {
        return 0;
    }
    return check_clause(checker, node->as.gearbox.default_clause) && all_return;
}

/* laps (init; cond; step) body: the init variable has its own scope around
 * the loop (§7.4). */
static int check_for(Checker *checker, Node *node)
{
    char description[96];
    snprintf(description, sizeof description, "laps header @%d:%d", node->line, node->column);
    symtab_open_scope(checker->table, description);
    if (node->as.for_stmt.init->kind == NODE_VAR_DECL) {
        check_var_decl(checker, node->as.for_stmt.init, SYM_LOCAL);
    } else {
        check_assign(checker, node->as.for_stmt.init);
    }
    check_condition(checker, &node->as.for_stmt.condition, "laps");
    check_assign(checker, node->as.for_stmt.step);
    checker->loop_depth++;
    check_block(checker, node->as.for_stmt.body, "laps body");
    checker->loop_depth--;
    symtab_close_scope(checker->table);
    return 0; /* loops never count as always returning */
}

static int check_loop(Checker *checker, Node *node)
{
    if (node->kind == NODE_WHILE) {
        check_condition(checker, &node->as.loop.condition, "cruise");
        checker->loop_depth++;
        check_block(checker, node->as.loop.body, "cruise body");
        checker->loop_depth--;
    } else {
        checker->loop_depth++;
        check_block(checker, node->as.loop.body, "rev body");
        checker->loop_depth--;
        check_condition(checker, &node->as.loop.condition, "rev ... cruise");
    }
    return 0;
}

/* exhaust e; / exhaust;  — the form must match the function's return type. */
static int check_return(Checker *checker, Node *node)
{
    BaseType return_type = checker->function->type;
    if (node->as.return_stmt.value == NULL) {
        if (return_type != TYPE_NEUTRAL) {
            semantic_error(node, "'exhaust' needs a value: '%s' returns %s", checker->function->name,
                           ast_type_name(return_type));
        }
        return 1;
    }
    check_value(checker, &node->as.return_stmt.value);
    if (return_type == TYPE_NEUTRAL) {
        semantic_error(node, "'%s' returns neutral, so 'exhaust' cannot have a value", checker->function->name);
        return 1;
    }
    if (!assignable(return_type, node->as.return_stmt.value)) {
        semantic_error(node->as.return_stmt.value, "cannot return a value of type %s from '%s', which returns %s",
                       type_text(node->as.return_stmt.value), checker->function->name, ast_type_name(return_type));
        return 1;
    }
    widen_if_needed(&node->as.return_stmt.value, return_type);
    return 1;
}

/* Checks one statement. Returns 1 if it always returns (§8 return paths). */
static int check_stmt(Checker *checker, Node *stmt)
{
    switch (stmt->kind) {
    case NODE_VAR_DECL:
        check_var_decl(checker, stmt, SYM_LOCAL);
        return 0;
    case NODE_ASSIGN:
        check_assign(checker, stmt);
        return 0;
    case NODE_CALL_STMT:
        check_call(checker, stmt->as.call_stmt.call, 1);
        return 0;
    case NODE_IF:
        return check_if(checker, stmt);
    case NODE_GEARBOX:
        return check_gearbox(checker, stmt);
    case NODE_FOR:
        return check_for(checker, stmt);
    case NODE_WHILE:
    case NODE_DO_WHILE:
        return check_loop(checker, stmt);
    case NODE_BREAK:
    case NODE_CONTINUE:
        if (checker->loop_depth == 0) {
            semantic_error(stmt, "'%s' can only be used inside a loop", stmt->kind == NODE_BREAK ? "brake" : "bypass");
        }
        return 0;
    case NODE_RETURN:
        return check_return(checker, stmt);
    case NODE_HONK:
        for (size_t index = 0; index < stmt->as.honk.args.count; index++) {
            check_value(checker, &stmt->as.honk.args.items[index]);
        }
        return 0;
    case NODE_REFUEL:
        check_target(checker, stmt->as.refuel.target, "refuel into");
        return 0;
    default:
        return 0;
    }
}

/* ---- functions and the program ------------------------------------------------- */

/* Pass 1a: registers one function signature (overloading, §8). */
static void collect_function(Checker *checker, Node *func)
{
    NodeList *params = &func->as.func_def.params;
    int count = (int)params->count;
    BaseType *types = xmalloc(sizeof(BaseType) * (size_t)(count > 0 ? count : 1));
    int *arrays = xmalloc(sizeof(int) * (size_t)(count > 0 ? count : 1));
    const char *name = func->as.func_def.name;
    int duplicate = 0;

    for (int index = 0; index < count; index++) {
        types[index] = params->items[index]->as.param.type;
        arrays[index] = params->items[index]->as.param.is_array;
    }
    for (int index = 0; index < symtab_all_function_count(checker->table); index++) {
        Symbol *other = symtab_all_function_at(checker->table, index);
        int same = strcmp(other->name, name) == 0 && other->param_count == count;
        for (int param = 0; same && param < count; param++) {
            same = other->param_types[param] == types[param] && other->param_is_array[param] == arrays[param];
        }
        if (same) {
            semantic_error(func, "function '%s' is already defined with the same parameter types (at %d:%d)", name,
                           other->line, other->column);
            duplicate = 1;
            break;
        }
    }
    if (!duplicate && strcmp(name, "ignite") == 0
        && (count != 0 || func->as.func_def.return_type != TYPE_NEUTRAL)) {
        /* not registered: ignite cannot be called, and the correct
         * definition (if any) must not be reported as a duplicate of it */
        semantic_error(func, "the entry point must be declared as 'engine neutral ignite()'");
        duplicate = 1;
    }
    if (!duplicate) {
        func->symbol = symtab_declare_function(checker->table, name, func->as.func_def.return_type, count, types,
                                               arrays, func, func->line, func->column);
    }
    free(types);
    free(arrays);
}

/* Pass 2: checks one function body. Parameters and the body's top-level
 * declarations share the function scope (§6.4). */
static void check_function(Checker *checker, Node *func)
{
    Symbol temporary;
    Symbol *function = func->symbol;
    char description[160];
    size_t used;
    int returns;

    if (function == NULL) {
        /* a duplicate definition: still check its body, against its own signature */
        memset(&temporary, 0, sizeof temporary);
        temporary.name = func->as.func_def.name;
        temporary.type = func->as.func_def.return_type;
        function = &temporary;
    }
    checker->function = function;
    checker->loop_depth = 0;
    checker->next_slot = 0;
    used = (size_t)snprintf(description, sizeof description, "function %s(", func->as.func_def.name);
    for (size_t index = 0; index < func->as.func_def.params.count && used < sizeof description; index++) {
        Node *param = func->as.func_def.params.items[index];
        used += (size_t)snprintf(description + used, sizeof description - used, "%s%s%s", index > 0 ? ", " : "",
                                 ast_type_name(param->as.param.type), param->as.param.is_array ? "[]" : "");
    }
    if (used < sizeof description) {
        snprintf(description + used, sizeof description - used, ")");
    }
    symtab_open_scope(checker->table, description);
    for (size_t index = 0; index < func->as.func_def.params.count; index++) {
        Node *param = func->as.func_def.params.items[index];
        Symbol *symbol;
        int name_ok = check_not_redeclared(checker, param, param->as.param.name);
        name_ok = check_not_function_name(checker, param, param->as.param.name) && name_ok;
        if (!name_ok) {
            checker->next_slot++; /* keep the parameter's slot: arguments are passed by position */
            continue;
        }
        symbol = symtab_declare(checker->table, param->as.param.name, SYM_PARAM, param->as.param.type, param->line,
                                param->column);
        symbol->is_array = param->as.param.is_array;
        symbol->offset = checker->next_slot++;
        param->symbol = symbol;
    }
    returns = check_stmt_list(checker, &func->as.func_def.body->as.block.statements);
    symtab_close_scope(checker->table);
    if (function->type != TYPE_NEUTRAL && !returns) {
        semantic_error(func, "function '%s' must return a %s value on every path ('exhaust' missing)",
                       func->as.func_def.name, ast_type_name(function->type));
    }
    function->frame_size = checker->next_slot;
}

SymbolTable *semantic_analyze(Node *program)
{
    Checker checker;
    int ignite_count = 0;
    memset(&checker, 0, sizeof checker);
    checker.table = symtab_create();

    /* pass 1a: function signatures */
    for (size_t index = 0; index < program->as.program.items.count; index++) {
        Node *item = program->as.program.items.items[index];
        if (item->kind == NODE_FUNC_DEF) {
            collect_function(&checker, item);
            if (strcmp(item->as.func_def.name, "ignite") == 0) {
                ignite_count++;
            }
        }
    }
    if (ignite_count == 0) {
        semantic_error(program, "the program has no entry point 'engine neutral ignite()'");
    }
    /* pass 1b: global variables (visible in every function body) */
    for (size_t index = 0; index < program->as.program.items.count; index++) {
        Node *item = program->as.program.items.items[index];
        if (item->kind == NODE_VAR_DECL) {
            check_var_decl(&checker, item, SYM_GLOBAL);
        }
    }
    /* pass 2: function bodies */
    for (size_t index = 0; index < program->as.program.items.count; index++) {
        Node *item = program->as.program.items.items[index];
        if (item->kind == NODE_FUNC_DEF) {
            check_function(&checker, item);
        }
    }
    return checker.table;
}
