/*
 * regalloc.c — Phase 7: register and address descriptors and getReg with
 * spilling (see regalloc.h and docs/phase7_target.md §7).
 */
#include "regalloc.h"

#include "util.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ---- report lines -------------------------------------------------------------- */

void text_list_add(TextList *list, const char *format, ...)
{
    char line[512];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(line, sizeof line, format, arguments);
    va_end(arguments);
    if (list->count == list->capacity) {
        list->capacity = list->capacity == 0 ? 16 : list->capacity * 2;
        list->lines = xrealloc(list->lines, sizeof(char *) * (size_t)list->capacity);
    }
    list->lines[list->count++] = xstrdup(line);
}

void text_list_free(TextList *list)
{
    for (int index = 0; index < list->count; index++) {
        free(list->lines[index]);
    }
    free(list->lines);
    list->lines = NULL;
    list->count = list->capacity = 0;
}

/* ---- descriptors ------------------------------------------------------------------ */

void ra_init(RegAlloc *ra, VmFunction *out, const TacProgram *tac, const TacFunction *function,
             int value_count, TextList *log)
{
    memset(ra, 0, sizeof *ra);
    ra->out = out;
    ra->tac = tac;
    ra->function = function;
    ra->value_count = value_count;
    ra->values = xcalloc((size_t)(value_count > 0 ? value_count : 1), sizeof(RaValue));
    ra->log = log;
    ra->tac_index = -1;
}

void ra_free(RegAlloc *ra)
{
    for (int reg = 0; reg < VM_REGISTER_COUNT; reg++) {
        free(ra->holds[reg]);
    }
    free(ra->values);
}

void ra_value_text(const RegAlloc *ra, int value, char *text, size_t size)
{
    tac_format_operand(ra->tac, ra->function, &ra->values[value].operand, text, size);
}

/* Appends an instruction with the current source position. */
static void emit(RegAlloc *ra, VmOp op, int dst, int src_a, int32_t imm)
{
    VmInstr instr;
    memset(&instr, 0, sizeof instr);
    instr.op = op;
    instr.dst = dst;
    instr.src_a = src_a;
    instr.src_b = -1;
    instr.imm = imm;
    instr.line = ra->line;
    instr.column = ra->column;
    instr.tac_index = ra->tac_index;
    vm_emit(ra->out, instr);
}

static void hold(RegAlloc *ra, int reg, int value)
{
    if (ra->hold_count[reg] == ra->hold_capacity[reg]) {
        ra->hold_capacity[reg] = ra->hold_capacity[reg] == 0 ? 4 : ra->hold_capacity[reg] * 2;
        ra->holds[reg] = xrealloc(ra->holds[reg], sizeof(int) * (size_t)ra->hold_capacity[reg]);
    }
    ra->holds[reg][ra->hold_count[reg]++] = value;
    ra->values[value].registers |= 1u << reg;
    ra->values[value].ever |= 1u << reg;
}

/* Removes one value from one register's descriptor. */
static void unhold(RegAlloc *ra, int reg, int value)
{
    for (int index = 0; index < ra->hold_count[reg]; index++) {
        if (ra->holds[reg][index] == value) {
            ra->holds[reg][index] = ra->holds[reg][--ra->hold_count[reg]];
            break;
        }
    }
    ra->values[value].registers &= ~(1u << reg);
}

/* Empties a register's descriptor (its values must be safe to drop). */
static void evict(RegAlloc *ra, int reg)
{
    for (int index = 0; index < ra->hold_count[reg]; index++) {
        ra->values[ra->holds[reg][index]].registers &= ~(1u << reg);
    }
    ra->hold_count[reg] = 0;
}

/* Writes a value from a register to its home (ST / STG). */
static void store(RegAlloc *ra, int value, int reg)
{
    RaValue *entry = &ra->values[value];
    emit(ra, entry->home == HOME_GLOBAL ? VM_STG : VM_ST, -1, reg, entry->slot);
    entry->in_memory = 1;
    ra->stores++;
}

/* A value can be dropped from register reg without a store: it is a
 * constant, its home is up to date, another register holds it, or it is
 * never needed again. */
static int safe_to_drop(const RegAlloc *ra, int value, int reg)
{
    const RaValue *entry = &ra->values[value];
    return entry->home == HOME_CONST || entry->in_memory || (entry->registers & ~(1u << reg)) != 0
           || (entry->next_use == RA_NO_USE && !entry->live_out);
}

/* getReg: chooses a register not in `locked`, by the four rules of
 * regalloc.h, and returns it empty. */
static int choose_register(RegAlloc *ra, unsigned locked)
{
    int best = -1;
    int best_distance = -2;
    for (int reg = 0; reg < VM_REGISTER_COUNT; reg++) {      /* rule 2: an empty register */
        if (!(locked & (1u << reg)) && ra->hold_count[reg] == 0) {
            return reg;
        }
    }
    for (int reg = 0; reg < VM_REGISTER_COUNT; reg++) {      /* rule 3: nothing to save */
        int all_safe = !(locked & (1u << reg));
        for (int index = 0; all_safe && index < ra->hold_count[reg]; index++) {
            all_safe = safe_to_drop(ra, ra->holds[reg][index], reg);
        }
        if (all_safe) {
            evict(ra, reg);
            return reg;
        }
    }
    for (int reg = 0; reg < VM_REGISTER_COUNT; reg++) {      /* rule 4: spill, farthest next use */
        int nearest = RA_LIVE_OUT + 1;
        if (locked & (1u << reg)) {
            continue;
        }
        for (int index = 0; index < ra->hold_count[reg]; index++) {
            const RaValue *entry = &ra->values[ra->holds[reg][index]];
            /* no further use in this block (only after it) counts as farthest */
            int distance = entry->next_use == RA_NO_USE ? RA_LIVE_OUT : entry->next_use;
            if (!safe_to_drop(ra, ra->holds[reg][index], reg) && distance < nearest) {
                nearest = distance;
            }
        }
        if (nearest > best_distance) {
            best_distance = nearest;
            best = reg;
        }
    }
    for (int index = 0; index < ra->hold_count[best]; index++) {
        int value = ra->holds[best][index];
        if (!safe_to_drop(ra, value, best)) {
            char name[96];
            char home[32];
            store(ra, value, best);
            ra->values[value].spilled = 1;
            ra->spills++;
            ra_value_text(ra, value, name, sizeof name);
            snprintf(home, sizeof home, "[%s+%d]", ra->values[value].home == HOME_GLOBAL ? "g" : "fp",
                     ra->values[value].slot);
            text_list_add(ra->log, "spill: %s stored from R%d to %s (all %d registers in use)", name, best, home,
                          VM_REGISTER_COUNT);
        }
    }
    evict(ra, best);
    return best;
}

int ra_use(RegAlloc *ra, int value, unsigned locked)
{
    RaValue *entry = &ra->values[value];
    int reg;
    if (entry->registers != 0) {                             /* rule 1: already in a register */
        for (reg = 0; reg < VM_REGISTER_COUNT; reg++) {
            if (entry->registers & (1u << reg)) {
                return reg;
            }
        }
    }
    reg = choose_register(ra, locked);
    switch (entry->home) {
    case HOME_CONST: emit(ra, VM_LDC, reg, -1, entry->slot); break;
    case HOME_GLOBAL: emit(ra, VM_LDG, reg, -1, entry->slot); break;
    default: emit(ra, VM_LD, reg, -1, entry->slot); break;
    }
    ra->loads++;
    entry->in_memory = 1;
    hold(ra, reg, value);
    return reg;
}

int ra_result(RegAlloc *ra, unsigned locked)
{
    return choose_register(ra, locked);
}

void ra_define(RegAlloc *ra, int reg, int value)
{
    RaValue *entry = &ra->values[value];
    for (int other = 0; other < VM_REGISTER_COUNT; other++) {
        if (entry->registers & (1u << other)) {
            unhold(ra, other, value);
        }
    }
    evict(ra, reg);
    hold(ra, reg, value);
    entry->in_memory = 0;
}

void ra_define_copy(RegAlloc *ra, int reg, int value)
{
    RaValue *entry = &ra->values[value];
    for (int other = 0; other < VM_REGISTER_COUNT; other++) {
        if (other != reg && (entry->registers & (1u << other))) {
            unhold(ra, other, value);
        }
    }
    if (!(entry->registers & (1u << reg))) {
        hold(ra, reg, value);
    }
    entry->in_memory = 0;
}

void ra_forget_value(RegAlloc *ra, int value)
{
    for (int reg = 0; reg < VM_REGISTER_COUNT; reg++) {
        if (ra->values[value].registers & (1u << reg)) {
            unhold(ra, reg, value);
        }
    }
    ra->values[value].in_memory = 1;
}

void ra_store_needed(RegAlloc *ra, int globals_only)
{
    for (int reg = 0; reg < VM_REGISTER_COUNT; reg++) {
        for (int index = 0; index < ra->hold_count[reg]; index++) {
            int value = ra->holds[reg][index];
            const RaValue *entry = &ra->values[value];
            int needed = globals_only ? entry->home == HOME_GLOBAL
                                      : (entry->next_use != RA_NO_USE || entry->live_out);
            if (!entry->in_memory && entry->home != HOME_CONST && needed) {
                store(ra, value, reg);
            }
        }
    }
}

void ra_clear(RegAlloc *ra)
{
    for (int reg = 0; reg < VM_REGISTER_COUNT; reg++) {
        evict(ra, reg);
    }
}
