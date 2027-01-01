#!/usr/bin/env bash
# spec_check.sh: every check that a change to the documents, the proposals or the
# rule corpus passes before a merge (docs/proposals/spec-change-process.md §3).
#
# It regenerates two committed files, the rule corpus's manifest.tsv and
# coverage.tsv, and says so if that changed them: commit the result. It builds no
# compiler. It takes about half a minute. The output is kept only after a failure.
#
# Usage:  scripts/spec_check.sh
set -u
cd "$(git rev-parse --show-toplevel 2>/dev/null)" || { echo "spec_check: not in a git repo" >&2; exit 2; }
BASE="${SCRATCH:-/var/tmp/bezel-scratch}"
mkdir -p "$BASE" && OUT="$(mktemp -d "$BASE/spec_check.XXXXXX")" || exit 2
RULES=tests/conformance/rules
GEN="$RULES/manifest.tsv $RULES/coverage.tsv"
before="$(cat $GEN | sha256sum)"

# The generated files come first: two of the checks below read them.
gen() { python3 "$RULES/corpus.py" build && python3 "$RULES/coverage.py"; }
gen > "$OUT/generate" 2>&1; echo $? > "$OUT/generate.rc"

run() { local name=$1; shift; "$@" > "$OUT/$name" 2>&1; echo $? > "$OUT/$name.rc"; }
citations() { python3 scripts/check_src_citations.py && python3 scripts/check_k_citations.py; }
corpus() { python3 "$RULES/corpus.py" lint && python3 "$RULES/corpus.py" check && python3 scripts/check_coverage_currency.py --strict; }
run documents bash scripts/check_docs.sh &
{ run proposals bash scripts/check_proposals.sh; run citations citations; } &
run corpus corpus &
run corpus-tools python3 "$RULES/test_rules.py" &
wait

fail=0
for name in generate documents proposals citations corpus corpus-tools; do
  if [ "$(cat "$OUT/$name.rc" 2>/dev/null)" = 0 ]; then
    echo "ok    $name"
  else
    fail=1; echo "FAIL  $name"; tail -n 25 "$OUT/$name" | sed 's/^/      /'
  fi
done
[ "$before" = "$(cat $GEN | sha256sum)" ] || echo "note  manifest.tsv or coverage.tsv was regenerated: commit it with the change"
if [ "$fail" = 0 ]; then
  rm -r -- "$OUT"; echo "spec_check: OK"
else
  echo "      full output: $OUT"; echo "spec_check: FAIL"
fi
exit "$fail"
