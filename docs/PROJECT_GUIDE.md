# TORQUE Compiler — Project Guide

**Audience:** our teacher, and our team preparing for the viva.
**Rule:** this guide describes only code that exists.
**Last updated:** Phase 7 (target code and the VM); all seven phases are built.

---

## 1. Project in one page

**What the language is.** TORQUE is a small, statically typed, C-like language with a car theme. The integer type is `rpm`, the float type is `fuel`, `steer`/`detour` is if/else, `laps` is the for loop, `honk` prints and `refuel` reads. Programs live in `.trq` files and start at `engine neutral ignite()`. The full definition is in [LANGUAGE_SPEC.md](LANGUAGE_SPEC.md), and the grammar is in [grammar.bnf](grammar.bnf).

**What the compiler does.** `trqc` translates a `.trq` file through seven phases and runs the result on its own virtual machine. Each phase's output can be printed with a CLI flag so it can be shown to the teacher:

```mermaid
flowchart LR
    A[".trq source"] --> B["Lexer<br/>--tokens"]
    B --> C["Parser<br/>--parse-trace"]
    C --> D["AST + semantic analysis<br/>--ast --symbols --dag"]
    D --> E["Three-address code<br/>--tac"]
    E --> F["Optimizer<br/>--cfg --opt-tac --opt-report"]
    F --> G["Code generator<br/>--asm"]
    G --> H["TORQUE VM<br/>--run"]
```

**Status.** All seven phases are built:
- spec, grammar and design;
- the lexer (`--tokens`);
- the parser (`--parse-trace`) and the parsing-theory tool `grammar_lab`;
- semantic analysis: the annotated tree (`--ast`), the symbol table (`--symbols`) and DAGs (`--dag`);
- three-address code (`--tac`);
- the optimizer (`--cfg`, `--opt-tac`, `--opt-report`, with `--passes=LIST` to choose passes);
- the code generator (`--asm`) and the VM (`--run`, also the default with no flag).

**How to build and run (Windows).**
1. Toolchain: MSYS2 at `C:\msys64` with `mingw-w64-ucrt-x86_64-gcc` and `make`. `C:\msys64\ucrt64\bin` and `C:\msys64\usr\bin` must be on PATH (already set on this machine; restart VS Code after a PATH change).
2. In the project folder:
   ```
   make            # builds trqc.exe with -std=c11 -Wall -Wextra -Wpedantic -Werror
   make test       # builds, then runs every test (tests/run_tests.sh)
   make clean      # deletes build/ and trqc.exe
   .\trqc.exe --help
   .\trqc.exe examples\01_data_types.trq --tokens     # token stream (Phase 2)
   .\trqc.exe examples\01_data_types.trq --ast        # annotated syntax tree (Phases 3-4)
   .\trqc.exe examples\01_data_types.trq --symbols    # symbol table (Phase 4)
   .\trqc.exe examples\08_loops.trq --tac             # three-address code (Phase 5)
   .\trqc.exe examples\08_loops.trq --opt-report      # original vs optimized TAC (Phase 6)
   .\trqc.exe examples\08_loops.trq --asm             # VM code, registers, costs (Phase 7)
   .\trqc.exe examples\08_loops.trq                   # compile and run on the VM
   .\trqc.exe examples\08_loops.trq --all-phases      # all 7 phases of the program, one after another
   .\tools\grammar_lab\grammar_lab.exe --help         # parsing-theory tool (Phase 3)
   ```
   `make` builds both `trqc.exe` and `tools\grammar_lab\grammar_lab.exe`.

---

## 2. Language quick reference

| Concept | TORQUE | Example |
|---|---|---|
| Integer / float / char / string / bool | `rpm` / `fuel` / `car` / `convoy` / `ignition` | `rpm tank = 30;` |
| Void (return type only) | `neutral` | `engine neutral greet() { … }` |
| Boolean literals | `on` / `off` | `ignition started = on;` |
| Constant | `bolted` | `bolted rpm MAX = 30;` |
| Declaration list | `T a = 1, b, c = 3;` | `rpm a = 1, b = 2, c;` |
| Array | `T name[N]`, `= { … }`, `a[i]` | `rpm tyres[3] = {30, 15, 8};` |
| Assignment | `= += -= *= /= %=` (statements only) | `tank -= 1;` |
| Arithmetic | `+ - * / %`, unary `-` | `(a + b) * 2` |
| Relational | `< <= > >= == !=` (non-associative) | `tank >= 10` |
| Logical | `and or not` (short-circuit) | `started and not stalled` |
| Cast | `rpm(e)` `fuel(e)` `car(e)` | `rpm(7.9)` → `7` |
| If / else-if / else | `steer (c) {…} detour steer (c) {…} detour {…}` | |
| Switch / case / default | `gearbox (e) { gear 1: … idle: … }` (no fall-through) | |
| For | `laps (init; cond; step) {…}` | `laps (rpm i = 0; i < 5; i += 1) { … }` |
| While | `cruise (c) {…}` | |
| Do-while | `rev {…} cruise (c);` | |
| Break / continue | `brake;` / `bypass;` | |
| Function | `engine T name(T p, T arr[]) {…}` | `engine rpm sq(rpm x) { exhaust x * x; }` |
| Return | `exhaust e;` / `exhaust;` | |
| Entry point | `engine neutral ignite() {…}` | |
| Output / input | `honk(e1, e2, …);` / `refuel(x);` | `honk("Fuel: ", tank);` |
| Comments | `# line` and `#[ block ]#` | |

Operator precedence, highest first: call/index/cast/`( )` → unary `-` `not` → `* / %` → `+ -` → `< <= > >=` → `== !=` → `and` → `or`.

---

## 3. Repository map
Owner: the whole team owns every file (interview A1: no split).

| File / folder | Purpose | Phase |
|---|---|---|
| `CLAUDE.md` | rules for the AI agent working on this repo | — |
| `TORQUE_LANGUAGE.md` | the team's original language design decisions (input to the spec) | 1 |
| `KICKOFF_PROMPT.md`, `SETUP.md` | how the project was started; toolchain setup notes | — |
| `docs/PROJECT_BRIEF.md` | the assignment checklist, ticked as items are completed | all |
| `docs/REQUIREMENTS_INTERVIEW.md` | every design question with the team's answer | 1 |
| `docs/LANGUAGE_SPEC.md` | the language definition: lexical rules, types, operators, statements, errors | 1 |
| `docs/grammar.bnf` | original BNF, transformation steps, LL(1) grammar, LL(1) verification | 1 |
| `docs/phase1_design.md` | ambiguities and resolutions, LL(1) check, Chomsky classification, architecture | 1 |
| `docs/PHASE_PLAN.md`, `docs/QUALITY_GATES.md` | deliverables per phase; the checks run at every change and gate | all |
| `docs/PROGRESS.md` | phase status, decisions log, open issues, gate reports | all |
| `docs/PROJECT_GUIDE.md` | this guide | all |
| `docs/phase2_lexer.md` | regular expressions, DFAs, input buffering, lexical errors | 2 |
| `docs/phase3_parser.md` | recursive descent, FIRST/FOLLOW, LL(1) table, ambiguity, operator precedence, LR family, syntax-error recovery | 3 |
| `docs/phase4_semantics.md` | SDD/SDT, S- and L-attributed evaluation, symbol table, type rules, overloading, every semantic check and its test, DAGs | 4 |
| `docs/phase5_tac.md` | the TAC format, the translation scheme of every construct, with real `--tac` output | 5 |
| `docs/phase6_optimization.md` | basic blocks, CFG, block DAGs, one example per optimization technique, data-flow equations, peephole, original vs optimized | 6 |
| `docs/phase7_target.md` | the VM: instruction set, costs, format, calling convention, frames, memory; instruction selection, register allocation, Sethi-Ullman, runtime errors | 7 |
| `src/main.c` | command-line driver of `trqc` | 1 (grows each phase) |
| `src/util.{c,h}` | checked `malloc`/`realloc`, and the growable string buffer `StrBuf` | 2 |
| `src/diag.{c,h}` | error reporting `file:line:col: error[PHASE]: msg`, error count, exit codes | 2 |
| `src/token.{c,h}` | token classes (`TokenType`), the `Token` record, printing tokens | 2 |
| `src/lexer.{c,h}` | the scanner: two-buffer input, DFAs, keyword table, lexical errors | 2 |
| `src/ast.{c,h}` | the abstract syntax tree: node kinds, building, freeing, printing (`--ast`) | 3 |
| `src/parser.{c,h}` | recursive-descent LL(1) parser, parse trace, panic-mode and phrase-level recovery | 3 |
| `src/symtab.{c,h}` | symbol table: scope tree, symbols, overloaded functions, mangled names, `--symbols` | 4 |
| `src/semantic.{c,h}` | semantic analysis: declarations, scopes, type checking, conversions, overload resolution, return paths, constant folding | 4 |
| `src/dag.{c,h}` | DAG of every statement's expressions by value numbering, and one DAG per basic block (`--dag`) | 4, 6 |
| `src/tac.{c,h}` | three-address code: quadruples, translation of the annotated AST, printing (`--tac`) | 5 |
| `src/cfg.{c,h}` | basic blocks (leader algorithm) and the control-flow graph (`--cfg`) | 6 |
| `src/optimizer.{c,h}` | the seven TAC optimization passes, the change log, `--opt-tac` / `--opt-report`, `--passes` | 6 |
| `src/vm.{c,h}` | the target machine: instruction set, costs, printing, the interpreter (`--run`) | 7 |
| `src/regalloc.{c,h}` | register allocation: register/address descriptors, getReg, spilling | 7 |
| `src/codegen.{c,h}` | TAC → VM code: Sethi-Ullman ordering, instruction selection, next use, peephole, `--asm` | 7 |
| `Makefile` | builds `trqc.exe` and `grammar_lab.exe`; `make test`, `make clean` | 1 |
| `tests/run_tests.sh` | golden-output test runner | 1 |
| `tests/cli/` | command-line tests (`.args`, `.expected`, `.exit`) | 1 |
| `tests/valid/`, `tests/invalid/`, `tests/expected/` | program tests and their expected outputs (`lex_*`: Phase 2 lexer tests; `parse_*`, `syn_*`: Phase 3 parser tests; `sem_*`: Phase 4 semantic tests; `tac_*`: Phase 5 TAC tests; `opt_*`: Phase 6 one test per optimization technique; `vm_*`: Phase 7 code generation and VM; `run_*`: runtime errors, exit code 3) | 2+ |
| `tests/grammar_lab/` | `grammar_lab` tests (`.args`, `.expected`, `.exit`, same format as `tests/cli/`) | 3 |
| `tests/examples/` | expected outputs of every `examples/` program, one per mode (end-to-end regression) | 2+ |
| `examples/` | one demo program per mandatory construct (`01`–`11`) plus the 3 interview samples; `.in` files are their standard input | 1 |
| `tools/grammar_lab/grammar_lab.c` | parsing-theory tool: FIRST/FOLLOW, LL(1), LR(0)/SLR/CLR/LALR, shift-reduce and operator-precedence traces | 3 |
| `tools/grammar_lab/expr.bnf`, `steer_detour.bnf`, `dangling_else.bnf` | small grammars for the bottom-up demos | 3 |
| `build/`, `trqc.exe`, `tools/grammar_lab/grammar_lab.exe` | build output (made by `make`, deleted by `make clean`) | — |

---

## 4. File-by-file explanation

### 4.1 `src/main.c` — command-line driver
**Purpose.** The entry point of `trqc`. It reads the command line, works out which output the user wants (one of the CLI-contract flags, or the default full pipeline), checks that the source file can be opened, and runs the compiler phases needed for that output. The option `--passes=LIST` chooses which Phase 6 optimization passes run, for every mode that optimizes.

**Key data structures.**
- `ModeRunner` (function-pointer type): `int run(const char *source_path)`, the code that produces one output and returns the exit code.
- `ModeInfo` (struct): `flag` is the option text such as `"--tokens"`, or `NULL` for the default mode; `description` is the line shown in the usage text; `phase` is the project phase that implements this output; `run` is the `ModeRunner` that produces the output.
- `MODES[]` (static const array): one `ModeInfo` per CLI flag, in the order of the CLI contract, with the default mode last. The usage text, the flag lookup and the dispatch all read this one table, so they can't disagree.
- `pass_options` (static `OptOptions`): which optimization passes are on. It is set to "all" at the start of `main`, and changed by `--passes=`.
- Exit codes come from `diag.h` (`EXIT_OK` 0, `EXIT_COMPILE_ERROR` 1, `EXIT_USAGE_ERROR` 2, `EXIT_RUNTIME_ERROR` 3).

**Key functions.**
| Function | What it does |
|---|---|
| `print_usage(FILE *out)` | Prints the usage text, one line per entry of `MODES[]`. It writes to stdout for `--help` and to stderr when it is shown because of an error. |
| `find_mode(const char *text)` | Linear search of `MODES[]` for the entry whose flag equals `text`. Returns `NULL` for an unknown option. |
| `default_mode(void)` | Returns the last `MODES[]` entry, the no-flag "full pipeline" mode. |
| `usage_error(message, detail)` | Prints `trqc: error: <message> '<detail>'` and a hint to stderr, and returns exit code 2. |
| `main(argc, argv)` | Command-line parsing. `--help`/`-h` prints usage and exits 0. `--passes=LIST` is parsed with `opt_parse_passes` (`all`, `none` or a comma-separated list such as `fold,dce`). An unknown list is a usage error, "unknown optimization pass list" (exit code 2). Any other argument starting with `-` must be a known flag, with at most one flag. Any other argument is the source file, exactly one. Arguments may come in any order. Then it opens the file to check it is readable, and on failure prints `cannot open '<file>': <reason>` (the reason comes from `strerror(errno)`, e.g. "No such file or directory"). It closes the file, tells `diag` the file name, and calls the mode's `run` function. |
| `run_tokens(source_path)` | `--tokens` (Phase 2). Creates a lexer, then calls `lexer_next` until `EOF`, printing every token with `token_print` and freeing it. If any lexical error was reported, it ends through `stop_after_errors`. |
| `stop_after_errors(phase_name)` | Prints `trqc: N errors; stopped after <phase>` and returns exit code 1 (interview F1: the pipeline stops after a phase with errors). |
| `parse_source(source_path, trace, &root)` | Phase 3. Creates the lexer and calls `parse_program`. The parser pulls tokens from the lexer on demand, so lexing and parsing happen in one pass and LEX and SYN errors are reported together. If any error was reported it frees the tree, sets `root` to `NULL` and ends through `stop_after_errors("syntax analysis")`. |
| `run_parse_trace(source_path)` | `--parse-trace` (Phase 3). Calls `parse_source` with `stdout` as the trace stream, so every production chosen and every token matched is printed. |
| `analyze_source(source_path, &root, &table)` | Phase 4. Calls `parse_source`, then `semantic_analyze`. If semantic analysis reported an error it frees the tree and the table, sets both to `NULL` and ends through `stop_after_errors("semantic analysis")`. |
| `run_ast(source_path)` | `--ast` (Phases 3–4). Calls `analyze_source` and prints the annotated tree with `ast_print` (type, constant value and symbol of every node). Since Phase 4 a semantic error also stops `--ast`. |
| `run_symbols(source_path)` | `--symbols` (Phase 4). Calls `analyze_source` and prints every scope with `symtab_print`. |
| `run_dag(source_path)` | `--dag` (Phases 4 and 6). Calls `analyze_source`, prints the DAG of every statement with `dag_print_program`, then generates the TAC and prints one DAG per basic block with `dag_print_blocks`. |
| `run_tac(source_path)` | `--tac` (Phase 5). Calls `analyze_source`, translates the annotated tree with `tac_generate` and prints it with `tac_print`. With any earlier error it prints no TAC (exit code 1). |
| `run_cfg(source_path)` | `--cfg` (Phase 6). Generates the TAC, then for every function builds the CFG with `cfg_build` and prints it with `cfg_print`. |
| `run_opt_tac(source_path)` | `--opt-tac` (Phase 6). Generates the TAC, runs `optimize_program` with `pass_options`, and prints the result. |
| `run_opt_report(source_path)` | `--opt-report` (Phase 6). Generates the TAC twice: one copy is kept as the original and the other is optimized with a change log. Then it prints both with `opt_print_report`. |
| `run_asm(source_path)` | `--asm` (Phase 7). Optimizes the TAC, translates it with `codegen_generate` (with a report), and prints the VM code with `codegen_print`. |
| `run_all_phases(source_path)` | `--all-phases`. The whole compiler in one run, with each phase's output under a heading (`phase_banner`): (1) the source with line numbers (`print_source`); (2) the tokens (`run_tokens`); (3) the syntax tree from the parser; (4) the symbol table and expression DAGs; (5) the TAC; (6) the CFG of every function, the basic-block DAGs and the optimization report; (7) the VM code, then "program output:" and the run on the VM. The file is parsed and analyzed once (Phase 2 lexes it on its own first, to print the tokens). The tree and the symbol table are freed only after code generation, because the TAC points at the symbols. If a phase reports errors, it stops there with that phase's exit code. |
| `phase_banner(number, title, alone)`, `print_source(source_path)` | The heading between phases (it names the option that shows the phase on its own), and the numbered source listing for Phase 1. |
| `run_vm(source_path)` | `--run` and the default mode (Phase 7). Optimizes, generates the VM code, frees the compiler's data, and runs the program with `vm_run`. Returns exit code 3 after a runtime error. |

**How it connects.** Input: the command line. Output: it calls the phases in order (lexer, parser, semantic analysis, TAC generation, optimizer, code generator, VM) and stops after the phase selected by the flag, or after the first phase that reports errors.

**Limitations / design choices.** There are no options beyond the CLI contract (CLAUDE.md: no extra features), with three exceptions. `--help` and its short form `-h` only print the usage text (a deliberate convenience). `--all-phases` was requested by the team, to show the whole compilation of one program with a single command. `--passes=LIST` exists because the brief requires every optimization pass to be toggleable, and because the mandatory "optimized output = unoptimized output" test needs an unoptimized run (`--passes=none`). Command-line errors use the format `trqc: error: …` because they are not about a position in the source file. Source diagnostics use `file:line:col: error[PHASE]: …`.

### 4.2 `Makefile`
**Purpose.** Builds `trqc.exe` from every `src/*.c` file with the project's mandatory flags `-std=c11 -Wall -Wextra -Wpedantic -Werror`, so any warning stops the build.
**Targets.** `all` (default) builds `trqc.exe` and `tools/grammar_lab/grammar_lab.exe`; `test` builds both and then runs `tests/run_tests.sh`; `clean` removes `build/`, `trqc.exe` and `grammar_lab.exe`. `grammar_lab.exe` is built from `tools/grammar_lab/grammar_lab.c` plus `src/util.c` (the only compiler file it shares), with the same warning flags.
**Design choices.** Object files go in `build/`. `-MMD -MP` makes GCC write dependency files, so editing a header rebuilds every `.c` file that includes it. `-lm` links the math library (used for `fuel` arithmetic in the optimizer and the VM). `-g` keeps debug information for the viva and for debugging.

### 4.3 `tests/run_tests.sh` — test runner
**Purpose.** Runs every test and compares the real output of `trqc.exe` with a stored expected output (golden testing). It prints `PASS`/`FAIL` per test with the difference, then a total, and exits with status 1 if anything failed.
**Test kinds.**
- *CLI tests* in `tests/cli/`: `<name>.args` (the arguments, one per line), `<name>.expected` (expected stdout+stderr), `<name>.exit` (expected exit code).
- *Program tests*: `tests/valid/<name>.trq` must exit with 0. `tests/invalid/<name>.trq` must exit with 1 (compile error), or with the exact code in an optional `tests/invalid/<name>.exit` (e.g. 3 for a runtime error), so a crash can't pass as an "expected failure". For each program, `tests/expected/<name>.<mode>.out` holds the expected output of `trqc <name>.trq --<mode>` (`default` = no flag). A program can have one file per mode it is tested in. A program with no expected file is a FAIL, so a test can't silently check nothing. An optional `<name>.in` is fed to standard input.
- *Equivalence* (Phases 6–7, the brief's mandatory test): for every program and example with a `default` or `run` expected file, the runner runs it again with `--run --passes=none` (no optimization) and with each pass alone (`EQUIVALENCE_PASSES`: `none fold constprop copyprop cse dce licm jumps`). Every run must give the same output and the same exit code. Each is reported as `… --run --passes=<list> (same as optimized)`.
- *Example tests* (end-to-end regression): every `examples/<name>.trq` is run in each mode that has a `tests/examples/<name>.<mode>.out` file, and must exit 0. Standard input comes from `examples/<name>.in`. When a new phase is built, an expected file for its mode is added for every example.
- *grammar_lab tests* in `tests/grammar_lab/` (Phase 3): the same `.args`/`.expected`/`.exit` format as the CLI tests, but run against `tools/grammar_lab/grammar_lab.exe`. If that program was not built, this counts as one FAIL.

**Functions.** `report_result NAME STATUS DETAIL_FILE` prints the result and updates the counters. `compare_output NAME EXPECTED ACTUAL WANT_EXIT GOT_EXIT` compares the output (ignoring `\r`, because Windows writes `\r\n`) and the exact exit code. `run_args_tests DIR PROGRAM` runs `PROGRAM` once per `DIR/*.args` file; it is used for both `tests/cli` (with `trqc.exe`) and `tests/grammar_lab` (with `grammar_lab.exe`).
**Time limit.** Every run of `trqc` goes through `timeout 10` (MSYS2 coreutils). A hang is killed and reported as a FAIL with exit code 124, so it can't block the suite.
**Design choices.** It is written in plain bash, with no `diff`, because MSYS2's base install doesn't include one and the project allows no extra tools. When output differs it prints the whole expected and actual output. In Phase 1 we checked that it really fails: a tampered expectation, a wrong exit code (including an "invalid" program exiting 2 instead of 1) and a missing expectation file were each reported as FAIL, with runner exit status 1.
**Output ordering.** Tests capture stdout and stderr together. From Phase 2 on, every diagnostic is written only after `fflush(stdout)`, so program output and error messages appear in the golden files in the order they happened.

### 4.4 `src/util.c`, `src/util.h` — memory helpers and growable strings
**Purpose.** Small helpers used by every phase, so that no other file has to check for allocation failure itself.
**Key data structures.** `StrBuf`: `data` holds the characters, always followed by `'\0'`; `length` is the number of characters; `capacity` is the number of bytes allocated.
**Key functions.**
| Function | What it does |
|---|---|
| `xmalloc`, `xcalloc`, `xrealloc`, `xstrdup` | Like `malloc`/`calloc`/`realloc`/`strdup`, but if memory runs out they print `trqc: fatal: out of memory` and exit with code 2. They never return `NULL`. Exit code 2 is intentional: running out of memory is a failure of the compiler's environment, not an error in the user's program (code 1). |
| `strbuf_init(buf)` | Starts an empty buffer with 32 bytes. |
| `strbuf_push(buf, c)` | Appends one character, doubling the capacity when the buffer is full (amortized O(1)). |
| `strbuf_clear(buf)` | Empties the buffer but keeps its memory. |
| `strbuf_copy(buf)` | Returns a new heap copy of the contents. |
| `strbuf_free(buf)` | Releases the memory. |

### 4.5 `src/diag.c`, `src/diag.h` — diagnostics
**Purpose.** The one place that prints compile and runtime errors, in the required format `file:line:col: error[PHASE]: message`, and counts them.
**Key data structures.** `DiagPhase` (enum): `PHASE_LEX`, `PHASE_SYN`, `PHASE_SEM`, `PHASE_RUN`. Exit-code enum (`EXIT_OK` … `EXIT_RUNTIME_ERROR`). `DIAG_MAX_ERRORS` = 100.
**Key functions.**
| Function | What it does |
|---|---|
| `diag_set_file(name)` | Sets the file name shown in every message (the path as typed by the user). |
| `diag_error(phase, line, col, format, ...)` | Calls `fflush(stdout)` first, so output and errors stay in the right order, then prints one error with a printf-style message and counts it. On the 100th error it also prints `trqc: too many errors (100), stopping`. Any error after the 100th is ignored (not printed, not counted), so no phase can ever print more than 100. |
| `diag_error_count()` | Number of errors so far. `main.c` uses it to stop the pipeline after a phase that had errors. |
| `diag_limit_reached()` | True after 100 errors. The lexer then returns `EOF`; `scan_string` also checks it inside a string, so one string with hundreds of bad escapes stops at the cap. |

### 4.6 `src/token.h`, `src/token.c` — tokens
**Purpose.** Defines what the lexer produces and the parser consumes.
**Key data structures.**
- `TokenType` (enum): `TOK_EOF`; `TOK_IDENT`; four literal classes (`INT_LIT`, `FLOAT_LIT`, `CHAR_LIT`, `STRING_LIT`); 27 keyword classes `TOK_KW_RPM` … `TOK_KW_NOT` (contiguous, `TOK_KW_FIRST`..`TOK_KW_LAST`); 17 operator classes; 9 separator classes. That is 1 + 4 + 27 + 17 + 9 = 58 classes plus EOF (59 enum values before `TOK_COUNT`). A `_Static_assert` in `token.c` checks that the name table has exactly one entry per class.
- `Token` (struct): `type`; `lexeme` (the exact source text, heap string); `lexeme_length` (its length in bytes, needed because a literal may contain a raw NUL byte); `line`, `column` (where the token starts); `value` (a union: `int_value` for INT_LIT, `float_value` for FLOAT_LIT, `char_value` for CHAR_LIT); `string_value` and `string_length` (the decoded text of a STRING_LIT).

**Key functions.** `token_type_name(type)` returns the printable name, e.g. `"KW_STEER"`. `token_type_text(type)` (Phase 3) returns how the class is named in syntax-error messages, e.g. `"';'"`, `"'steer'"`, `"identifier"`, `"end of file"`; it reads the table `TOKEN_TEXTS[]`, which has its own `_Static_assert` (one entry per class). `token_print(token, out)` prints one `--tokens` line: position, class, lexeme, and the value for literals. It uses the private helper `print_lexeme`, which prints printable ASCII as is and every other byte (tab, CR, NUL, bytes >= 0x80) as `\xHH`, so the listing is always readable. `token_free(token)` frees the token's strings.

### 4.7 `src/lexer.c`, `src/lexer.h` — the scanner (Phase 2)
**Purpose.** Lexical analysis: reads the source through a two-buffer input scheme and turns it into tokens on demand. Each token class is recognized by a DFA, and every lexical error is reported and recovered from. The full theory, with regular expressions, state diagrams and real output, is in [phase2_lexer.md](phase2_lexer.md).
**Key data structures.**
- `struct Lexer` (opaque outside `lexer.c`): `file`; `buffer` (two halves of `LEXER_BUFFER_HALF` = 4096 bytes, each followed by a sentinel slot); `forward` (the next unread byte); `data_end` (where the file's data ends inside the last loaded half); `line`, `column` (position of `forward`); `lexeme` (a `StrBuf` with the token being scanned); `finished`.
- `RESERVED_WORDS[]`: the reserved-word table, 27 entries of (word, token type).

**Key functions.**
| Function | What it does | Course concept |
|---|---|---|
| `lexer_create(path)` / `lexer_destroy(lexer)` | Opens the file and loads half A. / Closes the file and frees everything. | — |
| `load_half(lexer, half)` | Reads up to 4096 bytes into one half and writes the sentinel after them. A short read sets `data_end`. If `fread` fails (`ferror`), it reports `error while reading the source file` as a LEX error. | input buffering |
| `peek_char(lexer)` | Returns the next byte without consuming it. When it meets a `'\0'`, it works out whether that is the end of a half (reload the other half), the end of input, or a real NUL byte. | sentinels |
| `advance_char(lexer)` | Consumes one byte, updates line:column, and appends the byte to the lexeme. | forward pointer |
| `skip_whitespace_and_comments`, `skip_block_comment` | Skip blanks, `# …` and `#[ … ]#`. An unterminated block comment is reported. | comment DFA |
| `lexer_next(lexer)` | The start state: skips blanks, then picks the DFA from the first character. It reports and skips illegal characters, and returns `EOF` at the end or after 100 errors. | DFA dispatch |
| `scan_identifier` | Identifier DFA, then the length check and the reserved-word lookup. | keywords as reserved tokens |
| `scan_number` | Number DFA for INT_LIT / FLOAT_LIT, with range checks and the malformed-number rule. | DFA, maximal munch |
| `scan_char`, `scan_string` | Literal DFAs with escape decoding, and errors for empty, multi-character, unterminated and invalid-escape literals. | DFA, error recovery |
| `scan_operator`, `one_or_two` | Operators and separators. `one_or_two` is the two-state DFA "X or X=". | maximal munch |
| `escape_value`, `report_bad_escape`, `shown_lexeme`, `make_token` | Helpers: the meaning of escapes, error text, building a token. | — |

**How it connects.** Input: the file path (from `main.c`). Output: one `Token` per `lexer_next` call. The parser (Phase 3) calls `lexer_next` whenever it needs the next lookahead token.
**Design choices.**
- **One character of lookahead is enough** (`peek_char`), so `forward` never moves back.
- **The lexeme is copied as it is scanned.** It goes into a `StrBuf` because a lexeme can be longer than one buffer half (long strings and comments).
- **Values are computed in the lexer**, so later phases never re-parse numbers.
- **Erroneous literals still produce a token** (with value 0), so scanning can continue and report every error in one run.
- **Buffer size is a compile-time setting.** `LEXER_BUFFER_HALF` can be overridden with `-DLEXER_BUFFER_HALF=n`. The suite passes with halves of 1, 2, 3, 4 and 7 bytes.

### 4.8 `src/ast.h`, `src/ast.c` — the abstract syntax tree (Phase 3)
**Purpose.** The data structure the parser builds and every later phase reads. An AST keeps the structure of the program and drops punctuation: `(`, `)`, `;`, braces and keywords are gone, and only what they mean is stored.
**Key data structures.**
- `BaseType` (enum): `TYPE_RPM`, `TYPE_FUEL`, `TYPE_CAR`, `TYPE_CONVOY`, `TYPE_IGNITION`, `TYPE_NEUTRAL`, and `TYPE_ERROR` (Phase 4: the type of an expression that contains an error; printed `<error>`).
- `Operator` (enum): binary operators `OP_ADD` … `OP_OR`; unary `OP_NEG`, `OP_NOT`; assignment operators `OP_ASSIGN` … `OP_MOD_ASSIGN`.
- `NodeKind` (enum): one kind per construct. Declarations: `PROGRAM`, `FUNC_DEF`, `PARAM`, `VAR_DECL`, `DECLARATOR`. Statements: `BLOCK`, `ASSIGN`, `CALL_STMT`, `IF`, `GEARBOX`, `GEAR_CLAUSE`, `FOR`, `WHILE`, `DO_WHILE`, `BREAK`, `CONTINUE`, `RETURN`, `HONK`, `REFUEL`. Expressions: `BINARY`, `UNARY`, `CAST`, `CALL`, `INDEX`, `VAR_REF`, `WIDEN` (Phase 4: an implicit rpm→fuel conversion inserted by semantic analysis; it uses `as.cast`), the five literal kinds, and `ERROR` (a placeholder after a syntax error).
- `NodeList`: a growable array of child pointers (`items`, `count`, `capacity`).
- `Node`: `kind`, `line`, `column`, and a union `as` with one struct per kind, e.g. `as.if_stmt{condition, then_block, else_branch}`, `as.declarator{name, init, is_array, array_size, has_init_list, init_list}`, `as.gearbox{subject, clauses, default_clause}`, `as.binary{op, left, right}`. An `else_branch` is either a `BLOCK` (`detour {…}`) or another `IF` (`detour steer …`). The position stored is the one most useful in later error messages: the name for functions, parameters, declarators and calls; the operator for assignments and binary/unary expressions; the keyword for statements.
- Attribute fields filled by Phase 4 ([phase4_semantics.md](phase4_semantics.md) §1): `is_typed`, `value_type`, `value_is_array` (the synthesized `type`), `has_constant` and `constant` (a `ConstValue` union: the folded value `val`), and `symbol` (the `Symbol` a name refers to, or the overload chosen for a call).

**Key functions.**
| Function | What it does | Course concept |
|---|---|---|
| `ast_new(kind, line, column)` | Allocates a zeroed node. | syntax-directed construction |
| `ast_list_push(list, node)` | Appends a child, doubling the array when full. | — |
| `ast_free(node)`, `free_list` | Frees a whole tree, children first (post-order). Accepts `NULL`. `free_list` frees every node of a `NodeList` and its array. | — |
| `ast_type_name`, `ast_operator_text` | `"rpm"`, `"+="` etc. for printing. | — |
| `ast_print(root, out)` | The `--ast` output: one line per node, indented 2 spaces per level, `role: ` before children that have a role (`condition:`, `then:`, `left:` …), and `@line:col` at the end. Uses the private helpers `print_node` (one `switch` case per kind), `print_list`, `print_head`, `print_position` and `print_escaped_char` (escapes in char/string literals are shown as `\n`, `\t` …). | AST |
| `print_annotations` | Phase 4: before `@line:col`, prints ` : type` (`[]` for an array), ` = val` for a folded constant, and the symbol: `[global N]`, `[local N]`, `[param N]` (storage slot) or the mangled name of the function a call resolved to. A `Widen` node prints as `Widen rpm -> fuel`. | annotated AST, attributes |

**Design choices.** A tagged union keeps every node the same type, so lists and the printer handle all kinds the same way. Floats print with `%g`, plus `.0` when the result looks like an integer, so `2.0` is not shown as `2`.

### 4.9 `src/parser.h`, `src/parser.c` — the parser (Phase 3)
**Purpose.** Syntax analysis: checks that the token stream matches the LL(1) grammar in `docs/grammar.bnf` PART C, builds the AST, can print a trace of every decision, and reports and recovers from syntax errors. Theory, traces and examples are in [phase3_parser.md](phase3_parser.md).
**Public API.** `Node *parse_program(Lexer *lexer, FILE *trace)`: parses the whole file; `trace` is `NULL` or the stream for `--parse-trace`. It always returns a tree (possibly with `ERROR` nodes); the caller checks `diag_error_count()`. `PARSER_MAX_NESTING` = 500.
**Key data structure.** `Parser` (private struct): `lexer`; `current` (the one lookahead token); `previous_type`, `previous_line`, `previous_end_column`, `previous_text` (the last consumed token, for "expected ';' after 'x'" and for recovery); `panicking` (panic-mode flag); `nesting` (depth counter); `consumed` (tokens consumed so far, to guarantee progress); `open_parens`, `in_for_header`, `in_init_list` (context used by recovery); `trace`, `trace_depth`.
**Key functions.**
| Function(s) | What it does | Course concept |
|---|---|---|
| `parse_program`, `parse_top_item`, `parse_func_def`, `parse_block`, `parse_stmt_list`, `parse_stmt` … `parse_refuel` | One function per non-terminal; its comment repeats the grammar rule. The lookahead token chooses the production. Rules of the form `<list> ::= <item> <list> \| ε` are written as loops. | recursive descent, LL(1) predictive parsing |
| `parse_stmt` | Chooses the statement kind from the first token (a `switch` on the predict sets). | predict sets |
| `parse_ident_stmt`, `parse_assign_stmt`, `parse_assignment_rest`, `assign_operator_of`, `parse_index_opt`, `parse_call_rest` | A statement that starts with an identifier is left-factored: after `IDENT`, `(` means call and `[` or an assignment operator means assignment. | left factoring |
| `parse_if` | `steer (c) {…}` then optional `detour {…}` or `detour steer …` (an else-if chain, nested `IF` nodes). Braces are mandatory, so there is no dangling else. | ambiguity removal |
| `parse_gearbox`, `parse_gear_clause`, `parse_idle_clause`, `parse_label`, `parse_clause_body` | `gearbox (e) { gear L: … idle: … }`. Labels are integers (optionally `-`) or chars. A `gear` after `idle:`, or a second `idle:`, is reported without panic and parsing continues. A statement outside any clause is reported as "expected 'mode', 'safe' or '}'" and skipped. A gearbox counts as one nesting level (`enter_nesting`), because its clauses hold statements without braces. | switch statement |
| `parse_for`, `parse_for_init`, `parse_while`, `parse_do_while`, `parse_jump`, `parse_return`, `parse_honk`, `parse_refuel` | The loop, jump and I/O statements. `parse_do_while` also repairs `rev stmt cruise (c);` (body without braces): one error, and the statement becomes the body. | phrase-level recovery |
| `parse_var_decl`, `parse_declarator`, `parse_type`, `type_of_token`, `parse_ret_type`, `parse_param`, `parse_params`, `parse_func_name` | Declarations, arrays (`[N]`, `= {…}`), parameters (`T a[]`), `ignite` as a function name. | — |
| `parse_expr`, `parse_binary(min_level)`, `find_binary_operator`, `parse_unary`, `parse_primary`, `make_literal`, `parse_expr_list`, `parse_condition` | Expressions by **precedence climbing**: `BINARY_OPERATORS[]` (searched by `find_binary_operator`) gives each operator a level (`or` 1, `and` 2, `== !=` 3, relational 4, `+ -` 5, `* / %` 6) and says whether it is non-associative. `parse_binary` loops while the next operator's level is ≥ `min_level` and parses the right side with level+1, so equal levels group to the left. A second comparison on a non-associative level is an error ("comparisons cannot be chained: … (use 'and' to combine them)"). | operator precedence, associativity, left-recursion removal |
| `consume`, `skip_token`, `check`, `check_type`, `is_type_token`, `starts_statement`, `starts_expression`, `ends_statement_list` | Token helpers. `consume` frees the old token, remembers its position for messages, counts parentheses and prints `match …` in the trace. | — |
| `error_unexpected`, `syntax_error_at`, `expect`, `expect_name` | Report `expected X, found Y` (texts from `token_type_text` and `describe_token`) as `error[SYN]` and set panic mode. `expect` also does **phrase-level** repair: a missing `;` at the end of a line, before `}` or at end of file, and a missing `)` before `{`, are reported and treated as present, without panic. | error detection, phrase-level recovery |
| `synchronize_statement`, `is_statement_sync_token`, `synchronize_clause`, `synchronize_top_level`, `skip_misplaced_clause`, `trace_recovery` | **Panic mode.** Skip tokens up to a synchronizing token (`;`, which is consumed; a keyword that starts a statement; `gear`, `idle`, `engine`; or `}`), skipping balanced `{…}` groups (and a `;` right after one), the rest of a broken `( … )` and array initializers. An `steer` right after `detour` is skipped too, so a broken else-if chain gives one error. Clause and top-level variants synchronize at `gear`/`idle` and at `engine`; at `engine` or end of file panic stays on, so enclosing blocks do not report their `}` again. `skip_misplaced_clause` handles a `gear`/`idle` clause inside a block (outside any gearbox): one error, then its statements are parsed as part of the block. If a statement consumed nothing, one token is skipped so the parser always makes progress. The trace shows "recovery: skipped N tokens, resuming at …". | panic-mode recovery |
| `enter_nesting`, `leave_nesting` | Count nesting depth (blocks, gearboxes, parentheses, unary operators, binary operators of a chain, else-if links, all together) and report "nesting too deep" past 500 levels, so a hostile input cannot overflow the C stack. | — |
| `trace_line`, `trace_vrule`, `trace_rule`, `trace_enter`, `trace_leave`, `trace_indent`, `shorten_lexeme`, `describe_token` | The `--parse-trace` output (indented production names and matched tokens; "accept" at the end) and the text of tokens in messages (cut after 24 characters). | derivation trace |

**How it connects.** Input: the lexer (tokens on demand). Output: the AST (`ast.h`) for Phase 4, plus SYN diagnostics.
**Design choices.** Hand-written recursive descent (interview answer), so each grammar rule is visible as one function. Expressions use precedence climbing instead of one function per level: it builds the same tree as the LL(1) rules `<or_expr>` … `<mul_tail>` (checked against a table-driven LL(1) recognizer on every test file), with less code. Recovery is designed so one mistake produces one message; the `syn_*` tests check this.

### 4.10 `tools/grammar_lab/grammar_lab.c` — parsing-theory tool (Phase 3)
**Purpose.** A separate program for the bottom-up and table-driven parsing theory that the brief requires but our hand-written compiler does not use. It reads a grammar in the notation of `docs/grammar.bnf` and prints FIRST/FOLLOW sets, the LL(1) table, LR(0)/SLR(1)/CLR(1)/LALR(1) automata and tables, a shift-reduce parse trace and operator-precedence relations and traces.
**Usage.** `grammar_lab <grammar-file> [--section NAME] [--first-follow] [--ll1] [--lr0] [--slr] [--clr] [--lalr] [--parse "words" [--with lr0|slr|clr|lalr]] [--opp] [--opp-parse "words"] [--all]`. `--section NAME` reads only the lines between `// BEGIN NAME` and `// END NAME`, so the same `grammar.bnf` file gives the original grammar (`ORIGINAL`) and the LL(1) grammar (`LL1`). Exit code 0 ok, 1 the parse input was rejected, 2 usage or grammar error.
**Key data structures.** `Grammar` (symbols, productions with production 0 = `S' ::= S`, terminal/non-terminal orders, `nullable`, `first`, `follow` as bit tables); `Item` (production, dot, lookahead); `ItemSet` (sorted items plus `next[symbol]`, the GOTO edges); `Automaton` (the list of states); `LrTable`/`Cell`/`Action` (ACTION entries, more than one in a cell = conflict); `Precedence` (LEADING, TRAILING and the relation table).
**Key functions.**
| Function(s) | What it does | Course concept |
|---|---|---|
| `read_grammar_text`, `next_grammar_token`, `parse_grammar`, `intern_symbol`, `is_terminal`, `print_production`, `print_productions` | Read the file (or one section) and build the grammar; a name that is too long is an error, not cut. | — |
| `compute_first`, `first_of_sequence`, `compute_follow`, `print_terminal_set`, `print_first_follow` | Fixed-point computation of nullable, FIRST and FOLLOW. | FIRST/FOLLOW |
| `print_ll1_table` | Fills `M[A, t]` from the predict sets and flags cells with two productions. | LL(1) table |
| `closure`, `goto_set`, `build_automaton`, `add_state`, `item_set_add`, `item_set_contains`, `item_sets_equal`, `compare_items`, `item_set_free`, `free_automaton`, `print_item_sets` | The canonical collection of LR(0) items, or of LR(1) items when lookaheads are used. | LR(0) / LR(1) items |
| `merge_cores`, `same_core` | Merges CLR(1) states with the same core into LALR(1) states. | LALR(1) |
| `build_lr_table`, `table_cell`, `add_action`, `format_cell`, `print_lr_table` | ACTION/GOTO tables. LR(0) reduces on every terminal, SLR(1) on FOLLOW(A), CLR(1)/LALR(1) on the item's lookahead. Conflicts are counted and shown. | LR(0), SLR(1), CLR(1), LALR(1) |
| `read_input`, `format_input`, `shift_reduce_trace` | Stack / input / action trace of a shift-reduce parse. On a conflict it prefers shift (as yacc does). Every push onto the stack (shift and reduce) is bounds-checked (`PARSE_STACK_SIZE`), and `MAX_PARSE_STEPS` stops a table that loops. | shift-reduce parsing, handles |
| `check_operator_grammar`, `compute_leading_trailing`, `compute_relations`, `print_operator_precedence`, `relation_text`, `operator_precedence_trace` | Checks the grammar is an operator grammar, computes LEADING/TRAILING and the ⋖ ≐ ⋗ relations, and runs an operator-precedence parse. | operator-precedence parsing |
| `fatal`, `print_usage`, `main` | Errors (exit 2, after flushing stdout), help text, command handling. | — |

**Grammars.** `expr.bnf` is the classic E/T/F expression grammar (LR(0) has conflicts; SLR, CLR and LALR do not). `steer_detour.bnf` is TORQUE's braced if/else (no conflicts). `dangling_else.bnf` is if/else without braces (one shift-reduce conflict in every table, the dangling else). All results are in [phase3_parser.md](phase3_parser.md) §2–§6.

### 4.11 `src/symtab.h`, `src/symtab.c` — the symbol table (Phase 4)
**Purpose.** Records every name the program declares (variables, constants, parameters, functions) together with its type, scope and storage place, so semantic analysis can answer "what does this name mean here?", and later phases know where each variable lives. Theory and examples: [phase4_semantics.md](phase4_semantics.md) §6.
**Key data structures.**
- `SymbolKind` (enum): `SYM_GLOBAL`, `SYM_LOCAL`, `SYM_PARAM`, `SYM_FUNCTION`.
- `Symbol` (struct): `name`, `kind`, `type` (a variable's element type or a function's return type), `is_array`, `array_size` (0 for an array parameter), `is_bolted`, `scope_id`, `scope_level` (0 global, 1 function, 2+ blocks), `offset` (globals: slot in the global area; parameters and locals: frame slot), `line`/`column`. Functions only: `param_count`, `param_types`, `param_is_array`, `mangled_name`, `frame_size`, `definition` (the `FUNC_DEF` node). `next_in_scope` links the symbols of one scope in declaration order.
- `Scope` (struct): `id` (0 = global, then in order of creation), `level`, `description` (e.g. `function ignite()`, `steer block @5:9`), `parent`, and the `first`/`last` symbol of its list.
- `SymbolTable` (private struct): `scopes` (every scope ever opened; closed scopes are kept so `--symbols` can print them), `current`, `functions` (every function overload, in declaration order), `global_count`.

**Key functions.**
| Function | What it does | Course concept |
|---|---|---|
| `symtab_create`, `symtab_destroy`, `free_symbol` | Create the table with the global scope (id 0); free every scope and symbol. | — |
| `symtab_open_scope`, `symtab_close_scope`, `symtab_current_scope` | Push a scope nested in the current one / make the parent current again. | scope management (scope stack/tree) |
| `symtab_declare`, `scope_append` | Add a variable/parameter to the current scope; a global gets the next global slot. The caller checks redeclaration first. | symbol table insertion |
| `symtab_lookup`, `find_in_scope` | Look a name up from the current scope outwards to the global scope, so an inner declaration hides an outer one. Functions are skipped (they have their own namespace). | static scoping, lookup |
| `symtab_lookup_current` | Look only in the current scope (used for "already declared in this scope"). | redeclaration check |
| `symtab_declare_function`, `mangle`, `symtab_type_code` | Add a function overload to the global scope and give it a unique name `name$codes`, one letter per parameter: `r f c v i` (rpm fuel car convoy ignition), upper case for an array, e.g. `average$rr`, `first$R`, `ignite$`. | overloading, name mangling |
| `symtab_function_count`, `symtab_function_at`, `symtab_all_function_count`, `symtab_all_function_at`, `symtab_global_count` | Access functions by name (the overload candidates) or all of them, and the number of global slots (for later phases). | — |
| `symtab_print`, `kind_name`, `format_type` | The `--symbols` output: one block per scope (id, description, level, parent) with one row per symbol: name, kind (`global var`, `local const`, `param`, `function` …), type (`rpm[5]`, `rpm[]` for an array parameter, `(rpm, rpm) -> rpm` for a function), storage (`global N`, `frame N`, or a function's mangled name, with its frame size at the end of the row) and declaration position. | symbol table |

**Design choices.** A tree of scopes (each with a parent pointer) instead of a stack that is popped and thrown away, so the whole table can be printed after the analysis and the later phases can still read each symbol. Each local gets its own frame slot (no slot reuse between sibling blocks): simpler to explain, and frames are small.

### 4.12 `src/semantic.h`, `src/semantic.c` — semantic analysis (Phase 4)
**Purpose.** Checks everything the grammar cannot express: names declared before use and not declared twice, types of every expression, conversions, function calls and overloads, return paths, `bolted` constants, gearbox labels, `brake`/`bypass` placement and the entry point. It annotates the AST (type, constant value, symbol) and inserts `Widen` nodes for implicit rpm→fuel conversions. Theory, SDD/SDT tables and worked examples: [phase4_semantics.md](phase4_semantics.md).
**Public API.** `SymbolTable *semantic_analyze(Node *program)`: always returns the table; errors are reported as `error[SEM]` and counted by `diag`.
**Key data structure.** `Checker` (private): `table`, `function` (the function whose body is being checked), `loop_depth` (for `brake`/`bypass`), `next_slot` (next free frame slot).
**Passes.** 1a: every function signature (`collect_function`), so a function can be called before its definition and two functions can call each other. 1b: every global variable. 2: every function body (`check_function`).

**Key functions.**
| Function(s) | What it does | Course concept |
|---|---|---|
| `semantic_analyze` | Runs the three passes; reports a missing `ignite`. | multi-pass analysis |
| `collect_function` | Registers one overload; reports a second definition with the same parameter types, and an `ignite` with the wrong signature (which is not registered). | overloading |
| `check_function` | Opens the function scope, declares the parameters (frame slots 0, 1, …), checks the body, and reports a non-`neutral` function that can end without `exhaust`. Stores `frame_size`. | return type validation |
| `check_stmt`, `check_stmt_list`, `check_block` | One case per statement kind. Each returns 1 if the statement always returns (a `exhaust`, an `steer` whose every branch including a final `detour` returns, a gearbox with a `idle` clause whose every clause returns; loops never count). Blocks open a scope. | return-path analysis, scopes |
| `check_var_decl`, `check_declarator`, `check_initializer`, `is_literal_initializer`, `check_not_redeclared`, `check_not_function_name` | Declarations. The declared type and `bolted` flag are passed down to each declarator (inherited attributes). The name is declared after its initializer is checked, so `rpm x = x;` refers to an outer `x`. Errors: redeclaration, name of a function, locked array, locked without value, array size < 1, too many initializers, non-literal global initializer, wrong initializer type. | L-attributed definition, redeclaration |
| `check_expr` | Dispatches on the expression kind; every case sets the node's type (and value, if constant). | S-attributed definition |
| `check_literal`, `check_var_ref`, `resolve_variable`, `check_index` | Leaves: literal types and values; variable lookup ("not declared", "is a function, not a variable"); array indexing (index must be rpm, the name must be an array). | undeclared names |
| `check_unary`, `check_binary`, `fold_binary`, `fold_rpm` | Operator type rules (spec §4–§5): arithmetic on rpm/fuel (mixed → fuel, the rpm side gets a `Widen`), `%` on rpm only, `+` also joins two convoys, comparisons, `==`/`!=` on equal types, `and`/`or`/`not` on ignition. Constant operands are folded with the run-time semantics: 32-bit wrap-around, truncating division, no folding of a division by zero (that is a run-time error). | type checking, constant folding (val attribute) |
| `check_cast` | Explicit conversions allowed by spec §5.3 (`rpm(…)`, `fuel(…)`, `car(…)`); others are "cannot convert X to Y". Constant casts are folded when the value is in range. | type conversion |
| `check_call`, `call_cost`, `format_call` | Arguments are checked first. Then overload resolution: each candidate with the right argument count gets a cost (0 per exact match, 1 per rpm→fuel widening, impossible otherwise); the unique cheapest wins, a tie is "ambiguous call". Errors: not declared, a variable called, wrong argument count, no match, a `neutral` function used as a value. The chosen overload is stored in `node->symbol`. | argument validation, overload resolution |
| `check_assign`, `check_target`, `binary_of_assign` | `x = e` and `x op= e`: target must be a non-bolted scalar or array element; the value must be assignable (equal type, or rpm into fuel); for `op=` the result of `x op e` must fit in `x`. | type checking |
| `check_if`, `check_gearbox`, `check_clause`, `check_for`, `check_loop`, `check_return` | Conditions must be `ignition`; gearbox value rpm or car, labels of the same type and not duplicated; `laps` header has its own scope; `exhaust` with/without value must match the return type. | type checking |
| `check_value`, `check_condition`, `assignable`, `widen_if_needed`, `escape_char`, `set_type`, `set_constant_int`, `set_constant_float`, `set_constant_bool`, `constant_as_double`, `is_numeric`, `type_text`, `semantic_error` | Helpers: a whole array where a value is needed is an error; assignment compatibility; insert a `Widen` node; record attributes; print `error[SEM]` at a node's position. | — |

**Error cascades.** An expression with an error gets the type `TYPE_ERROR`, which every enclosing check accepts without a new message, so one mistake gives one error (test `sem_no_cascade`). After 100 errors `diag` prints no more messages; the analysis still finishes and the pipeline stops after it (test `sem_error_cap`).

### 4.13 `src/dag.h`, `src/dag.c` — DAGs for expressions (Phase 4)
**Purpose.** The `--dag` output: for every statement, the directed acyclic graph of its expressions, in which a repeated subexpression is one shared node. Theory: [phase4_semantics.md](phase4_semantics.md) §11. Phase 6 uses the same idea (value numbering) on basic blocks.
**Public API.** `void dag_print_program(const Node *program, FILE *out)` (Phase 4: DAGs of the source expressions) and `void dag_print_blocks(const TacProgram *tac, FILE *out)` (Phase 6: one DAG per basic block of the TAC).
**Key data structures.** `DagNode`: `label` (operator, variable or constant text, `call f`), `identity` (the variable's `Symbol`, so two variables with the same name in different scopes stay different), `children` (node ids), `uses` (number of parents and roots), `shareable` (0 for calls). `Dag`: the node array, `tree_nodes` (how many AST nodes the statement's expressions have) and `roots` (text saying what the statement does with the nodes).
**Key functions.**
| Function | What it does | Course concept |
|---|---|---|
| `find_or_add`, `same_literal` | Value numbering: before creating a node, search for one with the same label, identity (variable, or constant compared by value) and children; if found, return it (shared). Calls are never shared, because a call can have side effects. | DAG construction, value numbering |
| `build` | Builds the DAG of one expression bottom-up (children first) and counts its tree nodes. After a call node, every node that reads a global or an array element is no longer shared (the call may change them). | DAG |
| `literal_text` | The text of a constant leaf. | — |
| `add_root`, `add_target`, `add_expression_root` | Record what the statement does with its DAG (`x = n5`, `steer condition n3`, `honk n1, n4`); an array index in a target joins the DAG. | — |
| `print_dag`, `dag_statement`, `dag_statement_list`, `dag_free` | Print `nN label children (shared: used K times)`, the root line and "X tree nodes -> Y DAG nodes"; walk nested statements. | — |
| `dag_print_blocks` and its helpers (`block_symbol`, `block_attach`, `block_operation`, `block_effect`, `block_instruction`, `block_print`) | Phase 6. For each basic block of each function, builds the block DAG of Aho et al. §8.5: a leaf `a0` for the value of `a` at block entry (a global read again after a call gets a new leaf `g1`, because the callee may have changed it) and one for each constant; one node per distinct (operator, children); each name attached to the node that holds its value (`<-` in the listing). Side effects (print, call, array store, read, jumps) are listed in order. Ends with "N instructions -> K operator nodes (R common subexpressions reused)". | DAG of a basic block, local CSE |

### 4.14 `src/tac.h`, `src/tac.c` — three-address code (Phase 5)
**Purpose.** Translates the annotated AST of Phase 4 into three-address code: a list of quadruples per function, with at most one operator per instruction. `--tac` prints it. Phase 6 optimizes these lists and Phase 7 translates them into VM code. Every construct, with real output: [phase5_tac.md](phase5_tac.md).

**Key data structures.**
- `OperandKind` / `Operand`: `kind` is one of `OPD_NONE`, `OPD_TEMP` (`t<number>`), `OPD_VAR` (a variable's `Symbol`), `OPD_CONST` (`value`, or `string_index` into the string pool for a convoy), `OPD_LABEL` (`L<number>`), `OPD_FUNC` (a function's `Symbol`, printed by its mangled name). `type` is the value's base type and `is_array` marks a whole array passed as an argument.
- `TacOp`: the instruction set — copy, arithmetic, `concat`, comparisons, `minus`, `not`, the conversions `i2f f2i c2i i2c`, `=[]` / `[]=` / `array`, `label`, `goto`, `if<` … `if!=`, `if`, `ifFalse`, `param`, `call`, `return`, `print`, `println`, `read`, and `nop` (only used by Phase 6 for a deleted instruction).
- `TacInstr`: the quadruple `op`, `arg1`, `arg2`, `result`, plus the source `line` and `column` (the VM uses them for run-time error messages).
- `TacFunction`: `name` (mangled, or `$start`), `symbol`, the growable `code` array (`count`, `capacity`), `temp_count`, `param_count`, `frame_size` (from Phase 4), and `renamed`: variables that must print as `name#scope` because another variable of the function has the same name.
- `TacProgram`: `functions` (`functions[0]` is `$start`, which sets the globals and calls `ignite`), `label_count`, the convoy string pool (`strings`, `string_lengths`, `string_count`) and `global_count`.
- `Gen` (private): the function being generated and the current loop's `break_label` / `continue_label`.

**Key functions.**
| Function | What it does | Course concept |
|---|---|---|
| `tac_generate` | Creates `$start` (the code of each global declaration in source order, then `call ignite$, 0`), then one TAC function per function definition. | SDT over the whole program |
| `gen_expr` | Returns the operand holding an expression's value (`E.addr`) and emits the code computing it (`E.code`): constants and variables are used directly, every operator gets a new temporary, a condition used as a value is computed with `gen_bool_value`. | TAC for expressions |
| `gen_cond` | Emits jumping code for a ignition expression with the labels `B.true` / `B.false` (0 = fall through): `and`/`or` short-circuit, `not` swaps the labels, a comparison becomes one `if relop` jump. A fuel comparison is never inverted (NaN). | Short-circuit (jumping) code for booleans |
| `jump_op` | The `if relop` instruction for a comparison operator, inverted when asked. | — |
| `gen_bool_value` | `t = on` / `t = off` around a `gen_cond`, for `and`/`or`/`not` whose value is stored or printed. | Boolean values from jumping code |
| `emit_assign` | `x = value`; if `value` is the temporary the last instruction just made, that instruction writes `x` directly (`x = a + b`). | — |
| `contains_call`, `stabilize` | Left-to-right evaluation with side effects: a global read before a later call is copied into a temporary first, so the call cannot change it. | Evaluation order |
| `gen_call` | Evaluates the arguments left to right, then emits one `param` each and `call f, n`. | Calling sequence |
| `gen_var_decl`, `default_value` | A declaration: `array a[n]` and indexed stores for arrays, else the initializer (widened) or the type's default. | TAC for declarations |
| `gen_assign`, `binary_of_assign` | `x = e`, `a[i] = e`, and `x op= e` as `x = x op e` (an array index is evaluated once). | — |
| `gen_if`, `gen_gearbox` | `steer`/`detour`: the condition's jumping code with `B.true` = fall through, so a rpm comparison becomes one inverted jump (a fuel one two jumps). `gearbox`: a compare chain (`if s == c goto Lk`, where `s` is the subject variable or the temporary holding its value), each clause ending with `goto Lend`. | IF-ELSE, SWITCH-CASE translation |
| `gen_for`, `gen_while`, `gen_do_while`, `gen_loop_body` | The three loop schemes; `gen_loop_body` sets `brake`/`bypass` targets and restores the outer loop's afterwards. | Loop translation, break/continue |
| `gen_honk`, `gen_refuel` | `honk`: evaluate every argument, then `print` each and `println`. `refuel`: `x = read type` (into a temporary first for an array element). | I/O |
| `gen_stmt`, `gen_stmt_list` | Dispatch on the statement kind; `exhaust e` becomes `return e`. | — |
| `tac_compute_names` | Finds variables of one function that share a name and marks them for the `name#scope` form. | — |
| `tac_format`, `tac_format_operand`, `tac_format_fuel`, `put_escaped`, `relop_text`, `tac_print_function`, `tac_print` | The printed form: `   n  readable-form   (op, arg1, arg2, result)`; constants as in source, with escapes. A fuel constant is printed with the fewest digits that read back as exactly the same double (`1.0000001`, `0.1`), so the listing shows the real value; a long convoy shows at most its first 24 characters (fewer when they need `\xNN` escapes) followed by `..."`. | Quadruples |
| `tac_emit`, `tac_temp`, `tac_label`, `tac_const_*`, `tac_compact`, `tac_is_jump`, `tac_defines_result`, `tac_operand_equal`, `tac_op_symbol` | Building blocks shared with Phases 6 and 7 (`tac_compact` removes `nop`s; `tac_op_symbol`'s table is checked against `TAC_OP_COUNT` at compile time with `_Static_assert`). | — |
| `internal_error` | Stops the compiler with "trqc: internal error" if an AST kind that semantic analysis rules out ever reaches `gen_expr`/`gen_stmt`, instead of emitting wrong code. | — |

**How it connects.** Input: the AST annotated by Phase 4 (types, symbols, chosen overloads, `Widen` nodes) and the symbol table (frame sizes, global slots). Output: a `TacProgram`.

**Limitations / design choices.** No optimization happens here (Phase 6). Temporaries are never reused. The gearbox is a compare chain, not a jump table (phase5_tac.md §6 explains why). A non-neutral function whose last statement is an `steer`/`detour` (or gearbox) that returns on every path ends with that statement's end label and no instruction after it: semantic analysis guarantees that point is never reached, so no `return` is emitted there.

### 4.15 `src/cfg.h`, `src/cfg.c` — basic blocks and the control-flow graph (Phase 6)
**Purpose.** Splits one TAC function into basic blocks and links them into a control-flow graph. The optimizer, the block DAGs and the code generator all use it. Theory and real output: [phase6_optimization.md](phase6_optimization.md) §2.
**Key data structures.** `BasicBlock`:
- `first`, `last`: the instruction range;
- `successors`, `predecessors`: block indices, with their counts;
- `jump_target`: the block a final jump goes to;
- `reachable`: whether the block can be reached from the entry.

`Cfg`: `function`, `blocks` (`blocks[0]` is the entry), `block_count`, and `block_of` (the block of every instruction).
**Key functions.**
| Function | What it does | Course concept |
|---|---|---|
| `cfg_build` | Leader algorithm: the first instruction; every label that a jump targets; every instruction after a jump or a `return`. Each block runs from a leader to the instruction before the next one. Then it adds edges: to the jump's target block, and to the next block when control can fall through. | Basic blocks, CFG |
| `add_edge` | Adds `from -> to` to both blocks' lists, once. | — |
| `mark_reachable` | Depth-first search from the entry block; sets `reachable`. | Reachability (unreachable code) |
| `cfg_print`, `print_block_list` | `--cfg`: every block with its instructions, predecessors and successors, then the graph in Mermaid notation (`B2 -->|jump| B4`). | — |
| `cfg_free` | Frees the CFG. | — |

**How it connects.** Input: a `TacFunction`. Output: a `Cfg` that points into it (the function must not change while the CFG is in use, so each pass rebuilds the CFG after it changes the code).

### 4.16 `src/optimizer.h`, `src/optimizer.c` — machine-independent optimization (Phase 6)
**Purpose.** Improves the TAC of each function with seven separate passes. Each pass can be switched on or off and logs every change it makes. `--opt-tac` prints the result, and `--opt-report` prints the original and the optimized code side by side with the log and a table per technique. One example per technique, with real output: [phase6_optimization.md](phase6_optimization.md).
**Key data structures.**
- `OptPass` (`PASS_FOLD` … `PASS_JUMPS`, `PASS_COUNT`).
- `OptOptions` (`enabled[]` per pass).
- `OptLog`: the `entries` (pass, function, text), `changes[]` and `removed[]` per pass, and `rounds`.
- Private:
  - `Opt`, the context of one pass run;
  - `Locations`, which numbers every temporary and scalar variable of a function (a hash table from `Symbol` to number) so that data-flow sets can be bit sets;
  - `Definition` (constprop), `Copy` (copyprop), and the expression table of CSE.

**Key functions.**
| Function | What it does | Course concept |
|---|---|---|
| `optimize_program` | For each function, runs the enabled passes in order, removes deleted instructions (`tac_compact`), and repeats until no pass changes anything (at most 50 rounds). | Pass ordering, fixed point |
| `opt_default_options`, `opt_parse_passes`, `opt_pass_name`, `opt_pass_title` | `--passes=all|none|fold,dce,…` (an empty or unknown list is rejected); the pass names and titles. | — |
| `pass_fold` (+ `evaluate`, `fold_rpm`, `simplify`) | Computes constant operations with the VM's exact rules (32-bit wrap-around, truncating division; never a division by zero). Applies algebraic identities (`x+0`, `x*1`, `x*0` for rpm, `s + ""`). A conditional jump on constants becomes `goto` or is removed. | Constant folding, algebraic simplification |
| `pass_constprop` | Reaching definitions over the whole CFG (iterative `in`/`out` bit sets; a call is a new definition of every global). A use whose reaching definitions all assign the same constant is replaced by it. | Global constant propagation, data-flow analysis |
| `pass_copyprop` (+ `kill_copies`, `kill_global_copies`) | Inside each block: after `b = a`, uses of `b` read `a` until either changes. | Copy propagation |
| `pass_cse` (+ `is_pure_value_op`, `is_commutative`, `operand_rank`) | Value numbering per block (the block DAG). An operation already computed, whose result is still held by a name, becomes a copy of that name. Commutative operands are ordered first, so `a+b` = `b+a`. | DAG-based CSE |
| `pass_dce` (+ `remove_unreachable`, `is_removable`) | Removes unreachable blocks. Then computes liveness over the CFG (`use`/`def`, backwards) and removes assignments whose value is never used, except ones that can fail at run time, global stores and calls. | Dead-code elimination, liveness |
| `pass_licm` (+ `is_safe_to_hoist`) | Dominators (iterative), back edges, natural loops. Instructions that cannot fail and whose operands do not change in the loop move into a new preheader before the loop header. | Loop optimization: loop-invariant code motion |
| `pass_jumps` (+ `label_follows`, `inverted_jump`) | `if c goto L1; goto L2; L1:` becomes `if not c goto L2`; jump to a jump goes to the final target; a jump to the next instruction and labels no jump uses are removed. A cycle of gotos is detected and left alone. | Jump optimization (flow of control) |
| `log_change`, `instr_text`, `make_copy`, `make_nop` | Record a change; rewrite an instruction as a copy or delete it (as `nop`). | — |
| `opt_print_report` | `--opt-report`: per function, the original and optimized TAC side by side and every change; then the table per technique (changes, instructions removed) and the total. | Original vs optimized comparison |

**Correctness rules** (top of `optimizer.c`): an instruction that can fail at run time is never removed or moved; a call may change every global; global stores are never removed; array elements are not tracked. The test runner checks that every program gives the same output with and without optimization.
**Limitations.** Copy propagation and CSE are local to a block. There is no strength reduction of induction variables. A function so large that its data-flow tables would need more than 16,000,000 bits is left unoptimized by those passes.

### 4.17 `src/vm.h`, `src/vm.c` — the TORQUE virtual machine (Phase 7)
**Purpose.** The target machine: its instruction set, the cost of each instruction, the printed form, and the interpreter that runs a program. Full description: [phase7_target.md](phase7_target.md) §1–§5 and §11.
**Key data structures.**
- `Value`: a tagged value (`ValueKind`: rpm, fuel, car, convoy, ignition, array, or none).
- `VmString`: an immutable convoy, linked so that the VM can free them all.
- `VmArray`: `length`, `elements`, `owner` (the frame that created it), and `next_owned`.
- `VmOp`: the instruction set, `LDC` … `HALT`.
- `VmInstr`: `op`, `dst`, `src_a`, `src_b`, `imm`, `type`, the source `line`/`column`, and `tac_index`.
- `VmFunction`: `name`, `code`, `param_count`, `slot_count`.
- `VmProgram`: `functions` (`[0]` is `$start`), the constant pool, the convoy constants, and `global_count`.
- Private:
  - `Frame`: `function`, `pc`, `slots`, the arrays it owns, a serial number, and the result register;
  - `Machine`: the registers, the globals, the frame stack, the argument stack, and every convoy created.

**Key functions.**
| Function | What it does | Course concept |
|---|---|---|
| `vm_cost` | The cost of one instruction: 1, plus 1 per extra word; `MUL`/`FMUL` 2; `MULI` 3; `DIV`/`MOD`/`FDIV` 4; `ANEW` 3. | Instruction cost model |
| `vm_op_name`, `vm_format`, `vm_format_constant` | The printed form (`ADDI    R1, R0, #1`, `LD      R0, [fp+2]`). | — |
| `vm_add_constant`, `vm_add_string_constant`, `same_constant`, `vm_emit`, `vm_program_free` | Build the program: each constant is stored once in the pool; instructions are appended. | — |
| `vm_run` | Creates the machine, pushes a frame for `$start`, and calls `step` until the frame stack is empty or an error stops the program. Flushes output, frees every frame, array and convoy, and returns 0 or 3. | Simulated execution |
| `step` | Fetch–execute of one instruction: arithmetic with 32-bit wrap-around (`int_arithmetic`, `wrap`), comparisons (`compare`, which handles NaN), conversions with range checks, jumps, arrays (`check_index`), calls (`push_frame`), returns (`pop_frame`), and I/O. If `pc` runs past the end of a function, that counts as a return. | Target machine semantics |
| `push_frame`, `pop_frame` | Calling convention: the last `n` arguments become slots `0…n-1` of a new frame. Stack overflow after 1000 active TORQUE calls. Returning frees the frame and the arrays it owns. | Activation records |
| `new_array`, `free_arrays`, `default_value`, `make_string` | Arrays (reset in place when a loop declares the same array again) and convoys. | Run-time memory |
| `print_value` | The `honk` formats of LANGUAGE_SPEC §7.9 (`%.6g` for fuel, with `.0` added to a whole number; `inf`, `-inf`, `nan`). | — |
| `read_value`, `read_word`, `skip_whitespace`, `parse_rpm`, `parse_fuel` | `refuel` (LANGUAGE_SPEC §7.10): one whitespace-separated word per rpm/fuel/car/ignition value; a convoy skips leading whitespace and reads the rest of the line. Bad input or end of input is a runtime error. | — |
| `runtime_error` | Flushes stdout, prints `file:line:col: error[RUN]: …`, and stops the machine. | Runtime error handling |

**Limitations.** No `--trace` (it is optional in PHASE_PLAN). The code generator never emits `HALT`.

### 4.18 `src/regalloc.h`, `src/regalloc.c` — register allocation (Phase 7)
**Purpose.** The register bookkeeping of the simple code generator (Aho et al. §8.6), used by `codegen.c` inside one basic block. Theory and a spilling example: [phase7_target.md](phase7_target.md) §7.
**Key data structures.**
- `RaValue`, the address descriptor of one variable, temporary or constant:
  - `home`: frame slot, global slot or constant;
  - `slot`;
  - `registers`: a bit mask of the registers holding it;
  - `in_memory`: whether the home is up to date;
  - `next_use`, `live_out`;
  - for the report: `ever` (every register it was given) and `spilled`.
- `RegAlloc`: the values, and the register descriptor `holds[r]` (the values in each register). It also has the output function, the source position to put on emitted instructions, and the counters `loads`, `stores` and `spills`.
- `TextList`: a growable list of report lines.

**Key functions.**
| Function | What it does | Course concept |
|---|---|---|
| `ra_use` | getReg for an operand: a register that already holds it, or a chosen register loaded with `LD`/`LDG`/`LDC`. | getReg, address descriptor |
| `ra_result` | getReg for a result. | getReg |
| `choose_register` | The rules: an empty register; a register whose values are all safe to drop (`safe_to_drop`: a constant, in memory, in another register, or dead); otherwise spill the register whose values are used farthest in the future (a value with no further use in the block counts as farthest). Spills are stored (`store`) and logged. | Register allocation with spilling, next use |
| `ra_define`, `ra_define_copy` | Update the descriptors after `x = …` (the register holds only `x`, which is dirty) and after `x = y` (the register holds both). | Register descriptor |
| `ra_store_needed` | Stores every dirty value that is used later or live after the block (only globals, before a `RET`). | Block boundary, calls |
| `ra_clear`, `ra_forget_value`, `evict`, `hold`, `unhold` | Empty all registers (after a call, at a block end); drop register copies of a value. | — |
| `text_list_add`, `text_list_free`, `ra_value_text`, `ra_init`, `ra_free` | Helpers. | — |

### 4.19 `src/codegen.h`, `src/codegen.c` — target code generation (Phase 7)
**Purpose.** Translates the optimized TAC into VM code, function by function and block by block, and prints the `--asm` report: the code with the cost of each instruction and the TAC it came from, the register allocation, spills, Sethi-Ullman orderings, the peephole log and the costs. Theory: [phase7_target.md](phase7_target.md) §6–§10.
**Key data structures.**
- `FunctionReport`:
  - the text lists `allocation`, `spills`, `ordering` and `peephole`;
  - `label_at` (the instruction index of every label);
  - the counts of loads, stores, spills, trees and reordered trees;
  - cost and instruction count before and after peephole.
- `CodegenReport`: one `FunctionReport` per function.
- Private: `Gen` (the state of one function), and `Trees` (Ershov numbers and tree structure for one block).

**Key functions.**
| Function | What it does | Course concept |
|---|---|---|
| `codegen_generate`, `generate_function` | For each function: `slot_count` = frame size + temporaries; `collect_values` gives every value a home; then each block is ordered and generated. A final `RET` is added if the code could run off the end. Then peephole runs, and jumps change from label numbers to addresses. | Code generation |
| `collect_values`, `value_of`, `uses_and_def`, `pool_index`, `variable_index`, `is_value_constant` | Value ids for variables, temporaries and constants (constants go to the constant pool); which values an instruction reads and writes; which temporaries are used in more than one block (`live_out`). | Address descriptors |
| `order_block`, `is_pure`, `child_of`, `ershov`, `emit_tree` | Finds the expression trees of a block (pure, single-use temporaries), labels each node with its Ershov number, and emits the child that needs more registers first. | DAG-based code generation, Sethi-Ullman |
| `generate_block`, `advance` | First sets which variables are live after the block (all of them, except that in a block ending with `return` only globals are). A backward scan then computes next-use information. Then each instruction is selected, and at the end of the block every needed value is stored. | Next-use information, liveness at block end |
| `select_instruction`, `arithmetic`, `branch`, `function_index`, `emit` | The pattern table: TAC → VM instructions, with `ADDI`/`SUBI`/`MULI` for a rpm constant operand, `CALL` with the result in `R0`, and registers stored before a call and cleared after it. | Instruction selection |
| `peephole`, `is_vm_jump`, `next_kept`, `is_jump_target` | Machine-dependent optimization: `MULI #2` → `ADD`; `MULI #1`/`ADDI #0`/`SUBI #0` → `MOV`; useless `MOV`; load after store; jump to jump; jump to next; unreachable code. | Peephole optimization |
| `function_cost` | Sum of `vm_cost` over a function. | Instruction cost |
| `codegen_print`, `print_list`, `codegen_report_free` | The `--asm` listing. | — |

**Limitations.** Register allocation is local to each basic block (no graph colouring). Only pure instructions that cannot fail are reordered.

---

## 5. One program, all phases
The sample program is `examples/sample3_functions_switch.trq` (42 lines: 34 lines of code, then an "Expected output" comment). It has recursion, an overload pair, a `gearbox`, `and`/`not`, and widening. Every stage can be shown on it, and each output is a golden test:

| Stage | Command | Expected output file |
|---|---|---|
| Tokens (Phase 2) | `.\trqc.exe examples\sample3_functions_switch.trq --tokens` | `tests/examples/sample3_functions_switch.tokens.out` |
| Parse trace (Phase 3) | `.\trqc.exe examples\sample3_functions_switch.trq --parse-trace` | (long; a short one is `tests/expected/parse_trace_demo.parse-trace.out`) |
| Annotated AST (Phases 3–4) | `.\trqc.exe examples\sample3_functions_switch.trq --ast` | `tests/examples/sample3_functions_switch.ast.out` |
| Symbol table (Phase 4) | `.\trqc.exe examples\sample3_functions_switch.trq --symbols` | `tests/examples/sample3_functions_switch.symbols.out` |
| Expression DAGs (Phase 4) | `.\trqc.exe examples\sample3_functions_switch.trq --dag` | `tests/examples/sample3_functions_switch.dag.out` |
| Three-address code (Phase 5) | `.\trqc.exe examples\sample3_functions_switch.trq --tac` | `tests/examples/sample3_functions_switch.tac.out` |
| Basic blocks, CFG (Phase 6) | `.\trqc.exe examples\sample3_functions_switch.trq --cfg` | `tests/examples/sample3_functions_switch.cfg.out` |
| Optimized TAC (Phase 6) | `.\trqc.exe examples\sample3_functions_switch.trq --opt-tac` | `tests/examples/sample3_functions_switch.opt-tac.out` |
| Original vs optimized (Phase 6) | `.\trqc.exe examples\sample3_functions_switch.trq --opt-report` | `tests/examples/sample3_functions_switch.opt-report.out` |
| VM code (Phase 7) | `.\trqc.exe examples\sample3_functions_switch.trq --asm` | `tests/examples/sample3_functions_switch.asm.out` |
| Output (Phase 7) | `.\trqc.exe examples\sample3_functions_switch.trq` | `tests/examples/sample3_functions_switch.default.out` |
| **All phases in one run** | `.\trqc.exe examples\sample3_functions_switch.trq --all-phases` | `tests/examples/sample3_functions_switch.all-phases.out` |

**Following `exhaust n * factorial(n - 1);` (line 6) through the phases:**
1. **Tokens.** `KW_EXHAUST`, `IDENT n`, `STAR`, `IDENT factorial`, `LPAREN`, `IDENT n`, `MINUS`, `INT_LIT 1`, `RPAREN`, `SEMICOLON`, each with its line:col (6:5 … 6:33).
2. **AST.** The subtree is `Return` → `Binary *`, with `left: VarRef n` and `right: Call factorial`, whose argument is `Binary -` (`n`, `1`). `*` is at the top because it is applied last.
3. **Symbol table.** `factorial` is a function `rpm(rpm)` with the mangled name `factorial$r`. `n` is parameter slot 0 of its scope.
4. **TAC.** The `steer (n <= 1)` condition becomes the inverted jump `if n > 1 goto L1`, then `return 1`. The recursive case is `t1 = n - 1`, `param t1`, `t2 = call factorial$r, 1`, `t3 = n * t2`, `return t3`.
5. **CFG.** `factorial$r` has 3 blocks: B1 (the test), B2 (`return 1`) and B3 (from `L1:`). Both B2 and B3 go to `exit`.
6. **Optimized TAC.** `factorial` has nothing to improve. In `ignite`, constant propagation finds that `grade` is always `'A'`, `started` always `on`, and `SIZE` always 3. Folding then turns the gearbox's first test into `goto L4` and removes the others, and the `steer` condition disappears. Dead-code elimination removes the unused assignments and the unreachable clause. 55 → 36 instructions in total.
7. **VM code.** `t1 = n - 1` becomes `SUBI R1, R0, #1` (an immediate operand). The call is `ARG R1; CALL R0, factorial$r, 1`. After the call, `n` is loaded again (`LD R1, [fp+0]`), because a callee may change every register. The function costs 21 (phase7_target.md §8).
8. **Output.** `120`, `7.5`, `6.59`, `Expert`, `Ready`: the "Expected output" comment of the file. It is the same with `--passes=none`.

---

## 6. Theory → code map
| BRIEF item | Where it is shown |
|---|---|
| Language name, keywords, identifiers, data types, operators, conditionals, loops, switch, functions, arrays, I/O, comments/delimiters | `docs/LANGUAGE_SPEC.md` §1–§9 (coverage table in §12) |
| Syntax and semantics of the language | `docs/LANGUAGE_SPEC.md` |
| Keywords, identifiers, literals, operators defined | `docs/LANGUAGE_SPEC.md` §2 (lexical token table §2.7) |
| Data types and constructs specified | `docs/LANGUAGE_SPEC.md` §3, §6–§8 |
| Formal grammar in BNF | `docs/grammar.bnf` PART A (original) and PART C (LL(1)) |
| Operator precedence and associativity | `docs/LANGUAGE_SPEC.md` §4.1; grammar levels in `docs/grammar.bnf` |
| Grammar ambiguities identified and resolved (incl. dangling-else) | `docs/phase1_design.md` §2 (dangling-else §2.4) |
| Left recursion elimination, left factoring (shown on our grammar) | `docs/grammar.bnf` PART B; `docs/phase3_parser.md` §3; loops in `parse_binary`, `parse_stmt_list`; `parse_ident_stmt` |
| FIRST/FOLLOW sets, LL(1) check | `docs/grammar.bnf` PART D; `docs/phase1_design.md` §3; `grammar_lab docs/grammar.bnf --section LL1 --first-follow --ll1` |
| Chomsky classification with justification | `docs/phase1_design.md` §4 |
| Compiler architecture | `docs/phase1_design.md` §5 |
| Regular expressions for every token class | `docs/phase2_lexer.md` §1 |
| Finite automata for token recognition | `docs/phase2_lexer.md` §2; `scan_identifier`, `scan_number`, `scan_char`, `scan_string`, `scan_operator` in `src/lexer.c` |
| Tokens and lexemes | `Token` in `src/token.h`; `trqc <file> --tokens` |
| Keywords reserved, identifiers, operators, literals recognized | `RESERVED_WORDS` + `scan_identifier` in `src/lexer.c`; `trqc tests/valid/lex_keywords.trq --tokens` |
| Input buffering (two buffers + sentinels) | `load_half`, `peek_char` in `src/lexer.c`; `docs/phase2_lexer.md` §4; `trqc tests/valid/lex_buffer_boundary.trq --tokens` |
| Lexical errors handled | `docs/phase2_lexer.md` §5; `trqc tests/invalid/lex_err_recovery.trq --tokens` |
| Recursive-descent parser | `src/parser.c` (one `parse_*` per non-terminal); `trqc <file> --parse-trace`; `docs/phase3_parser.md` §1 |
| LL(1) parsing table | `print_ll1_table` in `grammar_lab.c`; `docs/phase3_parser.md` §2 |
| Ambiguity, dangling else | `parse_if`; `tools/grammar_lab/dangling_else.bnf` vs `steer_detour.bnf`; `docs/phase3_parser.md` §4 |
| Operator-precedence parsing | `parse_binary` (precedence climbing); `grammar_lab … --opp --opp-parse`; `docs/phase3_parser.md` §5 |
| Shift-reduce, LR(0), SLR(1), CLR(1), LALR(1) | `build_automaton`, `build_lr_table`, `merge_cores`, `shift_reduce_trace` in `grammar_lab.c`; `docs/phase3_parser.md` §6 |
| Syntax errors detected and recovered | `expect`, `synchronize_*` in `src/parser.c`; `tests/invalid/syn_*`; `docs/phase3_parser.md` §7 |
| IF/ELSE, SWITCH, FOR, WHILE, DO-WHILE, functions parsed | `parse_if`, `parse_gearbox`, `parse_for`, `parse_while`, `parse_do_while`, `parse_func_def`; `docs/phase3_parser.md` §8 |
| AST | `src/ast.h`; `trqc <file> --ast` |
| AST, annotated with attributes | `src/ast.h` (`value_type`, `constant`, `symbol`), `print_annotations`; `trqc <file> --ast`; `docs/phase4_semantics.md` §1 |
| DAG | `src/dag.c` (`find_or_add`); `trqc tests/valid/sem_dag_demo.trq --dag`; `docs/phase4_semantics.md` §11 |
| SDD and SDT | `docs/phase4_semantics.md` §2–§3; one `check_*` function per rule in `src/semantic.c` |
| S-attributed definition, evaluation | `check_expr` and its cases (type and val synthesized); `trqc tests/valid/sem_attributes.trq --ast`; `docs/phase4_semantics.md` §4 |
| L-attributed definition, evaluation | `check_var_decl` → `check_declarator` (type and bolted inherited); `trqc tests/valid/sem_attributes.trq --ast`; `docs/phase4_semantics.md` §5 |
| Symbol tables and scope management | `src/symtab.c`; `trqc tests/valid/sem_scopes.trq --symbols`; `docs/phase4_semantics.md` §6 |
| Type checking, equivalence, conversion | `check_binary`, `check_cast`, `assignable`, `widen_if_needed`; `trqc tests/valid/sem_conversions.trq --ast`; `trqc tests/invalid/sem_types.trq --symbols`; `docs/phase4_semantics.md` §7 |
| Function argument and return validation | `check_call`, `check_return`, `check_function`; `tests/invalid/sem_functions.trq`; `trqc tests/valid/sem_return_paths.trq --ast`; `docs/phase4_semantics.md` §8 |
| Undeclared and redeclared names | `resolve_variable`, `check_not_redeclared`, `collect_function`; `trqc tests/invalid/sem_names.trq --symbols`; `docs/phase4_semantics.md` §9 |
| Overloading and polymorphism | `call_cost`, `check_call`, `mangle`; `trqc tests/valid/sem_overloading.trq --ast`; `docs/phase4_semantics.md` §8 |
| TAC for variable declarations | `gen_var_decl`, `tac_generate` (`$start`); `trqc tests/valid/tac_declarations.trq --tac`; `docs/phase5_tac.md` §3 |
| TAC for arithmetic expressions | `gen_expr`; `trqc tests/valid/tac_expressions.trq --tac`; `docs/phase5_tac.md` §4 |
| TAC for IF-ELSE and nested conditions | `gen_if`, `gen_cond` (short circuit); `trqc tests/valid/tac_conditions.trq --tac`; `docs/phase5_tac.md` §5 |
| TAC for SWITCH-CASE | `gen_gearbox` (compare chain); `trqc tests/valid/tac_gearbox.trq --tac`; `docs/phase5_tac.md` §6 |
| TAC for FOR, WHILE, DO-WHILE | `gen_for`, `gen_while`, `gen_do_while`; `trqc tests/valid/tac_loops.trq --tac`; `docs/phase5_tac.md` §7 |
| TAC for function definitions and calls | `tac_generate`, `gen_call`, `stabilize`; `trqc tests/valid/tac_functions.trq --tac`; `docs/phase5_tac.md` §8 |
| TAC for array operations | `gen_var_decl`, `gen_assign`, `gen_expr` (`=[]`); `trqc examples/10_arrays.trq --tac`; `docs/phase5_tac.md` §9 |
| Basic blocks, CFG | `cfg_build` (leader algorithm) in `src/cfg.c`; `trqc tests/valid/opt_licm.trq --cfg`; `docs/phase6_optimization.md` §2 |
| DAG-based optimization | `dag_print_blocks` in `src/dag.c`, `pass_cse` in `src/optimizer.c`; `trqc tests/valid/opt_cse.trq --dag`; `docs/phase6_optimization.md` §3, §7 |
| Constant folding | `pass_fold`, `evaluate`, `simplify`; `trqc tests/valid/opt_fold.trq --opt-report --passes=fold`; `docs/phase6_optimization.md` §4 |
| Constant propagation (global) | `pass_constprop` (reaching definitions); `trqc tests/valid/opt_constprop.trq --opt-report --passes=constprop`; §5 |
| Copy propagation | `pass_copyprop`; `trqc tests/valid/opt_copyprop.trq --opt-report --passes=copyprop`; §6 |
| Common subexpression elimination | `pass_cse`; `trqc tests/valid/opt_cse.trq --opt-report --passes=cse`; §7 |
| Dead-code elimination (global) | `pass_dce` (liveness, unreachable blocks); `trqc tests/valid/opt_dce.trq --opt-report --passes=dce`; §8 |
| Loop optimization | `pass_licm` (dominators, back edges, preheader); `trqc tests/valid/opt_licm.trq --opt-report --passes=licm`; §9 |
| Global optimization | `pass_constprop`, `pass_dce`, `pass_licm` (data flow over the CFG); §10 |
| Machine-dependent optimization | `peephole` in `src/codegen.c`; `trqc tests/valid/opt_peephole.trq --asm --passes=none`; §11 |
| Original vs optimized, per technique | `opt_print_report`; `trqc tests/valid/opt_fold.trq --opt-report`; §12; equivalence test in `tests/run_tests.sh` (§13) |
| Target instruction set, cost | `VmOp`, `vm_cost` in `src/vm.c`; `docs/phase7_target.md` §2–§5 |
| Instruction selection | `select_instruction` in `src/codegen.c`; `trqc examples/sample3_functions_switch.trq --asm`; `docs/phase7_target.md` §6 |
| Instruction cost calculation | `vm_cost`, `function_cost`; every `--asm` line and per-function total; §8 |
| Register allocation, registers for temporaries | `src/regalloc.c` (`choose_register`, descriptors); `trqc tests/valid/vm_registers.trq --asm --passes=none` (3 spills in `mix`); §7 |
| DAG-based code generation | `order_block`, `ershov`, `emit_tree`; `trqc tests/valid/vm_sethi_ullman.trq --asm`; §9 |
| Simulated target execution | `vm_run`, `step` in `src/vm.c`; `trqc examples/sample3_functions_switch.trq --run`; runtime errors `tests/invalid/run_*`; §11 |

---

## 7. Demo script
All phases. `gl` below means `.\tools\grammar_lab\grammar_lab.exe`.

| # | Command | What it shows |
|---|---|---|
| 1 | `make clean` then `make` | builds with `-Werror` and zero warnings |
| 1a | `.\trqc.exe examples\sample3_functions_switch.trq --all-phases` | the whole compiler in one run: every phase's output under its own heading, ending with the program's output |
| 2 | `make test` | all tests pass |
| 3 | `.\trqc.exe --help` | the CLI contract: one flag per compiler phase |
| 4 | open `docs/LANGUAGE_SPEC.md` §2.4, §4.1 | keywords; precedence table |
| 5 | open `docs/grammar.bnf` PART B and PART D | transformations to LL(1); 0 conflicts |
| 6 | open `docs/phase1_design.md` §2.4 | dangling-else and why TORQUE doesn't have it |
| 7 | open `examples/` | one program per mandatory construct |
| 8 | `.\trqc.exe examples\sample3_functions_switch.trq --tokens` | Phase 2: token stream with positions and literal values |
| 9 | `.\trqc.exe tests\valid\lex_keywords.trq --tokens` | all 27 keywords are reserved tokens; `rpmx`, `Rpm`, `STEER` are identifiers |
| 10 | `.\trqc.exe tests\valid\lex_operators.trq --tokens` | maximal munch: `>==` is `GE ASSIGN` |
| 11 | `.\trqc.exe tests\invalid\lex_err_recovery.trq --tokens` | five different lexical errors, `file:line:col: error[LEX]`, scanning continues, exit code 1 |
| 12 | open `docs/phase2_lexer.md` §2 and §4 | DFA diagrams; two-buffer sentinel scheme |
| 13 | `.\trqc.exe tests\valid\parse_trace_demo.trq --parse-trace` | Phase 3: recursive descent, every production chosen and token matched, then `accept` |
| 14 | `.\trqc.exe examples\sample3_functions_switch.trq --ast` | the AST: functions, if, gearbox, calls, precedence visible in the tree shape |
| 15 | `.\trqc.exe tests\valid\parse_expressions.trq --ast` | precedence and left associativity (`a - b - c` is `(a - b) - c`) |
| 16 | `.\trqc.exe tests\invalid\syn_missing_semicolon.trq --ast` | `error[SYN]`, phrase-level recovery: one message per mistake, exit code 1 |
| 17 | `.\trqc.exe tests\invalid\syn_trace_recovery.trq --parse-trace` | panic mode in the trace: "recovery: skipped N tokens, resuming at …" |
| 18 | `gl docs\grammar.bnf --section LL1 --first-follow --ll1` | FIRST/FOLLOW and the LL(1) table of TORQUE's grammar, 0 conflicts |
| 19 | `gl docs\grammar.bnf --section ORIGINAL --ll1` | the original grammar (before Phase 1 transformations) has LL(1) conflicts |
| 20 | `gl tools\grammar_lab\expr.bnf --lr0 --slr` | LR(0) items; LR(0) has conflicts, SLR(1) resolves them with FOLLOW |
| 21 | `gl tools\grammar_lab\expr.bnf --clr --lalr` | CLR(1) 30 states; LALR(1) merges them into 16 |
| 22 | `gl tools\grammar_lab\expr.bnf --parse "IDENT + IDENT * IDENT" --with slr` | shift-reduce trace: stack, input, action |
| 23 | `gl tools\grammar_lab\expr.bnf --opp --opp-parse "IDENT + IDENT * ( IDENT - IDENT )"` | operator-precedence relations and parse |
| 24 | `gl tools\grammar_lab\dangling_else.bnf --slr --parse "steer ( IDENT ) steer ( IDENT ) honk ; detour honk ;"` | the dangling-else shift-reduce conflict; shift is chosen, so `detour` binds to the inner `steer` |
| 25 | `.\trqc.exe tests\valid\sem_attributes.trq --ast` | Phase 4: S-attributed `type`/`val` (`(2 + 3) * 4.0 : fuel = 20.0`) and the inherited declared type (`Widen` on `2`) |
| 26 | `.\trqc.exe tests\valid\sem_scopes.trq --symbols` | the scope tree, shadowing, frame slots and global slots |
| 27 | `.\trqc.exe tests\valid\sem_overloading.trq --ast` | overload resolution: each call shows the chosen mangled name (`[scale$r]`, `[scale$f]`, `[first$R]`) |
| 28 | `.\trqc.exe tests\valid\sem_conversions.trq --ast` | implicit widening (`Widen rpm -> fuel`) and explicit casts |
| 29 | `.\trqc.exe tests\invalid\sem_types.trq --symbols` | type errors as `error[SEM]`, all reported, exit code 1 |
| 30 | `.\trqc.exe tests\invalid\sem_names.trq --symbols` | undeclared and redeclared names |
| 31 | `.\trqc.exe tests\invalid\sem_no_cascade.trq --symbols` | one mistake, one error: `<error>` type stops cascades |
| 32 | `.\trqc.exe tests\valid\sem_dag_demo.trq --dag` | DAG with shared common subexpressions, tree nodes vs DAG nodes |
| 33 | `.\trqc.exe tests\valid\tac_expressions.trq --tac` | Phase 5: quadruples, one operator per instruction, temporaries in left-to-right order, `i2f` widening |
| 34 | `.\trqc.exe tests\valid\tac_conditions.trq --tac` | if / if-else / else-if; short-circuit `and`/`or`/`not` as jumps; fuel comparison not inverted |
| 35 | `.\trqc.exe tests\valid\tac_gearbox.trq --tac` | gearbox as a compare chain; `brake` in a clause leaves the loop |
| 36 | `.\trqc.exe tests\valid\tac_loops.trq --tac` | for / while / do-while, `brake` and `bypass` targets |
| 37 | `.\trqc.exe tests\valid\tac_functions.trq --tac` | `param` / `call f, n` / `return`, overloads by mangled name, array by reference |
| 38 | `.\trqc.exe examples\10_arrays.trq --tac` | `array`, `=[]`, `[]=` |
| 39 | `.\trqc.exe tests\valid\opt_licm.trq --cfg` | Phase 6: leaders, basic blocks, predecessors/successors, Mermaid graph; the loop's back edge `B3 --> B2` |
| 40 | `.\trqc.exe tests\valid\opt_cse.trq --dag` | block DAG: `n4 + n2 n3 <- t1, t2, t3` (one node for three `x + y`) |
| 41 | `.\trqc.exe tests\valid\opt_fold.trq --opt-report --passes=fold` | constant folding alone (`2147483647 + 1` → `-2147483648`, `n * 1` → `n`) |
| 42 | `.\trqc.exe tests\valid\opt_constprop.trq --opt-report --passes=constprop` | global constant propagation across an if-else join |
| 43 | `.\trqc.exe tests\valid\opt_copyprop.trq --opt-report --passes=copyprop` | copy propagation, stopped when the source changes |
| 44 | `.\trqc.exe tests\valid\opt_cse.trq --opt-report --passes=cse` | CSE: `t2 = x + y` → `t2 = t1` |
| 45 | `.\trqc.exe tests\valid\opt_dce.trq --opt-report --passes=dce` | dead assignments and unreachable code removed |
| 46 | `.\trqc.exe tests\valid\opt_licm.trq --opt-report --passes=licm` | loop-invariant code moved to a preheader |
| 47 | `.\trqc.exe tests\valid\opt_jumps.trq --opt-report --passes=jumps` | jump optimization: reversed conditions, unused labels |
| 48 | `.\trqc.exe tests\valid\opt_fold.trq --opt-report` | all passes together: side-by-side TAC, every change, the table per technique |
| 49 | `.\trqc.exe tests\valid\vm_optimizer_traps.trq --run` and the same with `--passes=none` | the same output, optimized and unoptimized |
| 50 | `.\trqc.exe examples\sample3_functions_switch.trq --asm` | Phase 7: VM code with cost per instruction, the TAC each part came from, registers per value, cost per function |
| 51 | `.\trqc.exe tests\valid\vm_registers.trq --asm --passes=none` | spilling: ten live values, 8 registers, 3 spills in `mix` |
| 52 | `.\trqc.exe tests\valid\vm_sethi_ullman.trq --asm` (input from `tests\valid\vm_sethi_ullman.in`) | Sethi-Ullman: the subtree that needs 3 registers is evaluated first |
| 53 | `.\trqc.exe tests\valid\opt_peephole.trq --asm --passes=none` | peephole: `MULI #2` → `ADD`, `MULI #1` → `MOV` |
| 54 | `.\trqc.exe examples\sample3_functions_switch.trq` | the program runs on the VM: `120 7.5 6.59 Expert Ready` |
| 55 | `.\trqc.exe tests\invalid\run_div_zero.trq`, `run_index_bounds.trq`, `run_stack_overflow.trq` | runtime errors `error[RUN]` with position, exit code 3 |

---

## 8. Viva prep

### Phase 1 — language and grammar
1. **Why is TORQUE's grammar unambiguous for expressions?** It has one non-terminal per precedence level. Each level is built only from the next-higher-precedence level, so `a + b * c` has a single parse tree (phase1_design §2.1).
2. **How did you get left associativity after removing left recursion?** The `<add_tail>` rule is parsed by a loop that folds each new operand into the tree built so far, `left = Binary(op, left, right)`. That builds `((a-b)-c)` (§2.2). In attribute-grammar terms, the left operand is an inherited attribute of the tail.
3. **What is the dangling-else problem and how does TORQUE avoid it?** With optional braces, `if a if b s1 else s2` has two parse trees. TORQUE requires `{ }`, so `detour` can only follow the `}` of its own `steer`. Formally, `detour ∉ FOLLOW(<else_part>)` (§2.4).
4. **Why is `a < b < c` a syntax error?** Relational and equality levels are non-associative. `<rel_tail>` is not recursive, so only one comparison operator is allowed per level (§2.3).
5. **Show a left-factoring step from your grammar.** For example `<if_stmt>` (grammar.bnf B.2 rule 15) or the statement that starts with IDENT (rule 14): factor out IDENT, then `(` means call and `[`/assign-op means assignment.
6. **What makes a grammar LL(1)?** For every non-terminal, the predict sets of its alternatives are pairwise disjoint. This includes FOLLOW(A) for an alternative that can derive ε. We checked all 70 non-terminals: 0 conflicts (grammar.bnf PART D).
7. **Classify TORQUE on the Chomsky hierarchy.** Tokens are regular (Type 3), syntax is context-free (Type 2, LL(1)), and declare-before-use and type rules are context-sensitive, so they are checked in semantic analysis (§4).
8. **Why isn't the syntax regular?** Nested parentheses and blocks: `{ (ⁿ 1 )ⁿ }` is not regular by the pumping lemma, and intersecting TORQUE with a regular set produces it (§4.2).
9. **Why is `-5` not a single token?** Literals have no sign. `-` is unary or binary depending on its position, so the lexer never has to guess. The one exception, negative `gear` labels, is handled in the grammar as `"-" INT_LIT` (§2.5).
10. **Why is assignment a statement, not an expression?** It keeps the grammar LL(1), prevents the `=`/`==` mistake inside conditions, and fixes the evaluation order.

### Phase 2 — lexer
1. **Token vs lexeme vs pattern?** The pattern is the regular expression, e.g. `[0-9]+`. The lexeme is the matched text, e.g. `30`. The token is the class plus attributes: `INT_LIT`, value 30, at 5:21.
2. **How are keywords kept out of identifiers?** One DFA reads the whole word `[A-Za-z][A-Za-z0-9_]*`, then `scan_identifier` looks it up in `RESERVED_WORDS`. If found, it becomes the keyword token. This way the DFA stays small, and `rpmx` is still one identifier because of longest match.
3. **Explain the two-buffer scheme and why sentinels help.** There are two 4096-byte halves, each followed by a `'\0'` sentinel. Normally `peek_char` does a single comparison per character. Only on `'\0'` does it check whether it hit the end of a half (reload the other half), the real end (`data_end`), or a NUL byte in the source.
4. **How do you test the buffering?** `lex_buffer_boundary` is ~17 KB (17022 bytes), with a 5000-character string and a 6000-character comment that cross the halves. The whole suite also passes with the lexer built using 1-, 2-, 3-, 4- and 7-byte halves.
5. **Why copy the lexeme into a StrBuf rather than use lexemeBegin/forward pointers?** A lexeme can be longer than a buffer half. With pointers, the start of the lexeme would be overwritten by the reload.
6. **What is maximal munch? Give examples.** Always take the longest lexeme that can form a token: `>=` rather than `>` then `=`; `+=`; `rpmx`. In `one_or_two`, after `>` the lexer peeks: if the next character is `=`, it takes it.
7. **How is `9mm` handled, and why not as INT then IDENT?** The spec (R7) says a number followed by a letter is one "malformed number" error. Silently splitting it would hide a likely typo.
8. **How does the lexer recover from errors?** It reports, then continues at the next character. A bad literal still becomes a token with value 0, so later errors in the same file are found too. There is a cap of 100 errors.
9. **How do you know `2147483648` is out of range without overflowing C ints?** The value is accumulated in an `int64_t` and stops growing once it passes `INT32_MAX`, so there is no undefined behaviour.
10. **Why do errors appear just before the bad token in `--tokens` output?** `diag_error` calls `fflush(stdout)` first. The error is printed while the token is being scanned, and the token line is printed after it is returned.

### Phase 3 — parser
1. **Why recursive descent and not a table-driven parser?** The grammar is LL(1), so one function per non-terminal with one token of lookahead never backtracks. Each grammar rule is visible as code, which is easy to explain and gives good error messages. The table-driven methods are shown in `grammar_lab`.
2. **How does `parse_stmt` choose a production?** It switches on the lookahead token. The cases are the predict sets of the `<stmt>` alternatives, which are disjoint (grammar.bnf PART D), so there is never a choice to guess.
3. **Your grammar has `<add_tail>` rules, but the code has `parse_binary`. Is that the same grammar?** Yes. Precedence climbing is a compact way of writing the chain `<or_expr>` … `<mul_tail>`: each level is a loop over its operators, calling the next level for operands. It builds the same left-associative tree. We checked every test file against a table-driven LL(1) recognizer built from PART C.
4. **How do you get left associativity?** In `parse_binary`, the loop folds each new operand into the tree so far (`left = Binary(op, left, right)`), and the right operand is parsed at level + 1, so another operator of the same level is left for the loop.
5. **What is panic mode? What are your synchronizing tokens?** After an error, set `panicking`, unwind to the nearest statement list, then skip tokens until `;` (consumed), a keyword that starts a statement, `gear`/`idle`, `engine` or `}`. While panicking, no new errors are reported, so one mistake gives one message.
6. **What is phrase-level recovery? Give an example.** Repairing the input locally: a missing `;` at the end of a line is reported as "expected ';' after 'x'" and treated as inserted, so parsing continues without skipping anything.
7. **How can the parser not loop forever during recovery?** It counts consumed tokens. If a statement consumed nothing, it skips one token. Each pass of every loop therefore consumes input or ends.
8. **What happens with 10,000 nested parentheses (or gearboxes)?** `enter_nesting` stops at 500 levels with "nesting too deep", so the recursion cannot overflow the C stack. Selectors count as levels because a `gear` clause holds statements without braces; the Phase 3 gate review found that they were missed at first (8000 nested gearboxes crashed), and test `syn_nesting_gearbox` now covers them.
9. **Show the dangling-else conflict.** `gl tools\grammar_lab\dangling_else.bnf --slr`: one shift-reduce conflict on `detour`. Shift binds `detour` to the inner `steer`. TORQUE's braced grammar (`steer_detour.bnf`) has none.
10. **LR(0) vs SLR(1) vs CLR(1) vs LALR(1)?** They use the same shift actions but differ in where they reduce. LR(0) reduces on every terminal. SLR(1) reduces on FOLLOW(A). CLR(1) reduces on the item's own lookahead, but has more states. LALR(1) merges CLR states with the same core: for `expr.bnf`, 30 CLR states become 16, the same number as LR(0), with no conflicts.
11. **What is a handle?** The right side of the production to reduce next in a rightmost derivation in reverse. In the shift-reduce trace it is the top of the stack when the action is `reduce`.
12. **Which operator-precedence relations hold for `+` and `*`?** `+ ⋖ *` and `* ⋗ +`, because `*` binds tighter. They are computed from LEADING and TRAILING sets (`--opp`).

### Phase 4 — semantic analysis
1. **What is the difference between an SDD and an SDT?** An SDD attaches attributes to grammar symbols and semantic rules to productions, with no order of evaluation. An SDT puts actions inside the productions at the points where they run. Our `check_*` functions are the SDT: e.g. in `check_declarator` the initializer is checked before the name is declared (phase4_semantics §2–§3).
2. **Which attributes are synthesized and which inherited?** `type` and `val` of an expression are synthesized: computed from the children in `check_expr`. The declared type and `bolted` flag of a declaration list are inherited by each declarator (`check_var_decl` passes them to `check_declarator`).
3. **Why is your expression checking S-attributed?** Every attribute of a node depends only on its children's attributes, so one bottom-up (post-order) pass evaluates them: `check_binary` checks both operands first, then computes the result type and folded value.
4. **Why are declarations L-attributed and not S-attributed?** The type is written once at the start (`fuel a = 2, b = a * 1.5;`) and each declarator needs it, so it flows from the parent and from the left. It never depends on anything to the right, which is the L-attributed condition.
5. **How does your symbol table handle scopes?** A tree of scopes: entering a block opens a child of the current scope, leaving it makes the parent current again. Lookup goes from the current scope to the global one, so the innermost declaration wins (static scoping). Closed scopes are kept for `--symbols` and later phases.
6. **How do you detect a redeclaration but allow shadowing?** Redeclaration is checked only in the current scope (`symtab_lookup_current`); a name in an outer scope may be declared again in an inner one.
7. **What type equivalence does TORQUE use?** Name equivalence of the base types (rpm, fuel, car, convoy, ignition), plus the array flag. The only implicit conversion is rpm → fuel (widening, no loss); everything else needs an explicit cast, and some casts don't exist (`rpm("x")`).
8. **How does overload resolution work?** Every function with the right number of parameters gets a cost: 0 per exact argument, 1 per rpm→fuel widening, impossible otherwise. The unique cheapest wins; a tie is an ambiguity error. The winner's mangled name (`average$rr`) is stored on the call, so later phases call the right one.
9. **How do you check that a function always returns?** Each statement reports whether it always returns: `exhaust` does; an `steer` does only with a final `detour` and every branch returning; a gearbox only with a `idle` clause and every clause returning; loops never do (the body might not run).
10. **Why don't you get ten errors from one mistake?** An expression with an error gets the type `<error>`, which every enclosing check accepts without a new message (`sem_no_cascade`).
11. **What is a DAG and how do you build it?** A syntax tree in which identical subexpressions are one node. Before creating a node we look for an existing node with the same operator and children (value numbering, `find_or_add`). Calls are never shared because they can have side effects, and after a call a read of a global or an array element is a new node (the call may have changed it; `sem_dag_effects`).
12. **Why does semantic analysis fold constants, and why not `1 / 0`?** `val` is a synthesized attribute and the folded values show attribute evaluation; Phase 6 uses the same rules. Folding follows the run-time semantics (32-bit wrap-around, truncating division); division by zero is a run-time error, so it is left for the VM.

### Phase 5 — three-address code
1. **What is three-address code, and why quadruples?** Code in which each instruction has at most one operator and at most three addresses (`t1 = a + b`). A quadruple stores it as (op, arg1, arg2, result); the explicit result field makes it easy for Phase 6 to move or delete instructions without renumbering references (unlike triples).
2. **How is `a + b * c` translated?** `gen_expr` is called on the tree: it computes `b * c` into `t1`, then `a + t1`. Each operator gets a new temporary; the tree shape (precedence) decides the order, and operands are evaluated left to right.
3. **What is short-circuit (jumping) code?** A condition is translated into jumps to `B.true` / `B.false` instead of a value. For `B1 and B2`, if `B1` is false we jump to `B.false` and never evaluate `B2`. `not` just swaps the two labels (phase5_tac §5).
4. **Why don't you invert a fuel comparison?** With NaN every comparison is false, so `not (x < y)` and `x >= y` differ. For fuel we jump on the true outcome and add a `goto` for the false one.
5. **How is the gearbox (switch) translated, and why not a jump table?** The value is computed once, then compared with each label in order (`if t == 'A' goto L3`); no match goes to `idle` or the end. Labels can be chars, negative and sparse, so a jump table would need range checks and holes; the compare chain is simple and clear.
6. **How do `brake` and `bypass` know where to jump?** `Gen` holds the innermost loop's `break_label` and `continue_label`. `gen_loop_body` sets them for a body and restores the outer ones afterwards. In a `laps`, `bypass` goes to the step label so the update still runs.
7. **What does a function call look like in TAC?** All arguments are evaluated first (left to right), then one `param` per argument, then `t = call f, n`. The callee is named by its mangled name, so the overload Phase 4 chose is the one called.
8. **What is `$start`?** A function the compiler creates: it initializes the globals in declaration order, then calls `ignite`. The VM starts there.
9. **Why copy `g` into a temporary in `honk(g, " ", g + bump())`?** The spec requires left-to-right evaluation. `bump()` changes `g`, so the value of `g` read before the call must be saved first (`stabilize`).
10. **Why does the listing sometimes show `x#2`?** Two different variables of one function have the same name (shadowing). TAC has no scopes, so the scope number keeps them apart.

### Phase 6 — optimization
1. **What is a basic block and how do you find them?** A maximal run of instructions with one entry (the first) and one exit (the last). Leaders are: the first instruction, every jump target, and every instruction after a jump or `return`. Each block runs from a leader to just before the next one (`cfg_build`).
2. **Local vs global optimization in your compiler?** Local works inside one block: copy propagation, CSE (the block DAG). Global uses data flow over the whole CFG: constant propagation (reaching definitions), dead-code elimination (liveness), and LICM (dominators).
3. **Write the reaching-definitions equations.** `in[B] = ∪ out[P]` over the predecessors; `out[B] = gen[B] ∪ (in[B] − kill[B])`. Iterate until nothing changes. A use of `x` becomes the constant `c` if every reaching definition of `x` is `x = c`.
4. **And liveness?** A backward problem: `out[B] = ∪ in[S]` over the successors; `in[B] = use[B] ∪ (out[B] − def[B])`. An assignment to a location that is not live afterwards is dead.
5. **How does the DAG find common subexpressions?** Value numbering. Before making a node for `x + y`, look for a node with the same operator and the same child nodes. When `x` is assigned, the name `x` moves to its new node, so a later `x + y` is a different node (`opt_cse`: `n4` has `t1, t2, t3`; `third` is `n9`).
6. **Why didn't you fold `100 / 0`?** It must be a runtime error at the point where it happens (LANGUAGE_SPEC §10). Folding it would either crash the compiler or change the program. Removing or hoisting it is not allowed either.
7. **What is loop-invariant code motion, and how do you find loops?** Compute dominators. An edge `B → H` where `H` dominates `B` is a back edge, and its natural loop is `H` plus all blocks that reach `B` without passing `H`. An instruction that cannot fail, whose operands do not change in the loop, and whose result is a single-definition temporary, moves into a preheader before `H`.
8. **Why is `100 / zero` inside a zero-trip loop not hoisted?** The preheader runs even when the loop body runs zero times. Hoisting a division could create a division-by-zero error that the original program never has (`vm_optimizer_traps` case 4).
9. **How do you prove optimization doesn't change the program?** `run_tests.sh` reruns every program with `--passes=none` and with each pass alone, and requires the same output and exit code every time. The gate reviewers also ran about 1000 random generated programs this way, with no difference. `vm_optimizer_traps.trq` targets the known pitfalls: calls changing globals, arrays passed by reference, copies whose source changes.
10. **What is machine-dependent optimization in your project?** The peephole pass on the VM code: `MULI #2` → `ADD` (cheaper on our cost model), identities → `MOV`, load after store, jump-to-jump, jump to next, unreachable code. It depends on the target's instructions and costs, so it runs after code generation.
11. **Why do the passes run repeatedly?** Each one enables others. Folding makes a constant, propagation spreads it, which makes more folding possible, and then DCE removes the dead assignments. We repeat until a whole round changes nothing.

### Phase 7 — target code and VM
1. **Describe your target machine.** A register machine with 8 registers `R0`–`R7`, a global area, one frame per call, a constant pool and an argument stack. Every slot holds a tagged value. Instructions have at most three registers and one extra word (phase7_target §1–§3).
2. **How is the cost of an instruction defined?** 1 for the instruction, plus 1 for each extra word (address, constant, immediate, jump target). Multiplication costs more, and division costs 4 (`vm_cost`). `--asm` adds up the costs per function.
3. **Show instruction selection for `t = x + 5`.** The pattern "rpm `+` with a constant operand" gives `ADDI Rt, Rx, #5` (cost 2) instead of `LDC` + `ADD` (cost 3). `5 + x` is swapped first, because `+` is commutative.
4. **How does getReg choose a register?** 1. a register already holding the value; 2. an empty one; 3. one whose values are all safe to drop (constants, values already in memory, values also in another register, dead values); 4. otherwise spill the register whose values are used farthest in the future (`choose_register`).
5. **What are the register and address descriptors?** The register descriptor lists the values in each register (`holds[r]`). The address descriptor lists, for each value, the registers that hold it and whether its memory copy is current (`registers`, `in_memory`).
6. **How are temporaries assigned to registers?** A temporary used only in its block normally lives only in registers. It is stored in its home slot `[fp+frame_size+n-1]` only if it is spilled, used in another block, or still needed after a call in the same block (all registers are caller-saved). `--asm` lists each temporary's registers.
7. **What is the Sethi-Ullman (Ershov) number?** The minimum number of registers needed to evaluate a tree: a leaf needs 1; equal children `l` give `l + 1`, different ones give the larger. Evaluating the bigger child first achieves it. In `vm_sethi_ullman`, `(c+d)*(e-f)` (label 3) is computed before `a+b` (label 2).
8. **What happens to registers at a call?** All registers are caller-saved. Before `CALL`, every value still needed is stored. After it, the descriptors are cleared, so values are reloaded (`factorial`: `n` is loaded again after the recursive call). The result arrives in `R0`.
9. **How does the VM detect stack overflow?** It counts active frames. More than 1000 TORQUE calls gives `stack overflow: more than 1000 active function calls`, exit code 3 (`run_stack_overflow`).
10. **How are arrays passed and freed?** By reference: the callee's slot points to the caller's array. Each array belongs to the frame that created it and is freed when that frame returns. A global array lives until the program ends.
11. **Why not generate real x86 code?** The brief allows a simulated target. Our own VM lets us define the cost model, show every instruction, check runtime errors (bounds, division, stack overflow) and run the same program on every machine.

---

## 9. Glossary
| Term | Meaning |
|---|---|
| Token | A category of lexeme, e.g. `IDENT`, `INT_LIT`, the keyword `steer`. The parser works on tokens. |
| Lexeme | The actual characters of a token in the source, e.g. `tank`, `30`. |
| Regular expression / DFA | A pattern for a token class, and the finite automaton that recognizes it (Phase 2). |
| Maximal munch (longest match) | The scanner always takes the longest possible lexeme (`>=`, not `>` then `=`). |
| Input buffer, sentinel | The two-half buffer the scanner reads from; the `'\0'` marker after each half that avoids a bounds check on every character. |
| Lookahead | A character (lexer) or token (parser) that is examined but not yet consumed. |
| Grammar, production | A set of rules `A ::= α` that define the language's syntax. |
| Terminal / non-terminal | A token / a grammar symbol that stands for a structure (`<stmt>`). |
| Derivation, parse tree | The sequence of rule applications that produce a program, drawn as a tree. |
| Ambiguous grammar | A grammar in which some string has two parse trees. |
| Left recursion | A rule `A ::= A α …`; it makes a top-down parser loop forever, so it is rewritten. |
| Left factoring | Pulling a common prefix out of alternatives so one token of lookahead can choose. |
| FIRST(α) | The tokens that can start a string derived from α. |
| FOLLOW(A) | The tokens that can come right after A in some derivation. |
| Predict set | The tokens that tell an LL(1) parser to choose a given alternative. |
| LL(1) | Left-to-right scan, Leftmost derivation, 1 token of lookahead: a top-down parser with no backtracking. |
| Recursive descent | A top-down parser with one function per non-terminal. |
| Panic-mode recovery | After a syntax error, skip tokens up to a synchronizing token (`;`, `}`) and continue. |
| Phrase-level recovery | Repair the input locally (e.g. pretend a missing `;` is there) and continue without skipping. |
| Precedence climbing | Parsing binary expressions with one loop that compares operator levels; equivalent to one grammar level per precedence. |
| AST | Abstract syntax tree: the parse tree without punctuation, built by the parser (Phase 3) and used by later phases. |
| LR(0) item | A production with a dot showing how much has been recognized, e.g. `E ::= E + • T`. An LR(1) item also has a lookahead terminal. |
| Closure, GOTO | Closure adds the items for every non-terminal right after a dot; GOTO(I, X) moves the dot over X. They build the LR automaton. |
| Core | The LR(0) part of an LR(1) item set; LALR(1) merges states with the same core. |
| Shift-reduce / reduce-reduce conflict | A table cell with two actions; the grammar is not in that table's class (e.g. the dangling else). |
| LEADING / TRAILING | The first / last terminals a non-terminal can derive; they define the operator-precedence relations ⋖ ≐ ⋗. |
| Chomsky hierarchy | Type 0 ⊃ Type 1 (context-sensitive) ⊃ Type 2 (context-free) ⊃ Type 3 (regular). |
| Handle, shift-reduce, LR(0)/SLR/CLR/LALR | Bottom-up parsing terms (Phase 3, `grammar_lab`). A handle is the substring reduced at each step. |
| Attribute (synthesized / inherited) | A value attached to a grammar symbol. Synthesized: computed from the children (an expression's `type`). Inherited: from the parent or left siblings (a declarator's declared type). |
| SDD / SDT | Syntax-directed definition: attributes plus semantic rules per production. Syntax-directed translation scheme: the same with actions placed at the points where they run. |
| S-attributed / L-attributed | Only synthesized attributes / inherited attributes that depend only on the parent and left siblings; both can be evaluated in one pass. |
| Symbol table, scope | The record of every declared name; the region of the program where a declaration is visible. |
| Type checking, widening | Verifying operand and value types; the implicit rpm → fuel conversion (shown as a `Widen` node). |
| Overloading, name mangling | Several functions with one name and different parameter types; each gets a unique internal name such as `average$rr`. |
| DAG, value numbering | An expression graph that shares identical subexpressions; built by looking up each (operator, children) before creating a node. |
| Basic block, CFG | A straight-line run of code with one entry and one exit; the graph of jumps between blocks (Phase 6). |
| Three-address code (TAC) | An intermediate code with at most one operator per instruction, `t1 = a + b` (Phase 5). |
| Quadruple | One TAC instruction stored as (op, arg1, arg2, result), e.g. `(+, a, b, t1)`. |
| Temporary | A compiler-made name (`t1`, `t2`, …) holding an intermediate value. |
| Jumping code, short circuit | Translating a condition into conditional jumps to a true and a false label, so `and`/`or` stop as soon as the result is known. |
| Compare chain | Translating a switch into one equality test and jump per case label. |
| Leader | The first instruction of a basic block: the first instruction, a jump target, or the instruction after a jump. |
| Data-flow analysis | Computing facts (e.g. which definitions reach a point, which variables are live) by solving equations over the CFG until nothing changes. |
| Reaching definitions | The assignments whose value may still be in a variable at a point. Used for constant propagation. |
| Liveness | A variable is live at a point if its current value may be read later. A dead assignment's value is never read. |
| Constant folding / propagation | Computing a constant operation at compile time / replacing a variable by the constant it is known to hold. |
| Copy propagation | After `b = a`, using `a` where `b` is read. |
| Common subexpression (CSE) | An expression computed again with the same operand values; the second computation reuses the first. |
| Dead code | Code that never runs (unreachable), or whose result is never used. |
| Dominator | Block D dominates B if every path from the entry to B goes through D. |
| Back edge, natural loop | An edge to a block that dominates its source; the loop it forms. |
| Loop-invariant code motion | Moving a computation that gives the same value in every iteration to a preheader before the loop. |
| Preheader | A new block placed just before a loop header, entered only from outside the loop. |
| Peephole optimization | Improving a small window of target instructions (e.g. `x*2` → `x+x`, jump to jump). |
| Strength reduction | Replacing an expensive operation by a cheaper one (`MULI #2` → `ADD`). |
| Instruction selection | Choosing target instructions for each intermediate instruction (pattern table). |
| Register / address descriptor | What each register holds / where each value can be found. |
| getReg | The procedure that chooses a register for an operand or result. |
| Spill | Storing a register's value to memory to free the register. |
| Next use | The next instruction that reads a value; used to decide what to spill. |
| Sethi-Ullman / Ershov number | The number of registers needed to evaluate an expression tree; the larger subtree is evaluated first. |
| Calling convention, activation record (frame) | The rules for passing arguments and results / the memory of one call (parameters, locals, temporaries). |
| Static cost | The sum of instruction costs of the code, not counting how often each one runs. |
