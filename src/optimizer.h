/*
 * optimizer.h — Phase 6: machine-independent optimization of the TAC.
 *
 * Every technique is a separate pass that can be switched on or off
 * (trqc --passes=LIST) and logs each change it makes. The passes run in a
 * fixed order, repeatedly, until none of them changes anything:
 *   fold      constant folding (+ algebraic identities x+0, x*1, ...)
 *   constprop global constant propagation (reaching definitions)
 *   copyprop  copy propagation (inside each basic block)
 *   cse       DAG-based common-subexpression elimination (each basic block)
 *   dce       dead-code elimination (liveness) and unreachable-code removal
 *   licm      loop-invariant code motion (dominators, back edges, loops)
 *   jumps     jump optimization (jump to jump, jump to next, unused labels)
 * Machine-dependent optimization (peephole) runs on the VM code in Phase 7.
 */
#ifndef TRQ_OPTIMIZER_H
#define TRQ_OPTIMIZER_H

#include "tac.h"

#include <stdio.h>

typedef enum {
    PASS_FOLD,
    PASS_CONSTPROP,
    PASS_COPYPROP,
    PASS_CSE,
    PASS_DCE,
    PASS_LICM,
    PASS_JUMPS,
    PASS_COUNT
} OptPass;

typedef struct {
    int enabled[PASS_COUNT];
} OptOptions;

typedef struct {
    OptPass pass;
    int function;   /* index in the program's functions */
    char *text;     /* what changed, e.g. "line 4: t1 = 2 * 3  =>  t1 = 6" */
} OptLogEntry;

typedef struct {
    OptLogEntry *entries;
    int count;
    int capacity;
    int changes[PASS_COUNT]; /* number of changes per technique */
    int removed[PASS_COUNT]; /* instructions removed per technique (negative: added) */
    int rounds;              /* rounds until nothing changed (largest over functions) */
} OptLog;

const char *opt_pass_name(OptPass pass);   /* "fold", "constprop", ... */
const char *opt_pass_title(OptPass pass);  /* "constant folding", ... */
/* Every pass on. */
void opt_default_options(OptOptions *options);
/* Parses "all", "none" or a comma-separated list of pass names. Returns 0
 * and leaves options unchanged if a name is unknown. */
int opt_parse_passes(const char *list, OptOptions *options);

/* Optimizes every function of the program in place. log may be NULL. */
void optimize_program(TacProgram *program, const OptOptions *options, OptLog *log);
void opt_log_free(OptLog *log);

/* trqc --opt-report: per function, the original and the optimized TAC side
 * by side and the list of changes; then a table per technique. */
void opt_print_report(const TacProgram *original, const TacProgram *optimized, const OptOptions *options,
                      const OptLog *log, FILE *out);

#endif
