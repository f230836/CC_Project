/*
 * regalloc.h — Phase 7: register allocation for the code generator.
 *
 * The scheme of the simple code generator (Aho et al. §8.6): inside a basic
 * block, a register descriptor records which values each register holds,
 * and an address descriptor records, for every value, the registers that
 * hold it and whether its home (memory slot) is up to date. getReg
 * (ra_use / ra_result) picks a register for a value:
 *   1. a register that already holds it;
 *   2. an empty register;
 *   3. a register whose values are all safe to drop (also in memory, a
 *      constant, or never used again);
 *   4. otherwise it spills: the register whose values are used farthest in
 *      the future (next-use information) has its dirty values stored to
 *      their homes, and is reused.
 * A "value" is a named variable, a temporary or a constant. Constants are
 * never stored: they are reloaded with LDC (rematerialized).
 */
#ifndef TRQ_REGALLOC_H
#define TRQ_REGALLOC_H

#include "tac.h"
#include "vm.h"

#define RA_NO_USE (-1)          /* next_use: not used again in this block */
#define RA_LIVE_OUT 1000000000  /* next_use: used only after the block (farthest) */

typedef enum {
    HOME_FRAME,   /* frame slot `slot` */
    HOME_GLOBAL,  /* global slot `slot` */
    HOME_CONST    /* constant-pool entry `slot` (never stored) */
} HomeKind;

typedef struct {
    Operand operand;    /* the TAC operand, for printing */
    HomeKind home;
    int slot;
    unsigned registers; /* address descriptor: bit r set = R<r> holds the current value */
    int in_memory;      /* the home holds the current value */
    int next_use;       /* index of the next use in the block, RA_NO_USE or RA_LIVE_OUT */
    int live_out;       /* needed after the block (variables, temporaries used in other blocks) */
    unsigned ever;      /* every register it was ever given (for the report) */
    int spilled;        /* stored to its home to free a register */
} RaValue;

/* A growable list of report lines. */
typedef struct {
    char **lines;
    int count;
    int capacity;
} TextList;

void text_list_add(TextList *list, const char *format, ...);
void text_list_free(TextList *list);

typedef struct {
    VmFunction *out;           /* instructions are appended here */
    const TacProgram *tac;
    const TacFunction *function;
    RaValue *values;
    int value_count;
    int *holds[VM_REGISTER_COUNT];  /* register descriptor: the values each register holds */
    int hold_count[VM_REGISTER_COUNT];
    int hold_capacity[VM_REGISTER_COUNT];
    int line, column, tac_index;    /* position copied into emitted instructions */
    int loads, stores, spills;      /* statistics for the report */
    TextList *log;                  /* spill messages */
} RegAlloc;

void ra_init(RegAlloc *ra, VmFunction *out, const TacProgram *tac, const TacFunction *function,
             int value_count, TextList *log);
void ra_free(RegAlloc *ra);

/* Returns a register holding the value (loading it if needed); registers in
 * `locked` (bit mask) are not taken from other operands of the instruction. */
int ra_use(RegAlloc *ra, int value, unsigned locked);
/* Returns a register to receive a new value (its old contents are saved or
 * safe to drop). Call after the operands' next-use information is updated. */
int ra_result(RegAlloc *ra, unsigned locked);
/* After the instruction wrote `value` into `reg`: reg holds only that value,
 * which is no longer in memory (dirty). */
void ra_define(RegAlloc *ra, int reg, int value);
/* x = y: `value` now also lives in `reg` (which keeps y), not in memory. */
void ra_define_copy(RegAlloc *ra, int reg, int value);
/* The value changed in memory (array (re)creation): drop register copies. */
void ra_forget_value(RegAlloc *ra, int value);
/* Stores every dirty value that is still needed (next use or live out);
 * with globals_only, only global variables (at a return). */
void ra_store_needed(RegAlloc *ra, int globals_only);
/* Forgets all register contents (end of a block, after a call). */
void ra_clear(RegAlloc *ra);
/* Text of a value ("t3", "x", "5"). */
void ra_value_text(const RegAlloc *ra, int value, char *text, size_t size);

#endif
