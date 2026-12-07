# QUALITY_GATES.md — Checks the agent MUST run

Paste real command output in reports. A check counts as passed only if it was run and its output was seen.

## Level 1 — after every code change (inner loop)
1. **Clean build**: `make clean && make` with `-std=c11 -Wall -Wextra -Wpedantic -Werror`. Zero warnings.
2. **Full test suite**: `make test` (or the Windows equivalent). All tests pass, including every earlier phase's tests (no regressions).
3. **New behaviour is tested**: the change added at least one valid test and, where errors are possible, one invalid test with an expected-output file.
4. **Self-review of the diff**, by reading it:
   - Does it match `LANGUAGE_SPEC.md` exactly (keywords, precedence, semantics)?
   - Edge cases: empty input, empty blocks, max-length identifiers, nested constructs (≥3 levels), zero-iteration loops, negative numbers, division by zero, empty strings.
   - Memory: every malloc checked, no leaks on error paths, no out-of-bounds reads, no use-after-free.
   - Error messages have the `file:line:col: error[PHASE]: msg` format with correct positions.
5. **PROJECT_GUIDE.md updated** for the changed files and functions.

If the tooling exists (WSL/Linux/clang), also run a sanitizer build (`-fsanitize=address,undefined`) during the test run at least once per phase. On plain MinGW, note that sanitizers are unavailable and instead run a manual allocation/free audit.

## Level 2 — phase gate (before asking the team for approval)
1. Everything in Level 1.
2. **BRIEF coverage**: every bullet for this phase in `docs/PROJECT_BRIEF.md` is ticked, and each has a demo command or file reference next to it.
3. **Adversarial tests**: write at least 5 programs designed to break this phase (malformed input, deep nesting, pathological expressions such as `((((1))))` or `a-b-c-d` for associativity, very long lines, a file with only comments). All of them must behave as specified: no crash, no hang, correct diagnostics.
4. **End-to-end regression**: every program in `examples/` runs through all phases built so far, with outputs unchanged.
5. **Independent review**: invoke the `compiler-reviewer` subagent on this phase's files. Fix every BLOCKER and MAJOR it finds, re-run Level 1, and list any MINORs you chose not to fix, with reasons.
6. **Docs**: `docs/phaseN_*.md` is complete, uses real output (not invented output), and every PROJECT_GUIDE.md section touched by this phase is current.
7. **PROGRESS.md** updated.

### Gate report format (send to the team, then wait for "approved")
```
PHASE N GATE — <PASS/FAIL>
Build: <warnings count>   Tests: <passed>/<total>   New tests this phase: <n>
BRIEF items covered: <list with demo commands>
Reviewer findings: <blockers fixed / majors fixed / minors open>
Known limitations: <list or "none">
Files added/changed: <list>
Viva note: the 3 things each owner should be ready to explain about this phase
```

## Level 3 — final submission
- Fresh clone → build → `make test` passes on Windows.
- Every BRIEF checkbox ticked.
- Each `examples/` program produces the same output optimized and unoptimized.
- Following PROJECT_GUIDE.md's demo script top to bottom works exactly as written.
- `compiler-reviewer` does a final full-repo review and returns no BLOCKER/MAJOR findings.
