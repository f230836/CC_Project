# TORQUE — Language Design Decisions

> **For the agent:** This file holds the team's answers to sections **B–E** of `docs/REQUIREMENTS_INTERVIEW.md`. Do not re-ask those questions.
> 1. Copy these answers into REQUIREMENTS_INTERVIEW.md.
> 2. Ask the team **section A** (setup) and **section F** (compiler behaviour) questions.
> 3. Ask the team to confirm the short list in §12 ("Filled-in defaults") in one round.
> 4. Check this design for conflicts and LL(1) problems. Report anything you find before writing the spec.
> 5. Then write `docs/LANGUAGE_SPEC.md` and `docs/grammar.bnf` from this file.

---

## 1. Identity
| Item | Decision |
|---|---|
| Language name | **TORQUE** |
| Theme | Cars and racing. Data types are car parts and gauges; statements are how a car is driven. |
| Source file extension | `.trq` |
| Compiler executable | `trqc` |
| Keyword case | Case-sensitive, all keywords lowercase |

## 2. Data types (all car-themed)
| Concept | Keyword | Meaning / rationale | Size in VM |
|---|---|---|---|
| Integer | `rpm` | engine revs are counted in whole numbers | 32-bit signed |
| Float | `fuel` | fuel is measured in decimals (12.5 litres) | 64-bit double |
| Character | `car` | one car is a single unit | 8-bit char |
| String | `convoy` | a convoy is a chain of cars, as a string is a chain of chars | immutable, VM-managed |
| Boolean | `ignition` | literals `on` (true) / `off` (false) | 1 byte |
| Void | `neutral` | in neutral the engine drives nothing; valid only as a function return type | — |
| Constant qualifier | `bolted` | `bolted rpm MAX = 30;` must be initialized, cannot be assigned again | — |

## 3. Lexical structure
| Element | Rule |
|---|---|
| Identifiers | `[A-Za-z][A-Za-z0-9_]*`, max 31 chars, case-sensitive, cannot be a reserved word |
| Integer literal | `[0-9]+` (decimal only) |
| Float literal | `[0-9]+\.[0-9]+` (a digit is required on both sides: write `0.45`, not `.45`) |
| Char literal | `'x'` with escapes `\n \t \\ \' \0` |
| String literal | `"..."` with escapes `\n \t \\ \"`; must close on the same line |
| Boolean literals | `on`, `off` |
| Statement terminator | `;` |
| Blocks | `{ }`, **mandatory** for every if/else/loop/function body |
| Single-line comment | `#` to end of line |
| Multi-line comment | `#[ ... ]#`, not nestable; unterminated is a lexical error |
| Separators | `( ) [ ] { } , ; :` |

### Reserved words (27)
```
rpm fuel car convoy ignition neutral bolted on off
engine exhaust ignite
steer detour
gearbox gear idle
laps cruise rev brake bypass
honk refuel
and or not
```
(`ignite` is reserved because it is the mandatory entry-point name.)

## 4. Operators
| Category | Operators |
|---|---|
| Arithmetic | `+ - * / %` (unary `-` too) |
| Relational | `> < >= <= == !=` |
| Logical | `and or not` (short-circuit evaluation) |
| Assignment | `= += -= *= /= %=` |
| No | `++`, `--`, bitwise operators, ternary |

### Precedence (highest → lowest) and associativity
| Level | Operators | Associativity |
|---|---|---|
| 1 | `f(...)` call, `a[i]` index, `( )` grouping | left |
| 2 | unary `-`, `not` | right |
| 3 | `* / %` | left |
| 4 | `+ -` | left |
| 5 | `< <= > >=` | non-associative (`a < b < c` is a syntax error) |
| 6 | `== !=` | non-associative |
| 7 | `and` | left |
| 8 | `or` | left |

Assignment is a **statement**, not an expression (`x = y = 3;` is invalid). This keeps the grammar LL(1) and avoids `=` vs `==` mistakes in conditions.

## 5. Type rules
- Arithmetic works on `rpm` and `fuel`. Mixing them widens `rpm` → `fuel` implicitly; the result is `fuel`.
- `fuel` → `rpm` requires an explicit cast: `rpm(x)` (truncates). The other casts are `fuel(x)`, `rpm(c)` for a car's char code, and `car(n)`.
- `%` takes `rpm` operands only. Integer `/` truncates toward zero. Division by zero is a runtime error in the VM.
- `+` on two `convoy`s concatenates them. No other arithmetic is allowed on convoy, car or ignition.
- Relational `< <= > >=`: numeric types and `car`. `== !=`: any two operands of the same type (after widening).
- Conditions (`steer`, `cruise`, `laps`) must be of type `ignition`. There is no implicit number → boolean conversion.
- `and`, `or`, `not` take `ignition` operands.
- Type equivalence is by **name**.

## 6. Declarations and variables
```
rpm speed;                         # declaration
rpm speed = 30;                    # declaration + initialization
rpm a = 1, b = 2, c;               # declaration list (the L-attributed example for Phase 4)
bolted fuel MAX_FUEL = 12.7;       # constant
speed = speed - 1;                 # assignment
speed -= 1;                        # compound assignment
```
- Block scope. An inner block may shadow an outer name. Redeclaration in the **same** scope is an error. Use before declaration is an error.
- Global variables are allowed at the top level.
- Uninitialized variables default to 0 / 0.0 / `'\0'` / `""` / `off`.

## 7. Arrays
```
rpm tyres[3];                      # declaration (size must be a positive integer literal)
rpm tyres[3] = {30, 15, 8};        # initialization (count must be ≤ size; the rest default to 0)
tyres[1] = 20;                     # indexing
honk(tyres[0]);
```
- One-dimensional only. The index must be of type `rpm`.
- **Runtime bounds checking** in the VM; out-of-bounds access is a runtime error with line number.
- Arrays are passed to functions by reference (parameter syntax `rpm arr[]`). Arrays cannot be assigned as a whole.

## 8. Control flow

### If / else-if / else: `steer` / `detour steer` / `detour`
```
steer (tank >= 50.0) {
    honk("Full tank");
} detour steer (tank >= 20.0) {
    honk("Half tank");
} detour {
    honk("Refuel soon");
}
```
`detour steer` works like C's `else if`: it is `detour` followed by a `steer` statement, so it needs no extra keyword. Nested `steer` inside a block is allowed. Because braces are mandatory, there is no dangling-else problem; document this in Phase 1.

### Switch: `gearbox` / `gear` / `idle`
```
gearbox (tyres[1]) {
    gear 30: honk("Full pressure");
    gear 15: honk("Half pressure");
             honk("Pump soon");
    idle:    honk("Unknown pressure");
}
```
- The gearbox expression is `rpm` or `car`. Gear labels are integer or char **literals** of the same type, and duplicate labels are a semantic error.
- **No fall-through.** Each `gear` runs its statements up to the next `gear`, `idle` or `}`, then exits the gearbox.
- `idle` is optional, at most once, and must come last.

### For loop: `laps`
```
laps (rpm i = 0; i < 5; i += 1) {
    honk(i);
}
```
- Init is a single declaration or assignment, condition is an `ignition` expression, step is an assignment. All three parts are required. A variable declared in init is scoped to the loop.

### While loop: `cruise`
```
cruise (speed > 0) {
    speed -= 1;
}
```

### Do-while loop: `rev` … `cruise`
```
rev {
    revs += 1;
} cruise (revs < 3);
```
The body runs at least once. Note the `;` after the condition.

### Break / continue: `brake` / `bypass`
```
brake;     # exit the innermost loop
bypass;    # skip to the next iteration of the innermost loop
```
Both are valid only inside `laps`, `cruise` or `rev` loops (not just inside a `gearbox`); otherwise it is a semantic error.

## 9. Functions: `engine` / `exhaust`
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
- Syntax: `engine <return-type> <name>(<params>) { ... }`. Parameters are `type name` or `type name[]` for arrays. Scalars are passed by value.
- `exhaust expr;` returns a value; `exhaust;` returns from a `neutral` function. A non-`neutral` function must `exhaust` a value on every path (semantic check).
- Recursion is supported.
- Functions may be called before their definition (the compiler collects signatures in a first pass).
- **Overloading** by parameter count/types is supported (this covers the Phase 4 overloading/polymorphism bullet). Functions cannot differ only in return type.
- **Entry point:** exactly one `engine neutral ignite() { ... }` with no parameters. If it is missing or duplicated, that is a semantic error.

## 10. Input / output
```
honk("Speed: ", speed);      # output: prints each argument in order, then a newline
refuel(tank);                # input: reads one value of the variable's type from stdin
refuel(tyres[2]);            # array elements may be read
```
- `honk` and `refuel` are statements, not functions.
- `honk` accepts one or more expressions of any type except `neutral`; `ignition` prints as `on`/`off`.
- `refuel` takes one assignable variable or array element. Invalid input for that type is a runtime error.

## 11. Program structure
A `.trq` file is a sequence of top-level global declarations and `engine` function definitions, in any order. Execution starts at `ignite()`.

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

### Sample 3: functions, recursion, switch, types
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

## 12. Filled-in defaults: ask the team to confirm these in one round
These weren't discussed explicitly; they were set to the interview's recommended options:
1. Assignment is a statement only; no `++`/`--`.
2. Relational and equality operators are non-associative.
3. Only `rpm` → `fuel` converts implicitly; everything else needs a cast.
4. `+` concatenates convoys.
5. `gearbox` has no fall-through; labels are int or char literals.
6. All three `laps` header parts are required.
7. Arrays are 1-D, with runtime bounds checking, passed by reference.
8. Overloading by parameter types is supported.
9. Functions may be called before they are defined.
10. Globals are allowed; uninitialized variables default to zero values.
11. `honk` prints a newline after its arguments.
12. Float literals need a leading digit (`0.45`).

## 13. Mandatory-construct coverage (BRIEF cross-check)
| BRIEF feature | TORQUE |
|---|---|
| Integer, Float, Character, String, Boolean | `rpm`, `fuel`, `car`, `convoy`, `ignition` |
| Declaration, initialization, assignment | §6 |
| `+ - * / %` | §4 |
| `> < >= <= == !=` | §4 |
| AND, OR, NOT | `and`, `or`, `not` |
| IF, IF-ELSE, nested IF | `steer`, `detour steer`, `detour`, nested blocks |
| SWITCH-CASE, DEFAULT | `gearbox`, `gear`, `idle` |
| FOR, WHILE, DO-WHILE | `laps`, `cruise`, `rev … cruise` |
| Function declaration, parameters, return | `engine`, params, `exhaust` |
| Array declaration, initialization, indexing | §7 |
| Read/Input, Print/Output | `refuel`, `honk` |
| Comments and delimiters | `#`, `#[ ]#`, `;`, `{ }` |
