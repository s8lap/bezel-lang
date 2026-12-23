#!/usr/bin/env bash
# check_tidy.sh — clang-tidy static-analysis tier (ADVISORY; test-infra
# migration plan §2 / WS7:
# /var/tmp/bezel-scratch/impl-run-2026-07-12/aot-plan/ws7-static-analysis.md).
#
# Wraps run-clang-tidy over <build-dir>/compile_commands.json (requires
# CMAKE_EXPORT_COMPILE_COMMANDS ON — the CMakeLists.txt default) using the
# repo-root .clang-tidy config (clang-analyzer-* + bugprone-*, curated).
#
# Three compile-database caveats, sanitized here before clang-tidy sees the
# database (the first and the last are from WS7, report §1):
#  - CMake's native compile_commands.json carries the CMAKE_CXX_COMPILER_LAUNCHER
#    prefix (ccache, when present) as the first token of each `command`;
#    clang-tidy's driver detection wants the compiler itself first, so the
#    launcher token is stripped.
#
#    THE LAUNCHER TOKEN IS STRIPPED ONLY WHEN IT IS A LAUNCHER (#11331).  The
#    filter used to remove the first token whenever it CONTAINED "ccache",
#    which is also true of a COMPILER that lives in the ccache directory --
#    `/usr/lib64/ccache/clang++`, which is what this machine's compiler IS.
#    So the filter removed the compiler from EVERY command of the database
#    (MEASURED: 6015 of 6015 entries on this tree), and the first word a
#    tool reads was then an ARGUMENT (`-DBEZELC_PATH=...`, `-I<tree>/src`)
#    instead of the program to run.  The rule now is: the first token is
#    removed only when the NEXT token is a compiler too -- `ccache clang++ ...`
#    loses the launcher, `/usr/lib64/ccache/clang++ ...` keeps its compiler.
#  - A source of bezel_core names its PCH (cmake/BezelPch.cmake). The PCH exists
#    only after a build, and a file that uses it shows no finding in its header;
#    the source includes that header itself, so the arguments are taken out.
#  - Defensively drop any entry whose `file` ends `.o` or whose command
#    contains `&&` — a stray archive-compound entry `ninja -t compdb` produced
#    in WS7's run. CMake's native export hasn't shown this, but the filter is
#    cheap insurance against a future generator that does.
#
# Usage:
#   check_tidy.sh <build-dir>                        full sweep: every TU in
#                                                      the sanitized database
#   check_tidy.sh <build-dir> --changed [<base-ref>]  only changed src/*.cpp
#                                                      (default base: HEAD)
#   check_tidy.sh <build-dir> <file.cpp> [<file2.cpp> ...]
#                                                      explicit file list
#                                                      (regex-on-path, per
#                                                      run-clang-tidy)
#   check_tidy.sh --self-test                        the filter's own rows
#                                                      (needs jq; no compiler)
#
# ADVISORY: prints findings and a count but always exits 0 unless
# clang-tidy/run-clang-tidy are simply absent from PATH (in which case it also
# exits 0 — the tier is "disabled", not "failed") — see .clang-tidy's header
# comment and ws7-static-analysis.md §2.5 for the promotion-to-blocking plan.
set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 2

CLANG_TIDY="$(command -v clang-tidy || true)"
RUN_CLANG_TIDY="$(command -v run-clang-tidy || true)"
JQ="$(command -v jq || true)"

# THE SANITIZING FILTER, IN ONE PLACE, so the script and its own self-test
# cannot drift apart.  The launcher rule is the `sub` with the LOOKAHEAD: the
# first token is removed only when the NEXT token is a compiler too.
TIDY_FILTER=$(cat <<'JQ'
[ .[]
  | select((.file // "") | endswith(".o") | not)
  | select((.command // ((.arguments // []) | join(" "))) | contains("&&") | not)
  | if .command then .command |= (
      sub("^\\S*ccache\\S*\\s+(?=([^ ]*/)?(clang\\+\\+|clang|g\\+\\+|gcc|c\\+\\+|cc)([-+][0-9.]+)?[[:space:]])"; "")
      | gsub(" -Xclang -include(-pch)? -Xclang \\S+"; "")
    ) else . end
]
JQ
)

# The self-test: the filter's own rows, with the two spellings of a ccache
# command side by side.  It needs jq and NOTHING else -- no compiler, no build
# tree, no clang-tidy -- so it is free to run anywhere.
if [ "${1:-}" = "--self-test" ]; then
  if [ -z "$JQ" ]; then
    echo "check-tidy: self-test needs jq, which is not on PATH — refusing to measure." >&2
    exit 2
  fi
  _st_db="$(mktemp -d)"/db.json
  cat > "$_st_db" <<'JSON'
[
 {"file": "launcher.cpp", "command": "ccache clang++ -DFOO=1 -I/x -c launcher.cpp -o launcher.o"},
 {"file": "compiler.cpp", "command": "/usr/lib64/ccache/clang++ -DFOO=1 -I/x -c compiler.cpp -o compiler.o"},
 {"file": "plain.cpp",    "command": "/usr/bin/g++ -DFOO=1 -I/x -c plain.cpp -o plain.o"},
 {"file": "nested.cpp",   "command": "ccache /usr/lib64/ccache/clang++ -DFOO=1 -c nested.cpp -o nested.o"},
 {"file": "drop.cpp",     "command": "/usr/bin/g++ -DFOO=1 -c drop.cpp -o drop.o && ar rcs libdrop.a drop.o"},
 {"file": "object.o",     "command": "/usr/bin/g++ -DFOO=1 -c object.o -o object.o"},
 {"file": "pch.cpp",      "command": "/usr/bin/g++ -DFOO=1 -Xclang -include -Xclang /pch.h -c pch.cpp -o pch.o"}
]
JSON
  _st_out="$(mktemp -d)"/out.json
  "$JQ" "$TIDY_FILTER" "$_st_db" > "$_st_out" || {
    echo "check-tidy: self-test could not run the filter." >&2
    exit 1
  }
  _st_cmds="$("$JQ" -r '.[].command' "$_st_out")"
  _st_before="$("$JQ" -r '.[].command' "$_st_db")"
  _st_rc=0
  _st_expect() {  # _st_expect <label> <expected first word> <file>
    local got
    got="$(printf '%s\n' "$_st_cmds" | grep -F -- "$3" | head -1 | cut -d' ' -f1)"
    if [ "$got" = "$2" ]; then
      echo "ok: $1 -> '$got'"
    else
      echo "FAIL: $1 -> '$got' (expected '$2')"
      _st_rc=1
    fi
  }
  echo "check-tidy self-test: the sanitizing filter"
  for _f in launcher.cpp compiler.cpp; do
    echo "  before: $(printf '%s\n' "$_st_before" | grep -F -- "$_f" | head -1)"
    echo "  after : $(printf '%s\n' "$_st_cmds" | grep -F -- "$_f" | head -1)"
  done
  # A LAUNCHER is removed, and the compiler that follows it is the first word.
  _st_expect "a launcher before a compiler is removed" "clang++" "launcher.cpp"
  # A COMPILER that lives in the ccache directory is NOT a launcher (#11331).
  _st_expect "a compiler in the ccache directory stays" "/usr/lib64/ccache/clang++" "compiler.cpp"
  _st_expect "a compiler that is not ccache's stays" "/usr/bin/g++" "plain.cpp"
  _st_expect "a launcher before such a compiler is removed" "/usr/lib64/ccache/clang++" "nested.cpp"
  # The other two caveats still hold.
  if printf '%s\n' "$_st_cmds" | grep -qF -- 'drop.cpp'; then
    echo "FAIL: an entry whose command contains '&&' was kept"
    _st_rc=1
  else
    echo "ok: an entry whose command contains '&&' is dropped"
  fi
  if printf '%s\n' "$_st_cmds" | grep -qF -- 'object.o'; then
    echo "FAIL: an entry whose file ends .o was kept"
    _st_rc=1
  else
    echo "ok: an entry whose file ends .o is dropped"
  fi
  if printf '%s\n' "$_st_cmds" | grep -qF -- '-Xclang -include'; then
    echo "FAIL: the PCH arguments were kept"
    _st_rc=1
  else
    echo "ok: the PCH arguments are removed"
  fi
  rm -rf "$(dirname "$_st_db")" "$(dirname "$_st_out")"
  if [ "$_st_rc" -eq 0 ]; then
    echo "check-tidy self-test: OK"
  else
    echo "check-tidy self-test: FAILED"
  fi
  exit "$_st_rc"
fi

if [ -z "$CLANG_TIDY" ] || [ -z "$RUN_CLANG_TIDY" ] || [ -z "$JQ" ]; then
  echo "check-tidy: clang-tidy, run-clang-tidy, or jq not found on PATH — skipping (advisory tier disabled)."
  exit 0
fi

BUILD_DIR="${1:-build}"
[ $# -ge 1 ] && shift

DB_SRC="$BUILD_DIR/compile_commands.json"
if [ ! -f "$DB_SRC" ]; then
  echo "check-tidy: $DB_SRC absent — reconfigure (CMAKE_EXPORT_COMPILE_COMMANDS is ON by default). Skipping."
  exit 0
fi

TIDY_DIR="$BUILD_DIR/tidy"
mkdir -p "$TIDY_DIR"
DB_OUT="$TIDY_DIR/compile_commands.json"

"$JQ" "$TIDY_FILTER" "$DB_SRC" > "$DB_OUT" || { echo "check-tidy: failed to sanitize compile database — skipping"; exit 0; }

n_out=$("$JQ" 'length' "$DB_OUT")
n_src=$("$JQ" 'length' "$DB_SRC")
echo "check-tidy: sanitized database has $n_out TU(s) (from $n_src raw entries)"
if [ "$n_out" -eq 0 ]; then
  echo "check-tidy: sanitized database is empty — nothing to check."
  exit 0
fi

mode="${1:-}"
filter_args=()
case "$mode" in
  --changed)
    base="${2:-HEAD}"
    # fix #3718: print the base's short SHA. Nit (#3725, review of #3718):
    # gate_full_cycle.sh's caller already passes a resolved SHA here (the
    # output of its own `git merge-base`), not a moving ref — so the OLD log
    # already echoed a SHA back, not a ref name. What it never showed was
    # WHICH ref (`main` vs `origin/main` vs `HEAD~1`) that SHA was resolved
    # from, so a long-stale SHA from local `main` was indistinguishable from
    # a fresh one from `origin/main`. This line's own value is shortening a
    # full 40-char SHA for the log, plus resolving a genuine REF into a SHA
    # when a human runs `check_tidy.sh build --changed <ref>` by hand.
    base_sha="$(git rev-parse --short "$base" 2>/dev/null || echo "$base")"
    mapfile -t changed < <(git diff --name-only "$base" -- 'src/*.cpp' 'src/**/*.cpp' 2>/dev/null)
    if [ "${#changed[@]}" -eq 0 ]; then
      echo "check-tidy: no changed src/*.cpp vs $base ($base_sha) — nothing to check."
      exit 0
    fi
    # One alternation regex of absolute paths, matched against run-clang-tidy's
    # positional-arg regex-on-path (files not present in the DB just miss).
    regex=""
    for f in "${changed[@]}"; do
      abs="$ROOT/$f"
      esc=$(printf '%s' "$abs" | sed -e 's/[.[\*^$/]/\\&/g')
      regex="${regex:+$regex|}$esc"
    done
    filter_args=("$regex")
    echo "check-tidy: changed-files mode vs $base ($base_sha) — ${#changed[@]} file(s)"
    ;;
  --full|"")
    # Scope per WS7 report: the compiler's own C++ under src/ — NOT the
    # ~1033-TU bezel_tests suite, which also lands in compile_commands.json
    # (one DB covers every target). Without this filter "full sweep" would mean
    # the whole test corpus too, blowing past WS7's measured ~4-5 min/62-TU
    # estimate by an order of magnitude.
    esc_root=$(printf '%s' "$ROOT/src/" | sed -e 's/[.[\*^$/]/\\&/g')
    filter_args=("$esc_root")
    ;;
  *)
    filter_args=("$@")
    ;;
esac

jobs="${BEZEL_TIDY_JOBS:-8}"
LOG="$TIDY_DIR/run.log"
echo "check-tidy: running run-clang-tidy (-j $jobs)..."
"$RUN_CLANG_TIDY" -p "$TIDY_DIR" -config-file "$ROOT/.clang-tidy" -quiet -j "$jobs" \
  "${filter_args[@]}" > "$LOG" 2>&1
rc=$?

findings=$(grep -cE '^[^ ].*:[0-9]+:[0-9]+: (warning|error):' "$LOG" || true)
echo "check-tidy: $findings finding(s) (ADVISORY — does not fail the build; WS7 measured ~70-80% FP on this codebase)"
if [ "$findings" -gt 0 ]; then
  grep -E '^[^ ].*:[0-9]+:[0-9]+: (warning|error):' "$LOG" | sed -E 's/^/  /' | head -50
  [ "$findings" -gt 50 ] && echo "  ... ($((findings - 50)) more; full log: $LOG)"
fi
if [ "$rc" -ne 0 ] && [ "$findings" -eq 0 ]; then
  echo "check-tidy: run-clang-tidy exited $rc with no parsed findings — possible tool/config failure, see $LOG"
  tail -20 "$LOG"
fi
exit 0   # advisory: never fails the caller (WS7 report §2.5 — burn down first, then flip to blocking)
