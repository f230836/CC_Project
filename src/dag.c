/*
 * dag.c — Phase 4: DAG construction for expressions by value numbering,
 * and Phase 6: DAGs of basic blocks of the TAC (see dag.h).
 *
 * Each DAG node is identified by its label (operator, variable or constant
 * text), the identity of a variable (its Symbol, so two different variables
 * with the same name in different scopes stay different) and its ordered
 * children. Before a node is created, the existing nodes are searched for
 * one with the same signature; if found, it is reused ("shared").
 */
#include "dag.h"

#include "cfg.h"
#include "symtab.h"
#include "util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char label[72];       /* "+", "call f", "a", "30", ... */
    const void *identity; /* a variable's Symbol (NULL for operators and constants) */
    int *children;        /* ids of the children (1-based) */
    int child_count;
    int uses;             /* how many parents (and roots) refer to this node */
    const Node *literal;  /* a constant leaf: compared by value, not by its printed label */
    int reads_memory;     /* reads a global or an array element (directly or below) */
    int shareable;        /* 0 for calls, and for memory reads after a call: never reused */
} DagNode;

typedef struct {
    DagNode *nodes;
    int count;
    int capacity;
    int tree_nodes;       /* expression nodes in the AST, for comparison */
    char roots[512];      /* text describing what the statement does with the nodes */
} Dag;

static void dag_free(Dag *dag)
{
    for (int index = 0; index < dag->count; index++) {
        free(dag->nodes[index].children);
    }
    free(dag->nodes);
    dag->nodes = NULL;
    dag->count = dag->capacity = 0;
}

/* Two constant leaves are the same node only if they have the same value
 * (the printed label may be rounded or shortened). */
static int same_literal(const Node *left, const Node *right)
{
    if (left == NULL || right == NULL) {
        return left == right;
    }
    if (left->kind != right->kind) {
        return 0;
    }
    switch (left->kind) {
    case NODE_INT_LIT: return left->as.int_value == right->as.int_value;
    case NODE_FLOAT_LIT: return memcmp(&left->as.float_value, &right->as.float_value, sizeof(double)) == 0;
    case NODE_CHAR_LIT: return left->as.char_value == right->as.char_value;
    case NODE_BOOL_LIT: return left->as.bool_value == right->as.bool_value;
    default:
        return left->as.string.length == right->as.string.length
               && memcmp(left->as.string.text, right->as.string.text, left->as.string.length) == 0;
    }
}

/* Value numbering: returns the id of an existing node with the same label,
 * identity (variable or constant value) and children, or creates a new
 * node. reads_memory marks a leaf that reads a global variable or an array. */
static int find_or_add(Dag *dag, const char *label, const void *identity, const Node *literal, const int *children,
                       int child_count, int shareable, int reads_memory)
{
    DagNode *node;
    for (int index = 0; index < child_count; index++) {
        reads_memory = reads_memory || dag->nodes[children[index] - 1].reads_memory;
    }
    if (shareable) {
        for (int index = 0; index < dag->count; index++) {
            DagNode *existing = &dag->nodes[index];
            if (existing->shareable && existing->identity == identity && existing->child_count == child_count
                && same_literal(existing->literal, literal) && strcmp(existing->label, label) == 0
                && (child_count == 0
                    || memcmp(existing->children, children, sizeof(int) * (size_t)child_count) == 0)) {
                return index + 1;
            }
        }
    }
    if (dag->count == dag->capacity) {
        dag->capacity = dag->capacity == 0 ? 16 : dag->capacity * 2;
        dag->nodes = xrealloc(dag->nodes, sizeof *dag->nodes * (size_t)dag->capacity);
    }
    node = &dag->nodes[dag->count];
    memset(node, 0, sizeof *node);
    snprintf(node->label, sizeof node->label, "%s", label);
    node->identity = identity;
    node->literal = literal;
    node->reads_memory = reads_memory;
    node->child_count = child_count;
    node->shareable = shareable;
    if (child_count > 0) {
        node->children = xmalloc(sizeof(int) * (size_t)child_count);
        memcpy(node->children, children, sizeof(int) * (size_t)child_count);
    }
    dag->count++;
    for (int index = 0; index < child_count; index++) {
        dag->nodes[children[index] - 1].uses++;
    }
    return dag->count;
}

/* The text of a constant leaf. */
static void literal_text(const Node *expr, char *text, size_t size)
{
    switch (expr->kind) {
    case NODE_INT_LIT:
        snprintf(text, size, "%ld", (long)expr->as.int_value);
        break;
    case NODE_FLOAT_LIT:
        snprintf(text, size, "%.15g", expr->as.float_value); /* 15 digits: distinct values look distinct */
        if (strpbrk(text, ".eni") == NULL) {
            strncat(text, ".0", size - strlen(text) - 1);
        }
        break;
    case NODE_CHAR_LIT:
        if (expr->as.char_value >= 32 && expr->as.char_value < 127) {
            snprintf(text, size, "'%c'", expr->as.char_value);
        } else {
            snprintf(text, size, "'\\x%02X'", (unsigned)expr->as.char_value);
        }
        break;
    case NODE_BOOL_LIT:
        snprintf(text, size, "%s", expr->as.bool_value ? "on" : "off");
        break;
    default: { /* string: printable part, escapes as \xHH; a long one ends with ..." */
        size_t used = 0;
        size_t index;
        text[used++] = '"';
        for (index = 0; index < expr->as.string.length && used + 10 < size; index++) {
            unsigned char character = (unsigned char)expr->as.string.text[index];
            if (character >= 32 && character < 127 && character != '"' && character != '\\') {
                text[used++] = (char)character;
            } else {
                used += (size_t)snprintf(text + used, size - used, "\\x%02X", (unsigned)character);
            }
        }
        snprintf(text + used, size - used, "%s", index < expr->as.string.length ? "...\"" : "\"");
        break;
    }
    }
}

/* Builds the DAG of one expression bottom-up; returns its node id. */
static int build(Dag *dag, const Node *expr)
{
    char label[72];
    int children[2];
    dag->tree_nodes++;
    switch (expr->kind) {
    case NODE_INT_LIT:
    case NODE_FLOAT_LIT:
    case NODE_CHAR_LIT:
    case NODE_STRING_LIT:
    case NODE_BOOL_LIT:
        literal_text(expr, label, sizeof label);
        return find_or_add(dag, label, NULL, expr, NULL, 0, 1, 0);
    case NODE_VAR_REF:
        return find_or_add(dag, expr->as.var_ref.name, expr->symbol, NULL, NULL, 0, 1,
                           expr->symbol->kind == SYM_GLOBAL);
    case NODE_INDEX:
        children[0] = find_or_add(dag, expr->as.index.name, expr->symbol, NULL, NULL, 0, 1, 0);
        children[1] = build(dag, expr->as.index.index);
        return find_or_add(dag, "[]", NULL, NULL, children, 2, 1, 1); /* an array element */
    case NODE_UNARY:
        children[0] = build(dag, expr->as.unary.operand);
        return find_or_add(dag, expr->as.unary.op == OP_NEG ? "neg" : "not", NULL, NULL, children, 1, 1, 0);
    case NODE_BINARY:
        children[0] = build(dag, expr->as.binary.left);
        children[1] = build(dag, expr->as.binary.right);
        return find_or_add(dag, ast_operator_text(expr->as.binary.op), NULL, NULL, children, 2, 1, 0);
    case NODE_CAST:
        children[0] = build(dag, expr->as.cast.operand);
        snprintf(label, sizeof label, "%s()", ast_type_name(expr->as.cast.target_type));
        return find_or_add(dag, label, NULL, NULL, children, 1, 1, 0);
    case NODE_WIDEN:
        children[0] = build(dag, expr->as.cast.operand);
        return find_or_add(dag, "widen", NULL, NULL, children, 1, 1, 0);
    case NODE_CALL: {
        int count = (int)expr->as.call.args.count;
        int *args = xmalloc(sizeof(int) * (size_t)(count > 0 ? count : 1));
        int id;
        for (int index = 0; index < count; index++) {
            args[index] = build(dag, expr->as.call.args.items[index]);
        }
        snprintf(label, sizeof label, "call %s", expr->as.call.name);
        id = find_or_add(dag, label, NULL, NULL, args, count, 0, 0);
        free(args);
        /* the call may change globals and arrays (passed by reference): a
         * later read of them is a new value, so earlier reads are not reused */
        for (int index = 0; index < dag->count; index++) {
            if (dag->nodes[index].reads_memory) {
                dag->nodes[index].shareable = 0;
            }
        }
        return id;
    }
    default:
        return find_or_add(dag, "?", NULL, NULL, NULL, 0, 0, 0);
    }
}

/* Appends text to the statement's root description. */
static void add_root(Dag *dag, const char *format, ...)
{
    size_t used = strlen(dag->roots);
    va_list args;
    if (used >= sizeof dag->roots - 1) {
        return;
    }
    va_start(args, format);
    vsnprintf(dag->roots + used, sizeof dag->roots - used, format, args);
    va_end(args);
}

/* "x" or "a[n3]" for an assignment/refuel target (the index joins the DAG). */
static void add_target(Dag *dag, const Node *target)
{
    if (target->kind == NODE_INDEX) {
        int index_id = build(dag, target->as.index.index);
        dag->nodes[index_id - 1].uses++;
        add_root(dag, "%s[n%d]", target->as.index.name, index_id);
    } else {
        add_root(dag, "%s", target->as.var_ref.name);
    }
}

static int add_expression_root(Dag *dag, const Node *expr)
{
    int id = build(dag, expr);
    dag->nodes[id - 1].uses++;
    return id;
}

/* Prints one statement's DAG: every node with its children and how often it
 * is shared, the roots, and "X tree nodes -> Y DAG nodes". */
static void print_dag(const Dag *dag, const char *what, const Node *stmt, FILE *out)
{
    fprintf(out, "  %s @%d:%d\n", what, stmt->line, stmt->column);
    for (int index = 0; index < dag->count; index++) {
        const DagNode *node = &dag->nodes[index];
        if (node->child_count == 0) {
            fprintf(out, "    n%-3d %s", index + 1, node->label);
        } else {
            fprintf(out, "    n%-3d %-12s", index + 1, node->label);
        }
        for (int child = 0; child < node->child_count; child++) {
            fprintf(out, "%sn%d", child == 0 ? " " : ", ", node->children[child]);
        }
        if (node->uses > 1) {
            fprintf(out, "   (shared: used %d times)", node->uses);
        }
        fprintf(out, "\n");
    }
    fprintf(out, "    root: %s\n", dag->roots);
    fprintf(out, "    %d tree node%s -> %d DAG node%s\n", dag->tree_nodes, dag->tree_nodes == 1 ? "" : "s", dag->count,
            dag->count == 1 ? "" : "s");
}

static void dag_statement_list(const NodeList *statements, FILE *out);

/* Builds and prints the DAG of one statement's own expressions, then
 * handles the statements nested in it. */
static void dag_statement(const Node *stmt, FILE *out)
{
    Dag dag;
    const char *what = NULL;
    memset(&dag, 0, sizeof dag);
    switch (stmt->kind) {
    case NODE_VAR_DECL:
        for (size_t index = 0; index < stmt->as.var_decl.declarators.count; index++) {
            const Node *declarator = stmt->as.var_decl.declarators.items[index];
            if (declarator->as.declarator.init != NULL) {
                int id = add_expression_root(&dag, declarator->as.declarator.init);
                add_root(&dag, "%s%s = n%d", dag.roots[0] != '\0' ? "; " : "", declarator->as.declarator.name, id);
            }
            for (size_t item = 0; item < declarator->as.declarator.init_list.count; item++) {
                int id = add_expression_root(&dag, declarator->as.declarator.init_list.items[item]);
                add_root(&dag, "%s%s[%lu] = n%d", dag.roots[0] != '\0' ? "; " : "", declarator->as.declarator.name,
                         (unsigned long)item, id);
            }
        }
        what = "declaration";
        break;
    case NODE_ASSIGN: {
        int id;
        add_target(&dag, stmt->as.assign.target);
        id = add_expression_root(&dag, stmt->as.assign.value);
        add_root(&dag, " %s n%d", ast_operator_text(stmt->as.assign.op), id);
        what = "assignment";
        break;
    }
    case NODE_CALL_STMT:
        add_root(&dag, "n%d (result discarded)", add_expression_root(&dag, stmt->as.call_stmt.call));
        what = "call statement";
        break;
    case NODE_IF:
        add_root(&dag, "steer condition n%d", add_expression_root(&dag, stmt->as.if_stmt.condition));
        what = "steer";
        break;
    case NODE_GEARBOX:
        add_root(&dag, "gearbox value n%d", add_expression_root(&dag, stmt->as.gearbox.subject));
        what = "gearbox";
        break;
    case NODE_FOR:
        break; /* printed below, in execution order: init, condition, body, step */
    case NODE_WHILE:
    case NODE_DO_WHILE:
        add_root(&dag, "cruise condition n%d", add_expression_root(&dag, stmt->as.loop.condition));
        what = stmt->kind == NODE_WHILE ? "cruise condition" : "rev ... cruise condition";
        break;
    case NODE_RETURN:
        if (stmt->as.return_stmt.value != NULL) {
            add_root(&dag, "exhaust n%d", add_expression_root(&dag, stmt->as.return_stmt.value));
            what = "exhaust";
        }
        break;
    case NODE_HONK:
        add_root(&dag, "honk");
        for (size_t index = 0; index < stmt->as.honk.args.count; index++) {
            add_root(&dag, "%s n%d", index > 0 ? "," : "", add_expression_root(&dag, stmt->as.honk.args.items[index]));
        }
        what = "honk";
        break;
    case NODE_REFUEL:
        if (stmt->as.refuel.target->kind == NODE_INDEX) {
            add_root(&dag, "refuel ");
            add_target(&dag, stmt->as.refuel.target);
            what = "refuel";
        }
        break;
    default:
        break;
    }
    if (what != NULL && dag.count > 0) {
        print_dag(&dag, what, stmt, out);
    }
    dag_free(&dag);

    /* nested statements */
    switch (stmt->kind) {
    case NODE_IF:
        dag_statement_list(&stmt->as.if_stmt.then_block->as.block.statements, out);
        if (stmt->as.if_stmt.else_branch != NULL) {
            if (stmt->as.if_stmt.else_branch->kind == NODE_IF) {
                dag_statement(stmt->as.if_stmt.else_branch, out);
            } else {
                dag_statement_list(&stmt->as.if_stmt.else_branch->as.block.statements, out);
            }
        }
        break;
    case NODE_GEARBOX:
        for (size_t index = 0; index < stmt->as.gearbox.clauses.count; index++) {
            dag_statement_list(&stmt->as.gearbox.clauses.items[index]->as.gear_clause.statements, out);
        }
        if (stmt->as.gearbox.default_clause != NULL) {
            dag_statement_list(&stmt->as.gearbox.default_clause->as.gear_clause.statements, out);
        }
        break;
    case NODE_FOR: {
        Dag condition;
        memset(&condition, 0, sizeof condition);
        dag_statement(stmt->as.for_stmt.init, out);
        add_root(&condition, "laps condition n%d", add_expression_root(&condition, stmt->as.for_stmt.condition));
        print_dag(&condition, "laps condition", stmt, out);
        dag_free(&condition);
        dag_statement_list(&stmt->as.for_stmt.body->as.block.statements, out);
        dag_statement(stmt->as.for_stmt.step, out);
        break;
    }
    case NODE_WHILE:
    case NODE_DO_WHILE:
        dag_statement_list(&stmt->as.loop.body->as.block.statements, out);
        break;
    default:
        break;
    }
}

static void dag_statement_list(const NodeList *statements, FILE *out)
{
    for (size_t index = 0; index < statements->count; index++) {
        dag_statement(statements->items[index], out);
    }
}

void dag_print_program(const Node *program, FILE *out)
{
    fprintf(out, "Expression DAGs, one per statement (common subexpressions are shared nodes)\n");
    for (size_t index = 0; index < program->as.program.items.count; index++) {
        const Node *item = program->as.program.items.items[index];
        if (item->kind == NODE_VAR_DECL) {
            fprintf(out, "\nglobal declaration @%d:%d\n", item->line, item->column);
            dag_statement(item, out);
        } else if (item->kind == NODE_FUNC_DEF) {
            fprintf(out, "\nfunction %s @%d:%d\n", item->as.func_def.name, item->line, item->column);
            dag_statement_list(&item->as.func_def.body->as.block.statements, out);
        }
    }
}

/* ---- Phase 6: DAGs of basic blocks (Aho et al. §8.5) ---------------------------
 *
 * Each basic block of the TAC is turned into a DAG: a leaf for the initial
 * value of every variable (a0), temporary or constant used in the block,
 * and an interior node for every computation. Before a node is created, an
 * existing node with the same operator and children is looked for; if one
 * exists the computation is a common subexpression and the node is reused
 * (local value numbering, the basis of Phase 6's CSE pass). Each variable or
 * temporary is attached to the node that holds its value at the end of the
 * block. Instructions with side effects (stores, calls, I/O, jumps) are
 * listed in order as "effects"; a store into an array or a call stops the
 * reuse of array reads, and a call gives globals a new leaf (a1, a2, ...).
 */

typedef struct {
    TacOp op;         /* TAC_NOP for a leaf */
    int left, right;  /* children (node numbers, 0 = none) */
    Operand leaf;     /* a leaf's variable, temporary or constant */
    int version;      /* a variable leaf: 0 = value at block entry, 1.. after a call/read */
    int killed;       /* an array read that may no longer be reused */
    int effect;       /* a node made by a call or read (never reused) */
    char text[64];    /* "call f$r" or "read rpm" for effect nodes */
} BlockNode;

typedef struct {
    const TacProgram *tac;
    const TacFunction *function;
    BlockNode *nodes;            /* nodes[1..count] */
    int count, capacity;
    int *temp_node;              /* temporary number -> node (0 = none yet) */
    const Symbol **symbols;      /* variables seen in the block */
    int *symbol_node;            /* their current node (0 = none) */
    int *symbol_version;         /* next leaf version */
    int symbol_count, symbol_capacity;
    char **effects;
    int effect_count, effect_capacity;
    int reused;
    int calls;                   /* calls seen so far in the block */
} BlockDag;

/* Appends a node to the block DAG and returns its number (1, 2, ...). */
static int block_add_node(BlockDag *dag, BlockNode node)
{
    if (dag->count + 1 >= dag->capacity) {
        dag->capacity = dag->capacity == 0 ? 16 : dag->capacity * 2;
        dag->nodes = xrealloc(dag->nodes, sizeof(BlockNode) * (size_t)dag->capacity);
    }
    dag->nodes[++dag->count] = node;
    return dag->count;
}

/* The index of a variable in the block DAG's name table (added if new). */
static int block_symbol(BlockDag *dag, const Symbol *symbol)
{
    for (int index = 0; index < dag->symbol_count; index++) {
        if (dag->symbols[index] == symbol) {
            return index;
        }
    }
    if (dag->symbol_count == dag->symbol_capacity) {
        dag->symbol_capacity = dag->symbol_capacity == 0 ? 8 : dag->symbol_capacity * 2;
        dag->symbols = xrealloc(dag->symbols, sizeof(Symbol *) * (size_t)dag->symbol_capacity);
        dag->symbol_node = xrealloc(dag->symbol_node, sizeof(int) * (size_t)dag->symbol_capacity);
        dag->symbol_version = xrealloc(dag->symbol_version, sizeof(int) * (size_t)dag->symbol_capacity);
    }
    dag->symbols[dag->symbol_count] = symbol;
    dag->symbol_node[dag->symbol_count] = 0;
    /* a global first read after a call is no longer its value at block entry */
    dag->symbol_version[dag->symbol_count] = dag->calls > 0 && symbol->kind == SYM_GLOBAL ? 1 : 0;
    return dag->symbol_count++;
}

/* The node holding an operand's current value; a leaf is created the first
 * time a variable, temporary or constant is read in the block. */
static int block_node_of(BlockDag *dag, const Operand *operand)
{
    BlockNode leaf;
    memset(&leaf, 0, sizeof leaf);
    leaf.op = TAC_NOP;
    leaf.leaf = *operand;
    if (operand->kind == OPD_TEMP) {
        if (dag->temp_node[operand->number] == 0) {
            dag->temp_node[operand->number] = block_add_node(dag, leaf);
        }
        return dag->temp_node[operand->number];
    }
    if (operand->kind == OPD_VAR) {
        int index = block_symbol(dag, operand->symbol);
        if (dag->symbol_node[index] == 0) {
            leaf.version = dag->symbol_version[index]++;
            dag->symbol_node[index] = block_add_node(dag, leaf);
        }
        return dag->symbol_node[index];
    }
    for (int node = 1; node <= dag->count; node++) {   /* one leaf per constant */
        if (dag->nodes[node].op == TAC_NOP && dag->nodes[node].leaf.kind == OPD_CONST
            && tac_operand_equal(&dag->nodes[node].leaf, operand)) {
            return node;
        }
    }
    return block_add_node(dag, leaf);
}

/* Attaches a variable or temporary to the node that now holds its value. */
static void block_attach(BlockDag *dag, const Operand *operand, int node)
{
    if (operand->kind == OPD_TEMP) {
        dag->temp_node[operand->number] = node;
    } else if (operand->kind == OPD_VAR) {
        /* the index first: block_symbol may reallocate symbol_node */
        int index = block_symbol(dag, operand->symbol);
        dag->symbol_node[index] = node;
    }
}

/* Finds the node (op, left, right) or creates it: the value-numbering step. */
static int block_operation(BlockDag *dag, TacOp op, int left, int right)
{
    BlockNode node;
    for (int index = 1; index <= dag->count; index++) {
        const BlockNode *old = &dag->nodes[index];
        if (old->op == op && old->left == left && old->right == right && !old->killed && !old->effect) {
            dag->reused++;
            return index;
        }
    }
    memset(&node, 0, sizeof node);
    node.op = op;
    node.left = left;
    node.right = right;
    return block_add_node(dag, node);
}

/* Records a side effect (print, call, store, jump) in the order it happens. */
static void block_effect(BlockDag *dag, const char *format, ...)
{
    char text[200];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text, sizeof text, format, arguments);
    va_end(arguments);
    if (dag->effect_count == dag->effect_capacity) {
        dag->effect_capacity = dag->effect_capacity == 0 ? 8 : dag->effect_capacity * 2;
        dag->effects = xrealloc(dag->effects, sizeof(char *) * (size_t)dag->effect_capacity);
    }
    dag->effects[dag->effect_count++] = xstrdup(text);
}

/* A store into an array, an array (re)creation or a call may change array
 * elements: earlier array reads can no longer be reused. */
static void block_kill_array_reads(BlockDag *dag)
{
    for (int node = 1; node <= dag->count; node++) {
        if (dag->nodes[node].op == TAC_INDEX_LOAD) {
            dag->nodes[node].killed = 1;
        }
    }
}

/* Adds one TAC instruction to the block's DAG. */
static void block_instruction(BlockDag *dag, const TacInstr *instr)
{
    char label[16];
    switch (instr->op) {
    case TAC_ADD: case TAC_SUB: case TAC_MUL: case TAC_DIV: case TAC_MOD: case TAC_CONCAT:
    case TAC_LT: case TAC_LE: case TAC_GT: case TAC_GE: case TAC_EQ: case TAC_NE:
    case TAC_INDEX_LOAD: {
        int left = block_node_of(dag, &instr->arg1);
        int right = block_node_of(dag, &instr->arg2);
        block_attach(dag, &instr->result, block_operation(dag, instr->op, left, right));
        break;
    }
    case TAC_NEG: case TAC_NOT: case TAC_I2F: case TAC_F2I: case TAC_C2I: case TAC_I2C:
        block_attach(dag, &instr->result, block_operation(dag, instr->op, block_node_of(dag, &instr->arg1), 0));
        break;
    case TAC_COPY:
        block_attach(dag, &instr->result, block_node_of(dag, &instr->arg1));
        break;
    case TAC_INDEX_STORE:
        block_effect(dag, "n%d[n%d] = n%d", block_node_of(dag, &instr->result), block_node_of(dag, &instr->arg1),
                     block_node_of(dag, &instr->arg2));
        block_kill_array_reads(dag);
        break;
    case TAC_ARRAY_DECL: {
        char name[96];
        tac_format_operand(dag->tac, dag->function, &instr->result, name, sizeof name);
        block_effect(dag, "array %s[%ld]", name, (long)instr->arg1.value.int_value);
        block_kill_array_reads(dag);
        break;
    }
    case TAC_PARAM:
        block_effect(dag, "param n%d", block_node_of(dag, &instr->arg1));
        break;
    case TAC_CALL: {
        BlockNode node;
        memset(&node, 0, sizeof node);
        node.op = TAC_CALL;
        node.effect = 1;
        snprintf(node.text, sizeof node.text, "call %s", instr->arg1.symbol->mangled_name);
        block_kill_array_reads(dag);
        /* the callee may change any global: their next read is a new leaf */
        dag->calls++;
        for (int index = 0; index < dag->symbol_count; index++) {
            if (dag->symbols[index]->kind == SYM_GLOBAL) {
                dag->symbol_node[index] = 0;
                if (dag->symbol_version[index] == 0) {
                    dag->symbol_version[index] = 1;
                }
            }
        }
        if (instr->result.kind != OPD_NONE) {
            int made = block_add_node(dag, node);
            block_attach(dag, &instr->result, made);
            block_effect(dag, "n%d = call %s", made, instr->arg1.symbol->mangled_name);
        } else {
            block_effect(dag, "call %s", instr->arg1.symbol->mangled_name);
        }
        break;
    }
    case TAC_READ: {
        BlockNode node;
        int made;
        memset(&node, 0, sizeof node);
        node.op = TAC_READ;
        node.effect = 1;
        snprintf(node.text, sizeof node.text, "read %s", ast_type_name(instr->result.type));
        made = block_add_node(dag, node);
        block_attach(dag, &instr->result, made);
        block_effect(dag, "n%d = read", made);
        break;
    }
    case TAC_RETURN:
        if (instr->arg1.kind != OPD_NONE) {
            block_effect(dag, "return n%d", block_node_of(dag, &instr->arg1));
        } else {
            block_effect(dag, "return");
        }
        break;
    case TAC_PRINT:
        block_effect(dag, "print n%d", block_node_of(dag, &instr->arg1));
        break;
    case TAC_PRINTLN:
        block_effect(dag, "println");
        break;
    case TAC_GOTO:
        snprintf(label, sizeof label, "L%d", instr->result.number);
        block_effect(dag, "goto %s", label);
        break;
    case TAC_IF_LT: case TAC_IF_LE: case TAC_IF_GT: case TAC_IF_GE: case TAC_IF_EQ: case TAC_IF_NE: {
        int left = block_node_of(dag, &instr->arg1);
        int right = block_node_of(dag, &instr->arg2);
        block_effect(dag, "%s n%d, n%d goto L%d", tac_op_symbol(instr->op), left, right, instr->result.number);
        break;
    }
    case TAC_IF_TRUE: case TAC_IF_FALSE:
        block_effect(dag, "%s n%d goto L%d", tac_op_symbol(instr->op), block_node_of(dag, &instr->arg1),
                     instr->result.number);
        break;
    case TAC_LABEL: case TAC_NOP: case TAC_OP_COUNT:
        break;
    }
}

/* Prints the nodes of one block's DAG, each with the variables and
 * temporaries attached to it at the end of the block. */
static void block_print(const BlockDag *dag, FILE *out)
{
    for (int node = 1; node <= dag->count; node++) {
        const BlockNode *entry = &dag->nodes[node];
        char text[160];
        char attached[200] = "";
        size_t used = 0;
        if (entry->effect) {
            snprintf(text, sizeof text, "%s", entry->text);
        } else if (entry->op == TAC_NOP) {
            char name[96];
            tac_format_operand(dag->tac, dag->function, &entry->leaf, name, sizeof name);
            if (entry->leaf.kind == OPD_CONST) {
                snprintf(text, sizeof text, "%s", name);
            } else {
                snprintf(text, sizeof text, "%s%d", name, entry->version);
            }
        } else if (entry->right != 0) {
            snprintf(text, sizeof text, "%s n%d n%d", tac_op_symbol(entry->op), entry->left, entry->right);
        } else {
            snprintf(text, sizeof text, "%s n%d", tac_op_symbol(entry->op), entry->left);
        }
        for (int number = 1; number <= dag->function->temp_count; number++) {
            if (dag->temp_node[number] == node
                && !(entry->op == TAC_NOP && entry->leaf.kind == OPD_TEMP && entry->leaf.number == number)) {
                used += (size_t)snprintf(attached + used, sizeof attached - used, "%st%d", used == 0 ? "" : ", ",
                                         number);
                if (used >= sizeof attached) {
                    used = sizeof attached - 1; /* the list was cut off; stay inside the buffer */
                }
            }
        }
        for (int index = 0; index < dag->symbol_count; index++) {
            if (dag->symbol_node[index] == node
                && !(entry->op == TAC_NOP && entry->leaf.kind == OPD_VAR && entry->leaf.symbol == dag->symbols[index])) {
                Operand variable;
                char name[96];
                memset(&variable, 0, sizeof variable);
                variable.kind = OPD_VAR;
                variable.symbol = (Symbol *)dag->symbols[index];
                tac_format_operand(dag->tac, dag->function, &variable, name, sizeof name);
                used += (size_t)snprintf(attached + used, sizeof attached - used, "%s%s", used == 0 ? "" : ", ",
                                         name);
                if (used >= sizeof attached) {
                    used = sizeof attached - 1; /* the list was cut off; stay inside the buffer */
                }
            }
        }
        if (used > 0) {
            fprintf(out, "    n%-3d %-24s <- %s\n", node, text, attached);
        } else {
            fprintf(out, "    n%-3d %s\n", node, text);
        }
    }
}

/* --dag (Phase 6): one DAG per basic block of every function (Aho et al.
 * §8.5): leaves, operator nodes with their attached names, the side effects
 * in order, and how many common subexpressions the DAG shares. */
void dag_print_blocks(const TacProgram *tac, FILE *out)
{
    fprintf(out, "\nBasic-block DAGs (Phase 6: one DAG per basic block of the unoptimized TAC;\n");
    fprintf(out, "a0 = value of a at block entry, a1 = a global's value after a call;\n");
    fprintf(out, "\"<-\" = names holding the node's value at block exit)\n");
    for (int index = 0; index < tac->function_count; index++) {
        const TacFunction *function = &tac->functions[index];
        Cfg *cfg = cfg_build(function);
        fprintf(out, "\nfunction %s\n", function->name);
        for (int block = 0; block < cfg->block_count; block++) {
            BlockDag dag;
            int first = cfg->blocks[block].first;
            int last = cfg->blocks[block].last;
            int operations = 0;
            memset(&dag, 0, sizeof dag);
            dag.tac = tac;
            dag.function = function;
            dag.temp_node = xcalloc((size_t)function->temp_count + 1, sizeof(int));
            for (int at = first; at <= last; at++) {
                block_instruction(&dag, &function->code[at]);
            }
            for (int node = 1; node <= dag.count; node++) {
                operations += dag.nodes[node].op != TAC_NOP && !dag.nodes[node].effect;
            }
            fprintf(out, "  B%d (TAC %d-%d)\n", block + 1, first + 1, last + 1);
            block_print(&dag, out);
            if (dag.effect_count > 0) {
                fprintf(out, "    effects, in order:\n");
                for (int effect = 0; effect < dag.effect_count; effect++) {
                    fprintf(out, "      %s\n", dag.effects[effect]);
                    free(dag.effects[effect]);
                }
            }
            fprintf(out, "    %d instruction%s -> %d operator node%s (%d common subexpression%s reused)\n",
                    last - first + 1, last == first ? "" : "s", operations, operations == 1 ? "" : "s",
                    dag.reused, dag.reused == 1 ? "" : "s");
            free(dag.nodes);
            free(dag.temp_node);
            free(dag.symbols);
            free(dag.symbol_node);
            free(dag.symbol_version);
            free(dag.effects);
        }
        cfg_free(cfg);
    }
}
