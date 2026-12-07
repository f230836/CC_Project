/*
 * vm.h — Phase 7: the TORQUE virtual machine (target machine).
 *
 * A register machine with 8 general registers R0..R7, a global data area,
 * and one stack frame per active call. Every register and memory slot holds
 * a tagged Value (rpm, fuel, car, convoy, ignition or an array
 * reference). Instructions have at most three register operands plus one
 * immediate field (a constant-pool index, a slot number, a label/function
 * index or a small integer). The instruction set, its costs, the calling
 * convention and the frame layout are documented in docs/phase7_target.md.
 *
 * codegen.c produces a VmProgram from the optimized TAC; vm_run executes it.
 */
#ifndef TRQ_VM_H
#define TRQ_VM_H

#include "ast.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define VM_REGISTER_COUNT 8
#define VM_MAX_CALL_DEPTH 1000 /* LANGUAGE_SPEC §10: more active calls is a stack overflow */

typedef enum {
    VAL_NONE,    /* never written (a temporary's home before its first store) */
    VAL_RPM,
    VAL_FUEL,
    VAL_CAR,
    VAL_CONVOY,
    VAL_IGNITION,
    VAL_ARRAY
} ValueKind;

/* An immutable convoy (string). The VM owns every convoy it creates and frees
 * them all when the program ends (they are linked through next). */
typedef struct VmString {
    struct VmString *next;
    size_t length;
    char text[]; /* length characters, then a '\0' */
} VmString;

typedef struct VmArray VmArray;

typedef struct {
    ValueKind kind;
    union {
        int32_t int_value;      /* rpm, car (0..255), ignition (0/1) */
        double float_value;     /* fuel */
        const VmString *string; /* convoy */
        VmArray *array;         /* array reference */
    } as;
} Value;

struct VmArray {
    VmArray *next_owned; /* list of the arrays owned by one frame */
    long owner;          /* serial number of the frame that created it */
    int32_t length;
    Value *elements;
};

typedef enum {
    /* data movement */
    VM_LDC,    /* Rd = constants[imm] */
    VM_LD,     /* Rd = frame slot imm */
    VM_LDG,    /* Rd = global slot imm */
    VM_ST,     /* frame slot imm = Ra */
    VM_STG,    /* global slot imm = Ra */
    VM_MOV,    /* Rd = Ra */
    /* rpm arithmetic (32-bit wrap-around) */
    VM_ADD, VM_SUB, VM_MUL, VM_DIV, VM_MOD, /* Rd = Ra op Rb */
    VM_ADDI, VM_SUBI, VM_MULI,              /* Rd = Ra op imm */
    VM_NEG,                                 /* Rd = -Ra */
    /* fuel arithmetic */
    VM_FADD, VM_FSUB, VM_FMUL, VM_FDIV, VM_FNEG,
    /* convoy */
    VM_CAT,    /* Rd = Ra concatenated with Rb */
    /* ignition */
    VM_NOT,    /* Rd = not Ra */
    /* conversions */
    VM_ITOF, VM_FTOI, VM_CTOI, VM_ITOC,
    /* comparisons: Rd = (Ra relop Rb), on two values of the same type */
    VM_CLT, VM_CLE, VM_CGT, VM_CGE, VM_CEQ, VM_CNE,
    /* control */
    VM_JMP,    /* goto imm */
    VM_BLT, VM_BLE, VM_BGT, VM_BGE, VM_BEQ, VM_BNE, /* if Ra relop Rb goto imm */
    VM_BT,     /* if Ra goto imm */
    VM_BF,     /* if not Ra goto imm */
    /* arrays */
    VM_ANEW,   /* frame slot imm = new array of src_b elements of type `type` */
    VM_ANEWG,  /* the same for global slot imm */
    VM_ALD,    /* Rd = Ra[Rb] (bounds-checked) */
    VM_AST,    /* Ra[Rb] = Rd (bounds-checked) */
    /* calls */
    VM_ARG,    /* push Ra as the next argument */
    VM_CALL,   /* call function imm with src_b arguments; result in Rd (dst -1: none) */
    VM_RET,    /* return Ra (src_a -1: no value) */
    /* input / output */
    VM_PRINT,  /* print Ra (no newline) */
    VM_PRINTLN,/* print a newline */
    VM_READ,   /* Rd = one value of type `type` read from standard input */
    VM_HALT,   /* end of the program */
    VM_OP_COUNT
} VmOp;

typedef struct {
    VmOp op;
    int dst;      /* destination register, or -1 */
    int src_a;    /* first source register, or -1 */
    int src_b;    /* second source register (or a count, see VmOp), or -1 */
    int32_t imm;  /* constant index, slot, target instruction, function, or value */
    BaseType type;/* ANEW/ANEWG element type, READ type */
    int line, column;  /* source position, for run-time errors */
    int tac_index;     /* the TAC instruction it was generated from (-1: none) */
} VmInstr;

typedef struct {
    char *name;        /* mangled name, as in the TAC */
    VmInstr *code;
    int count;
    int capacity;
    int param_count;
    int slot_count;    /* frame slots: parameters, locals, temporary homes */
} VmFunction;

typedef struct {
    VmFunction *functions; /* functions[0] is $start */
    int function_count;
    Value *constants;      /* the constant pool (convoys point into `strings`) */
    int constant_count;
    int constant_capacity;
    VmString *strings;     /* convoy constants, freed by vm_program_free */
    int global_count;
} VmProgram;

/* Static cost of one instruction (the cost model of docs/phase7_target.md:
 * 1 per instruction, + 1 per memory access or extra word, + 1 for a
 * multiplication, + 3 for a division). */
int vm_cost(const VmInstr *instr);
/* Mnemonic, e.g. "ADDI". */
const char *vm_op_name(VmOp op);
/* Readable form of one instruction, e.g. "ADD   R1, R2, R3". */
void vm_format(const VmProgram *program, const VmInstr *instr, char *text, size_t size);
/* Prints one constant as in source ("2.5", "'A'", "\"x\"", "on"). */
void vm_format_constant(const Value *value, char *text, size_t size);

/* Adds a constant to the pool (the same value is stored once); returns its index. */
int vm_add_constant(VmProgram *program, Value value);
/* Adds a convoy constant (copied) to the pool; returns its index. */
int vm_add_string_constant(VmProgram *program, const char *text, size_t length);
void vm_emit(VmFunction *function, VmInstr instr);
void vm_program_free(VmProgram *program);

/* Runs the program from $start, reading standard input and writing standard
 * output. Returns EXIT_OK, or EXIT_RUNTIME_ERROR after reporting
 * "file:line:col: error[RUN]: ...". */
int vm_run(const VmProgram *program);

#endif
