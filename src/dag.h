/*
 * dag.h — Phase 4: directed acyclic graphs (DAGs) for expressions.
 *
 * For every statement of every function, the expressions of the statement
 * are turned into one DAG by value numbering: a node (operator, children)
 * that already exists is reused instead of being created again, so a
 * common subexpression such as the two (a + b) in (a + b) * (a + b) becomes
 * a single shared node. Calls are never shared (they may have side
 * effects). Printed by trqc --dag.
 */
#ifndef TRQ_DAG_H
#define TRQ_DAG_H

#include "ast.h"
#include "tac.h"

#include <stdio.h>

/* Prints the DAG of each statement that contains an expression. */
void dag_print_program(const Node *program, FILE *out);
/* Phase 6: prints the DAG of every basic block of the TAC (Aho et al. §8.5):
 * leaves for initial values, one node per distinct computation (common
 * subexpressions reused), names attached to the node holding their final
 * value, and the block's side effects in order. */
void dag_print_blocks(const TacProgram *tac, FILE *out);

#endif
