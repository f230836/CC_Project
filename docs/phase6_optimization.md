# Phase 6 — Code Optimization

This document explains how `trqc` improves the three-address code (TAC) of
Phase 5 before it is translated to VM code. Every listing below is **real
output** of `trqc`, pasted in by a script. The same outputs are checked by
golden tests in `tests/expected/`, so the listings cannot silently go out of
date.

Source files:

| File | What it holds |
|---|---|
| `src/cfg.h`, `src/cfg.c` | basic blocks (leader algorithm) and the control-flow graph |
| `src/optimizer.h`, `src/optimizer.c` | the seven machine-independent passes and the change log |
| `src/dag.c` (`dag_print_blocks`) | one DAG per basic block (printed by `--dag`) |
| `src/codegen.c` (`peephole`) | the machine-dependent peephole pass on the VM code (Phase 7) |
| `src/main.c` | `--cfg`, `--opt-tac`, `--opt-report`, `--passes=LIST` |

```
trqc file.trq --cfg                  # basic blocks + control-flow graph (with a Mermaid graph)
trqc file.trq --dag                  # expression DAGs (Phase 4) + one DAG per basic block
trqc file.trq --opt-tac              # the optimized TAC
trqc file.trq --opt-report           # original vs optimized TAC side by side + every change + table
trqc file.trq --asm                  # VM code, including the peephole log (machine-dependent)
trqc file.trq <mode> --passes=LIST   # choose the passes: all (default), none, or e.g. fold,dce
```

## 1. How the optimizer runs

The optimizer works on one function at a time. It runs the passes in this
order, and it repeats the whole sequence until no pass changes anything
(at most 50 rounds; the limit is a safety net):

| # | Pass (`--passes` name) | Scope | Algorithm |
|---|---|---|---|
| 1 | constant folding (`fold`) | one instruction | evaluate constant operations; algebraic identities |
| 2 | constant propagation (`constprop`) | whole function (global) | reaching definitions (iterative data flow) |
| 3 | copy propagation (`copyprop`) | one basic block (local) | table of active copies, killed on assignment |
| 4 | common subexpressions (`cse`) | one basic block (local) | DAG / value numbering |
| 5 | dead-code elimination (`dce`) | whole function (global) | unreachable blocks + liveness (iterative data flow) |
| 6 | loop-invariant code motion (`licm`) | each loop | dominators, back edges, natural loops, preheader |
| 7 | jump optimization (`jumps`) | whole function | jump-to-jump, jump-to-next, reversed conditions, unused labels |

Repeating matters because one pass creates work for another. In §12,
folding `60 * 60` creates a constant that propagation pushes into
`seconds = t1 * 24`, which folding then computes in the next round.

Every pass writes one log line per change. `--opt-report` prints them in
the order they happened, as `[pass] line N: before  =>  after (reason)`.

**Rules every pass keeps.** They are listed at the top of `src/optimizer.c`:

- An instruction that can stop the program with a runtime error (division,
  `f2i`, `i2c`, an array access, `read`) is never removed or moved, unless
  its constant operands make the error impossible. A division by zero is
  never folded.
- A call may read and change every global variable.
- A store to a global variable is never removed, because another function
  may read it.
- Array elements are never tracked. Every array access stays.

**Toggling passes.** `--passes=LIST` works with every mode. Examples:
`--passes=none` gives the unoptimized program, and `--passes=fold,dce`
runs only those two passes. `--opt-report` prints `off` for a pass that
did not run. The examples in §3–§9 run one pass alone, so that each
listing shows only what that technique does.

## 2. Basic blocks and the control-flow graph  (BRIEF: basic blocks, CFG)

`cfg_build` (in `src/cfg.c`) uses the **leader algorithm** (Aho et al. §8.4):

1. The first instruction is a leader.
2. A label that some jump targets is a leader.
3. The instruction after a jump, a conditional jump or a `return` is a leader.

A basic block runs from one leader up to the next leader, not including
it. Edges go from a block to the target of its final jump, and to the next
block when control can fall through. A block ending in `return` has an
edge to `exit`. Blocks that cannot be reached from the entry block are
marked, and dead-code elimination deletes them (§8).

`tests/valid/opt_licm.trq`:

```
# Phase 6: loop optimization: loop-invariant code motion. The loop is found
# from its back edge (dominators); limit * limit and scale + 1 do not change
# inside the loop, so they are computed once, in a preheader before it.
engine neutral ignite() {
    rpm limit;
    rpm scale;
    refuel(limit);
    refuel(scale);
    rpm total = 0;
    laps (rpm i = 0; i < limit; i += 1) {
        total += limit * limit + i * (scale + 1);
    }
    honk(total);
}
```

`trqc tests/valid/opt_licm.trq --cfg`, function `ignite$`:

```
function ignite$: 4 basic blocks
  B1  (instructions 1-6)  entry
       1  limit = 0
       2  scale = 0
       3  limit = read rpm
       4  scale = read rpm
       5  total = 0
       6  i = 0
    predecessors: -
    successors:   B2
  B2  (instructions 7-8)
       7  L1:
       8  if i >= limit goto L3
    predecessors: B1, B3
    successors:   B4, B3
  B3  (instructions 9-16)
       9  t1 = limit * limit
      10  t2 = scale + 1
      11  t3 = i * t2
      12  t4 = t1 + t3
      13  total = total + t4
      14  L2:
      15  i = i + 1
      16  goto L1
    predecessors: B2
    successors:   B2
  B4  (instructions 17-20)
      17  L3:
      18  print total
      19  println
      20  return
    predecessors: B2
    successors:   - exit
  Mermaid:
    flowchart TD
    B1 --> B2
    B2 -->|jump| B4
    B2 -->|fall| B3
    B3 --> B2
    B4 --> exit
```

Labels that no jump targets do not start a block. `L2:` above is the
`bypass` target of the loop, and this loop has no `bypass`. Edge `B3 -> B2`
is the loop's back edge: B2 dominates B3, because every path from the
entry to B3 passes through B2. §9 uses this.

## 3. DAG-based optimization  (BRIEF: DAG-based optimization)

`--dag` prints the Phase 4 DAGs of the source expressions, and then one
DAG per basic block of the TAC (`dag_print_blocks`, Aho et al. §8.5).
In a block DAG:

- leaves are the initial values of names (`x0` = the value of `x` at block
  entry) and constants. A global read again after a call gets a new leaf
  (`g1`), because the callee may have changed it;
- an inner node is an operation;
- each node lists the names that hold its value at the end of the block (`<-`).

When a second instruction computes an operation that already has a node
with the same operands, no new node is made. That reuse is a common
subexpression.

`tests/valid/opt_cse.trq`:

```
# Phase 6: common-subexpression elimination with the basic block's DAG
# (value numbering): (x + y) is computed once and reused; after x changes,
# x + y is a new value and is computed again.
engine neutral ignite() {
    rpm x;
    rpm y;
    refuel(x);
    refuel(y);
    rpm first = (x + y) * (x + y);
    rpm second = (x + y) - 1;
    x = x + 1;
    rpm third = x + y;
    honk(first, " ", second, " ", third);
}
```

`trqc tests/valid/opt_cse.trq --dag` (excerpt):

```
function ignite$
  B1 (TAC 1-18)
    n1   0
    n2   read rpm
    n3   read rpm                 <- y
    n4   + n2 n3                  <- t1, t2, t3
    n5   * n4 n4                  <- first
    n6   1
    n7   - n4 n6                  <- second
    n8   + n2 n6                  <- x
    n9   + n8 n3                  <- third
    n10  " "
    effects, in order:
      n2 = read
      n3 = read
      print n5
      print n10
      print n7
      print n10
      print n9
      println
      return
    18 instructions -> 5 operator nodes (2 common subexpressions reused)
```

Three TAC instructions compute `x + y`, but they share one node, `n4`
(`<- t1, t2, t3`). After `x = x + 1`, the name `x` is attached to the new
node `n8`. So `x + y` on the next line is a different node, `n9`, and is
not reused. The `cse` pass (§7) uses exactly this construction to rewrite
the TAC.

## 4. Constant folding  (BRIEF: constant folding)

`pass_fold` evaluates every operation whose operands are all constants.
It uses `fold_rpm` and `evaluate`, which follow the run-time rules of
LANGUAGE_SPEC §4.3: 32-bit wrap-around for `rpm`, and division that
truncates toward zero. It also applies algebraic identities (`simplify`):

- `x+0`, `x-0`, `x*1` and `x/1` become `x`;
- for `rpm` only, `x*0` becomes `0`;
- `s + ""` becomes `s`.

`x + 0.0` is not simplified, because when `x` is `-0.0` the sum is not `x`.
A conditional jump on constants becomes a `goto`, or disappears.

`tests/valid/opt_fold.trq`:

```
# Phase 6: constant folding (and algebraic identities). Operations on
# constants are computed at compile time with the run-time rules (wrap-
# around, truncating division); x + 0, x * 1 become copies. A division by
# zero is never folded (it must fail at run time).
engine neutral ignite() {
    rpm seconds = 60 * 60 * 24;
    rpm wrapped = 2147483647 + 1;
    fuel ratio = 7.0 / 2.0;
    rpm n = 5;
    refuel(n);
    rpm same = n + 0;
    rpm again = n * 1;
    honk(seconds, " ", wrapped, " ", ratio, " ", same, " ", again);
}
```

`trqc tests/valid/opt_fold.trq --opt-report --passes=fold` (excerpt):

```
function ignite$: 19 -> 19 instructions
  original TAC                                   | optimized TAC
     1  t1 = 60 * 60                             |    1  t1 = 3600
     2  seconds = t1 * 24                        |    2  seconds = t1 * 24
     3  wrapped = 2147483647 + 1                 |    3  wrapped = -2147483648
     4  ratio = 7.0 / 2.0                        |    4  ratio = 3.5
     5  n = 5                                    |    5  n = 5
     6  n = read rpm                             |    6  n = read rpm
     7  same = n + 0                             |    7  same = n
     8  again = n * 1                            |    8  again = n
     9  print seconds                            |    9  print seconds
    10  print " "                                |   10  print " "
    11  print wrapped                            |   11  print wrapped
    12  print " "                                |   12  print " "
    13  print ratio                              |   13  print ratio
    14  print " "                                |   14  print " "
    15  print same                               |   15  print same
    16  print " "                                |   16  print " "
    17  print again                              |   17  print again
    18  println                                  |   18  println
    19  return                                   |   19  return
  changes:
    [fold] line 6: t1 = 60 * 60  =>  t1 = 3600
    [fold] line 7: wrapped = 2147483647 + 1  =>  wrapped = -2147483648
    [fold] line 8: ratio = 7.0 / 2.0  =>  ratio = 3.5
    [fold] line 11: same = n + 0  =>  same = n (algebraic identity)
    [fold] line 12: again = n * 1  =>  again = n (algebraic identity)
```

`2147483647 + 1` folds to `-2147483648`, the same wrap-around the VM
produces at run time. The two identities turn arithmetic into copies,
which copy propagation and dead-code elimination then remove (§12).

## 5. Constant propagation  (BRIEF: constant propagation, global optimization)

`pass_constprop` is a **global** pass. It works on the whole function,
across basic blocks, using **reaching definitions** (Aho et al. §9.2.4):

- every assignment to a scalar location is a definition `d`;
- each location also has an "unknown value at entry" definition;
- for each block: `gen[B]` = the definitions in B that reach its end;
  `kill[B]` = the other definitions of the locations that B assigns;
- solve iteratively until nothing changes:
  `in[B] = ∪ out[P]` over the predecessors P of B, and
  `out[B] = gen[B] ∪ (in[B] − kill[B])`;
- an operand `x` becomes the constant `c` when every definition of `x`
  that reaches the use is `x = c`, with the same `c`.

A call counts as a new, unknown definition of every global, because the
callee may change it.

`tests/valid/opt_constprop.trq`:

```
# Phase 6: constant propagation over the whole function (reaching
# definitions across basic blocks). rate is the same constant on every path
# into the join, so its uses become constants; level is not (it differs
# between the two branches), so its use stays.
engine neutral ignite() {
    rpm rate = 3;
    rpm level = 0;
    rpm choice;
    refuel(choice);
    steer (choice > 0) {
        level = 10;
    } detour {
        level = 20;
    }
    honk(rate * 2, " ", level + rate);
}
```

`trqc tests/valid/opt_constprop.trq --opt-report --passes=constprop` (excerpt):

```
function ignite$: 17 -> 17 instructions
  original TAC                                   | optimized TAC
     1  rate = 3                                 |    1  rate = 3
     2  level = 0                                |    2  level = 0
     3  choice = 0                               |    3  choice = 0
     4  choice = read rpm                        |    4  choice = read rpm
     5  if choice <= 0 goto L2                   |    5  if choice <= 0 goto L2
     6  level = 10                               |    6  level = 10
     7  goto L1                                  |    7  goto L1
     8  L2:                                      |    8  L2:
     9  level = 20                               |    9  level = 20
    10  L1:                                      |   10  L1:
    11  t1 = rate * 2                            |   11  t1 = 3 * 2
    12  t2 = level + rate                        |   12  t2 = level + 3
    13  print t1                                 |   13  print t1
    14  print " "                                |   14  print " "
    15  print t2                                 |   15  print t2
    16  println                                  |   16  println
    17  return                                   |   17  return
  changes:
    [constprop] line 15: rate is always 3 here  =>  t1 = 3 * 2
    [constprop] line 15: rate is always 3 here  =>  t2 = level + 3
```

`rate` is defined once, before the branch, and that definition reaches the
join point L1 along both paths, so its uses become `3`. `level` has two
different reaching definitions at L1 (10 and 20), so `level + rate` keeps
`level`. This is a global optimization: a local, one-block analysis could
not see across the branch.

## 6. Copy propagation  (BRIEF: copy propagation)

`pass_copyprop` works inside each basic block (local). After a copy
`b = a`, later uses of `b` in the block read `a`, until `a` or `b` is
assigned again. Then the copy is forgotten (`kill_copies`). A call forgets
every copy that involves a global. The copy itself is left in place;
dead-code elimination removes it if `b` is no longer used.

`tests/valid/opt_copyprop.trq`:

```
# Phase 6: copy propagation. After "b = a", uses of b read a directly, so
# the copy becomes dead and is removed. The copy stops being used once a
# changes.
engine neutral ignite() {
    rpm a;
    refuel(a);
    rpm b = a;
    rpm c = b + 1;
    rpm d = b * c;
    a = 100;
    honk(c, " ", d, " ", b, " ", a);
}
```

`trqc tests/valid/opt_copyprop.trq --opt-report --passes=copyprop` (excerpt):

```
function ignite$: 15 -> 15 instructions
  original TAC                                   | optimized TAC
     1  a = 0                                    |    1  a = 0
     2  a = read rpm                             |    2  a = read rpm
     3  b = a                                    |    3  b = a
     4  c = b + 1                                |    4  c = a + 1
     5  d = b * c                                |    5  d = a * c
     6  a = 100                                  |    6  a = 100
     7  print c                                  |    7  print c
     8  print " "                                |    8  print " "
     9  print d                                  |    9  print d
    10  print " "                                |   10  print " "
    11  print b                                  |   11  print b
    12  print " "                                |   12  print " "
    13  print a                                  |   13  print a
    14  println                                  |   14  println
    15  return                                   |   15  return
  changes:
    [copyprop] line 8: b holds a copy of a  =>  c = a + 1
    [copyprop] line 9: b holds a copy of a  =>  d = a * c
```

`c = b + 1` and `d = b * c` now read `a`. `print b` (instruction 11)
stays, because `a` was changed at instruction 6. After that point `b` is
no longer a copy of `a`.

## 7. Common-subexpression elimination  (BRIEF: CSE)

`pass_cse` builds the DAG of §3 for each basic block (value numbering).
Each operation is looked up by its operator and the value numbers of its
operands. For a commutative operation, the operands are first put in a
fixed order (`operand_rank`), so `a + b` and `b + a` are one node. When the
node already exists and a name still holds its value, the instruction
becomes a copy of that name. A call, or an assignment to an operand, ends
the old value.

`trqc tests/valid/opt_cse.trq --opt-report --passes=cse` (excerpt):

```
function ignite$: 18 -> 18 instructions
  original TAC                                   | optimized TAC
     1  x = 0                                    |    1  x = 0
     2  y = 0                                    |    2  y = 0
     3  x = read rpm                             |    3  x = read rpm
     4  y = read rpm                             |    4  y = read rpm
     5  t1 = x + y                               |    5  t1 = x + y
     6  t2 = x + y                               |    6  t2 = t1
     7  first = t1 * t2                          |    7  first = t1 * t2
     8  t3 = x + y                               |    8  t3 = t1
     9  second = t3 - 1                          |    9  second = t3 - 1
    10  x = x + 1                                |   10  x = x + 1
    11  third = x + y                            |   11  third = x + y
    12  print first                              |   12  print first
    13  print " "                                |   13  print " "
    14  print second                             |   14  print second
    15  print " "                                |   15  print " "
    16  print third                              |   16  print third
    17  println                                  |   17  println
    18  return                                   |   18  return
  changes:
    [cse] line 9: t2 = x + y  =>  t2 = t1 (same DAG node: value already computed)
    [cse] line 10: t3 = x + y  =>  t3 = t1 (same DAG node: value already computed)
```

`t2 = x + y` and `t3 = x + y` become copies of `t1`. Copy propagation and
dead-code elimination then remove the copies (§12). `third = x + y` is not
changed, because `x` changed at instruction 10.

## 8. Dead-code elimination  (BRIEF: dead-code elimination, global optimization)

`pass_dce` removes two kinds of dead code:

1. **Unreachable code** (`remove_unreachable`): blocks that no path from
   the entry reaches. Examples are code after `exhaust`, and code behind a
   condition that folding made always false.
2. **Dead assignments**: an assignment whose value is never used. Liveness
   is a **global**, backward data-flow analysis (Aho et al. §9.2.5):
   - `use[B]` = the locations read in B before any assignment in B;
   - `def[B]` = the locations assigned in B;
   - `out[B] = ∪ in[S]` over the successors S of B;
   - `in[B] = use[B] ∪ (out[B] − def[B])`.

   Then each block is scanned backwards. An assignment to a location that
   is not live after it is removed, provided it is removable
   (`is_removable`: no runtime error possible, not a global store, not a
   call).

`tests/valid/opt_dce.trq`:

```
# Phase 6: dead-code elimination: values never used afterwards (liveness)
# and code that can never run (after exhaust, or behind a condition that is
# always off) are removed. A division that may fail is kept.
engine rpm pick(rpm value) {
    rpm unused = value * 7;
    steer (off) {
        honk("never");
    }
    exhaust value + 1;
    honk("after exhaust");
}

engine neutral ignite() {
    rpm wasted = 41;
    wasted = 42;
    honk(pick(1));
}
```

`trqc tests/valid/opt_dce.trq --opt-report --passes=dce` (excerpt):

```
function pick$r: 9 -> 4 instructions
  original TAC                                   | optimized TAC
     1  unused = value * 7                       |    1  goto L1
     2  goto L1                                  |    2  L1:
     3  print "never"                            |    3  t1 = value + 1
     4  println                                  |    4  return t1
     5  L1:
     6  t1 = value + 1
     7  return t1
     8  print "after exhaust"
     9  println
  changes:
    [dce] line 7: unreachable block (instructions 3-4) removed: 2 instructions
    [dce] line 10: unreachable block (instructions 8-9) removed: 2 instructions
    [dce] line 5: unused = value * 7  =>  removed (unused is never used afterwards)

function ignite$: 7 -> 5 instructions
  original TAC                                   | optimized TAC
     1  wasted = 41                              |    1  param 1
     2  wasted = 42                              |    2  t1 = call pick$r, 1
     3  param 1                                  |    3  print t1
     4  t1 = call pick$r, 1                      |    4  println
     5  print t1                                 |    5  return
     6  println
     7  return
  changes:
    [dce] line 15: wasted = 42  =>  removed (wasted is never used afterwards)
    [dce] line 14: wasted = 41  =>  removed (wasted is never used afterwards)
```

In `pick`, `unused = value * 7` is never read, and the `steer (off)` body and
the code after `exhaust` can never run. In `ignite`, both assignments to
`wasted` are dead. The report counts 7 instructions removed in total.

## 9. Loop optimization  (BRIEF: loop optimization)

`pass_licm` performs **loop-invariant code motion** (Aho et al. §9.6):

1. **Dominators.** Solve iteratively: `dom(entry) = {entry}`, and
   `dom(B) = {B} ∪ ⋂ dom(P)` over the predecessors P of B.
2. **Back edges.** An edge `B -> H` is a back edge when H dominates B.
   The **natural loop** of the edge is H plus every block that can reach B
   without passing through H.
3. **Invariant instructions.** An instruction is loop-invariant when all
   of these hold:
   - it is a pure operation that cannot fail (`is_safe_to_hoist`: no
     division, no conversion that can trap, no array access, no call, no
     read, and not a plain copy);
   - its result is a temporary with exactly one definition in the whole
     function, so no other path can see a different value;
   - each operand is one of: a constant; a variable that is not assigned
     anywhere in the loop (and is not a global when the loop contains a
     call); or a temporary whose only definition is itself invariant.

   The marking is repeated until no new instruction is marked.
4. **Moving.** The instruction moves to a new **preheader** block (a fresh
   label just before the loop header). All entries into the loop from
   outside jump through the preheader.

`trqc tests/valid/opt_licm.trq --opt-report --passes=licm` (excerpt):

```
function ignite$: 20 -> 21 instructions
  original TAC                                   | optimized TAC
     1  limit = 0                                |    1  limit = 0
     2  scale = 0                                |    2  scale = 0
     3  limit = read rpm                         |    3  limit = read rpm
     4  scale = read rpm                         |    4  scale = read rpm
     5  total = 0                                |    5  total = 0
     6  i = 0                                    |    6  i = 0
     7  L1:                                      |    7  L4:
     8  if i >= limit goto L3                    |    8  t1 = limit * limit
     9  t1 = limit * limit                       |    9  t2 = scale + 1
    10  t2 = scale + 1                           |   10  L1:
    11  t3 = i * t2                              |   11  if i >= limit goto L3
    12  t4 = t1 + t3                             |   12  t3 = i * t2
    13  total = total + t4                       |   13  t4 = t1 + t3
    14  L2:                                      |   14  total = total + t4
    15  i = i + 1                                |   15  L2:
    16  goto L1                                  |   16  i = i + 1
    17  L3:                                      |   17  goto L1
    18  print total                              |   18  L3:
    19  println                                  |   19  print total
    20  return                                   |   20  println
                                                 |   21  return
  changes:
    [licm] line 11: t1 = limit * limit  =>  moved out of the loop at L1: into preheader L4
    [licm] line 11: t2 = scale + 1  =>  moved out of the loop at L1: into preheader L4
```

`limit * limit` and `scale + 1` are now computed once, in preheader `L4`,
instead of once per iteration. The static count went up by one, because
the new label is an instruction. But for `n` iterations the work drops by
`2(n − 1)` instructions. Rule 3 is what keeps case 4 of
`tests/valid/vm_optimizer_traps.trq` correct: `100 / zero` is inside a
loop that runs zero times, and it is never hoisted.

**Strength reduction of induction variables** is not done on the TAC.
The only strength reduction is the machine-dependent rewrite of `x * 2`
into an `ADD` (§11).

## 10. Global optimization  (BRIEF: global optimization)

A global optimization uses information from the whole control-flow graph,
not from one block. Three of our passes are global:

| Pass | Global information | Example |
|---|---|---|
| `constprop` | reaching definitions across all blocks | §5: `rate` is propagated across an if-else join |
| `dce` | liveness across all blocks; reachability from the entry | §8: `wasted = 41` is dead even though a whole function call follows it |
| `licm` | dominators and natural loops over the CFG | §9 |

Both data-flow analyses use bit sets, one bit per definition or location,
and iterate until no set changes. If a function is so large that the
tables would need more than 16,000,000 bits, the pass is skipped for that
function, so the compiler cannot run out of memory.

## 11. Machine-dependent optimization  (BRIEF: machine-dependent optimization)

Machine-dependent optimization runs in Phase 7, on the generated VM code,
because it depends on the target's instructions and costs. `peephole` in
`src/codegen.c` (Aho et al. §8.7) slides over the code of each function and
applies these rules until none applies:

| Rule | Before | After | Why it is cheaper |
|---|---|---|---|
| strength reduction | `MULI Rd, Ra, #2` | `ADD Rd, Ra, Ra` | cost 3 → 1 |
| algebraic identity | `MULI Rd, Ra, #1`, `ADDI Rd, Ra, #0`, `SUBI Rd, Ra, #0` | `MOV Rd, Ra` | cost 3 or 2 → 1 |
| useless move | `MOV Ra, Ra` | (removed) | |
| load after store | `ST [fp+n], Ra` then `LD Rb, [fp+n]` | `MOV Rb, Ra` (removed when `Rb` is `Ra`) | memory access saved |
| jump to jump | `JMP L1` … `L1: JMP L2` | `JMP L2` | one jump fewer at run time |
| jump to next | `JMP L` where `L` is the next instruction | (removed) | |
| unreachable code | instructions after `JMP`/`RET` with no label | (removed) | |

The `--asm` listing of every function ends with its peephole log and its
cost before and after. The TAC passes are switched off here so that
`x * 1` reaches the code generator:

`tests/valid/opt_peephole.trq`:

```
# Phase 6/7: machine-dependent optimization (peephole on the VM code, see
# --asm): x * 2 becomes ADD (strength reduction). With --passes=none,
# x * 1 becomes a MOV too (otherwise TAC folding already removed it).
rpm doubled = 0;

engine neutral ignite() {
    rpm x;
    refuel(x);
    doubled = x * 2;
    rpm same = x * 1;
    honk(doubled + same);
}
```

`trqc tests/valid/opt_peephole.trq --asm --passes=none` (excerpt):

```
function ignite$  (0 params, 3 frame slots: 2 for variables + 1 temporary homes)
  addr  instruction                 cost  from TAC
     0  LDC     R0, 0                  2  1: x = 0
     1  READ    R1, rpm                2  2: x = read rpm
     2  ADD     R2, R1, R1             1  3: doubled = x * 2
     3  MOV     R3, R1                 1  4: same = x * 1
     4  ADD     R4, R2, R3             1  5: t1 = doubled + same
     5  PRINT   R4                     1  6: print t1
     6  PRINTLN                        1  7: println
     7  STG     [g+0], R2              2  8: return
     8  RET                            1  
  register allocation (value -> registers it was given):
    x -> R0, R1
    doubled -> R2
    same -> R3
    t1 -> R4
  loads 1, stores 1, spills 0
  spills: none
  DAG-based ordering (Sethi-Ullman): 0 expression trees, 0 reordered
  peephole (machine-dependent optimization):
    strength reduction: MULI    R2, R1, #2  ->  ADD     R2, R1, R1
    algebraic identity: MULI    R3, R1, #1  ->  MOV     R3, R1
  cost: 16 before peephole, 12 after (9 -> 9 instructions)
```

The getReg register descriptors (Phase 7) already avoid most redundant
loads. So the "load after store" and "useless move" rules are a safety net,
and they do not fire in the current test programs. With `--passes=none`,
the jump and unreachable-code rules fire in `examples/05_logical.trq`
(unreachable code, jump to next) and `examples/06_conditionals.trq` (jump
to jump).

## 12. Original vs optimized: the whole report  (BRIEF: comparison, improvement per technique)

With all passes on, the passes feed each other. This is the full report
for the folding example of §4:

`trqc tests/valid/opt_fold.trq --opt-report`:

```
Optimization report
passes: fold constprop copyprop cse dce licm jumps
("line N" in a change is the source line of the instruction)

function $start: 2 -> 2 instructions
  original TAC                                   | optimized TAC
     1  call ignite$, 0                          |    1  call ignite$, 0
     2  return                                   |    2  return
  changes:
    (none)

function ignite$: 19 -> 12 instructions
  original TAC                                   | optimized TAC
     1  t1 = 60 * 60                             |    1  n = read rpm
     2  seconds = t1 * 24                        |    2  print 86400
     3  wrapped = 2147483647 + 1                 |    3  print " "
     4  ratio = 7.0 / 2.0                        |    4  print -2147483648
     5  n = 5                                    |    5  print " "
     6  n = read rpm                             |    6  print 3.5
     7  same = n + 0                             |    7  print " "
     8  again = n * 1                            |    8  print n
     9  print seconds                            |    9  print " "
    10  print " "                                |   10  print n
    11  print wrapped                            |   11  println
    12  print " "                                |   12  return
    13  print ratio
    14  print " "
    15  print same
    16  print " "
    17  print again
    18  println
    19  return
  changes:
    [fold] line 6: t1 = 60 * 60  =>  t1 = 3600
    [fold] line 7: wrapped = 2147483647 + 1  =>  wrapped = -2147483648
    [fold] line 8: ratio = 7.0 / 2.0  =>  ratio = 3.5
    [fold] line 11: same = n + 0  =>  same = n (algebraic identity)
    [fold] line 12: again = n * 1  =>  again = n (algebraic identity)
    [constprop] line 6: t1 is always 3600 here  =>  seconds = 3600 * 24
    [constprop] line 13: wrapped is always -2147483648 here  =>  print -2147483648
    [constprop] line 13: ratio is always 3.5 here  =>  print 3.5
    [copyprop] line 13: same holds a copy of n  =>  print n
    [copyprop] line 13: again holds a copy of n  =>  print n
    [dce] line 12: again = n  =>  removed (again is never used afterwards)
    [dce] line 11: same = n  =>  removed (same is never used afterwards)
    [dce] line 9: n = 5  =>  removed (n is never used afterwards)
    [dce] line 8: ratio = 3.5  =>  removed (ratio is never used afterwards)
    [dce] line 7: wrapped = -2147483648  =>  removed (wrapped is never used afterwards)
    [dce] line 6: t1 = 3600  =>  removed (t1 is never used afterwards)
    [fold] line 6: seconds = 3600 * 24  =>  seconds = 86400
    [constprop] line 13: seconds is always 86400 here  =>  print 86400
    [dce] line 6: seconds = 86400  =>  removed (seconds is never used afterwards)

Summary per technique
  technique                       changes   instructions removed
  constant folding                      6                      0
  constant propagation                  4                      0
  copy propagation                      2                      0
  common subexpressions (DAG)           0                      0
  dead-code elimination                 7                      7
  loop-invariant code motion            0                      0
  jump optimization                     0                      0
  total                                19                      7
instructions: 21 -> 14 (33% fewer)
```

**How each technique improved this function:**

- *Folding* computed `3600`, `-2147483648` and `3.5` at compile time, and
  turned `n + 0` and `n * 1` into copies.
- *Constant propagation* put those constants directly into `print`.
- *Copy propagation* replaced `same` and `again` with `n`.
- After these, no one reads `t1`, `seconds`, `wrapped`, `ratio`, `same`
  or `again`, so *dead-code elimination* removed their assignments, and
  also the dead initial `n = 5`.
- In the next round, folding computed `seconds = 3600 * 24 = 86400`, which
  was then propagated, and its assignment was removed.

Result: 19 → 12 instructions in `ignite$`, with the same output.

**All example programs.** The table gives TAC instruction counts, with
all passes, from the last line of `--opt-report`. It also gives the
*static* VM cost of the whole program from `--asm`: the sum of the costs
of all instructions (§2 of `phase7_target.md`), after peephole, without
and with the TAC passes.

| Example | TAC instructions (all passes) | VM cost, `--passes=none` | VM cost, all passes |
|---|---|---|---|
| `01_data_types.trq` | 23 → 18 (21% fewer) | 39 | 39 |
| `02_variables.trq` | 43 → 31 (27% fewer) | 79 | 76 |
| `03_arithmetic.trq` | 72 → 47 (34% fewer) | 141 | 104 |
| `04_relational.trq` | 43 → 30 (30% fewer) | 77 | 53 |
| `05_logical.trq` | 82 → 37 (54% fewer) | 159 | 75 |
| `06_conditionals.trq` | 61 → 37 (39% fewer) | 123 | 73 |
| `07_gearbox.trq` | 71 → 66 (7% fewer) | 170 | 171 |
| `08_loops.trq` | 59 → 49 (16% fewer) | 132 | 128 |
| `09_functions.trq` | 58 → 56 (3% fewer) | 145 | 145 |
| `10_arrays.trq` | 71 → 68 (4% fewer) | 203 | 203 |
| `11_input_output.trq` | 40 → 35 (12% fewer) | 80 | 70 |
| `sample1_hello_io.trq` | 10 → 9 (10% fewer) | 17 | 15 |
| `sample2_loops_arrays.trq` | 40 → 35 (12% fewer) | 116 | 114 |
| `sample3_functions_switch.trq` | 55 → 36 (34% fewer) | 133 | 85 |

Programs that work mostly through input, arrays or calls (`09`, `10`)
gain little, because those operations cannot be folded or removed. In
`07_gearbox.trq` the static cost goes up by 1 even though the TAC
shrinks. The cause is a register effect. Unoptimized, `tanks[0] = -1` is
`LDC R1, 1; NEG R2, R1`, and R1 (holding 1) is then reused as the index
of `tanks[1]`. Folding makes it a single `LDC R3, -1`, so the index `1` must
be loaded separately (`LDC R4, 1`). Counted together, 2+1 for
`LDC`+`NEG` becomes 2+2 for two `LDC`s. Most of the TAC saving in that
program is in `rank$c`, where peephole had already removed the same
jumps without the TAC passes. Static cost is a measure of code size. The
LICM example (§9) shows that executed work can go down while static size
goes up.

## 13. Correctness: optimized and unoptimized programs must agree

The brief makes this test mandatory. `tests/run_tests.sh` checks it in
two ways:

1. Every test with a `default` or `run` golden is run again with
   `--run --passes=none` and with each pass alone (`--passes=fold`,
   `--passes=constprop`, … `--passes=jumps`). Each of these 8 runs must
   give the same output and the same exit code as the golden (which is the
   output with all passes). This covers all 14 examples, all `vm_*`, `opt_*` and `tac_*`
   programs, and every runtime-error test.
2. `tests/valid/vm_optimizer_traps.trq` contains nine programs that a wrong
   optimization would break: a global changed by a call inside a loop, a
   common subexpression across a call, an array changed through a
   parameter, a division in a loop that never runs, propagation through a
   loop, a copy whose source changes, a value used after a join, safe
   hoisting, and a do-while loop. Each line's expected value is in a
   comment.

`trqc tests/valid/vm_optimizer_traps.trq --run`:

```
6 3
6 8
2 102
7
81 4
5 9
61 60
95
1
```

`trqc tests/valid/vm_optimizer_traps.trq --run --passes=none`:

```
6 3
6 8
2 102
7
81 4
5 9
61 60
95
1
```

The two gate reviewers also generated about 1000 random programs and ran
each one with several pass settings. Every run agreed with the
unoptimized run.

## 14. Limitations

- Copy propagation and CSE are local (one basic block). Constant
  propagation, dead-code elimination and LICM are global.
- Array elements are not tracked, so `a[0] + 1` is never treated as a
  common subexpression.
- No strength reduction of induction variables on the TAC (§9), and no
  loop unrolling.
- `--opt-report` counts static instructions. The cost of the code actually
  executed is not measured.
