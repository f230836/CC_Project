# Phase 1 — Design: ambiguities, Chomsky classification, compiler architecture

This file covers the Phase 1 brief items that are about the *grammar* and the *compiler design*:
- grammar ambiguities identified and resolved (§2), including dangling-else (§2.4)
- LL(1) readiness check (§3)
- Chomsky classification with justification (§4)
- overall compiler architecture (§5)

The language itself is defined in [LANGUAGE_SPEC.md](LANGUAGE_SPEC.md) and the grammar in [grammar.bnf](grammar.bnf).

---

## 1. Summary
| Question | Answer |
|---|---|
| Is the TORQUE grammar ambiguous? | The *naive* grammar is (expressions, else). The grammar in `grammar.bnf` PART A is **unambiguous**: precedence levels fix operator ambiguity, and mandatory braces remove dangling-else. |
| Is it LL(1)? | PART C is LL(1): **0 conflicts** over 70 non-terminals and 143 productions (`grammar.bnf` PART D). Phase 3's `grammar_lab` will re-check this. |
| Chomsky type | Tokens: **Type 3** (regular). Syntax: **Type 2** (context-free, and in fact LL(1)). Declaration/type rules: **context-sensitive (Type 1)**, so they are checked in semantic analysis with a symbol table instead of in the grammar. |

---

## 2. Ambiguities found and how each was resolved

A grammar is **ambiguous** if some string has two different parse trees (or two leftmost derivations). An ambiguous grammar is not LL(1), and it can give one program two meanings. Below is every ambiguity we found while designing TORQUE and how we removed it.

### 2.1 Operator precedence
**Naive grammar** (the obvious way to write expressions):
```
<expr> ::= <expr> "+" <expr> | <expr> "*" <expr> | "(" <expr> ")" | IDENT
```
`a + b * c` then has two parse trees:
```
      (+)                       (*)
     /   \                     /   \
    a    (*)        vs.      (+)    c
         / \                 / \
        b   c               a   b
   a + (b * c)  ✔          (a + b) * c  ✘
```
**Resolution: precedence levels (stratified grammar).** There is one non-terminal per precedence level (LANGUAGE_SPEC.md §4.1). A higher level is built only from the level below it:
```
<expr> → <or_expr> → <and_expr> → <eq_expr> → <rel_expr> → <add_expr> → <mul_expr> → <unary_expr> → <primary>
```
Now `*` can only appear inside a `<mul_expr>`, which is an operand of `+`. So `a + b * c` has exactly one tree, the correct one. Parentheses go back to the top (`"(" <expr> ")"` in `<primary>`) to override precedence.

### 2.2 Associativity
Even within one level, `a - b - c` is ambiguous in the naive grammar: it could mean `(a - b) - c` or `a - (b - c)`, and these give different values.

**Resolution:** each binary level is written with **left recursion** in PART A, `<add_expr> ::= <add_expr> <add_op> <mul_expr> | <mul_expr>`. The right operand is always one level lower, so the only tree is the left-deep one `(a - b) - c`. Every binary level in TORQUE is left-associative except levels 5 and 6 (§2.3).

**Interaction with LL(1):** left recursion has to be removed for recursive descent (grammar.bnf B.1, rules 7–10), giving `<add_expr> ::= <mul_expr> <add_tail>`. The new grammar generates the same strings, but its parse tree leans right. The parser restores left associativity in its **semantic action**. It parses `<add_tail>` as a loop and folds each new operand into the tree built so far:
```
left = parse_mul_expr();
while (token is + or -) { op = token; advance(); right = parse_mul_expr(); left = new_binary(op, left, right); }
```
For `a - b - c - d` this builds `((a - b) - c) - d`. Phase 4 documents this as an attribute grammar with an **inherited** attribute that carries the left operand into `<add_tail>` (the classic L-attributed example).

Unary operators are **right-associative** by construction: `<unary_expr> ::= "-" <unary_expr> | …`. So `- - x` is `-(-x)`, and `not not b` is `not (not b)`.

### 2.3 Chained comparisons (non-associative levels)
`a < b < c` is a well-known source of bugs. In C it means `(a < b) < c`, which compares a boolean with a number. TORQUE makes levels 5 and 6 **non-associative**: `<rel_tail> ::= <rel_op> <add_expr> | ε` is **not recursive**, so at most one relational operator is allowed per `<rel_expr>`. `a < b < c` is a **syntax error** (the parser sees `<` where `<rel_tail>` has ended). The same holds for `a == b == c`. Mixed levels are still fine: `a < b == c < d` parses as `(a < b) == (c < d)`.

### 2.4 Dangling-else
**The classic problem.** Suppose braces were optional:
```
<stmt> ::= "steer" "(" <expr> ")" <stmt>
         | "steer" "(" <expr> ")" <stmt> "detour" <stmt>
         | <other>
```
Then `steer (a) steer (b) s1; detour s2;` has two parse trees:
```
 steer (a)                          steer (a)
   └─ steer (b) s1 detour s2            ├─ steer (b) s1
                                    └─ detour s2
 (detour belongs to inner steer)      (detour belongs to outer steer)
```
Most languages resolve this by a rule ("else matches the nearest unmatched if"), or by rewriting the grammar into *matched/unmatched* statements:
```
<stmt>      ::= <matched> | <unmatched>
<matched>   ::= "steer" "(" <expr> ")" <matched> "detour" <matched> | <other>
<unmatched> ::= "steer" "(" <expr> ")" <stmt>
              | "steer" "(" <expr> ")" <matched> "detour" <unmatched>
```

**TORQUE's resolution: braces are mandatory.** The body of `steer` and of `detour` is always a `<block>` (`"{" … "}"`), or another `steer` in the else-if position:
```
<if_stmt>   ::= "steer" "(" <expr> ")" <block> <else_part>
<else_part> ::= "detour" <else_tail> | ε
<else_tail> ::= <block> | <if_stmt>
```
Now the two meanings above are written differently, so neither one can be confused with the other:
```
steer (a) { steer (b) { s1; } detour { s2; } }      # detour belongs to the inner steer
steer (a) { steer (b) { s1; } } detour { s2; }      # detour belongs to the outer steer
```
A `detour` can only appear directly after the `}` that closes its own `steer` block.

**Formal argument (LL(1) proof).** The only choice involving `detour` is in `<else_part>`: take `"detour" <else_tail>` or take `ε`. The parser can make that choice with one token of lookahead only if `"detour" ∉ FOLLOW(<else_part>)`. The checker output in grammar.bnf PART D gives
`FOLLOW(<else_part>) = { statement starters, "gear", "idle", "}" }`, which does not contain `"detour"`. So the `ε` alternative is never chosen when a `detour` is waiting, and no `detour` is ever left without an owner. The grammar is unambiguous here.

**The else-if chain.** `steer (x) {…} detour steer (y) {…} detour {…}`: the final `detour` belongs to the *inner* `steer (y)`. That is what an else-if chain means: the last `detour` runs only when both `x` and `y` are `off`. It is the only parse, because the outer `<else_part>` has already used its one `detour`.

### 2.5 Unary vs binary minus, and negative numbers
`-` is both a prefix operator (level 2) and an infix operator (level 4). There is no ambiguity, because the position decides:
- At the start of an operand (`<unary_expr>`), `-` is unary.
- After a complete operand (`<add_tail>`), `-` is binary.

So `a - -b` is `a - (-b)`. Number literals have no sign: `-5` is unary minus applied to `5`. The lexer never has to guess whether `-` is part of a number. The one place a literal needs a sign is a `gear` label, and there the grammar allows it explicitly: `<label> ::= "-" INT_LIT`.

### 2.6 Statements that start with an identifier
`x = 1;`, `x[2] += 1;` and `f(1);` all start with `IDENT`, so one token of lookahead can't choose between "assignment" and "call". **Resolution:** left factoring (grammar.bnf B.2 rule 14). The parser consumes `IDENT`, then looks at the next token: `(` means call, `[` or an assignment operator means assignment.

### 2.7 Type keywords: declaration vs cast
`rpm` starts both a declaration (`rpm x = 1;`) and a cast (`rpm(c)`). **Resolution:** TORQUE has **no expression statements**, so a statement can never start with an expression. At the start of a statement, a type keyword always means a declaration. Inside an expression, `rpm` is followed by `(`, which can only be a cast. The predict sets confirm there is no conflict: `<stmt> → <var_decl>` and `<primary> → <cast_type> …` are never alternatives of the same non-terminal.

### 2.8 `cruise` as while-loop and as do-while tail
`cruise` starts a while loop and also closes a do-while (`rev { … } cruise (c);`). **Resolution:** `<do_while_stmt> ::= "rev" <block> "cruise" "(" <expr> ")" ";"`. After the `rev` block the parser is inside `<do_while_stmt>` and *requires* `cruise`. It never asks `<stmt>` whether a new while loop starts there. The trailing `;` marks the do-while form.

### 2.9 Lexical ambiguities
| Ambiguity | Resolution |
|---|---|
| `>=` as one token or as `>` then `=`; `+=` vs `+ =`; `==` vs `= =` | **Longest match** (maximal munch): the scanner always takes the longest lexeme that forms a valid token. |
| `rpm` as keyword or identifier; `roundx` | The identifier DFA reads the whole word `[A-Za-z][A-Za-z0-9_]*`, *then* looks it up in the reserved-word table. `rpm` → keyword; `roundx` → identifier (longest match first, then keyword priority). |
| `#` line comment vs `#[` block comment | `#[` always starts a block comment (gap G15). To write a line comment that begins with `[`, put a space after `#`: `# [note]`. |
| `3.` / `3.x` | The float DFA needs a digit after `.`. Reaching `.` and then a non-digit is a **malformed number** error. TORQUE has no `.` operator, so nothing else could be meant. |
| `]#` inside a block comment | The first `]#` closes the comment. Block comments don't nest (spec §2.2). |

### 2.10 Ambiguities resolved by semantic rules (not by the grammar)
| Situation | Rule |
|---|---|
| Overloaded call matches several functions, e.g. `average(7, 8.0)` with `(rpm,rpm)` and `(fuel,fuel)` versions | Lowest widening cost wins: here `(fuel,fuel)` costs 1 and `(rpm,rpm)` is impossible. A tie is an "ambiguous call" error (spec §8). |
| `rpm x = x + 1;`: which `x`? | A name enters scope after its whole declarator, so the right-hand `x` is an outer one (spec §6.1). |
| A function and a variable with the same name | Forbidden (spec §6.4), so `f` and `f(…)` never refer to different things. |
| Inner-block variable with the same name as an outer one | Shadowing: the innermost declaration wins (scope stack lookup, Phase 4). |

---

## 3. LL(1) readiness

### 3.1 What was checked
The LL(1) grammar (grammar.bnf PART C) was checked with the standard conditions. For every non-terminal `A ::= α1 | … | αn`:
1. `FIRST(αi) ∩ FIRST(αj) = ∅` for all `i ≠ j`;
2. if `αj ⇒* ε`, then `FIRST(αi) ∩ FOLLOW(A) = ∅` for all other `i`.

Both conditions together say that the **predict sets** of the alternatives are pairwise disjoint. The full predict table and the FOLLOW sets of all 24 nullable non-terminals are in grammar.bnf PART D. Result: **0 conflicts**. (The check was done with a throwaway script during Phase 1. `tools/grammar_lab` in Phase 3 will compute FIRST/FOLLOW and the full LL(1) parse table from the same `grammar.bnf` section, between `// BEGIN LL1` and `// END LL1`.)

### 3.2 Hand-checked decision points (the risky ones)
| Non-terminal | Alternatives' predict sets | Why disjoint |
|---|---|---|
| `<stmt>` | `{types, bolted}` / `{IDENT}` / `{steer}` / `{gearbox}` / `{laps}` / `{cruise}` / `{rev}` / `{brake}` / `{bypass}` / `{exhaust}` / `{honk}` / `{refuel}` | every statement kind starts with a different token |
| `<ident_tail>` | `{(}` / `{[, =, +=, -=, *=, /=, %=}` | call vs assignment after left factoring |
| `<else_part>` | `{detour}` / FOLLOW = `{stmt starters, gear, idle, }}` | `detour` ∉ FOLLOW, so no dangling-else (§2.4) |
| `<stmt_list>` | FIRST(`<stmt>`) / `{gear, idle, }}` | a clause body ends exactly at the next label or `}` |
| `<ident_suffix>` | `{[}` / `{(}` / FOLLOW = operators and closers | an identifier is indexed, called, or used plainly |
| `<rel_tail>` / `<eq_tail>` | the operator / FOLLOW without that operator | non-recursive tails make these levels non-associative |
| `<add_tail>` | `{+, -}` / FOLLOW without `+`/`-` | unary vs binary `-` is decided by position (§2.5) |
| `<for_init>` | `{types}` / `{IDENT}` | declaration vs assignment |
| `<label>` | `{INT_LIT}` / `{-}` / `{CHAR_LIT}` | signed labels |

### 3.3 Adversarial inputs walked through the grammar
These are the 5+ "designed to break it" inputs for this phase. Each one is traced through the predict table with one token of lookahead. Each was also run through a throwaway table-driven LL(1) recognizer built from grammar.bnf PART C during Phase 1. Its results matched the table below, and it also accepted 4-level nested `steer`s with loops inside and a file containing only comments. All 14 programs in `examples/` were accepted too. In Phase 3 these inputs become real parser tests in `tests/`.

| # | Input | What happens with 1-token lookahead | Result |
|---|---|---|---|
| 1 | `a - b - c - d` | `<add_expr>` → `<mul_expr>`(a), then `<add_tail>` sees `-` three times. The loop folds the tree left-deep. | `((a-b)-c)-d` ✔ |
| 2 | `((((1))))` | `<primary>` sees `(`, so `"(" <expr> ")"`, recursing 4 times. Each `)` is checked against `FOLLOW(<or_tail>)` ∋ `)`. | one tree, depth 4 ✔ |
| 3 | `a < b < c` | `<rel_expr>` → `a`, `<rel_tail>` takes `< b`, then back in `<eq_tail>`: `<` ∉ PREDICT of either alternative of `<eq_tail>` (`{==,!=}` / `{ ) , ; ] and or } }`). | **syntax error** at the 2nd `<` ✔ |
| 4 | `steer (x) {} detour steer (y) {} detour {}` | outer `<else_part>` sees `detour`, so `<else_tail>` sees `steer`, which is `<if_stmt>`. Its `<else_part>` sees `detour`, so `<block>`. | final `detour` belongs to `steer (y)` ✔ |
| 5 | `x[i] -= -1;` | `<stmt>` sees IDENT, so `<ident_stmt>`; `<ident_tail>` sees `[`, so assignment. `<index_opt>` takes `[i]`, `<assign_op>` takes `-=`, then `<unary_expr>` sees `-`, so unary minus. | assignment with RHS `-(1)` ✔ |
| 6 | `not a == b` | `<eq_expr>` → `<rel_expr>` → … → `<unary_expr>` sees `not`, which takes `not a`. `<eq_tail>` then takes `== b`. | `(not a) == b`, as documented ✔ |
| 7 | `x = y = 3;` | assignment `x = …`, RHS starts with `y`. `<ident_suffix>` sees the second `=`, but `=` is in none of its predict sets: it is not in FOLLOW of any expression non-terminal. | **syntax error** at the 2nd `=` (assignment is not an expression) ✔ |
| 8 | `gear 1: gear 2: honk(x);` | `<gear_clause>` requires `<stmt>` after `:`, but `gear` ∉ FIRST(`<stmt>`). | **syntax error** (G4: no label grouping) ✔ |

---

## 4. Chomsky classification

| Chomsky type | Grammar form | Recognizer | Where in TORQUE |
|---|---|---|---|
| Type 3, regular | `A → aB`, `A → a` (equivalently, regular expressions) | finite automaton (DFA) | **lexical structure**: every token class (spec §2.7) |
| Type 2, context-free | `A → γ` (one non-terminal on the left) | pushdown automaton (our recursive-descent parser uses the C call stack as its stack) | **syntax**: `grammar.bnf`. More precisely it is **LL(1)**, a subset of the deterministic context-free languages |
| Type 1, context-sensitive | `αAβ → αγβ` | linear-bounded automaton | **static semantics**: declare-before-use, no redeclaration, type agreement, argument count, unique `gear` labels, `brake` inside a loop, … |
| Type 0, unrestricted | anything | Turing machine | runtime behaviour, e.g. whether a program halts (the VM runs it, but no compiler phase can decide this) |

### 4.1 The lexical structure is regular (Type 3)
Every token class is defined by a regular expression in spec §2.7, built only from concatenation, union and Kleene star over a finite alphabet. Regular expressions describe exactly the Type 3 languages, so each class has a finite automaton (Phase 2 builds the DFA). None of the patterns needs memory beyond a fixed number of states. Even the block comment `#[ … ]#` is regular, because it **doesn't nest**, so the scanner only has to remember "inside / saw `]` / outside". The 31-character identifier limit is a counter with a finite bound, which a DFA can also express.

### 4.2 The syntax is context-free (Type 2) but not regular
- **It is context-free:** every production in `grammar.bnf` has exactly one non-terminal on its left-hand side, which is the definition of a Type 2 grammar.
- **It is not regular:** TORQUE lets blocks and parentheses nest without limit, e.g. `((((1))))`, `steer (c) { steer (c) { … } }`. Take the sub-language of balanced parentheses `L = { (ⁿ 1 )ⁿ | n ≥ 0 }`, which appears inside expressions. Suppose L were regular with pumping length p, and take `w = (ᵖ 1 )ᵖ`. Any split `w = xyz` with `|xy| ≤ p`, `|y| ≥ 1` puts `y` entirely inside the opening parentheses, so `xy²z` has more `(` than `)` and is not in L. That contradicts the pumping lemma. Now intersect the set of syntactically valid TORQUE programs with the regular set `R = engine neutral ignite() { honk( (* 1 )* ); }`. The result is exactly `{ engine neutral ignite() { honk( (ⁿ 1 )ⁿ ); } }`, and the pumping argument above shows it is not regular. With the fixed prefix and suffix, take `w = engine neutral ignite() { honk( (ᵖ 1 )ᵖ ); }` with p at least the prefix length plus the pumping length. If `y` falls inside the fixed prefix, pumping it destroys the keyword text and the string leaves the set. If it falls among the `(`, the counts become unequal. Either way, pumping takes the string out of the set. Regular languages are closed under intersection, so if TORQUE's syntax were regular this intersection would be regular too. It isn't, so the syntax is not regular. So syntax analysis needs a **stack**, i.e. a pushdown automaton, which is what the recursive-descent parser's call stack provides.
- **It is LL(1):** §3 shows the transformed grammar has no predict-set conflicts. So a deterministic top-down parser with one token of lookahead recognizes it, with no backtracking.

### 4.3 The rules that are context-sensitive go to semantic analysis
Some TORQUE rules can't be expressed by *any* context-free grammar:
- **Declare before use.** A program that declares `x` and later uses `x` has the shape `… w … w …`, where both `w` must be the *same* identifier. The copy language `{ w c w | w ∈ {a,b}* }` is the textbook example of a language that is not context-free (pumping lemma for CFLs), and "declaration … use of the same name" has the same structure.
- **Argument count matches parameter count, for every function.** Matching *one* definition against *one* call is `aⁿbⁿ`-like, and that alone *is* context-free. What makes the rule non-context-free is that a program has many functions, each with its own (name, parameter count) pair, and every call must match the pair with the same name. That is again the copy-language structure: the information written at the definitions must be repeated, in matching form, at the uses.
- **Type agreement**, no redeclaration in the same scope, unique `gear` labels.

These are **context-sensitive** (Type 1) properties. Instead of using a context-sensitive grammar, which has no practical parser, the compiler does what every real compiler does. The parser accepts a context-free *superset* of valid programs, and semantic analysis (Phase 4) checks the context-sensitive rules with a **symbol table** and **attribute evaluation**. This split is the reason the course separates syntax analysis from semantic analysis.

---

## 5. Compiler architecture

### 5.1 Pipeline
```mermaid
flowchart LR
    SRC[/"program.trq<br/>(source text)"/] --> LEX
    LEX["① Lexer<br/>lexer.c<br/>DFA + two-buffer input"] -->|"token stream<br/>(type, lexeme, line:col, value)"| PAR
    PAR["② Parser<br/>parser.c<br/>recursive descent, LL(1)<br/>panic-mode recovery"] -->|"AST"| SEM
    SEM["③ Semantic analysis<br/>semantic.c + symtab.c<br/>scopes, types, overloads"] -->|"annotated AST<br/>+ symbol table"| TAC
    SEM -.->|"--dag"| DAG["DAG builder<br/>dag.c"]
    TAC["④ TAC generator<br/>tac.c<br/>quadruples"] -->|"TAC (quadruples)"| OPT
    OPT["⑤ Optimizer<br/>cfg.c + optimizer.c<br/>basic blocks, CFG,<br/>local/global/loop passes"] -->|"optimized TAC"| CG
    CG["⑥ Code generator<br/>codegen.c + regalloc.c<br/>instruction selection,<br/>register allocation, peephole"] -->|"VM program"| VM
    VM["⑦ TORQUE VM<br/>vm.c<br/>8-register machine"] --> OUT[/"program output"/]
    DIAG["diag.c<br/>error reporting<br/>file:line:col: error[PHASE]"]
    LEX -.-> DIAG
    PAR -.-> DIAG
    SEM -.-> DIAG
    VM  -.-> DIAG
```

### 5.2 Phases, data passed between them, and how each one can be viewed
"Step" is the order in the pipeline, not the project phase number. The project phases are: lexer = Phase 2, parser = Phase 3, AST/semantics/DAG = Phase 4, TAC = Phase 5, CFG/optimizer = Phase 6, codegen/VM = Phase 7.

| Step | Component (planned file) | Input | Output / data structure | Course concept | CLI flag |
|---|---|---|---|---|---|
| 0 | `main.c` | command line | runs the pipeline up to the requested phase | — | (all) |
| — | `diag.c` | messages from every phase | `file:line:col: error[PHASE]: msg`, error counts | error handling and recovery | — |
| 1 | `lexer.c`, `token.h` | source bytes | `Token { type, lexeme, line, col, value }` stream | regular expressions, DFA, input buffering | `--tokens` |
| 2 | `parser.c` | tokens | AST (`ast.h` nodes) | recursive descent, LL(1), panic-mode recovery | `--parse-trace` |
| 3 | `ast.c` | — | AST node types plus pretty-printer | abstract syntax trees | `--ast` |
| 4 | `symtab.c`, `semantic.c` | AST | annotated AST (types, symbol refs, conversion nodes) and the symbol table (scope stack) | SDD/SDT, S- and L-attributed definitions, scopes, type checking, overloading | `--symbols` |
| 5 | `dag.c` | expression ASTs / basic blocks | DAG with shared common subexpressions | DAG construction | `--dag` |
| 6 | `tac.c` | annotated AST | list of quadruples `(op, arg1, arg2, result)` with labels and temporaries | three-address code | `--tac` |
| 7 | `cfg.c` | TAC | basic blocks + control-flow graph | leaders algorithm, CFG | `--cfg` |
| 8 | `optimizer.c` | CFG / TAC | optimized TAC plus a per-pass change log | constant folding/propagation, CSE, copy propagation, DCE, loop optimization, global data-flow | `--opt-tac`, `--opt-report` |
| 9 | `codegen.c`, `regalloc.c` | optimized TAC | VM instruction list, register assignment, cost table | instruction selection, cost, register allocation, DAG-based codegen, peephole | `--asm` |
| 10 | `vm.c` | VM instructions | program output, runtime errors | target machine / execution | `--run` (default) |
| — | `tools/grammar_lab/` | `grammar.bnf` / a sub-grammar file | FIRST/FOLLOW, LL(1) table, LR(0)/SLR(1)/CLR(1)/LALR(1) tables, shift-reduce trace, operator-precedence table | parsing theory | separate executable |

### 5.3 Design decisions
- **Error flow:** every phase reports through `diag.c`. The lexer and parser recover and keep going so that several errors are reported in one run. After any phase that reported errors, `main.c` stops the pipeline. Later phases never see broken input, and so never need defensive code for it.
- **Phase isolation:** each phase is one `.c` file with a `.h` that declares only its public API. Everything else is `static`. Each phase can be shown on its own through its CLI flag (CLAUDE.md CLI contract).
- **Memory:** the AST, symbol table and TAC are created once per compilation and freed at exit, either explicitly or through a documented arena allocator (decided in Phase 3/4 and recorded in PROJECT_GUIDE.md).
- **Target:** our own register VM (8 general registers, stack frames, a heap for convoys and arrays), so the compiled program actually runs and register allocation and spilling are visible (interview F2).
- **Theory tools are separate from the compiler.** The LR family of tables (LR(0), SLR, CLR, LALR) is built by `grammar_lab` for a sub-grammar (expressions + `steer`/`detour`, interview F3). The compiler's own parser stays a clean recursive-descent LL(1) parser.
