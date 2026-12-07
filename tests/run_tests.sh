#!/usr/bin/env bash
# run_tests.sh — golden-output test runner for trqc.
# Run it with `make test` (or `bash tests/run_tests.sh`) from any directory.
#
# Test kinds
#   1. CLI tests:      tests/cli/<name>.args      arguments for trqc, ONE PER LINE
#                                                 (an empty file means no arguments)
#                      tests/cli/<name>.expected  expected stdout+stderr
#                      tests/cli/<name>.exit      expected exit code
#   2. Program tests:  tests/valid/<name>.trq     must compile/run with exit code 0
#                      tests/invalid/<name>.trq   must fail with exit code 1 (compile
#                                                 error), or with the code written in
#                                                 tests/invalid/<name>.exit (e.g. 3 =
#                                                 runtime error; LANGUAGE_SPEC §10)
#                      tests/expected/<name>.<mode>.out
#                          expected stdout+stderr of `trqc <file> --<mode>`;
#                          <mode> "default" means no flag. A program may have
#                          several .out files (one per mode); it needs at least one.
#                      tests/valid/<name>.in      optional standard input
#                          (tests/invalid/<name>.in for run-time error tests)
#                      Equivalence (Phase 6/7): for the modes "default" and
#                      "run", the program is run again with `--run
#                      --passes=none` (no optimization) and with each pass
#                      alone (`--passes=fold`, ...); every run must give the
#                      same output and exit code.
#   3. Example tests:  examples/<name>.trq, with expected output in
#                      tests/examples/<name>.<mode>.out; must exit with 0.
#                      Standard input comes from examples/<name>.in if it
#                      exists. This is the end-to-end regression: every
#                      example goes through every phase built so far.
#   4. grammar_lab tests: tests/grammar_lab/<name>.args/.expected/.exit, like
#                      the CLI tests but run with tools/grammar_lab/grammar_lab.exe
#                      (the Phase 3 parsing-theory tool).
#
# Every comparison ignores carriage returns, because Windows text-mode
# output writes \r\n. A test passes only if the output AND the exit code match.
# Each run of trqc is limited to TIME_LIMIT seconds (`timeout`, part of MSYS2's
# coreutils), so a hang is reported as a failure (exit code 124) instead of
# blocking the suite. The script exits with status 1 if any test fails.

set -u
cd "$(dirname "$0")/.." || exit 2

TRQC=./trqc.exe
GRAMMAR_LAB=./tools/grammar_lab/grammar_lab.exe
TIME_LIMIT=10
EQUIVALENCE_PASSES="none fold constprop copyprop cse dce licm jumps"   # Phase 6 equivalence runs
TMP_DIR=$(mktemp -d)
trap 'rm -rf "$TMP_DIR"' EXIT

passed=0
failed=0

# report_result NAME STATUS DETAIL_FILE — prints PASS/FAIL and keeps the totals.
report_result() {
    if [ "$2" = "pass" ]; then
        passed=$((passed + 1))
        printf 'PASS  %s\n' "$1"
    else
        failed=$((failed + 1))
        printf 'FAIL  %s\n' "$1"
        [ -s "$3" ] && sed 's/^/      /' "$3"
    fi
}

# compare_output NAME EXPECTED_FILE ACTUAL_FILE EXPECTED_EXIT ACTUAL_EXIT
# Records a failure if the output text or the exit code differs.
compare_output() {
    local name=$1 expected=$2 actual=$3 want_exit=$4 got_exit=$5
    local detail="$TMP_DIR/detail"
    : > "$detail"
    # Read both files whole; the trailing "x" keeps final newlines significant.
    # (Plain bash on purpose: MSYS2's base install has no diff/cmp.)
    local want got
    want=$(tr -d '\r' < "$expected"; echo x)
    got=$(tr -d '\r' < "$actual"; echo x)
    if [ "$want" != "$got" ]; then
        {
            echo "output differs."
            echo "----- expected -----"
            printf '%s\n' "${want%x}"
            echo "----- actual -------"
            printf '%s\n' "${got%x}"
        } >> "$detail"
    fi
    if [ "$got_exit" -ne "$want_exit" ]; then
        echo "expected exit code $want_exit, got $got_exit" >> "$detail"
        [ "$got_exit" -eq 124 ] && echo "(124 = killed by the ${TIME_LIMIT}s time limit: possible hang)" >> "$detail"
    fi
    if [ -s "$detail" ]; then report_result "$name" fail "$detail"
    else report_result "$name" pass "$detail"; fi
}

if [ ! -x "$TRQC" ]; then
    echo "run_tests: $TRQC not found; run 'make' first" >&2
    exit 2
fi

# ---- 1. CLI tests (and 4. grammar_lab tests) -----------------------------------
# run_args_tests DIR PROGRAM: runs PROGRAM with the arguments of every DIR/*.args.
run_args_tests() {
    local dir=$1 program=$2 args_file base name line got_exit want_exit
    for args_file in "$dir"/*.args; do
        [ -e "$args_file" ] || continue
        base=${args_file%.args}
        name="${dir#tests/}/$(basename "$base")"
        args=()
        while IFS= read -r line || [ -n "$line" ]; do
            line=${line%$'\r'}
            args+=("$line")
        done < "$args_file"
        timeout "$TIME_LIMIT" "$program" "${args[@]}" > "$TMP_DIR/out" 2>&1 < /dev/null
        got_exit=$?
        want_exit=$(tr -d '\r\n ' < "$base.exit")
        compare_output "$name" "$base.expected" "$TMP_DIR/out" "$want_exit" "$got_exit"
    done
}

run_args_tests tests/cli "$TRQC"
if [ -x "$GRAMMAR_LAB" ]; then
    run_args_tests tests/grammar_lab "$GRAMMAR_LAB"
else
    echo "no $GRAMMAR_LAB; run 'make' first" > "$TMP_DIR/detail"
    report_result "grammar_lab" fail "$TMP_DIR/detail"
fi

# ---- 2. Program tests ----------------------------------------------------------
for kind in valid invalid; do
    for source in tests/$kind/*.trq; do
        [ -e "$source" ] || continue
        stem=$(basename "$source" .trq)
        input="tests/$kind/$stem.in"
        [ -e "$input" ] || input=/dev/null
        found=0
        for expected in tests/expected/"$stem".*.out; do
            [ -e "$expected" ] || continue
            found=1
            mode=${expected#tests/expected/"$stem".}
            mode=${mode%.out}
            if [ "$mode" = "default" ]; then
                timeout "$TIME_LIMIT" "$TRQC" "$source" > "$TMP_DIR/out" 2>&1 < "$input"
            else
                timeout "$TIME_LIMIT" "$TRQC" "$source" "--$mode" > "$TMP_DIR/out" 2>&1 < "$input"
            fi
            got_exit=$?
            if [ "$kind" = "valid" ]; then
                want_exit=0
            elif [ -e "tests/invalid/$stem.exit" ]; then
                want_exit=$(tr -d '\r\n ' < "tests/invalid/$stem.exit")
            else
                want_exit=1
            fi
            compare_output "$kind/$stem --$mode" "$expected" "$TMP_DIR/out" "$want_exit" "$got_exit"
            if [ "$mode" = "default" ] || [ "$mode" = "run" ]; then
                # equivalence: the unoptimized program, and each pass alone, must behave the same
                for passes in $EQUIVALENCE_PASSES; do
                    timeout "$TIME_LIMIT" "$TRQC" "$source" --run --passes=$passes > "$TMP_DIR/out" 2>&1 < "$input"
                    got_exit=$?
                    compare_output "$kind/$stem --run --passes=$passes (same as optimized)" "$expected" "$TMP_DIR/out" "$want_exit" "$got_exit"
                done
            fi
        done
        if [ "$found" -eq 0 ]; then
            echo "no tests/expected/$stem.<mode>.out file" > "$TMP_DIR/detail"
            report_result "$kind/$stem" fail "$TMP_DIR/detail"
        fi
    done
done

# ---- 3. Example tests (end-to-end regression) ----------------------------------
for source in examples/*.trq; do
    [ -e "$source" ] || continue
    stem=$(basename "$source" .trq)
    input="examples/$stem.in"
    [ -e "$input" ] || input=/dev/null
    found=0
    for expected in tests/examples/"$stem".*.out; do
        [ -e "$expected" ] || continue
        found=1
        mode=${expected#tests/examples/"$stem".}
        mode=${mode%.out}
        if [ "$mode" = "default" ]; then
            timeout "$TIME_LIMIT" "$TRQC" "$source" > "$TMP_DIR/out" 2>&1 < "$input"
        else
            timeout "$TIME_LIMIT" "$TRQC" "$source" "--$mode" > "$TMP_DIR/out" 2>&1 < "$input"
        fi
        compare_output "examples/$stem --$mode" "$expected" "$TMP_DIR/out" 0 "$?"
        if [ "$mode" = "default" ] || [ "$mode" = "run" ]; then
            # equivalence: the unoptimized program, and each pass alone, must behave the same
            for passes in $EQUIVALENCE_PASSES; do
                timeout "$TIME_LIMIT" "$TRQC" "$source" --run --passes=$passes > "$TMP_DIR/out" 2>&1 < "$input"
                compare_output "examples/$stem --run --passes=$passes (same as optimized)" "$expected" "$TMP_DIR/out" 0 "$?"
            done
        fi
    done
    if [ "$found" -eq 0 ]; then
        echo "no tests/examples/$stem.<mode>.out file" > "$TMP_DIR/detail"
        report_result "examples/$stem" fail "$TMP_DIR/detail"
    fi
done

total=$((passed + failed))
echo "----------------------------------------"
echo "Tests: $passed passed, $failed failed, $total total"
[ "$failed" -eq 0 ]
