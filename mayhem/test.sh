#!/usr/bin/env bash
#
# mayhem/test.sh — RUN this repo's OWN functional test suite (already built by mayhem/build.sh).
# exit 0 = pass. EDIT per repo. PATCH-grade oracle: after an agent patches the source, the grader
# rebuilds (build.sh) then runs this. DELETE this file if the repo has no meaningful tests.
#
# IMPORTANT:
#  * Must assert BEHAVIOR/OUTPUT, not just exit status. The oracle has to check asserted values /
#    golden-output diffs / known-answer results — so a PATCH that "fixes" a bug by making the program
#    exit(0) (or any no-op) FAILS here. Running inputs and checking only "exit 0 / didn't crash" is
#    NOT a functional test (it's trivially reward-hackable) — use the project's real assertion suite.
#  * Do NOT build here — mayhem/build.sh already compiled the test suite (with the project's normal
#    flags). This script only RUNS the pre-built tests and reports counts. If the test runner is
#    missing, that's a build.sh bug — fail loudly rather than silently rebuilding.
#  * REQUIRED OUTPUT — a CTRF (https://ctrf.io) summary so Mayhem/the PATCH grader reads the counts:
#      - writes a CTRF JSON report to ${CTRF_REPORT:-$SRC/ctrf-report.json}, and
#      - prints a one-line `CTRF {...}` marker to stdout (same JSON, compact).
#    Only `results.summary` (with tests/passed/failed/pending/skipped/other) is required.
#    Use the emit_ctrf helper below; it computes tests = passed+failed+skipped and sets the exit
#    code (0 iff failed==0). Map your framework's output to passed/failed/skipped.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${MAYHEM_JOBS:=$(nproc)}"   # build parallelism; env-overridable, falls back to nproc (use -j"$MAYHEM_JOBS")
cd "$SRC"

# emit_ctrf <tool> <passed> <failed> [skipped] [pending] [other]
# Writes a CTRF report (file + stdout `CTRF {...}` marker) and returns non-zero iff failed>0.
emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

# EDIT: RUN the test runner that mayhem/build.sh produced, then map its output to counts.
#   ctest:        (cd build-tests && ctest) ; parse "<P> tests passed, <F> failed out of <T>"
#   gtest binary: ./build-tests/<prog> ; parse "[==========] N ... ran." / "[  PASSED  ] P" / "[ SKIPPED ] S"
#   make/minunit: ./out/<runner> ; parse its pass/fail/total
# Do NOT compile here — if the runner is absent, fail (build.sh should have produced it).

# Upstream's cppunit suite (tests/), built by build.sh with normal flags. cppunit's TextOutput
# prints one "<Suite>: <ran>/<total>, <pct>% correct" line per suite (the last one per suite is
# final), plus per-assertion failure lines; we turn the counts into CTRF.
RUNNER="$SRC/mayhem/build-tests/bin/tests"
[ -x "$RUNNER" ] || { echo "test runner $RUNNER missing — run mayhem/build.sh first" >&2; emit_ctrf cppunit 0 1 0; exit 1; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
# The suite loads eqemu_config.json / creates shared-memory files relative to cwd; keep that scratch.
( cd "$work" && "$RUNNER" ) > "$work/out.txt" 2>&1
rc=$?
cat "$work/out.txt"

# IPCMutexTest needs a writable server shared-memory path set up by a real install (it fails with
# 0% even upstream's CI-less checkout); it is reported as skipped, every other suite must pass.
SKIP_SUITES="IPCMutexTest"
passed=0; failed=0; skipped=0; suites=0
while read -r name ran total pct; do
  suites=$((suites+1))
  if [[ " $SKIP_SUITES " == *" $name "* ]]; then skipped=$((skipped+total)); continue; fi
  ok=$(( total * pct / 100 ))
  passed=$((passed+ok)); failed=$((failed+total-ok))
done < <(grep -oE '[A-Za-z0-9_]+: [0-9]+/[0-9]+, [0-9]+% correct' "$work/out.txt" \
          | sed -E 's/^([A-Za-z0-9_]+): ([0-9]+)\/([0-9]+), ([0-9]+)% correct/\1 \2 \3 \4/' \
          | awk '{last[$1]=$0} END {for (k in last) print last[k]}')

# Expect all 10 upstream suites to have reported; anything less (crash, no-op runner) is a failure.
if [ "$suites" -lt 10 ]; then
  echo "only $suites/10 suites reported (runner rc=$rc)" >&2
  failed=$((failed + 10 - suites))
fi
emit_ctrf cppunit "$passed" "$failed" "$skipped"
