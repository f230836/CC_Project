# Phase 7 — Target Code Generation and the TORQUE VM

This document describes the target machine of `trqc` (a simulated register
machine, "the TORQUE VM") and how the optimized TAC of Phase 6 is
translated into its instructions and run. Every listing below is **real
output** of `trqc`, pasted in by a script. The same outputs are checked by
golden tests in `tests/expected/` and `tests/examples/`.

Source files:

| File | What it holds |
|---|---|
| `src/vm.h`, `src/vm.c` | the instruction set, the cost of each instruction, the printer, and the interpreter (`vm_run`) |
| `src/regalloc.h`, `src/regalloc.c` | register and address descriptors, `getReg`, spilling |
| `src/codegen.h`, `src/codegen.c` | instruction selection, Sethi-Ullman ordering, next-use information, peephole, the `--asm` report |
| `src/main.c` | `run_asm` (`--asm`) and `run_vm` (`--run` and the default mode) |

```
trqc file.trq --asm                  # VM code, register allocation, spills, ordering, peephole, cost
trqc file.trq --run                  # compile (with all optimizations) and run on the VM
trqc file.trq                        # the same as --run
trqc file.trq --run --passes=none    # run the unoptimized program (must give the same output)
```

The pipeline is: annotated AST → TAC (Phase 5) → optimized TAC (Phase 6) →
VM code (`codegen_generate`) → `vm_run`.

## 1. The machine

| Part | Description |
|---|---|
| Registers | 8 general registers `R0`–`R7`. Any register can hold any value. |
| Values | Every register and memory slot holds a *tagged* `Value`: `rpm` (32-bit integer), `fuel` (64-bit double), `car` (0..255), `convoy` (a pointer to an immutable string), `ignition` (0/1), or an array reference. The VM uses the tag to print and compare values (types were already checked in Phase 4). |
| Global area | One slot per global variable (`[g+n]`). Slot numbers come from the Phase 4 symbol table. |
| Frames | One frame per active call (`[fp+n]`): parameters, then local variables, then the homes of temporaries (§4). |
| Constant pool | Every constant used by the program, stored once (`LDC R1, 2.5` loads pool entry `2.5`). |
| Argument stack | `ARG` pushes the arguments of the next call here; `CALL` moves them into the new frame. |
| Call stack | At most 1000 active TORQUE calls (LANGUAGE_SPEC §10), plus `$start`. One more is a "stack overflow" runtime error. |

The program starts in `$start`, which sets the globals and calls `ignite$`.
It ends when `$start` returns.

## 2. The instruction set and its cost  (BRIEF: target instruction set, cost)

The **cost** of an instruction is its static cost. The model (Aho et al.
§8.2.2) is 1 per instruction, plus 1 for each extra word (a memory
address, a constant-pool index, a jump target or an immediate operand).
Multiplication and division are slower operations and cost more.

| Group | Instruction | Meaning | Cost |
|---|---|---|---|
| data movement | `LDC Rd, c` | `Rd = constant c` | 2 |
| | `LD Rd, [fp+n]` / `LDG Rd, [g+n]` | load a frame / global slot | 2 |
| | `ST [fp+n], Ra` / `STG [g+n], Ra` | store into a frame / global slot | 2 |
| | `MOV Rd, Ra` | `Rd = Ra` | 1 |
| rpm arithmetic (32-bit wrap-around) | `ADD SUB Rd, Ra, Rb` | `Rd = Ra op Rb` | 1 |
| | `MUL Rd, Ra, Rb` | multiplication | 2 |
| | `DIV MOD Rd, Ra, Rb` | truncating division, remainder (division by zero is a runtime error) | 4 |
| | `ADDI SUBI Rd, Ra, #k` | `Rd = Ra op k` (immediate) | 2 |
| | `MULI Rd, Ra, #k` | `Rd = Ra * k` | 3 |
| | `NEG Rd, Ra` | `Rd = -Ra` | 1 |
| fuel arithmetic | `FADD FSUB Rd, Ra, Rb`, `FNEG Rd, Ra` | | 1 |
| | `FMUL Rd, Ra, Rb` | | 2 |
| | `FDIV Rd, Ra, Rb` | (division by zero is a runtime error, LANGUAGE_SPEC §4.3) | 4 |
| convoy | `CAT Rd, Ra, Rb` | concatenation (allocates a new convoy) | 2 |
| ignition | `NOT Rd, Ra` | | 1 |
| conversions | `ITOF FTOI CTOI ITOC Rd, Ra` | rpm→fuel, fuel→rpm, car→rpm, rpm→car (range-checked) | 1 |
| comparisons | `CLT CLE CGT CGE CEQ CNE Rd, Ra, Rb` | `Rd = (Ra relop Rb)` as a ignition value | 1 |
| control | `JMP L` | `goto L` | 2 |
| | `BLT BLE BGT BGE BEQ BNE Ra, Rb, L` | `if Ra relop Rb goto L` | 2 |
| | `BT Ra, L` / `BF Ra, L` | `if Ra goto L` / `if not Ra goto L` | 2 |
| arrays | `ANEW [fp+n], N x T` / `ANEWG [g+n], N x T` | create (or reset) an array of N elements of type T | 3 |
| | `ALD Rd, Ra[Rb]` | `Rd = Ra[Rb]` (bounds-checked) | 2 |
| | `AST Ra[Rb], Rd` | `Ra[Rb] = Rd` (bounds-checked) | 2 |
| calls | `ARG Ra` | push the next argument | 1 |
| | `CALL Rd, f, n` / `CALL f, n` | call `f` with the last `n` arguments; the result goes in `Rd` | 2 |
| | `RET Ra` / `RET` | return (with a value) | 1 |
| input/output | `PRINT Ra` | print one value (formats of LANGUAGE_SPEC §7.9) | 1 |
| | `PRINTLN` | print a newline | 1 |
| | `READ Rd, T` | read one value of type T (rules of LANGUAGE_SPEC §7.10) | 2 |
| | `HALT` | stop (in the instruction set; not emitted by the code generator) | 1 |

`vm_cost` in `src/vm.c` is this table. `--asm` prints the cost of every
instruction, a total per function (before and after peephole), and a
total for the program.

## 3. Instruction format (encoding)

The VM does not use a bit-level encoding. Each instruction is one
`VmInstr` record:

| Field | Meaning |
|---|---|
| `op` | the operation (`VmOp`, one per row of §2) |
| `dst`, `src_a`, `src_b` | register numbers 0–7, or -1 when unused (`src_b` is the element count of `ANEW` and the argument count of `CALL`) |
| `imm` | the extra word: constant-pool index, slot number, jump target (instruction index), function index, or immediate value |
| `type` | the element type of `ANEW` and the type read by `READ` |
| `line`, `column` | the source position, used in runtime error messages |
| `tac_index` | the TAC instruction it came from (printed in the "from TAC" column) |

So every instruction has at most three register fields and one extra
word, the shape of a classic three-address register machine. The listing
form is `MNEMONIC dst, src_a, src_b` (`vm_format`).

## 4. Calling convention and stack-frame layout

**Calling sequence** for `t = call f, n`:

1. The caller evaluates every argument and executes one `ARG Ra` per
   argument, left to right (the TAC `param`s).
2. Before `CALL`, the caller stores every value that is still needed and
   exists only in a register (`ra_store_needed`). All registers are
   *caller-saved*: the callee may overwrite any of them.
3. `CALL Rd, f, n` creates a new frame for `f`. It copies the last `n`
   pushed arguments into frame slots `0 … n-1`, sets every other slot to
   "empty", and jumps to instruction 0 of `f`. If 1000 TORQUE calls are
   already active, it reports a stack overflow instead.
4. `RET Ra` frees the frame (and the arrays it created), returns to the
   caller, and puts the value in the caller's `Rd`. The code generator
   always uses `R0` for a call's result.
5. Before `RET`, the callee stores every global variable it changed that
   is still only in a register. The caller may read the globals from
   memory after the call.
6. After the call, the code generator forgets all register contents
   (`ra_clear`). Values are reloaded from their homes when they are next
   used.

**Frame layout** of a function (`slot_count = frame_size + temp_count`):

| Slots | Contents |
|---|---|
| `[fp+0]` … `[fp+p-1]` | the `p` parameters (an array parameter holds a reference to the caller's array) |
| `[fp+p]` … `[fp+frame_size-1]` | local variables, with the slot numbers of the Phase 4 symbol table (one slot per local) |
| `[fp+frame_size]` … | one *home* per temporary: temporary `tK` lives in `[fp+frame_size+K-1]` when it has to be stored |

The `--asm` header of each function shows this split, for example
`(1 param, 4 frame slots: 1 for variables + 3 temporary homes)`.

## 5. Memory for arrays and strings

- **Arrays.** `ANEW [fp+n], N x T` puts a new array of `N` default values
  in a frame slot. The array belongs to that activation and is freed when
  the activation returns. If the slot already holds this activation's
  array of the same length (a declaration inside a loop), the array is
  reset in place instead of allocated again. An array argument is passed
  *by reference*: the callee's slot holds the same array, so changes are
  visible to the caller (LANGUAGE_SPEC §8). Global arrays (`ANEWG`) live
  until the program ends. Every `ALD`/`AST` checks
  `0 <= index < length`.
- **Belts (strings).** A convoy is immutable. Constants live in the
  constant pool. `CAT` and `READ` create new convoys, which the VM records
  in a list and frees when the program ends. Copying a convoy copies only
  the pointer. Every empty-convoy default value is one shared empty string.

## 6. Instruction selection  (BRIEF: instruction selection)

`select_instruction` in `src/codegen.c` translates each TAC instruction
with a pattern table. "x→R" means "a register holding x, from `getReg`"
(§7).

| TAC pattern | VM code |
|---|---|
| `x = y op z` (rpm `+ - *`, z a constant) | `ADDI` / `SUBI` / `MULI  Rx, Ry, #z` |
| `x = c op y` (rpm `+ *`, c a constant) | `ADDI` / `MULI  Rx, Ry, #c` (operands swapped: commutative) |
| `x = y op z` (rpm) | `ADD SUB MUL DIV MOD  Rx, Ry, Rz` |
| `x = y op z` (fuel) | `FADD FSUB FMUL FDIV  Rx, Ry, Rz` |
| `x = y + z` (convoy) | `CAT  Rx, Ry, Rz` |
| `x = y relop z` | `CLT … CNE  Rx, Ry, Rz` |
| `x = - y`, `x = not y` | `NEG` or `FNEG`, `NOT` |
| `x = i2f y`, `f2i`, `c2i`, `i2c` | `ITOF`, `FTOI`, `CTOI`, `ITOC` |
| `x = y`, `x = c` | only the load of `y` (`LD`/`LDG`) or `c` (`LDC`) if it is not in a register yet; that register then also holds `x` (`ra_define_copy`), and `x` is stored only if needed later |
| `x = a[i]` | `ALD  Rx, Ra, Ri` |
| `a[i] = y` | `AST  Ra[Ri], Ry` |
| `array a[N]` | `ANEW [fp+n], N x T` (or `ANEWG` for a global) |
| `goto L` | `JMP L` |
| `if y relop z goto L` | `BLT … BNE  Ry, Rz, L` |
| `if y goto L` / `ifFalse y goto L` | `BT Ry, L` / `BF Ry, L` |
| `param y` | `ARG Ry` |
| `x = call f, n` / `call f, n` | `CALL R0, f, n` / `CALL f, n` |
| `return y` / `return` | `RET Ry` / `RET` |
| `print y` / `println` | `PRINT Ry` / `PRINTLN` |
| `x = read T` | `READ Rx, T` |
| `L:` | (none: the label becomes the address of the next instruction) |

Loads (`LD`, `LDG`, `LDC`) and stores (`ST`, `STG`) are not in the
table. The register allocator adds them when a value is not in a
register, or must be saved (§7).

## 7. Register allocation  (BRIEF: register allocation, registers for temporaries)

`src/regalloc.c` implements the code generator of Aho et al. §8.6, with
`getReg`:

- **Register descriptor.** For each register, the values it holds
  (`holds[r]`).
- **Address descriptor.** For each value (variable, temporary or
  constant): the registers holding it (`registers`, a bit mask), whether
  its home in memory is up to date (`in_memory`), its next use
  (`next_use`), and whether it is needed after the block (`live_out`).
- **Next-use information.** `generate_block` scans each block backwards
  once to record, for every instruction, the next use of each operand
  (§8.5.3).
- **getReg** (`ra_use` for an operand, `ra_result` for a result) chooses,
  in order:
  1. a register that already holds the value;
  2. an empty register;
  3. a register whose values are all *safe to drop*: each one is a
     constant, already in memory, held in another register too, or never
     used again;
  4. otherwise it **spills**: it takes the register whose values are next
     used farthest in the future, stores its dirty values to their homes
     (`ST`), and reuses it. The spill is logged.
- **Constants are never stored.** They are reloaded with `LDC`
  (rematerialization).
- **End of a block.** Every dirty value that is live after the block is
  stored to its home before the final jump. Live after the block means:
  every variable (but in a block that ends with `return`, only globals,
  because the caller may read them), and temporaries used in another
  block. Then the descriptors are cleared.
- **Before a call.** Every dirty value that is used later in the block,
  or is live after it, is stored, because the callee may overwrite every
  register (§4).

**Temporaries in registers.** A temporary used only inside its block
normally lives only in a register and is never stored (`t1 -> R7` in §9).
It is stored in its home slot only when it is spilled, when it is used in
another block, or when it is still needed after a call in the same block
(in `honk(a * b + f())`, `t1 = a * b` is stored before `CALL` and loaded
again after it). The "register
allocation" section of `--asm` lists every variable and temporary with all
the registers it was given, and marks the ones that were spilled.

**Spilling example.** `tests/valid/vm_registers.trq` keeps ten values
live at once, more than the 8 registers:

`tests/valid/vm_registers.trq`:

```
# Phase 7: register pressure. Ten values are live at the same time, more
# than the VM's 8 registers, so the allocator must spill and reload them;
# a wide expression and a deep one exercise the Sethi-Ullman ordering.
engine rpm mix(rpm a, rpm b, rpm c, rpm d, rpm e, rpm f, rpm g, rpm h, rpm i, rpm j) {
    rpm p = a + b, q = c + d, r = e + f, s = g + h, t = i + j;
    rpm u = a * b, v = c * d, w = e * f, x = g * h, y = i * j;
    exhaust (p - q) * (r - s) + t + (u + v) * (w - x) - y;
}

engine neutral ignite() {
    rpm a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i = 9, j = 10;
    honk(mix(a, b, c, d, e, f, g, h, i, j));
    honk((a + b) * (c + d) - (e + f) * (g - h) + (i * j - (a - (b - (c - (d - e))))));
    rpm deep = a - (b - (c - (d - (e - (f - (g - (h - (i - j))))))));
    honk(deep);
    fuel m = 1.5, n = 2.5;
    honk((m + n) * (m - n) / (m * n + (m + 1.0) * (n + 1.0)));
}
```

`trqc tests/valid/vm_registers.trq --asm --passes=none`, function `mix$rrrrrrrrrr`:

```
function mix$rrrrrrrrrr  (10 params, 29 frame slots: 20 for variables + 9 temporary homes)
  addr  instruction                 cost  from TAC
     0  LD      R0, [fp+0]             2  1: p = a + b
     1  LD      R1, [fp+1]             2  
     2  ADD     R2, R0, R1             1  
     3  LD      R3, [fp+2]             2  2: q = c + d
     4  LD      R4, [fp+3]             2  
     5  ADD     R5, R3, R4             1  
     6  LD      R6, [fp+4]             2  3: r = e + f
     7  LD      R7, [fp+5]             2  
     8  ADD     R0, R6, R7             1  
     9  LD      R1, [fp+6]             2  4: s = g + h
    10  LD      R3, [fp+7]             2  
    11  ADD     R1, R1, R3             1  
    12  LD      R3, [fp+8]             2  5: t = i + j
    13  LD      R4, [fp+9]             2  
    14  ADD     R3, R3, R4             1  
    15  LD      R4, [fp+0]             2  6: u = a * b
    16  LD      R6, [fp+1]             2  
    17  MUL     R4, R4, R6             2  
    18  LD      R6, [fp+2]             2  7: v = c * d
    19  LD      R7, [fp+3]             2  
    20  MUL     R6, R6, R7             2  
    21  LD      R7, [fp+4]             2  8: w = e * f
    22  ST      [fp+15], R4            2  
    23  LD      R4, [fp+5]             2  
    24  MUL     R4, R7, R4             2  
    25  LD      R7, [fp+6]             2  9: x = g * h
    26  ST      [fp+17], R4            2  
    27  LD      R4, [fp+7]             2  
    28  MUL     R4, R7, R4             2  
    29  LD      R7, [fp+8]             2  10: y = i * j
    30  ST      [fp+18], R4            2  
    31  LD      R4, [fp+9]             2  
    32  MUL     R4, R7, R4             2  
    33  SUB     R2, R2, R5             1  11: t1 = p - q
    34  SUB     R0, R0, R1             1  12: t2 = r - s
    35  MUL     R0, R2, R0             2  13: t3 = t1 * t2
    36  ADD     R0, R0, R3             1  14: t4 = t3 + t
    37  LD      R1, [fp+15]            2  15: t5 = u + v
    38  ADD     R1, R1, R6             1  
    39  LD      R2, [fp+17]            2  16: t6 = w - x
    40  LD      R3, [fp+18]            2  
    41  SUB     R2, R2, R3             1  
    42  MUL     R1, R1, R2             2  17: t7 = t5 * t6
    43  ADD     R0, R0, R1             1  18: t8 = t4 + t7
    44  SUB     R0, R0, R4             1  19: t9 = t8 - y
    45  RET     R0                     1  20: return t9
  register allocation (value -> registers it was given):
    p -> R2
    a -> R0, R4
    b -> R1, R6
    q -> R5
    c -> R3, R6
    d -> R4, R7
    r -> R0
    e -> R6, R7
    f -> R4, R7
    s -> R1
    g -> R1, R7
    h -> R3, R4
    t -> R3
    i -> R3, R7
    j -> R4
    u -> R1, R4 (spilled)
    v -> R6
    w -> R2, R4 (spilled)
    x -> R3, R4 (spilled)
    y -> R4
    t1 -> R2
    t2 -> R0
    t3 -> R0
    t4 -> R0
    t5 -> R1
    t6 -> R2
    t7 -> R1
    t8 -> R0
    t9 -> R0
  loads 23, stores 3, spills 3
  spills:
    spill: u stored from R4 to [fp+15] (all 8 registers in use)
    spill: w stored from R4 to [fp+17] (all 8 registers in use)
    spill: x stored from R4 to [fp+18] (all 8 registers in use)
  DAG-based ordering (Sethi-Ullman): 1 expression tree, 0 reordered
  peephole (machine-dependent optimization): none
  cost: 79 before peephole, 79 after (46 -> 46 instructions)
```

`u`, `w` and `x` were stored to their homes (`ST` at addresses 22, 26
and 30) to free a register for the next product. Each was chosen because
its next use was the farthest away (rule 4). Values whose last use has
passed are simply dropped (rule 3), because the block ends with `return`
and no local is live after it. The spilled values are reloaded with `LD`
when their turn comes, and the program still prints the right results
(`-419` for `mix`).

## 8. Instruction cost calculation  (BRIEF: instruction cost)

Every `--asm` line shows the instruction's cost (§2). Each function ends
with `cost: X before peephole, Y after (M -> N instructions)`, and the
listing ends with the total cost of the program. Function `factorial$r`
of `examples/sample3_functions_switch.trq`:

`trqc examples/sample3_functions_switch.trq --asm`, function `factorial$r`:

```
function factorial$r  (1 param, 4 frame slots: 1 for variables + 3 temporary homes)
  addr  instruction                 cost  from TAC
     0  LD      R0, [fp+0]             2  1: if n > 1 goto L1
     1  LDC     R1, 1                  2  
     2  BGT     R0, R1, 5              2  
     3  LDC     R0, 1                  2  2: return 1
     4  RET     R0                     1  
  L1:
     5  LD      R0, [fp+0]             2  4: t1 = n - 1
     6  SUBI    R1, R0, #1             2  
     7  ARG     R1                     1  5: param t1
     8  CALL    R0, factorial$r, 1     2  6: t2 = call factorial$r, 1
     9  LD      R1, [fp+0]             2  7: t3 = n * t2
    10  MUL     R2, R1, R0             2  
    11  RET     R2                     1  8: return t3
  register allocation (value -> registers it was given):
    n -> R0, R1
    t1 -> R1
    t2 -> R0
    t3 -> R2
  loads 5, stores 0, spills 0
  spills: none
  DAG-based ordering (Sethi-Ullman): 0 expression trees, 0 reordered
  peephole (machine-dependent optimization): none
  cost: 21 before peephole, 21 after (12 -> 12 instructions)
```

Adding up: 2+2+2+2+1 (base case) + 2+2+1+2+2+2+1 (recursive case) = 21.
`n` is loaded again after the call, because every register may have been
changed by the callee (§4).

## 9. DAG-based code generation: Sethi-Ullman ordering  (BRIEF: DAG-based code generation)

Inside each block, `order_block` finds the *expression trees*. A tree is
a run of pure instructions that cannot fail, where each temporary is
defined once and used once, by the next node up. The tree's DAG gives
each node an **Ershov number** (Sethi-Ullman label), `ershov`:

- a leaf operand needs 1 register;
- a node with children labelled `l1` and `l2` needs `max(l1, l2)` if
  they differ, and `l1 + 1` if they are equal.

`emit_tree` then emits the child with the larger label first, so the
expression is computed with the fewest registers. A tree is "reordered"
when that order differs from the TAC order, which happens when a right
subtree needs more registers than the left one. Only pure instructions
that cannot fail are moved (`is_pure`: arithmetic without division,
comparisons, copies, `i2f`, `c2i`), so the program's behaviour is the
same.

`tests/valid/vm_sethi_ullman.trq`:

```
# Phase 7: DAG-based code generation (Sethi-Ullman ordering). In
# (a + b) - ((c + d) * (e - f)) the right subtree needs 3 registers and the
# left one 2, so the right subtree is evaluated first: 3 registers instead of 4.
engine neutral ignite() {
    rpm a;
    rpm b;
    rpm c;
    rpm d;
    rpm e;
    rpm f;
    refuel(a);
    refuel(b);
    refuel(c);
    refuel(d);
    refuel(e);
    refuel(f);
    honk((a + b) - ((c + d) * (e - f)));
}
```

The TAC evaluates left to right (`t1 = a + b` first):

`trqc tests/valid/vm_sethi_ullman.trq --tac --passes=none` (excerpt):

```
    13  t1 = a + b                         (+, a, b, t1)
    14  t2 = c + d                         (+, c, d, t2)
    15  t3 = e - f                         (-, e, f, t3)
    16  t4 = t2 * t3                       (*, t2, t3, t4)
    17  t5 = t1 - t4                       (-, t1, t4, t5)
```

The VM code (the input comes from `tests/valid/vm_sethi_ullman.in`):

`trqc tests/valid/vm_sethi_ullman.trq --asm`, function `ignite$`:

```
function ignite$  (0 params, 11 frame slots: 6 for variables + 5 temporary homes)
  addr  instruction                 cost  from TAC
     0  READ    R0, rpm                2  1: a = read rpm
     1  READ    R1, rpm                2  2: b = read rpm
     2  READ    R2, rpm                2  3: c = read rpm
     3  READ    R3, rpm                2  4: d = read rpm
     4  READ    R4, rpm                2  5: e = read rpm
     5  READ    R5, rpm                2  6: f = read rpm
     6  ADD     R6, R2, R3             1  8: t2 = c + d
     7  SUB     R7, R4, R5             1  9: t3 = e - f
     8  MUL     R2, R6, R7             2  10: t4 = t2 * t3
     9  ADD     R0, R0, R1             1  7: t1 = a + b
    10  SUB     R0, R0, R2             1  11: t5 = t1 - t4
    11  PRINT   R0                     1  12: print t5
    12  PRINTLN                        1  13: println
    13  RET                            1  14: return
  register allocation (value -> registers it was given):
    a -> R0
    b -> R1
    c -> R2
    d -> R3
    e -> R4
    f -> R5
    t1 -> R0
    t2 -> R6
    t3 -> R7
    t4 -> R2
    t5 -> R0
  loads 0, stores 0, spills 0
  spills: none
  DAG-based ordering (Sethi-Ullman): 1 expression tree, 1 reordered
    tree of #11 (t5 = t1 - t4) needs 3 registers; evaluated as #8 #9 #10 #7 #11
  peephole (machine-dependent optimization): none
  cost: 21 before peephole, 21 after (14 -> 14 instructions)
```

The right subtree `(c + d) * (e - f)` has label 2 + 2 → 3, and the left one
`a + b` has label 2, so `#8 #9 #10` (the right subtree) come before `#7`.
In source order, `t1`, `t2` and `t3` would all be live at the same
time. In this order, at most two temporaries are live at once (`t2` and
`t3`, then `t4` and `t1`). The six variables already sit in `R0`–`R5`.
The block ends with `return`, so a variable is dead after its last use
and its register is reused at once: `t4` goes into `R2` (which held
`c`), and `t1` into `R0` (which held `a`).
Output: `(1 + 2) - ((3 + 4) * (10 - 6)) = -25`.

## 10. Machine-dependent optimization (peephole)

After code generation, `peephole` (§11 of `phase6_optimization.md`)
applies these rules to the VM code:

- strength reduction (`MULI #2` → `ADD`);
- algebraic identities (`MULI #1`, `ADDI #0`, `SUBI #0` → `MOV`);
- removal of useless moves;
- removal of a load after a store of the same slot;
- jump-to-jump;
- removal of a jump to the next instruction;
- removal of unreachable code.

Jumps still name TAC label numbers while peephole runs. Only after it
finishes are they changed to instruction addresses, so deleting an
instruction needs no renumbering of jumps. A function whose last
instruction is not `RET` or `JMP` gets a final `RET`, so control can
never run past its end.

## 11. Running on the VM  (BRIEF: executable/simulated target instructions)

`vm_run` interprets the program with a fetch–execute loop (`step`): it
fetches the instruction at the current frame's `pc`, increments `pc`,
and executes the instruction. Standard output is flushed before a
runtime error is printed on standard error, so the two always appear in
the right order.

`trqc examples/sample3_functions_switch.trq --run`:

```
120
7.5
6.59
Expert
Ready
```

The output equals the "Expected output" comment at the end of the source
file. With `--passes=none` it is the same (the test runner checks this
for every program, §13 of `phase6_optimization.md`).

**Runtime errors** have the format `file:line:col: error[RUN]: message`
and exit code 3. Output printed before the error stays.

| Error | Test | Real output |
|---|---|---|
| division by zero (rpm, `%`, and fuel) | `tests/invalid/run_div_zero.trq`, `run_float_div_zero.trq` | `run_div_zero.trq:4:15: error[RUN]: division by zero` |
| array index out of bounds | `run_index_bounds.trq`, `run_negative_index.trq` | `run_index_bounds.trq:4:13: error[RUN]: array index 5 is out of bounds (size 5)` |
| stack overflow | `run_stack_overflow.trq` | `run_stack_overflow.trq:11:13: error[RUN]: stack overflow: more than 1000 active function calls` |
| cast out of range | `run_cast_range.trq`, `run_car_range.trq` | `run_cast_range.trq:5:10: error[RUN]: rpm(2147483648.0) is out of range` |
| bad input | `run_invalid_input.trq`, `run_end_of_input.trq` | `run_invalid_input.trq:8:5: error[RUN]: invalid input for rpm: '12abc'` |

For example:

`trqc tests/invalid/run_stack_overflow.trq --run` (exit code 3):

```
999
tests/invalid/run_stack_overflow.trq:11:13: error[RUN]: stack overflow: more than 1000 active function calls
```

## 12. Complete example: TAC → VM code

The whole `--asm` listing of `examples/sample3_functions_switch.trq`
(optimized TAC: `trqc examples/sample3_functions_switch.trq --opt-tac`):

`trqc examples/sample3_functions_switch.trq --asm`:

```
TORQUE VM code (registers R0-R7; [fp+n] = frame slot, [g+n] = global slot;
cost model and instruction set: docs/phase7_target.md)

function $start  (0 params, 0 frame slots: 0 for variables + 0 temporary homes)
  addr  instruction                 cost  from TAC
     0  CALL    ignite$, 0             2  1: call ignite$, 0
     1  RET                            1  2: return
  register allocation (value -> registers it was given): none
  loads 0, stores 0, spills 0
  spills: none
  DAG-based ordering (Sethi-Ullman): 0 expression trees, 0 reordered
  peephole (machine-dependent optimization): none
  cost: 3 before peephole, 3 after (2 -> 2 instructions)

function factorial$r  (1 param, 4 frame slots: 1 for variables + 3 temporary homes)
  addr  instruction                 cost  from TAC
     0  LD      R0, [fp+0]             2  1: if n > 1 goto L1
     1  LDC     R1, 1                  2  
     2  BGT     R0, R1, 5              2  
     3  LDC     R0, 1                  2  2: return 1
     4  RET     R0                     1  
  L1:
     5  LD      R0, [fp+0]             2  4: t1 = n - 1
     6  SUBI    R1, R0, #1             2  
     7  ARG     R1                     1  5: param t1
     8  CALL    R0, factorial$r, 1     2  6: t2 = call factorial$r, 1
     9  LD      R1, [fp+0]             2  7: t3 = n * t2
    10  MUL     R2, R1, R0             2  
    11  RET     R2                     1  8: return t3
  register allocation (value -> registers it was given):
    n -> R0, R1
    t1 -> R1
    t2 -> R0
    t3 -> R2
  loads 5, stores 0, spills 0
  spills: none
  DAG-based ordering (Sethi-Ullman): 0 expression trees, 0 reordered
  peephole (machine-dependent optimization): none
  cost: 21 before peephole, 21 after (12 -> 12 instructions)

function average$rr  (2 params, 5 frame slots: 2 for variables + 3 temporary homes)
  addr  instruction                 cost  from TAC
     0  LD      R0, [fp+0]             2  1: t1 = a + b
     1  LD      R1, [fp+1]             2  
     2  ADD     R2, R0, R1             1  
     3  ITOF    R3, R2                 1  2: t2 = i2f t1
     4  LDC     R4, 2.0                2  3: t3 = t2 / 2.0
     5  FDIV    R5, R3, R4             4  
     6  RET     R5                     1  4: return t3
  register allocation (value -> registers it was given):
    a -> R0
    b -> R1
    t1 -> R2
    t2 -> R3
    t3 -> R5
  loads 3, stores 0, spills 0
  spills: none
  DAG-based ordering (Sethi-Ullman): 1 expression tree, 0 reordered
  peephole (machine-dependent optimization): none
  cost: 13 before peephole, 13 after (7 -> 7 instructions)

function average$ff  (2 params, 4 frame slots: 2 for variables + 2 temporary homes)
  addr  instruction                 cost  from TAC
     0  LD      R0, [fp+0]             2  1: t1 = a + b
     1  LD      R1, [fp+1]             2  
     2  FADD    R2, R0, R1             1  
     3  LDC     R3, 2.0                2  2: t2 = t1 / 2.0
     4  FDIV    R4, R2, R3             4  
     5  RET     R4                     1  3: return t2
  register allocation (value -> registers it was given):
    a -> R0
    b -> R1
    t1 -> R2
    t2 -> R4
  loads 3, stores 0, spills 0
  spills: none
  DAG-based ordering (Sethi-Ullman): 0 expression trees, 0 reordered
  peephole (machine-dependent optimization): none
  cost: 12 before peephole, 12 after (6 -> 6 instructions)

function ignite$  (0 params, 6 frame slots: 3 for variables + 3 temporary homes)
  addr  instruction                 cost  from TAC
     0  LDC     R0, 5                  2  1: param 5
     1  ARG     R0                     1  
     2  CALL    R0, factorial$r, 1     2  2: t1 = call factorial$r, 1
     3  PRINT   R0                     1  3: print t1
     4  PRINTLN                        1  4: println
     5  LDC     R1, 7                  2  5: param 7
     6  ARG     R1                     1  
     7  LDC     R2, 8                  2  6: param 8
     8  ARG     R2                     1  
     9  CALL    R0, average$rr, 2      2  7: t2 = call average$rr, 2
    10  PRINT   R0                     1  8: print t2
    11  PRINTLN                        1  9: println
    12  LDC     R1, 5.56               2  10: param 5.56
    13  ARG     R1                     1  
    14  LDC     R2, 7.62               2  11: param 7.62
    15  ARG     R2                     1  
    16  CALL    R0, average$ff, 2      2  12: t3 = call average$ff, 2
    17  PRINT   R0                     1  13: print t3
    18  PRINTLN                        1  14: println
    19  LDC     R1, "Expert"           2  15: print "Expert"
    20  PRINT   R1                     1  
    21  PRINTLN                        1  16: println
    22  LDC     R2, "Ready"            2  17: print "Ready"
    23  PRINT   R2                     1  
    24  PRINTLN                        1  18: println
    25  RET                            1  19: return
  register allocation (value -> registers it was given):
    t1 -> R0
    t2 -> R0
    t3 -> R0
  loads 7, stores 0, spills 0
  spills: none
  DAG-based ordering (Sethi-Ullman): 0 expression trees, 0 reordered
  peephole (machine-dependent optimization): none
  cost: 36 before peephole, 36 after (26 -> 26 instructions)

program cost: 85 before peephole, 85 after
```

## 13. Limitations

- `--trace` (an instruction-by-instruction execution trace, optional in
  PHASE_PLAN) is not implemented.
- Register allocation is local to a basic block. At the end of a block,
  dirty live values are stored, and the next block loads them again.
  There is no global (graph-colouring) allocation.
- The code generator never emits `HALT`. The program ends when `$start`
  returns.
- Costs are static (per instruction in the listing). The VM does not
  count executed cycles.
- Belts created at run time (by `CAT` and `READ`) are freed only when the
  program ends. A loop that builds a long convoy one character at a time
  therefore uses memory proportional to the square of the length.
- `refuel` into a fuel accepts a number too large for a double and
  stores `inf` (the spec does not forbid it; a literal that large is a
  lexical error).
