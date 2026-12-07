/*
 * ast.c — creating, freeing and printing AST nodes (Phase 3).
 */
#include "ast.h"

#include "symtab.h"

#include "util.h"

#include <stdlib.h>
#include <string.h>

Node *ast_new(NodeKind kind, int line, int column)
{
    Node *node = xcalloc(1, sizeof *node);
    node->kind = kind;
    node->line = line;
    node->column = column;
    return node;
}

/* Appends a child, doubling the array when it is full. */
void ast_list_push(NodeList *list, Node *node)
{
    if (list->count == list->capacity) {
        list->capacity = list->capacity == 0 ? 4 : list->capacity * 2;
        list->items = xrealloc(list->items, list->capacity * sizeof *list->items);
    }
    list->items[list->count++] = node;
}

static void free_list(NodeList *list)
{
    for (size_t index = 0; index < list->count; index++) {
        ast_free(list->items[index]);
    }
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

/* Post-order free: children first, then the node's own strings, then the node. */
void ast_free(Node *node)
{
    if (node == NULL) {
        return;
    }
    switch (node->kind) {
    case NODE_PROGRAM:
        free_list(&node->as.program.items);
        break;
    case NODE_FUNC_DEF:
        free(node->as.func_def.name);
        free_list(&node->as.func_def.params);
        ast_free(node->as.func_def.body);
        break;
    case NODE_PARAM:
        free(node->as.param.name);
        break;
    case NODE_VAR_DECL:
        free_list(&node->as.var_decl.declarators);
        break;
    case NODE_DECLARATOR:
        free(node->as.declarator.name);
        ast_free(node->as.declarator.init);
        free_list(&node->as.declarator.init_list);
        break;
    case NODE_BLOCK:
        free_list(&node->as.block.statements);
        break;
    case NODE_ASSIGN:
        ast_free(node->as.assign.target);
        ast_free(node->as.assign.value);
        break;
    case NODE_CALL_STMT:
        ast_free(node->as.call_stmt.call);
        break;
    case NODE_IF:
        ast_free(node->as.if_stmt.condition);
        ast_free(node->as.if_stmt.then_block);
        ast_free(node->as.if_stmt.else_branch);
        break;
    case NODE_GEARBOX:
        ast_free(node->as.gearbox.subject);
        free_list(&node->as.gearbox.clauses);
        ast_free(node->as.gearbox.default_clause);
        break;
    case NODE_GEAR_CLAUSE:
        free_list(&node->as.gear_clause.statements);
        break;
    case NODE_FOR:
        ast_free(node->as.for_stmt.init);
        ast_free(node->as.for_stmt.condition);
        ast_free(node->as.for_stmt.step);
        ast_free(node->as.for_stmt.body);
        break;
    case NODE_WHILE:
    case NODE_DO_WHILE:
        ast_free(node->as.loop.condition);
        ast_free(node->as.loop.body);
        break;
    case NODE_RETURN:
        ast_free(node->as.return_stmt.value);
        break;
    case NODE_HONK:
        free_list(&node->as.honk.args);
        break;
    case NODE_REFUEL:
        ast_free(node->as.refuel.target);
        break;
    case NODE_BINARY:
        ast_free(node->as.binary.left);
        ast_free(node->as.binary.right);
        break;
    case NODE_UNARY:
        ast_free(node->as.unary.operand);
        break;
    case NODE_CAST:
    case NODE_WIDEN:
        ast_free(node->as.cast.operand);
        break;
    case NODE_CALL:
        free(node->as.call.name);
        free_list(&node->as.call.args);
        break;
    case NODE_INDEX:
        free(node->as.index.name);
        ast_free(node->as.index.index);
        break;
    case NODE_VAR_REF:
        free(node->as.var_ref.name);
        break;
    case NODE_STRING_LIT:
        free(node->as.string.text);
        break;
    case NODE_BREAK:
    case NODE_CONTINUE:
    case NODE_INT_LIT:
    case NODE_FLOAT_LIT:
    case NODE_CHAR_LIT:
    case NODE_BOOL_LIT:
    case NODE_ERROR:
        break;
    }
    free(node);
}

const char *ast_type_name(BaseType type)
{
    static const char *const NAMES[] = { "rpm", "fuel", "car", "convoy", "ignition", "neutral", "<error>" };
    if ((int)type < 0 || (size_t)type >= sizeof NAMES / sizeof NAMES[0]) {
        return "?";
    }
    return NAMES[type];
}

const char *ast_operator_text(Operator op)
{
    static const char *const TEXTS[] = {
        "+", "-", "*", "/", "%",
        "<", "<=", ">", ">=", "==", "!=",
        "and", "or",
        "-", "not",
        "=", "+=", "-=", "*=", "/=", "%="
    };
    if ((int)op < 0 || (size_t)op >= sizeof TEXTS / sizeof TEXTS[0]) {
        return "?";
    }
    return TEXTS[op];
}

/* ---- printing (trqc --ast) ------------------------------------------------ */

static void print_node(const Node *node, int depth, const char *role, FILE *out);

/* Writes one character as it would appear in source: \n \t \\ \0 and the
 * quote are escaped, other non-printable bytes are shown as \xHH. */
static void print_escaped_char(unsigned char character, char quote, FILE *out)
{
    switch (character) {
    case '\n': fputs("\\n", out); return;
    case '\t': fputs("\\t", out); return;
    case '\\': fputs("\\\\", out); return;
    case '\0': fputs("\\0", out); return;
    default: break;
    }
    if (character == (unsigned char)quote) {
        fputc('\\', out);
        fputc(character, out);
    } else if (character >= 32 && character < 127) {
        fputc(character, out);
    } else {
        fprintf(out, "\\x%02X", (unsigned)character);
    }
}

/* Prints the indentation, the optional role ("condition: ") and the start
 * of the node's line. */
static void print_head(int depth, const char *role, FILE *out)
{
    for (int level = 0; level < depth; level++) {
        fputs("  ", out);
    }
    if (role != NULL) {
        fprintf(out, "%s: ", role);
    }
}

/* Phase 4 annotations, printed before the position:
 *   " : rpm"          the type of an expression
 *   " = 7"              its compile-time value, if it has one
 *   " [local 2]"        the symbol a name refers to (storage), or the
 *   " [average$rr]"     overload chosen for a call */
static void print_annotations(const Node *node, FILE *out)
{
    if (node->is_typed) {
        fprintf(out, " : %s%s", ast_type_name(node->value_type), node->value_is_array ? "[]" : "");
        if (node->has_constant) {
            switch (node->value_type) {
            case TYPE_RPM:
                fprintf(out, " = %ld", (long)node->constant.int_value);
                break;
            case TYPE_FUEL: {
                char text[64];
                snprintf(text, sizeof text, "%g", node->constant.float_value);
                fprintf(out, " = %s%s", text, strpbrk(text, ".eni") == NULL ? ".0" : "");
                break;
            }
            case TYPE_CAR:
                fputs(" = '", out);
                print_escaped_char(node->constant.char_value, '\'', out);
                fputc('\'', out);
                break;
            case TYPE_IGNITION:
                fputs(node->constant.bool_value ? " = on" : " = off", out);
                break;
            default:
                break;
            }
        }
    }
    if (node->symbol != NULL) {
        const Symbol *symbol = node->symbol;
        switch (symbol->kind) {
        case SYM_GLOBAL: fprintf(out, " [global %d]", symbol->offset); break;
        case SYM_LOCAL: fprintf(out, " [local %d]", symbol->offset); break;
        case SYM_PARAM: fprintf(out, " [param %d]", symbol->offset); break;
        case SYM_FUNCTION: fprintf(out, " [%s]", symbol->mangled_name); break;
        }
    }
}

static void print_position(const Node *node, FILE *out)
{
    print_annotations(node, out);
    fprintf(out, " @%d:%d\n", node->line, node->column);
}

static void print_list(const NodeList *list, int depth, const char *role, FILE *out)
{
    for (size_t index = 0; index < list->count; index++) {
        print_node(list->items[index], depth, role, out);
    }
}

/* Prints one node line, then its children one level deeper (pre-order). */
static void print_node(const Node *node, int depth, const char *role, FILE *out)
{
    print_head(depth, role, out);
    if (node == NULL) {
        fputs("(missing)\n", out);
        return;
    }
    switch (node->kind) {
    case NODE_PROGRAM:
        fputs("Program", out);
        print_position(node, out);
        print_list(&node->as.program.items, depth + 1, NULL, out);
        break;
    case NODE_FUNC_DEF:
        fprintf(out, "FuncDef %s -> %s", node->as.func_def.name,
                ast_type_name(node->as.func_def.return_type));
        print_position(node, out);
        print_list(&node->as.func_def.params, depth + 1, "param", out);
        print_node(node->as.func_def.body, depth + 1, "body", out);
        break;
    case NODE_PARAM:
        fprintf(out, "Param %s %s%s", ast_type_name(node->as.param.type), node->as.param.name,
                node->as.param.is_array ? "[]" : "");
        print_position(node, out);
        break;
    case NODE_VAR_DECL:
        fprintf(out, "VarDecl %s%s", node->as.var_decl.is_bolted ? "bolted " : "",
                ast_type_name(node->as.var_decl.type));
        print_position(node, out);
        print_list(&node->as.var_decl.declarators, depth + 1, NULL, out);
        break;
    case NODE_DECLARATOR:
        fprintf(out, "Declarator %s", node->as.declarator.name);
        if (node->as.declarator.is_array) {
            fprintf(out, "[%ld]", (long)node->as.declarator.array_size);
        }
        print_position(node, out);
        if (node->as.declarator.init != NULL) {
            print_node(node->as.declarator.init, depth + 1, "init", out);
        }
        print_list(&node->as.declarator.init_list, depth + 1, "element", out);
        break;
    case NODE_BLOCK:
        fputs(node->as.block.statements.count == 0 ? "Block (empty)" : "Block", out);
        print_position(node, out);
        print_list(&node->as.block.statements, depth + 1, NULL, out);
        break;
    case NODE_ASSIGN:
        fprintf(out, "Assign %s", ast_operator_text(node->as.assign.op));
        print_position(node, out);
        print_node(node->as.assign.target, depth + 1, "target", out);
        print_node(node->as.assign.value, depth + 1, "value", out);
        break;
    case NODE_CALL_STMT:
        fputs("CallStmt", out);
        print_position(node, out);
        print_node(node->as.call_stmt.call, depth + 1, NULL, out);
        break;
    case NODE_IF:
        fputs("If", out);
        print_position(node, out);
        print_node(node->as.if_stmt.condition, depth + 1, "condition", out);
        print_node(node->as.if_stmt.then_block, depth + 1, "then", out);
        if (node->as.if_stmt.else_branch != NULL) {
            print_node(node->as.if_stmt.else_branch, depth + 1, "else", out);
        }
        break;
    case NODE_GEARBOX:
        fputs("Gearbox", out);
        print_position(node, out);
        print_node(node->as.gearbox.subject, depth + 1, "subject", out);
        print_list(&node->as.gearbox.clauses, depth + 1, NULL, out);
        if (node->as.gearbox.default_clause != NULL) {
            print_node(node->as.gearbox.default_clause, depth + 1, NULL, out);
        }
        break;
    case NODE_GEAR_CLAUSE:
        if (node->as.gear_clause.is_default) {
            fputs("Idle", out);
        } else if (node->as.gear_clause.label_is_char) {
            fputs("Gear '", out);
            print_escaped_char((unsigned char)node->as.gear_clause.label_value, '\'', out);
            fprintf(out, "' (%ld)", (long)node->as.gear_clause.label_value);
        } else {
            fprintf(out, "Gear %ld", (long)node->as.gear_clause.label_value);
        }
        print_position(node, out);
        print_list(&node->as.gear_clause.statements, depth + 1, NULL, out);
        break;
    case NODE_FOR:
        fputs("For", out);
        print_position(node, out);
        print_node(node->as.for_stmt.init, depth + 1, "init", out);
        print_node(node->as.for_stmt.condition, depth + 1, "condition", out);
        print_node(node->as.for_stmt.step, depth + 1, "step", out);
        print_node(node->as.for_stmt.body, depth + 1, "body", out);
        break;
    case NODE_WHILE:
        fputs("While", out);
        print_position(node, out);
        print_node(node->as.loop.condition, depth + 1, "condition", out);
        print_node(node->as.loop.body, depth + 1, "body", out);
        break;
    case NODE_DO_WHILE:
        fputs("DoWhile", out);
        print_position(node, out);
        print_node(node->as.loop.body, depth + 1, "body", out);
        print_node(node->as.loop.condition, depth + 1, "condition", out);
        break;
    case NODE_BREAK:
        fputs("Break", out);
        print_position(node, out);
        break;
    case NODE_CONTINUE:
        fputs("Continue", out);
        print_position(node, out);
        break;
    case NODE_RETURN:
        fputs("Return", out);
        print_position(node, out);
        if (node->as.return_stmt.value != NULL) {
            print_node(node->as.return_stmt.value, depth + 1, "value", out);
        }
        break;
    case NODE_HONK:
        fputs("Honk", out);
        print_position(node, out);
        print_list(&node->as.honk.args, depth + 1, "arg", out);
        break;
    case NODE_REFUEL:
        fputs("Refuel", out);
        print_position(node, out);
        print_node(node->as.refuel.target, depth + 1, "target", out);
        break;
    case NODE_BINARY:
        fprintf(out, "Binary %s", ast_operator_text(node->as.binary.op));
        print_position(node, out);
        print_node(node->as.binary.left, depth + 1, "left", out);
        print_node(node->as.binary.right, depth + 1, "right", out);
        break;
    case NODE_UNARY:
        fprintf(out, "Unary %s", ast_operator_text(node->as.unary.op));
        print_position(node, out);
        print_node(node->as.unary.operand, depth + 1, NULL, out);
        break;
    case NODE_CAST:
        fprintf(out, "Cast %s", ast_type_name(node->as.cast.target_type));
        print_position(node, out);
        print_node(node->as.cast.operand, depth + 1, NULL, out);
        break;
    case NODE_WIDEN:
        fputs("Widen rpm -> fuel", out);
        print_position(node, out);
        print_node(node->as.cast.operand, depth + 1, NULL, out);
        break;
    case NODE_CALL:
        fprintf(out, "Call %s", node->as.call.name);
        print_position(node, out);
        print_list(&node->as.call.args, depth + 1, "arg", out);
        break;
    case NODE_INDEX:
        fprintf(out, "Index %s", node->as.index.name);
        print_position(node, out);
        print_node(node->as.index.index, depth + 1, "index", out);
        break;
    case NODE_VAR_REF:
        fprintf(out, "VarRef %s", node->as.var_ref.name);
        print_position(node, out);
        break;
    case NODE_INT_LIT:
        fprintf(out, "IntLit %ld", (long)node->as.int_value);
        print_position(node, out);
        break;
    case NODE_FLOAT_LIT: {
        /* %g, plus ".0" when the text looks like an integer (as honk prints
         * fuel values, LANGUAGE_SPEC.md §7.9), so 2.0 is not shown as 2 */
        char text[64];
        snprintf(text, sizeof text, "%g", node->as.float_value);
        fprintf(out, "FloatLit %s%s", text, strpbrk(text, ".eni") == NULL ? ".0" : "");
        print_position(node, out);
        break;
    }
    case NODE_CHAR_LIT:
        fputs("CharLit '", out);
        print_escaped_char(node->as.char_value, '\'', out);
        fprintf(out, "' (%d)", (int)node->as.char_value);
        print_position(node, out);
        break;
    case NODE_STRING_LIT:
        fputs("StringLit \"", out);
        for (size_t index = 0; index < node->as.string.length; index++) {
            print_escaped_char((unsigned char)node->as.string.text[index], '"', out);
        }
        fputc('"', out);
        print_position(node, out);
        break;
    case NODE_BOOL_LIT:
        fprintf(out, "BoolLit %s", node->as.bool_value ? "on" : "off");
        print_position(node, out);
        break;
    case NODE_ERROR:
        fputs("Error", out);
        print_position(node, out);
        break;
    }
}

void ast_print(const Node *root, FILE *out)
{
    print_node(root, 0, NULL, out);
}
