# REQUIREMENTS_INTERVIEW.md

The agent MUST get answers to these questions from the team before writing LANGUAGE_SPEC.md or any code.

## How to run the interview (instructions for the agent)
- Ask in rounds of at most 8 questions, grouped by section, in order A → F.
- For every question, offer 2–4 concrete options and mark one **(recommended)** with a one-line reason. Show a tiny code snippet whenever the choice is about syntax.
- If the team answers "you decide" or "default", use the recommended option and record it as `DEFAULT`.
- After each round, write the answers into the **Answers** column below before asking the next round.
- After section F, propose a complete one-page language summary plus 3 sample programs (hello/IO, loops+arrays, functions+switch). Revise until the team says "approved". Then write `docs/LANGUAGE_SPEC.md`.
- Check all answers against each other for conflicts (e.g. `=` used for both assignment and equality, a keyword clashing with a type name, `:` used ambiguously). Point out each conflict and get it resolved before the spec is written.
- Every design choice must keep the grammar LL(1)-parsable by recursive descent, after left factoring / left-recursion removal. Warn the team if a choice breaks this.

Sources of answers: Round 1 and Round 2 replies in the agent session of 2026-12-04, and the team's design file `TORQUE_LANGUAGE.md` (sections B–E, copied below; § numbers refer to that file).

## A. Project setup
| # | Question | Options / notes | Answer |
|---|---|---|---|
| A1 | Team member names and who owns which phases (for viva prep) | e.g. M1: Phases 1–2, M2: 3–4, M3: 5–7 | **No split.** The whole team owns every phase; all work is done together in one session on this machine. Viva notes are written per phase, not per owner. |
| A2 | Implementation language | C11 hand-written **(recommended — closest to course theory, no hidden magic)** / C++17 / C with Flex+Bison | **C11, hand-written lexer + recursive-descent parser** (team choice) |
| A3 | Build + OS | GCC MinGW-w64 + Makefile on Windows **(recommended)** / CMake / WSL | **DEFAULT** — GCC 16.2.0 (MSYS2 UCRT64, `C:/msys64/ucrt64/bin`) + GNU Make 4.4.1 on Windows 11; installed 2026-12-04 |
| A4 | Compiler executable name and source-file extension | e.g. `novac` + `.nv` | **`trqc`**, source files **`.trq`** (TORQUE_LANGUAGE.md §1) |
| A5 | Using git? Who commits? | | **No git.** All work happens on this one Windows machine. |
| A6 | Phase deadlines (dates) | | **None.** No deadlines; the team asked for all phases to be done. |

## B. Identity and lexical design
| # | Question | Options / notes | Answer |
|---|---|---|---|
| B1 | Language name + theme/flavour of keywords | plain English / themed words / short symbolic | **TORQUE**, car theme: types are car parts and gauges, statements are how a car is driven (§1–2) |
| B2 | Keyword case | case-sensitive lowercase **(recommended)** / UPPERCASE / case-insensitive | Case-sensitive, all keywords lowercase |
| B3 | Program structure | explicit start/end markers / entry function like `main` **(recommended: entry function — makes functions uniform)** | Entry function: exactly one `engine neutral ignite() { … }`; top level = global declarations + `engine` functions, any order (§9, §11) |
| B4 | Statement terminator | `;` **(recommended)** / newline / custom symbol | `;` |
| B5 | Block delimiters | `{ }` **(recommended)** / keyword pairs like `then … end` | `{ }`, mandatory for every if/else/loop/function body |
| B6 | Comments | single-line marker + multi-line pair (e.g. `#` and `#* … *#`). Must multi-line comments nest? | `#` to end of line; `#[ … ]#` multi-line, **not nestable**; an unterminated one is a lexical error |
| B7 | Identifier rules | letters/digits/underscore, must start with letter, max length (e.g. 31), case-sensitive | `[A-Za-z][A-Za-z0-9_]*`, max 31 chars, case-sensitive, not a reserved word |
| B8 | Literals | int (decimal only? hex?), float (`3.14`, exponent?), char (`'a'`, escapes), string (`"…"`, escapes `\n \t \" \\`), bool words (`true/false`?) | int `[0-9]+` decimal only; float `[0-9]+\.[0-9]+` (digits on both sides, no exponent); char `'x'` with `\n \t \\ \' \0`; string `"…"` with `\n \t \\ \"`, must close on the same line; bool `on` / `off` |

## C. Types, variables, operators
| # | Question | Options / notes | Answer |
|---|---|---|---|
| C1 | Type keywords for int, float, char, string, bool | | `rpm` (int, 32-bit), `fuel` (float, 64-bit double), `car` (char), `convoy` (string, immutable), `ignition` (bool); `neutral` = void, return type only |
| C2 | Declaration form | `type name = value;` / `let name: type = value;` / `var name as type` | `type name = value;`, with lists `rpm a = 1, b = 2, c;` |
| C3 | Constants? (`const`) | yes / no | Yes: `bolted`, e.g. `bolted rpm MAX = 30;` (must be initialized, never reassigned) |
| C4 | Assignment operator(s) | `=` / `:=` / `<-`; compound `+= -= *= /= %=`? increment `++/--`? | `= += -= *= /= %=`; no `++`/`--`. Assignment is a **statement**, not an expression |
| C5 | Logical operator spelling | words `and or not` / symbols `&& \|\| !` / both | Words `and or not`, short-circuit |
| C6 | Equality vs assignment symbol (must differ) | | `==` equality, `=` assignment |
| C7 | Implicit conversions | int→float widening only, everything else needs explicit cast **(recommended)** / strict, no implicit / C-like | Only `rpm` → `fuel` is implicit |
| C8 | Explicit cast syntax | `float(x)` / `(float) x` / `x as float` | Function-style: `rpm(x)` (truncates; also car → char code), `fuel(x)`, `car(n)` |
| C9 | String operations | `+` concatenation? comparison with `==`? length built-in? | `+` concatenates two convoys; `==`/`!=` compare; no length built-in |
| C10 | Integer division and `%` on floats | C semantics **(recommended)** / error | Integer `/` truncates toward zero; `%` only on `rpm`; division by zero is a VM runtime error |

## D. Control flow
| # | Question | Options / notes | Answer |
|---|---|---|---|
| D1 | if / else-if / else syntax | `if (c) {…} elif (c) {…} else {…}` etc. Dangling-else must be resolved (mandatory braces resolve it trivially; if braces are optional, else binds to the nearest if) | `steer (c) {…} detour steer (c) {…} detour {…}`. Braces are mandatory, so dangling-else can't happen |
| D2 | switch syntax + fallthrough | no fallthrough, implicit break **(recommended)** / C-style with `break`. Case label types allowed (int, char, string?) | `gearbox (e) { gear 30: … idle: … }`. No fall-through; labels are int or char literals matching the gearbox type; duplicate labels are an error; `idle` is optional, at most once, last |
| D3 | for-loop form | C-style `for (init; cond; step)` / range `for i from 1 to 10 step 1` | `laps (init; cond; step) {…}`, C-style, all three parts required; a variable declared in init is scoped to the loop |
| D4 | while and do-while syntax | | while: `cruise (c) {…}`; do-while: `rev {…} cruise (c);` |
| D5 | `break` / `continue` supported? | yes **(recommended)** / no | Yes: `brake;` / `bypass;`, only inside loops (not just inside `gearbox`) |

## E. Functions, arrays, I/O
| # | Question | Options / notes | Answer |
|---|---|---|---|
| E1 | Function declaration syntax + return type position + void keyword | | `engine <type> name(params) {…}`; return with `exhaust expr;` / `exhaust;`; void = `neutral`. A non-neutral function must return a value on every path |
| E2 | Recursion supported? | yes **(recommended — easy demo: factorial)** | Yes |
| E3 | Must functions be declared before use? | yes, or allow forward calls via two-pass symbol collection **(recommended)** | Forward calls allowed (first pass collects signatures) |
| E4 | Overloading (by parameter types)? | yes — satisfies Phase 4 "overloading/polymorphism" bullet **(recommended)** / no | Yes, by parameter count/types; functions can't differ only in return type |
| E5 | Parameter passing | by value; arrays by reference **(recommended)** | Scalars by value; arrays by reference (`rpm arr[]`) |
| E6 | Array syntax | declaration `int a[5];`, init `{1,2,3}`, indexing `a[i]`. 1-D only **(recommended)** or 2-D too? | `rpm tyres[3];`, `rpm tyres[3] = {30, 15, 8};`, `tyres[i]`. 1-D only; size is a positive int literal; init count ≤ size; index must be `rpm`; no whole-array assignment |
| E7 | Runtime array bounds checking in the VM | yes **(recommended)** / no | Yes, runtime error with line number |
| E8 | Global variables allowed? | | Yes; uninitialized variables default to 0 / 0.0 / `'\0'` / `""` / `off` |
| E9 | Output statement | `print(a, b)` / `show a, b;` — newline behaviour? | `honk(e1, e2, …);`: one or more args of any non-neutral type, printed in order, then a newline; `ignition` prints `on`/`off` |
| E10 | Input statement | `read(x)` / `x = input()`; how input type is decided | `refuel(x);` / `refuel(a[i]);`: reads one value of the target's declared type; invalid input is a runtime error |

## F. Compiler behaviour and demos
| # | Question | Options / notes | Answer |
|---|---|---|---|
| F1 | Error handling | report all errors per phase with recovery **(recommended)** / stop at first | **DEFAULT** — report all errors in a phase with recovery (panic mode in the parser); the pipeline stops after any phase that reported errors |
| F2 | Target VM style | register VM with N general registers + stack frames **(recommended: 8 registers, so register allocation and spilling are visible)** / pure stack VM | **DEFAULT** — register VM, 8 general registers, stack frames, heap for convoys and arrays |
| F3 | LR-family demo scope (LR(0), SLR, CLR, LALR tables) | `grammar_lab` tool builds them for a small expression/if-else sub-grammar of our language **(recommended — full-language CLR tables are thousands of states and unreadable)** | **DEFAULT** — LR family on a TORQUE sub-grammar (expressions + `steer`/`detour`); FIRST/FOLLOW + LL(1) table on the full grammar |
| F4 | Where the theory write-ups go | one `docs/phaseN_*.md` per phase **(recommended)** | **DEFAULT** — one `docs/phaseN_*.md` per phase |
| F5 | Anything the teacher said in class that the brief doesn't mention? | | **None given** (team answered "do everything recommended"; recorded as none) |

## Round 3 — gate mode, §12 defaults, gap resolutions (team: "do everything recommended")

**Gate mode (DEFAULT, option a):** the team said "just do all phases". At every phase gate the agent still runs the full gate (including the `compiler-reviewer` subagent) and records the gate report in `docs/PROGRESS.md`, then continues to the next phase automatically if the gate passes. The agent stops and asks only if a gate fails after 3 genuine attempts, or if the frozen spec or grammar would have to change. **Exception:** `LANGUAGE_SPEC.md` still needs the team's explicit "approved" before any compiler code is written (CLAUDE.md hard rule).

**TORQUE_LANGUAGE.md §12 filled-in defaults:** all 12 **confirmed** (DEFAULT).

**Gaps found in the design review, all resolutions accepted (DEFAULT):**
| # | Gap | Resolution |
|---|---|---|
| G1 | Call as a statement | `f(args);` is allowed; a non-neutral result is discarded |
| G2 | Overload resolution | exact match wins; otherwise the unique candidate with the fewest `rpm→fuel` widenings; a tie is an "ambiguous call" error; no candidate is a "no matching overload" error |
| G3 | Cast table | `rpm(rpm\|fuel\|car)`, `fuel(rpm\|fuel)`, `car(rpm\|car)`; `car(n)` with n outside 0–255 and `rpm(c)` with c out of range or NaN are runtime errors |
| G4 | Empty `gear` body | at least one statement per `gear`/`idle` clause (no C-style label grouping) |
| G5 | Negative labels | `gear -1:` allowed |
| G6 | Global initializers | literals only (numbers may have a leading `-`) |
| G7 | `laps` header | init = one variable declaration (no list, no array, no `bolted`) or one assignment; step = one assignment |
| G8 | Relational on `car` | both operands `car`, or both numeric |
| G9 | `fuel` division by `0.0` | runtime error, as for `rpm` |
| G10 | `bolted` | scalar variables only |
| G11 | Name clash | a variable may not have the same name as a function |
| G12 | Bare blocks / empty statement | not allowed; empty bodies `{ }` are fine |
| G13 | `refuel` formats | `car`: next non-space char; `convoy`: skip leading whitespace, rest of line; `ignition`: `on`/`off`; numbers: literal syntax, optional leading `-` |
| G14 | Printing `fuel` | up to 6 significant digits, always with a decimal point (`7.5`, `3.0`) |
| G15 | Lexer edge cases | `#[` always opens a block comment; `3.` is a malformed number; int literal > 2147483647 is a lexical error; integer overflow at runtime wraps (two's complement) |

**Design review warning (kept as designed):** `not` (level 2) binds tighter than `==`/`<`, so `not a == b` means `(not a) == b`, as in C. Write `not (a == b)`.

## Phase 1 gate review — spec refinements (2026-12-05, pending team approval with the spec)
The `compiler-reviewer` found places where the answers above left behaviour undefined. The agent settled them as below, following the interview's "recommended" defaults and C-like behaviour. They are part of the spec the team is asked to approve.
| # | Point | Decision (LANGUAGE_SPEC section) |
|---|---|---|
| R1 | Global visibility vs file order | Globals are collected in the first pass with the function signatures and are visible in every function body, whatever their position in the file (§6.4) |
| R2 | Use of a name before a local declaration | Resolves to the outer binding (e.g. the global); "undeclared" only if there is none (§6.4) |
| R3 | What running a declaration does | Every time a local declaration runs, it resets the variable to its initializer or default (§6.1) |
| R4 | `gearbox` clause scope | Each `gear`/`idle` clause is its own block scope (§6.4, §7.3). This changes the earlier wording "clauses share the gearbox's scope" |
| R5 | Float literal range; inf/NaN printing | A float literal that overflows a double is a LEX error. `inf`, `-inf`, `nan` are printed exactly like that (§2.6, §7.9). This refines G14: `1e+20`/`inf` have no decimal point |
| R6 | `refuel` token boundaries | `rpm`/`fuel`/`ignition` values must be followed by whitespace or end of input; a `\r` before the newline is dropped from convoys; a loaded convoy is never empty. `fuel` also accepts a whole number such as `5`, which refines G13 (§7.10) |
| R7 | `9mm`, `12abc`, `3.5x` in source | Malformed number (LEX); never split into two tokens. An over-long identifier is one error (§2.3) |
| R8 | Evaluation order | Call and `honk` arguments left to right; in `a[i] = e` the index first, then `e` (§4.3) |
| R9 | Small items | convoy `==` compares contents; `rpm(fuel)` truncates before its range check; the name-clash rule covers parameters; `'\0'` prints nothing; recursion limit 1000 active calls; array parameters carry the caller's length (§3, §5.3, §6.3, §6.4, §7.9, §10) |
