#!/usr/bin/env bash
#
# agent_check.sh — the ONE build+test command a producer/fix lane should use.
#
# Why this exists: a lane must build and run a TARGETED test subset — resource-
# capped, foreground, and WITHOUT the footguns that cost real time in practice:
#
#   * running the FULL suite (tests/run_parallel.sh / all of bezel_tests) — that
#     is the integration GATE's job; a lane running it spawns ~100 fork+link+exec
#     tasks and only wastes the shared budget.
#   * `--gtest_filter` — the test binary IGNORES it (see tests/test_main.cpp) and
#     silently runs the WHOLE suite.
#   * background build-waiters — `dev_heavy build` is already foreground/blocking;
#     a lane that "arms a waiter and yields" just stalls.
#   * a NEW test *.cpp not being picked up — CMake globs tests at CONFIGURE time,
#     so `cmake --build` alone can't see it. This wrapper reconfigures first.
#   * stray probe outputs (bezelc -o <name>) landing in the repo root.
#
# This wrapper encodes the correct protocol so a lane runs ONE command and cannot
# get it wrong. Resource-capping is delegated to scripts/dev_heavy.sh (the shared
# bezel-heavy.slice cgroup that bounds TOTAL cpu+mem across all concurrent lanes
# without serializing) — this script adds NO lock of its own.
#
# The suite is several per-area binaries (bezel_tests_<group>, see
# tests/CMakeLists.txt). You do NOT need to know which one holds your test: this
# wrapper enumerates the binaries (~30 ms each) to find every binary a filter
# matches and runs exactly those. `--area <group>` narrows the BUILD too, which
# is the point of the split — after a src/ change, relinking one area's binary
# instead of all of them is the difference between ~50 MB and ~600 MB of link
# output on an I/O-contended box.
#
# Usage:
#   scripts/agent_check.sh <filter> [filter2 ...]    build the suite + run ONLY
#                                                     BEZEL_TEST_FILTER=<filter>
#                                                     (substring match on gtest
#                                                     suite-or-name; NOT the file
#                                                     basename). One or more.
#   scripts/agent_check.sh --area <group> <filter>   same, but build+run ONLY
#                                                     that area's binary (groups:
#                                                     see build/tests/test_binaries.txt).
#   scripts/agent_check.sh --select [BASE]            auto-derive the subset from
#                                                     the lane's OWN diff vs BASE
#                                                     (default: merge-base HEAD
#                                                     against the branch's own
#                                                     @{upstream}, falling back
#                                                     to origin/main then
#                                                     HEAD~1 — fix #3725; NEVER
#                                                     the bare local `main`,
#                                                     which nothing fast-
#                                                     forwards) via select_tests.py
#                                                     --variant lane (#2100), and
#                                                     run it via BEZEL_TEST_LIST.
#                                                     Still a targeted lane check
#                                                     — NOT acceptance; the gate
#                                                     remains the authority.
#   scripts/agent_check.sh --lit [--area <group>] <filter>
#                                                     same, and ALSO run the lit
#                                                     diagnostic track (opt-in;
#                                                     once per commit, see below)
#   scripts/agent_check.sh --build-only               reconfigure + build bezel_tests
#   scripts/agent_check.sh --probe FILE.bzl [args..]  compile ONE .bzl with bezelc
#                                                     (output -> the scratch dir)
#   scripts/agent_check.sh --probe --asan FILE.bzl    compile+RUN one .bzl under
#                                                     ASan/LSan with a hang timeout
#                                                     (for memory/disposal fixes)
#   (default) the harness RESULTS cache (see scripts/results_cache.sh) serves
#                                                     recorded PASSES: a test whose
#                                                     binary, bezelc, runtime,
#                                                     clean source tree, toolchain
#                                                     and behaviour env are
#                                                     byte-identical to a run that
#                                                     PASSED is not re-run. Read the
#                                                     `RESULTS CACHE:` summary line.
#   scripts/agent_check.sh --results-cache ...         the same, stated explicitly
#   scripts/agent_check.sh --no-results-cache ...      execute every test (still
#                                                     records passes and poisons a
#                                                     contradicted record): the
#                                                     fail-without / pass-with arms,
#                                                     a flake check, a suspect.
#                                                     BEZEL_RESULTS_CACHE=0: the
#                                                     cache is not touched at all.
#   scripts/agent_check.sh --use-shared REF|auto ...  any of the above, but with NO
#                                                     build: run the binaries that
#                                                     scripts/shared_build.sh
#                                                     published for REF (read-only
#                                                     lanes). Refused when this
#                                                     tree's src/ tests/ differ
#                                                     from REF. Not with --lit.
#
# It NEVER runs the full suite. For whole-suite validation, that is the gate:
# scripts/gate.sh (coordinator only).
#
# Scratch dir (per #3547): logs and --probe outputs go to
# /var/tmp/bezel-scratch/agent-probe/<worktree-basename>, so concurrent lanes in
# distinct worktrees no longer share one directory and clobber each other's
# configure/test logs and --probe object/output files. Set BEZEL_AGENT_SCRATCH
# to override the scratch dir entirely (e.g. to opt back into one shared
# location). The effective scratch dir is printed once at startup.
#
# Exit code: non-zero if the build fails or ANY requested filter has a failure.

set -uo pipefail

# The AOT bincache store fsync is OFF for lane runs: the mode the gate has run
# in since #3690 (#3669; the harness verifies each entry's `.sz` on read in
# its place). MEASURED 2026-12-09 16:10 NZDT: with it on, every test-slot
# holder sat in D state in btrfs log commits (wait_log_commit) on the shared
# NVMe (2.1k writes/s, 23 ms write wait), 33 test runs queued 4-7 min behind 6
# slots. An explicit BEZEL_AOT_STORE_FSYNC in the caller's environment wins.
export BEZEL_AOT_STORE_FSYNC="${BEZEL_AOT_STORE_FSYNC:-0}"

# --- locate the repo/worktree root (so this works from any agent worktree) ----
ROOT="$(git rev-parse --show-toplevel 2>/dev/null)" || {
  echo "agent_check: not inside a git worktree" >&2; exit 2; }
# NB: do NOT `cd "$ROOT"` — every build/test path below is absolute, and staying
# in the caller's cwd keeps a RELATIVE `--probe FILE.bzl` resolving where the
# agent expects (its own cwd), not the repo root.
DH="$ROOT/scripts/dev_heavy.sh"
BUILD_DIR="${BUILD_DIR:-$ROOT/build}"
JOBS="${JOBS:-16}"
# #2293: the canonical configure settings (generator, build type, toolchain)
# live in ONE place, shared with the gate, the shared build and the ASan
# sweep — so a lane tree and the gate tree cannot be configured differently.
# Beside THIS script, not "$ROOT/scripts": a lane may run a newer agent_check
# from another worktree against a tree that predates the helper — the same
# reason shared_build.sh is resolved beside this script.
. "$(cd "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)/cmake_configure.sh"
# #2336/#10280: the ONE implementation of "the compiler on disk is the one
# THIS tree produces" — shared with scripts/gate.sh, so the lane path and the
# gate path cannot drift apart. Beside THIS script, for the same reason as
# cmake_configure.sh above.
. "$(cd "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)/fresh_bezelc.sh"
# per #3547: qualify by worktree basename so concurrent lanes (distinct
# worktrees under /mnt/fast/worktrees/) don't clobber each other's configure/test
# logs and --probe outputs in one shared directory. BEZEL_AGENT_SCRATCH
# overrides entirely (e.g. to opt back into the old shared location).
SCRATCH="${BEZEL_AGENT_SCRATCH:-/var/tmp/bezel-scratch/agent-probe/$(basename "$ROOT")}"
mkdir -p "$SCRATCH"
echo "agent_check: scratch dir: $SCRATCH" >&2

die() { echo "agent_check: $*" >&2; exit 2; }
[ -x "$DH" ] || die "scripts/dev_heavy.sh not found/executable at $DH"

# --- --use-shared <ref|auto>: run against a PUBLISHED build, with NO build ------
# For read-only lanes (reviewers, issue-verifiers): scripts/shared_build.sh
# publishes bezelc + the test binaries for a commit once, read-only, under
# /mnt/fast/shared-builds/<sha>/. This flag points BUILD_DIR there and turns
# every build step into a verify-only step. It REFUSES (exit 3) when this
# worktree's src/ tests/ CMakeLists.txt cmake differ from <ref> (tracked edits
# or untracked files): the shared binaries were built from <ref>'s sources, and
# running them here would test code that is not this tree's. `auto` = this
# worktree's HEAD, and accepts any published commit with the same tree key.
# Stripped from ANYWHERE in the args (like --no-lit), before --probe dispatches,
# so `--probe FILE --use-shared REF` uses the shared bezelc. Without the flag
# nothing below changes.
SHARED_MODE=0
SHARED_REF=""
_us_args=()
_next_us=0
for _a in "$@"; do
  if [ "$_next_us" = 1 ]; then
    case "$_a" in -*) die "--use-shared needs a ref before '$_a' (a commit or branch, or 'auto')" ;; esac
    SHARED_REF="$_a"; _next_us=0; continue
  fi
  case "$_a" in
    --use-shared) _next_us=1 ;;
    --use-shared=*) SHARED_REF="${_a#--use-shared=}"; [ -n "$SHARED_REF" ] || die "--use-shared= needs a ref" ;;
    *) _us_args+=("$_a") ;;
  esac
done
[ "$_next_us" = 0 ] || die "--use-shared needs a ref (a commit or branch, or 'auto')"
set -- "${_us_args[@]}"
# Beside THIS script, not "$ROOT/scripts": a lane may run a newer agent_check
# from another worktree against a tree that predates shared_build.sh.
SB="$(cd "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)/shared_build.sh"
if [ -n "$SHARED_REF" ]; then
  [ -x "$SB" ] || die "--use-shared: $SB not found/executable"
  _sb_out="$(cd "$ROOT" && "$SB" resolve --worktree "$ROOT" "$SHARED_REF")"; _sb_rc=$?
  if [ "$_sb_rc" -ne 0 ]; then
    echo "agent_check: --use-shared $SHARED_REF: no usable shared build (exit $_sb_rc; reason above). Nothing was run." >&2
    exit "$_sb_rc"
  fi
  _sb_get() { printf '%s\n' "$_sb_out" | sed -n "s/^$1=//p" | head -1; }
  SHARED_DIR="$(_sb_get dir)"
  # Held (shared) for the whole run: scripts/shared_build.sh prune never
  # removes a build a reader holds. Re-verify after taking it, since a prune
  # may have removed the dir between the lookup and the lock.
  exec {SHARED_LOCK_FD}>"$(_sb_get lock)" && flock -s "$SHARED_LOCK_FD" \
    || die "--use-shared: cannot take the reader lock $(_sb_get lock)"
  [ -r "$SHARED_DIR/MANIFEST" ] || die "--use-shared: $SHARED_DIR was pruned before it could be locked; re-run"
  BUILD_DIR="$(_sb_get build)"
  [ -d "$BUILD_DIR" ] || die "--use-shared: published build dir $BUILD_DIR is missing"
  SHARED_MODE=1
  echo "agent_check: --use-shared $SHARED_REF -> $SHARED_DIR (sha $(_sb_get sha | cut -c1-12), $(_sb_get match) match) — NO build; running the published binaries" >&2
fi
# Without --use-shared: if a published build matches this CLEAN tree, say so
# (stderr only — it is never used unless the flag asks for it).
offer_shared() {
  [ "$SHARED_MODE" = 0 ] && [ "${BEZEL_SHARED_BUILD_OFFER:-1}" = 1 ] && [ -x "$SB" ] || return 0
  (cd "$ROOT" && "$SB" offer --worktree "$ROOT") || true
}

# --- the per-area test binaries (CMake-generated manifest) --------------------
# tests/CMakeLists.txt emits build/tests/test_binaries.txt as
# "<group> <TAB> <path> <TAB> <#sources>" for every binary it built, largest
# first. Reading it (rather than hardcoding names) is why a new area can never
# be missed here. AREA, when set, restricts BOTH the build target and the run.
MANIFEST="$BUILD_DIR/tests/test_binaries.txt"
AREA=""
test_binaries() {  # -> one absolute path per line
  [ -r "$MANIFEST" ] || return 1
  if [ -n "$AREA" ]; then
    awk -F'\t' -v a="$AREA" '$1==a {print $2}' "$MANIFEST"
  else
    cut -f2 "$MANIFEST"
  fi
}
test_groups() { [ -r "$MANIFEST" ] && cut -f1 "$MANIFEST" | paste -sd' ' -; }

# --- reconfigure (picks up any newly-added test *.cpp) + build a target -------
# Reconfigure is quiet unless it fails; the build hard-stops on failure so a
# stale binary can never be mistaken for a passing run.
# Skip the reconfigure when nothing it exists for can have changed: CMake
# globs tests/ at CONFIGURE time (a NEW or REMOVED test *.cpp needs it), and
# CMakeLists.txt edits re-run cmake by themselves inside the build. So stamp the
# sorted test-source path list (names only) and reconfigure only when it
# differs, or on a tree never configured by this script (no cache, not
# RelWithDebInfo per #3013, or no manifest).
TESTLIST_STAMP="$BUILD_DIR/.agent_check_testlist.sha"
testlist_sha() { (cd "$ROOT" && find tests -name '*.cpp' | LC_ALL=C sort | sha1sum | cut -d' ' -f1); }
reconfigure_needed() {
  grep -qx 'CMAKE_BUILD_TYPE:STRING=RelWithDebInfo' "$BUILD_DIR/CMakeCache.txt" 2>/dev/null || return 0
  [ -r "$MANIFEST" ] || return 0
  [ "$(cat "$TESTLIST_STAMP" 2>/dev/null)" = "$(testlist_sha)" ] || return 0
  return 1
}
reconfigure() {
  reconfigure_needed || return 0
  local sha; sha="$(testlist_sha)"
  # #2293: the configure settings (generator, build type, toolchain) come
  # from scripts/cmake_configure.sh, the ONE place they are written down, so
  # this tree and the gate's tree are configured the same way. The build type
  # is REQUIRED (#3013): without it CMake leaves the build type empty, which
  # drops -DNDEBUG and leaves asserts live — 55 of 59 lane trees were in that
  # state, validating a different bezelc than the gate accepts.
  bezel_cmake_configure_args "$ROOT" "$BUILD_DIR"
  "$DH" build cmake "${BEZEL_CMAKE_CONFIGURE_ARGS[@]}" >"$SCRATCH/agent_configure.log" 2>&1 \
    || { echo "agent_check: CONFIGURE FAILED (see $SCRATCH/agent_configure.log):" >&2
         tail -20 "$SCRATCH/agent_configure.log" >&2; exit 1; }
  printf '%s\n' "$sha" > "$TESTLIST_STAMP"
}
# Stale-binary guard (origin: 0bd1fb11, "a failed/partial build can never leave
# an old binary behind"). It used to `rm -f` every binary before EVERY build,
# forcing a relink (~2 s sema, ~9 s codegen) even when nothing changed. Now the
# build system decides and we PROVE the result: after the build each binary
# must be at least as new as libbezel_core.a (all it links from); an older one
# (the dependency graph missed a relink) is removed and rebuilt once, and a
# still-stale or missing binary is a hard failure.
build_target() {  # $1 = cmake target ; $2 = binary to verify after the build
  local target="$1" bin="$2" core_a="$BUILD_DIR/libbezel_core.a"
  if [ "$SHARED_MODE" = 1 ]; then   # --use-shared: verify, never build
    [ -z "$bin" ] || [ -x "$bin" ] || die "--use-shared: published $bin is missing"
    echo "== agent_check: --use-shared: NOT building $target (published) =="
    return 0
  fi
  echo "== agent_check: build $target (dev_heavy, foreground) =="
  reconfigure
  "$DH" build cmake --build "$BUILD_DIR" -j"$JOBS" --target "$target" \
    || { echo "agent_check: BUILD FAILED ($target)" >&2; exit 1; }
  if [ -n "$bin" ] && [ -f "$core_a" ] && [ -e "$bin" ] && [ "$bin" -ot "$core_a" ]; then
    echo "agent_check: $bin is OLDER than libbezel_core.a - forcing a relink" >&2
    rm -f "$bin"
    "$DH" build cmake --build "$BUILD_DIR" -j"$JOBS" --target "$target" \
      || { echo "agent_check: BUILD FAILED ($target, forced relink)" >&2; exit 1; }
  fi
  [ -z "$bin" ] || [ -x "$bin" ] || { echo "agent_check: $bin not produced" >&2; exit 1; }
}

# #2336: the gtest phase may SHELL OUT to build/bezelc. The codegen area's
# compileAndCaptureIR-style helpers resolve it through /proc/self/exe (the test
# binary's own directory's parent) and run it as a subprocess — the pattern
# appears in a dozen tests/codegen files. The `--area` build deliberately does
# NOT rebuild bezelc (it relinks ONE area's test binary, not the 20 MB
# compiler), so the binary on disk could predate the sources the test is about:
# the test then measures a DIFFERENT compiler than the one its own binary was
# built from — a false negative, or a false green, for the wrong reason. The
# lit track does rebuild bezelc, but it runs AFTER the gtest phase, so it
# cannot help. The default (no --area) mode has the same hole: `bezel_tests`
# does not depend on the bezelc target.
#
# The guarantee is made by FORCING a relink, not by comparing timestamps: a
# stale binary whose mtime is NEWER than its inputs (one left behind by a
# sibling investigation, or a hand-made placeholder) survives any mtime check,
# while a MISSING output is always relinked. The relink is cheap (measured
# 0.43 s with mold on this box) and deterministic (the same sources give the
# same bytes, so the results cache's bezelc_sha256 key does not move).
ensure_fresh_bezelc() {  # $1 = the bezelc path (default $BUILD_DIR/bezelc)
  local bezelc="${1:-$BUILD_DIR/bezelc}"
  if [ "$SHARED_MODE" = 1 ]; then
    # --use-shared: the published build is READ-ONLY and was built from REF,
    # which this script refuses to run against when the tree differs from
    # REF — so its bezelc IS the one REF produces. Verify only; never touch.
    build_target bezelc "$bezelc"
    return 0
  fi
  echo "== agent_check: refreshing build/bezelc (a gtest may shell out to it — #2336) =="
  # #10280: the rm-and-relink lives in scripts/fresh_bezelc.sh, the ONE
  # implementation shared with scripts/gate.sh — the two paths must not drift.
  bezel_force_fresh "$bezelc" build_target bezelc "$bezelc"
}

# Build the test suite (all areas, or just --area's) with the same stale-binary
# guard the single-binary version had: EVERY binary we are about to run is
# removed first, so a failed/partial build can never leave an old one behind to
# be mistaken for a passing run. The manifest is re-read AFTER the build (a
# fresh tree has none before it) and every listed binary must exist.
build_tests() {
  local target=bezel_tests b n=0
  [ -n "$AREA" ] && target="bezel_tests_$AREA"
  if [ "$SHARED_MODE" = 1 ]; then   # --use-shared: verify the published binaries, never build
    # The lit track builds check-lit and writes lit's Output/ into the build
    # tree, which a published build keeps read-only.
    [ "${RUN_LIT:-0}" = 1 ] && [ "${NO_LIT:-0}" != 1 ] \
      && die "--lit cannot run with --use-shared (lit writes into the build tree, which a published build keeps read-only); run --lit in a lane build"
    [ -r "$MANIFEST" ] || die "--use-shared: published manifest $MANIFEST is missing"
    [ -z "$AREA" ] || [ -n "$(test_binaries)" ] || die "unknown --area '$AREA'; known areas: $(test_groups)"
    while IFS= read -r b; do
      [ -n "$b" ] || continue
      [ -x "$b" ] || die "--use-shared: published $b is missing"
      n=$(( n + 1 ))
    done < <(test_binaries)
    [ "$n" -gt 0 ] || die "--use-shared: the published manifest is empty ($MANIFEST)"
    echo "== agent_check: --use-shared: NOT building $target ($n published binar$([ "$n" -eq 1 ] && echo y || echo ies)) =="
    return 0
  fi
  offer_shared
  if [ -r "$MANIFEST" ]; then
    if [ -n "$AREA" ] && [ -z "$(test_binaries)" ]; then
      die "unknown --area '$AREA'; known areas: $(test_groups)"
    fi
  fi
  build_target "$target" ""
  # #2336: the area's tests may shell out to build/bezelc, so it must be the
  # binary THIS source tree produces before any test runs.
  ensure_fresh_bezelc
  [ -r "$MANIFEST" ] || die "build succeeded but the test-binary manifest is missing ($MANIFEST)"
  if [ -n "$AREA" ] && [ -z "$(test_binaries)" ]; then
    die "unknown --area '$AREA'; known areas: $(test_groups)"
  fi
  local core_a="$BUILD_DIR/libbezel_core.a" restale=()
  while IFS= read -r b; do
    [ -n "$b" ] || continue
    [ -x "$b" ] || die "build reported success but $b is missing"
    { [ -f "$core_a" ] && [ "$b" -ot "$core_a" ]; } && restale+=("$b")
    n=$(( n + 1 ))
  done < <(test_binaries)
  if [ "${#restale[@]}" -gt 0 ]; then
    echo "agent_check: ${#restale[@]} test binary(ies) OLDER than libbezel_core.a - forcing a relink" >&2
    rm -f "${restale[@]}"
    build_target "$target" ""
    for b in "${restale[@]}"; do
      { [ -x "$b" ] && ! [ "$b" -ot "$core_a" ]; } || die "$b still stale/missing after a forced relink"
    done
  fi
  [ "$n" -gt 0 ] || die "the test-binary manifest is empty ($MANIFEST)"
  warn_stale_other_areas
}

# #2426 (build-tooling, not a compiler bug): --area restricts the BUILD to one
# area's binary on purpose (that's the whole point — relink ~50 MB instead of
# ~600 MB after a src/ change). Every OTHER area's binary is therefore left
# EXACTLY as it was before this run, including possibly still linked against
# an OLDER libbezel_core.a. That is harmless as long as nothing ever executes
# those binaries directly without coming back through this script (or a full
# rebuild) first: agent_check.sh's own default (no --area) mode and
# scripts/gate.sh both unconditionally rebuild the FULL `bezel_tests` target
# before running anything, so neither path is exposed to it. But a stale
# OTHER-area binary invoked directly — e.g. `BEZEL_TEST_FILTER=...
# build/tests/bezel_tests_ownership` by hand while chasing a specific
# failure, a very natural thing to do mid-investigation — silently reports
# results computed against pre-edit object code. This is a real, mechanically
# confirmed hazard (not a CMake dependency-graph bug: a full `--target
# bezel_tests` rebuild was verified, repeatedly, to correctly detect and
# relink every stale area binary here) and a plausible contributor to at
# least one of the three false failures #2426 catalogs — dispatched_getter_
# borrow_pin_2174 (tests/ownership) went red the same day a codegen-area fix
# touched LlvmBackend_impl.hpp and was very likely tested with `--area
# codegen`/`--area module`, never rebuilding ownership.
#
# So: after any --area build, compare every OTHER area binary's mtime against
# the just-(possibly-)rebuilt libbezel_core.a and warn, loudly and by name,
# about any that are older. Purely additive (stderr only) — no behaviour or
# timing change to the build itself.
warn_stale_other_areas() {
  [ -n "$AREA" ] || return 0
  [ -r "$MANIFEST" ] || return 0
  local core_a="$BUILD_DIR/libbezel_core.a"
  [ -f "$core_a" ] || return 0
  local grp path rest stale=()
  while IFS=$'\t' read -r grp path rest; do
    [ -n "$grp" ] || continue
    [ "$grp" = "$AREA" ] && continue
    [ -x "$path" ] || continue
    [ "$path" -ot "$core_a" ] && stale+=("$grp: $path")
  done < "$MANIFEST"
  if [ "${#stale[@]}" -gt 0 ]; then
    echo "agent_check: WARNING (#2426) — --area $AREA left ${#stale[@]} other area binar$([ "${#stale[@]}" -eq 1 ] && echo y || echo ies) OLDER than the just-built libbezel_core.a:" >&2
    printf '  %s\n' "${stale[@]}" >&2
    echo "  They still hold PRE-EDIT object code. Do not run them directly — re-run agent_check.sh without --area, or rebuild that target explicitly, first." >&2
  fi
}

# Which binaries hold at least one test matching $1? BEZEL_TEST_ENUMERATE lists
# what a process WOULD run without running it (~30 ms), so this is free — and it
# means a lane never has to know which area its test lives in.
#
# A binary whose ENUMERATION FAILS (a missing shared library, a crash, a
# non-zero exit) is NOT a binary that holds zero matching tests: it is a binary
# whose tests were never counted. Dropping it silently is a FALSE GREEN: the
# filter looks green because the OTHER binary matched, while the rows of the
# binary that could not be enumerated were never run and never counted. So a
# failed enumeration is reported and makes the whole run a FAILURE (the
# function's exit status says so; the caller reads it).
binaries_matching() {  # $1 = filter -> "<path> <count>" per matching binary
  local filter="$1" b n out rc bad=0
  while IFS= read -r b; do
    [ -n "$b" ] || continue
    # The enumeration's exit status is read DIRECTLY (not through a pipe: a
    # pipe hands back the LAST command's status, so `| grep -c .` reported
    # grep's 0 and the enumeration's failure vanished). Its stderr is NOT
    # swallowed: it says WHY the binary could not be enumerated.
    out="$(BEZEL_TEST_ENUMERATE=1 BEZEL_TEST_FILTER="$filter" "$b")"; rc=$?
    if [ "$rc" -ne 0 ]; then
      echo "agent_check: ENUMERATION FAILED for $(basename "$b") (exit $rc) — the filter '$filter' could not be resolved in that binary; a binary that cannot be enumerated is NOT a binary that holds 0 matching tests." >&2
      bad=1
      continue
    fi
    n="$(printf '%s\n' "$out" | grep -c . || true)"
    [ "${n:-0}" -gt 0 ] && echo "$b ${n}"
  done < <(test_binaries)
  return "$bad"
}

# --- the OUTER test binary's OWN summary line (#11134) -----------------------
# The harness prints ONE summary line per run: "N passed, M failed[, K
# filtered][, S selected][ (shard i/n)], T total" (tests/test_main.cpp:561).
# A test may run the test binary again as a CHILD, and the child's own summary
# lands in the SAME log: tests/support/scratch_dir_reap_test.cpp:54 execl's
# /proc/self/exe WITHOUT redirecting stdout, and it starts TWO such children
# (runReaper() and only_a_dead_process_loses_its_old_work_dirs). It is the
# only test in the repo that does -- every other self-exec goes through
# aot::spawnCaptured (tests/support/aot_support.cpp:315), which redirects the
# child's stdout to a file.
#
# The outer binary prints its summary LAST -- after every test, and after
# every child it waited for -- so the outer binary's summary is the LAST
# summary line of its log. Counting EVERY summary line is what #11134
# reports: the support area printed "276 passed, 0 failed, 274 total", i.e.
# MORE rows passed than the binary has tests, because the child's summary was
# counted as well. The extra rows also HIDE a cut-short run: the CUT SHORT
# guard compares the count with the number of tests the enumeration said would
# run, so two nested summaries can mask two rows that never ran.
#
# ONE rule, ONE place (run_counts): every count is read from the outer
# binary's own summary line, and a run whose summary is MISSING, or whose
# counts do not add up, is a FAILURE -- never a green.
#
# $1 = a run's log -> the outer binary's summary line, or "" if it has none.
outer_summary() {
  grep -a -E '^[0-9]+ passed, [0-9]+ failed' "$1" | tail -1
}

# $1 = a summary line -> "<passed> <failed> <filtered> <total>". The counts are
# read by their FIELD NAME ("failed", "filtered", "total"), not by position,
# because the line carries optional fields ("filtered", "selected", the shard
# marker) between them. The harness prints "N passed, M failed, K filtered,"
# -- the commas are part of the WORD, so they are stripped before the word is
# compared.
summary_counts() {
  printf '%s\n' "$1" | awk '{
      p = $1 + 0; f = 0; filt = 0; tot = 0
      for (j = 1; j <= NF; j++) {
        w = $j; sub(/,+$/, "", w)
        v = (j > 1 ? $(j - 1) : 0); gsub(/,/, "", v)
        if (w == "failed") f = v + 0
        else if (w == "filtered") filt = v + 0
        else if (w == "total") tot = v + 0
      }
      printf "%d %d %d %d\n", p, f, filt, tot }'
}

# $@ = the run logs of ONE binary (one log for an unsharded run, one per shard
# for a sharded run). Sets COUNTS to "<passed> <failed> <filtered> <total>"
# and TRUSTED to 1/0. Returns 1, and says why on stderr, when a run's summary
# is MISSING or the counts do not add up: the rows that ran plus the rows that
# were filtered can never exceed the number of tests the binary has.
COUNTS=""     # "<passed> <failed> <filtered> <total>" of the last counted run
TRUSTED=1     # 1 when the last counted run can be trusted
run_counts() {
  local log line p f filt tot P=0 F=0 T=0 bad=0
  for log in "$@"; do
    line="$(outer_summary "$log")"
    if [ -z "$line" ]; then
      echo "agent_check: $(basename "$log") printed NO summary line — the run died before its summary (crash/abort); not trustworthy." >&2
      bad=1
      continue
    fi
    read -r p f filt tot <<< "$(summary_counts "$line")"
    if [ -z "$tot" ] || [ "$tot" -le 0 ] || [ $(( p + f + filt )) -gt "$tot" ]; then
      echo "agent_check: $(basename "$log") summary '$line' does not add up ($p passed + $f failed + $filt filtered > $tot total) — not trustworthy." >&2
      bad=1
      continue
    fi
    P=$(( P + p ))
    F=$(( F + f ))
    if [ "$T" -eq 0 ]; then
      T=$tot
    elif [ "$tot" -ne "$T" ]; then
      echo "agent_check: $(basename "$log") summary '$line' disagrees with the other runs of the same binary ($tot vs $T total) — not trustworthy." >&2
      bad=1
    fi
  done
  COUNTS="$P $F $(( T - P - F )) $T"
  TRUSTED=1
  if [ "$bad" -ne 0 ]; then
    TRUSTED=0
    return 1
  fi
  return 0
}

# Run one binary's matching tests as $3 disjoint shards (the harness's own
# BEZEL_SHARD_COUNT/INDEX, as tests/run_parallel.sh uses), then print ONE merged
# result: every shard's per-test output, then a single summary in the harness's
# exact format with passed/failed summed, and the NATIVE SANITIZER / NATIVE
# SANITIZER INFRA / CHECKED TOOLCHAIN / INFRA lines printed once with their
# counts summed. Returns 124 if any shard timed out, else 1 if any failed.
run_sharded() {  # $1 filter $2 bin $3 shards $4 merged-log
  local f="$1" bin="$2" n="$3" out="$4" i r rc=0 pids=() sl=()
  for (( i=0; i<n; i++ )); do
    sl[i]="$SCRATCH/shard_${i}.$(basename "$bin").log"
    mkdir -p "$SCRATCH/shard_tmp/$i"
    ( "$DH" suite timeout "$BEZEL_GTEST_TIMEOUT" env TMPDIR="$SCRATCH/shard_tmp/$i" "${RC_ENV[@]}" \
        BEZEL_TEST_FILTER="$f" BEZEL_SHARD_COUNT="$n" BEZEL_SHARD_INDEX="$i" "$bin" \
        > "${sl[i]}" 2>&1 ) &
    pids+=($!)
  done
  for i in "${!pids[@]}"; do
    wait "${pids[i]}"; r=$?
    if [ "$r" -eq 124 ]; then rc=124; elif [ "$r" -ne 0 ] && [ "$rc" -ne 124 ]; then rc=1; fi
  done
  # The counts of this binary come from the OUTER binary's OWN summary line in
  # each shard's log -- NEVER from every summary line the log carries (#11134:
  # a test may run the binary again as a CHILD, and the child's summary lands
  # in the same log). run_counts says so loudly when a shard's summary is
  # missing, or when the counts do not add up.
  #
  # A TIMEOUT (124) is NOT overwritten by that failure: a shard that timed out
  # has no summary, so run_counts fails, and `|| rc=1` replaced the 124 with a
  # 1 -- the run stayed red, but it was reported as a crash/abort and the
  # "timed out after Ns (exit 124)" line was LOST (#5450). The timeout is the
  # more precise verdict, so it survives; only a NON-timeout failure turns it
  # into a plain 1.
  run_counts "${sl[@]}" || { [ "$rc" -eq 124 ] || rc=1; }
  {
    cat "${sl[@]}" | grep -a -vE '^[0-9]+ passed, [0-9]+ failed|^(NATIVE SANITIZER( INFRA)?|CHECKED TOOLCHAIN|INFRA|SELF-CONTAINED LINK|RESULTS CACHE): [0-9]+ '
    # The merged summary, in the harness's own format: the OUTER binary's
    # counts, and the filtered count derived from them (the merged run is ONE
    # run of the binary, so passed+failed+filtered == total). No summary at
    # all when the counts are not trustworthy -- a summary nobody can trust
    # must not read like one.
    if [ "$TRUSTED" -eq 1 ]; then
      read -r m_p m_f m_k m_t <<< "$COUNTS"
      printf '\n%s passed, %s failed' "$m_p" "$m_f"
      [ "$m_k" -gt 0 ] && printf ', %s filtered' "$m_k"
      printf ', %s total\n' "$m_t"
    fi
    cat "${sl[@]}" | awk '
      /^(NATIVE SANITIZER( INFRA)?|CHECKED TOOLCHAIN|INFRA): [0-9]+ / {
        k = $0; sub(/: .*/, "", k)
        if (!(k in line)) { line[k] = $0; order[++no] = k }
        v = $0; sub(/^[^:]*: /, "", v); sub(/ .*/, "", v); cnt[k] += v }
      # #6706: this line carries THREE counts; sum each one positionally.
      /^SELF-CONTAINED LINK: [0-9]+ / { scl = $0; nsc = 0
        for (j = 1; j <= NF; j++) if ($j ~ /^[0-9]+$/) sc[++nsc] += $j }
      # The results cache: six counts in fixed positions, then the first
      # shard tail "(key ..., mode ...)" / "(off: ...)" tail.
      /^RESULTS CACHE: [0-9]+ reused/ { for (j = 1; j <= 6; j++) rcn[j] += $(2 * j + 1)
        if (rct == "") { rct = $0; sub(/^[^(]*/, "", rct) } }
      END {
        for (q = 1; q <= no; q++) { k = order[q]; l = line[k]
          sub(/: [0-9]+ /, ": " cnt[k] " ", l); print l }
        if (scl != "") { n = split(scl, w, " "); m = 0; o = ""
          for (j = 1; j <= n; j++) { if (w[j] ~ /^[0-9]+$/) w[j] = sc[++m]
            o = o (j > 1 ? " " : "") w[j] }
          print o }
        if (rct != "")
          printf "RESULTS CACHE: %d reused, %d executed, %d stored, %d poisoned, %d unstored, %d poisoned-reruns %s\n",
            rcn[1], rcn[2], rcn[3], rcn[4], rcn[5], rcn[6], rct }'
  } | tee "$out"
  return "$rc"
}

# --- the harness RESULTS cache (tests/support/results_cache.hpp) ------------
# A test binary consults the cache only when it is handed a key file
# (BEZEL_RESULTS_CACHE_KEYS), and only this script writes one, through
# scripts/results_cache.sh, which emits a key only for a binary built from a
# CLEAN committed tree (so WIP and a reviewer's fail-without arm are never
# cached). Each binary run is keyed afresh and gets a private STAGE: the
# harness writes new passes there, and rc_commit promotes them only if, AFTER
# the run, the tree is still clean, every artefact still hashes to the key and
# no tracked path changed during the run; otherwise they are dropped. Any FAIL
# poisons its test for the key. Only PASSES are served; a FAIL, crash, timeout, [ INFRA ] or
# sanitizer skip always re-runs; BEZEL_AOT_FORCE_SANITIZE turns it off. The gate
# never runs through here, and every gate script plus tests/run_parallel.sh
# export BEZEL_RESULTS_CACHE=0 regardless.
#   default            RC_DEFAULT below (on = serve + record)
#   --results-cache    serve + record
#   --no-results-cache execute everything; still record passes, and poison a
#                      record a FAIL contradicts (the flake guard)
#   BEZEL_RESULTS_CACHE=0  do not touch the cache at all (wins over the flags)
# On by default since the r42-infra-rcache rollout (owner-approved 2026-11-12;
# measured: whole ownership area 1760 s cold -> 15 s on an unchanged build).
RC_DEFAULT=on
RC_SH="$ROOT/scripts/results_cache.sh"
RC_STATE=off; RC_WHY=""; RC_KEYS=""; RC_ENV=(); RC_STAGE=""
RC_REUSED=0; RC_EXECUTED=0; RC_KEYSEEN=""; RC_DROPPED=0
rc_init() {
  case "${BEZEL_RESULTS_CACHE-}" in
    0|off|no|false) RC_STATE=off; RC_WHY="BEZEL_RESULTS_CACHE=${BEZEL_RESULTS_CACHE}"; return ;;
  esac
  if [ "$RC_FLAG" = verify ]; then RC_STATE=verify
  elif [ "$RC_FLAG" = on ]; then RC_STATE=rw
  else
    case "${BEZEL_RESULTS_CACHE-}" in
      verify) RC_STATE=verify ;;
      1|on|rw|yes|true) RC_STATE=rw ;;
      "") if [ "$RC_DEFAULT" = on ]; then RC_STATE=rw; else RC_STATE=off; RC_WHY="opt-in: pass --results-cache"; return; fi ;;
      *) RC_STATE=off; RC_WHY="unrecognised BEZEL_RESULTS_CACHE='${BEZEL_RESULTS_CACHE}'"; return ;;
    esac
  fi
  [ -x "$RC_SH" ] || { RC_STATE=off; RC_WHY="$RC_SH missing"; return; }
  RC_KEYS="$SCRATCH/results_cache.$$.keys"
  : > "$RC_KEYS" || { RC_STATE=off; RC_WHY="cannot write $RC_KEYS"; return; }
  trap 'rm -f "$RC_KEYS"; case "$RC_STAGE" in */stage/run.*) rm -rf -- "$RC_STAGE" ;; esac' EXIT
  # Tidy the cache at most once every 6 hours (key dirs untouched for 5 days).
  local d="${BEZEL_RESULTS_CACHE_DIR:-/mnt/fast/test-results-cache}"
  if [ -d "$d" ] && [ -z "$(find "$d/.last_prune" -mmin -360 2>/dev/null)" ]; then
    touch "$d/.last_prune" 2>/dev/null && "$RC_SH" prune >/dev/null 2>&1
  fi
}
# The env a test run gets for binary $1 (empty when the cache is off for it).
# The stage is made BEFORE the key, so a change racing the key computation is
# still newer than the stage's start.
rc_env_for() {
  RC_ENV=(); RC_STAGE=""
  [ "$RC_STATE" != off ] || return 0
  if ! RC_STAGE="$("$RC_SH" stage)"; then
    RC_STAGE=""; echo "results_cache: off for $(basename "$1"): cannot create a stage" >&2; return 0
  fi
  "$RC_SH" keys "$RC_KEYS" "$1" || true
  RC_ENV=(BEZEL_RESULTS_CACHE_KEYS="$RC_KEYS" BEZEL_RESULTS_CACHE="$RC_STATE" BEZEL_RESULTS_CACHE_STAGE="$RC_STAGE")
}
# After binary $1's run: promote its staged passes, or drop them all when the
# tree or an artefact changed during the run (results_cache.sh commit).
rc_commit() {
  [ -n "$RC_STAGE" ] || return 0
  local r; r="$("$RC_SH" commit "$RC_STAGE" "$RC_KEYS" "$1")"
  case "$r" in "dropped "*) RC_DROPPED=$(( RC_DROPPED + $(printf '%s' "$r" | awk '{print $2}') )) ;; esac
  RC_STAGE=""
}
# Fold one binary's merged `RESULTS CACHE:` line (from log $1) into the totals.
rc_tally() {
  local l; l="$(grep -a -E '^RESULTS CACHE: [0-9]+ reused' "$1" | tail -1)"
  [ -n "$l" ] || return 0
  RC_REUSED=$(( RC_REUSED + $(printf '%s' "$l" | awk '{print $3}') ))
  RC_EXECUTED=$(( RC_EXECUTED + $(printf '%s' "$l" | awk '{print $5}') ))
  local k; k="$(printf '%s' "$l" | sed -n 's/.*(key \([0-9a-f]*\),.*/\1/p')"
  [ -n "$k" ] && case " $RC_KEYSEEN " in *" $k "*) ;; *) RC_KEYSEEN="${RC_KEYSEEN:+$RC_KEYSEEN }$k" ;; esac
}
rc_report() {
  if [ "$RC_STATE" = off ]; then
    echo "RESULTS CACHE: off ($RC_WHY) — every test executed"
  else
    echo "RESULTS CACHE: $RC_REUSED reused, $RC_EXECUTED executed (mode $RC_STATE; key ${RC_KEYSEEN:-none: see the 'results_cache: off for' lines above})$( [ "$RC_DROPPED" -eq 0 ] || echo "; $RC_DROPPED new pass(es) DROPPED, not stored: the tree or an artefact changed during the run")"
  fi
}

# --- probe mode: compile (and optionally run under ASan) ONE .bzl -------------
if [ "${1:-}" = "--probe" ]; then
  shift
  asan=0; [ "${1:-}" = "--asan" ] && { asan=1; shift; }
  file="${1:-}"; shift || true
  [ -n "$file" ] && [ -f "$file" ] || die "--probe needs a .bzl file: agent_check.sh --probe [--asan] FILE.bzl"
  base="$(basename "${file%.bzl}")"
  BEZELC="$BUILD_DIR/bezelc"
  offer_shared
  # #2336: a probe compiles with bezelc, so it must not measure a STALE
  # compiler either — same guarantee as the gtest phase.
  ensure_fresh_bezelc "$BEZELC"
  if [ "$asan" = 1 ]; then
    out="$SCRATCH/${base}.asan.out"
    echo "== agent_check: probe --asan $file (output -> $out) =="
    "$DH" probe "$BEZELC" --sanitize=address -o "$out" "$file" "$@" \
      || { echo "agent_check: probe compile FAILED (see stderr above)" >&2; exit 1; }
    echo "== agent_check: running under ASan/LSan (20s hang timeout) =="
    "$DH" probe timeout 20 "$out"; rc=$?
    echo "agent_check: probe run exit=$rc  (124=timeout/hang, ASan reports above)"
    exit "$rc"
  else
    out="$SCRATCH/${base}.o"
    echo "== agent_check: probe compile $file -> $out =="
    "$DH" probe "$BEZELC" -c -o "$out" "$file" "$@"; exit $?
  fi
fi

# --- --no-lit: strip it from ANYWHERE in the remaining args, before any mode
# is dispatched (issue #3923). --no-lit skips the lit diagnostic track (see
# the default-run section below). Since R30 the lit track is OPT-IN: `--lit`
# runs it, the default is to SKIP it, and `--no-lit` is still accepted (an
# explicit skip, which also wins over `--lit`) so older briefs keep working.
# `--lit` is stripped by the same loop, for the same reason. This used to be stripped
# only INSIDE the default filter-run path's own arg loop, so `--no-lit` typed
# BEFORE `--area` (a natural thing to type - a real lane hit exactly this:
# `agent_check.sh --no-lit --area codegen f1 f2 f3`) never reached that loop:
# `--area` was $2, not $1, so the dedicated --area block below (which only
# ever looks at $1) never matched, and both `--area` and its group-name
# argument fell through, UNRECOGNIZED, into the plain filter loop alongside
# the real filters - silently exploding a 3-filter run into "everything
# whose suite name contains 'codegen'". Stripping --no-lit here, before
# --area/--build-only/--select are dispatched, means the two flags now
# compose in EITHER order.
NO_LIT=0
RUN_LIT=0
# --jobs N / AGENT_CHECK_JOBS: shards per test binary for a filtered run
# (default min(4, nproc/4); 1 = the exact old serial behaviour). Stripped here
# for the same compose-in-any-order reason as --no-lit.
_ncpu="$(nproc 2>/dev/null || echo 4)"
SHARDS="${AGENT_CHECK_JOBS:-$(( _ncpu / 4 < 4 ? _ncpu / 4 : 4 ))}"
[ "$SHARDS" != 0 ] || SHARDS=1   # nproc < 4
# --results-cache / --no-results-cache: see rc_init below. Stripped here for the
# same compose-in-any-order reason.
RC_FLAG=""
_ac_args=()
_next_jobs=0
for _a in "$@"; do
  if [ "$_next_jobs" = 1 ]; then SHARDS="$_a"; _next_jobs=0; continue; fi
  case "$_a" in
    --results-cache) RC_FLAG=on ;;
    --no-results-cache) RC_FLAG=verify ;;
    --no-lit) NO_LIT=1 ;;
    --lit) RUN_LIT=1 ;;
    --jobs) _next_jobs=1 ;;
    --jobs=*) SHARDS="${_a#--jobs=}" ;;
    *) _ac_args+=("$_a") ;;
  esac
done
[ "$_next_jobs" = 0 ] || die "--jobs needs a number"
case "$SHARDS" in ''|*[!0-9]*|0) die "--jobs/AGENT_CHECK_JOBS must be a positive integer (got '$SHARDS')" ;; esac
set -- "${_ac_args[@]}"

# --- --area <group>: restrict the BUILD and the RUN to one test binary --------
# Parsed before the modes below so it composes with all of them.
if [ "${1:-}" = "--area" ]; then
  shift
  AREA="${1:-}"; shift || true
  [ -n "$AREA" ] || die "--area needs a group name (see build/tests/test_binaries.txt)"
fi

# --- build-only ---------------------------------------------------------------
if [ "${1:-}" = "--build-only" ]; then
  build_tests
  echo "== agent_check: build OK ($(test_binaries | wc -l) test binaries) =="
  exit 0
fi

# --- select mode: auto-derive the lane's subset from its own diff (#2100) -----
# The 'lane' selector variant (issue-number + fine-§ + diagnostic-string; no
# directory fallback) is deliberately tight — median ~2.5% of the suite — so
# this stays a targeted lane check, not a gate. Runs sharded (8) via
# run_parallel, whose subset accounting (BEZEL_TEST_LIST -> selected==ran)
# keeps the drop-detection contract. An EMPTY selection is a hard error: pass
# explicit filters instead of trusting a selector that mapped nothing.
if [ "${1:-}" = "--select" ]; then
  shift
  base="${1:-}"
  if [ -z "$base" ]; then
    # fix #3725 (sibling of #3718 in gate_full_cycle.sh:~895-922): the base is
    # THIS BRANCH'S UPSTREAM, never the bare local `main`. Nothing in the run
    # workflow ever fast-forwards local `main` — an integration/lane branch
    # tracks `origin/main`, and gate_and_push.sh lands through that same
    # upstream — so `git merge-base HEAD main` silently widened every
    # `--select` run to everything landed since local `main` was last checked
    # out. Measured in this worktree: 10628 tests selected against the stale
    # local `main` vs 6022 against `origin/main` for the same HEAD (the
    # sibling issue measured 9424 vs 3225 at 61b146c) — a lane-only check
    # running ~1.8x the intended subset, and select_tests.py's OWN default
    # (scripts/select_tests.py:~377) already resolves against `origin/main`,
    # so this made the two scripts disagree with each other. Duplicated
    # verbatim from gate_full_cycle.sh's tidy-base resolution rather than
    # extracted to a shared helper: that file is owned by a different lane in
    # this batch and factoring the snippet out would require editing it too.
    _up="$(git -C "$ROOT" rev-parse --abbrev-ref --symbolic-full-name '@{upstream}' 2>/dev/null || true)"
    if [ -z "$_up" ] || ! git -C "$ROOT" rev-parse --verify --quiet "${_up}^{commit}" >/dev/null 2>&1; then
      _up="origin/main"
    fi
    base="$(git -C "$ROOT" merge-base HEAD "$_up" 2>/dev/null || true)"
    if [ -z "$base" ]; then base="HEAD~1"; fi
  fi
  [ -n "$base" ] || die "--select: cannot determine a base (pass one: agent_check.sh --select <ref>)"
  build_tests
  list="$SCRATCH/select_$$.list"
  python3 "$ROOT/scripts/select_tests.py" --repo "$ROOT" --base "$base" \
    --variant lane -o "$list" || die "--select: selector failed"
  n="$(grep -c . "$list" 2>/dev/null || true)"
  [ "${n:-0}" -gt 0 ] || die "--select: selection is EMPTY for base $base — the diff mapped to no tests; pass explicit filters instead"
  echo "== agent_check: --select: $n diff-selected tests (base $base; dev_heavy suite, 8 shards) =="
  log="$SCRATCH/test_select.log"
  "$DH" suite env BEZEL_TEST_LIST="$list" "$ROOT/tests/run_parallel.sh" 8 $(test_binaries | paste -sd' ' -) 2>&1 | tee "$log"
  rc=${PIPESTATUS[0]}
  grep -E 'WARNING: only' "$log" || true
  if [ "$rc" -ne 0 ]; then
    echo "agent_check: --select had failures (exit $rc)"; exit 1
  fi
  echo "== agent_check: --select green ($n selected) =="
  exit 0
fi

# Per-invocation timeout for gtest binary runs (#5450). A full-area codegen
# binary (~17,800 tests) can run 70+ minutes wall when genuinely wedged (the
# process stays alive holding a lane slot indefinitely). Four lanes were killed
# by a 600s external timeout and all reported tests passing — confirming that a
# timeout must be set ABOVE the 10-minute mark to avoid false-killing a
# contended-but-valid run. 3600s (1 hour) is comfortably above that while still
# catching a genuine hang.
# Exposed as an env var so lanes can override it (e.g. BEZEL_GTEST_TIMEOUT=600
# for a quick probe). The probe path (--probe) has its own separate 20s limit.
: "${BEZEL_GTEST_TIMEOUT:=3600}"

# --- targeted test run (the default) ------------------------------------------
# --no-lit and --area were already consumed above (composing in either
# order); anything left here must be either a real gtest filter or a mistake.

# Footgun guards BEFORE we build, so mistakes fail fast.
[ "$#" -ge 1 ] || die "no test filter given.
  Run a TARGETED subset:  scripts/agent_check.sh <filter> [filter2 ...]
  (whole-suite validation is the GATE's job: scripts/gate.sh — do NOT run it in a lane)"
for f in "$@"; do
  case "$f" in
    --gtest_filter*|--gtest*) die "the test binary IGNORES $f — pass a BARE substring, e.g. 'scripts/agent_check.sh my_area_1234'" ;;
    "") die "empty filter would run the WHOLE suite — give a real substring (the gate runs the full suite)" ;;
    run_parallel*|--full|--all) die "'$f' is a full-suite run — that is the gate's job, not a lane's" ;;
    # issue #3923, widened by #3934: a gtest suite-or-name substring can
    # NEVER begin with `-` at all, one dash or two — `-`/`--` are not valid
    # C++ identifier characters, and every suite/test name is a C++
    # identifier with an area prefix (e.g. `codegen_...`). So ANY argument
    # that still starts with `-` at this point is ALMOST CERTAINLY a
    # mistyped/misplaced flag, not a real filter (`-area codegen` and
    # `-no-lit` are exactly as much a typo as `--area`/`--no-lit` with a
    # dropped dash — same failure mode, one dash short). Refuse it loudly
    # instead of silently running it as a filter substring (which
    # previously could explode scope to nearly a whole area with no
    # indication anything was wrong — see the issue's measured repro).
    -*) die "'$f' looks like a mistyped or misplaced flag, not a filter — refusing to treat it as one (a gtest suite-or-name substring can never start with '-'). Recognized flags: --area <group>, --lit, --no-lit, --probe, --build-only, --select, --use-shared <ref|auto> (see the usage comment at the top of this script). If you meant --area, it must be followed by its group name." ;;
  esac
done

build_tests
rc_init

rc_all=0
for f in "$@"; do
  echo "== agent_check: BEZEL_TEST_FILTER=$f (dev_heavy suite, capped) =="
  log="$SCRATCH/test_${f//[^A-Za-z0-9_.]/_}.log"
  : > "$log"
  # Which per-area binaries hold this filter? Enumerating is ~30 ms per binary
  # and runs NOTHING, so the lane never has to know the area — and a filter that
  # legitimately spans two areas runs in BOTH.
  matches="$(binaries_matching "$f")"; enum_rc=$?
  # A binary whose ENUMERATION FAILED is not a binary that holds zero matching
  # tests: its rows were neither counted nor run. Dropping it silently is a
  # FALSE GREEN whenever another binary matched the filter, so the failed
  # enumeration is a FAILURE of the whole filter.
  if [ "$enum_rc" -ne 0 ]; then
    echo "agent_check: ERROR filter '$f' — the ENUMERATION FAILED in at least one test binary (see the message above). The rows of that binary were neither counted nor run; treating as FAILURE (not a false green)."
    enum_failed=1
  else
    enum_failed=0
  fi
  # A filter matching ZERO tests is almost always a typo — or the file basename
  # passed instead of the gtest SUITE-or-name substring. The harness exits 0 on
  # 0 matches, so without this check it would report a FALSE GREEN. With the
  # suite split this must be judged over ALL binaries, never one.
  if [ -z "$matches" ] && [ "$enum_failed" -eq 0 ]; then
    echo "agent_check: ERROR filter '$f' matched 0 tests in any of $(test_binaries | wc -l) test binaries — a typo, or you passed the FILE basename instead of the gtest suite-or-name substring. Nothing was verified; treating as FAILURE (not a false green)."
    # Suggest what they probably meant. Suite names are area-prefixed and
    # abbreviated, so they routinely differ from the FILE name that inspired
    # the filter (file `..._case_type_ws_2419_test.cpp` -> suite
    # `codegen_serialization_case_ws_2419`). Every such mistake observed so far
    # still carried the issue number, so try tokens in order of how much they
    # NARROW the search: numeric tokens (issue numbers) first — they are the
    # shortest but by far the most distinctive — then longest-first for the
    # rest. Stop at the first token that finds anything.
    for tok in $(printf '%s\n' "$f" | tr -cs 'A-Za-z0-9' '\n' |
                 awk 'length($0)>=3 {k = ($0 ~ /^[0-9]+$/) ? 0 : 1;
                                     print k"\t"length($0)"\t"$0}' |
                 sort -k1,1n -k2,2nr | cut -f3); do
      hits="$(for b in $(test_binaries); do
                BEZEL_TEST_ENUMERATE=1 "$b" 2>/dev/null
              done | grep -iF "$tok" | cut -d. -f1 | sort -u | head -8)"
      if [ -n "$hits" ]; then
        echo "agent_check: did you mean one of these? (suites containing '$tok')"
        printf '    %s\n' $hits
        echo "agent_check: (list all with: BEZEL_TEST_ENUMERATE=1 <binary from build/tests/test_binaries.txt>)"
        break
      fi
    done
    rc_all=1
    continue
  fi
  f_ran=0; f_rc=0
  [ "$enum_failed" -eq 0 ] || f_rc=1
  while read -r bin want; do
    [ -n "$bin" ] || continue
    echo "-- $(basename "$bin"): $want matching test(s) --"
    blog="$SCRATCH/test_${f//[^A-Za-z0-9_.]/_}.$(basename "$bin").log"
    # timeout wraps env so timeout(1) is the direct child of systemd-run and can
    # monitor + signal the whole process tree (env forks the actual binary).
    # Exit 124 = timeout fired; the n<want check below also catches this case
    # but the explicit 124 check gives a clearer message (#5450).
    nsh=$SHARDS; [ "$nsh" -le "$want" ] || nsh=$want
    rc_env_for "$bin"
    if [ "$nsh" -le 1 ]; then
      "$DH" suite timeout "$BEZEL_GTEST_TIMEOUT" env "${RC_ENV[@]}" BEZEL_TEST_FILTER="$f" "$bin" 2>&1 | tee "$blog"
      rc=${PIPESTATUS[0]}
      # The count comes from the OUTER binary's OWN summary line — the LAST
      # summary line of the log — and NEVER from every summary line in it
      # (#11134): a test that runs the binary again as a CHILD puts the
      # child's summary in the same log, and counting it made the guard
      # below blind to the rows that never ran.
      run_counts "$blog" || f_rc=1
    else
      run_sharded "$f" "$bin" "$nsh" "$blog"; rc=$?
    fi
    if [ "$rc" -eq 124 ]; then
      echo "agent_check: $(basename "$bin") timed out after ${BEZEL_GTEST_TIMEOUT}s (exit 124) — likely a hang; see $blog"
      f_rc=1
    elif [ "$rc" -ne 0 ]; then
      f_rc=1
    fi
    # The SUMMARY is the truth about the ROWS, and it outranks the exit code.
    # A summary that reports FAILED rows is a FAILURE even when the process
    # exited 0: the exit code can be lost (a wrapper, a pipe, a shim that
    # swallows the status), and then a red run would be reported green. The
    # counts are the ones run_counts just read from the OUTER binary's own
    # summary line (#11134), so this reads the same number the guard below
    # compares with the enumeration.
    if [ "$TRUSTED" -eq 1 ] && [ -n "$COUNTS" ]; then
      read -r c_p c_f c_k c_t <<< "$COUNTS"
      if [ "${c_f:-0}" -gt 0 ]; then
        echo "agent_check: $(basename "$bin") reports $c_f FAILED row(s) in its summary — a failure, even if the exit code says 0." >&2
        f_rc=1
      fi
    fi
    rc_commit "$bin"
    cat "$blog" >> "$log"
    rc_tally "$blog"
    n=0
    if [ -n "$COUNTS" ]; then
      read -r c_p c_f c_k c_t <<< "$COUNTS"
      n=$(( c_p + c_f ))
    fi
    f_ran=$(( f_ran + n ))
    # Enumeration said this binary holds $want matching tests; anything less
    # actually running means the process died mid-run. Never a green.
    if [ "$n" -lt "$want" ]; then
      echo "agent_check: $(basename "$bin") ran $n of $want matching tests — the run was CUT SHORT (crash/abort); not trustworthy."
      f_rc=1
    elif [ "$n" -gt "$want" ]; then
      echo "agent_check: $(basename "$bin") ran $n of $want matching tests — MORE than the enumeration found; the counts do not add up; not trustworthy."
      f_rc=1
    fi
  done <<< "$matches"
  if [ "$f_rc" -ne 0 ]; then
    echo "agent_check: FILTER '$f' had failures"; rc_all=1
  else
    echo "agent_check: filter '$f' green ($f_ran passed across $(printf '%s\n' "$matches" | grep -c .) binaries)"
  fi
done

# --- lit diagnostic track (opt-in: --lit; default is to skip) -----------------
# Opt-in since R30: with ~17 lanes each calling this script many times per
# fix, a default-on lit run (2461 bezelc compiles; ~6s idle, ~40s measured on
# the loaded box) was paid on every iteration. A lane runs `--lit` ONCE per
# commit, before committing, whenever the commit touches src/ or tests/lit;
# the integrator runs it on staging per batch and the gate always runs it.
# A gtest FILTER cannot catch a change to a SHARED diagnostic STRING: a lane
# editing one diagnostic breaks lit tests filed under UNRELATED issue numbers
# (e.g. a #2159 change broke the #2145 reject lits — invisible to a `2159` gtest
# filter and to the entire gtest track). The gate always runs lit, but catching
# the drift HERE saves a full gate cycle. The whole track is ~6s on the
# already-built bezelc; run it via the same `check-lit` target the gate uses
# (config/bezelc wiring guaranteed) unless the lane is pure codegen-value work.
if [ "${RUN_LIT:-0}" = 1 ] && [ "${NO_LIT:-0}" != 1 ]; then
  echo "== agent_check: lit diagnostic track (real bezelc + FileCheck) — catches shared-diagnostic drift a gtest filter cannot =="
  litlog="$SCRATCH/test_lit.log"
  "$DH" suite cmake --build "$BUILD_DIR" --target check-lit 2>&1 | tee "$litlog"
  litrc=${PIPESTATUS[0]}
  if [ "$litrc" -ne 0 ]; then
    echo "agent_check: LIT diagnostic track FAILED — a change to a shared diagnostic string likely broke a pinned CHECK (grep '$litlog' for 'FAIL: Bezel-lit'); update the expectation or fix the diagnostic."
    rc_all=1
  else
    echo "agent_check: lit diagnostic track green"
  fi
else
  echo "agent_check: lit diagnostic track NOT RUN (opt-in) — before committing a change that touches src/ or tests/lit, run once with --lit and quote its 'Passed:' line"
fi

rc_report

[ "$rc_all" -eq 0 ] && echo "== agent_check: ALL requested filters green ==" \
                    || echo "== agent_check: some filters FAILED (see above) =="
exit "$rc_all"
