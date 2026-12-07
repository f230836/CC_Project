# TORQUE Language Specification (v1.0)

**Status:** FROZEN — approved by the team on 2026-12-05. Any keyword or grammar change now needs the change procedure in CLAUDE.md (stop, explain, get approval, then update the spec, grammar, tests and PROJECT_GUIDE.md together).
**Sources:** `TORQUE_LANGUAGE.md` (team design) and `docs/REQUIREMENTS_INTERVIEW.md` (all answers, including gap resolutions G1–G15).
**Grammar:** `docs/grammar.bnf` is the normative syntax. This document gives the rules in prose, with tables and examples.

---

## 1. Overview
| Item | Value |
|---|---|
| Language name | **TORQUE** |
| Theme | Cars and racing. Data types are car parts and gauges; statements are how a car is driven. |
| Source file extension | `.trq` |
| Compiler executable | `trqc` (`trqc.exe` on Windows) |
| Paradigm | Imperative, statically typed, block-structured, with functions (C-like semantics) |
| Program entry | exactly one `engine neutral ignite() { … }` |

A TORQUE program is one `.trq` file. It holds global variable declarations and `engine` function definitions, in any order. Execution starts at `ignite()`.

---

## 2. Lexical structure

### 2.1 Character set, whitespace and positions
- Source text is read as bytes (ASCII). Any byte may appear inside comments and string/char literals, except where §2.6 forbids it. Outside them, any byte not listed in this section is an **illegal character**.
- Whitespace is space, tab, carriage return and newline. It separates tokens and is otherwise ignored.
- Lines are numbered from 1, at each `\n`. Columns are numbered from 1, and every byte, tab included, counts as one column. A token's position is the line:col of its first character.

### 2.2 Comments and delimiters
| Form | Syntax | Rule |
|---|---|---|
| Single-line comment | `# text` | From `#` to the end of the line. A `#` followed directly by `[` is not a line comment (see below). |
| Multi-line comment | `#[ text ]#` | From `#[` to the first `]#`. May span lines. **Not nestable**: the first `]#` closes it. Unterminated at end of file → lexical error. |
| Statement terminator | `;` | Ends every simple statement and declaration. |
| Block delimiters | `{` `}` | **Mandatory** around every function, `steer`/`detour`, `gearbox` and loop body. |
| Separators | `(` `)` `[` `]` `,` `:` | Grouping/calls/conditions; indexing; list separator; after `gear`/`idle` labels. |

### 2.3 Identifiers and naming conventions
- Regex: `[A-Za-z][A-Za-z0-9_]*`, max **31** characters, case-sensitive (`tank` ≠ `Tank`).
- Must start with a letter (so `_x` and `9mm` are not identifiers). Must not be a reserved word.
- The scanner always reads the **whole** word `[A-Za-z][A-Za-z0-9_]*` first, and only then checks its length. A word longer than 31 characters is **one** lexical error ("identifier too long"), never two tokens. The lexer reports it and continues.
- A number immediately followed by a letter or `_` (`9mm`, `12abc`, `3.5x`) is a **malformed number** lexical error. It is not split into a number token and an identifier token.
- Naming conventions (style, not enforced): variables and functions in `lower_snake_case` or `camelCase`; `bolted` constants in `UPPER_CASE`.

### 2.4 Keywords and reserved words (27)
All are lowercase and reserved. None can be used as an identifier.

| Group | Keywords | Meaning |
|---|---|---|
| Types | `rpm` `fuel` `car` `convoy` `ignition` `neutral` | int, float, char, string, bool, void (return type only) |
| Qualifier | `bolted` | constant |
| Boolean literals | `on` `off` | true, false |
| Functions | `engine` `exhaust` `ignite` | function definition, return, entry-point name |
| Conditional | `steer` `detour` | if, else (`detour steer` = else-if) |
| Switch | `gearbox` `gear` `idle` | switch, case, default |
| Loops | `laps` `cruise` `rev` | for, while, do (`rev { } cruise ( );` = do-while) |
| Loop control | `brake` `bypass` | break, continue |
| I/O | `honk` `refuel` | output, input |
| Logical operators | `and` `or` `not` | AND, OR, NOT |

`rpm`, `fuel` and `car` are also the names of the cast operators (§5.3).

### 2.5 Operators and separators (lexical)
`+ - * / %` · `= += -= *= /= %=` · `== != < <= > >=` · `( ) [ ] { } , ; :`

Tokens are matched by **longest match** (maximal munch): `>=` is one token, never `>` then `=`; `-=` is one token; `roundx` is one identifier, not `rpm` + `x`. A lone `!` (not followed by `=`) is an illegal character.

### 2.6 Literals
| Literal | Regex | Examples | Notes |
|---|---|---|---|
| Integer (`rpm`) | `[0-9]+` | `0`, `30`, `007` | Decimal only. Value must be ≤ 2147483647, otherwise lexical error. Negative numbers come from unary `-`, so the minimum `rpm` value is written `-2147483647 - 1`. |
| Float (`fuel`) | `[0-9]+\.[0-9]+` | `5.56`, `0.45`, `12.0` | A digit is required on both sides of the `.`. No exponent. `.45` is an error (illegal char `.`); `3.` is a malformed number. A value too large for a double (it would become infinity) → lexical error "float literal out of range". |
| Char (`car`) | `'([^'\\\n]\|\\[nt\\'0])'` | `'A'`, `'\n'`, `'\''` | Exactly one character or one escape. Empty `''`, multi-character, unterminated (end of line/file) or an unknown escape → lexical error. |
| String (`convoy`) | `"([^"\\\n]\|\\[nt\\"])*"` | `"Honk!"`, `"a\tb\n"`, `""` | Must close on the same line. Escapes `\n \t \\ \"`. Unknown escape or unterminated → lexical error. |
| Boolean (`ignition`) | `on` \| `off` | `on` | Reserved words. |

Escape meanings: `\n` newline, `\t` tab, `\\` backslash, `\'` single quote (char only), `\"` double quote (string only), `\0` NUL char (char only).

### 2.7 Lexical token table
| Token class | Regex / pattern | Example lexeme |
|---|---|---|
| `IDENT` | `[A-Za-z][A-Za-z0-9_]*`, then length ≤ 31 checked separately (§2.3) | `tank`, `MAX_FUEL`, `tyres2` |
| `INT_LIT` | `[0-9]+` | `30` |
| `FLOAT_LIT` | `[0-9]+\.[0-9]+` | `7.62` |
| `CHAR_LIT` | `'([^'\\\n]\|\\[nt\\'0])'` | `'A'` |
| `STRING_LIT` | `"([^"\\\n]\|\\[nt\\"])*"` | `"Total: "` |
| Keyword (one class per word, e.g. `KW_STEER`) | exact lowercase word from §2.4, recognised after the identifier pattern matches | `steer` |
| Arithmetic op | `\+` `-` `\*` `/` `%` | `*` |
| Assignment op | `=` `\+=` `-=` `\*=` `/=` `%=` | `+=` |
| Relational op | `==` `!=` `<` `<=` `>` `>=` | `<=` |
| Separator | `\(` `\)` `\[` `\]` `\{` `\}` `,` `;` `:` | `{` |
| (skipped) whitespace | `[ \t\r\n]+` | |
| (skipped) line comment | `#([^\[\n][^\n]*)?` | `# note` |
| (skipped) block comment | `#\[` … first `\]#` | `#[ … ]#` |
| `EOF` | end of input | |

### 2.8 Lexical errors (`error[LEX]`)
Illegal character · identifier longer than 31 characters · integer literal out of range · float literal out of range · malformed number (`3.`, `9mm`, `12abc`) · empty or multi-character char literal · unterminated char literal · unterminated string literal (newline or end of file before `"`) · invalid escape sequence · unterminated block comment. After each error the lexer reports it and continues scanning.

---

## 3. Data types
| TORQUE | Concept | Representation | Default value | Literal form | Allowed operations |
|---|---|---|---|---|---|
| `rpm` | Integer | 32-bit signed, two's complement, −2147483648 … 2147483647 | `0` | `30` | arithmetic, `%`, relational, equality |
| `fuel` | Float | 64-bit IEEE-754 double | `0.0` | `7.62` | arithmetic (not `%`), relational, equality |
| `car` | Character | 8-bit code 0…255 | `'\0'` | `'A'` | relational and equality with `car` only |
| `convoy` | String | immutable character sequence, VM-managed | `""` | `"text"` | `+` (concatenation), `==`, `!=` (compare **contents**, character by character) |
| `ignition` | Boolean | `on` / `off` | `off` | `on`, `off` | `and`, `or`, `not`, `==`, `!=` |
| `neutral` | Void | none | none | none | only as a function return type |
| `T name[N]` | 1-D array of scalar T | N consecutive elements, N ≥ 1 | every element gets T's default | `{e1, e2, …}` | indexing `a[i]`; passing whole to an array parameter |

There are no array-of-array, array-of-`neutral`, pointer or record types.

---

## 4. Operators

### 4.1 Precedence and associativity (highest first)
| Level | Operators | Kind | Associativity |
|---|---|---|---|
| 1 | `f(…)`, `a[i]`, `( e )`, casts `rpm(e)` `fuel(e)` `car(e)` | call, index, grouping, cast | left (only one postfix is possible per name; see note) |
| 2 | `-` (unary), `not` | prefix unary | right (`- - x`, `not not b`) |
| 3 | `*` `/` `%` | multiplicative | left |
| 4 | `+` `-` | additive | left |
| 5 | `<` `<=` `>` `>=` | relational | **non-associative** (`a < b < c` is a syntax error) |
| 6 | `==` `!=` | equality | **non-associative** (`a == b == c` is a syntax error) |
| 7 | `and` | logical AND (short-circuit) | left |
| 8 | `or` | logical OR (short-circuit) | left |

Note: only a plain identifier can be called or indexed, and functions never return arrays, so `f(x)[0]` and `a[1][2]` are not valid syntax.

⚠ `not` binds tighter than comparisons: `not a == b` means `(not a) == b`. Write `not (a == b)`.

Assignment (`= += -= *= /= %=`) is **not** an operator inside expressions. It only appears in assignment statements (§6.2), so `x = y = 3;` and `steer (x = 3)` are syntax errors.

### 4.2 Operand and result types
"num" means `rpm` or `fuel`. When the operands are `rpm` and `fuel`, the `rpm` operand is widened to `fuel` first (§5.1).

| Operator | Operand types | Result type |
|---|---|---|
| unary `-` | `rpm` / `fuel` | same as operand |
| `not` | `ignition` | `ignition` |
| `*` `/` `+` `-` | num, num | `rpm` if both are `rpm`, else `fuel` |
| `+` | `convoy`, `convoy` | `convoy` (concatenation) |
| `%` | `rpm`, `rpm` | `rpm` |
| `<` `<=` `>` `>=` | num, num — or — `car`, `car` | `ignition` |
| `==` `!=` | two operands of the same scalar type after widening (`rpm`/`fuel`/`car`/`convoy`/`ignition`) | `ignition` |
| `and` `or` | `ignition`, `ignition` | `ignition` |

Any other combination is a semantic error, for example `"a" + 1`, `'a' + 1`, `on + on`, `'a' < 65`, `5 % 2.0`, or comparing whole arrays.

### 4.3 Arithmetic semantics
- `rpm` arithmetic wraps on overflow (two's complement, modulo 2³²). Overflow is not an error.
- Integer `/` truncates toward zero (`-7 / 2 == -3`). `%` takes the sign of the left operand (`-7 % 2 == -1`). `a == b * (a / b) + a % b` always holds. `-2147483648 / -1` wraps to `-2147483648`, and `-2147483648 % -1` is `0`.
- Division or `%` by zero (`rpm`), and `/` by `0.0` (`fuel`), are **runtime errors**.
- **Evaluation order:**
  - Operands of a binary operator are evaluated left to right, and so are the arguments of a call and of `honk`.
  - In an assignment `a[i] = e;` or `a[i] op= e;`, the target's index `i` is evaluated first (once), then `e`.
  - `and`/`or` short-circuit: the right operand is evaluated only if the left one doesn't already decide the result.

---

## 5. Type rules

### 5.1 Implicit conversion
The only implicit conversion is **`rpm` → `fuel` (widening)**. It applies in:
mixed arithmetic and comparisons · assignment and initialization (`fuel c = 5;`) · argument passing to a `fuel` parameter · `exhaust e;` in a function returning `fuel` · array initializer elements.

There is no other implicit conversion. In particular, nothing converts implicitly to or from `ignition`, so `steer (1)` is an error.

### 5.2 Type equivalence
Types are equivalent by **name**: two scalar types are the same only if they have the same keyword. An array parameter `T a[]` accepts only an array whose element type is exactly `T` (an array is never widened).

### 5.3 Explicit casts (function-style)
| Cast | Accepted operand | Result / meaning |
|---|---|---|
| `rpm(e)` | `rpm` | unchanged |
| | `fuel` | truncated toward zero first, then range-checked: if the truncated value is outside −2147483648 … 2147483647, or the operand is NaN or ±inf → runtime error (so `rpm(2147483647.5)` is `2147483647`) |
| | `car` | character code 0…255 |
| `fuel(e)` | `rpm`, `fuel` | as a double |
| `car(e)` | `car` | unchanged |
| | `rpm` | the character with that code; outside 0…255 → runtime error |

Any other cast (e.g. `fuel('a')`, `car(2.5)`, `rpm("7")`, `rpm(on)`) is a semantic error. There are no casts to `convoy` or `ignition`.

### 5.4 Assignment compatibility
A value of type V can be stored in a target of type T if V = T, or if T is `fuel` and V is `rpm`.

---

## 6. Declarations, variables and scope

### 6.1 Variable declaration and initialization
```
rpm tank;                        # declaration: gets the default value 0
rpm speed = 30;                  # declaration + initialization
rpm a = 1, b = 2, c;             # declaration list: every declarator has the same type
bolted fuel MAX_FUEL = 12.7;    # constant
convoy name = "Viper";
ignition started = on;
```
- A declarator is `name`, `name = expr`, `name[N]` or `name[N] = { e1, …, ek }`.
- A name enters scope **after its whole declarator, including the initializer**. So in `rpm x = x + 1;` the `x` on the right refers to an outer `x`, or is an "undeclared" error if there is none.
- `bolted` variables must be initialized and can never be the target of an assignment or `refuel`. `bolted` applies to scalars only (not arrays).
- **Running a declaration.** Each time control reaches a local declaration, the variable is set again: to its initializer, or to its type's default if it has none. For an array, the listed elements are set and the rest get the default. So in `cruise (c) { rpm x; x += 1; honk(x); }`, every iteration prints `1`. Globals are set once, before `ignite()` runs.

### 6.2 Assignment statements
```
tank = tank - 1;      tank -= 1;      tyres[2] = 20;      tyres[i] *= 2;
```
- `x op= e` means `x = x op e`, except that the target (and its index expression) is evaluated only once. The combined result must be assignable to `x` (§5.4). So `rpm r; r += 1.5;` is an error, and `convoy s; s += "!";` is allowed.
- The target must be a declared, non-`bolted` scalar variable or an array element. A whole array can't be assigned.

### 6.3 Arrays
```
rpm tyres[3];                      # three elements, all 0
rpm mag2[3] = {30, 15, 8};       # initialization
convoy names[2] = {"Ace"};           # count ≤ size; the remaining elements get the default ""
tyres[1] = 20;                       # indexing (0-based)
honk(tyres[0]);
```
- One-dimensional, 0-based. The size must be an integer literal ≥ 1.
- An initializer list needs at least one element and at most N, each assignable to the element type.
- The index must be of type `rpm`. If it's outside `0 … N−1` at run time, that's a **runtime error** that reports the line.
- A whole array can only be passed as an argument to an array parameter (by reference). It can't be assigned, compared, printed or returned.
- An array parameter `T a[]` refers to the caller's array **including its length**, so indexing inside the callee is bounds-checked against the real size.

### 6.4 Scope rules
- **Global scope**: declarations at the top level. Their initializers must be **literals** (numeric literals may have a leading `-`).
  - The compiler collects **all** globals in its first pass, together with the function signatures. So a global is visible in **every** function body, even one that appears *before* the global's declaration in the file.
  - Example: `engine neutral f() { honk(g); }` followed later by `rpm g = 1;` is valid.
- **Function scope**: a function's parameters and the top-level declarations of its body share one scope. So a body declaration that redeclares a parameter is an error.
- **Block scope**: each `{ }` body (`steer`, `detour`, loop) opens a new nested scope.
  - Each `gear`/`idle` **clause** of a `gearbox` is its own block scope, so a variable declared in one clause is not visible in another.
  - A `laps` init variable lives in its own scope around the loop.
- **Locals are visible only after their declaration** (§6.1). A name is looked up at the point of use, innermost scope first:
  - An inner scope may **shadow** an outer name.
  - If a local `x` is declared *later* in the block, a use of `x` before that point refers to the outer `x` (for example the global). If there is no outer `x`, it's an "undeclared" error.
  - Example: with a global `rpm x = 7;`, the body `honk(x); rpm x = 1; honk(x);` prints `7` then `1`.
- Declaring a name twice in the **same** scope is a semantic error.
- Functions live in one global function namespace. A variable (global, local **or parameter**) may **not** have the same name as any function.
- Uninitialized variables hold their type's default value (§3), set as described in §6.1.

---

## 7. Statements
A statement is one of: variable declaration (§6.1) · assignment · call statement · `steer` · `gearbox` · `laps` · `cruise` · `rev` · `brake` · `bypass` · `exhaust` · `honk` · `refuel`.
There is no expression statement, no empty statement (`;`) and no bare `{ }` block. An empty body such as `steer (c) { }` is allowed.

### 7.1 Call statement
`power(2, 3);` calls a function and discards its result, if any.

### 7.2 Conditional: `steer` / `detour steer` / `detour` (IF, IF-ELSE, else-if, nested IF)
```
steer (tank >= 50.0) {
    honk("Full tank");
} detour steer (tank >= 20.0) {
    honk("Half tank");
} detour {
    honk("Refuel soon");
}
```
- The condition must be of type `ignition`.
- `detour steer …` is `detour` followed by another `steer` statement, so else-if chains need no extra keyword. `steer` statements may nest inside any block.
- Braces are mandatory, so there is **no dangling-else problem**: a `detour` can only follow the `}` of the `steer` block it belongs to (see `docs/phase1_design.md` §2.4).

### 7.3 Selection: `gearbox` / `gear` / `idle` (SWITCH-CASE, DEFAULT)
```
gearbox (grade) {
    gear 'A': honk("Expert");
    gear 'B': honk("Racer");
              honk("Keep practising");
    idle:     honk("Rookie");
}
```
- The gearbox expression must be `rpm` or `car`. Each `gear` label is a literal of the same type: an integer literal, optionally with a leading `-` (for `rpm`), or a char literal (for `car`). Duplicate labels are a semantic error.
- Each clause has **one or more** statements. There is **no fall-through**: after a clause's statements run, control leaves the gearbox.
- `idle:` (default) is optional, appears at most once, and must be the last clause. A gearbox may have zero `gear` clauses.
- Semantics: the expression is evaluated once and compared with the labels in source order. The first match runs. If nothing matches, `idle` runs if it's present.
- Each clause is its own block scope (§6.4). A declaration in one clause is not visible in another clause.
- `brake`/`bypass` inside a gearbox act on the **enclosing loop**. The gearbox itself is not a loop.

### 7.4 FOR loop: `laps`
```
laps (rpm i = 0; i < 5; i += 1) {
    honk(i);
}
```
- Header: `init ; condition ; step`, and all three parts are required. **init** is either one variable declaration (`T name` or `T name = e`; no list, no array, no `bolted`) or one assignment statement. **condition** is a `ignition` expression. **step** is one assignment statement.
- A variable declared in init is visible in the condition, step and body only.
- Semantics: init once. Then repeat: evaluate condition, and stop if `off`; run body; run step. `bypass` jumps to the step.

### 7.5 WHILE loop: `cruise`
```
cruise (tank > 0) {
    tank -= 1;
}
```
The `ignition` condition is checked before each iteration. The body may run zero times. `bypass` jumps to the condition.

### 7.6 DO-WHILE loop: `rev … cruise`
```
rev {
    revs += 1;
} cruise (revs < 3);
```
The body runs once, then the `ignition` condition is checked after each iteration. Note the `;` at the end. `bypass` jumps to the condition.

### 7.7 Loop control: `brake` / `bypass`
`brake;` exits the innermost enclosing loop (BREAK). `bypass;` starts the next iteration of the innermost enclosing loop (CONTINUE). Using either outside a `laps`/`cruise`/`rev` body is a semantic error. Being inside a `gearbox` alone does not count.

### 7.8 Return: `exhaust`
`exhaust expr;` returns a value from a non-`neutral` function. The value must be assignable to the return type (§5.4). `exhaust;` returns from a `neutral` function. Using the wrong form is a semantic error.

### 7.9 Output: `honk`
```
honk("Fuel left: ", tank);
```
- One or more argument expressions of any scalar type (not `neutral`, not a whole array). **All** arguments are evaluated first, left to right, and only then printed, one after another **with no separator**, followed by **one newline**. So if an argument calls a function that itself uses `honk`, that function's line appears first.
- **Print formats:**

  | Type | How it prints |
  |---|---|
  | `rpm` | decimal |
  | `fuel` | see below |
  | `car` | the character itself. The NUL character `'\0'` (a `car`'s default value) prints **nothing**. |
  | `convoy` | its text |
  | `ignition` | `on` / `off` |

- **`fuel` format:** up to 6 significant digits (C `%.6g`). Then:
  - If that text is only digits with an optional `-`, `.0` is appended: `3` → `3.0`, `-2` → `-2.0`, `17` → `17.0`.
  - Text that already has a `.` or an exponent is printed as is: `7.5`, `6.59`, `1e+20`.
  - Non-finite values print exactly `inf`, `-inf` or `nan` (every NaN prints `nan`). The VM writes these three itself and doesn't rely on the C library's spelling.

### 7.10 Input: `refuel`
```
refuel(size);      refuel(tyres[2]);
```
- One target: a non-`bolted` scalar variable or an array element. It reads one value of the target's type from standard input:

| Target type | Input accepted (after skipping whitespace, newlines included) |
|---|---|
| `rpm` | `-?[0-9]+`, and the value must fit in 32 bits |
| `fuel` | `-?[0-9]+(\.[0-9]+)?`. A whole number such as `5` is also accepted; this is a deliberate refinement of G13. No exponent, no `.5`, no `5.` |
| `car` | the next single non-whitespace character |
| `convoy` | the rest of the current line, without the line end. A `\r` before the `\n` is removed (Windows input). Because leading whitespace and blank lines are skipped, a `convoy` read with `refuel` is never empty and never starts with a space. |
| `ignition` | the word `on` or `off` |

- **Token boundary:** for `rpm`, `fuel` and `ignition`, the value must be followed by whitespace or end of input. So `12abc`, `5.56x`, `5.`, `onx` are all **invalid input**. After a successful `refuel`, reading continues right after the value.
- Malformed input, or end of input before a value, is a **runtime error**.

---

## 8. Functions: `engine` / `exhaust`
```
engine rpm power(rpm base, rpm times) {
    rpm result = 1;
    laps (rpm i = 0; i < times; i += 1) {
        result = result * base;
    }
    exhaust result;
}

engine neutral greet(convoy name) {
    honk("Welcome, ", name);
    exhaust;
}
```
- Syntax: `engine <return-type> <name> ( <params> ) { <statements> }`, where the return type is a scalar type or `neutral`.
- Parameters: zero or more, separated by commas. A parameter is `T name` (scalar, **passed by value**) or `T name[]` (array, **passed by reference**: changes made by the callee are visible to the caller).
- Functions are defined only at the top level (no nested functions). They may be called **before their definition**, because the compiler collects all signatures in a first pass. **Recursion** is supported.
- **Return paths:** a non-`neutral` function must execute `exhaust expr;` on every path. The check is conservative:
  - A statement list always returns if one of its statements always returns.
  - An `steer` always returns only if it has a final `detour` and every branch always returns.
  - A `gearbox` always returns only if it has `idle` and every clause always returns.
  - Loops are never treated as always returning.
  - A `neutral` function returns implicitly at its closing `}`.
- **Overloading:** several functions may share a name if their parameter type lists differ. `rpm` vs `fuel` vs `rpm[]` all count as different. Functions that differ only in return type are a "redeclared function" error.
- **Overload resolution** for a call `f(a1…an)`:
  1. The candidates are the functions named `f` with n parameters.
  2. Per argument the cost is 0 for an exact type match, 1 for `rpm` → `fuel` widening, and impossible otherwise. An array parameter needs an array argument with exactly the same element type (cost 0).
  3. The candidate with the lowest total cost wins. If two or more share the lowest cost, it's an "ambiguous call" error. If no candidate fits, it's a "no matching overload" error.
- **Entry point:** exactly one function `engine neutral ignite()`, with no parameters and return type `neutral`. A missing, duplicated or wrongly typed `ignite` is a semantic error. `ignite` is a reserved word, so it can't be called from TORQUE code.
- A function call used in an expression must not have return type `neutral`.

---

## 9. Program structure
```
program   = { global-declaration | function-definition }     (any order)
```
Example:
```
bolted rpm TANK_SIZE = 30;          # global constant

engine neutral ignite() {
    honk("Tank size: ", TANK_SIZE);
}
```
Execution: global variables are set to their literal initializers (or defaults), then `ignite()` runs. The program ends when `ignite` returns, or at the first runtime error.

---

## 10. Errors and diagnostics
Every diagnostic has the form `file:line:col: error[PHASE]: message`, where PHASE is one of:

| PHASE | Reported by | Examples |
|---|---|---|
| `LEX` | lexer (§2.8) | illegal character, unterminated string |
| `SYN` | parser | unexpected token, missing `;`, `a < b < c` |
| `SEM` | semantic analysis | undeclared/redeclared name, type mismatch, invalid cast, wrong argument count/types, ambiguous or unmatched overload, missing return, wrong `exhaust` form, non-`ignition` condition, non-`rpm` index, bad or duplicate `gear` label, `brake`/`bypass` outside a loop, assignment to `bolted`, `bolted` without initializer, `bolted` array, constant expected in a global initializer, variable/parameter named like a function, array used where a scalar is needed (or the reverse), missing/duplicate/wrong `ignite` |
| `RUN` | the VM | division by zero, array index out of bounds, cast out of range, invalid input, end of input, stack overflow (more than **1000** active function calls, e.g. unbounded recursion) |

- The lexer and parser recover and report as many errors as they can (the parser uses panic-mode recovery). Semantic analysis reports every error it finds. If any phase reports errors, the pipeline stops after that phase.
- A runtime error halts the program after printing the diagnostic, with the line:col of the operation that failed.
- `trqc` exit codes: `0` success · `1` compile errors (LEX/SYN/SEM) · `2` usage or file error · `3` runtime error.

---

## 11. Sample programs

### Sample 1: hello and I/O
```
engine neutral ignite() {
    convoy name;
    honk("Enter your name:");
    refuel(name);
    honk("Welcome to the track, ", name);
}
```

### Sample 2: loops and arrays
```
engine neutral ignite() {
    rpm tyres[5] = {30, 15, 8, 20, 10};
    rpm total = 0;

    laps (rpm i = 0; i < 5; i += 1) {
        steer (tyres[i] == 8) {
            bypass;
        }
        total += tyres[i];
    }
    honk("Total pressure: ", total);     # 75

    rpm left = 3;
    cruise (left > 0) {
        honk("Laps left: ", left);
        left -= 1;
    }

    rev {
        honk("Revved at least once");
    } cruise (off);
}
```

### Sample 3: functions, recursion, overloading, switch, types
```
engine rpm factorial(rpm n) {
    steer (n <= 1) {
        exhaust 1;
    }
    exhaust n * factorial(n - 1);
}

engine fuel average(rpm a, rpm b) {
    exhaust (a + b) / 2.0;              # rpm widened to fuel
}

engine fuel average(fuel a, fuel b) {    # overload
    exhaust (a + b) / 2.0;
}

engine neutral ignite() {
    bolted rpm SIZE = 3;
    car grade = 'A';
    ignition started = on;

    honk(factorial(5));                # 120
    honk(average(7, 8));               # 7.5
    honk(average(5.56, 7.62));         # 6.59

    gearbox (grade) {
        gear 'A': honk("Expert");
        gear 'B': honk("Racer");
        idle:     honk("Rookie");
    }

    steer (started and not (SIZE > 5)) {
        honk("Ready");
    }
}
```

---

## 12. Coverage of the brief's requirements
| BRIEF item | Where in this spec | TORQUE |
|---|---|---|
| Language name | §1 | TORQUE |
| Keywords and reserved words | §2.4 | 27 reserved words |
| Identifiers and naming conventions | §2.3 | `[A-Za-z][A-Za-z0-9_]*`, ≤ 31 chars |
| Data types | §3 | `rpm fuel car convoy ignition` (+ `neutral`, arrays) |
| Arithmetic and logical operators | §4 | `+ - * / %`, `and or not` |
| Relational operators | §4 | `> < >= <= == !=` |
| Assignment operators | §4.1, §6.2 | `= += -= *= /= %=` |
| Conditional structures | §7.2 | `steer` / `detour steer` / `detour` |
| Looping structures | §7.4–7.7 | `laps`, `cruise`, `rev … cruise`, `brake`, `bypass` |
| Switch-case structure | §7.3 | `gearbox` / `gear` / `idle` |
| Function declaration and calling | §8, §7.1 | `engine`, `exhaust`, `f(args)` |
| Array declaration and access | §6.3 | `rpm a[N] = {…}`, `a[i]` |
| Input/output statements | §7.9–7.10 | `honk`, `refuel` |
| Comments and delimiters | §2.2 | `#`, `#[ ]#`, `;`, `{ }`, separators |
