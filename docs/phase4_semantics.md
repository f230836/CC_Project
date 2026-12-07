# Phase 4 — Syntax-Directed Translation and Semantic Analysis

**Files:** `src/semantic.{c,h}` (type checking, scopes, overloads), `src/symtab.{c,h}` (symbol table), `src/dag.{c,h}` (expression DAGs), `src/ast.{c,h}` (annotations, `Widen` nodes).
**Commands:**
```
trqc file.trq --ast       # the AST annotated with type, constant value (val) and symbol of every node
trqc file.trq --symbols   # every scope and its symbols
trqc file.trq --dag       # the DAG of the expressions of every statement
```
Every semantic error is reported as `file:line:col: error[SEM]: message`. All of them are reported (the analysis does not stop at the first one), and then the pipeline stops: `trqc: N errors; stopped after semantic analysis`.

All output below is real output of `trqc`, copied from the golden files in `tests/expected/` (the `sem_attributes --symbols` excerpt in §5 was produced by the same command; that test's golden pins `--ast`).

---

## 1. How the analysis runs

`semantic_analyze(program)` makes two passes over the AST:

| Pass | What it does | Why |
|---|---|---|
| 1a | Registers every function signature in the global function namespace (with overloads) and checks the entry point. | Functions may be called before their definition (LANGUAGE_SPEC §8). |
| 1b | Declares every global variable and checks its initializer (a literal). | A global is visible in every function body, even one written before it (§6.4). |
| 2 | Checks every function body in order: scopes, declarations, statements, expressions, return paths. | |

Inside a body, the walk is one depth-first left-to-right traversal. Each declaration is entered into the symbol table **after** its initializer is checked, so `rpm x = x + 1;` uses an outer `x` or reports `'x' is not declared` (§6.1).

The results are written into the AST itself (fields added to `Node` in `ast.h`):

| Field | Set on | Meaning |
|---|---|---|
| `value_type`, `value_is_array` | every expression | the synthesized attribute **type** |
| `has_constant`, `constant` | expressions whose value is known at compile time | the synthesized attribute **val** |
| `symbol` | `VarRef`, `Index`, `Declarator`, `Param` → the variable; `Call`, `FuncDef` → the chosen function overload | the link from a name to its symbol-table entry |
| new node `Widen` | wherever a `rpm` value is used as a `fuel` | the implicit conversion made explicit |

`--ast` prints them as ` : type`, ` = val` and ` [storage]` before the position.

---

## 2. Syntax-directed definition (SDD)

Attributes: `E.type`, `E.val` (synthesized), `D.type`, `D.bolted` (inherited), `L.in` (inherited type of a declaration list). `widen(E)` stands for "insert a `Widen` node above E", `lookup`/`enter` for the symbol table. The rules below are what `check_expr`, `check_var_decl` and `check_declarator` in `semantic.c` implement.

**Expressions**

| Production | Semantic rules |
|---|---|
| E → INT_LIT | E.type = rpm; E.val = INT_LIT.value |
| E → FLOAT_LIT | E.type = fuel; E.val = FLOAT_LIT.value |
| E → CHAR_LIT / STRING_LIT / `on` / `off` | E.type = car / convoy / ignition / ignition; E.val = the literal (no val for convoy) |
| E → IDENT | s = lookup(IDENT.name); if s = null: error "not declared"; E.type = s.type; E.symbol = s |
| E → IDENT `[` E₁ `]` | s = lookup(IDENT.name); s must be an array; E₁.type must be rpm; E.type = s.type |
| E → E₁ op E₂ (op ∈ `+ - * /`) | if both are num: E.type = (E₁.type = E₂.type = rpm) ? rpm : fuel, and widen the rpm side if the types differ; if op is `+` and both are convoy: E.type = convoy; otherwise error. E.val = E₁.val op E₂.val when both have a val (rpm: wrap-around, truncating division, no val for division by 0) |
| E → E₁ `%` E₂ | E₁.type = E₂.type = rpm, else error; E.type = rpm |
| E → E₁ relop E₂ (`< <= > >=`) | both num (widened as above), or both car; E.type = ignition |
| E → E₁ eqop E₂ (`== !=`) | the same scalar type after widening; E.type = ignition |
| E → E₁ `and`/`or` E₂ | both ignition; E.type = ignition |
| E → `-` E₁ / `not` E₁ | E₁ num / ignition; E.type = E₁.type / ignition; E.val = −E₁.val / ¬E₁.val |
| E → T `(` E₁ `)` (cast) | allowed pairs of §5.3, else error; E.type = T; E.val = the converted val if it is in range |
| E → IDENT `(` args `)` | resolve the overload (§7 below); widen the arguments; E.type = the function's return type (not neutral) |

**Declarations**

| Production | Semantic rules |
|---|---|
| S → [`bolted`] T L `;` | L.in = T.type; L.bolted = (`bolted` present) |
| L → D L' | D.type = L.in; D.bolted = L.bolted; L'.in = L.in; L'.bolted = L.bolted |
| L' → `,` D L'₁ | the same copy rules |
| D → IDENT [`=` E] | if E present: E.type assignable to D.type, widen(E) if needed; if D.bolted and no E: error; then: if lookup_current(IDENT) ≠ null: error "already declared"; else enter(IDENT, D.type, next frame slot) |
| D → IDENT `[` N `]` [`=` `{` E₁ … Eₖ `}`] | N ≥ 1; k ≤ N; each Eᵢ assignable to D.type (widened); not bolted; enter(IDENT, array of D.type, size N) |

---

## 3. Syntax-directed translation scheme (SDT)

The same rules with the actions placed where they run during the depth-first walk. `{ … }` is an action:

```
S  →  [bolted] T            { L.in := T.type ; L.bolted := bolted }
      L ';'
L  →                        { D.type := L.in ; D.bolted := L.bolted }
      D                     { L'.in := L.in ; L'.bolted := L.bolted }
      L'
D  →  IDENT '=' E           { if not assignable(D.type, E.type) then error
                              if D.type = fuel and E.type = rpm then E := Widen(E)
                              if lookup_current(IDENT) then error "already declared"
                              else enter(IDENT, D.type, slot++) }
E  →  E1 '+' E2             { if num(E1.type) and num(E2.type) then
                                 E.type := (E1.type = rpm and E2.type = rpm) ? rpm : fuel
                                 widen the rpm side
                              else if E1.type = convoy and E2.type = convoy then E.type := convoy
                              else error ;
                              if E1.val and E2.val then E.val := E1.val + E2.val }
E  →  IDENT                 { s := lookup(IDENT) ; if s = null then error ;
                              E.type := s.type ; E.symbol := s }
```

The actions of `D` sit **after** `E` because a name becomes visible only after its initializer (§6.1). Every action of `E` sits at the **end** of its production, so expressions are S-attributed. The actions of `L` copy inherited attributes from the left (from `S`) before `D` is visited, so declarations are L-attributed.

---

## 4. S-attributed definition: worked evaluation

The expression attributes `type` and `val` are **synthesized only**: each is computed from the children, so one post-order (bottom-up) walk evaluates them. In code this is `check_expr` → `check_binary`/`check_unary`/`check_cast`, which first check the children, then set `set_type` / `set_constant_*` on the node, and `fold_binary` for `val`.

Input (`tests/valid/sem_attributes.trq`, line 8): `honk((2 + 3) * 4.0, rate);`

Real `--ast` output (`tests/expected/sem_attributes.ast.out`):
```
      Honk @8:5
        arg: Binary * : fuel = 20.0 @8:18
          left: Widen rpm -> fuel : fuel = 5.0 @8:13
            Binary + : rpm = 5 @8:13
              left: IntLit 2 : rpm = 2 @8:11
              right: IntLit 3 : rpm = 3 @8:15
          right: FloatLit 4.0 : fuel = 4.0 @8:20
        arg: VarRef rate : fuel [local 1] @8:25
```

Evaluation order (post-order), with the rule used at each node:

| Step | Node | Rule | type | val |
|---|---|---|---|---|
| 1 | `2` | E → INT_LIT | rpm | 2 |
| 2 | `3` | E → INT_LIT | rpm | 3 |
| 3 | `2 + 3` | E → E₁ + E₂, both rpm | rpm | 2 + 3 = 5 |
| 4 | `4.0` | E → FLOAT_LIT | fuel | 4.0 |
| 5 | `(2 + 3) * 4.0` | E → E₁ * E₂, rpm and fuel: widen the left side (new `Widen` node, type fuel, val 5.0) | fuel | 5.0 × 4.0 = 20.0 |

`val` is only an attribute of the analysis (it shows what the expression would compute). Code generation does not use it; constant folding is done again, on the three-address code, in Phase 6.

---

## 5. L-attributed definition: worked evaluation

In a declaration list the **type** of each declarator is not in the declarator itself: it comes from the left, from the type keyword of the whole declaration. It is an **inherited** attribute, passed down and to the right, so the definition is L-attributed: every inherited attribute depends only on the parent and on siblings to its left. In code, `check_var_decl` passes `decl->as.var_decl.type` and `is_bolted` as parameters to `check_declarator` for each declarator in order.

Input (`tests/valid/sem_attributes.trq`, line 7): `fuel total = 2, rate = total * 1.5;`

| Step | Node | Attribute evaluated | Value |
|---|---|---|---|
| 1 | S → T L ';' | L.in := T.type | fuel |
| 2 | first D (`total = 2`) | D.type := L.in | fuel |
| 3 | E (`2`) | E.type (synthesized) | rpm |
| 4 | D | assignable(fuel, rpm) → yes; E := Widen(E); enter(total, fuel, slot 0) | |
| 5 | L' | L'.in := L.in | fuel |
| 6 | second D (`rate = total * 1.5`) | D.type := L'.in | fuel |
| 7 | E (`total * 1.5`) | lookup(total) → fuel (entered in step 4, so it is visible); E.type = fuel | fuel |
| 8 | D | enter(rate, fuel, slot 1) | |

Real output: the AST (`--ast`) and the symbol table (`--symbols`):
```
      VarDecl fuel @7:5
        Declarator total [local 0] @7:10
          init: Widen rpm -> fuel : fuel = 2.0 @7:18
            IntLit 2 : rpm = 2 @7:18
        Declarator rate [local 1] @7:21
          init: Binary * : fuel @7:34
            left: VarRef total : fuel [local 0] @7:28
            right: FloatLit 1.5 : fuel = 1.5 @7:36

  total            local var     fuel                          frame 0        7:10
  rate             local var     fuel                          frame 1        7:21
```

Step 7 also shows the left-to-right dependency: `rate`'s initializer can use `total` because `total` was entered before the second declarator was visited.

---

## 6. Symbol table and scope management

**Structure** (`symtab.c`). A `Scope` has an id, a level, a description, a `parent` link and the list of its `Symbol`s. The parent links form the **scope stack**. `symtab_open_scope` pushes a scope, and `symtab_close_scope` pops back to the parent. A closed scope is kept, so `--symbols` can print all of them afterwards. A `Symbol` holds name, kind (global / local / param / function), type, array size, `bolted`, scope, **storage** (a global slot or a frame slot) and the declaration position. A function symbol also holds its parameter types, mangled name and frame size.

**Lookup** (`symtab_lookup`) walks from the current scope to the global scope, so the innermost declaration wins (static scoping, shadowing). Redeclaration is checked only in the current scope (`symtab_lookup_current`).

**Which constructs open a scope:** the function (parameters and the body's top-level declarations share it, §6.4), every `steer`/`detour` block, each `gear`/`idle` clause, a `laps` header (for its init variable) and its body, and `cruise`/`rev` bodies.

Real output for `tests/valid/sem_scopes.trq` (excerpt of `tests/expected/sem_scopes.symbols.out`; the column-header line of scopes 2–5 and scopes 1, 6–8 are left out):
```
scope 0: global  (level 0)
  name             kind          type                             storage        declared
  show             function      () -> neutral                    show$          6:16  (frame size 0)
  ignite           function      () -> neutral                    ignite$        10:16  (frame size 6)
  helper           function      (rpm) -> rpm                     helper$r       32:12  (frame size 1)
  x                global var    rpm                              global 0       29:5
  late             global var    rpm                              global 1       30:5

scope 2: function ignite()  (level 1, inside scope 0)
  x                local var     rpm                              frame 0        12:9

scope 3: steer block @14:19  (level 2, inside scope 2)
  x                local var     fuel                             frame 1        15:14

scope 4: gear clause @19:9  (level 2, inside scope 2)
  tmp              local var     rpm                              frame 2        19:21

scope 5: idle clause @20:9  (level 2, inside scope 2)
  tmp              local var     convoy                           frame 3        20:24
```
`show` (line 6) uses the global `late` and the function `helper`, which are declared later in the file. Three different `x` live in three scopes. Each clause of the gearbox has its own `tmp`. Every local gets its own frame slot (`frame 0…5`), and the function's frame size is 6.

---

## 7. Type checking, type equivalence and type conversion

**Type checking** is the set of rules in §2: every operator, assignment, initializer, condition, index, argument, `exhaust` value, `gearbox` value and `gear` label is checked against the tables of LANGUAGE_SPEC §4.2 and §5. An expression with an error gets the type `<error>`. That type is accepted everywhere silently, so one mistake is reported once, not again by every enclosing expression.

**Type equivalence is by name** (§5.2): two scalar types are equal only if they are the same keyword. There are no type declarations or records, so structural equivalence never applies. An array parameter `T a[]` accepts only an array of exactly `T` (no widening of arrays): `total(prices)` with `fuel prices[2]` and `engine neutral total(rpm values[])` is rejected:
```
tests/invalid/sem_functions.trq:48:5: error[SEM]: no matching function for call total(fuel[])
```

**Type conversion.** The only implicit conversion is `rpm` → `fuel`. `widen_if_needed` makes it explicit by inserting a `Widen` node, at every place listed in §5.1. `tests/valid/sem_conversions.trq` has one example of each; for instance:
```
          init: Widen rpm -> fuel : fuel = 5.0 @4:20       # fuel c = 5;
          element: Widen rpm -> fuel : fuel = 1.0 @17:21    # fuel list[3] = {1, 2.5, 3};
          arg: Widen rpm -> fuel : fuel @20:15              # half(r), half takes a fuel
```
Explicit casts `rpm(e)`, `fuel(e)`, `car(e)` are checked against the table of §5.3 (`check_cast`). Every other combination is an error:
```
tests/invalid/sem_types.trq:21:10: error[SEM]: cannot convert car to fuel
tests/invalid/sem_types.trq:22:10: error[SEM]: cannot convert fuel to car
```
A `Widen` node means the conversion never has to be rediscovered: Phase 5 translates it to one conversion instruction.

---

## 8. Functions: argument and return validation, overloading

**Arguments.** A call's arguments are checked first, left to right. Then the overload is chosen, then each argument is widened to its parameter's type if needed. Errors: wrong number of arguments (with one candidate), no matching function, ambiguous call, a `neutral` function used for its value.

**Overload resolution** (`check_call`, `call_cost`; LANGUAGE_SPEC §8):
1. The candidates are the functions with the call's name and number of arguments.
2. Per argument the cost is 0 for an exact match, 1 for a `rpm` → `fuel` widening, and impossible otherwise. An array parameter needs an array of the same element type.
3. The cheapest candidate wins. A tie is "ambiguous", and no candidate is "no matching function".

**Name mangling.** Each overload gets a unique name: the name, `$`, and one letter per parameter: `r c s b y` for `rpm fuel car convoy ignition`, upper case for an array parameter. `average(rpm, rpm)` is `average$rr`, `first(rpm values[])` is `first$R`, and `ignite()` is `ignite$`. The mangled name is printed in `--symbols` and on every call in `--ast`, and it is the label of the function in the TAC and the VM code. Real output (`tests/expected/sem_overloading.ast.out`):
```
        arg: Call scale : rpm [scale$r] @34:10          # scale(3): exact beats widening
        arg: Call scale : fuel [scale$f] @35:10        # scale(3.5)
        arg: Call first : rpm [first$R] @38:10          # first(counts), counts is rpm[2]
        arg: Call mix : fuel [mix$ff] @40:10           # mix(1, 2): two widenings, cost 2
```
Errors (`tests/invalid/sem_functions.trq`):
```
tests/invalid/sem_functions.trq:6:13: error[SEM]: function 'sum' is already defined with the same parameter types (at 2:12)
tests/invalid/sem_functions.trq:43:10: error[SEM]: 'sum' expects 2 arguments, but 1 was given
tests/invalid/sem_functions.trq:44:10: error[SEM]: no matching function for call sum(rpm, convoy)
tests/invalid/sem_functions.trq:45:5: error[SEM]: ambiguous call pair(rpm, rpm): 2 functions match equally well
```
`pair(1, 1)` is ambiguous because `pair(rpm, fuel)` and `pair(fuel, rpm)` both cost 1.

This is **ad-hoc polymorphism** (overloading), the kind TORQUE supports (interview E4). The arithmetic operators are also overloaded on their operand types: `+` means integer addition, float addition or `convoy` concatenation, depending on the synthesized types of its operands. TORQUE has no parametric polymorphism (generics) or subtyping.

**Return values.** `exhaust e;` must match the function: a value in a non-`neutral` function, assignable to the return type (widened if needed); no value in a `neutral` function. **Return paths** (`check_stmt` returns "always returns"): a statement list returns if one of its statements does; an `steer` returns only with a final `detour` and every branch returning; a `gearbox` returns only with `idle` and every clause returning; a loop never counts. `tests/valid/sem_return_paths.trq` passes all three shapes. A function without a return on every path is reported at its name:
```
tests/invalid/sem_functions.trq:22:12: error[SEM]: function 'noreturn' must return a rpm value on every path ('exhaust' missing)
```

---

## 9. Undeclared and redeclared names

Real output of `tests/invalid/sem_names.trq`:
```
tests/invalid/sem_names.trq:3:5: error[SEM]: 'g' is already declared in this scope (at 2:5)
tests/invalid/sem_names.trq:6:9: error[SEM]: 'v' is already declared in this scope (at 5:22)
tests/invalid/sem_names.trq:10:26: error[SEM]: 'twice' is already the name of a function
tests/invalid/sem_names.trq:16:9: error[SEM]: 'a' is already declared in this scope (at 15:9)
tests/invalid/sem_names.trq:21:10: error[SEM]: 'missing' is not declared
tests/invalid/sem_names.trq:22:13: error[SEM]: 'x' is not declared
tests/invalid/sem_names.trq:23:9: error[SEM]: 'twice' is already the name of a function
tests/invalid/sem_names.trq:24:10: error[SEM]: 'twice' is a function, not a variable
tests/invalid/sem_names.trq:25:10: error[SEM]: 'a' is a variable, not a function
tests/invalid/sem_names.trq:26:10: error[SEM]: function 'nothing' is not declared
trqc: 10 errors; stopped after semantic analysis
```
Line 6 shows a body declaration redeclaring a parameter (they share the function scope). Line 18 of the same file (`rpm a = 3;` inside an `steer` block) is **not** an error, because an inner scope may shadow.

---

## 10. Every semantic check and its test

| Check (LANGUAGE_SPEC §10) | Function in `semantic.c` | Test (`tests/invalid/`) |
|---|---|---|
| undeclared variable / function, function used as variable and the reverse | `resolve_variable`, `check_call` | `sem_names` |
| redeclared in the same scope (globals, locals, parameters, functions) | `check_not_redeclared`, `collect_function` | `sem_names`, `sem_functions` |
| variable or parameter named like a function | `check_not_function_name` | `sem_names` |
| operator type mismatch | `check_binary`, `check_unary` | `sem_types` |
| invalid initializer / assignment / compound assignment | `check_initializer`, `check_assign` | `sem_types` |
| invalid cast | `check_cast` | `sem_types` |
| non-`ignition` condition (steer, cruise, rev, laps) | `check_condition` | `sem_conditions_arrays` |
| non-`rpm` index, indexing a non-array, whole array used as a value, assigned or loaded | `check_index`, `check_value`, `check_target` | `sem_conditions_arrays` |
| array size < 1, too many initializers | `check_declarator` | `sem_conditions_arrays` |
| wrong argument count / types, ambiguous or unmatched overload, neutral call used as a value | `check_call`, `call_cost` | `sem_functions` |
| missing return path, wrong `exhaust` form, wrong return type | `check_function`, `check_return` | `sem_functions` |
| gearbox type, label type, duplicate label | `check_gearbox` | `sem_gearbox_loops` |
| `brake`/`bypass` outside a loop | `check_stmt` | `sem_gearbox_loops` |
| assignment or `refuel` to `bolted`, `bolted` without initializer, `bolted` array | `check_target`, `check_declarator` | `sem_bolted_globals` |
| global initializer not a literal | `check_initializer` | `sem_bolted_globals` |
| missing, wrongly declared or duplicate `ignite` | `semantic_analyze`, `collect_function` | `sem_no_entry`, `sem_bad_entry` |

Adversarial and gate-fix tests: `sem_no_cascade` (one error per mistake), `sem_error_cap` (150 errors, 100 shown), `sem_overload_stress` (8 overloads, ambiguity, no match), `sem_comment_only` (no entry point), `sem_gate_minors` (locked array, non-literal global initializer, escaped char label), `sem_deep_scopes` (40 nested scopes, 60-term expression, mutual recursion), `sem_long_expression` (399 operators), `sem_many_overloads` (1500 overloads of one name), `syn_long_expression` (20000 terms: one SYN error).

Valid programs: `sem_scopes` (`--symbols`), `sem_overloading`, `sem_conversions`, `sem_return_paths`, `sem_attributes` (`--ast`), `sem_dag_demo`, `sem_dag_effects` (`--dag`), and every `examples/` program (`--ast`, `--symbols`, `--dag` goldens in `tests/examples/`).

---

## 11. DAGs for expressions

A DAG is an expression tree in which identical subtrees are stored once. `dag.c` builds one DAG for each statement's expressions by **value numbering**. A node is identified by its label (operator or variable name), the variable's `Symbol` (so two variables named `x` in different scopes stay different), a constant's exact value (not its printed text, which may be rounded) and its children's numbers. Before a node is created, the existing nodes are searched for the same signature, and if one is found it is reused. Two rules keep the sharing correct:
- **Calls are never shared**, because two calls of the same function may return different values (side effects).
- **A call kills memory reads.** A call may change any global variable and any array (arrays are passed by reference). So after a call node is created, every existing node that reads a global or an array element, directly or in a subtree, is no longer reused. Locals and parameters cannot be changed by a callee, so they stay shared. Test `sem_dag_effects`: in `honk(g + 1, bump(a), g + 1);` the two `g + 1` are different nodes, while in `honk(local * 2, bump(a), local * 2);` the node `local * 2` is shared.

Real output (`tests/expected/sem_dag_demo.dag.out`) for line 9, `rpm x = (a + b) * (a + b);`:
```
  declaration @7:1
    n1   a
    n2   b
    n3   +            n1, n2   (shared: used 2 times)
    n4   *            n3, n3
    root: x = n4
    7 tree nodes -> 4 DAG nodes
```
and for line 11, `arr[a - b + 4] = arr[a - b + 4] + a * b - a * b;`: the index computed on both sides and the two `a * b` are shared (19 tree nodes become 10 DAG nodes):
```
    n5   +            n3, n4   (shared: used 2 times)
    n6   arr
    n7   []           n6, n5
    n8   *            n1, n2   (shared: used 2 times)
    n9   +            n7, n8
    n10  -            n9, n8
    root: arr[n5] = n10
```
Line 13, `honk(twice(a) + twice(a), x, c);`, keeps two `call twice` nodes. The shared node is the leaf `a`, not the call.

This is the DAG of the course's "DAG representation of expressions". DAG-based **optimization** of basic blocks in the three-address code is part of Phase 6.

---

## 12. Limits and how this phase was checked

- **Order of errors:** pass 1 (function signatures, then globals) runs before the bodies, so errors in signatures and global declarations are printed before errors inside bodies, even if they come later in the file.
- **A duplicate function** is reported and not registered. Its body is still checked against its own signature.
- **Constant values** (`val`) are not computed for `convoy` expressions or for operations that would be a runtime error (division by zero, out-of-range casts).
- **Recursion depth:** every check walks the tree recursively. The parser counts each binary operator of a chain as one nesting level (limit 500, Phase 3), so the tree depth is bounded and a 20000-term expression is one syntax error instead of a stack overflow (tests `syn_long_expression`, `sem_long_expression`; found by the Phase 4 gate review).
- **Global initializers** must be literals; the parser drops parentheses, so `rpm g = (5);` is accepted as the literal `5`.
- **Error cap:** after 100 errors `diag` prints no more messages; the analysis still runs to the end (test `sem_error_cap`).
- **Tests:** 9 invalid programs covering every check of LANGUAGE_SPEC §10 (8 from the first version with 69 errors, plus `sem_gate_minors`, each error at a known line:col), the adversarial tests `sem_no_cascade`, `sem_error_cap`, `sem_overload_stress`, `sem_comment_only` (invalid) and `sem_deep_scopes`, `sem_long_expression`, `sem_many_overloads` (valid), 7 other valid programs, and the `--ast`/`--symbols`/`--dag` goldens of all 14 examples. Regenerating the Phase 3 `--ast` goldens changed nothing except the new annotations and 6 `Widen` nodes, each of them at a conversion that the example's own comment points out (checked with a script that strips the annotations and compares with the old golden).
