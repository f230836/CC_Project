# Phase 5 — Three-Address Code (TAC)

This document explains how `trqc` translates a checked TORQUE program into
three-address code. Every listing below is **real output** of
`trqc <file> --tac`, pasted in by a script; each one is also a golden test,
so the listing cannot silently go out of date.

Source files: `src/tac.h` (data structures and public API), `src/tac.c`
(the translation and the printer). Driver: `run_tac` in `src/main.c`.

```
trqc file.trq --tac        # lexer -> parser -> semantic analysis -> TAC
```

If the program has any lexical, syntax or semantic error, the errors are
reported and no TAC is printed (exit code 1); see
`tests/invalid/tac_on_error.trq`.

## 1. The representation: quadruples

Every instruction is a quadruple **(op, arg1, arg2, result)** with at most
one operator. `--tac` prints each instruction twice on one line: the
readable form on the left, the quadruple on the right.

```
     5  t2 = a + t1                        (+, a, t1, t2)
```

The first column is the instruction number inside its function.

### 1.1 Operands

| Kind | Printed as | Meaning |
|---|---|---|
| temporary | `t1`, `t2`, … | a value computed by the compiler; numbered per function, never reused |
| variable | `x`, `x#2` | a global, local or parameter (a symbol-table entry). If two different variables of one function have the same name (shadowing), both are printed as `name#scope` so the listing stays unambiguous |
| constant | `3`, `2.5`, `on`, `'A'`, `"text"` | written like a source literal (escapes included). A fuel constant gets the fewest digits that read back as exactly the same double (`1.0000001`, `0.1`; `tests/valid/tac_fuel_constants.trq`). A long convoy is shown cut to 24 characters, ending `..."`. Convoy constants are kept once in a program-wide string pool |
| label | `L1`, `L2`, … | numbered per program |
| function | `power$rr` | the chosen overload, by its mangled name (Phase 4: one letter per parameter type, upper case for an array) |

### 1.2 Instructions

| Op (quadruple) | Readable form | Meaning |
|---|---|---|
| `=` | `x = y` | copy |
| `+ - * / %` | `x = y + z` | arithmetic on rpm, or on fuel (`/` and `%` on rpm trap on division by zero at run time) |
| `concat` | `x = y concat z` | convoy concatenation |
| `< <= > >= == !=` | `x = y < z` | comparison as a value (ignition) |
| `minus`, `not` | `x = - y`, `x = not y` | unary operators |
| `i2f f2i c2i i2c` | `x = i2f y` | conversions: widening rpm→fuel, and the casts `rpm(...)`, `car(...)` |
| `=[]` | `x = a[i]` | indexed load |
| `[]=` | `a[i] = x` | indexed store |
| `array` | `array a[n]` | (re)create an array, every element set to its type's default |
| `label` | `L1:` | jump target |
| `goto` | `goto L1` | unconditional jump |
| `if< if<= if> if>= if== if!=` | `if x < y goto L1` | conditional jump on a comparison |
| `if`, `ifFalse` | `if x goto L1`, `ifFalse x goto L1` | conditional jump on a ignition value |
| `param` | `param x` | push one argument |
| `call` | `t1 = call f, n` | call `f` with the last `n` params (no `t1 =` for a neutral function) |
| `return` | `return x` / `return` | leave the function |
| `print`, `println` | `print x`, `println` | one `honk` argument; end of the `honk` line |
| `read` | `x = read rpm` | one `refuel`, typed by the target |

Phase 6 also uses `nop` internally (a deleted instruction) — it never
appears in printed output.

### 1.3 Program structure

The program is a list of functions. The first, **`$start`**, sets every
global variable (in declaration order) and then calls `ignite`; the VM in
Phase 7 starts there. Each function header shows its number of parameters,
frame slots (parameters + locals, from Phase 4) and temporaries.

## 2. Translation scheme (syntax-directed translation)

The translation is a syntax-directed translation over the annotated AST of
Phase 4 (types, chosen overloads and widenings are already decided). It
follows the classic schemes of Aho et al., chapter 6:

| Function in `tac.c` | Attribute it computes | Used for |
|---|---|---|
| `gen_expr(E)` | returns `E.addr`, emits `E.code` | every value-producing expression |
| `gen_cond(B, B.true, B.false)` | emits jumping code (inherited labels; `0` = fall through) | conditions of `steer`, loops, `and`/`or`/`not` |
| `gen_stmt(S)` with `break_label`, `continue_label` | emits `S.code` | statements; `brake` / `bypass` |

Two small improvements keep the code close to what a textbook shows:

* **Retargeting.** `x = a + b` is emitted as one instruction
  (`x = a + b`), not `t1 = a + b; x = t1`: when the value of an assignment
  is a fresh temporary, the instruction that produced it writes `x`
  directly (`emit_assign`).
* **Fall-through labels.** `gen_cond` receives `0` for the label that is
  reached by falling through, so an `steer` produces one inverted jump
  (`if a >= b goto L1`) rather than a jump plus a `goto`.

## 3. Variable declarations  (BRIEF: variable declarations)

* A **global** declaration becomes code in `$start`; a **local** one becomes
  code at the point where it appears, and runs every time it is reached.
* Without an initializer, the variable gets its type's default value
  (`0`, `0.0`, `""`, `'\0'`, `off`; LANGUAGE_SPEC §5).
* A rpm initializer of a fuel variable is widened with `i2f`.
* `rpm a = 1, b = a + 1;` declares left to right, so `b` sees the new `a`.
* An array is created with `array a[N]` (all elements default), then each
  listed element is stored with `[]=`.

`tests/valid/tac_declarations.trq`:

```
# Phase 5: TAC for variable declarations.
# Globals are set in $start before ignite runs; a local declaration runs
# every time it is reached (default value when it has no initializer);
# an array is reset by "array a[N]", then the listed elements are stored.
rpm lap_count = 3;
fuel rate = -2.5;
convoy name;
ignition ready;
bolted car GRADE = 'A';
rpm table[4] = {7, -1};

engine neutral ignite() {
    rpm count;
    fuel widened = 5;              # rpm literal widened: i2f
    convoy text = "ready";
    rpm a = 1, b = a + 1, c;
    car letters[3] = {'x'};
    honk(lap_count, rate, name, ready, GRADE, table[1], count, widened, text, a, b, c, letters[0]);
}
```

`trqc tests/valid/tac_declarations.trq --tac`:

```
Three-address code (quadruples: op, arg1, arg2, result)

function $start  (sets the globals, then calls ignite)
     1  lap_count = 3                      (=, 3, -, lap_count)
     2  rate = - 2.5                       (minus, 2.5, -, rate)
     3  name = ""                          (=, "", -, name)
     4  ready = off                        (=, off, -, ready)
     5  GRADE = 'A'                        (=, 'A', -, GRADE)
     6  array table[4]                     (array, 4, -, table)
     7  table[0] = 7                       ([]=, 0, 7, table)
     8  t1 = - 1                           (minus, 1, -, t1)
     9  table[1] = t1                      ([]=, 1, t1, table)
    10  call ignite$, 0                    (call, ignite$, 0, -)
    11  return                             (return, -, -, -)

function ignite$  (0 params, 7 frame slots, 2 temporaries)
     1  count = 0                          (=, 0, -, count)
     2  widened = i2f 5                    (i2f, 5, -, widened)
     3  text = "ready"                     (=, "ready", -, text)
     4  a = 1                              (=, 1, -, a)
     5  b = a + 1                          (+, a, 1, b)
     6  c = 0                              (=, 0, -, c)
     7  array letters[3]                   (array, 3, -, letters)
     8  letters[0] = 'x'                   ([]=, 0, 'x', letters)
     9  t1 = table[1]                      (=[], table, 1, t1)
    10  t2 = letters[0]                    (=[], letters, 0, t2)
    11  print lap_count                    (print, lap_count, -, -)
    12  print rate                         (print, rate, -, -)
    13  print name                         (print, name, -, -)
    14  print ready                        (print, ready, -, -)
    15  print GRADE                        (print, GRADE, -, -)
    16  print t1                           (print, t1, -, -)
    17  print count                        (print, count, -, -)
    18  print widened                      (print, widened, -, -)
    19  print text                         (print, text, -, -)
    20  print a                            (print, a, -, -)
    21  print b                            (print, b, -, -)
    22  print c                            (print, c, -, -)
    23  print t2                           (print, t2, -, -)
    24  println                            (println, -, -, -)
    25  return                             (return, -, -, -)
```

## 4. Arithmetic expressions  (BRIEF: arithmetic expressions)

One operator per instruction, in the order of evaluation: operands are
evaluated **left to right** (LANGUAGE_SPEC §4.3), so `a + b * c` computes
`b * c` into `t1` and then `a + t1`. Operands of mixed rpm/fuel
arithmetic are widened with `i2f` (the conversion Phase 4 recorded as a
`NODE_WIDEN`); explicit casts become `f2i`, `c2i`, `i2c`.

`tests/valid/tac_expressions.trq`:

```
# Phase 5: TAC for arithmetic expressions: one operator per instruction,
# temporaries t1, t2, ... in evaluation order (left to right), widening
# (i2f), explicit casts, unary minus, concatenation and comparisons used as
# values.
engine neutral ignite() {
    rpm a = 7, b = 2, c = 3;
    fuel x = 1.5;
    car letter = 'k';
    convoy word = "re";
    rpm r = a + b * c - (a - b) / c % 2;
    fuel mixed = a * x + b;           # a and b are widened to fuel
    rpm truncated = rpm(x * 3.0);    # f2i
    rpm code = rpm(letter);          # c2i
    car next = car(code + 1);        # i2c
    rpm negative = -a + - -b;
    convoy joined = word + "coil";
    ignition bigger = a > b;
    honk(r, " ", mixed, " ", truncated, " ", code, " ", next, " ", negative, " ", joined, " ", bigger);
}
```

`trqc tests/valid/tac_expressions.trq --tac`:

```
Three-address code (quadruples: op, arg1, arg2, result)

function $start  (sets the globals, then calls ignite)
     1  call ignite$, 0                    (call, ignite$, 0, -)
     2  return                             (return, -, -, -)

function ignite$  (0 params, 14 frame slots, 13 temporaries)
     1  a = 7                              (=, 7, -, a)
     2  b = 2                              (=, 2, -, b)
     3  c = 3                              (=, 3, -, c)
     4  x = 1.5                            (=, 1.5, -, x)
     5  letter = 'k'                       (=, 'k', -, letter)
     6  word = "re"                        (=, "re", -, word)
     7  t1 = b * c                         (*, b, c, t1)
     8  t2 = a + t1                        (+, a, t1, t2)
     9  t3 = a - b                         (-, a, b, t3)
    10  t4 = t3 / c                        (/, t3, c, t4)
    11  t5 = t4 % 2                        (%, t4, 2, t5)
    12  r = t2 - t5                        (-, t2, t5, r)
    13  t6 = i2f a                         (i2f, a, -, t6)
    14  t7 = t6 * x                        (*, t6, x, t7)
    15  t8 = i2f b                         (i2f, b, -, t8)
    16  mixed = t7 + t8                    (+, t7, t8, mixed)
    17  t9 = x * 3.0                       (*, x, 3.0, t9)
    18  truncated = f2i t9                 (f2i, t9, -, truncated)
    19  code = c2i letter                  (c2i, letter, -, code)
    20  t10 = code + 1                     (+, code, 1, t10)
    21  next = i2c t10                     (i2c, t10, -, next)
    22  t11 = - a                          (minus, a, -, t11)
    23  t12 = - b                          (minus, b, -, t12)
    24  t13 = - t12                        (minus, t12, -, t13)
    25  negative = t11 + t13               (+, t11, t13, negative)
    26  joined = word concat "coil"        (concat, word, "coil", joined)
    27  bigger = a > b                     (>, a, b, bigger)
    28  print r                            (print, r, -, -)
    29  print " "                          (print, " ", -, -)
    30  print mixed                        (print, mixed, -, -)
    31  print " "                          (print, " ", -, -)
    32  print truncated                    (print, truncated, -, -)
    33  print " "                          (print, " ", -, -)
    34  print code                         (print, code, -, -)
    35  print " "                          (print, " ", -, -)
    36  print next                         (print, next, -, -)
    37  print " "                          (print, " ", -, -)
    38  print negative                     (print, negative, -, -)
    39  print " "                          (print, " ", -, -)
    40  print joined                       (print, joined, -, -)
    41  print " "                          (print, " ", -, -)
    42  print bigger                       (print, bigger, -, -)
    43  println                            (println, -, -, -)
    44  return                             (return, -, -, -)
```

## 5. IF-ELSE and nested conditions  (BRIEF: IF-ELSE, nested conditions)

Scheme (`gen_if`):

```
steer (B) S1                  steer (B) S1 detour S2
    gen_cond(B, 0, Lend)        gen_cond(B, 0, Lelse)
    S1                          S1
Lend:                           goto Lend
                            Lelse:
                                S2
                            Lend:
```

`detour steer` (else-if) is just an `steer` statement in the `detour` branch, so
nesting falls out of the recursion.

**Short-circuit evaluation** (`gen_cond`):

| Condition | Code |
|---|---|
| `B1 and B2` | `gen_cond(B1, 0, B.false)` then `gen_cond(B2, B.true, B.false)` — if `B1` is false, `B2` is never evaluated |
| `B1 or B2` | `gen_cond(B1, B.true, 0)` then `gen_cond(B2, B.true, B.false)` |
| `not B` | `gen_cond(B, B.false, B.true)` (labels swapped; no instruction) |
| `x relop y` | `if x relop y goto B.true` or the inverted `if x !relop y goto B.false` |
| ignition value `v` | `if v goto B.true` / `ifFalse v goto B.false` |
| constant `on` / `off` | at most an unconditional `goto` |

**fuel comparisons are never inverted.** With a NaN operand every
comparison is false, so `not (x < y)` is *not* the same as `x >= y`. For a
fuel comparison `gen_cond` jumps on the true outcome and adds a `goto`
for the false one — see instructions 35–36 below (`if x < 1.0 goto L11`,
`goto L10`).

`tests/valid/tac_conditions.trq`:

```
# Phase 5: TAC for IF, IF-ELSE, else-if chains and nested conditions.
# Conditions become jumping code with short-circuit and/or/not: only the
# jumps that decide the result are executed. A fuel comparison is never
# inverted (with NaN, not (x < y) is not x >= y): it jumps on true instead.
engine neutral ignite() {
    rpm a = 4, b = 9;
    fuel x = 0.5;
    ignition started = on;
    steer (a < b) {
        honk("if");
    }
    steer (a == b) {
        honk("then");
    } detour {
        honk("else");
    }
    steer (a > 10) {
        honk("big");
    } detour steer (a > 5) {
        honk("medium");
    } detour {
        honk("small");
    }
    steer (started and (a < b or not (b == 9))) {
        steer (x < 1.0) {
            honk("nested");
        }
    }
}
```

`trqc tests/valid/tac_conditions.trq --tac`:

```
Three-address code (quadruples: op, arg1, arg2, result)

function $start  (sets the globals, then calls ignite)
     1  call ignite$, 0                    (call, ignite$, 0, -)
     2  return                             (return, -, -, -)

function ignite$  (0 params, 4 frame slots, 0 temporaries)
     1  a = 4                              (=, 4, -, a)
     2  b = 9                              (=, 9, -, b)
     3  x = 0.5                            (=, 0.5, -, x)
     4  started = on                       (=, on, -, started)
     5  if a >= b goto L1                  (if>=, a, b, L1)
     6  print "if"                         (print, "if", -, -)
     7  println                            (println, -, -, -)
     8  L1:                                (label, -, -, L1)
     9  if a != b goto L3                  (if!=, a, b, L3)
    10  print "then"                       (print, "then", -, -)
    11  println                            (println, -, -, -)
    12  goto L2                            (goto, -, -, L2)
    13  L3:                                (label, -, -, L3)
    14  print "else"                       (print, "else", -, -)
    15  println                            (println, -, -, -)
    16  L2:                                (label, -, -, L2)
    17  if a <= 10 goto L5                 (if<=, a, 10, L5)
    18  print "big"                        (print, "big", -, -)
    19  println                            (println, -, -, -)
    20  goto L4                            (goto, -, -, L4)
    21  L5:                                (label, -, -, L5)
    22  if a <= 5 goto L7                  (if<=, a, 5, L7)
    23  print "medium"                     (print, "medium", -, -)
    24  println                            (println, -, -, -)
    25  goto L6                            (goto, -, -, L6)
    26  L7:                                (label, -, -, L7)
    27  print "small"                      (print, "small", -, -)
    28  println                            (println, -, -, -)
    29  L6:                                (label, -, -, L6)
    30  L4:                                (label, -, -, L4)
    31  ifFalse started goto L8            (ifFalse, started, -, L8)
    32  if a < b goto L9                   (if<, a, b, L9)
    33  if b == 9 goto L8                  (if==, b, 9, L8)
    34  L9:                                (label, -, -, L9)
    35  if x < 1.0 goto L11                (if<, x, 1.0, L11)
    36  goto L10                           (goto, -, -, L10)
    37  L11:                               (label, -, -, L11)
    38  print "nested"                     (print, "nested", -, -)
    39  println                            (println, -, -, -)
    40  L10:                               (label, -, -, L10)
    41  L8:                                (label, -, -, L8)
    42  return                             (return, -, -, -)
```

The last `steer` shows a nested short-circuit: `started and (a < b or not (b == 9))`
becomes three jumps (instructions 31–33), and `b == 9` is only tested when
`a < b` is false.

## 6. SWITCH-CASE: `gearbox`  (BRIEF: SWITCH-CASE)

**Decision: compare chain, not a jump table.** The gearbox value is
computed once (into a temporary if it is not already a variable or a
constant), then compared with each `gear` label in source order. A jump
table would need dense integer labels; TORQUE also allows car labels
and sparse/negative ones, and the compare chain is the scheme the course
presents for few cases. Phase 6 does not change it.

```
    t = E
    if t == c1 goto L1
    if t == c2 goto L2
    goto Lidle            (or Lend when there is no idle clause)
L1: S1   goto Lend
L2: S2   goto Lend
Lidle: Sidle
Lend:
```

There is no fall-through between clauses (LANGUAGE_SPEC §7.6). A `brake`
inside a clause leaves the **enclosing loop**, not the gearbox
(instruction 32 below jumps to the loop exit `L7`).

`tests/valid/tac_gearbox.trq`:

```
# Phase 5: TAC for SWITCH-CASE. The gearbox value is computed once, then
# compared with each label in source order (a compare chain); no match goes
# to idle, or past the gearbox. There is no fall-through: every clause
# ends with a jump to the end. brake inside a clause leaves the enclosing loop.
engine neutral ignite() {
    car grade = 'B';
    gearbox (grade) {
        gear 'A': honk("expert");
        gear 'B': honk("marksman");
                  honk("keep training");
        idle:     honk("trainee");
    }
    laps (rpm i = 0; i < 5; i += 1) {
        gearbox (i % 3 - 1) {
            gear -1: honk("minus one");
            gear 1:  brake;
        }
    }
}
```

`trqc tests/valid/tac_gearbox.trq --tac`:

```
Three-address code (quadruples: op, arg1, arg2, result)

function $start  (sets the globals, then calls ignite)
     1  call ignite$, 0                    (call, ignite$, 0, -)
     2  return                             (return, -, -, -)

function ignite$  (0 params, 2 frame slots, 2 temporaries)
     1  grade = 'B'                        (=, 'B', -, grade)
     2  if grade == 'A' goto L3            (if==, grade, 'A', L3)
     3  if grade == 'B' goto L4            (if==, grade, 'B', L4)
     4  goto L2                            (goto, -, -, L2)
     5  L3:                                (label, -, -, L3)
     6  print "expert"                     (print, "expert", -, -)
     7  println                            (println, -, -, -)
     8  goto L1                            (goto, -, -, L1)
     9  L4:                                (label, -, -, L4)
    10  print "marksman"                   (print, "marksman", -, -)
    11  println                            (println, -, -, -)
    12  print "keep training"              (print, "keep training", -, -)
    13  println                            (println, -, -, -)
    14  goto L1                            (goto, -, -, L1)
    15  L2:                                (label, -, -, L2)
    16  print "trainee"                    (print, "trainee", -, -)
    17  println                            (println, -, -, -)
    18  L1:                                (label, -, -, L1)
    19  i = 0                              (=, 0, -, i)
    20  L5:                                (label, -, -, L5)
    21  if i >= 5 goto L7                  (if>=, i, 5, L7)
    22  t1 = i % 3                         (%, i, 3, t1)
    23  t2 = t1 - 1                        (-, t1, 1, t2)
    24  if t2 == -1 goto L9                (if==, t2, -1, L9)
    25  if t2 == 1 goto L10                (if==, t2, 1, L10)
    26  goto L8                            (goto, -, -, L8)
    27  L9:                                (label, -, -, L9)
    28  print "minus one"                  (print, "minus one", -, -)
    29  println                            (println, -, -, -)
    30  goto L8                            (goto, -, -, L8)
    31  L10:                               (label, -, -, L10)
    32  goto L7                            (goto, -, -, L7)
    33  goto L8                            (goto, -, -, L8)
    34  L8:                                (label, -, -, L8)
    35  L6:                                (label, -, -, L6)
    36  i = i + 1                          (+, i, 1, i)
    37  goto L5                            (goto, -, -, L5)
    38  L7:                                (label, -, -, L7)
    39  return                             (return, -, -, -)
```

## 7. Loops  (BRIEF: FOR, WHILE, DO-WHILE)

```
laps (I; B; U) S        cruise (B) S              rev S cruise (B);
    I                    Lcond:                  Lbody:
Lcond:                       gen_cond(B,0,Lend)      S
    gen_cond(B,0,Lend)       S                   Lcond:
    S                        goto Lcond              gen_cond(B,Lbody,0)
Lstep:                   Lend:                   Lend:
    U
    goto Lcond
Lend:
```

| Loop | `brake` (break) goes to | `bypass` (continue) goes to |
|---|---|---|
| `laps` (for) | `Lend` | `Lstep` (so the update runs) |
| `cruise` (while) | `Lend` | `Lcond` |
| `rev … cruise` (do-while) | `Lend` | `Lcond` (the test at the bottom) |

`gen_loop_body` saves the enclosing loop's labels and restores them
afterwards, so `brake` and `bypass` always refer to the **innermost** loop
(`tests/valid/tac_nested_control.trq`). A compound assignment `x += e`
is translated as `x = x + e`.

`tests/valid/tac_loops.trq`:

```
# Phase 5: TAC for FOR, WHILE and DO-WHILE loops, with brake (break) and
# bypass (continue). laps: bypass jumps to the step; cruise and rev: bypass
# jumps to the condition; brake jumps past the loop.
engine neutral ignite() {
    rpm total = 0;
    laps (rpm i = 0; i < 10; i += 1) {
        steer (i % 2 == 0) { bypass; }
        steer (i > 7) { brake; }
        total += i;
    }
    rpm n = 3;
    cruise (n > 0) {
        n -= 1;
        steer (n == 1) { bypass; }
        total += 100;
    }
    rev {
        n += 1;
        steer (n == 2) { brake; }
    } cruise (n < 5);
    honk(total, " ", n);
}
```

`trqc tests/valid/tac_loops.trq --tac`:

```
Three-address code (quadruples: op, arg1, arg2, result)

function $start  (sets the globals, then calls ignite)
     1  call ignite$, 0                    (call, ignite$, 0, -)
     2  return                             (return, -, -, -)

function ignite$  (0 params, 3 frame slots, 1 temporary)
     1  total = 0                          (=, 0, -, total)
     2  i = 0                              (=, 0, -, i)
     3  L1:                                (label, -, -, L1)
     4  if i >= 10 goto L3                 (if>=, i, 10, L3)
     5  t1 = i % 2                         (%, i, 2, t1)
     6  if t1 != 0 goto L4                 (if!=, t1, 0, L4)
     7  goto L2                            (goto, -, -, L2)
     8  L4:                                (label, -, -, L4)
     9  if i <= 7 goto L5                  (if<=, i, 7, L5)
    10  goto L3                            (goto, -, -, L3)
    11  L5:                                (label, -, -, L5)
    12  total = total + i                  (+, total, i, total)
    13  L2:                                (label, -, -, L2)
    14  i = i + 1                          (+, i, 1, i)
    15  goto L1                            (goto, -, -, L1)
    16  L3:                                (label, -, -, L3)
    17  n = 3                              (=, 3, -, n)
    18  L6:                                (label, -, -, L6)
    19  if n <= 0 goto L7                  (if<=, n, 0, L7)
    20  n = n - 1                          (-, n, 1, n)
    21  if n != 1 goto L8                  (if!=, n, 1, L8)
    22  goto L6                            (goto, -, -, L6)
    23  L8:                                (label, -, -, L8)
    24  total = total + 100                (+, total, 100, total)
    25  goto L6                            (goto, -, -, L6)
    26  L7:                                (label, -, -, L7)
    27  L9:                                (label, -, -, L9)
    28  n = n + 1                          (+, n, 1, n)
    29  if n != 2 goto L12                 (if!=, n, 2, L12)
    30  goto L11                           (goto, -, -, L11)
    31  L12:                               (label, -, -, L12)
    32  L10:                               (label, -, -, L10)
    33  if n < 5 goto L9                   (if<, n, 5, L9)
    34  L11:                               (label, -, -, L11)
    35  print total                        (print, total, -, -)
    36  print " "                          (print, " ", -, -)
    37  print n                            (print, n, -, -)
    38  println                            (println, -, -, -)
    39  return                             (return, -, -, -)
```

## 8. Function definitions and calls  (BRIEF: function definitions and calls)

* Each function becomes a TAC function named by its **mangled name**, so
  overloads (`half$f`, `half$r`) are separate functions and each call
  names the overload Phase 4 chose.
* A call: the arguments are evaluated left to right, then one `param`
  per argument, then `t = call f, n`. Nested calls work because a call's
  params are emitted only after all its arguments are computed
  (instructions 2–7 of `ignite$` below).
* `exhaust e` becomes `return e`; every function ends with a `return` (a
  neutral function returns at its closing brace).
* An array argument is passed **by reference**: `param data` passes the
  whole array (Phase 7 passes a reference), so `fill` changes the caller's
  array.

`tests/valid/tac_functions.trq`:

```
# Phase 5: TAC for function definitions and calls. Arguments are evaluated
# left to right, then passed with one "param" each, then "call f, n". The
# call names the chosen overload (mangled name). A neutral function returns at
# its closing brace; an array argument is passed by reference.
engine rpm power(rpm base, rpm times) {
    steer (times == 0) {
        exhaust 1;
    }
    exhaust base * power(base, times - 1);
}

engine fuel half(fuel value) {
    exhaust value / 2;
}

engine fuel half(rpm value) {
    exhaust value / 2.0;
}

engine neutral fill(rpm values[], rpm with) {
    values[0] = with;
}

engine neutral ignite() {
    rpm data[2];
    honk(power(2, power(2, 2)));
    honk(half(3), " ", half(3.0));
    fill(data, 9);
    honk(data[0]);
}
```

`trqc tests/valid/tac_functions.trq --tac`:

```
Three-address code (quadruples: op, arg1, arg2, result)

function $start  (sets the globals, then calls ignite)
     1  call ignite$, 0                    (call, ignite$, 0, -)
     2  return                             (return, -, -, -)

function power$rr  (2 params, 2 frame slots, 3 temporaries)
     1  if times != 0 goto L1              (if!=, times, 0, L1)
     2  return 1                           (return, 1, -, -)
     3  L1:                                (label, -, -, L1)
     4  t1 = times - 1                     (-, times, 1, t1)
     5  param base                         (param, base, -, -)
     6  param t1                           (param, t1, -, -)
     7  t2 = call power$rr, 2              (call, power$rr, 2, t2)
     8  t3 = base * t2                     (*, base, t2, t3)
     9  return t3                          (return, t3, -, -)

function half$f  (1 param, 1 frame slot, 2 temporaries)
     1  t1 = i2f 2                         (i2f, 2, -, t1)
     2  t2 = value / t1                    (/, value, t1, t2)
     3  return t2                          (return, t2, -, -)

function half$r  (1 param, 1 frame slot, 2 temporaries)
     1  t1 = i2f value                     (i2f, value, -, t1)
     2  t2 = t1 / 2.0                      (/, t1, 2.0, t2)
     3  return t2                          (return, t2, -, -)

function fill$Rr  (2 params, 2 frame slots, 0 temporaries)
     1  values[0] = with                   ([]=, 0, with, values)
     2  return                             (return, -, -, -)

function ignite$  (0 params, 1 frame slot, 5 temporaries)
     1  array data[2]                      (array, 2, -, data)
     2  param 2                            (param, 2, -, -)
     3  param 2                            (param, 2, -, -)
     4  t1 = call power$rr, 2              (call, power$rr, 2, t1)
     5  param 2                            (param, 2, -, -)
     6  param t1                           (param, t1, -, -)
     7  t2 = call power$rr, 2              (call, power$rr, 2, t2)
     8  print t2                           (print, t2, -, -)
     9  println                            (println, -, -, -)
    10  param 3                            (param, 3, -, -)
    11  t3 = call half$r, 1                (call, half$r, 1, t3)
    12  param 3.0                          (param, 3.0, -, -)
    13  t4 = call half$f, 1                (call, half$f, 1, t4)
    14  print t3                           (print, t3, -, -)
    15  print " "                          (print, " ", -, -)
    16  print t4                           (print, t4, -, -)
    17  println                            (println, -, -, -)
    18  param data                         (param, data, -, -)
    19  param 9                            (param, 9, -, -)
    20  call fill$Rr, 2                    (call, fill$Rr, 2, -)
    21  t5 = data[0]                       (=[], data, 0, t5)
    22  print t5                           (print, t5, -, -)
    23  println                            (println, -, -, -)
    24  return                             (return, -, -, -)
```

### 8.1 Evaluation order with side effects

LANGUAGE_SPEC §4.3/§7.9 fixes left-to-right evaluation. A global read
before a call that may change it must keep the old value, so `stabilize`
copies it into a temporary first (instructions 1–2, 9, 17 below). A
variable read *after* the last call is used directly (instruction 15).
Expected program output: `1 11`, `11 10 21`, `31`.

`tests/valid/tac_eval_order.trq`:

```
# Phase 5: evaluation order (LANGUAGE_SPEC §4.3, §7.9). Operands and
# arguments are evaluated left to right. A global read before a call that
# may change it is copied into a temporary first, so the call cannot change
# the value already read. Expected output: "1 11", "11 10 21", "31".
rpm g = 1;

engine rpm bump() {
    g += 10;
    exhaust 10;
}

engine neutral ignite() {
    honk(g, " ", g + bump());
    honk(g, " ", bump(), " ", g);
    g += bump();
    honk(g);
}
```

`trqc tests/valid/tac_eval_order.trq --tac`:

```
Three-address code (quadruples: op, arg1, arg2, result)

function $start  (sets the globals, then calls ignite)
     1  g = 1                              (=, 1, -, g)
     2  call ignite$, 0                    (call, ignite$, 0, -)
     3  return                             (return, -, -, -)

function bump$  (0 params, 0 frame slots, 0 temporaries)
     1  g = g + 10                         (+, g, 10, g)
     2  return 10                          (return, 10, -, -)

function ignite$  (0 params, 0 frame slots, 8 temporaries)
     1  t1 = g                             (=, g, -, t1)
     2  t2 = g                             (=, g, -, t2)
     3  t3 = call bump$, 0                 (call, bump$, 0, t3)
     4  t4 = t2 + t3                       (+, t2, t3, t4)
     5  print t1                           (print, t1, -, -)
     6  print " "                          (print, " ", -, -)
     7  print t4                           (print, t4, -, -)
     8  println                            (println, -, -, -)
     9  t5 = g                             (=, g, -, t5)
    10  t6 = call bump$, 0                 (call, bump$, 0, t6)
    11  print t5                           (print, t5, -, -)
    12  print " "                          (print, " ", -, -)
    13  print t6                           (print, t6, -, -)
    14  print " "                          (print, " ", -, -)
    15  print g                            (print, g, -, -)
    16  println                            (println, -, -, -)
    17  t7 = g                             (=, g, -, t7)
    18  t8 = call bump$, 0                 (call, bump$, 0, t8)
    19  g = t7 + t8                        (+, t7, t8, g)
    20  print g                            (print, g, -, -)
    21  println                            (println, -, -, -)
    22  return                             (return, -, -, -)
```

## 9. Array operations  (BRIEF: array operations)

| Source | TAC |
|---|---|
| `rpm tyres[5] = {30, 15, 8};` | `array tyres[5]`, then `tyres[0] = 30`, `tyres[1] = 15`, `tyres[2] = 8` |
| `x = a[i]` (read) | `t = a[i]` (`=[]`, bounds-checked at run time) |
| `a[i] = x` (write) | `a[i] = x` (`[]=`) |
| `a[i] += e` | `t1 = a[i]`, `t2 = t1 + e`, `a[i] = t2` (index evaluated once) |
| `refuel(a[i])` | `t = read <type>`, `a[i] = t` |
| `f(a)` | `param a` (by reference) |

The `ignite` function of `examples/10_arrays.trq`:

```
function ignite$  (0 params, 3 frame slots, 10 temporaries)
     1  array tyres[5]                     (array, 5, -, tyres)
     2  tyres[0] = 30                      ([]=, 0, 30, tyres)
     3  tyres[1] = 15                      ([]=, 1, 15, tyres)
     4  tyres[2] = 8                       ([]=, 2, 8, tyres)
     5  array names[2]                     (array, 2, -, names)
     6  names[0] = "Ace"                   ([]=, 0, "Ace", names)
     7  names[1] = "Viper"                 ([]=, 1, "Viper", names)
     8  t1 = tyres[0]                      (=[], tyres, 0, t1)
     9  t2 = tyres[2]                      (=[], tyres, 2, t2)
    10  t3 = t1 - t2                       (-, t1, t2, t3)
    11  tyres[3] = t3                      ([]=, 3, t3, tyres)
    12  t4 = tyres[4]                      (=[], tyres, 4, t4)
    13  t5 = t4 + 5                        (+, t4, 5, t5)
    14  tyres[4] = t5                      ([]=, 4, t5, tyres)
    15  i = 0                              (=, 0, -, i)
    16  L7:                                (label, -, -, L7)
    17  if i >= 5 goto L9                  (if>=, i, 5, L9)
    18  t6 = tyres[i]                      (=[], tyres, i, t6)
    19  print "tyres["                     (print, "tyres[", -, -)
    20  print i                            (print, i, -, -)
    21  print "] = "                       (print, "] = ", -, -)
    22  print t6                           (print, t6, -, -)
    23  println                            (println, -, -, -)
    24  L8:                                (label, -, -, L8)
    25  i = i + 1                          (+, i, 1, i)
    26  goto L7                            (goto, -, -, L7)
    27  L9:                                (label, -, -, L9)
    28  param tyres                        (param, tyres, -, -)
    29  param 5                            (param, 5, -, -)
    30  t7 = call sum$Rr, 2                (call, sum$Rr, 2, t7)
    31  print "sum = "                     (print, "sum = ", -, -)
    32  print t7                           (print, t7, -, -)
    33  println                            (println, -, -, -)
    34  param tyres                        (param, tyres, -, -)
    35  param 5                            (param, 5, -, -)
    36  call refill$Rr, 2                  (call, refill$Rr, 2, -)
    37  param tyres                        (param, tyres, -, -)
    38  param 5                            (param, 5, -, -)
    39  t8 = call sum$Rr, 2                (call, sum$Rr, 2, t8)
    40  print "after refill, sum = "       (print, "after refill, sum = ", -, -)
    41  print t8                           (print, t8, -, -)
    42  println                            (println, -, -, -)
    43  t9 = names[0]                      (=[], names, 0, t9)
    44  t10 = names[1]                     (=[], names, 1, t10)
    45  print t9                           (print, t9, -, -)
    46  print " and "                      (print, " and ", -, -)
    47  print t10                          (print, t10, -, -)
    48  println                            (println, -, -, -)
    49  return                             (return, -, -, -)
```

And `refuel` into an array element (`tests/valid/tac_io.trq`):

```
function ignite$  (0 params, 3 frame slots, 2 temporaries)
     1  count = 0                          (=, 0, -, count)
     2  array sizes[3]                     (array, 3, -, sizes)
     3  line = ""                          (=, "", -, line)
     4  count = read rpm                   (read, -, -, count)
     5  t1 = read fuel                     (read, -, -, t1)
     6  sizes[count] = t1                  ([]=, count, t1, sizes)
     7  line = read convoy                 (read, -, -, line)
     8  t2 = sizes[count]                  (=[], sizes, count, t2)
     9  print count                        (print, count, -, -)
    10  print " "                          (print, " ", -, -)
    11  print t2                           (print, t2, -, -)
    12  print " "                          (print, " ", -, -)
    13  print line                         (print, line, -, -)
    14  println                            (println, -, -, -)
    15  return                             (return, -, -, -)
```

## 10. Which example shows which requirement

Every BRIEF bullet has an example in `examples/` whose TAC is checked by a
golden test (`tests/examples/<name>.tac.out`), plus a focused test:

| BRIEF Phase 5 bullet | Example (golden) | Focused test (golden in `tests/expected/`) |
|---|---|---|
| Variable declarations | `02_variables` | `tac_declarations` |
| Arithmetic expressions | `03_arithmetic` | `tac_expressions` |
| IF-ELSE statements | `06_conditionals` | `tac_conditions` |
| Nested conditions | `06_conditionals`, `05_logical` | `tac_conditions`, `tac_nested_control` |
| SWITCH-CASE statements | `07_gearbox` | `tac_gearbox` |
| FOR loops | `08_loops` | `tac_loops` |
| WHILE loops | `08_loops` | `tac_loops` |
| DO-WHILE loops | `08_loops` | `tac_loops` |
| Function definitions and calls | `09_functions` | `tac_functions`, `tac_eval_order` |
| Array operations | `10_arrays` | `tac_declarations`, `tac_io` |

Adversarial tests (QUALITY_GATES Level 2, item 3):

| Test | What it tries to break |
|---|---|
| `tac_nested_control` | `brake`/`bypass` inside a gearbox inside two loops; gearbox in a gearbox; a 3-level `not/or/and` condition; an empty loop with constant condition |
| `tac_strings` | escapes in convoy/car constants printed back in source form; empty convoy; comparing convoys |
| `tac_eval_order` | global read before a call that changes it |
| `sem_long_expression` (`--tac`) | 399 operators in one expression (403 instructions, no stack problem) |
| `tac_fuel_constants` | fuel constants that differ only in the 7th digit or later are printed exactly (gate review MAJOR 1) |
| `tac_on_error` (invalid) | `--tac` on a program with semantic errors: errors only, no TAC, exit 1 |

## 11. Limits and notes

* No optimization happens here: constants like `- 2.5` and dead `goto`s
  after a `brake` (e.g. `goto L8` right after `goto L7`) are left for Phase 6.
* A non-neutral function whose last statement is an `steer`/`detour` or a
  gearbox that returns on every path ends with that statement's end label
  and no instruction after it. Semantic analysis (return-path check, §8 of
  the spec) guarantees that point is never reached, so no `return` is
  emitted there; Phase 7 still ends every function's code safely.
* Temporaries are never reused within a function; Phase 7's register
  allocator maps them to registers.
* Each instruction keeps the source line and column of its construct, so
  the VM can report run-time errors as `file:line:col: error[RUN]: …`.
