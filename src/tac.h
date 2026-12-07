/*
 * tac.h — Phase 5: three-address code (TAC) as quadruples.
 *
 * Every instruction is a quadruple (op, arg1, arg2, result) with at most one
 * operator on the right-hand side, for example
 *     t1 = a + b          (+, a, b, t1)
 *     if x < 10 goto L2   (if<, x, 10, L2)
 *     a[i] = t3           ([]=, i, t3, a)
 * Operands are temporaries t1, t2, ... (numbered per function), named
 * variables (a Symbol of the symbol table), constants and labels L1, L2, ...
 * (numbered per program). Conditions are translated into jumping code with
 * short-circuit evaluation, and a gearbox into a chain of comparisons.
 *
 * The program is a list of functions. The first one, "$start", sets every
 * global variable and then calls ignite(). Phase 6 rewrites these lists and
 * Phase 7 translates them into VM code.
 */
#ifndef TRQ_TAC_H
#define TRQ_TAC_H

#include "ast.h"
#include "symtab.h"

#include <stdio.h>

typedef enum {
    OPD_NONE,  /* unused field */
    OPD_TEMP,  /* temporary t<number> */
    OPD_VAR,   /* named variable: global, local or parameter (symbol) */
    OPD_CONST, /* constant: value, or string_index for a convoy */
    OPD_LABEL, /* label L<number> */
    OPD_FUNC   /* function (symbol; printed with its mangled name) */
} OperandKind;

typedef struct {
    OperandKind kind;
    BaseType type;     /* type of the value (element type for an array variable) */
    int is_array;      /* a whole array (array variable passed as argument) */
    int number;        /* OPD_TEMP: temporary number; OPD_LABEL: label number */
    Symbol *symbol;    /* OPD_VAR, OPD_FUNC */
    ConstValue value;  /* OPD_CONST of a scalar type other than convoy */
    int string_index;  /* OPD_CONST of type convoy: index in the program's string pool */
} Operand;

typedef enum {
    TAC_COPY,                                         /* result = arg1 */
    TAC_ADD, TAC_SUB, TAC_MUL, TAC_DIV, TAC_MOD,      /* result = arg1 op arg2 (rpm or fuel) */
    TAC_CONCAT,                                       /* result = arg1 concat arg2 (convoy) */
    TAC_LT, TAC_LE, TAC_GT, TAC_GE, TAC_EQ, TAC_NE,   /* result = arg1 relop arg2 (ignition) */
    TAC_NEG,                                          /* result = - arg1 */
    TAC_NOT,                                          /* result = not arg1 */
    TAC_I2F, TAC_F2I, TAC_C2I, TAC_I2C,               /* result = conversion of arg1 */
    TAC_INDEX_LOAD,                                   /* result = arg1[arg2] */
    TAC_INDEX_STORE,                                  /* result[arg1] = arg2 */
    TAC_ARRAY_DECL,                                   /* array result[arg1]: every element = default */
    TAC_LABEL,                                        /* result: */
    TAC_GOTO,                                         /* goto result */
    TAC_IF_LT, TAC_IF_LE, TAC_IF_GT, TAC_IF_GE, TAC_IF_EQ, TAC_IF_NE, /* if arg1 relop arg2 goto result */
    TAC_IF_TRUE,                                      /* if arg1 goto result */
    TAC_IF_FALSE,                                     /* ifFalse arg1 goto result */
    TAC_PARAM,                                        /* param arg1 */
    TAC_CALL,                                         /* [result =] call arg1, arg2 (argument count) */
    TAC_RETURN,                                       /* return [arg1] */
    TAC_PRINT,                                        /* print arg1 (no newline) */
    TAC_PRINTLN,                                      /* println (ends the honk line) */
    TAC_READ,                                         /* result = read <type of result> */
    TAC_NOP,                                          /* deleted by Phase 6 (removed by compaction) */
    TAC_OP_COUNT                                      /* number of operations (not an operation) */
} TacOp;

typedef struct {
    TacOp op;
    Operand result;
    Operand arg1;
    Operand arg2;
    int line;   /* source position, for runtime error messages */
    int column;
} TacInstr;

typedef struct {
    char *name;          /* mangled name ("average$rr"), or "$start" */
    Symbol *symbol;      /* the function, or NULL for $start */
    TacInstr *code;
    int count;
    int capacity;
    int temp_count;      /* temporaries t1 .. t<temp_count> */
    int param_count;
    int frame_size;      /* slots for parameters and locals (Phase 4) */
    Symbol **renamed;    /* variables printed as name#scope because another */
    int renamed_count;   /* variable used in this function has the same name */
} TacFunction;

typedef struct {
    TacFunction *functions; /* functions[0] is $start */
    int function_count;
    int label_count;        /* labels L1 .. L<label_count> */
    char **strings;         /* the convoy constant pool */
    size_t *string_lengths;
    int string_count;
    int string_capacity;
    int global_count;       /* global variable slots */
} TacProgram;

/* Translates a semantically correct program into TAC (Phase 5). */
TacProgram *tac_generate(const Node *program, const SymbolTable *table);
void tac_free(TacProgram *program);

/* Prints every function, one quadruple per line (trqc --tac). */
void tac_print(const TacProgram *program, FILE *out);
/* Header line and code of one function (also used by Phase 6). */
void tac_print_function(const TacProgram *program, const TacFunction *function, FILE *out);
/* The readable form of one instruction ("t1 = a + b") into text. */
void tac_format(const TacProgram *program, const TacFunction *function, const TacInstr *instr, char *text,
                size_t size);
/* A fuel value as the shortest text that reads back as exactly the same
 * double, with ".0" added to a whole number ("0.1", "3.0", "1.0000001"). */
void tac_format_fuel(double value, char *text, size_t size);
/* The text of one operand ("t1", "x", "3.5", "L2"). */
void tac_format_operand(const TacProgram *program, const TacFunction *function, const Operand *operand,
                        char *text, size_t size);
/* Recomputes which variables need the name#scope form (after Phase 6 edits). */
void tac_compute_names(TacFunction *function);

/* Small helpers shared with Phases 6 and 7. */
const char *tac_op_symbol(TacOp op);      /* "+", "=[]", "if<", "param", ... */
int tac_is_jump(TacOp op);                /* GOTO and every IF_* */
int tac_is_conditional_jump(TacOp op);    /* every IF_* */
int tac_defines_result(const TacInstr *instr); /* writes a temp/variable in `result` */
int tac_operand_equal(const Operand *left, const Operand *right);
Operand tac_temp(TacFunction *function, BaseType type);
Operand tac_const_int(int32_t value);
Operand tac_const_float(double value);
Operand tac_const_bool(int value);
/* A convoy constant (added to the string pool once). */
Operand tac_const_string(TacProgram *program, const char *text, size_t length);
Operand tac_label(int number);
void tac_emit(TacFunction *function, TacOp op, Operand result, Operand arg1, Operand arg2, int line,
              int column);
/* Removes every TAC_NOP from a function (Phase 6). */
void tac_compact(TacFunction *function);

#endif
