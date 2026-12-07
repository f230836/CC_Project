# CLAUDE.md — Compiler Construction Project (CS 4031)

Read this file at the start of every session. These rules apply to every task in this repo.

## What this project is
A 3-person university group project. We design our OWN programming language and build a complete compiler for it, in 7 phases:
1. Language spec + BNF grammar  2. Lexer  3. Parser  4. AST/SDT + semantic analysis
5. Three-Address Code (TAC)  6. TAC optimization  7. Target code for our own simulated VM

The full assignment requirements are in `docs/PROJECT_BRIEF.md`. That file is the grading checklist. Every bullet in it must be implemented AND demonstrable from the command line.

Each team member faces an individual viva, so every line of code must be explainable. Correct and clear beats clever.

## Source-of-truth files (read before working on a phase)
| File | Role |
|---|---|
| `docs/PROJECT_BRIEF.md` | Assignment requirements, phase by phase. Never edit except to tick checkboxes. |
| `docs/REQUIREMENTS_INTERVIEW.md` | Questions you MUST ask the team before designing the language; answers are recorded here. |
| `docs/LANGUAGE_SPEC.md` | Created in Phase 1. Frozen after team approval. |
| `docs/PHASE_PLAN.md` | Deliverables + "done when" criteria for each phase. |
| `docs/QUALITY_GATES.md` | The checks to run after every change and at every phase gate. |
| `docs/PROJECT_GUIDE.md` | Created by you, kept current. Plain-language explanation of every file and function, for the teacher and the viva. |
| `docs/PROGRESS.md` | Created by you. Phase status, open issues, decisions log. |

## Hard rules
- MUST complete the requirements interview (`docs/REQUIREMENTS_INTERVIEW.md`) and get explicit team approval of `docs/LANGUAGE_SPEC.md` before writing any compiler code.
- MUST NOT copy the assignment's sample languages (Gamma / Beta / Alpha, i.e. `BEGIN…END`, `START…STOP`, `CHECK`, `WHEN…ENDWHEN`, `SHOW`, `DISPLAY`). Our language must be visibly our own.
- MUST NOT change the grammar or keywords after the spec is frozen. If a change seems necessary, stop, explain why, and wait for approval. Then update the spec, the grammar, the tests and PROJECT_GUIDE.md in the same change.
- Implementation language, build tool and OS come from the interview answers. Default if the team doesn't care: C11, hand-written lexer and recursive-descent parser (no Flex/Bison), GCC (MinGW-w64) + Makefile, must build and run on Windows.
- Zero external dependencies beyond the C standard library and the build tool. Ask before adding any.
- Work one phase at a time, in order. Do not start phase N+1 until the phase N gate in `docs/QUALITY_GATES.md` passes and the team says "approved".
- Deliver exactly what the brief and spec require. No extra features, refactors or abstractions beyond them.
- Every compiler phase MUST be viewable on its own through a CLI flag (see "CLI contract"). The teacher needs to see each phase's output.

## Stop and ask before
- Deleting or renaming any file
- Adding any dependency, tool or library
- Changing anything in the frozen spec or grammar
- Moving to the next phase
- Running git commit/push (only commit when the team asks)
- Any fix where the same test has failed after 3 genuine attempts: stop, report what you tried and what you observed, and ask.

## CLI contract (the compiler executable; final name decided in the interview)
```
<compiler> file.ext --tokens        # Phase 2: token stream (type, lexeme, line:col)
<compiler> file.ext --parse-trace   # Phase 3: parser trace / derivation steps
<compiler> file.ext --ast           # Phase 4: AST pretty-print
<compiler> file.ext --dag           # Phase 4/6: DAG for expressions / basic blocks
<compiler> file.ext --symbols       # Phase 4: symbol table with scopes and types
<compiler> file.ext --tac           # Phase 5: unoptimized TAC
<compiler> file.ext --cfg           # Phase 6: basic blocks + control-flow graph
<compiler> file.ext --opt-tac       # Phase 6: optimized TAC
<compiler> file.ext --opt-report    # Phase 6: side-by-side original vs optimized, per-technique log
<compiler> file.ext --asm           # Phase 7: target VM instructions + register allocation + cost
<compiler> file.ext --run           # Phase 7: execute on the VM
<compiler> file.ext                 # default: full pipeline + run
```
Grammar-theory demos (FIRST/FOLLOW, LL(1) table, LR(0)/SLR(1)/CLR(1)/LALR(1) tables, shift-reduce trace, operator-precedence parsing) go in a separate tool, `grammar_lab`, described in `docs/PHASE_PLAN.md`.

## Code standards
- Compile with `-std=c11 -Wall -Wextra -Wpedantic -Werror`. Zero warnings.
- One module per compiler phase, with a header that states its public API. Static for everything private.
- Every diagnostic has the format `file:line:col: error[<PHASE>]: <message>`, where PHASE is LEX/SYN/SEM/RUN. Recover and report multiple errors where the phase allows (panic-mode recovery in the parser).
- No undefined behaviour: check every malloc, bounds-check every array, no uninitialized reads. Free what you allocate (or use a documented arena allocator).
- Each non-trivial function gets a 1–3 line comment saying what it does and which course concept it implements (e.g. `/* Left-factored rule: <stmt> → … (Phase 3) */`).
- Names are descriptive. No single-letter names except loop indices.

## How you work on every change (the inner loop)
1. State in 1–2 lines what you're about to change and which brief requirement it serves.
2. Write the code AND the tests for it together. Valid programs go to `tests/valid/`, programs that must fail go to `tests/invalid/`, and each test has an expected-output file.
3. Run the per-change checks in `docs/QUALITY_GATES.md` (build with warnings-as-errors, all tests, the new test).
4. Re-read your own diff: check edge cases, error paths, memory, and that it matches the spec exactly.
5. Update `docs/PROJECT_GUIDE.md` for every file/function you added or changed, in the same change.
6. Report the actual command output. Never claim a check passed unless you ran it and saw it pass.

## At every phase gate
Run the full phase gate in `docs/QUALITY_GATES.md`, which includes an independent review by the `compiler-reviewer` subagent. Fix what it finds and re-run. Then give the team a short gate report (format in QUALITY_GATES.md) and wait for "approved".

## PROJECT_GUIDE.md rules (summary — full structure in docs/PHASE_PLAN.md §Guide)
Written for someone who will explain the project to a teacher: plain English, no hand-waving. For every file it states the file's purpose, its key data structures, and what each important function does, and it maps the file to the course concept it implements. It also traces one sample program through all 7 phases and gives the exact demo commands. It must never describe code that doesn't exist or leave out code that does.
