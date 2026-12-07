# PHASE_PLAN.md — Deliverables and "done when" per phase

Module/file names below are defaults. Rename them to match the interview answers, record the final names in PROJECT_GUIDE.md, and keep them consistent everywhere afterwards.

Proposed layout:
```
src/        main.c, diag.{c,h}, lexer.{c,h}, token.h, parser.{c,h}, ast.{c,h},
            symtab.{c,h}, semantic.{c,h}, dag.{c,h}, tac.{c,h}, cfg.{c,h},
            optimizer.{c,h}, codegen.{c,h}, regalloc.{c,h}, vm.{c,h}
tools/grammar_lab/   grammar.txt + grammar_lab.c (FIRST/FOLLOW, LL(1), LR(0), SLR(1), CLR(1), LALR(1), shift-reduce, op-precedence)
tests/valid/  tests/invalid/  tests/expected/   run_tests script (+ .bat or Makefile target for Windows)
examples/     showcase programs for the demo, one per mandatory construct
docs/         spec, phase write-ups, PROJECT_GUIDE.md, PROGRESS.md
```

---

## Phase 1 — Spec and grammar
Deliverables:
- `docs/LANGUAGE_SPEC.md`: every item in the BRIEF "Language design requirements" list, a lexical table (token class, regex, example), a type table, an operator table (precedence level, associativity, operand types, result type), and statement syntax with examples.
- `docs/grammar.bnf`: the complete BNF. Also include an LL(1)-ready version: left recursion removed and left factored, with the transformations shown step by step on the original rules.
- `docs/phase1_design.md`: ambiguities found and how each was resolved (expression precedence, dangling-else, any others); Chomsky classification (the syntax is context-free Type 2, the lexical structure is regular Type 3, and type/scope rules are context-sensitive and so handled in semantic analysis), with justification; compiler architecture diagram (Mermaid) with the data passed between phases.
- `examples/`: at least one program per mandatory construct.

Done when: the team has approved the spec, every BRIEF language-design item is ticked, and the grammar is LL(1) (verified by grammar_lab in Phase 3, which will report any conflicts).

## Phase 2 — Lexer
- Token enum, token struct (type, lexeme, line, col, literal value).
- Hand-written DFA-based scanner, with input buffering (two-buffer with sentinels, or a documented equivalent). Keywords recognized through a reserved-word table lookup after the identifier DFA accepts.
- Lexical errors: illegal character, unterminated string/char/comment, malformed number, identifier too long. Report line:col and continue scanning.
- `docs/phase2_lexer.md`: a regex per token class, FSM diagrams (Mermaid state diagrams) or transition tables, an explanation of buffering, and the error list.
- `--tokens` flag.

Done when: every lexeme type in the spec has a valid test and every lexical error has an invalid test.

## Phase 3 — Parser
- Recursive-descent parser written directly from the LL(1) grammar, one function per non-terminal, building the AST.
- Panic-mode error recovery that resynchronizes on `;`, `}`, and statement-start keywords, and reports multiple syntax errors.
- Dangling-else handled as the spec says; show it in a test.
- Expressions parsed by precedence climbing, or by an operator-precedence parser that is documented as such and covers the "operator precedence parsing" bullet.
- `tools/grammar_lab`: reads a grammar file and prints FIRST/FOLLOW sets, the LL(1) table (with conflicts flagged), LR(0) item sets + table, SLR(1) table, CLR(1) item sets + table, and LALR(1) table (merged from CLR), plus a step-by-step shift-reduce trace for an input string and an operator-precedence relation table + parse trace. Run it on (a) the full LL(1) grammar for FIRST/FOLLOW + LL(1) table and (b) the agreed sub-grammar for the LR family.
- `docs/phase3_parser.md`: covers every Phase 3 bullet, each one using output pasted from grammar_lab or the parser.
- `--parse-trace` flag.

Done when: every construct parses into a correct AST, every syntax-error test reports the expected line:col, and grammar_lab shows no LL(1) conflicts in the main grammar.

## Phase 4 — AST, SDT, semantics
- AST node types with annotated attributes (type, value, symbol ref). `--ast` pretty-prints the tree.
- DAG construction for expressions (shared common subexpressions), shown by `--dag`.
- Symbol table: a scope stack, with entries for name, kind, type, scope level, offset, and params. `--symbols` prints it.
- Checks: undeclared, redeclared-in-same-scope, type mismatch, invalid implicit conversion, wrong argument count/types, missing/incorrect return, non-bool conditions, non-int array index, switch label type and duplicates, break/continue outside loop. Implicit widening is inserted as explicit conversion nodes in the AST.
- Overloading/polymorphism, if chosen in the interview: overload resolution and the name-mangling scheme must be documented.
- `docs/phase4_semantics.md`: an SDD table (production → semantic rules) for expressions and declarations; an SDT scheme with embedded actions; one S-attributed example (synthesized `type`/`val`) and one L-attributed example (inherited type in declaration lists) with worked attribute evaluation on a real input; type equivalence (name vs structural) and the conversion rules.

Done when: every semantic error in the list has an invalid test with the expected message, and all valid programs pass.

## Phase 5 — TAC
- A quadruple representation (op, arg1, arg2, result) plus labels, temporaries `t1…`, and calls (`param`, `call f, n`, `return`), with array ops `x = a[i]` / `a[i] = x`.
- Translation for every Phase 5 bullet; boolean expressions with short-circuit jumps; switch lowered to a compare-chain or jump table (document which).
- `--tac` flag. `docs/phase5_tac.md`: shows source → TAC for every bullet, using real output.

Done when: every Phase 5 bullet has an example in `examples/` whose TAC output is checked by a golden test.

## Phase 6 — Optimization
- Basic-block leader algorithm, CFG (`--cfg`, with a Mermaid or text graph).
- Local: DAG-based optimization, constant folding, constant propagation, CSE, copy propagation, dead-code elimination.
- Global: reaching definitions / liveness data-flow analysis across the CFG for global constant/copy propagation and DCE.
- Loop: loop detection (back edges / dominators), loop-invariant code motion, and strength reduction for the induction variable if feasible.
- Machine-dependent (applied after codegen to the VM code): peephole (redundant load/store removal, algebraic simplification such as `x*2 → x+x` or shift if the VM has it, jump-to-jump).
- Every pass is toggleable and logs what it changed. `--opt-report` prints the original vs optimized TAC side by side, plus a per-technique table (technique, instruction counts before → after, what changed).
- Optimized programs MUST produce identical VM output to unoptimized ones. This is a mandatory test.
- `docs/phase6_optimization.md`: one focused example per technique, using real output.

## Phase 7 — Target code and VM
- `docs/phase7_target.md`: the VM ISA (registers, instructions, encoding/format, cost per instruction, calling convention, stack-frame layout, memory for arrays/strings).
- Instruction selection from TAC (with pattern tables), instruction cost calculation (total cost printed per function), register allocation (e.g. a getReg/register-descriptor scheme, or linear scan/graph colouring) with spilling, temporaries mapped to registers, and DAG-based code generation for basic blocks (e.g. Sethi-Ullman ordering) shown on an example.
- `vm.c`: executes the instructions, with I/O, runtime errors (division by zero, bounds, stack overflow), and an optional `--trace`.
- `--asm` and `--run` flags.

Done when: every example program runs on the VM with its expected output, optimized and unoptimized output match, and the full suite is green.

---

## §Guide — required structure of `docs/PROJECT_GUIDE.md`
Create it in Phase 1 and update it with every change. Audience: our teacher, and our team preparing for the viva.

1. **Project in one page**: what the language is, what the compiler does, a pipeline diagram (Mermaid), and how to build and run it.
2. **Language quick reference**: a cheat-sheet table of all syntax.
3. **Repository map**: a table of every file → purpose → phase → owner.
4. **File-by-file explanation**, one section per source file:
   - Purpose (2–3 sentences)
   - Key data structures (each struct/enum and what each field means)
   - Key functions: `name(params)` → what it does, input/output, which course concept/algorithm it implements
   - How it connects (what it receives from the previous phase, what it hands to the next)
   - Limitations / design choices and why
5. **One program, all phases**: a single sample program, ~15 lines and using most constructs, shown as tokens → AST → symbol table → TAC → optimized TAC → VM code → output, with short commentary at each step.
6. **Theory → code map**: a table mapping each BRIEF checklist item to the file, function and demo command that shows it.
7. **Demo script**: an ordered list of commands to run in front of the teacher, with what each one shows.
8. **Viva prep**: for each phase, 8–10 likely teacher questions with short answers, grounded in our actual code.
9. **Glossary** of terms (token, lexeme, FIRST set, handle, basic block, …).

Rules: plain English, short sentences, no claims about code that doesn't exist. Whenever a function is renamed, added or removed, update this file in the same change.
