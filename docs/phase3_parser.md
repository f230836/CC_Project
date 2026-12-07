# Phase 3 — Syntax Analysis

Phase 3 turns the token stream from the lexer into an **abstract syntax tree (AST)**, and reports and recovers from syntax errors. It also provides a separate theory tool, `grammar_lab`, for the parsing-table constructions that the compiler itself does not need: FIRST/FOLLOW, the LL(1) table, LR(0)/SLR(1)/CLR(1)/LALR(1), shift-reduce traces and operator precedence.

Every output shown in this document is real output, copied from the command shown with it. Most of them are also golden files in the test suite.

| File | Role |
|---|---|
| `src/parser.h`, `src/parser.c` | Recursive-descent LL(1) parser with precedence climbing for expressions, panic-mode and phrase-level error recovery, and `--parse-trace` |
| `src/ast.h`, `src/ast.c` | AST node types, construction, freeing and printing (`--ast`) |
| `tools/grammar_lab/grammar_lab.c` | Theory tool: FIRST/FOLLOW, LL(1), LR(0), SLR(1), CLR(1), LALR(1), shift-reduce traces, operator precedence |
| `tools/grammar_lab/expr.bnf`, `steer_detour.bnf`, `dangling_else.bnf` | The sub-grammars used for the LR family (interview answer F3) |
| `tests/valid/parse_*`, `tests/invalid/syn_*`, `tests/grammar_lab/*`, `tests/examples/*.ast.out` | Phase 3 tests |

Contents:
1. [Recursive descent and LL(1)](#1-recursive-descent-and-ll1)
2. [FIRST and FOLLOW sets, the LL(1) table](#2-first-and-follow-sets-the-ll1-table)
3. [Left recursion elimination and left factoring](#3-left-recursion-elimination-and-left-factoring)
4. [Ambiguity and the dangling else](#4-ambiguity-and-the-dangling-else)
5. [Operator-precedence parsing](#5-operator-precedence-parsing)
6. [Bottom-up shift-reduce parsing and the LR family](#6-bottom-up-shift-reduce-parsing-and-the-lr-family)
7. [Syntax errors: detection and recovery](#7-syntax-errors-detection-and-recovery)
8. [The constructs and the AST](#8-the-constructs-and-the-ast)
9. [Limits and how the parser was checked](#9-limits-and-how-the-parser-was-checked)

---

## 1. Recursive descent and LL(1)

The parser in `src/parser.c` is written **directly from the LL(1) grammar** in `docs/grammar.bnf` PART C:

- **One function per non-terminal.** `<if_stmt>` is `parse_if`, `<block>` is `parse_block`, `<declarator>` is `parse_declarator`, and so on. Each function's comment repeats its grammar rule.
- **One token of lookahead** (`parser->current`) selects the production. Because the grammar is LL(1), the predict sets of a non-terminal's alternatives are disjoint, so one token is always enough. The parser never backtracks.
- **Terminals** are matched with `expect(parser, TOK_…)`.
- **Tail-recursive list rules** such as `<stmt_list> ::= <stmt> <stmt_list> | ε` are written as `while` loops. The loop runs while the lookahead is in FIRST(`<stmt>`) and stops at a token of FOLLOW(`<stmt_list>`) = `{ }, gear, idle }`.
- **Expressions** use precedence climbing (§5.1). It is a compact, equivalent form of the chain `<or_expr>` → … → `<mul_expr>` and the `_tail` rules, and it builds the same trees.

`trqc file.trq --parse-trace` shows every decision. Each line gives the production chosen and, in brackets, the lookahead token that selected it. The trace also shows each terminal matched, and the steps of precedence climbing. Here is the start of the trace for `tests/valid/parse_trace_demo.trq`:

```
engine neutral ignite() {
    rpm x = 2 + 3 * 4;
    steer (x > 1) { honk(x); } detour { x -= 1; }      (the file has this on 5 lines)
}
```
```
<program> ::= <top_list>    [next 'engine' 2:1]
  <top_list> ::= <top_item> <top_list>    [next 'engine' 2:1]
    <top_item> ::= <func_def>    [next 'engine' 2:1]
      <func_def> ::= "engine" <ret_type> <func_name> "(" <params> ")" <block>    [next 'engine' 2:1]
        match KW_ENGINE 'engine' 2:1
        <ret_type> ::= "neutral"    [next 'neutral' 2:8]
        match KW_NEUTRAL 'neutral' 2:8
        <func_name> ::= "ignite"    [next 'ignite' 2:16]
        match KW_IGNITE 'ignite' 2:16
        match LPAREN '(' 2:22
        <params> ::= ε    [next ')' 2:23]
        match RPAREN ')' 2:23
        <block> ::= "{" <stmt_list> "}"    [next '{' 2:25]
          match LBRACE '{' 2:25
          <stmt_list> ::= <stmt> <stmt_list>    [next 'rpm' 3:5]
            <stmt> ::= <var_decl>    [next 'rpm' 3:5]
              <var_decl> ::= <type> <declarator_list> ";"    [next 'rpm' 3:5]
                <type> ::= "rpm"    [next 'rpm' 3:5]
                match KW_RPM 'rpm' 3:5
                <declarator_list> ::= <declarator> <decl_tail>    [next 'x' 3:9]
                  <declarator> ::= IDENT <decl_suffix>    [next 'x' 3:9]
                    match IDENT 'x' 3:9
                    <decl_suffix> ::= "=" <expr>    [next '=' 3:11]
                      match ASSIGN '=' 3:11
                      <expr> ::= <or_expr>   (precedence climbing)    [next '2' 3:13]
                      ...
```
and the end of the trace:
```
                <else_part> ::= "detour" <else_tail>    [next 'detour' 6:7]
                  match KW_DETOUR 'detour' 6:7
                  <else_tail> ::= <block>    [next '{' 6:14]
                    <block> ::= "{" <stmt_list> "}"    [next '{' 6:14]
                      ...
                      <stmt_list> ::= ε    [next '}' 8:5]
                      match RBRACE '}' 8:5
          <stmt_list> ::= ε    [next '}' 9:1]
          match RBRACE '}' 9:1
  <top_list> ::= ε    [next end of file 10:1]
accept
```
Reading the indented productions from top to bottom gives the **leftmost derivation** of the program, and the indentation is the parse tree. One difference: expressions are parsed by precedence climbing (§5.1), so inside an expression the trace shows climbing steps (the operator and its level) instead of the PART C rules `<or_expr>` … `<mul_tail>`. They are the same derivation written more compactly.

---

## 2. FIRST and FOLLOW sets, the LL(1) table

`grammar_lab` computes these sets with the textbook fixed-point algorithms:
- **FIRST(A):** for every rule `A ::= Y1 … Yk`, add FIRST(Y1). Add FIRST(Y2) too if Y1 is nullable, and so on. A is nullable if every Yi is.
- **FOLLOW(A):** `$ ∈ FOLLOW(start)`. For a rule `A ::= α B β`, add FIRST(β) to FOLLOW(B), and also FOLLOW(A) if β is nullable.
- **LL(1) table:** `M[A, t]` holds production `A ::= α` for every t in PREDICT = FIRST(α), plus FOLLOW(A) if α is nullable. A cell that gets two productions is a **conflict**.

Run on the whole TORQUE grammar: `grammar_lab docs/grammar.bnf --section LL1 --first-follow --ll1` (golden: `tests/grammar_lab/torque_ll1.expected`). Excerpts:
```
Grammar: docs/grammar.bnf section LL1 — 70 non-terminals, 58 terminals (+ $), start symbol <program>
...
  FIRST(<expr>) = { (, rpm, fuel, car, IDENT, INT_LIT, -, CHAR_LIT, not, FLOAT_LIT, STRING_LIT, on, off }
  FIRST(<stmt>) = { rpm, fuel, car, convoy, ignition, IDENT, bolted, steer, gearbox, laps, cruise, rev, brake, bypass, exhaust, honk, refuel }
...
  FOLLOW(<stmt_list>) = { }, gear, idle }
  FOLLOW(<else_part>) = { rpm, fuel, car, convoy, ignition, IDENT, bolted, }, steer, gearbox, gear, idle, laps, cruise, rev, brake, bypass, exhaust, honk, refuel }
...
  <stmt>
       37 on rpm fuel car convoy ignition bolted    (<stmt> ::= <var_decl>)
       38 on IDENT    (<stmt> ::= <ident_stmt>)
       39 on steer    (<stmt> ::= <if_stmt>)
       40 on gearbox    (<stmt> ::= <switch_stmt>)
       ...
  <else_part>
       63 on detour    (<else_part> ::= "detour" <else_tail>)
       64 on rpm fuel car convoy ignition IDENT bolted } steer gearbox gear idle laps cruise rev brake bypass exhaust honk refuel    (<else_part> ::= ε)
...
  0 conflicts: the grammar is LL(1)
```
The table has 58 terminal columns, so it is printed row by row: for each production, the terminals whose cell holds it. Small grammars are printed as a grid (see §3).

The parser's `switch` statements are this table. For example, `parse_stmt` switches on exactly the terminals listed for productions 37–48. `detour` is not in FOLLOW(`<else_part>`), so the choice between `"detour" <else_tail>` and `ε` never conflicts (§4).

**Cross-check.** The 24 FOLLOW sets printed by the independent Python checker used in Phase 1 (`grammar.bnf` PART D) were compared with grammar_lab's, one by one, and all 24 are identical. Both programs report 0 conflicts.

---

## 3. Left recursion elimination and left factoring

`grammar.bnf` PART A is the grammar as first written from the spec. It is natural to read, but it is **not LL(1)**:
- it is **left-recursive**: `<stmt_list> ::= <stmt_list> <stmt> | ε`, and `<add_expr> ::= <add_expr> <add_op> <mul_expr> | <mul_expr>`;
- it has **common prefixes**: `<stmt> ::= <assign_stmt> ";" | <call_stmt>` both start with IDENT, and the three `<if_stmt>` alternatives all start with `"steer" "(" <expr> ")" <block>`.

PART B applies the two transformations step by step:
- **Left recursion elimination:** `A ::= A α | β` becomes `A ::= β A'` and `A' ::= α A' | ε`.
- **Left factoring:** `A ::= α β1 | α β2` becomes `A ::= α A'` and `A' ::= β1 | β2`.

The result is PART C. grammar_lab shows the effect directly:

`grammar_lab docs/grammar.bnf --section ORIGINAL --ll1` (golden: `torque_original_ll1`):
```
  CONFLICT M[<stmt>, IDENT]: productions 34 and 35
  CONFLICT M[<if_stmt>, steer]: productions 56 and 57
  CONFLICT M[<if_stmt>, steer]: productions 56 and 58
  CONFLICT M[<add_expr>, (]: productions 99 and 100
  CONFLICT M[<primary>, IDENT]: productions 111 and 112
  ...
  142 conflicts: the grammar is NOT LL(1)
```
`grammar_lab docs/grammar.bnf --section LL1 --ll1` gives `0 conflicts: the grammar is LL(1)` (§2).

The same thing on the small expression grammar `tools/grammar_lab/expr.bnf` (left-recursive), printed as a grid (golden: `expr_first_follow_ll1`):
```
LL(1) parsing table M[A, t]  (cell = production number; a cell with two numbers is a conflict)
  CONFLICT M[<expr>, (]: productions 1 and 2
  CONFLICT M[<expr>, IDENT]: productions 1 and 2
  ...
                +       -       *       /       (       )       IDENT   $
  <expr>                                        1/2             1/2
  <term>                                        4/5             4/5
  <factor>                                      7               8
  8 conflicts: the grammar is NOT LL(1)
```
With left recursion, `<expr> ::= <expr> "+" <term>` and `<expr> ::= <term>` both start with FIRST(`<term>`), so one token can't choose between them. (A recursive-descent function for `<expr>` would also call itself forever.)

**Associativity after the transformation.** In PART C, `a - b - c` derives through the right-recursive `<add_tail>`, so the parse tree leans right. Precedence climbing builds the AST **left-deep** anyway, as `(a - b) - c`, because a left-associative operator's right operand is parsed at a higher level (§5.1). Test `parse_expressions` shows it:
```
      Honk @18:5
        arg: Binary - @18:20
          left: Binary - @18:16
            left: Binary - @18:12
              left: VarRef a @18:10
              right: VarRef b @18:14
            right: VarRef c @18:18
          right: VarRef d @18:22
```

---

## 4. Ambiguity and the dangling else

The ambiguity questions are settled in the grammar itself (`phase1_design.md` §2):

- **Expressions.** Precedence levels and associativity are built into the grammar's layers. Relational and equality operators (levels 5 and 6 in LANGUAGE_SPEC §4.1, which counts from the highest precedence; levels 4 and 3 in the parser's table in §5.1, which counts from the lowest) are **non-associative**, so `a < b < c` is a syntax error, not a silent `(a < b) < c`.
- **Dangling else.** In C, `if (a) if (b) s1; else s2;` is ambiguous: the `else` can belong to either `if`. TORQUE **requires braces** after `steer` and `detour`. A `detour` can therefore only follow the `}` of the `steer` block it belongs to, and the grammar is unambiguous. LL(1) proof: `detour ∉ FOLLOW(<else_part>)` (§2).

**Demonstration with LR tables.** `dangling_else.bnf` is the C-style grammar without braces. `steer_detour.bnf` is TORQUE's grammar, with braces. Golden files: `dangling_else_conflicts`, `steer_detour_all`.

| Grammar | LR(0) | SLR(1) | CLR(1) | LALR(1) |
|---|---|---|---|---|
| `dangling_else.bnf` (no braces) | 1 conflict | 1 conflict | 1 conflict | 1 conflict |
| `steer_detour.bnf` (TORQUE, braces) | 1 conflict (ε-reduce, see §6) | **0** | **0** | **0** |

```
  CONFLICT in state 8 on 'detour': shift 9 / reduce 1 (<stmt> ::= "steer" "(" IDENT ")" <stmt>)
```
The conflict is genuine ambiguity: no amount of lookahead removes it. yacc resolves it by **preferring the shift**, which binds the `detour` to the nearest `steer`. grammar_lab's trace does the same (step 12):
```
  12    0 steer 2 ( 4 IDENT 6 ) 7 steer 2 ( 4 IDENT 6 ) 7 <stmt> 8   detour honk ; $                          shift 9  (conflict: shift chosen)
```
In TORQUE there is nothing to resolve. In test `parse_if_dangling_else`, the inner `detour` (line 14) attaches to the inner `If` and the outer `detour` (line 17) to the outer `If`:
```
      If @8:5
        ...
        then: Block @8:22
          If @11:5
            ...
            else: Block @14:18
              Honk @15:13
        else: Block @17:14
          Honk @18:9
```
Writing C style is a syntax error (test `syn_braces_required`):
```
tests/invalid/syn_braces_required.trq:6:15: error[SYN]: expected '{', found 'steer'
tests/invalid/syn_braces_required.trq:7:15: error[SYN]: expected '{', found 'honk'
tests/invalid/syn_braces_required.trq:8:5: error[SYN]: expected a statement, found 'detour'
tests/invalid/syn_braces_required.trq:9:16: error[SYN]: expected '{', found 'honk'
```

---

## 5. Operator-precedence parsing

### 5.1 In the compiler: precedence climbing

`parse_expr` and `parse_binary` in `src/parser.c` parse binary expressions by **precedence climbing**, driven by the table `BINARY_OPERATORS`:

| Level (higher binds tighter) | Operators | Associativity |
|---|---|---|
| 1 | `or` | left |
| 2 | `and` | left |
| 3 | `==` `!=` | non-associative |
| 4 | `<` `<=` `>` `>=` | non-associative |
| 5 | `+` `-` | left |
| 6 | `*` `/` `%` | left |

Unary `-` and `not` (spec level 2) are handled below this table by `parse_unary`, so they bind tighter than every binary operator.

**Algorithm.** `parse_binary(min_level)`:
1. Parse one operand with `parse_unary`.
2. While the next token is a binary operator whose level is ≥ `min_level`: consume it, parse its right operand with `parse_binary(level + 1)`, and combine the two into a Binary node, which becomes the new left operand.

Using `level + 1` for the right side is what makes operators of equal level group to the **left**. For the non-associative levels, a second operator of the same level directly after the first is reported as a syntax error. Parsing then continues as if the operators were grouped left, so no tokens are skipped.

The `--parse-trace` lines `operator '+' (level 5, left-associative): its right operand needs level >= 6` and `build Binary '*'` show each step. For `2 + 3 * 4` (§1), `+` is level 5, so its right side is parsed with min level 6. That inner call takes `3 * 4` (level 6 ≥ 6) and returns before the `+` is combined. Result: `2 + (3 * 4)`.

Test `parse_expressions` checks every rule of the spec's precedence table, for example `a < b == c < d` → `(a < b) == (c < d)`, `not t == f` → `(not t) == f`, `- - a * b` → `(-(-a)) * b`, and `t or f and t` → `t or (f and t)`. Test `syn_chained_comparison`:
```
tests/invalid/syn_chained_comparison.trq:6:16: error[SYN]: comparisons cannot be chained: '<' after '<' (use 'and' to combine them)
tests/invalid/syn_chained_comparison.trq:7:17: error[SYN]: comparisons cannot be chained: '!=' after '==' (use 'and' to combine them)
tests/invalid/syn_chained_comparison.trq:9:21: error[SYN]: comparisons cannot be chained: '>=' after '<=' (use 'and' to combine them)
```
(Line 8, `a < b == b < c`, mixes the two levels and is accepted.)

### 5.2 In grammar_lab: the classical operator-precedence parser

`grammar_lab --opp` builds the operator-precedence relations for an **operator grammar**, one with no ε-productions and no two adjacent non-terminals. It checks that property first, then uses the textbook construction:
- **LEADING(A)** = the terminals that can appear first in a string derived from A, possibly after one non-terminal. **TRAILING(A)** is the same from the right.
- Relations:
  - `a =· b` if a and b are adjacent in a right-hand side, or separated only by one non-terminal;
  - `a <· b` for every b in LEADING(B) when a is followed by non-terminal B;
  - `a ·> b` for every a in TRAILING(B) when B is followed by b;
  - `$ <·` LEADING(start), and TRAILING(start) `·> $`.

`grammar_lab tools/grammar_lab/expr.bnf --opp --opp-parse "IDENT + IDENT * ( IDENT - IDENT )"` (golden: `expr_operator_precedence`):
```
  LEADING(<expr>) = { +, -, *, /, (, IDENT }   TRAILING(<expr>) = { +, -, *, /, ), IDENT }
  LEADING(<term>) = { *, /, (, IDENT }   TRAILING(<term>) = { *, /, ), IDENT }
  LEADING(<factor>) = { (, IDENT }   TRAILING(<factor>) = { ), IDENT }
          +        -        *        /        (        )        IDENT    $
  +       .>       .>       <.       <.       <.       .>       <.       .>
  -       .>       .>       <.       <.       <.       .>       <.       .>
  *       .>       .>       .>       .>       <.       .>       <.       .>
  /       .>       .>       .>       .>       <.       .>       <.       .>
  (       <.       <.       <.       <.       <.       =.       <.
  )       .>       .>       .>       .>                .>                .>
  IDENT   .>       .>       .>       .>                .>                .>
  $       <.       <.       <.       <.       <.                <.
  0 conflicts
```
`+ <. *` (the `*` is reduced first) and `+ .> +` (left associativity) can be read straight from the table.

**Parsing.** Compare the topmost terminal on the stack with the next input token: `<.` or `=.` means shift, `.>` means reduce. A reduce pops the handle, back to the terminal that is `<.` to the last one popped, and pushes a non-terminal `N`. This is a skeletal parse: it does not record which production applied.
```
  step  stack                          input                                    relation  action
  1     $                              IDENT + IDENT * ( IDENT - IDENT ) $      <.        shift
  2     $ IDENT                        + IDENT * ( IDENT - IDENT ) $            .>        reduce handle 'IDENT' to N
  ...
  12    $ N + N * ( N - IDENT          ) $                                      .>        reduce handle 'IDENT' to N
  13    $ N + N * ( N - N              ) $                                      .>        reduce handle 'N - N' to N
  14    $ N + N * ( N                  ) $                                      =.        shift
  15    $ N + N * ( N )                $                                        .>        reduce handle '( N )' to N
  16    $ N + N * N                    $                                        .>        reduce handle 'N * N' to N
  17    $ N + N                        $                                        .>        reduce handle 'N + N' to N
  18    $ N                            $                                                  accept
  input ACCEPTED
```

---

## 6. Bottom-up shift-reduce parsing and the LR family

TORQUE's own parser is top-down. The bottom-up methods are demonstrated in `grammar_lab` on the agreed sub-grammars (interview F3: the full grammar's CLR(1) automaton would have thousands of states and nobody could read it).

**Construction** (functions in `grammar_lab.c`):
- **Augmentation:** production 0 is `<S'> ::= S`.
- **`closure`:** while an item has the dot before a non-terminal B, add every `B ::= . γ`. For LR(1) items `[A ::= α . B β, a]`, each new item gets every lookahead b in FIRST(β a).
- **`goto_set`:** move the dot over symbol X, then take the closure.
- **`build_automaton`:** the canonical collection. Start from the closure of `[S' ::= . S]` (with lookahead `$` for LR(1)) and add GOTO(I, X) for every state I and symbol X until nothing new appears.
- **`build_lr_table`:**
  - shift on a terminal that follows the dot;
  - for a complete item `A ::= α .`, reduce on **every** terminal (LR(0)), on **FOLLOW(A)** (SLR(1)), or on the item's **lookahead** (CLR(1) and LALR(1));
  - accept on `$` for `S' ::= S .`.
  - A cell with two actions is a conflict, and the tool names it.
- **`merge_cores`:** LALR(1) merges the CLR(1) states that have the same core (the same items when lookaheads are ignored), uniting their lookaheads.

**Results** (`--lr0 --slr --clr --lalr`):

| Grammar | LR(0) | SLR(1) | CLR(1) | LALR(1) |
|---|---|---|---|---|
| `expr.bnf` | 16 states, **6 conflicts** | 0 conflicts | 30 states, 0 conflicts | 30 → **16** states, 0 conflicts |
| `steer_detour.bnf` | 19 states, 1 conflict | 0 | 42 states, 0 | 42 → 19 states, 0 |
| `dangling_else.bnf` | 11 states, 1 | 1 | 20 states, 1 | 20 → 11 states, 1 |

What each column shows:
- **LR(0) vs SLR(1)** (`expr.bnf`): in state 2, `<expr> ::= <term> .` is complete, but `*` may still follow it.
  ```
    CONFLICT in state 2 on '*': shift 8 / reduce 3 (<expr> ::= <term>)
  ```
  LR(0) reduces on every token, so it conflicts. SLR(1) reduces only on FOLLOW(`<expr>`) = `{ +, -, ), $ }`, which leaves `*` to the shift. In `steer_detour.bnf`, LR(0) conflicts because it reduces `<else_part> ::= ε` even on `detour`; SLR(1) doesn't, since `detour ∉ FOLLOW(<else_part>)`.
- **CLR(1) vs LALR(1):** CLR(1) splits states by lookahead. `<expr> ::= <term> .` exists both with lookaheads `[+ - $]` (top level) and `[+ - )]` (inside parentheses):
  ```
    I2:
        <expr> ::= <term> .    lookaheads [+ - $]
        <term> ::= <term> . "*" <factor>    lookaheads [+ - * / $]
    ...
    I11:
        <expr> ::= <term> .    lookaheads [+ - )]
        <term> ::= <term> . "*" <factor>    lookaheads [+ - * / )]
  ```
  LALR(1) merges such pairs (`L2 = I2 + I11`), going from 30 states to 16 with no new conflict. The merged table here equals the SLR(1) table.

The SLR(1) table for `expr.bnf` (golden: `expr_slr_clr_lalr`):
```
  state | +       -       *       /       (       )       IDENT   $      | <expr> <term> <factor>
  0     |                                 s4              s5             | 1      2      3
  1     | s6      s7                                              acc    |
  2     | r3      r3      s8      s9              r3              r3     |
  3     | r6      r6      r6      r6              r6              r6     |
  4     |                                 s4              s5             | 10     2      3
  5     | r8      r8      r8      r8              r8              r8     |
  6     |                                 s4              s5             |        11     3
  7     |                                 s4              s5             |        12     3
  8     |                                 s4              s5             |               13
  9     |                                 s4              s5             |               14
  10    | s6      s7                              s15                    |
  11    | r1      r1      s8      s9              r1              r1     |
  12    | r2      r2      s8      s9              r2              r2     |
  13    | r4      r4      r4      r4              r4              r4     |
  14    | r5      r5      r5      r5              r5              r5     |
  15    | r7      r7      r7      r7              r7              r7     |
  0 conflicts: the grammar is SLR(1)
```

**Shift-reduce trace.** `grammar_lab tools/grammar_lab/expr.bnf --parse "IDENT + IDENT * IDENT" --with slr` (golden: `expr_parse_slr`). The stack alternates states and symbols. A reduce by `A ::= β` pops |β| symbols, then pushes A and GOTO[state, A]:
```
  step  stack                                                        input                                    action
  1     0                                                            IDENT + IDENT * IDENT $                  shift 5
  2     0 IDENT 5                                                    + IDENT * IDENT $                        reduce 8: <factor> ::= IDENT
  3     0 <factor> 3                                                 + IDENT * IDENT $                        reduce 6: <term> ::= <factor>
  4     0 <term> 2                                                   + IDENT * IDENT $                        reduce 3: <expr> ::= <term>
  5     0 <expr> 1                                                   + IDENT * IDENT $                        shift 6
  6     0 <expr> 1 + 6                                               IDENT * IDENT $                          shift 5
  7     0 <expr> 1 + 6 IDENT 5                                       * IDENT $                                reduce 8: <factor> ::= IDENT
  8     0 <expr> 1 + 6 <factor> 3                                    * IDENT $                                reduce 6: <term> ::= <factor>
  9     0 <expr> 1 + 6 <term> 11                                     * IDENT $                                shift 8
  10    0 <expr> 1 + 6 <term> 11 * 8                                 IDENT $                                  shift 5
  11    0 <expr> 1 + 6 <term> 11 * 8 IDENT 5                         $                                        reduce 8: <factor> ::= IDENT
  12    0 <expr> 1 + 6 <term> 11 * 8 <factor> 13                     $                                        reduce 4: <term> ::= <term> "*" <factor>
  13    0 <expr> 1 + 6 <term> 11                                     $                                        reduce 1: <expr> ::= <expr> "+" <term>
  14    0 <expr> 1                                                   $                                        accept
  input ACCEPTED
```
At step 9 the parser **shifts** `*` instead of reducing `<expr> + <term>`, because state 11 says `s8` on `*`. That is precedence emerging from the table. The sequence of reductions read backwards is the **rightmost derivation**.

A rejected input stops at the first empty cell (golden: `expr_parse_rejected`):
```
  6     0 <expr> 1 + 6                                               * IDENT $                                error: no action for state 6 on '*'
  input REJECTED
```

---

## 7. Syntax errors: detection and recovery

**Detection.** A syntax error is detected as soon as the lookahead token is not in the predict set of any alternative, or does not match the expected terminal. This is the LL(1) **valid-prefix property**: the error is reported at the first token that cannot continue a valid program. Every message has the format `file:line:col: error[SYN]: message`. Most have the form `expected X, found Y`, where X comes from `token_type_text` (e.g. `';'`, `'{' or 'steer' after 'detour'`).

**Recovery.** The parser keeps going so that one run reports several errors (LANGUAGE_SPEC.md §10, interview F1):

1. **Panic mode** (the main strategy).
   - After an error the parser sets `panicking`. While it is set, no error is reported, no token is matched, `check()` is always false and every loop stops. So the parse functions return quickly, each giving back a partial node. A missing expression is a `NODE_ERROR`; other missing parts (a `laps` init, a branch not parsed) are `NULL`, which `--ast` prints as `(missing)`. No tree with errors ever reaches Phase 4.
   - The return stops at the nearest **statement list**, which calls `synchronize_statement`. That skips tokens up to a synchronizing token:
     - a `;`, which is consumed: the broken statement ends there;
     - a `}`;
     - a keyword that starts a statement or clause (`steer gearbox laps cruise rev brake bypass exhaust honk refuel bolted` or a type keyword, `gear idle engine`).

     Parsing then continues with the next statement.
   - Three refinements avoid cascades of false errors:
     - A `{ … }` group is skipped **whole**, together with any `detour` branch after it, so the body of a broken `steer` header is not parsed as loose statements.
     - If the error happened **inside parentheses** the statement opened, the rest of the parenthesized part is skipped first. A `laps` header's `;` and keywords (`laps (bolted rpm i …`) are then not taken as statements. The same applies inside an **array initializer** `{ … }`, whose `}` must not be taken as the end of a block.
     - At `engine` or end of file the panic stays on, so the enclosing blocks don't each report their missing `}` again.
     - An `steer` right after `detour` is skipped too (it continues the broken else-if chain), so a too-deep chain gives one error.
     - After a skipped `= { … }` group, a following `;` is skipped with it.
     - A misplaced `gear`/`idle` clause inside a block (outside any gearbox) is reported once as "'gear' clause outside a gearbox"; its head is skipped and its statements are parsed as part of the block (`skip_misplaced_clause`).
     - A type keyword that cannot start an expression (`convoy(1)`, `ignition(1)`) is skipped with the error, so recovery does not resume at it as if a declaration began.
   - At the **top level**, `synchronize_top_level` skips to the next `engine`, or to a type or `bolted` that follows a `;` or `}`. It skips brace groups whole, so a function with a broken header is skipped together with its body.
   - In a **gearbox**, a broken clause head, or a statement outside any clause ("expected 'gear', 'idle' or '}'"), is skipped up to the next `gear`, `idle` or `}` (`synchronize_clause`; at `engine` or end of file the panic stays on).
2. **Phrase-level recovery** (three local repairs). The error is reported and parsing goes on as if the input were correct, without panic mode:
   - a `;` missing at the end of a line or before `}`, reported **after the previous token** (where it belongs);
   - a `)` missing before `{`;
   - a `rev` body without braces (`rev stmt cruise (c);`): the one statement is taken as the body, so the `cruise (c);` after it is not parsed as a new while loop.

   Two related cases are reported without panic and then parsed anyway: a chained comparison (§5.1), and a `gear` after `idle:` or a second `idle:`.
3. **Progress guarantee.** If a statement reported an error without consuming any token, one token is skipped before synchronizing, so the parser cannot loop forever.

Real output for `tests/invalid/syn_missing_semicolon.trq`, where the `;` is missing on lines 5, 7, 8 and 10:
```
tests/invalid/syn_missing_semicolon.trq:5:14: error[SYN]: expected ';' after '5'
tests/invalid/syn_missing_semicolon.trq:7:11: error[SYN]: expected ';' after 'y'
tests/invalid/syn_missing_semicolon.trq:8:12: error[SYN]: expected ';' after ')'
tests/invalid/syn_missing_semicolon.trq:10:15: error[SYN]: expected ';', found 'honk'
trqc: 4 errors; stopped after syntax analysis
```
`tests/invalid/syn_for_errors.trq`: four broken `laps` headers give exactly four errors, and the statement after them is parsed normally:
```
tests/invalid/syn_for_errors.trq:5:11: error[SYN]: expected a declaration or an assignment, found 'bolted'
tests/invalid/syn_for_errors.trq:6:20: error[SYN]: expected ';', found ','
tests/invalid/syn_for_errors.trq:7:29: error[SYN]: expected an assignment (the loop step), found '5'
tests/invalid/syn_for_errors.trq:8:27: error[SYN]: expected ';', found ')'
trqc: 4 errors; stopped after syntax analysis
```
`tests/invalid/syn_missing_brace_next_function.trq` has three blocks left open before the next function. The error is reported once, not three times:
```
tests/invalid/syn_missing_brace_next_function.trq:8:1: error[SYN]: expected '}', found 'engine'
trqc: 1 error; stopped after syntax analysis
```
The trace shows recovery as it happens (`tests/invalid/syn_trace_recovery.trq`, line 4 is `rpm x = (1 + ;`):
```
                                    <unary_expr> ::= <primary>    [next ';' 4:13]
tests/invalid/syn_trace_recovery.trq:4:18: error[SYN]: expected an expression, found ';'
          recovery: skipped 1 token, resuming at 'honk' 5:5
          <stmt_list> ::= <stmt> <stmt_list>    [next 'honk' 5:5]
            <stmt> ::= <output_stmt>    [next 'honk' 5:5]
```
**Lexical and syntax errors together.** The parser pulls tokens from the lexer on demand, so both run in one pass, and their errors appear in source order (`syn_lexical_and_syntax`):
```
tests/invalid/syn_lexical_and_syntax.trq:5:13: error[LEX]: malformed number '9mm'
tests/invalid/syn_lexical_and_syntax.trq:6:15: error[LEX]: illegal character '@'
tests/invalid/syn_lexical_and_syntax.trq:6:17: error[SYN]: expected ';', found '3'
tests/invalid/syn_lexical_and_syntax.trq:7:12: error[SYN]: expected ')', found 'y'
trqc: 4 errors; stopped after syntax analysis
```
If there is any error, the pipeline stops after syntax analysis (exit code 1) and no AST is printed.

All syntax-error tests: `syn_missing_semicolon`, `syn_chained_comparison`, `syn_assignment_not_expression`, `syn_braces_required`, `syn_gearbox_errors`, `syn_for_errors`, `syn_expression_errors`, `syn_top_level_errors`, `syn_missing_brace_next_function`, `syn_missing_brace_eof`, `syn_lexical_and_syntax`, `syn_nesting_too_deep`, `syn_nesting_gearbox`, `syn_nesting_else_if`, `syn_long_expression`, `syn_misplaced_clause`, `syn_recovery_cascades`, `syn_do_while_errors`, `syn_trace_recovery`. Each has a golden file with the exact `line:col` of every error.

---

## 8. The constructs and the AST

Each construct named in the brief has a parse function, a valid test and an invalid test:

| Construct | TORQUE | Parse function | Valid test | Invalid test |
|---|---|---|---|---|
| IF / IF-ELSE / else-if / nested IF | `steer` / `detour` / `detour steer` | `parse_if` | `parse_if_dangling_else` | `syn_braces_required` |
| SWITCH / CASE / DEFAULT | `gearbox` / `gear` / `idle` | `parse_gearbox`, `parse_gear_clause`, `parse_idle_clause` | `parse_gearbox` | `syn_gearbox_errors`, `syn_misplaced_clause` |
| FOR | `laps` | `parse_for`, `parse_for_init` | `parse_loops` | `syn_for_errors` |
| WHILE | `cruise` | `parse_while` | `parse_loops` | `syn_braces_required` |
| DO-WHILE | `rev … cruise` | `parse_do_while` | `parse_loops` | `syn_do_while_errors` |
| Function definition | `engine T name(params) { }` | `parse_func_def`, `parse_params`, `parse_param` | `parse_program_structure` | `syn_top_level_errors` |
| Declarations, assignments, calls, I/O, brake/bypass/exhaust | | `parse_var_decl`, `parse_ident_stmt`, `parse_honk`, `parse_refuel`, `parse_jump`, `parse_return` | `parse_statements` | `syn_assignment_not_expression`, `syn_expression_errors` |

**The AST** (`src/ast.h`). One `Node` struct holds a `kind`, the `line:column` of the token that identifies the node, and a union with the fields of each kind. Program structure: `FuncDef`, `Param`, `VarDecl`, `Declarator`. Statements: `Block`, `Assign`, `CallStmt`, `If`, `Gearbox`, `ModeClause`, `For`, `While`, `DoWhile`, `Break`, `Continue`, `Return`, `Honk`, `Refuel`. Expressions: `Binary`, `Unary`, `Cast`, `Call`, `Index`, `VarRef` and the literals.

It is *abstract*:
- parentheses, `;` and keywords are not stored;
- a `detour steer` chain becomes nested `If` nodes;
- `laps`'s declaration init becomes an ordinary `VarDecl`;
- the left-factored helper rules (`<ident_tail>`, `<decl_suffix>`) leave no nodes.

`trqc tests/valid/parse_trace_demo.trq --ast` as it printed at the end of Phase 3 (since Phase 4 the same command also prints types, folded values and symbols, e.g. `Binary + : rpm = 14`; see phase4_semantics.md §1):
```
Program @1:1
  FuncDef ignite -> neutral @2:16
    body: Block @2:25
      VarDecl rpm @3:5
        Declarator x @3:9
          init: Binary + @3:15
            left: IntLit 2 @3:13
            right: Binary * @3:19
              left: IntLit 3 @3:17
              right: IntLit 4 @3:21
      If @4:5
        condition: Binary > @4:14
          left: VarRef x @4:12
          right: IntLit 1 @4:16
        then: Block @4:19
          Honk @5:9
            arg: VarRef x @5:14
        else: Block @6:14
          Assign -= @7:11
            target: VarRef x @7:9
            value: IntLit 1 @7:14
```
`--ast` is built in Phase 3, so the tree can be checked here. Phase 4 adds the type annotations and the symbol references to the same printout. All 14 example programs parse, and their ASTs are golden files (`tests/examples/*.ast.out`).

---

## 9. Limits and how the parser was checked

**Nesting limit.** Blocks, gearboxes, brace-less `rev` bodies (the phrase-level repair), parentheses, unary operators, binary operators of one chain and `detour steer` chains may nest at most **500** levels together (`PARSER_MAX_NESTING`). Each binary operator of a chain such as `x + x + … + x` makes the tree one level deeper, so it counts too; this was added at the Phase 4 gate, where a 10000-term chain overflowed the stack of semantic analysis (tests `syn_long_expression`, 20000 terms, one error; `sem_long_expression`, 399 operators, accepted). A gearbox counts as a level of its own because its clauses hold statements without braces. Deeper input is one syntax error, `nesting too deep (more than 500 levels …)` (tests `syn_nesting_too_deep` with 600 parentheses, `syn_nesting_gearbox` with 600 nested gearboxes, `syn_nesting_else_if` with a 700-link else-if chain), instead of overflowing the C stack in this or a later phase. Test `parse_nesting_limit` (490 parentheses and 480 unary minus signs) shows that legal deep nesting is accepted. The spec sets no nesting limit; 500 is far beyond any real program.

**Verification:**
- **Golden tests:** 9 valid and 13 invalid parser programs, 14 example ASTs and 15 grammar_lab runs. Every AST in the valid tests was read and checked by hand against the spec's precedence and grouping rules.
- **Independent oracle:** a table-driven LL(1) recognizer, generated from PART C in Phase 1 (scratch tool, not part of the project), was re-run at the Phase 3 gate on the 40 parser test programs and examples (`tests/valid/parse_*`, `tests/invalid/syn_*`, `examples/*`). It agrees with trqc on accept/reject for 37. The 3 differences are expected: they are the nesting-limit tests (`syn_nesting_too_deep`, `syn_nesting_gearbox`, `syn_nesting_else_if`), which are valid grammar but exceed the parser's 500-level limit.
- **Mutation fuzzing:** 1500 random mutants of the example programs (tokens deleted, duplicated, swapped or inserted). trqc never crashed or hung (every exit code 0 or 1), and agreed with the oracle on accept/reject every time. (The mutants are no deeper than the examples. The Phase 3 gate review found that 8000 nested gearboxes overflowed the stack, because a gearbox did not count as a nesting level; that is fixed and tested by `syn_nesting_gearbox`.)
- **Known limit of the gearbox labels (spec, not parser):** a label is `INT_LIT` or `"-" INT_LIT`, and the literal 2147483648 is out of range, so no `gear` label can equal −2147483648 (the same limit as LANGUAGE_SPEC §2.6 for expressions). A `idle:` clause still handles that value.
- **grammar_lab cross-check:** its FOLLOW sets for PART C match the independent Phase 1 checker on all 24 non-terminals it prints. Its LR results match the textbook: the expression grammar is not LR(0) but is SLR(1); CLR has 30 states and LALR merges them to 16.

**Demo commands** (also in PROJECT_GUIDE.md §7):
```
.\trqc.exe tests\valid\parse_trace_demo.trq --parse-trace
.\trqc.exe tests\valid\parse_expressions.trq --ast
.\trqc.exe tests\invalid\syn_for_errors.trq --ast
tools\grammar_lab\grammar_lab.exe docs\grammar.bnf --section LL1 --first-follow --ll1
tools\grammar_lab\grammar_lab.exe docs\grammar.bnf --section ORIGINAL --ll1
tools\grammar_lab\grammar_lab.exe tools\grammar_lab\expr.bnf --lr0 --slr --clr --lalr
tools\grammar_lab\grammar_lab.exe tools\grammar_lab\expr.bnf --parse "IDENT + IDENT * IDENT" --with slr
tools\grammar_lab\grammar_lab.exe tools\grammar_lab\expr.bnf --opp --opp-parse "IDENT + IDENT * ( IDENT - IDENT )"
tools\grammar_lab\grammar_lab.exe tools\grammar_lab\dangling_else.bnf --slr --parse "steer ( IDENT ) steer ( IDENT ) honk ; detour honk ;"
```
