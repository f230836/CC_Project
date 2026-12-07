/*
 * cfg.c — Phase 6: basic-block partitioning (leader algorithm) and
 * control-flow graph construction (see cfg.h).
 */
#include "cfg.h"

#include "util.h"

#include <stdlib.h>
#include <string.h>

/* Adds the CFG edge from -> to (once) to both blocks' successor and
 * predecessor lists. */
static void add_edge(Cfg *cfg, int from, int to)
{
    BasicBlock *source = &cfg->blocks[from];
    BasicBlock *target = &cfg->blocks[to];
    for (int index = 0; index < source->successor_count; index++) {
        if (source->successors[index] == to) {
            return; /* e.g. "if x goto L1" right before L1 */
        }
    }
    source->successors = xrealloc(source->successors, sizeof(int) * (size_t)(source->successor_count + 1));
    source->successors[source->successor_count++] = to;
    target->predecessors = xrealloc(target->predecessors, sizeof(int) * (size_t)(target->predecessor_count + 1));
    target->predecessors[target->predecessor_count++] = from;
}

/* Depth-first marking of the blocks reachable from the entry. */
static void mark_reachable(Cfg *cfg)
{
    int *stack = xmalloc(sizeof(int) * (size_t)(cfg->block_count > 0 ? cfg->block_count : 1));
    int top = 0;
    if (cfg->block_count == 0) {
        free(stack);
        return;
    }
    cfg->blocks[0].reachable = 1;
    stack[top++] = 0;
    while (top > 0) {
        BasicBlock *block = &cfg->blocks[stack[--top]];
        for (int index = 0; index < block->successor_count; index++) {
            BasicBlock *next = &cfg->blocks[block->successors[index]];
            if (!next->reachable) {
                next->reachable = 1;
                stack[top++] = block->successors[index];
            }
        }
    }
    free(stack);
}

/* Leader algorithm + edges (Phase 6). */
Cfg *cfg_build(const TacFunction *function)
{
    Cfg *cfg = xcalloc(1, sizeof *cfg);
    int count = function->count;
    int *is_leader = xcalloc((size_t)(count > 0 ? count : 1), sizeof(int));
    int label_limit = 0;
    int *label_targeted;
    int *label_block;
    cfg->function = function;
    cfg->block_of = xcalloc((size_t)(count > 0 ? count : 1), sizeof(int));

    for (int index = 0; index < count; index++) {
        const TacInstr *instr = &function->code[index];
        if (instr->op == TAC_LABEL && instr->result.number > label_limit) {
            label_limit = instr->result.number;
        }
        if (tac_is_jump(instr->op) && instr->result.number > label_limit) {
            label_limit = instr->result.number;
        }
    }
    label_targeted = xcalloc((size_t)label_limit + 1, sizeof(int));
    label_block = xcalloc((size_t)label_limit + 1, sizeof(int));
    for (int index = 0; index < count; index++) {
        if (tac_is_jump(function->code[index].op)) {
            label_targeted[function->code[index].result.number] = 1;
        }
    }

    /* 1. find the leaders */
    for (int index = 0; index < count; index++) {
        const TacInstr *instr = &function->code[index];
        if (index == 0) {
            is_leader[index] = 1;
        }
        if (instr->op == TAC_LABEL && label_targeted[instr->result.number]) {
            is_leader[index] = 1;
        }
        if ((tac_is_jump(instr->op) || instr->op == TAC_RETURN) && index + 1 < count) {
            is_leader[index + 1] = 1;
        }
    }
    /* 2. each block runs from a leader to the instruction before the next one */
    for (int index = 0; index < count; index++) {
        if (is_leader[index]) {
            cfg->block_count++;
        }
    }
    cfg->blocks = xcalloc((size_t)(cfg->block_count > 0 ? cfg->block_count : 1), sizeof *cfg->blocks);
    {
        int block = -1;
        for (int index = 0; index < count; index++) {
            if (is_leader[index]) {
                block++;
                cfg->blocks[block].first = index;
            }
            cfg->blocks[block].last = index;
            cfg->block_of[index] = block;
            if (function->code[index].op == TAC_LABEL) {
                label_block[function->code[index].result.number] = block;
            }
        }
    }
    /* 3. edges: jump targets and fall-through */
    for (int block = 0; block < cfg->block_count; block++) {
        const TacInstr *last = &function->code[cfg->blocks[block].last];
        cfg->blocks[block].jump_target = -1;
        if (tac_is_jump(last->op)) {
            cfg->blocks[block].jump_target = label_block[last->result.number];
            add_edge(cfg, block, label_block[last->result.number]);
        }
        if (last->op != TAC_GOTO && last->op != TAC_RETURN && block + 1 < cfg->block_count) {
            add_edge(cfg, block, block + 1);
        }
    }
    mark_reachable(cfg);
    free(is_leader);
    free(label_targeted);
    free(label_block);
    return cfg;
}

void cfg_free(Cfg *cfg)
{
    if (cfg == NULL) {
        return;
    }
    for (int block = 0; block < cfg->block_count; block++) {
        free(cfg->blocks[block].successors);
        free(cfg->blocks[block].predecessors);
    }
    free(cfg->blocks);
    free(cfg->block_of);
    free(cfg);
}

static void print_block_list(const int *blocks, int count, FILE *out)
{
    if (count == 0) {
        fprintf(out, " -");
    }
    for (int index = 0; index < count; index++) {
        fprintf(out, "%s B%d", index > 0 ? "," : "", blocks[index] + 1);
    }
}

/* --cfg: every basic block with its instructions, predecessors and
 * successors, then the control-flow graph in Mermaid notation. */
void cfg_print(const TacProgram *program, const Cfg *cfg, FILE *out)
{
    const TacFunction *function = cfg->function;
    fprintf(out, "function %s: %d basic block%s\n", function->name, cfg->block_count,
            cfg->block_count == 1 ? "" : "s");
    for (int block = 0; block < cfg->block_count; block++) {
        const BasicBlock *basic = &cfg->blocks[block];
        const TacInstr *last = &function->code[basic->last];
        fprintf(out, "  B%d  (instructions %d-%d)%s%s\n", block + 1, basic->first + 1, basic->last + 1,
                block == 0 ? "  entry" : "", basic->reachable ? "" : "  UNREACHABLE");
        for (int index = basic->first; index <= basic->last; index++) {
            char text[400];
            tac_format(program, function, &function->code[index], text, sizeof text);
            fprintf(out, "    %4d  %s\n", index + 1, text);
        }
        fprintf(out, "    predecessors:");
        print_block_list(basic->predecessors, basic->predecessor_count, out);
        fprintf(out, "\n    successors:  ");
        print_block_list(basic->successors, basic->successor_count, out);
        if (last->op == TAC_RETURN) {
            fprintf(out, "%sexit", basic->successor_count > 0 ? ", " : " ");
        }
        fprintf(out, "\n");
    }
    fprintf(out, "  Mermaid:\n    flowchart TD\n");
    for (int block = 0; block < cfg->block_count; block++) {
        const BasicBlock *basic = &cfg->blocks[block];
        const TacInstr *last = &function->code[basic->last];
        for (int index = 0; index < basic->successor_count; index++) {
            int target = basic->successors[index];
            const char *edge_label = "";
            if (tac_is_conditional_jump(last->op)) {
                edge_label = target == basic->jump_target ? "|jump|" : "|fall|";
            }
            fprintf(out, "    B%d -->%s B%d\n", block + 1, edge_label, target + 1);
        }
        if (last->op == TAC_RETURN) {
            fprintf(out, "    B%d --> exit\n", block + 1);
        }
    }
}
