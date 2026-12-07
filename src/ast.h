/*
 * ast.h — the abstract syntax tree built by the parser (Phase 3) and used by
 * every later phase.
 *
 * Each node has a kind, the source position of the token that identifies it
 * (the keyword of a statement, the operator of an operation, the name of a
 * declarator or call) and kind-specific fields in the union `as`.
 * A node owns its children and strings; ast_free frees a whole tree.
 *
 * Phase 4 (semantic.c) adds annotations to the same nodes: the type of every
 * expression, its compile-time value when it has one, and a link to the
 * Symbol of every name; implicit conversions become NODE_WIDEN nodes.
 */
#ifndef TRQ_AST_H
#define TRQ_AST_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* The scalar types of TORQUE (LANGUAGE_SPEC.md §3), plus neutral (void). */
typedef enum {
    TYPE_RPM,   /* int */
    TYPE_FUEL, /* double */
    TYPE_CAR,   /* char */
    TYPE_CONVOY,    /* string */
    TYPE_IGNITION,  /* bool */
    TYPE_NEUTRAL,   /* void, return type only */
    TYPE_ERROR    /* Phase 4: the type of an expression that had a semantic error */
} BaseType;

/* Every operator of the language (LANGUAGE_SPEC.md §4.1, §6.2). */
typedef enum {
    /* binary */
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD,
    OP_LT, OP_LE, OP_GT, OP_GE, OP_EQ, OP_NE,
    OP_AND, OP_OR,
    /* unary */
    OP_NEG, OP_NOT,
    /* assignment statement operators */
    OP_ASSIGN, OP_ADD_ASSIGN, OP_SUB_ASSIGN, OP_MUL_ASSIGN, OP_DIV_ASSIGN, OP_MOD_ASSIGN
} Operator;

typedef enum {
    /* program structure */
    NODE_PROGRAM, NODE_FUNC_DEF, NODE_PARAM, NODE_VAR_DECL, NODE_DECLARATOR,
    /* statements */
    NODE_BLOCK, NODE_ASSIGN, NODE_CALL_STMT, NODE_IF, NODE_GEARBOX, NODE_GEAR_CLAUSE,
    NODE_FOR, NODE_WHILE, NODE_DO_WHILE, NODE_BREAK, NODE_CONTINUE, NODE_RETURN,
    NODE_HONK, NODE_REFUEL,
    /* expressions */
    NODE_BINARY, NODE_UNARY, NODE_CAST, NODE_CALL, NODE_INDEX, NODE_VAR_REF,
    NODE_WIDEN,   /* Phase 4: implicit rpm -> fuel conversion (uses as.cast) */
    NODE_INT_LIT, NODE_FLOAT_LIT, NODE_CHAR_LIT, NODE_STRING_LIT, NODE_BOOL_LIT,
    /* placeholder for a part that could not be parsed (syntax error) */
    NODE_ERROR
} NodeKind;

typedef struct Node Node;
struct Symbol; /* symtab.h */

/* A compile-time constant value: the synthesized attribute `val` (Phase 4). */
typedef union {
    int32_t int_value;        /* rpm */
    double float_value;       /* fuel */
    unsigned char char_value; /* car */
    int bool_value;           /* ignition */
} ConstValue;

/* A growable array of child nodes. */
typedef struct {
    Node **items;
    size_t count;
    size_t capacity;
} NodeList;

struct Node {
    NodeKind kind;
    int line;   /* position of the identifying token (1-based) */
    int column;
    /* Phase 4 annotations (set by semantic_analyze; zero before it runs) */
    int is_typed;           /* expressions: value_type is set */
    BaseType value_type;    /* expressions: the type (synthesized attribute) */
    int value_is_array;     /* expressions: a whole array (array argument) */
    int has_constant;       /* expressions: the value is known at compile time */
    ConstValue constant;    /* ... and this is it (synthesized attribute val) */
    struct Symbol *symbol;  /* VAR_REF, INDEX, DECLARATOR, PARAM: the variable;
                               CALL, FUNC_DEF: the function (the chosen overload) */
    union {
        struct { NodeList items; } program;                       /* functions and globals, in order */
        struct { BaseType return_type; char *name; NodeList params; Node *body; } func_def;
        struct { BaseType type; char *name; int is_array; } param; /* is_array: T name[] */
        struct { int is_bolted; BaseType type; NodeList declarators; } var_decl;
        struct {
            char *name;
            Node *init;          /* scalar initializer, or NULL */
            int is_array;        /* name[size] */
            int32_t array_size;
            int has_init_list;   /* name[size] = { ... } */
            NodeList init_list;
        } declarator;
        struct { NodeList statements; } block;
        struct { Node *target; Operator op; Node *value; } assign; /* target: VAR_REF or INDEX */
        struct { Node *call; } call_stmt;                          /* a NODE_CALL */
        struct { Node *condition; Node *then_block; Node *else_branch; } if_stmt; /* else: BLOCK, IF or NULL */
        struct { Node *subject; NodeList clauses; Node *default_clause; } gearbox;
        struct {
            int is_default;      /* the idle: clause */
            int label_is_char;   /* gear 'A': */
            int32_t label_value; /* integer label, or the char code */
            NodeList statements;
        } gear_clause;
        struct { Node *init; Node *condition; Node *step; Node *body; } for_stmt; /* init: VAR_DECL or ASSIGN */
        struct { Node *condition; Node *body; } loop;              /* WHILE and DO_WHILE */
        struct { Node *value; } return_stmt;                       /* value may be NULL */
        struct { NodeList args; } honk;
        struct { Node *target; } refuel;
        struct { Operator op; Node *left; Node *right; } binary;
        struct { Operator op; Node *operand; } unary;
        struct { BaseType target_type; Node *operand; } cast;
        struct { char *name; NodeList args; } call;
        struct { char *name; Node *index; } index;
        struct { char *name; } var_ref;
        int32_t int_value;
        double float_value;
        unsigned char char_value;
        int bool_value;
        struct { char *text; size_t length; } string;              /* decoded; may contain NUL */
    } as;
};

/* Allocates a node with every field zeroed (lists empty, pointers NULL). */
Node *ast_new(NodeKind kind, int line, int column);
void ast_list_push(NodeList *list, Node *node);
/* Frees the node, all its children and strings. Accepts NULL. */
void ast_free(Node *node);

const char *ast_type_name(BaseType type);         /* "rpm", ... */
const char *ast_operator_text(Operator op);       /* "+", "and", "+=", ... */
/* Prints the tree, one node per line, children indented (trqc --ast). */
void ast_print(const Node *root, FILE *out);

#endif
