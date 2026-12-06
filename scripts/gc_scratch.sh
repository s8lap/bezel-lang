#!/usr/bin/env bash
# Consolidated garbage collector for worktrees, stale build dirs, and root
# scratch. SAFE BY DEFAULT: dry-run — it only LISTS what it would do. Pass
# --apply to act. Every run ends with a `[gc] summary` line: counts, and the
# bytes reclaimed (du of what goes; with --apply also the df delta per disk).
#
# Scopes (default: all): --worktrees --builds --root --shard-logs
#   --worktrees   reap LANDED worktrees (the branch ref is kept; only the
#                 checkout and its in-tree build/ go). LANDED means every
#                 commit on it is already in origin/main (`git cherry`), or —
#                 with --staging-ref — in REF by `git patch-id --stable`.
#   --builds      remove stale /var/tmp/bezel-scratch/build-asan-* (keep the
#                 canonical one asan_sweep reuses for this repo), and orphaned
#                 /mnt/fast/lane-builds/* trees.
#   --root        QUARANTINE (move, don't delete) stray root scratch older than
#                 BEZEL_GC_ROOT_AGE_HOURS (default 48h) into
#                 /var/tmp/bezel-scratch/root-quarantine/<ts>/ — reversible;
#                 the quarantine self-purges after 14 days.
#   --shard-logs  reap the KEPT per-shard logdirs (fix #3678). tests/
#                 run_parallel.sh's _rp_keep trap moves a non-clean run's
#                 logdir to ${BEZEL_SHARD_LOG_KEEP:-/var/tmp/bezel-scratch/
#                 shard-logs}/<YYYYmmdd-HHMMSS>-rc<N> and NOTHING reaped that
#                 root: measured 2026-09-03, 249 kept runs, 217 of them
#                 carrying a [ FAIL ]. A dir is reaped only when nothing in it
#                 was touched for BEZEL_GC_SHARD_LOG_AGE_DAYS (default 14 —
#                 the root-quarantine window), so a log a live gate is still
#                 writing can never be deleted; a live process inside it, a
#                 symlink and a directory that is not the shape run_parallel
#                 writes are all kept. A retention that is not a bare POSITIVE
#                 integer of days is REFUSED: that scope then reaps nothing
#                 and says why (a value find cannot parse would otherwise make
#                 the "written within Nd" guard read as "nothing fresh").
#   --landed-only restrict worktree reaping to landed ones (used by the on-push
#                 hook in gate_and_push.sh); without it, --worktrees also reports
#                 (but never auto-reaps) clean-but-unmerged worktrees. Under
#                 --landed-only, LANDED means origin/main only unless
#                 --staging-ref is passed EXPLICITLY ($BEZEL_STAGING_REF is not
#                 read), so the gate's on-push GC behaves exactly as before.
#
# Worktree options (they imply --worktrees):
#   --staging-ref REF  also count a worktree as LANDED when each of its commits
#                 that is neither reachable from REF nor in origin/main has the
#                 same `git patch-id --stable` as a commit in REF ^origin/main.
#                 A run banks onto a staging branch and nothing reaches
#                 origin/main until the end-of-run gate, so without this a
#                 mid-run dry-run reaps almost nothing (measured 2026-11-05: 1
#                 of 160 worktrees, 106 "unmerged"). Patch-id, never a tree
#                 diff: a tree diff cannot tell "picked" from "reverted on top".
#                 A merge commit or an empty commit has no patch-id, so it
#                 counts as NOT landed. Default: $BEZEL_STAGING_REF if set.
#                 NB patch-id ignores WHITESPACE: a commit amended only by
#                 re-indentation (semantic in Python) still matches its pick,
#                 so "landed" is whitespace-insensitive. The branch is kept,
#                 so no commit is lost; only the checkout goes.
#   --idle-builds for an IDLE worktree that must be KEPT (WIP, untracked files,
#                 unmerged), delete only its build/ (a configured tree with a
#                 CMakeCache.txt; a SYMLINKED build/ is never followed). The
#                 branch, the commits and the WIP stay. A rebuild is cheap:
#                 an in-tree build/ on the fast disk uses relocatable ccache
#                 keys (lane_setup.sh, #5010). Refused when any file under
#                 build/ changed within the idle threshold, or when a live
#                 process has its cwd in build/ or is running a binary from it.
#   --protect FILE  extra PROTECTED worktrees, one path per line. A line whose
#                 first non-blank byte is `#` is a comment, and a blank line
#                 names nothing; any other line names a path, and BOTH
#                 readings of it are protected — the legacy one (a `#` starts
#                 a comment, blanks are trimmed) and the line verbatim — so a
#                 path carrying a `#` or a trailing blank is protected
#                 instead of silently shortened to a prefix that matches
#                 nothing (fix #10346). The coordinator passes its live lanes'
#                 worktrees. A missing FILE is an error, not "nothing
#                 protected".
#
# PROTECTED — never touched, not even build/: the main checkout, the worktree
# this runs in, locked worktrees, any worktree a live process has its cwd in
# (at its top or anywhere beneath it), and every --protect path (a protected
# path also covers worktrees nested beneath it).
# CLAIMED — never touched, not even build/: any worktree the run's claims
# ledger holds a LIVE claim on. The dispatcher KNOWS which worktrees are in
# use, so the reaper must not infer it from a timer (fix #4668): the index-mtime
# heuristic below reads "no git call in 2 h" as "finished", which is exactly
# wrong for a lane doing read-only analysis. A claim is LIVE when the LAST row
# for its key (lane, issue) has a status starting with `live` — the ledger is
# append-only and a claim's CURRENT status is its LAST row. The --root scope
# honours it too (fix #10278): a git worktree created INSIDE the main checkout
# is an untracked directory to `git status`, so the root scope's name pattern
# would otherwise MOVE it into the quarantine while a lane works in it.
# KEPT (reported; build/ only with --idle-builds): uncommitted TRACKED changes
# (WIP), untracked files, unmerged commits, and anything whose git index changed
# within BEZEL_GC_WT_IDLE_MIN minutes (default 120; 0 disables the check — an
# active worktree is never touched at all). A failing `git status` (a corrupt
# index) keeps the tree too: it proves nothing about WIP.
#
# OPERATOR-SUPPLIED NUMBERS — BEZEL_GC_ROOT_AGE_HOURS, BEZEL_GC_WT_IDLE_MIN,
# BEZEL_LANE_BUILD_AGE_MIN, BEZEL_LANE_BUILD_ORPHAN_AGE_MIN and
# BEZEL_GC_SHARD_LOG_AGE_DAYS — are validated before any scope runs. One that
# is not a bare integer is REFUSED: the scope it governs reaps NOTHING and
# says why on stderr and in its summary line. The reason is the shape of the
# guard: these values reach `find`, and a value find cannot parse makes the
# "still fresh" probe return EMPTY, which the guard reads as "nothing fresh"
# — so an unvalidated value would make the reaper delete what it protects.
# The other scopes still run.
# A detached HEAD that no branch, tag or remote ref contains, and every commit
# reachable ONLY from the worktree's own HEAD reflog (per-worktree, so deleted
# with it), is backed by a new branch `keep/<basename>-<sha8>` (one per
# independent tip) BEFORE the worktree is removed; the removal is skipped if a
# branch cannot be made: a reap never loses a commit.
set -u
MAIN="$(git rev-parse --show-toplevel 2>/dev/null)" || { echo "gc: not in a git repo" >&2; exit 2; }
CUR="$MAIN"   # cwd worktree top; may differ from MAIN when run inside a worktree
# fix #10345: MAIN must be the MAIN checkout's path, BYTE for BYTE.
#
# `… | xargs dirname` REINTERPRETS the path's bytes before anything compares
# them: xargs splits its input on WHITESPACE and also processes quotes and
# backslashes, so a repository path containing a SPACE arrived at dirname as
# TWO operands, and GNU dirname (which takes several) printed TWO lines.
# MAIN became a two-line string, and BOTH consumers of MAIN then failed
# OPEN:
#   * P_MAIN is compared against every worktree's canonical path, so the main
#     checkout stopped being PROTECTED and --idle-builds --apply deleted its
#     build/ (measured: stderr EMPTY, rc 0);
#   * the canonical ASan build tree is named `build-asan-<cksum of MAIN>`, so
#     the corrupted MAIN named a DIFFERENT tree and --builds --apply deleted
#     this repo's OWN canonical tree (measured: build-asan-3185867336, the
#     true name, was removed; stderr EMPTY, rc 0).
#
# dirname needs ONE operand and needs it VERBATIM, so it is given the path as
# an argument and never through xargs. `dirname -- "$p"` answers the same as
# `xargs dirname` for every path that carries no whitespace, no quote and no
# backslash, and answers the RIGHT answer for the ones that do.
#
# The fallback matters as much as the derivation: an EMPTY operand makes GNU
# dirname answer "." — the CURRENT DIRECTORY — so the derivation is adopted
# only when git actually named a git dir. Otherwise MAIN keeps the
# --show-toplevel value it already has, which is what the old `|| echo
# "$MAIN"` did, and which is a real path rather than a truncated or
# dot-ified one.
_main_gcd="$(git -C "$MAIN" rev-parse --path-format=absolute --git-common-dir 2>/dev/null)" || _main_gcd=""
_main_dir=""
if [ -n "$_main_gcd" ]; then
  _main_dir="$(dirname -- "$_main_gcd" 2>/dev/null)" || _main_dir=""
fi
[ -n "$_main_dir" ] && MAIN="$_main_dir"

APPLY=0; DO_WT=0; DO_BUILDS=0; DO_ROOT=0; DO_SL=0; LANDED_ONLY=0; IDLE_BUILDS=0
STAGING_REF=""; STAGING_REF_SET=0; PROTECT_FILE=""
QUAR=/var/tmp/bezel-scratch/root-quarantine
while [ $# -gt 0 ]; do case "$1" in
  --apply) APPLY=1 ;;
  --worktrees) DO_WT=1 ;;
  --builds) DO_BUILDS=1 ;;
  --root) DO_ROOT=1 ;;
  --shard-logs) DO_SL=1 ;;
  --landed-only) LANDED_ONLY=1; DO_WT=1 ;;
  --idle-builds) IDLE_BUILDS=1; DO_WT=1 ;;
  --staging-ref) [ $# -ge 2 ] && [ -n "$2" ] || { echo "gc: --staging-ref needs a ref" >&2; exit 2; }
                 STAGING_REF="$2"; STAGING_REF_SET=1; DO_WT=1; shift ;;
  --staging-ref=*) STAGING_REF="${1#*=}"; STAGING_REF_SET=1; DO_WT=1
                 [ -n "$STAGING_REF" ] || { echo "gc: --staging-ref needs a ref" >&2; exit 2; } ;;
  --protect) [ $# -ge 2 ] && [ -n "$2" ] || { echo "gc: --protect needs a file" >&2; exit 2; }
             PROTECT_FILE="$2"; shift ;;
  --protect=*) PROTECT_FILE="${1#*=}" ;;
  -h|--help) awk 'NR>1 { if (!/^#/) exit; print }' "$0"; exit 0 ;;
  *) echo "gc: unknown arg '$1'" >&2; exit 2 ;;
esac; shift; done
[ $((DO_WT+DO_BUILDS+DO_ROOT+DO_SL)) -eq 0 ] && { DO_WT=1; DO_BUILDS=1; DO_ROOT=1; DO_SL=1; }
# The mode label every summary line carries: dry-run unless --apply.
_mode=dry-run; [ "$APPLY" = 1 ] && _mode=apply
# $BEZEL_STAGING_REF is the default only OUTSIDE --landed-only (see the header).
if [ "$STAGING_REF_SET" = 0 ] && [ "$LANDED_ONLY" = 0 ]; then STAGING_REF="${BEZEL_STAGING_REF:-}"; fi
if [ -n "$PROTECT_FILE" ] && [ ! -r "$PROTECT_FILE" ]; then
  echo "gc: --protect file '$PROTECT_FILE' is not readable — refusing to run with a protected set I cannot read" >&2
  exit 2
fi

# ── operator-supplied NUMBERS: read and validated ONCE, up front ────────────
# Every age/threshold this script honours arrives from the environment, and a
# MALFORMED one must never reach `find`: find's date parser rejects it, the
# error is swallowed by 2>/dev/null, the probe then returns EMPTY, and the
# "keep it" guard reads as "nothing fresh" — so a typo in the variable makes
# the reaper DELETE the very thing it exists to protect. Measured 2026-12-04,
# against fix #3678's own promise ("a log a live gate is still writing is
# never deleted"):
#   BEZEL_GC_SHARD_LOG_AGE_DAYS=14d   deleted a kept shard-log dir whose log
#                                     had been written seconds earlier;
#   BEZEL_GC_WT_IDLE_MIN=120x         reaped an ACTIVE worktree (its index
#                                     had just been touched).
# So every one of them is validated HERE, before any scope runs, and a scope
# whose value is not a bare integer is REFUSED: it reaps NOTHING and says why.
# The other scopes still run — a bad retention window must not stop the rest
# of the GC.
#
# 0 stays legal wherever its meaning survives it (BEZEL_GC_WT_IDLE_MIN=0 is
# documented as "disable the check"; a 0-hour quarantine window is a 0-hour
# window). It is ILLEGAL for the shard-log retention: find's "-0 days" window
# matches NOTHING, so every kept log — including one a live gate is writing —
# would read as stale and be deleted.
num_ok() { # <value> <unit> [min] — a bare integer the shell and find can read
  local v="${1:-}" unit="${2:-days}" min="${3:-0}" n
  case "$v" in ''|*[!0-9]*) return 1 ;; esac     # no sign, no space, no suffix
  while [ "${#v}" -gt 1 ] && [ "${v#0}" != "$v" ]; do v="${v#0}"; done
  [ "${#v}" -le 6 ] || return 1                 # find's parser rejects absurd ages
  n=$((10#$v))                                  # base 10: "08" is 8, not octal
  [ "$n" -ge "$min" ] || return 1
  [ "$n" -le 365000 ] || return 1               # 1000 years is plenty
  date -u -d "-${n} ${unit}" >/dev/null 2>&1     # the parser find itself uses
}
AGE_H=${BEZEL_GC_ROOT_AGE_HOURS:-48}
idle_min=${BEZEL_GC_WT_IDLE_MIN:-120}
LB_AGE_MIN=${BEZEL_LANE_BUILD_AGE_MIN:-1440}    # 24h
LB_ORPHAN_MIN=${BEZEL_LANE_BUILD_ORPHAN_AGE_MIN:-120}
SL_AGE_DAYS=${BEZEL_GC_SHARD_LOG_AGE_DAYS:-14}
# One flag per scope, plus the name of the offending variable: a scope whose
# value is bad reaps NOTHING, the others still run.
ROOT_OK=1; WT_OK=1; BUILDS_OK=1; SL_OK=1
ROOT_BAD=""; WT_BAD=""; BUILDS_BAD=""; SL_BAD=""
num_ok "$AGE_H" hours || { ROOT_OK=0; ROOT_BAD="BEZEL_GC_ROOT_AGE_HOURS='$AGE_H'"; }
num_ok "$idle_min" minutes || { WT_OK=0; WT_BAD="BEZEL_GC_WT_IDLE_MIN='$idle_min'"; }
num_ok "$LB_AGE_MIN" minutes || { BUILDS_OK=0; BUILDS_BAD="BEZEL_LANE_BUILD_AGE_MIN='$LB_AGE_MIN'"; }
num_ok "$LB_ORPHAN_MIN" minutes || { BUILDS_OK=0; BUILDS_BAD="${BUILDS_BAD:+$BUILDS_BAD, }BEZEL_LANE_BUILD_ORPHAN_AGE_MIN='$LB_ORPHAN_MIN'"; }
num_ok "$SL_AGE_DAYS" days 1 || { SL_OK=0; SL_BAD="BEZEL_GC_SHARD_LOG_AGE_DAYS='$SL_AGE_DAYS'"; }
# refuse_scope <bad-vars> <expectation> <scope> — the number that governs
# <scope> could not be validated, so <scope> reaps NOTHING. Said on stderr
# (the operator set something the script cannot honour) and in the scope's
# summary line.
refuse_scope() {
  echo "gc: $1 is not $2 — REFUSING to reap $3 (nothing in it is touched)" >&2
  echo "[gc] summary ($_mode): $3 REFUSED ($1 is not $2) reaped=0"
}
# refuse_scope_claims <scope> — the claims ledger could not be READ, so the
# live-lane evidence is UNKNOWN and the scope's guard cannot be honoured:
# reaping would delete the tree of a lane that is live. Same fail-closed
# bargain the malformed-window refusal makes (fix #3678), for the same
# reason: a guard that cannot be evaluated must not be read as "nothing to
# protect". fix #10302.
refuse_scope_claims() {
  echo "gc: $CLAIMS_BAD — REFUSING to reap $1 (nothing in it is touched)" >&2
  echo "[gc] summary ($_mode): $1 REFUSED (the claims ledger is unusable) reaped=0"
}
tag() { [ "$APPLY" = 1 ] && printf '[gc] %s\n' "$*" || printf '[gc dry-run] would %s\n' "$*"; }

REPO_ROOT="$(git rev-parse --show-toplevel)"   # top of THIS invocation's tree

# ── accounting for the final summary ──────────────────────────────────────
RECLAIM_K=0        # du of everything removed (or, in a dry-run, to be removed)
declare -A DF0=()  # mount -> used KiB before (filled for every disk we touch)
# fix #10380: `du -sk` prints the SIZE and the PATH, and a path carrying a
# NEWLINE makes that output TWO lines: `cut -f1` then yields "12\nhere", and
# the arithmetic expansion in reclaim() reads "here" as a VARIABLE NAME, so
# the reaper DIES ("here: unbound variable", rc 1).  MEASURED on a throwaway
# repo whose worktree path carries a newline.  The size is on the FIRST line
# whatever the path holds, so take that line: for a path WITHOUT a newline
# `du -sk` prints one line and this is byte-identical to the base.
du_k() { du -sk -- "$1" 2>/dev/null | head -n 1 | cut -f1; }
human_k() { awk -v k="${1:-0}" 'BEGIN{ s="KMGTP"; i=1; while (k>=1024 && i<5){k/=1024;i++}
                                        printf (i==1?"%d%s":"%.1f%s"), k, substr(s,i,1) }'; }
note_disk() { # remember the df "used" of the filesystem holding $1, once
  local m; m="$(df -P -- "$1" 2>/dev/null | awk 'NR==2{print $6}')"
  [ -n "$m" ] && [ -z "${DF0[$m]:-}" ] && DF0[$m]="$(df -Pk -- "$m" | awk 'NR==2{print $3}')"
}
# reclaim <path> — add its du to the total and set RC (human size). Called
# directly, NEVER inside $(...): a subshell would drop both updates.
RC=""
reclaim() { local k; k="$(du_k "$1")"; RECLAIM_K=$((RECLAIM_K + ${k:-0})); note_disk "$1"; RC="$(human_k "${k:-0}")"; }

canon() { realpath -m -- "$1" 2>/dev/null || printf '%s\n' "$1"; }
# in_tree <path> <root> — path is root or beneath it. String prefix, not regex,
# so a path containing regex metacharacters is safe.
in_tree() { [ "$1" = "$2" ] || [ "${1#"$2"/}" != "$1" ]; }

# ── the worktree RECORDS ─────────────────────────────────────────────────
# fix #10380: `git worktree list --porcelain` prints a worktree path RAW (it
# does NOT C-quote it), so a path carrying a NEWLINE spans TWO LINES and a
# line-oriented read keeps only the FIRST -- a PREFIX of the real path.  The
# worktree loop then named a directory that does not exist and reported the
# worktree PRUNABLE ("directory gone") when its directory was PRESENT.
#
# THE READ IS NOW RECORD-ORIENTED.  `git worktree list --porcelain -z`
# terminates every field with a NUL, so a path carrying a NEWLINE stays
# inside ONE field.  `awk` cannot split on NUL, so the fields are read with
# `read -r -d ''`.
#
# THE RECORD STRUCTURE IS UNCHANGED: `worktree <path>`, `HEAD <sha>`,
# `branch <ref>`, `locked` (optionally `locked <reason>`), and the blank that
# ends a record.  In the `-z` form the blank line is an EMPTY field and a
# record ends with a double NUL.  Only the `worktree` field names a path and
# only the `locked` field marks the record -- exactly the two the
# line-oriented read keyed on.
#
# ⚠ BOTH READS ARE FED BY THIS ONE FUNCTION, so they spell a path the SAME
# way, and they MUST: the PROTECTED set (P_LOCKED) and the worktree loop
# compare paths for EQUALITY (`[ "$cw" = "$p" ]`), so if they disagreed the
# lock on a newline-carrying worktree would be DROPPED -- a fail-OPEN on a
# guard, a worse defect than the false report it replaced.  MEASURED: with
# the loop alone corrected, the locked newline worktree fell out of
# `protected` (2 -> 1) and lost its protection.
#
# GIT'S VERSION FLOOR: `--porcelain -z` needs git >= 2.36.  On an older git
# the option is rejected and stdout is empty, so the line-oriented read --
# the BASE's behaviour -- is used instead, in BOTH reads, so they still
# agree.
wt_records() {
  WT_ALL=(); WT_LOCKED=()
  local f p="" seen=0
  while IFS= read -r -d '' f || [ -n "$f" ]; do
    seen=1
    case "$f" in
      "worktree "*) p="${f#worktree }"; WT_ALL+=("$p") ;;
      "locked"*)   WT_LOCKED+=("$p") ;;
    esac
  done < <(git -C "$REPO_ROOT" worktree list --porcelain -z 2>/dev/null)
  if [ "$seen" -eq 0 ]; then
    # An old git: `--porcelain -z` is rejected and stdout is empty.  The
    # BASE's line-oriented read, verbatim, in BOTH places -- so the two reads
    # still AGREE (and the lock still holds) on an old git.
    WT_ALL=(); WT_LOCKED=()
    while read -r f; do WT_ALL+=("$f"); done < <(
      git -C "$REPO_ROOT" worktree list --porcelain 2>/dev/null |
        awk '/^worktree /{print substr($0,10)}')
    while read -r f; do WT_LOCKED+=("$f"); done < <(
      git -C "$REPO_ROOT" worktree list --porcelain 2>/dev/null |
        awk '/^worktree /{p=substr($0,10)} /^locked/{print p}')
  fi
}

# ── find's EXIT STATUS is evidence ─────────────────────────────────────────
# A `find` that cannot do its job prints NOTHING and exits NON-ZERO: an
# unreadable subdirectory, a path that does not exist, a window its date
# parser rejects. Its OUTPUT alone cannot tell that apart from "nothing
# matched", and the difference decides whether a directory is DELETED. Reading
# the empty output as "nothing fresh" is a FAIL-OPEN: the reaper deletes what
# it can read, leaves the directory half-deleted, and reports it as reaped.
# Measured 2026-12-04: a kept shard-log run whose only fresh log sat in a
# mode-000 subdirectory was reaped — the readable logs of that kept run were
# deleted, the fresh one survived only because `rm` could not read it either,
# and the summary said "shard-logs reaped=1 kept=0".
#
# num_ok above refuses a window find cannot PARSE; this refuses to read a
# probe that FAILED. The two are different failures and both are failures.
#
# find_probe <find-args…> classifies a probe:
#   0  something MATCHED (the output is non-empty)
#   1  the probe ran and NOTHING matched
#   2  THE PROBE FAILED (find exited non-zero) — the caller must NOT read this
#      as "nothing matched". A failed probe is never "nothing": the caller
#      keeps the path and says why.
find_probe() {
  local out rc
  out="$(find "$@" 2>/dev/null)"; rc=$?
  if [ "$rc" != 0 ]; then return 2; fi
  if [ -n "$out" ]; then return 0; fi
  return 1
}

# ── the LIVE-CLAIM set (the claims ledger) ──────────────────────────────────
# fix #4668: a live lane's worktree was reaped mid-run because both liveness
# guards had lapsed. The index-mtime guard reads "no git call for 2 h" as
# "finished", and a lane doing hours of read-only analysis makes no git call
# at all. The dispatcher KNOWS which worktrees are in use — the claims ledger
# says so — so the reaper reads the ledger instead of guessing.
#
# A claim is LIVE when the LAST row for its key (lane, issue) carries a status
# that starts with `live`: the ledger is append-only, so a lane that finished
# an issue is superseded by a later `done` row under the SAME key. Grepping for
# "live" over the whole file would resurrect every lane that ever ran.
#
# The ledger path, in order: $BEZEL_STATUS_CLAIMS (what run_status.sh and
# pool_lanes.sh read), then $BEZEL_SCRATCH/claims.tsv (the run's own), then the
# most recently written /var/tmp/bezel-scratch/*/claims.tsv (the active run's).
# No ledger found means no live claim is visible — the process-cwd guard below
# is then the only liveness evidence, exactly as before this fix.
#
# fix #10302: the READ was FAIL-OPEN, and the three states are now kept apart:
#   ABSENT     no candidate exists at all. The pre-#4668 behaviour, above.
#   MALFORMED  a candidate exists but is not a READABLE REGULAR FILE, or awk
#              cannot read it, or (fix #10313) its bytes do not DECODE as
#              UTF-8. The liveness evidence is UNKNOWN, so every scope that
#              depends on it reaps NOTHING and says why.
#   READ       a readable regular file that DECODES was read; its claims are
#              the evidence.
#
# The old selection tested `[ -r "$path" ]`, which is TRUE for a DIRECTORY:
# a directory was accepted as a ledger, awk cannot read a directory, its error
# was swallowed by 2>/dev/null, its exit status was thrown away by the process
# substitution, and the script then printed "claims ledger <dir>: 0 live
# claim(s)" — a FALSE report of a successful read — with every live-claim
# guard inert (#4668, #2919, #10278). A live lane's tree was deleted.
#
# A ledger is a REGULAR FILE. A candidate that is not one is SKIPPED (and
# remembered), so a stray directory named claims.tsv cannot stop the chain and
# hide a real ledger behind it.
CLAIMS_FILE=""
CLAIMS_BAD=""
CLAIMS_OK=1
_ledger_ok() { [ -f "$1" ] && [ -r "$1" ]; }   # a ledger is a REGULAR FILE
# ledger_decodes <file> — true when the file's bytes are well-formed UTF-8.
#
# fix #10313: awk reads BYTES and exits 0 on ANY byte sequence, so awk's exit
# status is evidence that the ledger was READ, never that it DECODES. A ledger
# that is not valid UTF-8 was parsed anyway: ONE corrupt byte in the worktree
# column mangles the protected path, the mangled path matches no worktree, and
# the guard reads that as "no live lane claims it" — fail-OPEN on a protection
# lookup — and `--apply` then DELETES a live lane's tree. That is the #4668
# harm class, so the bytes are checked BEFORE any row is trusted.
#
# `od -An -v -tu1` prints DECIMAL BYTE VALUES, so the check never depends on
# how the local awk treats a byte in the current locale (gawk decodes
# multi-byte characters in a UTF-8 locale; mawk and busybox awk read bytes).
# The state machine is Unicode Table 3-7, "well-formed UTF-8 byte sequences":
# the overlong leads (C0/C1), the surrogates (ED A0..BF) and the > U+10FFFF
# leads (F4 90..BF, F5..FF) are rejected. That is the SAME strictness as
# Python's `bytes.decode("utf-8")`, which is what the two sibling ledger
# readers use — live_lanes.py (#10304) and pool_lanes.sh (#10311) — so the
# three tools agree about the same bytes. It is STRICTER than glibc's
# `iconv -f UTF-8 -t UTF-8`, which accepts 362 sequences in the F4 90..BF /
# F5..FF range that are not well-formed UTF-8; the disagreement is one-way
# (MEASURED: this validator never ACCEPTS anything iconv rejects), so it can
# only refuse MORE ledgers, never fewer. Equivalence with Python's strict
# decoder was MEASURED over every byte string of length <= 2 and a boundary
# matrix for lengths 3 and 4 (commit body).
#
# `od`'s OWN exit status is checked too: a ledger `od` cannot read is NOT
# decodable. Never "assume it is fine" — that is the fail-open shape again.
# (MEASURED: with od absent from PATH the function returns 127's failure and
# the ledger is refused, never trusted.)
ledger_decodes() {
  local _od
  _od="$(od -An -v -tu1 -- "$1" 2>/dev/null)" || return 1
  printf '%s\n' "$_od" | LC_ALL=C awk '
    BEGIN { need = 0; lo = 0; hi = 0; bad = 0 }
    {
      for (i = 1; i <= NF; i++) {
        b = $i + 0
        if (need > 0) {
          if (b < lo || b > hi) { bad = 1; exit }
          need--
          if (need > 0) { lo = 128; hi = 191 }
          continue
        }
        if (b < 128) continue
        else if (b >= 194 && b <= 223) { need = 1; lo = 128; hi = 191 }
        else if (b == 224)             { need = 2; lo = 160; hi = 191 }
        else if (b >= 225 && b <= 236) { need = 2; lo = 128; hi = 191 }
        else if (b == 237)             { need = 2; lo = 128; hi = 159 }
        else if (b >= 238 && b <= 239) { need = 2; lo = 128; hi = 191 }
        else if (b == 240)             { need = 3; lo = 144; hi = 191 }
        else if (b >= 241 && b <= 243) { need = 3; lo = 128; hi = 191 }
        else if (b == 244)             { need = 3; lo = 128; hi = 143 }
        else                           { bad = 1; exit }
      }
    }
    END { if (bad || need > 0) exit 1; exit 0 }'
}
# ledger_nul_free <file> — true when the file contains NO NUL byte.
#
# fix #10318: a NUL is U+0000, so it is VALID UTF-8 and `ledger_decodes`
# accepts it by design. It is still a byte the transport cannot carry. awk
# PRESERVES it (MEASURED, gawk 5.4.1: the parse below emits `/tmp/wt/\0ane-nu`)
# and the bash command substitution that reads awk's output silently DROPS it
# (MEASURED, bash 5.3.15: bash sees `/tmp/wt/ane-nu` — 15 bytes in, 14 out), so
# what the guard compares is not what the ledger says:
#   * a NUL that REPLACES a byte of the WORKTREE column shortens the claimed
#     path until it names no worktree — `claimed_by_live_lane` returns false
#     and --apply DELETES a live lane's tree while the ledger line still reads
#     "1 live claim(s)";
#   * a NUL that REPLACES a byte of the STATUS column makes awk's
#     `st[k] ~ /^live/` fail, so the claim is not printed at all — the tree is
#     deleted and the report is a FALSE "0 live claim(s)" with NOTHING on
#     stderr (the shell's null-byte warning only fires on output it carries).
# An INSERTED NUL happens to survive, because dropping it restores the path
# byte for byte. That accident is why one placement deletes and another does
# not; it is not a safety property, and it is not something to rely on.
#
# `od -An -v -tu1` prints DECIMAL BYTE VALUES, so the check never depends on
# how the local awk treats a byte in the current locale — the same reason
# `ledger_decodes` uses it. `-v` is REQUIRED: without it `od` collapses a run
# of identical output lines to a single `*`, that `*` is not a byte value, it
# trips the non-numeric arm below, and a LEGITIMATE NUL-free ledger is FALSELY
# REFUSED (MEASURED on a 218-byte NUL-free ledger whose `hot` column carries a
# run of identical bytes: with `-v` the guard returns 0, without it 1).
#
# `od`'s OWN exit status is checked, and so is awk's, and so is the SHAPE of
# what `od` printed: a ledger the scan cannot read — or whose byte values it
# cannot read as numbers — is NOT known to be NUL-free. Never "assume it is
# fine": that is the fail-open shape this whole stack exists to remove.
ledger_nul_free() {
  local _od
  _od="$(od -An -v -tu1 -- "$1" 2>/dev/null)" || return 1
  printf '%s\n' "$_od" | LC_ALL=C awk '
    {
      for (i = 1; i <= NF; i++) {
        if ($i !~ /^[0-9]+$/) { bad = 1; exit }   # not a byte value: untrustworthy
        if ($i + 0 == 0)       { nul = 1; exit }
      }
    }
    END { if (bad || nul) exit 1; exit 0 }'
}
# ledger_rows_wellformed <file> — true when every record has the shape the
# parse program below ASSUMES: the header's field count, and a last field that
# is a status word.
#
# fix #10330: an LF is U+000A, so it is VALID UTF-8 (`ledger_decodes` accepts
# it by design) and it is not a NUL (`ledger_nul_free` accepts it by design),
# and bash's command substitution carries it perfectly. It is still a byte the
# parse program cannot carry, because it is awk's RECORD SEPARATOR: the row is
# split into two records, and the split is silent — nothing reaches stderr.
# MEASURED on this script's own parse program, on a ledger whose STATUS column
# reads `l<LF>ive:producing`:
#   * the head record has NF=7 with `$NF = "l"`, so `st[k] ~ /^live/` FAILS and
#     the claim is DROPPED inside awk — the report is a FALSE "0 live claim(s)"
#     and `--apply` DELETES the tree of a lane that is demonstrably live;
#   * an LF in the WORKTREE column instead hands the guard a FABRICATED path
#     (the tail record's `$4` is the status word), so the ledger line reads
#     "1 live claim(s)" while the summary reads `claimed=0`.
# Same harm class as #10318 and #10313: a garbled read of the protection
# source must never be read as "nothing is protected" (#4668).
#
# A byte-level scan cannot refuse an LF, because LF is the legitimate record
# separator — so the SHAPE is what is checked, before any row is trusted:
#   1. every record but the LAST carries the header's field count;
#   2. every such record's last field — unless the record is the HEADER, which
#      the parse program skips — starts with one of the four documented status
#      words (`live`, `queued`, `done`, `standdown`; the claims-ledger
#      vocabulary, and the same `^live` prefix shape the parse program itself
#      uses);
#   3. the LAST record may have FEWER fields than the header, never MORE: a
#      truncated final row is a real shape (rev-n44's `truncated-last-line`,
#      and a row caught mid-append by a concurrent writer), but an INSERTED
#      separator is not, and a stray TAB in the last row's status column
#      DELETES a live lane's tree exactly as an LF does (MEASURED).
# The last record is exempt from (2) as well, which is what preserves
# `truncated-last-line`; an LF in the last row is still caught, because the
# head record it leaves behind is NOT the last record.
#
# The header is recognised by EITHER test, because neither alone is enough: the
# parse program identifies it by `$1 != "issue"`, which a UTF-8 BOM in front of
# `issue` defeats (rev-n44's `utf8-bom` is a VALID shape — MEASURED: with
# `$1 == "issue"` alone this guard REFUSED it, which the base-vs-fix matrix
# caught), and `$NF ~ /^status/` is what keeps that shape accepted. A trailing
# CR (a whole-file CRLF ledger) is tolerated by the prefix match. Exempting a
# first record whose status merely STARTS with `status` is harmless: such a row
# is not live, so nothing is protected by it either way.
#
# Why this is SOUND rather than merely measured: an LF in a NON-last row leaves
# a tail of at most 6 fields, which can never equal the header's 7 — so rule 1
# refuses every such placement in every column. An LF in the LAST row leaves a
# head that is a complete 7-field record whose last field is a PREFIX of the
# status; rule 2 refuses every prefix that is not a status word, and a prefix
# that IS one (`live`) can only come from a status that starts with it, in
# which case `^live` still matches and `$4` is the intact path. No placement
# both passes this guard and loses a claim. That sentence was FALSE: it was
# true of the LF placements the argument above covers, and #10340 measured it
# FALSE for a TAB placement in the FIRST record of a ONE- or TWO-RECORD
# headerless ledger. The mechanism: this guard takes its field count from
# RECORD 1 (`NR == 1 { ref = NF }`), so a corrupted FIRST record makes the
# rule ADAPT to the corruption — it then demands the corrupted width of
# every other record, and the LAST record is exempt — and the claim is lost.
# `ledger_width_anchored` below is what closes that hole. A last row carrying
# FEWER columns than the format names loses its claim as well (#10357, filed,
# not fixed here).
#
# The guard reads the file with the SAME `-F'\t'` and the SAME environment as
# the parse program below — deliberately no `LC_ALL=C` — so it sees exactly the
# records the parse program will see. awk's OWN exit status is the evidence:
# a ledger awk cannot read is NOT known to be well-formed. Never "assume it is
# fine": that is the fail-open shape this whole stack exists to remove.
ledger_rows_wellformed() {
  awk -F'\t' '
    NR == 1 { ref = NF; hdr = ($1 == "issue" || $NF ~ /^status/) }
    {
      if (n > 0) {
        if (p != ref) { bad = 1; exit }
        if (!ph && pl !~ /^(live|queued|done|standdown)/) { bad = 1; exit }
      }
      p = NF; pl = $NF; ph = hdr; hdr = 0; n++
    }
    END { if (!bad && n > 0 && p > ref) bad = 1; exit (bad ? 1 : 0) }' "$1" 2>/dev/null
}
# ledger_width_anchored <file> — true when every row the PARSE CONSUMES carries
# the DOCUMENTED number of columns.
#
# fix #10340: the guard above takes the expected field count from RECORD 1
# (`NR == 1 { ref = NF }`), so a ledger whose FIRST record is the corrupted one
# makes the field-count rule ADAPT to the corruption: an inserted TAB in the
# issue/lane/branch column makes `ref` eight, rule 1 then demands eight fields
# of every other row, and the LAST record is exempt — so nothing refuses.
# Rule 2 inspects only `$NF`, which such a TAB leaves intact (the status word),
# while `$4` — the path the live-claim guard is handed — becomes the
# branch/lane/issue value.
#
# MEASURED end to end, on a headerless ledger of ONE row whose `lane` column
# carries an inserted TAB, `--worktrees --apply`, index aged 24 h, no dry run:
#   * the ledger line reads "1 live claim(s)" — with a FABRICATED path (the
#     split `lane` value, not the worktree), so the report is misleading;
#   * the summary reads `claimed=0` — the guard protected nothing;
#   * stderr is EMPTY and the exit status is 0 — the reaper is silent;
#   * the worktree of a lane that is demonstrably live is DELETED.
# Harm class #4668: a garbled read of the protection source read as "nothing is
# protected". This is PRE-EXISTING (identical on the base and on the #10330
# fix), and it falsifies one sentence of the #10330 guard's own comment — the
# one that read "No placement both passes this guard and loses a claim" — for
# a ledger with NO header row. That sentence is now SCOPED in place, in the
# comment above `ledger_rows_wellformed`.
#
# The fix is to stop deriving the shape from the FILE. The expected width is a
# property of the FORMAT: a claims-ledger row is SEVEN tab-separated columns
# (issue, lane, branch, worktree, hot, start, status — CLAUDE.md's "Claims"
# paragraph, docs/ops/coordinator-runbook.md's "Counting the live pool",
# docs/ops/heartbeat.md's R44 paragraph), and no record can corrupt a constant.
# The rows checked here are exactly the rows the parse program CONSUMES: a
# record whose first field is `issue` is SKIPPED by the parse (`$1 != "issue"`),
# so its width cannot affect a claim and must not cause a refusal — a header
# row that carries a stray TAB is off-format but harmless, and refusing it would
# be an over-refusal the #10341 ledger already complains about.
#
# The LAST consumed row may carry FEWER columns than the format names — a row
# caught mid-append by a concurrent writer is a real shape (rev-n44's
# `truncated-last-line`) — but never MORE: an extra column is exactly what an
# inserted TAB makes, and that is the direction that loses a claim. (A last row
# truncated to FEWER than four columns still loses its claim — the parse reads
# no `$4` — and that is a separate defect, filed, not fixed here.)
#
# The guard reads the file with the SAME `-F'\t'` and the SAME environment as
# the parse program below — deliberately no `LC_ALL=C` — so it sees exactly the
# rows the parse program will see. awk's OWN exit status is the evidence: a
# ledger awk cannot read is NOT known to be well-shaped. Never "assume it is
# fine": that is the fail-open shape this whole stack exists to remove.
ledger_width_anchored() {
  awk -F'\t' '
    $1 == "issue" { next }
    { if (seen && p != 7) { bad = 1; exit } p = NF; seen = 1 }
    END { if (!bad && seen && p > 7) bad = 1; exit (bad ? 1 : 0) }' "$1" 2>/dev/null
}
_ledger_cands=()
if [ -n "${BEZEL_STATUS_CLAIMS:-}" ]; then
  # The operator named the ledger: a malformed value is REFUSED, never
  # silently replaced by another one.
  _ledger_cands=("$BEZEL_STATUS_CLAIMS")
else
  [ -n "${BEZEL_SCRATCH:-}" ] && _ledger_cands+=("$BEZEL_SCRATCH/claims.tsv")
  _ledger_cands+=("/var/tmp/bezel-scratch/claims.tsv")
  # The newest ledgers under the scratch root are the active run's. The path is
  # QUOTED all the way: an unquoted command substitution would split a path
  # that contains a space, and the guard would then be silently inert. Twenty
  # are offered, not one, so a candidate that is not a readable regular file
  # does not hide the ledger behind it.
  _cl_list="$(ls -1t /var/tmp/bezel-scratch/*/claims.tsv 2>/dev/null | head -20)"
  while IFS= read -r _cl; do
    [ -n "$_cl" ] && _ledger_cands+=("$_cl")
  done <<< "$_cl_list"
fi
for _c in "${_ledger_cands[@]}"; do
  if _ledger_ok "$_c"; then
    CLAIMS_FILE="$_c"; break
  elif [ -e "$_c" ]; then
    [ -n "$CLAIMS_BAD" ] || CLAIMS_BAD="the claims ledger '$_c' is not a readable file"
  fi
done
LIVE_CLAIMED=()        # raw AND canonical form of every live-claimed worktree
LIVE_CLAIMED_BASES=()  # their basenames: the lane build trees are keyed by name
_claimed_wts=()
if [ -n "$CLAIMS_FILE" ]; then
  if [ -n "$CLAIMS_BAD" ]; then
    echo "[gc] claims ledger: $CLAIMS_BAD — using $CLAIMS_FILE instead"
  fi
  # fix #10313: the ledger must DECODE before any row is trusted. awk reads
  # BYTES and exits 0 on any byte sequence, so the exit status below is
  # evidence that the ledger was READ, never that it DECODES — an undecodable
  # ledger was parsed anyway, and one corrupt byte in the worktree column
  # mangled the protected path until the guard read "no live lane claims it"
  # and --apply DELETED a live lane's tree. An undecodable ledger is
  # UNUSABLE: the same state, and the same refusal, as one that could not be
  # read at all (fix #10302). A MISSING ledger is untouched by this — it never
  # reaches here, so the pre-#4668 behaviour for absence still holds.
  if ! ledger_decodes "$CLAIMS_FILE"; then
    CLAIMS_OK=0
    CLAIMS_BAD="the claims ledger '$CLAIMS_FILE' is not valid UTF-8 (it does not decode)"
  elif ! ledger_nul_free "$CLAIMS_FILE"; then
    # fix #10318: a NUL is valid UTF-8, so the decode guard above accepts it by
    # design, and bash's command substitution below DROPS it — the claimed path
    # the guard sees is then not the path the ledger names, and --apply deletes
    # a live lane's tree. UNUSABLE, exactly as an undecodable ledger is
    # (fix #10313) and as one that could not be read at all is (fix #10302):
    # the liveness evidence is UNKNOWN, so every scope that depends on it reaps
    # NOTHING. See ledger_nul_free for the measured mechanism.
    CLAIMS_OK=0
    CLAIMS_BAD="the claims ledger '$CLAIMS_FILE' contains a NUL byte (the shell cannot carry one, so a claimed path would be silently shortened)"
  elif ! ledger_rows_wellformed "$CLAIMS_FILE"; then
    # fix #10330: an LF is valid UTF-8 and is not a NUL, so both guards above
    # accept it by design — and it is awk's RECORD SEPARATOR, so the parse
    # program below silently splits the row: the claim is dropped (a FALSE
    # "0 live claim(s)") or the guard is handed a fabricated path, and
    # --apply DELETES a live lane's tree with nothing on stderr. UNUSABLE,
    # exactly as an undecodable ledger is (fix #10313), as one containing a
    # NUL is (fix #10318) and as one that could not be read at all is
    # (fix #10302): the liveness evidence is UNKNOWN, so every scope that
    # depends on it reaps NOTHING. See ledger_rows_wellformed for the measured
    # mechanism and for why the row-shape rule cannot lose a valid shape.
    CLAIMS_OK=0
    CLAIMS_BAD="the claims ledger '$CLAIMS_FILE' has a row the parse cannot carry (an embedded newline or a stray tab splits a row, so a live claim is silently dropped)"
  elif ! ledger_width_anchored "$CLAIMS_FILE"; then
    # fix #10340: the row-shape guard above takes the expected field count from
    # RECORD 1, so a headerless ledger whose first record carries an inserted
    # TAB makes the rule ADAPT to the corruption: `ref` becomes eight, and the
    # last (only) record is exempt, so nothing refuses. The parse then reads
    # `$4` out of the wrong column — the guard is handed a FABRICATED path, the
    # ledger line still reads "1 live claim(s)", the summary reads `claimed=0`,
    # stderr is empty — and --apply DELETES the worktree of a lane that is
    # demonstrably live. UNUSABLE, exactly as an undecodable ledger is (fix
    # #10313), as one containing a NUL is (fix #10318), as one with a row the
    # parse cannot carry is (fix #10330) and as one that could not be read at
    # all is (fix #10302): the liveness evidence is UNKNOWN, so every scope
    # that depends on it reaps NOTHING. The expected width is a property of the
    # FORMAT (seven columns), so no record can adapt it. See
    # ledger_width_anchored for the measured mechanism.
    CLAIMS_OK=0
    CLAIMS_BAD="the claims ledger '$CLAIMS_FILE' has a row that is not seven columns wide (a stray tab in a row makes the parse read the wrong columns, so a live claim is silently dropped)"
  else
    # awk's EXIT STATUS is the evidence that the ledger was READ: a ledger that
    # cannot be read must not read as an empty one.
    _claims_out="$(awk -F'\t' '
        $1 != "issue" { st[$2 SUBSEP $1] = $NF; wt[$2 SUBSEP $1] = $4 }
        END { for (k in st) if (st[k] ~ /^live/ && wt[k] != "") print wt[k] }' "$CLAIMS_FILE" 2>/dev/null)"
    _claims_rc=$?
    if [ "$_claims_rc" != 0 ]; then
      CLAIMS_OK=0
      CLAIMS_BAD="the claims ledger '$CLAIMS_FILE' could not be read (awk exited $_claims_rc)"
    else
      [ -n "$_claims_out" ] && mapfile -t _claimed_wts <<< "$_claims_out"
      for _p in "${_claimed_wts[@]}"; do
        [ -n "$_p" ] || continue
        _pc="$(canon "$_p")"
        LIVE_CLAIMED+=("$_p" "$_pc")
        # fix #10298: BOTH basenames, the way LIVE_CLAIMED holds both paths. The
        # lane-build tree is keyed on the CANONICAL worktree path — lane_setup.sh
        # digests `git rev-parse --show-toplevel`, which resolves every symlink —
        # so a claim that names the worktree through a SYMLINK (a pool path, a
        # per-lane symlink) spells a basename that is not the one the tree carries.
        # Keying on the spelled basename alone let the guard miss, and the tree of
        # a lane that was demonstrably live was reaped. The canonical basename is
        # the one lane_setup.sh used.
        LIVE_CLAIMED_BASES+=("$(basename "$_p")" "$(basename "$_pc")")
      done
      echo "[gc] claims ledger $CLAIMS_FILE: ${#_claimed_wts[@]} live claim(s)"
    fi
  fi
elif [ -n "$CLAIMS_BAD" ]; then
  # MALFORMED: the ledger path exists but is not a readable regular file.
  CLAIMS_OK=0
else
  echo "[gc] claims ledger: none found (a live lane's worktree is then protected only by a process cwd in it)"
fi
if [ "$CLAIMS_OK" = 0 ]; then
  echo "gc: $CLAIMS_BAD — the live-claim guards cannot be honoured: every scope that depends on them reaps NOTHING" >&2
  echo "[gc] claims ledger: UNUSABLE — refusing to reap with the live-lane evidence disabled"
fi
# claimed_by_live_lane <path>… — true when a live lane claims one of these.
# The candidate may be the claimed path itself or lie beneath it (a worktree
# nested under a claimed one); the claimed path must never be a PREFIX of the
# candidate, or a lane named "wt" would protect "wt2".
claimed_by_live_lane() {
  local p c
  for p in "$@"; do
    [ -n "$p" ] || continue
    for c in "${LIVE_CLAIMED[@]}"; do
      [ -n "$c" ] || continue
      if [ "$p" = "$c" ] || in_tree "$p" "$c"; then return 0; fi
    done
  done
  return 1
}

# ── the KERNEL's " (deleted)" marker ───────────────────────────────────────
# fix #10343: `readlink /proc/<pid>/exe` prints " (deleted)" when the inode it
# names has been unlinked: the path it prints is NOT the path of any file
# any more.  A path that GENUINELY ends in " (deleted)" is spelled EXACTLY the
# same way, and the old `sed 's/ (deleted)$//'` stripped BOTH -- so the live
# list could name a path no process is running.
#
# MEASURED (a throwaway repo, DRY RUN -- --apply was never given): a live
# executable whose REAL name is "build (deleted)", sitting NEXT TO a build
# tree, put "<wt>/build" in the live list -- which is the build DIRECTORY's
# path, spelled by the strip -- and the guard compares for EQUALITY, so the
# build tree was read as IN USE:
#
#   [gc] KEEP build/ (a live process runs from or is cwd'd in it): <wt>
#
# and was never reaped, although nothing ran from it.  That is a fail-CLOSED
# over-keep, not the fail-OPEN the issue framed: a needle is a DIRECTORY path
# and a live executable's path can only EQUAL a directory path when the file
# there was unlinked and a directory took its place -- and in THAT case the
# kernel's marker is exactly what has to be stripped.  MEASURED over the two
# shapes (a real " (deleted)" name and the kernel's marker): the base gives
# both the SAME verdict, so the base cannot tell them apart at all.
#
# THE INODE TELLS THEM APART.  The kernel only ever marks an inode that has
# NO NAME (its directory entry is gone), so a file AT the marked path is a
# DIFFERENT file -- and the marker is the kernel's.  The suffix is REAL only
# when the file at the marked path IS the inode this very process is running.
# MEASURED: with a live executable named "build (deleted)" the inode at the
# marked path IS the running inode; with the kernel's marker it is not (the
# marked path does not exist at all, or holds another file -- e.g. one
# recreated at that name after the unlink, which the inode comparison rejects
# and a mere existence test would not).
#
# The kernel's marker is STILL stripped: the live list keeps naming the true
# path of an unlinked binary, so a build tree a live process was run from is
# still recognised as IN USE.  MEASURED: a build tree whose executable was
# unlinked is kept in the base and in this fix alike.
live_exe_paths() {
  local raw p r l ino_l ino_p
  # ONE bulk read: the common case is that no executable carries the marker,
  # and then the bulk read IS the answer (byte for byte what the base read).
  raw="$(readlink /proc/[0-9]*/exe 2>/dev/null)"
  if ! printf '%s\n' "$raw" | grep -q ' (deleted)$'; then
    if [ -n "$raw" ]; then printf '%s\n' "$raw" | sort -u; fi
    return 0
  fi
  # A marker is present, so every marked path is resolved against the inode
  # it names.  This is the rare path, and it is the only one that pays for a
  # per-process read.
  for l in /proc/[0-9]*/exe; do
    p="$(readlink "$l" 2>/dev/null)" || continue
    [ -n "$p" ] || continue
    # the marker is the TRAILING " (deleted)" -- as the base's `sed` anchored
    # it, and as the kernel appends it
    if [ "${p% (deleted)}" = "$p" ]; then
      printf '%s\n' "$p"
      continue
    fi
    r="${p% (deleted)}"
    ino_l="$(stat -L -c '%d:%i' -- "$l" 2>/dev/null)"
    ino_p="$(stat -L -c '%d:%i' -- "$p" 2>/dev/null)"
    # the suffix is REAL iff the marked path holds the RUNNING inode;
    # otherwise it is the kernel's marker and the true path is <r>
    if [ -n "$ino_l" ] && [ "$ino_l" = "$ino_p" ]; then
      : # the marked path IS the running inode: the suffix is REAL
    else
      p="$r"
    fi
    printf '%s\n' "$p"
  done | sort -u
}

# One pass over /proc for every live process's cwd, and for every live
# executable. Used by the worktree reaper and by the shard-log reaper to spot a
# tree a process is actually using. Scanned once and cached: both scopes need
# it and a second pass over /proc is pure cost.
LIVE_SCAN_DONE=0; LIVE_CWDS=""; LIVE_EXES=""
live_scan() {
  [ "$LIVE_SCAN_DONE" = 1 ] && return 0
  LIVE_SCAN_DONE=1
  LIVE_CWDS="$(readlink /proc/[0-9]*/cwd 2>/dev/null | sort -u)"
  LIVE_EXES="$(live_exe_paths)"
}

# ── worktrees ────────────────────────────────────────────────────────────
N_SEEN=0 N_REAP_MAIN=0 N_REAP_STG=0 N_BUILDONLY=0 N_KEEPBR=0 N_PRUNABLE=0
N_PROT=0 N_INUSE=0 N_ACTIVE=0 N_WIP=0 N_UNTR=0 N_UNM=0 N_NOBUILD=0 N_CLAIMED=0
if [ "$DO_WT" = 1 ] && [ "$WT_OK" = 1 ] && [ "$CLAIMS_OK" = 1 ]; then
  git -C "$REPO_ROOT" fetch -q origin main 2>/dev/null || true  # best-effort freshen
  HAVE_MAIN=0
  git -C "$REPO_ROOT" rev-parse -q --verify 'origin/main^{commit}' >/dev/null 2>&1 && HAVE_MAIN=1
  # Patch-ids of every non-merge commit in REF that origin/main does not have:
  # computed ONCE, then each worktree's own commits are looked up in it.
  STAGING_PIDS=""
  if [ -n "$STAGING_REF" ]; then
    if ! git -C "$REPO_ROOT" rev-parse -q --verify "$STAGING_REF^{commit}" >/dev/null 2>&1; then
      echo "gc: --staging-ref '$STAGING_REF' does not name a commit" >&2; exit 2
    fi
    _rng=("$STAGING_REF"); [ "$HAVE_MAIN" = 1 ] && _rng+=("^origin/main")
    STAGING_PIDS="$(git -C "$REPO_ROOT" log -p --no-merges --no-color --no-ext-diff "${_rng[@]}" 2>/dev/null |
                    git -C "$REPO_ROOT" patch-id --stable | cut -d' ' -f1 | sort -u)"
    echo "[gc] staging ref $STAGING_REF: $(printf '%s' "$STAGING_PIDS" | grep -c .) patch-id(s) beyond origin/main"
  fi

  # The PROTECTED set (see the header), canonicalised once.
  P_MAIN="$(canon "$MAIN")"; P_CUR="$(canon "$CUR")"
  # fix #10380: read the worktree RECORDS, not the LINES: a path carrying a
  # NEWLINE is one field, so the PROTECTED set holds the WHOLE path and the
  # worktree loop below spells it the SAME way -- the equality comparison
  # between them still matches, and the lock still holds.
  wt_records
  P_LOCKED=()
  for l in "${WT_LOCKED[@]}"; do P_LOCKED+=("$(canon "$l")"); done
  P_FILE=()
  if [ -n "$PROTECT_FILE" ]; then
    while IFS= read -r l || [ -n "$l" ]; do
      # fix #10346: a protected path must never be SHORTENED. Two readings of
      # a line are protected, not one: the LEGACY reading (a '#' starts a
      # comment, blanks are trimmed) — what every earlier revision protected —
      # AND the line VERBATIM. The legacy reading alone truncates a path that
      # carries a '#' or a trailing blank to a prefix that matches no worktree,
      # so the tree the operator explicitly asked to spare is REAPED, with an
      # empty stderr (MEASURED: a worktree named `with#hash` listed in the
      # protect file was reaped by --apply, exit 0, stderr 0 bytes). The file
      # cannot tell a '#' inside a path from a '#' that starts a comment, so
      # BOTH readings are kept: the union cannot LOSE a protection (every
      # legacy reading is still protected) and can only keep one tree more
      # than the operator asked for — the safe direction.
      #
      # A line whose first non-blank byte is '#' still names NO path (its
      # legacy reading is empty), so a protect path that STARTS with '#' is
      # not honoured. Such a path is necessarily RELATIVE (an absolute path
      # starts with '/'), and a relative protect path is resolved against the
      # reaper's own CWD.
      _pf_legacy="${l%%#*}"
      _pf_legacy="$(printf '%s' "$_pf_legacy" | sed 's/^[[:space:]]*//; s/[[:space:]]*$//')"
      [ -n "$_pf_legacy" ] || continue
      P_FILE+=("$(canon "$_pf_legacy")")
      [ "$_pf_legacy" != "$l" ] && P_FILE+=("$(canon "$l")")
    done < "$PROTECT_FILE"
    echo "[gc] --protect $PROTECT_FILE: ${#P_FILE[@]} path(s)"
  fi
  # Every live process's cwd and executable, in ONE pass over /proc (cached in
  # live_scan): used below to spot a worktree some process is actually sitting
  # in, and a binary running out of its build/. Cheap; done once, not per-wt.
  live_scan; live_cwds="$LIVE_CWDS"; live_exes="$LIVE_EXES"

  # landed_in <wt> — prints `main`, `staging` or nothing (= not landed).
  # main: `git cherry` marks '+' for not-yet-in-main, '-' for already-there.
  # If cherry itself fails (origin/main unknown), treat as unmerged so we never
  # reap unverified. NB grep -c exits 1 on zero matches but still prints "0",
  # so it is captured directly (no `|| echo 1`, which would corrupt the count).
  landed_in() {
    local wt="$1" out plus n c pid
    if out="$(git -C "$wt" cherry origin/main HEAD 2>/dev/null)"; then
      [ "$(printf '%s' "$out" | grep -c '^+')" = 0 ] && { echo main; return; }
    fi
    [ -n "$STAGING_REF" ] || return 0
    # staging: the commits on this worktree that are in neither REF nor
    # origin/main by reachability must each match a REF patch-id. A merge has
    # no patch-id and an empty commit prints none: both count as not landed.
    local excl=("^$STAGING_REF"); [ "$HAVE_MAIN" = 1 ] && excl+=("^origin/main")
    [ "$(git -C "$wt" rev-list --merges --count HEAD "${excl[@]}" 2>/dev/null || echo 1)" = 0 ] || return 0
    local shas; shas="$(git -C "$wt" rev-list --no-merges HEAD "${excl[@]}" 2>/dev/null)" || return 0
    plus="$(printf '%s\n' "$out" | sed -n 's/^+ //p')"   # empty when cherry failed
    declare -A PID_OF=()
    while read -r pid c; do [ -n "$c" ] && PID_OF[$c]="$pid"; done < <(
      [ -n "$shas" ] && git -C "$wt" log -p --no-merges --no-color --no-ext-diff --no-walk=unsorted $shas 2>/dev/null |
        git -C "$wt" patch-id --stable)
    n=0
    for c in $shas; do
      # in origin/main by patch-id already (cherry printed it with '-')
      if [ "$HAVE_MAIN" = 1 ] && [ -n "$out" ] && ! printf '%s\n' "$plus" | grep -qxF "$c"; then continue; fi
      pid="${PID_OF[$c]:-}"
      if [ -n "$pid" ] && printf '%s\n' "$STAGING_PIDS" | grep -qxF "$pid"; then continue; fi
      n=$((n+1))
    done
    [ "$n" = 0 ] && echo staging
    return 0
  }
  # build_target <wt> — the build tree --idle-builds may delete, or nothing.
  # Only a CONFIGURED tree (CMakeCache.txt) is recognised; an unrecognised
  # directory is never deleted, whatever its name. A SYMLINKED build/ is never
  # followed: its target may be shared with another (live) worktree, and a
  # backref check cannot prove it is not (r39-rev-reaper IB2).
  build_target() {
    local b="$1/build"
    [ -L "$b" ] && return 0
    if [ -d "$b" ] && [ -e "$b/CMakeCache.txt" ]; then
      printf '%s\n' "$b"
    fi
  }
  # drop_build <wt> <why> — --idle-builds: delete only build/, keep everything else.
  drop_build() {
    local wt="$1" why="$2" t
    t="$(build_target "$wt")"
    if [ -L "$wt/build" ]; then
      echo "[gc] KEEP build/ (a symlink — never followed): $wt"; return 0
    fi
    if [ -z "$t" ]; then N_NOBUILD=$((N_NOBUILD+1)); return 0; fi
    # In use: some live process is cwd'd in it or is RUNNING a binary from it.
    # fix #10337: the needle reaches awk through ENVIRON, NEVER through `-v`.
    # `awk -v var=value` PROCESSES ESCAPE SEQUENCES in value (gawk 5.4.1,
    # measured): a path holding `\t`, `\n`, `\b`, `\f`, `\r`, `\v`, `\a`, `\\`,
    # an octal `\ddd` or a hex `\xHH` is REWRITTEN before the comparison, and so
    # is an UNKNOWN escape (`\q` -> `q`, with a warning). Only a backslash in
    # the LAST byte survives. The guard then MISSES, and --apply deletes a tree
    # a live process is inside — silently for every recognised escape. ENVIRON
    # carries the bytes exactly (measured), and needs no extra fd; see the note
    # above the worktree IN-USE guard for the whole rule.
    #
    # fix #10380: the same FIRST-LINE needle as the worktree IN-USE guard --
    # the live list is line-oriented, so a path carrying a NEWLINE is split
    # across two lines there, and the needle must be compared the same way
    # or this guard would MISS a live process sitting in the build tree.
    _t1="$(canon "$t")"; _t1="${_t1%%$'\n'*}"
    if printf '%s\n' "$live_cwds" "$live_exes" |
         GC_NEEDLE="$_t1" awk \
           'BEGIN { w = ENVIRON["GC_NEEDLE"] } $0==w || index($0, w"/")==1 {f=1} END{exit !f}'; then
      echo "[gc] KEEP build/ (a live process runs from or is cwd'd in it): $wt"; return 0
    fi
    if [ "$idle_min" != 0 ] && [ -n "$(find "$t" -newermt "-${idle_min} minutes" -print -quit 2>/dev/null)" ]; then
      echo "[gc] KEEP build/ (written within ${idle_min}m): $wt"; return 0
    fi
    N_BUILDONLY=$((N_BUILDONLY+1))
    reclaim "$t"
    tag "delete idle build/ of KEPT worktree $wt ($why) -> $t ($RC) [branch + WIP kept]"
    [ "$APPLY" = 1 ] && rm -rf -- "$t"
  }
  # backstop <wt> <br> — before a worktree goes, every commit that would become
  # unreachable gets a keep/ branch: a detached HEAD that no ref contains, and
  # every commit reachable ONLY from the worktree's own HEAD reflog (which is
  # per-worktree and is deleted with it — a detached lane that committed and
  # then switched away, or an amended-away commit). One branch per independent
  # tip, keep/<basename>-<sha8>. Returns non-zero (= KEEP the worktree) if a
  # branch cannot be made or the reachability check itself fails.
  backstop() {
    local wt="$1" br="$2" h kb t o
    local -a tips=() refl=() rorph=()
    h="$(git -C "$wt" rev-parse -q --verify HEAD 2>/dev/null)" || return 1
    if [ "$br" = DETACHED ] &&
       [ -z "$(git -C "$REPO_ROOT" for-each-ref --contains "$h" --count=1 refs/heads refs/remotes refs/tags 2>/dev/null)" ]; then
      tips+=("$h")
    fi
    mapfile -t refl < <(git -C "$wt" log -g --format=%H HEAD 2>/dev/null | sort -u)
    if [ "${#refl[@]}" -gt 0 ]; then
      # commits in the reflog's history that no ref (nor the HEAD backed above) reaches
      o="$(git -C "$REPO_ROOT" rev-list --ignore-missing "${refl[@]}" --not --branches --remotes --tags "$h" 2>/dev/null)" || {
        echo "[gc] KEEP (could not check its HEAD reflog for unreachable commits): $wt"; return 1; }
      if [ -n "$o" ]; then
        # the reflog entries among them; their independent set covers every one
        mapfile -t rorph < <(printf '%s\n' "${refl[@]}" | grep -Fxf <(printf '%s\n' "$o"))
        o="$(git -C "$REPO_ROOT" merge-base --independent "${rorph[@]}" 2>/dev/null)" || {
          echo "[gc] KEEP (could not reduce its reflog-only commits): $wt"; return 1; }
        while read -r t; do [ -n "$t" ] && tips+=("$t"); done <<< "$o"
      fi
    fi
    for t in "${tips[@]}"; do
      kb="keep/$(basename "$wt")-${t:0:8}"
      N_KEEPBR=$((N_KEEPBR+1))
      if [ "$t" = "$h" ]; then tag "back detached HEAD ${t:0:12} of $wt with branch $kb"
      else tag "back reflog-only commit ${t:0:12} of $wt with branch $kb"; fi
      [ "$APPLY" = 1 ] || continue
      if git -C "$REPO_ROOT" rev-parse -q --verify "refs/heads/$kb" >/dev/null 2>&1; then
        [ "$(git -C "$REPO_ROOT" rev-parse "refs/heads/$kb")" = "$t" ] && continue
        echo "[gc] KEEP ($kb exists and points elsewhere — refusing to drop an unbacked commit): $wt"; return 1
      fi
      git -C "$REPO_ROOT" branch "$kb" "$t" || { echo "[gc] KEEP (could not create $kb): $wt"; return 1; }
    done
    return 0
  }
  # keep_wt <wt> <why> — a KEPT worktree; --idle-builds may drop its build/.
  keep_wt() {
    local wt="$1" why="$2"
    [ "$IDLE_BUILDS" = 1 ] && drop_build "$wt" "$why"
    return 0
  }

  # fix #10380: the worktree list is read as RECORDS, so a path carrying a
  # NEWLINE is spelled WHOLE -- the base truncated it to its first line, and
  # the truncated name does not exist on disk, so the tree was reported
  # PRUNABLE ("directory gone") when its directory was present.
  wt_records
  for wt in "${WT_ALL[@]}"; do
    [ -n "$wt" ] || continue
    N_SEEN=$((N_SEEN+1))
    cw="$(canon "$wt")"
    # ── PROTECTED (never touched, build/ included) ───────────────────────────
    if [ "$cw" = "$P_MAIN" ] || [ "$cw" = "$P_CUR" ]; then N_PROT=$((N_PROT+1)); continue; fi
    _l=0; for p in "${P_LOCKED[@]}"; do [ "$cw" = "$p" ] && { _l=1; break; }; done
    [ "$_l" = 1 ] && { N_PROT=$((N_PROT+1)); continue; }
    if [ ! -d "$wt" ]; then
      N_PRUNABLE=$((N_PRUNABLE+1)); echo "[gc] PRUNABLE (directory gone; \`git worktree prune\` drops it): $wt"; continue
    fi
    _p=""; for p in "${P_FILE[@]}"; do
      if in_tree "$cw" "$p" || in_tree "$p" "$cw"; then _p="$p"; break; fi
    done
    if [ -n "$_p" ]; then
      N_PROT=$((N_PROT+1)); echo "[gc] KEEP (PROTECTED by --protect: $_p): $wt"; continue
    fi
    # ── CLAIMED (never touched, build/ included) ──────────────────────────────
    # fix #4668. A live lane's worktree was reaped mid-run: its lane was doing
    # read-only analysis, so it made no git call for hours, and the index-mtime
    # guard below read that as "finished". The claims ledger says the lane is
    # LIVE, and that is the evidence the reaper must use — the dispatcher knows
    # which worktrees are in use; the reaper does not have to guess.
    #
    # This guard sits ahead of every other one because it is the only one that
    # is DECLARED rather than inferred: it is also the only one that covers a
    # lane sitting between tool calls (no process cwd'd in it, no git call).
    if claimed_by_live_lane "$cw" "$wt"; then
      N_CLAIMED=$((N_CLAIMED+1)); echo "[gc] KEEP (a LIVE lane claims it): $wt"; continue
    fi
    # ── IN-USE guards ───────────────────────────────────────────────────────
    # A REUSED warm-pool worktree (/mnt/fast/worktrees/<name>) becomes "landed"
    # the instant its batch is pushed — which is exactly when the next lane is
    # starting work in it. Since gate_and_push.sh runs this script with --apply
    # after every successful push, the WIP + unmerged guards alone would delete
    # a live lane's tree mid-run (a 2026-07-30 dry-run offered to reap all four
    # pool worktrees while four lanes were working in them). A freshly-created
    # pool worktree at origin/main has NO commits and NO dirty files, so it
    # passes both existing guards; only these two catch it.
    #
    # (1) Some live process is cwd'd inside it (its top or any directory
    #     beneath it). Uses cwd rather than cmdline matching, which is
    #     unreliable — a build under dev_heavy.sh does not carry the worktree
    #     path in its argv. String prefix, not regex, so paths containing regex
    #     metacharacters are safe.
    #
    #     fix #10337: "string prefix, not regex" is NOT sufficient — the needles
    #     used to arrive through `awk -v`, which is not a string assignment but
    #     an ESCAPE-PROCESSED one, so a path containing a backslash was rewritten
    #     before the comparison and this guard silently missed: MEASURED, a
    #     worktree named `lane-a\tb` with a live process cwd'd inside it was
    #     REAPED by --apply with `in-use=0` and an EMPTY stderr. A path is
    #     compared as BYTES: every needle below goes through ENVIRON, which
    #     carries them unchanged (gawk 5.4.1, measured). `-v` is fine for the
    #     numeric `human_k` argument and nowhere else in this script.
    #
    # fix #10380: the live-cwd list is LINE-ORIENTED (`readlink /proc/*/cwd |
    # sort -u`), so a cwd carrying a NEWLINE is SPLIT across two lines, while
    # the path handed to this guard is now byte-exact.  A needle that carries
    # a newline can then never equal a line, and this guard would MISS a live
    # process -- a fail-OPEN on the guard that decides whether a tree a
    # process is sitting in is deleted.  The needle is therefore compared BY
    # ITS FIRST LINE, which is what the BASE compared (the base's needle was
    # truncated to the first line by the same line-oriented read).  A path
    # WITHOUT a newline is its own first line, so the comparison is
    # byte-identical to the base's for every ordinary path.
    _cw1="${cw%%$'\n'*}"; _wt1="${wt%%$'\n'*}"
    if printf '%s\n' "$live_cwds" |
         GC_NEEDLE="$_cw1" GC_NEEDLE2="$_wt1" awk \
           'BEGIN { w = ENVIRON["GC_NEEDLE"]; w2 = ENVIRON["GC_NEEDLE2"] }
            $0==w || index($0, w"/")==1 || $0==w2 || index($0, w2"/")==1 {f=1} END{exit !f}'; then
      N_INUSE=$((N_INUSE+1)); echo "[gc] KEEP (IN USE: a live process is cwd'd inside it): $wt"; continue
    fi
    # (2) Recently active. (1) alone is not sufficient: a lane sitting between
    #     tool calls has no live process in its tree at that instant. The git
    #     index is touched by checkout/commit/status, so its mtime tracks lane
    #     activity. Conservative by design — a finished worktree is merely
    #     reaped one cycle later. Override with BEZEL_GC_WT_IDLE_MIN=0. An
    #     ACTIVE worktree is not touched at all — --idle-builds included.
    if [ "$idle_min" != 0 ]; then
      _idx="$(git -C "$wt" rev-parse --git-dir 2>/dev/null || echo /nonexistent)/index"
      # A worktree with NO index has nothing that can be fresh, so that is NOT
      # a failed probe — treating it as one would keep the tree for ever. When
      # the index IS there, find's exit status decides: a probe that could not
      # be run must not be read as "no recent activity", because that is how an
      # ACTIVE worktree gets reaped (measured 2026-12-04: a malformed window
      # reaped a worktree whose index had just been touched).
      _rc=1
      if [ -e "$_idx" ]; then
        _rc=0; find_probe "$_idx" -newermt "-${idle_min} minutes" || _rc=$?
      fi
      if [ "$_rc" = 2 ]; then
        N_ACTIVE=$((N_ACTIVE+1)); echo "[gc] KEEP (the activity probe FAILED — refusing to guess): $wt"; continue
      fi
      if [ "$_rc" = 0 ]; then
        N_ACTIVE=$((N_ACTIVE+1)); echo "[gc] KEEP (active within ${idle_min}m): $wt"; continue
      fi
    fi
    br="$(git -C "$wt" symbolic-ref --short HEAD 2>/dev/null || echo DETACHED)"
    # ── KEPT: WIP, untracked files, unmerged ────────────────────────────────
    # A FAILING `git status` (a corrupt index, say) proves nothing about WIP,
    # so it keeps the tree rather than reading as "clean" (r39-rev-reaper G3).
    if ! _st="$(git -C "$wt" status --porcelain 2>/dev/null)"; then
      N_WIP=$((N_WIP+1)); echo "[gc] KEEP (git status failed — WIP unknown): $wt"; continue
    fi
    if printf '%s\n' "$_st" | grep -q '^[^?]'; then
      N_WIP=$((N_WIP+1)); echo "[gc] KEEP (WIP, uncommitted): $wt"; keep_wt "$wt" WIP; continue
    fi
    # Untracked (not ignored) files are WIP too — a new test a lane has not
    # `git add`ed yet. `worktree remove --force` would delete them.
    if printf '%s\n' "$_st" | grep -q '^??'; then
      N_UNTR=$((N_UNTR+1)); echo "[gc] KEEP (untracked files): $wt"; keep_wt "$wt" untracked; continue
    fi
    where="$(landed_in "$wt")"
    if [ -z "$where" ]; then
      N_UNM=$((N_UNM+1))
      if [ "$LANDED_ONLY" = 0 ]; then
        echo "[gc] KEEP (unmerged: commit(s) in neither origin/main${STAGING_REF:+ nor $STAGING_REF}): $wt ($br)"
      fi
      keep_wt "$wt" unmerged; continue
    fi
    backstop "$wt" "$br" || continue
    if [ "$where" = main ]; then N_REAP_MAIN=$((N_REAP_MAIN+1)); else N_REAP_STG=$((N_REAP_STG+1)); fi
    if [ "$where" = main ]; then _in="origin/main"; else _in="$STAGING_REF by patch-id (whitespace-insensitive)"; fi
    reclaim "$wt"
    if [ "$br" = DETACHED ]; then _br="detached HEAD; a ref keeps its commit"; else _br="branch $br kept"; fi
    tag "reap landed worktree $wt  [$_br; landed in $_in] ($RC)"
    [ "$APPLY" = 1 ] && git -C "$REPO_ROOT" worktree remove --force "$wt"
  done
  [ "$APPLY" = 1 ] && git -C "$REPO_ROOT" worktree prune
elif [ "$DO_WT" = 1 ] && [ "$CLAIMS_OK" = 0 ]; then
  # The claims ledger could not be read, so the live-claim guard cannot be
  # evaluated: reaping would delete the tree of a lane that is live.
  refuse_scope_claims "worktrees"
elif [ "$DO_WT" = 1 ]; then
  # The idle window could not be validated, so the "active within Nm" guard
  # could not be honoured: reaping would delete worktrees a lane is using.
  refuse_scope "$WT_BAD" "a bare non-negative integer of minutes" "worktrees"
fi

# ── stale ASan build trees (keep this repo's canonical one) ───────────────
if [ "$DO_BUILDS" = 1 ] && [ "$BUILDS_OK" = 1 ] && [ "$CLAIMS_OK" = 1 ]; then
  # ---------------------------------------------------------------------------
  # fix #3005: REAP ORPHANED LANE BUILD TREES on the fast disk.
  #
  # scripts/lane_setup.sh symlinks a lane worktree's build/ out to
  # /mnt/fast/lane-builds/<name>. `git worktree remove` then deletes only the
  # SYMLINK and orphans the tree. Nothing reaped these: before this block,
  # `grep -c lane-builds scripts/gc_scratch.sh` was 0. Measured 2026-08-08:
  # 68 GB across 54 orphans in four days (~17 GB/day), cleared by hand, having
  # taken /mnt/fast to 92% full. CLAUDE.md meanwhile asserted the invariant that
  # says this cannot happen — which is why nobody was watching the directory.
  #
  # ⚠ THE GUARDS ARE THE LOAD-BEARING PART. This project's own history records
  # gc_scratch's liveness guard once being one commit away from reaping THREE
  # ACTIVE worktrees. A tree is reaped only when ALL of these hold:
  #   (0) no LIVE lane claims the worktree it belongs to, AND
  #   (1) its basename is no longer a registered git worktree, AND
  #   (2) no live process has its cwd inside the tree, AND
  #   (3) it is older than the age floor, AND
  #   (4) it looks like a build tree (CMakeCache.txt present).
  # (4) means an unrecognised directory is never deleted, whatever its name.
  #
  # fix #2919 added (0), the same live-lane guard the worktree scope carries
  # (fix #4668): the tree is keyed by its worktree's basename, and the claims
  # ledger says which worktrees are in use. Without it, (1) and (1b) are the
  # only liveness evidence, and both are blind to a lane working in a
  # worktree of ANOTHER repo — the real root has two such trees.
  #
  # ⚠ DO NOT substitute a shallow mtime probe for (2). Every build tree here is
  # **Unix Makefiles**, not Ninja, and writes objects at depth 4-5 — a
  # `-maxdepth 2` mtime check reports "idle" for a lane that is actively
  # compiling. That mistake was proposed and measured wrong.
  LB_ROOT="${BEZEL_LANE_BUILD_ROOT:-/mnt/fast/lane-builds}"
  # The mountpoint check applies to the DEFAULT root only: it exists so an
  # unmounted NVMe cannot make us reap a shadow directory on the slow disk
  # (#3008). An explicitly-overridden root is the caller's business, and
  # requiring a mountpoint there would make this block untestable.
  LB_MOUNT_OK=1
  if [ -z "${BEZEL_LANE_BUILD_ROOT:-}" ]; then
    mountpoint -q "$(dirname "$LB_ROOT")" 2>/dev/null || LB_MOUNT_OK=0
  fi
  if [ -d "$LB_ROOT" ] && [ "$LB_MOUNT_OK" = 1 ]; then
    # fix #3213: lane_setup.sh now names the tree `<basename>-<8-hex path
    # digest>`, because two worktrees sharing a basename used to share ONE build
    # tree and clobber each other's binaries mid-run. Match BOTH spellings: the
    # digest form for anything created since, and the bare basename so trees
    # predating the change are still recognised as live rather than reaped out
    # from under a running lane. Computed in bash, not inside awk — the awk form
    # needs four levels of nested quoting to shell out for cksum, which is a
    # cost with no benefit here.
    # fix #10342: TWO byte-losing steps sat between git's porcelain record and
    # guard (1), and a worktree path with a SPACE went through both.
    #
    # (a) `awk '{print $2}'` splits the record on WHITESPACE, so a path with a
    #     space was truncated at the first one. The porcelain record's keyword
    #     is a FIXED 9-byte `worktree `, so `substr($0,10)` takes everything
    #     after it with no field splitting at all — the idiom this script
    #     already uses for the same git output at the P_LOCKED read and at the
    #     worktree loop. Measured on real porcelain (gawk 5.4.1): `$2` truncates
    #     a space, a tab, a leading space and a trailing space; `substr($0,10)`
    #     returns all four byte-exactly, in `LC_ALL=C` AND `en_US.UTF-8`, and
    #     for an invalid-UTF-8 path (gawk warns, the bytes still arrive).
    #     `git worktree list --porcelain` does NOT quote paths, so nothing else
    #     has to be undone.
    #
    # (b) `read -r` with the DEFAULT IFS strips leading and trailing IFS
    #     whitespace from the line, so a path ENDING in a space still arrived
    #     one byte short even with (a) fixed — and `lane_setup.sh` digests the
    #     FULL canonical path, so the digest differed from the tree name on
    #     disk. `IFS= read -r` carries the line verbatim.
    #
    # Both derive the SAME string guard (1) compares against, and both derive it
    # from the full path: with either one left in place a REGISTERED worktree's
    # lane-build tree was reaped, silently (empty stderr, rc 0 — measured).
    # Nothing is refused: the path on disk is exactly the string held here, so
    # the exact comparison is lossless and a refusal would be a new
    # over-refusal of a legitimate path.
    live_wts=""
    while IFS= read -r _wtpath; do
      [ -n "$_wtpath" ] || continue
      _b="$(basename "$_wtpath")"
      _dg="$(printf '%s' "$_wtpath" | cksum | awk '{printf "%08x", $1}')"
      live_wts="$live_wts$_b
$_b-$_dg
"
    done <<EOF_WTS
$(git -C "$REPO_ROOT" worktree list --porcelain 2>/dev/null | awk '/^worktree /{print substr($0,10)}')
EOF_WTS
    # fix #10299 (fix-forward, rev-n30): guard (2) takes its OWN /proc scan,
    # HERE, for every tree — as the BASE did. The first version of the #10299
    # fix took the script's CACHED `live_scan` snapshot instead, and in a
    # default run that snapshot has already been taken by the WORKTREE scope
    # (line 427), before the whole worktree loop: a process that cd'd into a
    # lane-build tree AFTER that snapshot was invisible to guard (2), and the
    # scope deleted a tree a live process was sitting in. That kept FEWER
    # trees than the base kept — the base re-ran the scan for every tree —
    # and it is reachable from the gate's own command line, which runs
    # `--landed-only --builds --root --shard-logs --apply` (the worktree
    # scope first, so it caches the scan). A guard that cannot be evaluated
    # must not read as "nothing to protect"; the scan is taken at the point
    # of use.
    for d in "$LB_ROOT"/*; do
      [ -d "$d" ] || continue
      base="$(basename "$d")"
      # (0) a LIVE lane claims the worktree this tree belongs to.
      #     fix #2919. The tree is keyed by the worktree's BASENAME (plus a
      #     path digest since #3213), so a live claim names the tree. The other
      #     guards below answer "is this worktree still registered?" and "does
      #     its backref still point at a live directory?" — both of which are
      #     FALSE for a lane working in a worktree of ANOTHER repo (a
      #     cross-repo reviewer tree: the real root has two), and for a tree
      #     whose digest no longer matches its worktree's path. The claims
      #     ledger is the evidence that does not depend on the repo.
      if [ "${#LIVE_CLAIMED_BASES[@]}" -gt 0 ]; then
        # fix #10337: `$base` is a PATH (the tree's basename), so it reaches awk
        # through ENVIRON — `-v` would escape-process a backslash in it and the
        # claim guard would MISS, exactly as the worktree IN-USE guard did.
        if printf '%s\n' "${LIVE_CLAIMED_BASES[@]}" |
           GC_BASE="$base" awk \
               'BEGIN { b = ENVIRON["GC_BASE"] }
                $0 == b {f=1}
                index(b, $0 "-") == 1 && length(b) == length($0) + 9 {f=1}
                END {exit !f}'; then
          tag "KEEP (a LIVE lane claims its worktree): $d"; continue
        fi
      fi
      # (1) still a registered worktree?
      if printf '%s\n' "$live_wts" | grep -qxF "$base"; then continue; fi
      # (1b) the backref lane_setup.sh writes, if present, is authoritative
      _owner="$(cat "$d/.lane-worktree" 2>/dev/null || true)"
      if [ -n "$_owner" ] && [ -d "$_owner" ]; then continue; fi
      # A backref naming a directory that NO LONGER EXISTS is positive evidence
      # of an orphan, not merely absence of evidence — so the 24h floor below,
      # which exists to protect a tree whose worktree is still being set up,
      # does not apply. Measured 2026-08-14: six such trees held 18.7 GB while
      # /mnt/fast sat at 95%, all under the floor and therefore un-reapable, and
      # had to be cleared by hand. A lane that runs out of disk mid-build fails
      # in ways that look like a compiler error, so this is a correctness lever
      # and not only a housekeeping one.
      _proven_orphan=0
      [ -n "$_owner" ] && [ ! -d "$_owner" ] && _proven_orphan=1
      # (2) any live process working inside it?
      #     fix #10299. /proc/<pid>/cwd resolves to CANONICAL paths — the
      #     kernel resolves every symlink in the path — so comparing the
      #     SPELLED tree path against them matched NOTHING whenever the two
      #     differ: a symlinked BEZEL_LANE_BUILD_ROOT, or a symlink anywhere
      #     in it. The guard was then silently inert and the scope deleted a
      #     tree that a live process was sitting in. Compare the CANONICAL
      #     path as well, the way the worktree scope compares both spellings
      #     (both comparisons are against canonical paths — the spelled one is
      #     kept for the case where a process cwd's through the symlink and
      #     the kernel reports that).
      #     fix-forward (rev-n30): the scan is taken HERE, for THIS tree, not
      #     from the shared cached snapshot — see the note above the loop. The
      #     base re-ran `ls -l /proc/*/cwd` for every tree, so a process that
      #     cd'd in after the earlier snapshot was always seen.
      _dc="$(canon "$d")"
      _cwds="$(readlink /proc/[0-9]*/cwd 2>/dev/null)"
      if printf '%s\n' "$_cwds" | grep -qF -- "$d" ||
         printf '%s\n' "$_cwds" | grep -qF -- "$_dc"; then
        tag "KEEP (live process cwd inside): $d"; continue
      fi
      # (3) age floor — shortened when (1b) PROVED the owner is gone
      _floor="$LB_AGE_MIN"
      [ "$_proven_orphan" = 1 ] && _floor="$LB_ORPHAN_MIN"
      # find's exit status: rc 0 = the tree was touched within the floor (it
      # printed the path — KEEP), rc 1 = it is older (reap), rc 2 = the probe
      # FAILED. A failed probe is not an old tree: keep it and say why.
      _rc=0; find_probe "$d" -maxdepth 0 -mmin "-$_floor" || _rc=$?
      if [ "$_rc" = 2 ]; then
        tag "KEEP (the age probe FAILED — refusing to guess): $d"; continue
      fi
      if [ "$_rc" = 0 ]; then continue; fi
      # (4) shaped like a build tree?
      if [ ! -e "$d/CMakeCache.txt" ]; then
        tag "KEEP (not a configured build tree — refusing to guess): $d"; continue
      fi
      reclaim "$d"
      tag "reap orphaned lane build tree $d ($RC)"
      [ "$APPLY" = 1 ] && rm -rf "$d"
    done
  fi

  canon="build-asan-$(printf '%s' "$MAIN" | cksum | cut -d' ' -f1)"
  for d in /var/tmp/bezel-scratch/build-asan*; do
    [ -d "$d" ] || continue
    [ "$(basename "$d")" = "$canon" ] && continue
    reclaim "$d"
    tag "remove stale ASan build $d ($RC)"
    [ "$APPLY" = 1 ] && rm -rf "$d"
  done
  # AOT test link-cache (tests/support/aot_support.hpp). The harness self-GCs it
  # to ~2.5 GiB once per process when it exceeds ~5 GiB, but that only runs while
  # a test process is alive; reap the whole store here as a backstop when it has
  # grown past a generous cap (e.g. no test has run to trigger the in-process GC).
  # Dropping it merely forces a re-warm — the next run recompiles on a miss.
  binc=/var/tmp/bezel-scratch/aot-bincache
  if [ -d "$binc" ]; then
    # Runaway backstop ONLY, sized ABOVE the harness's own in-process GC cap
    # (BEZEL_AOT_CACHE_MAX_GB, default 64 GiB — aot_support.hpp maybeGcCache,
    # which trims oldest-first to 3/4 of cap). Under the k2 identity (#2100)
    # cache entries are DESIGNED to persist across gates; the previous 6 GiB
    # wholesale rm -rf here deleted the ~17-30 GiB working set after every
    # push, forcing the next gate cold. Fire only when the in-process GC has
    # evidently failed (dir far beyond its cap).
    # fix #3004: `du -sk` (no -L) on a SYMLINKED cache root returns 4 (the link
    # itself), so `4 -gt 75497472` was false forever and this backstop has been
    # dead code since the symlink was created on 2026-07-31. Measured 2026-08-08:
    #   du -sk  -> 4          du -Lsk -> 53,463,648
    # This is the THIRD instance of the class (#3000 gate.sh find, #3004 here);
    # audit any du/find against a cache root for -L.  # symlink-read-ok
    #
    # The `rm -rf "$binc"` was a second, worse bug hiding behind the first: on a
    # symlink that deletes the LINK, not the store. It would have freed 0 bytes,
    # orphaned 50+ GiB on the NVMe with nothing pointing at it, and silently
    # relocated the cache to sda3 — the slow disk this whole layout exists to
    # avoid. Resolve the link and clear its CONTENTS.
    szk="$(du -Lsk "$binc" 2>/dev/null | cut -f1)"   # symlink-read-ok
    if [ -n "$szk" ] && [ "$szk" -gt $((72*1024*1024)) ]; then
      _bt="$(readlink -f "$binc" 2>/dev/null || printf '%s' "$binc")"
      tag "trim runaway AOT link-cache $_bt ($(du -Lsh "$binc" 2>/dev/null | cut -f1) > 72G backstop)"
      if [ "$APPLY" = 1 ] && [ -d "$_bt" ]; then
        find "$_bt" -mindepth 1 -maxdepth 1 -exec rm -rf {} + 2>/dev/null || true
      fi
    fi
  fi
elif [ "$DO_BUILDS" = 1 ] && [ "$CLAIMS_OK" = 0 ]; then
  # The claims ledger could not be read, so guard (0) — "no LIVE lane claims
  # the worktree it belongs to" — cannot be evaluated.
  refuse_scope_claims "lane build trees"
elif [ "$DO_BUILDS" = 1 ]; then
  # The age floor could not be validated, so the "recently touched" guard
  # could not be honoured: reaping would delete a build tree in use.
  refuse_scope "$BUILDS_BAD" "a bare non-negative integer of minutes" "lane build trees"
fi

# ── kept per-shard logdirs (run_parallel's _rp_keep) ─────────────────────
# fix #3678: THE KEPT-LOG ROOT WAS NEVER REAPED.
#
# tests/run_parallel.sh's _rp_keep trap (fix #3010) moves a non-clean run's
# per-shard logdir to ${BEZEL_SHARD_LOG_KEEP:-/var/tmp/bezel-scratch/shard-
# logs}/<YYYYmmdd-HHMMSS>-rc<N>, so the evidence survives the run. NOTHING
# reaped that root: measured 2026-09-03, 249 kept runs, 217 of them carrying a
# [ FAIL ] in some shard log. So the root held every failed run this box ever
# had, and it grows without bound; any consumer that scans it reads stale
# failures — precisely what gate.summary's --shard-logs-dir must NOT be given
# (fix #3667, pinned by test_a_previous_gates_kept_logs_are_not_this_runs_
# evidence). The evidence is only useful for the gate that produced it plus a
# forensic window, so the window is bounded and the root is swept.
#
# ⚠ THE GUARDS ARE THE LOAD-BEARING PART. A kept dir IS the evidence of the
# gate that produced it, so one is reaped only when ALL of these hold:
#   (1) its name is the shape run_parallel writes — <8 digits>-<6 digits>-rc<N>.
#       An unrecognised directory is never deleted, whatever its name (the
#       same rule the lane-build reaper applies: never guess what a dir is).
#   (2) NOTHING inside it was touched for BEZEL_GC_SHARD_LOG_AGE_DAYS (default
#       14, the root-quarantine window). The test is the NEWEST mtime of the
#       dir AND of every file in it — a file written inside a directory does
#       not update the directory's own mtime, so the dir alone is not enough.
#       A log a live gate is still writing is inside that window by
#       definition, so it cannot be deleted. The window is VALIDATED before
#       this scope runs, so it is always a window find can parse: an
#       unparsable one ("14d") matches nothing, every log would read as
#       stale, and the guard that must never fail open would fail open.
#   (3) no live process has its cwd inside it, and none runs a binary from it
#       (a gate reading the logs it kept is a live reader).
#   (4) it is a real directory, not a symlink — a symlink's target may belong
#       to another tree and is never followed (the #3000/#3004 lesson).
if [ "$DO_SL" = 1 ] && [ "$SL_OK" = 1 ]; then
  SL_ROOT="${BEZEL_SHARD_LOG_KEEP:-/var/tmp/bezel-scratch/shard-logs}"
  N_SL_REAP=0; N_SL_KEEP=0
  if [ -d "$SL_ROOT" ]; then
    live_scan; live_cwds="$LIVE_CWDS"; live_exes="$LIVE_EXES"
    for d in "$SL_ROOT"/*; do
      [ -e "$d" ] || continue
      base="$(basename "$d")"
      # (4) a symlink is never followed, and a plain file is never deleted.
      if [ -L "$d" ]; then N_SL_KEEP=$((N_SL_KEEP+1)); tag "KEEP $d (a symlink — never followed)"; continue; fi
      if [ ! -d "$d" ]; then N_SL_KEEP=$((N_SL_KEEP+1)); tag "KEEP $d (not a directory)"; continue; fi
      # (1) the shape run_parallel writes: $(date +%Y%m%d-%H%M%S)-rc$<rc>.
      case "$base" in
        [0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]-[0-9][0-9][0-9][0-9][0-9][0-9]-rc[0-9]*) ;;
        *) N_SL_KEEP=$((N_SL_KEEP+1)); tag "KEEP $d (not a kept shard-log dir — refusing to guess)"; continue ;;
      esac
      # (2) the retention window: the newest mtime of the dir and its contents.
      #     find's EXIT STATUS is evidence: a probe that could not be run
      #     prints nothing AND exits non-zero, which its output alone cannot
      #     tell from "nothing fresh". An unreadable subdirectory is exactly
      #     that shape, and reading it as "nothing fresh" reaps a kept run
      #     whose only fresh evidence was in the part find was not allowed to
      #     read: rm -rf deletes what it CAN read, the dir is left
      #     half-deleted, and the summary says reaped=1 (measured 2026-12-04).
      #     A failed probe is KEEP.
      _rc=0; find_probe "$d" -newermt "-${SL_AGE_DAYS} days" -print -quit || _rc=$?
      if [ "$_rc" = 2 ]; then
        N_SL_KEEP=$((N_SL_KEEP+1)); tag "KEEP $d (the retention probe FAILED — refusing to guess)"; continue
      fi
      if [ "$_rc" = 0 ]; then
        N_SL_KEEP=$((N_SL_KEEP+1)); tag "KEEP $d (written within ${SL_AGE_DAYS}d)"; continue
      fi
      # (3) a live process inside it.
      #     fix #10337: ENVIRON, never `-v` — `-v` escape-processes the path, so
      #     a backslash anywhere in the shard-log ROOT made this guard miss.
      #
      #     fix #10399: the needle is compared BY ITS FIRST LINE, exactly like
      #     the other two in-use guards (#10380): the worktree guard's `_cw1`
      #     and the build guard's `_t1`.  The live list is LINE-ORIENTED
      #     (`readlink /proc/*/cwd | sort -u`), so a cwd carrying a NEWLINE is
      #     SPLIT across two lines there; a needle that carries a newline can
      #     then never equal a line, and `index($0, w"/")` cannot match either
      #     -- the guard MISSED a live process and the reaper DELETED the
      #     directory it was using, silently, with an empty stderr (a
      #     fail-OPEN on the guard that decides whether a kept run's log
      #     directory is deleted).  MEASURED: a shard-log ROOT ending in a
      #     NEWLINE, with a live process cwd'd in a shard-log dir under it,
      #     was REAPED by the base (reaped=1 kept=0) and is KEPT by this
      #     needle (reaped=0 kept=1); the same setup with a PLAIN root is
      #     byte-identical on both.  The newline is normally in the ROOT
      #     (operator-supplied), but the shape check above ALSO admits a NAME
      #     with an INTERIOR newline (`*` matches a newline in a shell `case`
      #     pattern), and the base reaped that too; this needle repairs both.
      #
      #     A path WITHOUT a newline is its own first line, so the comparison
      #     is byte-identical to the base's for every ordinary path.  The
      #     needle must NOT be made byte-exact: `rev-n111` MEASURED that the
      #     byte-exact spelling reaps a tree a live process is sitting in
      #     (`in-use=0`, rc 0, empty stderr), so the first line is not a
      #     stylistic choice but the only spelling that keeps the guard.
      _d1="$(canon "$d")"; _d1="${_d1%%$'\n'*}"
      if printf '%s\n' "$live_cwds" "$live_exes" |
           GC_NEEDLE="$_d1" awk \
             'BEGIN { w = ENVIRON["GC_NEEDLE"] } $0==w || index($0, w"/")==1 {f=1} END{exit !f}'; then
        N_SL_KEEP=$((N_SL_KEEP+1)); tag "KEEP $d (a live process runs from or is cwd'd in it)"; continue
      fi
      reclaim "$d"
      N_SL_REAP=$((N_SL_REAP+1))
      tag "reap kept shard-log dir $d ($RC) [nothing written in it for ${SL_AGE_DAYS}d]"
      [ "$APPLY" = 1 ] && rm -rf -- "$d"
    done
  fi
  echo "[gc] summary ($_mode): shard-logs reaped=$N_SL_REAP kept=$N_SL_KEEP (root $SL_ROOT, retention ${SL_AGE_DAYS}d)"
elif [ "$DO_SL" = 1 ]; then
  # The retention window could not be validated, so the "written within Nd"
  # guard could not be honoured: reaping would delete a log a live gate is
  # still writing — the one thing this scope must never do.
  refuse_scope "$SL_BAD" "a bare positive integer of days" "shard-logs"
fi

# ── root scratch → quarantine (age-gated, reversible) ─────────────────────
# Always targets the canonical MAIN worktree root (the shared root we keep
# clean), regardless of which worktree invoked the GC.
if [ "$DO_ROOT" = 1 ]; then
  ts="$(date +%Y%m%d-%H%M%S 2>/dev/null || echo run)"
  dest="$QUAR/$ts"
  if [ "$ROOT_OK" = 1 ] && [ "$CLAIMS_OK" = 1 ]; then
    git -C "$MAIN" status --porcelain --untracked-files=normal | grep '^??' | sed 's/^?? //' | while read -r e; do
      e="${e%/}"
      p="$MAIN/$e"
      # Ephemeral by NAME, or a stray ELF executable dropped by a probe compile.
      keep=1
      case "$e" in
        probe*|repro*|sw22_*|p[0-9]*|test_*|*.bz|*.bzl|scratch_*|tmp_*|out_*|hello_*|sanity*) keep=0 ;;
        *) if [ -f "$p" ] && [ "$(head -c4 "$p" 2>/dev/null | od -An -tx1 2>/dev/null | tr -d ' ')" = "7f454c46" ]; then keep=0; fi ;;
      esac
      [ "$keep" = 1 ] && continue
      # A path a LIVE lane claims is never touched — the SAME rule, and the
      # SAME predicate, the worktree scope applies (fix #4668). A git WORKTREE
      # created inside the main checkout is an untracked directory to `git
      # status`, so the name pattern above matches it and the quarantine
      # MOVES it — out from under a lane that is working in it, with the
      # worktree's registration left pointing at a path that is no longer
      # there. Both spellings of the path are offered to the predicate: the
      # ledger may name the symlinked path and MAIN may be the resolved one.
      if claimed_by_live_lane "$p" "$(canon "$p")"; then
        echo "[gc] KEEP (a LIVE lane claims it): $p"; continue
      fi
      # Age gate: only entries older than the threshold (protect active probes).
      [ -n "$(find "$p" -maxdepth 0 -mmin +$((AGE_H*60)) 2>/dev/null)" ] || continue
      tag "quarantine root scratch '$e' -> $dest/"
      if [ "$APPLY" = 1 ]; then mkdir -p "$dest"; mv "$p" "$dest/" 2>/dev/null; fi
    done
  elif [ "$CLAIMS_OK" = 0 ]; then
    # The claims ledger could not be read, so the live-claim guard (fix
    # #10278) cannot be evaluated: quarantining would move the tree of a lane
    # that is live.
    refuse_scope_claims "root scratch"
  else
    # The quarantine window could not be validated, so the age gate could not
    # be honoured: quarantining would move an ACTIVE probe. Nothing is moved.
    refuse_scope "$ROOT_BAD" "a bare non-negative integer of hours" "root scratch"
  fi
  # Self-purge quarantine entries older than 14 days. The 14 is NOT the
  # operator's: it is the quarantine's own window, so it runs even when the
  # quarantine window above was refused.
  if [ -d "$QUAR" ]; then
    find "$QUAR" -maxdepth 1 -mindepth 1 -type d -mtime +14 2>/dev/null | while read -r old; do
      tag "purge old quarantine $old"
      [ "$APPLY" = 1 ] && rm -rf "$old"
    done
  fi
fi

# ── summary ───────────────────────────────────────────────────────────────
# One line a heartbeat or a log reader can grep. In a dry-run the bytes are
# what WOULD go (du); with --apply the df delta per touched disk follows, which
# is the honest number (du double-counts nothing here, but a removal can fail).
if [ "$DO_WT" = 1 ]; then
  echo "[gc] summary ($_mode): worktrees seen=$N_SEEN reaped=$((N_REAP_MAIN+N_REAP_STG)) (landed-main=$N_REAP_MAIN landed-staging=$N_REAP_STG) build-only=$N_BUILDONLY keep-branches=$N_KEEPBR kept: protected=$N_PROT claimed=$N_CLAIMED in-use=$N_INUSE active=$N_ACTIVE wip=$N_WIP untracked=$N_UNTR unmerged=$N_UNM prunable=$N_PRUNABLE"
fi
echo "[gc] summary ($_mode): reclaim $( [ "$APPLY" = 1 ] && echo "" || echo "would be " )$(human_k "$RECLAIM_K") (du of what $( [ "$APPLY" = 1 ] && echo went || echo would go ))"
if [ "$APPLY" = 1 ]; then
  for m in "${!DF0[@]}"; do
    _u1="$(df -Pk -- "$m" | awk 'NR==2{print $3}')"
    echo "[gc] summary (apply): $m used $(human_k "${DF0[$m]}") -> $(human_k "$_u1") (freed $(human_k $(( ${DF0[$m]} - _u1 > 0 ? ${DF0[$m]} - _u1 : 0 ))))"
  done
fi
