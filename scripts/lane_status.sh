#!/usr/bin/env bash
# lane_status.sh — one-command heartbeat view of in-flight fix lanes.
#
# WHY: the coordinator's periodic check used to be 4-6 ad-hoc commands per lane
# (git log / status / ps greps), and got two things wrong repeatedly:
#   * stall detection keyed on the AGENT ID — pool builds don't carry the id in
#     their cmdline, so a busy lane read as dead. Key on the worktree PATH.
#   * liveness greps watched `cc1plus`/`ninja` — this project builds with clang
#     via ninja-build, so those patterns read zero on a fully busy box.
# Both are baked in here.
#
# Usage:
#   scripts/lane_status.sh                 # auto: worktrees touched in the last 4h
#   scripts/lane_status.sh <wt> [<wt>...]  # explicit worktree paths (or basenames)
#   BEZEL_LANE_WINDOW_MIN=240              # override the auto-detect window
#
# Columns: worktree | branch | +commits (vs origin/main) | dirty | idle (index mtime)
#          | PROC (live build/test procs rooted in the tree) | last commit subject
set -u

# fix #3413: derive the root, never fall back to a literal. The fallback here
# was `|| echo /home/stepan/w/code/bezel-lang` — the same shape that made
# gate_full_cycle.sh report on a tree the operator never selected, and the same
# reason it is wrong: a script that cannot find its repo must say so, not
# silently report on somebody else's checkout.
ROOT="$(git -C "$(dirname "$0")/.." rev-parse --show-toplevel 2>/dev/null)" || ROOT=""
if [ -z "$ROOT" ]; then
  echo "lane_status: cannot derive a repo root from $(dirname "$0")/.. — refusing to guess (#3413)." >&2
  exit 2
fi
WINDOW_MIN="${BEZEL_LANE_WINDOW_MIN:-240}"
now=$(date +%s)

# --- collect candidate worktrees -------------------------------------------------
#
# RECORD-ORIENTED (#10383).  `git worktree list --porcelain` prints a worktree
# path RAW -- it does not C-quote it -- so a path carrying a NEWLINE spans TWO
# LINES.  The line-oriented reads below therefore saw only the PREFIX of such a
# path: the basename lookup (site 41) compared a truncated last component and
# reported "no such worktree", and the auto-detect (site 55) handed the
# truncated path to the `[ -f "$idx" ]` test, which failed, so the worktree
# was DROPPED from the table -- an UNDER-REPORT of the lane pool, which is
# what the coordinator and the lanes read to judge lane liveness.
# `git worktree list --porcelain -z` terminates every field with a NUL, so the
# WHOLE path stays inside ONE field.
#
# GIT'S VERSION FLOOR: `--porcelain -z` needs git >= 2.36.  On an older git the
# option is rejected, the record-oriented read yields NOTHING (stdout is
# empty), and the line-oriented read -- the BASE's behaviour -- is used
# instead, so this fix cannot make the report weaker on an old git.
worktree_paths() {
  # Every worktree path, NUL-terminated and VERBATIM.
  local f n=0
  while IFS= read -r -d '' f || [ -n "$f" ]; do
    n=$((n + 1))
    case "$f" in
      "worktree "*) printf '%s\0' "${f#worktree }" ;;
    esac
  done < <(git -C "$ROOT" worktree list --porcelain -z 2>/dev/null)
  if [ "$n" -eq 0 ]; then
    while IFS= read -r f; do
      case "$f" in
        "worktree "*) printf '%s\0' "${f#worktree }" ;;
      esac
    done < <(git -C "$ROOT" worktree list --porcelain 2>/dev/null)
  fi
}

declare -a WTS=()
if [ "$#" -gt 0 ]; then
  for a in "$@"; do
    if [ -d "$a" ]; then WTS+=("$a"); continue; fi
    # A basename: look it up among the registered worktrees, wherever they
    # live (/mnt/fast/worktrees now; .claude/worktrees for older ones).
    # The last path component is compared, so a worktree whose path carries a
    # NEWLINE is found by its own basename -- the whole path is compared, not
    # the prefix a line-oriented read leaves behind.
    found=0
    while IFS= read -r -d '' w; do
      if [ "${w##*/}" = "$a" ]; then WTS+=("$w"); found=1; fi
    done < <(worktree_paths)
    [ "$found" -eq 1 ] || echo "[lane_status] no such worktree: $a" >&2
  done
else
  while IFS= read -r -d '' wt; do
    [ "$wt" = "$ROOT" ] && continue
    idx="$wt/.git"
    [ -f "$idx" ] && idx="$(sed -n 's/^gitdir: //p' "$wt/.git")/index"
    [ -d "$wt/.git" ] && idx="$wt/.git/index"
    [ -f "$idx" ] || continue
    age_min=$(( (now - $(stat -c %Y "$idx" 2>/dev/null || echo 0)) / 60 ))
    [ "$age_min" -le "$WINDOW_MIN" ] && WTS+=("$wt")
  done < <(worktree_paths)
fi

if [ "${#WTS[@]}" -eq 0 ]; then
  echo "[lane_status] no lane worktrees active in the last ${WINDOW_MIN}m"
  exit 0
fi

# --- one pass over /proc: cwd + cmdline of every live process --------------------
# PROC detection is two-pronged, because either alone has a blind spot:
#   (a) a process cwd'd inside the tree (covers cmake/ninja/agent_check shells)
#   (b) a build/test process whose CMDLINE mentions the tree (covers clang++
#       invoked from elsewhere with absolute paths, and detached test runs)
declare -A CWDS=()
for p in /proc/[0-9]*; do
  c="$(readlink "$p/cwd" 2>/dev/null)" || continue
  [ -n "$c" ] && CWDS["$c"]=1
done

proc_hits() { # $1 = worktree path -> count of live build/test procs attributable to it
  # ⚠ For a worktree on /home, lane_setup.sh symlinks <wt>/build ->
  # /mnt/fast/lane-builds/<name>, and a compiler's cwd resolves through the
  # symlink, so matching the worktree path ALONE reports zero on a fully busy
  # lane. Match the NVMe build dir too. An in-tree build/ (worktrees on the
  # NVMe) is already covered by the worktree path, so it is not counted twice.
  local wt="$1" n=0
  local blink; blink="$(readlink -f "$wt/build" 2>/dev/null)"
  case "$blink" in "$(readlink -f "$wt")"/*) blink="" ;; esac
  for c in "${!CWDS[@]}"; do
    case "$c" in "$wt"*) n=$((n+1));; esac
    [ -n "$blink" ] && case "$c" in "$blink"*) n=$((n+1));; esac
  done
  # cmdline fallback: ccache/clang++/gmake/ninja/test binaries naming either path.
  local filt='ccache|clang\+\+|cc1plus|ninja|gmake|make|cmake|bezel_tests|bezelc'
  local m
  # ⚠ A path that carries a NEWLINE or an ERE METACHARACTER must NEVER become
  # a grep pattern, and the two hazards are DIFFERENT:
  #   * a NEWLINE: GNU grep splits a pattern at a newline into SEPARATE
  #     patterns, so the path's TAIL becomes an independent alternative and the
  #     column counts processes that have nothing to do with the lane (#10385);
  #   * an ERE METACHARACTER: the pattern can become INVALID, so `grep` prints
  #     NOTHING on stdout, `m` comes back the EMPTY string and the column
  #     reads ZERO for a lane that is busy -- which also fires the `<-- STALL?>`
  #     marker and feeds scripts/run_status.sh's "lane build proc(s) live"
  #     figure (#10388).  A metacharacter can also make the pattern VALID AND
  #     WRONG, so the column over-counts or under-counts with NO error at all.
  # A fixed-string match (-F) is NOT the fix for either: it splits at a
  # newline too, and because the path and the `blink` alternative then
  # collapse into ONE literal string, -F silently DROPS the NVMe build-dir
  # prong (MEASURED: a process naming the worktree's build directory counts 1
  # under -E and 0 under -F), which is the very case this function's own
  # comment calls out.
  # So such a path is matched LITERALLY against each process's own cmdline,
  # read from /proc: the cmdline is NUL-separated, so a newline inside a path
  # survives intact (pgrep -a prints it as a SPACE), and a quoted bash pattern
  # is literal.  The worktree path and the `blink` build dir are SEPARATE
  # matches, so the blink prong survives.
  #
  # The metacharacter set is the ERE one -- . [ \ ( ) * + ? { } | ^ $ (POSIX
  # Base Definitions 2.8.4.2) -- plus the NEWLINE.  Every byte is listed
  # EXPLICITLY below, so the set can be read off the code, and a path with
  # NONE of them keeps the HISTORICAL grep -- except for the `__none__`
  # sentinel, which #10393 removed (see the ordinary branch below).
  case "$wt$blink" in
  *$'\n'*|*'['*|*']'*|*'('*|*')'*|*'*'*|*'+'*|*'?'*|*'{'*|*'}'*|*'|'*|*'\'*|*'.'*|*'^'*|*'$'*)
    m=0
    local pid arg cmd
    while read -r pid; do
      [ -r "/proc/$pid/cmdline" ] || continue
      cmd=""
      while IFS= read -r -d '' arg; do cmd+="$arg "; done < "/proc/$pid/cmdline" 2>/dev/null
      cmd="${cmd% }"
      case "$cmd" in *"$wt"*) m=$((m+1)); continue;; esac
      [ -n "$blink" ] && case "$cmd" in *"$blink"*) m=$((m+1));; esac
    done < <(pgrep -f "$filt" 2>/dev/null)
    ;;
  *)
    # ⚠ #10393: the "match nothing" placeholder was the LITERAL string
    # `__none__` -- and a pattern is a pattern: ANY process whose command
    # line CONTAINS that string matched the second alternative and was
    # counted against the lane.  That is an OVER-count (it cannot make a
    # busy lane look idle; it makes an idle box look busy), and it is
    # charged to every lane that has NO separate (out-of-tree) build dir --
    # the `blink` alternative is empty ONLY in that case, because a build
    # dir INSIDE the worktree is folded into the worktree path above.
    #
    # ⚠ The placeholder is DROPPED, and the second alternative is made
    # CONDITIONAL rather than EMPTY.  An empty alternative is NOT the same
    # as no alternative: in an ERE `a|` matches EVERY line, so
    # `grep -cE -- "$wt|"` counts the WHOLE pgrep output (MEASURED: 3 of 3
    # lines on this box) -- the false positive would become a UNIVERSAL
    # over-count.  `${blink:+|$blink}` adds the second alternative ONLY
    # when there IS a build dir to name, so a lane without one is matched
    # on its path ALONE.
    #
    # ⚠ THIS GIVES UP #10388's byte-identical-`grep`-argv property FOR
    # THAT CASE, deliberately: the base's argv was `<wt>|__none__` and is
    # now `<wt>`.  The argv is still byte-identical when there IS a build
    # dir (`<wt>|<blink>`), and the metacharacter/newline branch above is
    # untouched.
    m=$(pgrep -a -f "$filt" 2>/dev/null \
          | grep -cE -- "$wt${blink:+|$blink}" || true)
    ;;
  esac
  echo $(( n > m ? n : m ))
}

printf '%-26s %-26s %4s %5s %6s %5s  %s\n' WORKTREE BRANCH "+CMT" DIRTY IDLEm PROC LAST-COMMIT
for wt in "${WTS[@]}"; do
  # A worktree path may carry a NEWLINE (#10383).  The table is LINE-oriented,
  # so a raw newline would split one lane's row into two physical lines and
  # scripts/run_status.sh -- which counts the table's rows -- would then
  # OVER-report the lane pool.  Control bytes are shown as '?'.  The trailing
  # newline basename PRINTS is removed first (the command substitution does
  # that), so an ordinary path is shown exactly as it was.
  name="$(basename "$wt")"
  name="$(printf '%s' "$name" | tr '\000-\037\177' '?')"
  br="$(git -C "$wt" branch --show-current 2>/dev/null)"; [ -z "$br" ] && br='(detached)'
  ahead="$(git -C "$wt" rev-list --count origin/main..HEAD 2>/dev/null || echo '?')"
  dirty="$(git -C "$wt" status --porcelain 2>/dev/null | wc -l)"
  idx="$wt/.git/index"
  [ -f "$wt/.git" ] && idx="$(sed -n 's/^gitdir: //p' "$wt/.git")/index"
  idle=$(( (now - $(stat -c %Y "$idx" 2>/dev/null || echo "$now")) / 60 ))
  procs="$(proc_hits "$wt")"
  subj="$(git -C "$wt" log -1 --format='%s' 2>/dev/null | cut -c1-64)"
  flag=''
  # A lane with no live process AND an untouched index for >20m is a stall candidate.
  [ "$procs" -eq 0 ] && [ "$idle" -ge 20 ] && flag=' <-- STALL?'
  printf '%-26s %-26s %4s %5s %6s %5s  %s%s\n' \
    "${name:0:26}" "${br:0:26}" "$ahead" "$dirty" "$idle" "$procs" "$subj" "$flag"
done

echo
echo "-- box: load$(uptime | sed 's/.*load average//') | mem free $(free -g | awk 'NR==2{print $7}')G | heavy procs: $(pgrep -c -f 'clang\+\+|ninja-build|bezel_tests' 2>/dev/null || echo 0)"
