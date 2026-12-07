/*
 * codegen.h — Phase 7: target code generation (TAC -> TORQUE VM code).
 *
 * For every function of the (optimized) TAC, and every basic block of it:
 *   1. DAG-based ordering: the block's expression trees (single-use
 *      temporaries computed by pure instructions) are reordered with the
 *      Sethi-Ullman labelling, so the subtree that needs more registers is
 *      evaluated first;
 *   2. instruction selection: each TAC instruction is matched against the
 *      pattern table of docs/phase7_target.md §6 (e.g. "t = x + 5" becomes
 *      ADDI when the constant fits an immediate);
 *   3. register allocation with register/address descriptors, next-use
 *      information and spilling (regalloc.h);
 *   4. machine-dependent optimization: a peephole pass over the VM code
 *      (redundant load after store, x*2 -> x+x, jump to next, jump to jump,
 *      unreachable code).
 * The cost of every instruction (vm_cost) is added up per function, before
 * and after the peephole pass.
 */
#ifndef TRQ_CODEGEN_H
#define TRQ_CODEGEN_H

#include "regalloc.h"
#include "tac.h"
#include "vm.h"

#include <stdio.h>

/* What the code generator did in one function (trqc --asm). */
typedef struct {
    TextList allocation;  /* "t3 -> R1" lines: registers given to each temporary/variable */
    TextList spills;      /* spill messages */
    TextList ordering;    /* Sethi-Ullman reorderings */
    TextList peephole;    /* peephole changes */
    int *label_at;        /* instruction index of every label (-1: none), size label_count + 1 */
    int loads, stores, spills_count;
    int trees, reordered_trees;
    int cost_before, cost_after;    /* static cost before/after the peephole pass */
    int count_before, count_after;  /* instruction counts before/after */
} FunctionReport;

typedef struct {
    FunctionReport *functions; /* one per VmProgram function */
    int function_count;
    int label_count;
} CodegenReport;

/* Translates a TAC program into a VM program. report may be NULL. */
VmProgram *codegen_generate(const TacProgram *tac, CodegenReport *report);
void codegen_report_free(CodegenReport *report);
/* trqc --asm: every function's VM code with costs and the TAC instruction
 * each piece came from, then the register allocation, the Sethi-Ullman and
 * peephole logs and the cost totals. */
void codegen_print(const VmProgram *program, const TacProgram *tac, const CodegenReport *report, FILE *out);

#endif
