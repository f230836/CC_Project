# PROGRESS.md

## Phase status
| Phase | Status | Gate |
|---|---|---|
| 1 — Spec + grammar | **DONE** — gate PASS; spec approved and frozen 2026-12-05 | see "Gate reports" |
| 2 — Lexer | **DONE** — gate PASS 2026-12-05 | see "Gate reports" |
| 3 — Parser + grammar_lab | **DONE** — gate PASS 2026-12-06 | see "Gate reports" |
| 4 — AST, SDT, semantics | **DONE** — gate PASS 2026-12-06 | see "Gate reports" |
| 5 — TAC | **DONE** — gate PASS 2026-12-06 | see "Gate reports" |
| 6 — Optimization | **DONE** — gate PASS 2026-12-06 | see "Gate reports" |
| 7 — Target code + VM | **DONE** — gate PASS 2026-12-06 (built before the Phase 6 gate, see decisions) | see "Gate reports" |

## Decisions log
| Date | Decision | Source |
|---|---|---|
| 2026-12-04 | C11, hand-written lexer + recursive-descent parser; GCC (MSYS2 UCRT64) + Make on Windows | interview A2, A3 |
| 2026-12-04 | Installed MSYS2 (`winget MSYS2.MSYS2`), then `pacman -S mingw-w64-ucrt-x86_64-gcc make`: gcc 16.2.0, GNU Make 4.4.1. Added `C:\msys64\ucrt64\bin;C:\msys64\usr\bin` to the user PATH | team asked "install everything required" |
| 2026-12-04 | No git; no deadlines; no owner split (the whole team owns every phase) | interview A1, A5, A6 |
| 2026-12-04 | Language = TORQUE (`trqc`, `.trq`), design from `TORQUE_LANGUAGE.md` | interview A4, B–E |
| 2026-12-04 | All Section F recommended options; §12 defaults confirmed; gaps G1–G15 resolved as recommended | interview Round 3 |
| 2026-12-04 | Gate mode: run every gate fully, record the report here, and continue automatically when it passes. Stop only on a failure after 3 attempts or a needed spec change. The spec itself still needs an explicit "approved" | interview Round 3 |
| 2026-12-05 | `honk` evaluates **all** arguments before printing any (so output from a function called inside `honk` comes first) | found while writing `examples/05_logical.trq`; LANGUAGE_SPEC §7.9 |
| 2026-12-05 | Test runner compares output in plain bash (no `diff`), because MSYS2 base has no diffutils and the project forbids extra tools | Phase 1 skeleton |
| 2026-12-05 | Exit codes: 0 ok, 1 compile errors, 2 usage/file error, 3 runtime error | LANGUAGE_SPEC §10 |
| 2026-12-05 | Spec refinements R1–R9 from the Phase 1 gate review (global visibility, declaration re-execution, per-clause gearbox scope, float range + inf/nan text, `refuel` token boundaries, malformed `9mm`, evaluation order, misc) | REQUIREMENTS_INTERVIEW.md "Phase 1 gate review" |
| 2026-12-05 | Every diagnostic will call `fflush(stdout)` before writing to stderr, so golden files show output in true order | reviewer MINOR 15 |
| 2026-12-05 | Test runner: invalid programs must exit with exactly 1 (or the code in `<name>.exit`); every `trqc` run is limited by `timeout 10` | reviewer MINOR 13, 14 |
| 2026-12-05 | Example function `check` renamed `inspect`, so nothing resembles the brief's `CHECK` keyword | reviewer MINOR 17 |
| 2026-12-05 | Spec approved by the team and FROZEN | team: "approved and start phase 2" |
| 2026-12-05 | Lexer design: a `Token` is pulled on demand (`lexer_next`); 4096-byte buffer halves + `'\0'` sentinels; the lexeme is copied into a `StrBuf` (it can exceed a half); literal values computed in the lexer; erroneous literals still yield a token (value 0) for recovery | Phase 2 |
| 2026-12-05 | Error cap: a phase stops after 100 errors (`DIAG_MAX_ERRORS`) | Phase 2, robustness against binary input |
| 2026-12-05 | New support modules `util.{c,h}` (checked allocation, `StrBuf`) and `token.c` (token names/printing), in addition to the planned `token.h` | Phase 2 |
| 2026-12-05 | Test runner gains a 3rd kind: `tests/examples/<name>.<mode>.out` = end-to-end regression of every example | QUALITY_GATES Level 2.4 |
| 2026-12-05 | Golden lexer outputs cross-checked against a throwaway Python reference scanner written from the spec regexes (all 40 files agree; re-run after the gate fixes on all 43 files, byte-identical), plus hand review | Phase 2 |
| 2026-12-05 | Parser pulls tokens from the lexer on demand: lexing and parsing run in one pass, so LEX and SYN errors are reported together and the summary says "stopped after syntax analysis" | Phase 3 |
| 2026-12-05 | Binary expressions parsed by precedence climbing (a level table), equivalent to the PART C level rules; verified against a table-driven LL(1) recognizer on every test file and on 1500 fuzzed mutants | Phase 3 |
| 2026-12-05 | Syntax-error recovery = panic mode (statement / gearbox-clause / top-level synchronization, with paren, brace and initializer skipping and a progress guard) + phrase-level repair of a missing `;` at end of line / before `}` and a missing `)` before `{` | Phase 3 |
| 2026-12-05 | `PARSER_MAX_NESTING` = 500 (blocks, gearboxes, brace-less `rev` repairs, parentheses, unary chains, else-if chains): deeper input is one SYN error instead of a C stack overflow | Phase 3, robustness |
| 2026-12-05 | `--ast` enabled in Phase 3 (plain tree); Phase 4 adds types and symbol information to the same output | Phase 3 |
| 2026-12-05 | `token_type_text` / `TOKEN_TEXTS[]` added to `token.{c,h}` for "expected X, found Y" messages | Phase 3 |
| 2026-12-05 | `grammar_lab` is a separate executable (`tools/grammar_lab/grammar_lab.exe`, built by `make`) that reuses only `src/util.c`; three small demo grammars (`expr.bnf`, `steer_detour.bnf`, `dangling_else.bnf`) | PHASE_PLAN Phase 3 |
| 2026-12-05 | `docs/grammar.bnf`: comment-only markers `// BEGIN ORIGINAL` / `// END ORIGINAL` around PART A so `grammar_lab --section ORIGINAL` can read it. No production, terminal or keyword changed (the spec stays frozen) | Phase 3 |
| 2026-12-05 | Test runner gains a 4th kind: `tests/grammar_lab/*.args` run against `grammar_lab.exe` (same format as `tests/cli`) | Phase 3 |
| 2026-12-06 | Semantic analysis in two passes: (1a) all function signatures, (1b) all globals, (2) function bodies, so functions can be called before their definition and can be mutually recursive (spec §6.4, §8) | Phase 4 |
| 2026-12-06 | Overloads get mangled names `name$codes` (one letter per parameter: `r f c v i`, upper case = array; e.g. `average$rr`, `first$R`, `ignite$`). Overload resolution by cost: 0 exact, 1 per rpm→fuel widening; unique minimum wins, a tie is "ambiguous" | Phase 4 |
| 2026-12-06 | `--ast`, `--symbols` and `--dag` all run semantic analysis; a SEM error stops them with "stopped after semantic analysis". `--ast` prints the annotated tree (type, folded value, symbol) | Phase 4 |
| 2026-12-06 | `TYPE_ERROR` (`<error>`) for expressions containing an error: accepted silently by all enclosing checks, so one mistake gives one error | Phase 4 |
| 2026-12-06 | Implicit rpm→fuel conversions are made explicit as `NODE_WIDEN` nodes in the AST, so Phase 5 can emit a conversion instruction without re-deriving types | Phase 4 |
| 2026-12-06 | Storage: globals get global slots 0, 1, …; parameters then locals get frame slots 0, 1, … in declaration order, one slot per variable (no sharing between sibling blocks); arrays take one slot (a reference) | Phase 4 |
| 2026-12-06 | Errors are reported in source order inside each pass; signature errors (pass 1a) and global errors (1b) come before body errors | Phase 4 |
| 2026-12-06 | Each binary operator of a chain counts as one nesting level (`PARSER_MAX_NESTING` = 500), bounding the tree depth for every recursive phase; DAG constants are compared by value, and a call stops reuse of DAG nodes that read globals or array elements | Phase 4 gate review (MAJOR 1-3) |
| 2026-12-06 | A wrongly declared `ignite` is reported once and not registered, so a correct `ignite` elsewhere is not also reported as a duplicate | Phase 4 |
| 2026-12-06 | Constant folding in semantic analysis (the `val` attribute) follows the run-time semantics of spec §4.3: 32-bit wrap-around, truncating division, `INT_MIN / -1 = INT_MIN`; division by zero and out-of-range casts are not folded (they are run-time errors) | Phase 4 |
| 2026-12-06 | TAC is stored as quadruples (op, arg1, arg2, result); temporaries numbered per function, labels per program; convoy constants in one string pool; every instruction keeps its source line AND column (added for run-time error positions) | Phase 5 |
| 2026-12-06 | A generated function `$start` initializes the globals in declaration order, then calls `ignite$`; the VM starts there | Phase 5 |
| 2026-12-06 | Conditions are translated as short-circuit jumping code (`gen_cond`, label 0 = fall through); a fuel comparison is never inverted (NaN) | Phase 5 |
| 2026-12-06 | `gearbox` is lowered to a compare chain (not a jump table): labels may be car, negative and sparse; no fall-through | Phase 5 |
| 2026-12-06 | `x = a + b` is emitted as one instruction (the last temporary is retargeted); a global read before a later call in the same expression is copied into a temporary first (left-to-right evaluation with side effects, spec §4.3/§7.9) | Phase 5 |
| 2026-12-06 | Variables of one function that share a name are printed as `name#scope` in TAC listings | Phase 5 |
| 2026-12-06 | Phase 7 (code generator + VM) was built before the Phase 6 gate: the brief's mandatory Phase 6 test "optimized output = unoptimized output" needs a VM to run programs. Both gates were then run on the finished code | gate mode; PHASE_PLAN Phase 6 |
| 2026-12-06 | Optimizer = 7 separate TAC passes (fold, constprop, copyprop, cse, dce, licm, jumps), run in that order and repeated until nothing changes (max 50 rounds). Global: constprop (reaching definitions), dce (liveness), licm (dominators). Local: copyprop, cse (block DAG). Machine-dependent peephole runs on VM code in Phase 7 | Phase 6 |
| 2026-12-06 | `--passes=LIST` (`all`, `none`, or comma list) selects passes for every mode; it is the only option outside the CLI contract besides `--help`, required by "every pass is toggleable" and by the equivalence test | Phase 6, PHASE_PLAN |
| 2026-12-06 | Optimizer safety rules: instructions that can fail at run time are never removed/moved; a call may change every global; global stores are never removed; array elements are not tracked; LICM hoists only single-definition temporaries | Phase 6 |
| 2026-12-06 | Equivalence test: `tests/run_tests.sh` reruns every program/example with a `default`/`run` golden using `--run --passes=none` and requires the same output and exit code | PHASE_PLAN Phase 6 (mandatory) |
| 2026-12-06 | No strength reduction of induction variables on TAC (PHASE_PLAN: "if feasible"); strength reduction exists only as the peephole `MULI #2 -> ADD` | Phase 6, documented in phase6_optimization.md §9, §14 |
| 2026-12-06 | VM: 8 registers R0–R7, tagged values, global slots, one frame per call (params, locals, temporary homes), constant pool, argument stack; max 1000 active TORQUE calls; convoys immutable and freed at exit; arrays owned by the creating frame, passed by reference | Phase 7, phase7_target.md §1–§5 |
| 2026-12-06 | Cost model: 1 per instruction + 1 per extra word; MUL/FMUL 2, MULI 3, DIV/MOD/FDIV 4, ANEW 3 | Phase 7, phase7_target.md §2 |
| 2026-12-06 | Code generation: Sethi-Ullman ordering of pure single-use expression trees per block; pattern-table instruction selection with immediates; getReg with register/address descriptors and next use, spill by farthest next use, constants rematerialized; all registers caller-saved, call result in R0; peephole on VM code | Phase 7 |
| 2026-12-06 | `--trace` (optional in PHASE_PLAN) not implemented; `HALT` is in the ISA but not emitted (a program ends when `$start` returns) | Phase 7 |
| 2026-12-06 | CLI test `tests/cli/not_implemented` now runs `--run --passes=none examples/01_data_types.trq` (every mode is implemented); its name is kept until the team decides whether to rename/delete it (CLAUDE.md: ask before renaming/deleting) | Phase 7 |

| 2026-12-06 | Team request: `tests/cli/not_implemented.*` deleted | team |
| 2026-12-06 | Team request: new option `--all-phases` shows all 7 phases of one program in one run (source; tokens; syntax tree; symbol table + expression DAGs; TAC; CFG + optimization report; VM code + the program's output). The no-flag default is unchanged (full pipeline + run, as in the CLI contract) | team |

## Open issues
| # | Issue | Plan |
|---|---|---|
| 1 | ~~The spec is DRAFT until the team replies "approved"~~ | resolved: approved 2026-12-05 |
| 2 | AddressSanitizer is not available with MinGW GCC | manual allocation/free audit each phase (QUALITY_GATES Level 1) |
| 3 | The `-2147483648` literal can't be written directly (the literal 2147483648 is out of range) | documented limitation (spec §2.6): write `-2147483647 - 1` |
| 4 | ~~`tests/cli/not_implemented.*` has an outdated name~~ | resolved: deleted on the team's request 2026-12-06 |

## Gate reports

### Final review (QUALITY_GATES Level 3) — 2026-12-06
```
FINAL REVIEW — READY TO SUBMIT
Build: 0 warnings (make clean && make, -Werror)   Tests: 755/755
Level 3 checklist: clean build + make test pass; every BRIEF checkbox ticked
  and its demo command verified; all 14 examples give the same output
  optimized and unoptimized (all, none, each pass alone); PROJECT_GUIDE §7
  demo script steps 1-55 run as written; CLAUDE.md rules (CLI flags per
  phase, module/header layout, diagnostics format, no sample-language
  keywords) hold; PROJECT_GUIDE describes only existing code
Reviewer findings (compiler-reviewer): 0 blockers / 0 majors / 12 minors
  fixed: --all-phases escapes non-printable source bytes; Phase 6 of
    --all-phases also prints the block DAGs; usage text names --all-phases
    under --passes; "passes: none" in --opt-report; new --all-phases goldens
    for a LEX and a SEM error; guide wording (three exceptions, tense,
    sample length), BRIEF syn_* count, phase3_parser.md path and AST note;
    comments on 9 helper functions; SETUP.md TMP note
  not changed: compile time of a 9000-statement program (~12 s with all
    passes; correct output; no test near the limit)
The reviewer's 700-program random differential test (all vs none vs a
  Python model): 0 mismatches; -O2 and -g builds identical on 536 runs.
```

### Phase 7 — 2026-12-06
```
PHASE 7 GATE — PASS
Build: 0 warnings (-std=c11 -Wall -Wextra -Wpedantic -Werror)
Tests: 751/751 (golden checks + 8 equivalence runs per default/run golden)
New tests this phase: vm_arithmetic, vm_registers, vm_optimizer_traps,
  vm_sethi_ullman, vm_adv_max_depth, vm_adv_calls_pressure, vm_adv_arrays,
  vm_adv_convoys; 9 run_* runtime-error tests (exit 3); .asm/.default goldens
  for all 14 examples; CLI default_mode now runs the program
BRIEF items covered (demo commands in PROJECT_BRIEF.md Phase 7):
  target instruction set ..... docs/phase7_target.md §1-§5 (VmOp, vm_cost)
  instruction selection ...... trqc examples/sample3_functions_switch.trq --asm
  instruction cost ........... cost per instruction/function/program in --asm
  register allocation ........ trqc tests/valid/vm_registers.trq --asm --passes=none (3 spills)
  registers for temporaries .. trqc tests/valid/vm_sethi_ullman.trq --asm (allocation table)
  DAG-based code generation .. trqc tests/valid/vm_sethi_ullman.trq --asm (Sethi-Ullman reorder)
  executable target code ..... trqc examples/sample3_functions_switch.trq --run
Adversarial tests: vm_adv_* (exactly 1000 active calls, 12 params + calls
  inside expressions + mixed types across calls, arrays by reference through
  3 calls + arrays redeclared in loops, convoys built in loops / empty / read
  with spaces), run_* (division by zero, bounds, stack overflow, casts, input)
Reviewer findings (compiler-reviewer): 0 blockers / 2 majors fixed / 9 minors:
  MAJOR 1 wrong excerpt in phase7_target §7 -> full mix listing pasted
  MAJOR 2 "temporaries never stored" wrong (stored before calls) -> doc + viva fixed
  MINOR fixed: dead locals stored before RET/calls (live_out per block: 6 -> 3
    spills in mix); spill ranking of RA_NO_USE; read_word comment; cost-model
    citation (§8.2.2); "tag checks types" wording; spill-log formatting;
    convoy O(n^2) memory and refuel -> inf documented as limitations
  MINOR resolved later: tests/cli/not_implemented deleted (team request)
  The reviewer's 700-program differential fuzzer found 0 mismatches; its
  confirmation re-review after the fixes stopped early (account usage limit),
  so the fixes were verified by: full suite, hand-checked programs (locals
  read after calls in return blocks, globals before RET, goto cycles), the
  same fuzzer on 300 new seeds (0 mismatches), leak check 536 runs at baseline.
Known limitations: no --trace (optional); register allocation local to blocks;
  HALT not emitted; run-time convoys freed only at exit; static costs only
Files added/changed: src/vm.{c,h}, src/regalloc.{c,h}, src/codegen.{c,h},
  src/main.c, tests/valid/vm_*, tests/invalid/run_*, tests/expected/*,
  tests/examples/*.asm.out|*.default.out, docs/phase7_target.md,
  PROJECT_GUIDE §4.17-4.19 §5-§9, PROJECT_BRIEF Phase 7
Viva note: (1) getReg's four rules + register/address descriptors and why
  every register is stored before a CALL; (2) Sethi-Ullman labels on the
  vm_sethi_ullman tree; (3) the cost model and the calling convention/frame
  layout ([fp+0..p-1] params, locals, temporary homes).
```

### Phase 6 — 2026-12-06
```
PHASE 6 GATE — PASS
Build: 0 warnings   Tests: 751/751
New tests this phase: opt_fold, opt_constprop, opt_copyprop, opt_cse, opt_dce,
  opt_licm, opt_jumps, opt_peephole, opt_adv_nested_loops,
  opt_adv_constant_control, opt_adv_chains, opt_adv_empty; .cfg/.opt-tac/
  .opt-report goldens for all 14 examples; CLI bad_passes, empty_passes;
  equivalence runs (none + each pass alone) for every default/run golden
BRIEF items covered (demo commands in PROJECT_BRIEF.md Phase 6):
  basic blocks, CFG .......... trqc tests/valid/opt_licm.trq --cfg
  DAG-based optimization ..... trqc tests/valid/opt_cse.trq --dag
  folding/constprop/copyprop/cse/dce/licm/jumps
                               trqc tests/valid/opt_<x>.trq --opt-report --passes=<x>
  global optimization ........ constprop/dce/licm over the CFG (phase6 doc §10)
  machine-dependent .......... trqc tests/valid/opt_peephole.trq --asm --passes=none
  original vs optimized ...... trqc tests/valid/opt_fold.trq --opt-report
Adversarial tests: opt_adv_* (3 nested loops with bypass/brake and a zero-trip
  trapping loop, control flow decided by constants everywhere, long copy
  chains / a-b-c-d / ((((1))))/ call changing a global, empty bodies),
  vm_optimizer_traps (9 known optimizer pitfalls)
Reviewer findings (compiler-reviewer): 0 blockers / 0 majors / 10 minors, all fixed:
  block-DAG version of a global read after a call (g1); buffer clamp in
  block_print; LICM nops invariants before the header; jump threading
  detects goto cycles; empty --passes list rejected; "condition always
  on/off" message; "(N% more)"; comments on every pass; `rpm` renamed;
  peephole jump targets computed on demand; equivalence check per pass
  The reviewer's ~290-program fuzzer x 11 pass settings: 0 mismatches.
Known limitations: copyprop/CSE local; no induction-variable strength
  reduction on TAC; array elements not tracked; static instruction counts
Files added/changed: src/cfg.{c,h}, src/optimizer.{c,h}, src/dag.c
  (dag_print_blocks), src/codegen.c (peephole), src/main.c, tests/run_tests.sh,
  tests/valid/opt_*, tests/cli/bad_passes.*, tests/cli/empty_passes.*,
  docs/phase6_optimization.md, PROJECT_GUIDE §4.13 §4.15-4.16 §6-§9, BRIEF Phase 6
Viva note: (1) the reaching-definitions and liveness equations; (2) why
  100/zero in a zero-trip loop is never hoisted (preheader always runs);
  (3) how --opt-report and the equivalence test prove each technique's effect.
```

### Phase 5 — 2026-12-06
```
PHASE 5 GATE — PASS
Build: 0 warnings (make clean && make, -std=c11 -Wall -Wextra -Wpedantic -Werror)
Tests: 191/191   New tests this phase: 27 (11 tac_* valid programs, 1 tac_on_error
  invalid program, sem_long_expression --tac, 14 examples/*.tac.out; CLI
  not_implemented test now uses --cfg)
BRIEF items covered (demo commands in PROJECT_BRIEF.md Phase 5):
  variable declarations ...... trqc tests/valid/tac_declarations.trq --tac
  arithmetic expressions ..... trqc tests/valid/tac_expressions.trq --tac
  IF-ELSE, nested conditions . trqc tests/valid/tac_conditions.trq --tac (+ tac_nested_control)
  SWITCH-CASE ................ trqc tests/valid/tac_gearbox.trq --tac
  FOR / WHILE / DO-WHILE ..... trqc tests/valid/tac_loops.trq --tac
  functions and calls ........ trqc tests/valid/tac_functions.trq --tac (+ tac_eval_order)
  array operations ........... trqc examples/10_arrays.trq --tac (+ tac_io)
Reviewer findings:
  round 1: FAIL. 0 BLOCKER. 1 MAJOR fixed: fuel constants were printed
           with %g (6 digits), so the listing showed 1.0000001 as 1.0
           (now the shortest round-trip text; regression test
           tac_fuel_constants). 8 MINOR fixed: function ending on a label
           documented, TAC_OP_COUNT + _Static_assert, internal_error instead
           of silent defaults, convoy truncation keeps its closing quote,
           concept comments, two PROJECT_GUIDE wording fixes, stray job stopped.
  round 2: PASS (0 BLOCKER, 0 MAJOR); 1 wording nit fixed.
Other checks: allocation-counting build (malloc/free wrapped): every example and
  test ends at the C runtime baseline (4 live blocks, same as a run that only
  fails to open its file); reviewer's stress tests: 120-level nested
  steer/laps/gearbox, 2001-label gearbox, 1000 overloads, 480-operator
  and/or/not chain, escaped strings, empty and comment-only files.
Known limitations: none new (Phase 4's ~500 operators per expression applies).
Files added/changed: src/tac.{c,h} (new), src/main.c (run_tac); tests/valid/tac_*,
  tests/invalid/tac_on_error.trq, tests/expected/*.tac.out, tests/examples/
  *.tac.out; docs/phase5_tac.md (new), PROJECT_GUIDE.md, PROJECT_BRIEF.md,
  PROGRESS.md
Viva note: (1) gen_expr returns E.addr while emitting E.code, and gen_cond
  emits short-circuit jumping code with B.true/B.false (fall-through = 0);
  (2) gearbox as a compare chain, loops with break/continue labels saved and
  restored in gen_loop_body; (3) left-to-right evaluation: stabilize copies a
  global read before a later call; $start initializes globals.
```

### Phase 4 — 2026-12-06
```
PHASE 4 GATE — PASS
Build: 0 warnings (make clean && make, -std=c11 -Wall -Wextra -Wpedantic -Werror)
Tests: 164/164   New tests this phase: 53 (23 sem_* programs with goldens,
  1 syn_long_expression, 28 examples/*.symbols.out + *.dag.out, CLI test moved to --tac);
  all examples/*.ast.out and parse_* ast goldens regenerated with annotations
BRIEF items covered (demo commands in PROJECT_BRIEF.md Phase 4):
  AST ........................ trqc examples/sample3_functions_switch.trq --ast
  DAG ........................ trqc tests/valid/sem_dag_demo.trq --dag (+ sem_dag_effects)
  SDD / SDT .................. docs/phase4_semantics.md §2-§3
  S-/L-attributed evaluation . trqc tests/valid/sem_attributes.trq --ast
  symbol tables, scopes ...... trqc tests/valid/sem_scopes.trq --symbols
  type checking .............. trqc tests/invalid/sem_types.trq --symbols (17 errors)
  equivalence, conversion .... trqc tests/valid/sem_conversions.trq --ast
  argument/return validation . trqc tests/invalid/sem_functions.trq --symbols; sem_return_paths --ast
  undeclared/redeclared ...... trqc tests/invalid/sem_names.trq --symbols
  overloading ................ trqc tests/valid/sem_overloading.trq --ast
Reviewer findings:
  round 1: FAIL. 0 BLOCKER. 3 MAJOR fixed: (1) a 10000-term operator chain
           overflowed the C stack in semantic analysis (binary operators now
           count as nesting levels); (2) DAG constants were compared by their
           rounded label (now by value); (3) DAG reads of globals/array elements
           were shared across a call that may change them (a call now stops
           their reuse). 8 MINOR: 7 fixed (cubic overload lookup, raw newline in
           a message, 2 error cascades, laps DAG order, doc counts/lists, error
           cap wording), 1 documented (parenthesized global initializer).
  round 2: PASS (0 BLOCKER, 0 MAJOR, 0 new MINOR).
Other checks: reviewer's allocation-counting build: 0 leaks on every example and
  sem_* test in --ast/--symbols/--dag, including error paths; 3000 overloads of
  one name resolve in 1 s; adversarial tests sem_no_cascade, sem_error_cap,
  sem_overload_stress, sem_comment_only, sem_deep_scopes, sem_long_expression,
  sem_many_overloads, syn_long_expression.
Known limitations: one expression may have at most ~500 binary operators (shared
  with the 500-level nesting limit, an implementation limit the spec does not
  set); each local gets its own frame slot (no reuse between sibling blocks).
Files added/changed: src/symtab.{c,h}, src/semantic.{c,h}, src/dag.{c,h} (new);
  src/ast.{c,h}, src/main.c, src/parser.c (operator nesting); tests/*; docs/
  phase4_semantics.md (new), PROJECT_GUIDE.md, PROJECT_BRIEF.md, PROGRESS.md,
  phase3_parser.md
Viva note: (1) synthesized type/val in check_expr vs inherited declared type in
  check_declarator; (2) scope tree, lookup innermost-first, redeclaration only
  in the current scope, overload resolution by cost and mangled names;
  (3) DAG value numbering and why calls are not shared and kill memory reads.
```

### Phase 3 — 2026-12-06
```
PHASE 3 GATE — PASS
Build: 0 warnings (make clean && make, -std=c11 -Wall -Wextra -Wpedantic -Werror)
Tests: 112/112   New tests this phase: 57 (8 parse_* valid, 18 syn_* invalid, 16 grammar_lab, 14 examples/*.ast.out, 1 CLI update)
BRIEF items covered (demo commands in PROJECT_BRIEF.md Phase 3):
  recursive descent ......... trqc tests/valid/parse_trace_demo.trq --parse-trace
  LL(1), FIRST/FOLLOW ....... grammar_lab docs/grammar.bnf --section LL1 --first-follow --ll1
  left recursion/factoring .. grammar_lab docs/grammar.bnf --section ORIGINAL --ll1 (142 conflicts before)
  ambiguity, dangling else .. grammar_lab tools/grammar_lab/dangling_else.bnf --slr --parse "..."
  operator precedence ....... grammar_lab tools/grammar_lab/expr.bnf --opp --opp-parse "..."
  shift-reduce, LR(0), SLR(1), CLR(1), LALR(1) .. grammar_lab tools/grammar_lab/expr.bnf --lr0 --slr --clr --lalr / --parse
  syntax errors ............. trqc tests/invalid/syn_missing_semicolon.trq --ast (+17 more syn_*)
  IF/SWITCH/FOR/WHILE/DO-WHILE/functions .. trqc tests/valid/parse_*.trq --ast
Reviewer findings:
  round 1: FAIL. 1 BLOCKER fixed (nested gearboxes overflowed the C stack:
           gearbox now counts as a nesting level). 4 MAJOR fixed (misplaced
           gear/idle cascade; grammar_lab reduce-path stack overflow; missing
           tests x2). 10 MINOR fixed (recovery cascades, else-if chain errors,
           gearbox message, docs numbering/trace/NULL wording, name length,
           guide completeness, runner header, INT_MIN label note).
  round 2: PASS (0 BLOCKER, 0 MAJOR). 6 MINOR: 5 fixed (rev repair counts
           nesting; skip_misplaced_clause no longer swallows the next
           statement; PROGRESS row; grammar_lab "input word too long"; oracle
           claim re-run: 37/40 agree, the 3 differences are the nesting-limit
           tests). 1 accepted: two mistakes in one statement
           ("rev x = 1 cruise(on);") give 3 errors.
Other checks: mutation fuzzing 1500 mutants, 0 crashes, 1500/1500 agree with the
  LL(1) oracle (after the fixes); reviewer's allocation-counting build: 0 live
  allocations after every test input.
Known limitations: the parse-stack-overflow case of grammar_lab is checked by
  hand (its 680 KB trace is too large for a golden file); a brace-less 'rev'
  chain reports one error per 'rev' until the 100-error cap.
Files added/changed: src/ast.{c,h}, src/parser.{c,h}, src/main.c, src/token.{c,h},
  tools/grammar_lab/{grammar_lab.c, expr.bnf, steer_detour.bnf, dangling_else.bnf},
  Makefile, tests/run_tests.sh, tests/{valid,invalid,expected,examples,grammar_lab}/*,
  docs/{phase3_parser.md, PROJECT_GUIDE.md, PROJECT_BRIEF.md, PROGRESS.md},
  docs/grammar.bnf (comment markers only)
Viva note: (1) how one lookahead token selects a production and why the
  grammar is LL(1); precedence climbing = the PART C level rules; (2) panic
  mode vs phrase-level recovery, with syn_missing_semicolon and
  syn_trace_recovery; (3) LR(0) vs SLR(1) vs CLR(1) vs LALR(1) on expr.bnf,
  and the dangling-else conflict.
```

### Phase 2 — 2026-12-05
```
PHASE 2 GATE — PASS
Build: 0 warnings (-std=c11 -Wall -Wextra -Wpedantic -Werror; reviewer also: -O2 -fanalyzer -Wshadow -Wformat=2, clean)
Tests: 55/55 (12 CLI + 11 valid + 18 invalid + 14 example --tokens goldens); also 55/55 with
       -DLEXER_BUFFER_HALF=1, 2, 3 (and earlier 4, 7)
New tests this phase: 43 (11 valid lex_*, 18 invalid lex_err_*, 14 example token goldens);
       goldens cross-checked byte-for-byte against an independent reference scanner (43/43 files)
BRIEF items covered: 6/6 Phase 2 items, each ticked with a command in PROJECT_BRIEF.md
Reviewer findings: round 1 FAIL: 2 majors (error cap inside one string; number-DFA docs) + minors, all fixed;
                   round 2 PASS: blockers 0 / majors 0 / minors 6, all closed (4 doc fixes, 2 bookkeeping)
Known limitations: no AddressSanitizer on MinGW (manual audit: all allocation via x*alloc, tokens/lexer freed);
                   the --tokens display escapes non-printable bytes as \xHH but not '\' itself (documented,
                   phase2_lexer.md §3); CR inside a literal is an ordinary character, per the frozen spec (§5)
Files added/changed: src/util.{c,h}, src/diag.{c,h}, src/token.{c,h}, src/lexer.{c,h}, src/main.c, Makefile,
                     tests/run_tests.sh, tests/valid|invalid|expected|examples (lex_*), tests/cli/,
                     docs/phase2_lexer.md, docs/PROJECT_GUIDE.md, docs/PROGRESS.md, docs/PROJECT_BRIEF.md (ticks)
Viva note: (1) two-buffer + sentinel: the three meanings of '\0' in peek_char;
           (2) maximal munch and the number DFA's "stop without consuming" (3..5 → 3. , . , 5);
           (3) error recovery: bad literals still become tokens (value 0); 100-error cap.
```

### Phase 1 — 2026-12-05
```
PHASE 1 GATE — PASS (pending team "approved" on LANGUAGE_SPEC.md)
Build: 0 warnings (-std=c11 -Wall -Wextra -Wpedantic -Werror)   Tests: 11/11   New tests this phase: 11 (CLI)
BRIEF items covered: 14/14 language-design items + 8/8 Phase 1 items, each ticked with a file reference in PROJECT_BRIEF.md
Reviewer findings: blockers 0 / majors 4 fixed / minors 19 fixed, 0 open (re-check: PASS)
Known limitations: no AddressSanitizer on MinGW (manual audit: main.c makes no heap allocations; fopen/fclose paired);
                   min rpm literal must be written -2147483647 - 1
Files added/changed: docs/LANGUAGE_SPEC.md, docs/grammar.bnf, docs/phase1_design.md, docs/PROJECT_GUIDE.md,
                     docs/PROGRESS.md, docs/REQUIREMENTS_INTERVIEW.md, docs/PROJECT_BRIEF.md (ticks),
                     examples/ (14 .trq + 2 .in), src/main.c, Makefile, tests/run_tests.sh, tests/cli/ (11 cases)
Viva note: (1) dangling-else: why mandatory braces remove it, and that detour ∉ FOLLOW(<else_part>);
           (2) the left-recursion/left-factoring steps in grammar.bnf PART B, and how the loop restores left associativity;
           (3) the Chomsky split: regular tokens / context-free syntax / context-sensitive rules handled in semantics.
```
Evidence:
- **LL(1):** checker over grammar.bnf PART C: 70 non-terminals, 143 productions, 0 conflicts. The reviewer reproduced this independently, and showed PART A ≡ PART C by generating random sentences each way: 400 + 150 accepted.
- **Adversarial (grammar level):** 11 inputs run through a table-driven LL(1) recognizer, results as specified (phase1_design §3.3): `a-b-c-d`, `((((1))))`, `a<b<c` ✗, the else-if chain, `x[i] -= -1`, `not a == b`, `x = y = 3` ✗, `gear 1: gear 2:` ✗, empty bodies, 6-level nesting, a comments-only file.
- **Adversarial (CLI):** no args, unknown option, two options, two files, missing file, a directory as the file. The reviewer also tried `""`, `-`, `--`, `--tokens=1` and a 5000-character argument; all were clean exit 2.
- **Examples:** all 14 parse; every expected-output block was checked against the spec semantics by the reviewer.
