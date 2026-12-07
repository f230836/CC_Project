# PROJECT_BRIEF.md — Assignment Requirements (grading checklist)

Transcribed from the official CS 4031 project description. Do not edit the requirements. Only tick `[x]` when an item is implemented, tested and demonstrable, and add the CLI command or file that shows it.

## Overview
Students design their own programming language (name, keywords, syntax, data types, operators, rules) and build a complete compiler for it. The compiler must implement lexical analysis, syntax analysis, semantic analysis, syntax-directed translation, intermediate code generation, code optimization and target code generation. Design the language first, then build the compiler according to its grammar and rules.

## Language design requirements (each must be defined in LANGUAGE_SPEC.md)
- [x] Language name — `LANGUAGE_SPEC.md` §1 (TORQUE)
- [x] Keywords and reserved words — `LANGUAGE_SPEC.md` §2.4
- [x] Identifiers and naming conventions — `LANGUAGE_SPEC.md` §2.3
- [x] Data types — `LANGUAGE_SPEC.md` §3
- [x] Arithmetic and logical operators — `LANGUAGE_SPEC.md` §4
- [x] Relational operators — `LANGUAGE_SPEC.md` §4
- [x] Assignment operators — `LANGUAGE_SPEC.md` §4.1, §6.2
- [x] Conditional structures — `LANGUAGE_SPEC.md` §7.2
- [x] Looping structures — `LANGUAGE_SPEC.md` §7.4–§7.7
- [x] Switch-case structure — `LANGUAGE_SPEC.md` §7.3
- [x] Function declaration and calling syntax — `LANGUAGE_SPEC.md` §8, §7.1
- [x] Array declaration and access syntax — `LANGUAGE_SPEC.md` §6.3
- [x] Input/output statements — `LANGUAGE_SPEC.md` §7.9–§7.10
- [x] Comments and delimiters — `LANGUAGE_SPEC.md` §2.2

## Mandatory programming constructs (own syntax allowed, all functionality required)
| Feature | Required functionality | Done | Demo |
|---|---|---|---|
| Data types | Integer, Float, Character, String, Boolean | [x] | `rpm fuel car convoy ignition`; `trqc examples/01_data_types.trq` |
| Variables | Declaration, initialization, assignment | [x] | `trqc examples/02_variables.trq` |
| Arithmetic | `+ - * / %` | [x] | `trqc examples/03_arithmetic.trq` |
| Relational | `> < >= <= == !=` | [x] | `trqc examples/04_relational.trq` |
| Logical | AND, OR, NOT | [x] | `and or not` (short-circuit); `trqc examples/05_logical.trq` |
| Conditional | IF, IF-ELSE, nested IF | [x] | `steer` / `detour`; `trqc examples/06_conditionals.trq` |
| Selection | SWITCH-CASE, DEFAULT | [x] | `gearbox` / `gear` / `idle`; `trqc examples/07_gearbox.trq` |
| Loops | FOR, WHILE, DO-WHILE | [x] | `laps`, `cruise`, `rev … cruise`; `trqc examples/08_loops.trq` |
| Functions | Declaration, parameters, return | [x] | `engine`, `exhaust`; `trqc examples/09_functions.trq` |
| Arrays | Declaration, initialization, indexing | [x] | `trqc examples/10_arrays.trq` |
| Input/output | Read/Input and Print/Output | [x] | `refuel` / `honk`; `trqc examples/11_input_output.trq < examples/11_input_output.in` |

Sample languages in the brief (Gamma, Beta, Alpha) are only examples. Do not copy them.

## Phase 1 — Language Specification and Grammar Design
- [x] Syntax and semantics of the language — `docs/LANGUAGE_SPEC.md`, `docs/grammar.bnf`
- [x] Keywords, identifiers, literals, operators defined — `LANGUAGE_SPEC.md` §2 (token table §2.7)
- [x] Supported data types and programming constructs specified — `LANGUAGE_SPEC.md` §3, §6–§8; `examples/01`–`11`
- [x] Formal grammar productions in BNF — `docs/grammar.bnf` PART A (original), PART C (LL(1))
- [x] Operator precedence and associativity defined — `LANGUAGE_SPEC.md` §4.1
- [x] Grammar ambiguities identified and resolved — `docs/phase1_design.md` §2 (dangling-else §2.4)
- [x] Grammar classified on the Chomsky hierarchy, with justification — `docs/phase1_design.md` §4
- [x] Overall compiler architecture designed; major phases and components explained — `docs/phase1_design.md` §5

## Phase 2 — Lexical Analysis
- [x] Regular expressions for every token class — `docs/phase2_lexer.md` §1
- [x] Finite state machines for token recognition (diagrams/tables in docs) — `docs/phase2_lexer.md` §2; `scan_*` in `src/lexer.c`
- [x] Tokens and lexemes identified — `trqc examples/sample3_functions_switch.trq --tokens`
- [x] Keywords, identifiers, operators, literals recognized (keywords are reserved tokens, not identifiers) — `trqc tests/valid/lex_keywords.trq --tokens` (+ `lex_identifiers`, `lex_numbers`, `lex_chars_strings`, `lex_operators`)
- [x] Input buffering implemented (e.g. two-buffer / sentinel scheme) — `load_half`/`peek_char` in `src/lexer.c`; `trqc tests/valid/lex_buffer_boundary.trq --tokens`
- [x] Lexical errors handled — `trqc tests/invalid/lex_err_recovery.trq --tokens` (+ 17 more `tests/invalid/lex_err_*`)
- (Manual scanner or LEX/Flex allowed)

## Phase 3 — Syntax Analysis
Implementation and documentation must cover:
- [x] Recursive descent parsing — `src/parser.c` (one `parse_*` per non-terminal); `trqc tests/valid/parse_trace_demo.trq --parse-trace`; `docs/phase3_parser.md` §1
- [x] LL(1) parsing — predictive choice on one lookahead token in `src/parser.c`; LL(1) table: `grammar_lab docs/grammar.bnf --section LL1 --ll1` (0 conflicts); `docs/phase3_parser.md` §1–§2
- [x] FIRST and FOLLOW sets — `grammar_lab docs/grammar.bnf --section LL1 --first-follow`; `docs/grammar.bnf` PART D; `docs/phase3_parser.md` §2
- [x] Left recursion elimination — `docs/grammar.bnf` PART B; loops in `parse_binary`/`parse_stmt_list`; `grammar_lab docs/grammar.bnf --section ORIGINAL --ll1` (142 conflicts before); `docs/phase3_parser.md` §3
- [x] Left factoring — `docs/grammar.bnf` PART B; `parse_ident_stmt`, `parse_if`; `docs/phase3_parser.md` §3
- [x] Ambiguous grammar resolution, including the dangling-else problem — `grammar_lab tools/grammar_lab/dangling_else.bnf --slr --parse "steer ( IDENT ) steer ( IDENT ) honk ; detour honk ;"` vs `steer_detour.bnf` (0 conflicts); `tests/valid/parse_if_dangling_else.trq`; `docs/phase3_parser.md` §4
- [x] Operator precedence parsing — precedence climbing in `parse_binary`; `grammar_lab tools/grammar_lab/expr.bnf --opp --opp-parse "IDENT + IDENT * ( IDENT - IDENT )"`; `docs/phase3_parser.md` §5
- [x] Bottom-up shift-reduce parsing — `grammar_lab tools/grammar_lab/expr.bnf --parse "IDENT + IDENT * IDENT" --with slr`; `docs/phase3_parser.md` §6
Also study and demonstrate, including parsing table construction:
- [x] LR(0) — `grammar_lab tools/grammar_lab/expr.bnf --lr0` (items, GOTO, table, 6 conflicts); `docs/phase3_parser.md` §6
- [x] SLR(1) — `grammar_lab tools/grammar_lab/expr.bnf --slr` (0 conflicts); `docs/phase3_parser.md` §6
- [x] CLR(1) — `grammar_lab tools/grammar_lab/expr.bnf --clr` (30 states); `docs/phase3_parser.md` §6
- [x] LALR(1) — `grammar_lab tools/grammar_lab/expr.bnf --lalr` (16 merged states); `docs/phase3_parser.md` §6
Parser must:
- [x] Detect and handle syntax errors — panic mode + phrase-level recovery in `src/parser.c`; `trqc tests/invalid/syn_missing_semicolon.trq --ast` (+ 18 more `tests/invalid/syn_*`); `docs/phase3_parser.md` §7
- [x] Correctly recognize IF, SWITCH, FOR, WHILE, DO-WHILE and function definitions — `trqc tests/valid/<name>.trq --ast` with `parse_if_dangling_else` (IF), `parse_gearbox` (SWITCH), `parse_loops` (FOR, WHILE, DO-WHILE), `parse_program_structure` (functions); all 14 examples in `tests/examples/*.ast.out`; `docs/phase3_parser.md` §8
- (YACC/Bison allowed)

## Phase 4 — Syntax-Directed Translation and Semantic Analysis
- [x] Abstract Syntax Trees (ASTs) — `src/ast.h`, built by `src/parser.c`, annotated by `src/semantic.c`; `trqc examples/sample3_functions_switch.trq --ast`; `docs/phase4_semantics.md` §1
- [x] Directed Acyclic Graphs (DAGs) — `src/dag.c` (value numbering); `trqc tests/valid/sem_dag_demo.trq --dag`; `docs/phase4_semantics.md` §11
- [x] Syntax-Directed Definitions (SDD) — `docs/phase4_semantics.md` §2 (attribute rules per production)
- [x] Syntax-Directed Translation Schemes (SDT) — `docs/phase4_semantics.md` §3; implemented by the `check_*` functions in `src/semantic.c`
- [x] S-attributed definitions with attribute evaluation — `check_expr` (type, val synthesized); `trqc tests/valid/sem_attributes.trq --ast`; `docs/phase4_semantics.md` §4
- [x] L-attributed definitions with attribute evaluation — `check_var_decl` → `check_declarator` (type, bolted inherited); `trqc tests/valid/sem_attributes.trq --ast`; `docs/phase4_semantics.md` §5
- [x] Symbol tables and scope management — `src/symtab.c`; `trqc tests/valid/sem_scopes.trq --symbols`; `docs/phase4_semantics.md` §6
- [x] Type checking — `check_binary`, `check_unary`, `check_assign` …; `trqc tests/invalid/sem_types.trq --symbols` (17 errors); `docs/phase4_semantics.md` §7
- [x] Type equivalence and type conversion — `assignable`, `widen_if_needed`, `check_cast`; `trqc tests/valid/sem_conversions.trq --ast`; `docs/phase4_semantics.md` §7
- [x] Function argument and return type validation — `check_call`, `check_return`, `check_function`; `trqc tests/invalid/sem_functions.trq --symbols`; `trqc tests/valid/sem_return_paths.trq --ast`; `docs/phase4_semantics.md` §8
- [x] Detection of undeclared and redeclared variables — `resolve_variable`, `check_not_redeclared`; `trqc tests/invalid/sem_names.trq --symbols`; `docs/phase4_semantics.md` §9
- [x] Function/operator overloading and polymorphism, where supported by the language — function overloading by parameter types (`call_cost`, `check_call`, mangled names); overloaded operators `+` (rpm/fuel/convoy) and comparisons; `trqc tests/valid/sem_overloading.trq --ast`; `docs/phase4_semantics.md` §8

## Phase 5 — Intermediate Code Generation (Three-Address Code)
TAC translation must be shown for:
- [x] Variable declarations — `gen_var_decl`, `$start` in `tac_generate`; `trqc tests/valid/tac_declarations.trq --tac`; `docs/phase5_tac.md` §3
- [x] Arithmetic expressions — `gen_expr`; `trqc tests/valid/tac_expressions.trq --tac`; `docs/phase5_tac.md` §4
- [x] IF-ELSE statements — `gen_if`, `gen_cond`; `trqc tests/valid/tac_conditions.trq --tac`; `docs/phase5_tac.md` §5
- [x] Nested conditions — `gen_cond` (short-circuit jumping code); `trqc tests/valid/tac_conditions.trq --tac`, `trqc tests/valid/tac_nested_control.trq --tac`; `docs/phase5_tac.md` §5
- [x] SWITCH-CASE statements — `gen_gearbox` (compare chain); `trqc tests/valid/tac_gearbox.trq --tac`; `docs/phase5_tac.md` §6
- [x] FOR loops — `gen_for`; `trqc tests/valid/tac_loops.trq --tac`; `docs/phase5_tac.md` §7
- [x] WHILE loops — `gen_while`; `trqc tests/valid/tac_loops.trq --tac`; `docs/phase5_tac.md` §7
- [x] DO-WHILE loops — `gen_do_while`; `trqc tests/valid/tac_loops.trq --tac`; `docs/phase5_tac.md` §7
- [x] Function definitions and calls — `tac_generate`, `gen_call`; `trqc tests/valid/tac_functions.trq --tac`; `docs/phase5_tac.md` §8
- [x] Array operations — `array`, `=[]`, `[]=` in `gen_var_decl`, `gen_expr`, `gen_assign`; `trqc examples/10_arrays.trq --tac`; `docs/phase5_tac.md` §9

## Phase 6 — Code Optimization
- [x] Basic block identification — `cfg_build` (leader algorithm) in `src/cfg.c`; `trqc tests/valid/opt_licm.trq --cfg`; `docs/phase6_optimization.md` §2
- [x] Control-flow graph construction — `cfg_build`, `cfg_print` (edges + Mermaid graph); `trqc tests/valid/opt_licm.trq --cfg`; `docs/phase6_optimization.md` §2
- [x] DAG-based optimization — block DAGs `dag_print_blocks` in `src/dag.c`, DAG/value-numbering CSE `pass_cse`; `trqc tests/valid/opt_cse.trq --dag`; `docs/phase6_optimization.md` §3, §7
- [x] Constant folding — `pass_fold`; `trqc tests/valid/opt_fold.trq --opt-report --passes=fold`; `docs/phase6_optimization.md` §4
- [x] Constant propagation — `pass_constprop` (global, reaching definitions); `trqc tests/valid/opt_constprop.trq --opt-report --passes=constprop`; `docs/phase6_optimization.md` §5
- [x] Common subexpression elimination — `pass_cse`; `trqc tests/valid/opt_cse.trq --opt-report --passes=cse`; `docs/phase6_optimization.md` §7
- [x] Dead-code elimination — `pass_dce` (liveness + unreachable blocks); `trqc tests/valid/opt_dce.trq --opt-report --passes=dce`; `docs/phase6_optimization.md` §8
- [x] Copy propagation — `pass_copyprop`; `trqc tests/valid/opt_copyprop.trq --opt-report --passes=copyprop`; `docs/phase6_optimization.md` §6
- [x] Loop optimization — `pass_licm` (dominators, back edges, preheader); `trqc tests/valid/opt_licm.trq --opt-report --passes=licm`; `tests/valid/opt_adv_nested_loops.trq`; `docs/phase6_optimization.md` §9
- [x] Global optimization — data flow over the whole CFG in `pass_constprop`, `pass_dce`, `pass_licm`; `trqc tests/valid/opt_constprop.trq --opt-report`; `docs/phase6_optimization.md` §10
- [x] Machine-dependent optimization — `peephole` on the VM code in `src/codegen.c`; `trqc tests/valid/opt_peephole.trq --asm --passes=none`; `docs/phase6_optimization.md` §11
- [x] Clear comparison of original vs optimized TAC, with the improvement from EACH technique explained — `opt_print_report`; `trqc tests/valid/opt_fold.trq --opt-report` (side by side, every change, table per technique); `docs/phase6_optimization.md` §12; same output optimized and unoptimized checked for every program by `tests/run_tests.sh` (§13)

## Phase 7 — Target Code Generation
- [x] Target instruction set designed — `VmOp`/`VmInstr` in `src/vm.h`; `docs/phase7_target.md` §1–§5 (registers, instructions, format, costs, calling convention, frames, memory)
- [x] Instruction selection — `select_instruction` (pattern table) in `src/codegen.c`; `trqc examples/sample3_functions_switch.trq --asm`; `docs/phase7_target.md` §6
- [x] Instruction cost calculation — `vm_cost`, `function_cost`; cost per instruction, per function and per program in every `--asm` listing; `docs/phase7_target.md` §2, §8
- [x] Register allocation — getReg with register/address descriptors, next use and spilling in `src/regalloc.c`; `trqc tests/valid/vm_registers.trq --asm --passes=none` (3 spills in `mix`); `docs/phase7_target.md` §7
- [x] Assigning registers to temporary variables — "register allocation" section of `--asm` (e.g. `t1 -> R7`); `trqc tests/valid/vm_sethi_ullman.trq --asm`; `docs/phase7_target.md` §7
- [x] DAG-based code generation — Sethi-Ullman ordering `order_block`, `ershov`, `emit_tree`; `trqc tests/valid/vm_sethi_ullman.trq --asm` ("evaluated as #8 #9 #10 #7 #11"); `docs/phase7_target.md` §9
- [x] Demonstrates translation of optimized TAC into executable or simulated target instructions (our choice: own simulated VM that actually runs the program) — `vm_run` in `src/vm.c`; `trqc examples/sample3_functions_switch.trq --opt-tac`, `--asm`, then `--run`; runtime errors `tests/invalid/run_*`; `docs/phase7_target.md` §11–§12
