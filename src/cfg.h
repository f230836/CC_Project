/*
 * cfg.h — Phase 6: basic blocks and the control-flow graph of one function.
 *
 * Leaders (Aho et al. §8.4): the first instruction; every label that is the
 * target of a jump; every instruction right after a jump or a return. A
 * basic block runs from a leader up to the instruction before the next
 * leader. Edges: a jump goes to the block of its label; a block that does
 * not end with goto/return also falls through to the next block.
 */
#ifndef TRQ_CFG_H
#define TRQ_CFG_H

#include "tac.h"

#include <stdio.h>

typedef struct {
    int first;            /* index of the first instruction in function->code */
    int last;             /* index of the last instruction (inclusive) */
    int *successors;      /* block indices */
    int successor_count;
    int *predecessors;
    int predecessor_count;
    int jump_target;      /* block a final jump goes to, or -1 */
    int reachable;        /* reachable from the entry block */
} BasicBlock;

typedef struct {
    const TacFunction *function;
    BasicBlock *blocks;   /* blocks[0] is the entry block */
    int block_count;
    int *block_of;        /* block index of every instruction */
} Cfg;

/* Builds the CFG of a function (the function must not change while the
 * CFG is in use). */
Cfg *cfg_build(const TacFunction *function);
void cfg_free(Cfg *cfg);
/* trqc --cfg: every block with its instructions and edges, then the graph
 * in Mermaid notation. */
void cfg_print(const TacProgram *program, const Cfg *cfg, FILE *out);

#endif
