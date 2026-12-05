#!/usr/bin/env bash
# pick_ledger.sh — the batch ledger, read back from the notes pick_stage.sh writes.
#
# WHY. CLAUDE.md asks the integrator to keep "a batch ledger naming the authoring
# pool" so a gate FAIL can be routed to the coordinator who holds its context.
# In R21 that ledger was hand-kept, and "how many fixes are banked" was a
# hand-tally across three pools. scripts/pick_stage.sh now records pool / lane /
# reviewer / verdict / issues as a note under refs/notes/bezel-picks on every
# picked commit; this prints them.
#
# Usage:  scripts/pick_ledger.sh [RANGE]        (default origin/main..HEAD)
#         scripts/pick_ledger.sh 466a28e2..origin/main   # a landed range works too
#
# Output: one row per commit, oldest first (short sha, pool, lane, verdict,
# kind, issues, subject), then a summary:
#   * commits per pool;
#   * fix issues per pool — issues of kind=fix commits only, each credited to
#     the pool of its EARLIEST fix commit in the range, so a follow-up by
#     another pool does not double-count it;
#   * `distinct fix issues: N` (the "fixes banked" number run_status.sh reads),
#     and how many of them rest on an INFERRED kind;
#   * `distinct issues named (all kinds)`, for reference;
#   * commits with no note, flagged UNATTRIBUTED. Their issues are still taken
#     from the commit SUBJECT and credited to the pseudo-pool UNATTRIBUTED.
# NOTE RECOVERY. Notes are keyed by SHA, and a rebase of staging rewrites every
# SHA; git carries notes across only with
#     git -c notes.rewriteRef=refs/notes/bezel-picks rebase …
# (per command — never `git config`); that is the primary path. As a
# BEST-EFFORT fallback, when a commit has no note by SHA the ledger looks for
# the pre-rebase pick: a noted commit with the same `git patch-id --stable`
# AND the same subject. Exactly one such commit -> its note is used, the KIND
# is shown with a trailing `~` and counts as recorded. Otherwise the row is
# UNATTRIBUTED; if noted commits share its patch-id but none or several have
# its subject (identical diffs, e.g. a fix, its revert, and a re-add under
# another subject), LANE reads `(ambiguous)` — it never borrows another
# commit's note. Recovery also fails when the rebase changed the patch
# (a conflict resolution) or the pre-rebase commit was pruned by gc; pruned
# note targets are skipped, not fatal.
# Which issues a commit counts toward is decided in ONE place,
# scripts/pick_issues.sh: the #NNN in the SUBJECT only (bodies are full of
# cross-references). A subject without one counts 0. The KIND column is the
# note's recorded kind; with no recorded kind it is inferred from the subject
# (pick_issues.sh --infer-kind) and shown with a trailing `*`.
# The summary also prints, separately, how many distinct issues GitHub's own
# one-keyword-one-reference rule would close over subject AND body
# (pick_issues.sh --github, #7512): "named" is not "closed".
#
# THE GITHUB SECTION (#7515) answers three questions the count alone could
# not:
#   * WHICH closing reference carries WHICH issue -- the per-reference
#     attribution. A reader no longer has to run pick_issues.sh --github per
#     commit: the ledger prints, for every issue GitHub would close, the
#     commit, the closing keyword, whether the reference sits in the subject
#     or the body, and whether the keyword and the reference share a line.
#   * The NEWLINE-SPLIT shape. Whitespace between the keyword and the
#     reference INCLUDES A NEWLINE (MEASURED 2026-12-04: commits 8d231fa9c5
#     and fbe222134d closed #3500 and #3310 that way), so a keyword at the end
#     of a line and the #NNN at the start of the next DO close. The rule lives
#     in scripts/pick_github_refs.py, the single source for it.
#   * WOULD-CLOSE IS NOT NEWLY-CLOSED. An issue that was ALREADY CLOSED
#     before the range's base commit is one GitHub will not close again for
#     this push, so the ledger prints a sibling that subtracts it (the states
#     come from `gh api`; a question that cannot be answered is reported as
#     unknown, never as closed). Set BEZEL_LEDGER_NO_CLOSED=1 (or pass
#     --no-closed) to skip that step.
#   * WOULD-CLOSE IS NOT NEWLY-CLOSED *NOW* EITHER (#10312). The base-date
#     cutoff cannot see a closure that happened AFTER the base commit's date
#     -- a hand-close, a merge -- so the figure still counts issues the push
#     will not close. The ledger therefore asks the SAME question at a SECOND
#     cutoff, NOW, and prints the count of issues that are OPEN NOW: those
#     are exactly the closures the push will produce. "Now" is ONE explicit
#     instant, captured once with `date -u` and printed in the output -- not
#     an implicit "the current time" read at two different moments.
#   * A FAILED ANALYSIS IS `unknown`, NEVER 0 (#10287). If the GitHub-closure
#     analysis cannot run, the two figures below read `unknown` and a warning
#     line says why. A zero there would be a SILENT ZERO -- "this range closes
#     nothing" and "the tool that counts it broke" are different answers, and
#     only the second one is a broken tool. The same holds for the NOW
#     figure: when the issue states could not be read, it reads `unknown`.
# Read-only. Works from any worktree (notes live in the common git dir).
set -uo pipefail

HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
RANGE="origin/main..HEAD"
GITHUB_ONLY=0
NO_CLOSED="${BEZEL_LEDGER_NO_CLOSED:-0}"
usage() {
  cat <<'EOF'
Usage: scripts/pick_ledger.sh [--github] [--no-closed] [RANGE]

  RANGE          the commits to report on (default origin/main..HEAD)
  --github       print only the GitHub-closure section
  --no-closed    skip the "already closed at push time" subtraction (needs gh)

Environment:
  BEZEL_LEDGER_NO_CLOSED=1   same as --no-closed
EOF
}
while [ $# -gt 0 ]; do
  case "$1" in
    --github) GITHUB_ONLY=1; shift ;;
    --no-closed) NO_CLOSED=1; shift ;;
    -h|--help) usage; exit 0 ;;
    --) shift; break ;;
    -*) echo "pick_ledger: unknown option '$1'" >&2; usage >&2; exit 2 ;;
    *) RANGE="$1"; shift ;;
  esac
done
REF=bezel-picks

shas="$(git rev-list --reverse "$RANGE" 2>/dev/null)" || {
  echo "pick_ledger: cannot list '$RANGE'" >&2; exit 1; }

declare -A COMMITS=() FIXES=() CREDIT=() ALL=() GH=() GHREF=() PID_CANDS=() PID_OF=() SUBJ=()
unattr=0 ambiguous=0 total=0 inferred_fix_issues=0 recovered=0

patch_ids() { # SHAs on stdin -> "patchid sha" lines (merges and empty commits give none)
  git log --no-walk=unsorted --stdin -p --format='commit %H' 2>/dev/null | git patch-id --stable 2>/dev/null
}
MAP_BUILT=0
build_patch_map() {
  # patch-id -> LIST of noted commits. Note targets whose object is gone (a
  # pruned pre-rebase commit) are dropped first: `git log --stdin` dies on the
  # first missing object, which would empty the whole map.
  MAP_BUILT=1
  local pid c targets
  targets="$(git notes --ref="$REF" list 2>/dev/null | awk '{print $2}' \
    | git cat-file --batch-check='%(objectname) %(objecttype)' 2>/dev/null \
    | awk '$2 == "commit" {print $1}')"
  [ -n "$targets" ] || return 0
  while IFS=$'\t' read -r c pid; do SUBJ[$c]="$pid"; done \
    < <(printf '%s\n' "$targets" | git log --no-walk=unsorted --stdin --format='%H%x09%s' 2>/dev/null)
  while read -r pid c; do PID_CANDS[$pid]+="$c "; done < <(printf '%s\n' "$targets" | patch_ids)
  while read -r pid c; do PID_OF[$c]="$pid"; done < <(printf '%s\n' $shas | patch_ids)
}
recover_note() { # $1 = sha with no note by SHA. Prints the source commit, or
  # returns 1 (nothing shares its patch-id) / 2 (candidates, but not exactly
  # one with the same SUBJECT: ambiguous — never guess, a duplicate diff under
  # another subject is a different pick).
  local sha="$1" pid c subj n=0 hit="" any=0
  pid="${PID_OF[$sha]:-}"
  [ -n "$pid" ] || return 1
  subj="$(git log -1 --format=%s "$sha")"
  for c in ${PID_CANDS[$pid]:-}; do
    [ "$c" = "$sha" ] && continue
    any=1
    [ "${SUBJ[$c]:-}" = "$subj" ] && { n=$((n + 1)); hit="$c"; }
  done
  [ "$any" = 1 ] || return 1
  [ "$n" = 1 ] || return 2
  printf '%s\n' "$hit"
}
if [ "$GITHUB_ONLY" = 0 ]; then
printf '%-10s %-12s %-22s %-14s %-7s %-18s %s\n' SHA POOL LANE VERDICT KIND ISSUES SUBJECT
for sha in $shas; do
  total=$((total + 1))
  note="$(git notes --ref="$REF" show "$sha" 2>/dev/null || true)"
  field() { printf '%s\n' "$note" | sed -n "s/^$1: *//p" | head -n 1; }
  kind="" mark="" amb=0
  if [ -z "$note" ]; then
    [ "$MAP_BUILT" = 1 ] || build_patch_map
    src="$(recover_note "$sha")"; rc=$?
    if [ "$rc" = 0 ]; then
      note="$(git notes --ref="$REF" show "$src" 2>/dev/null || true)"
      [ -n "$note" ] && { mark="~"; recovered=$((recovered + 1)); }
    elif [ "$rc" = 2 ]; then
      amb=1
    fi
  fi
  if [ -n "$note" ]; then
    pool="$(field pool)"; lane="$(field lane)"; verdict="$(field verdict)"
    issues="$(field issues)"; kind="$(field kind)"
    [ -n "$pool" ] || pool="?"
  else
    pool=UNATTRIBUTED; lane=-; verdict=-
    [ "$amb" = 1 ] && { lane="(ambiguous)"; ambiguous=$((ambiguous + 1)); }
    issues="$("$HERE/pick_issues.sh" "$sha")"
    unattr=$((unattr + 1))
  fi
  # Recorded kind wins; otherwise infer it, and mark the row with `*`.
  shown="$kind${kind:+$mark}"
  if [ -z "$kind" ]; then kind="$("$HERE/pick_issues.sh" --infer-kind "$sha")"; shown="$kind*"; fi
  COMMITS[$pool]=$(( ${COMMITS[$pool]:-0} + 1 ))
  for i in $issues; do ALL[$i]=1; done
  if [ "$kind" = fix ]; then
    for i in $issues; do
      [ -n "${CREDIT[$i]:-}" ] && continue   # earliest FIX commit in the range wins
      CREDIT[$i]="$pool"
      FIXES[$pool]=$(( ${FIXES[$pool]:-0} + 1 ))
      [ "$shown" = "fix*" ] && inferred_fix_issues=$((inferred_fix_issues + 1))
    done
  fi
  printf '%-10s %-12s %-22s %-14s %-7s %-18s %s\n' "${sha:0:10}" "${pool:0:12}" "${lane:0:22}" \
    "$verdict" "$shown" "${issues:--}" "$(git log -1 --format=%s "$sha" | cut -c1-70)"
done

echo
echo "-- summary for $RANGE: $total commit(s)   (KIND with * = inferred from the subject, no recorded kind;"
echo "   KIND with ~ = note recovered by patch-id after a rebase: $recovered row(s))"
printf '  %-14s %8s %20s\n' POOL COMMITS "FIX-ISSUES(credited)"
# `set -f` for this loop: a pool name may legitimately be `?` (a note with no
# pool field), and unquoted $(...) would glob-expand it against the CWD —
# turning the placeholder into whatever single-character filenames happen to
# be lying around, so the lookup below then hits an unset key and `set -u`
# aborts the whole summary. Read the keys on one line, split on newlines only.
set -f
while IFS= read -r p; do
  [ -n "$p" ] || continue
  printf '  %-14s %8d %20d\n' "$p" "${COMMITS[$p]:-0}" "${FIXES[$p]:-0}"
done < <(printf '%s\n' "${!COMMITS[@]}" | sort)
set +f
echo "distinct fix issues: ${#CREDIT[@]} ($inferred_fix_issues from inferred kinds)"
echo "distinct issues named (all kinds): ${#ALL[@]}"
fi   # GITHUB_ONLY

# --- the GitHub-closure section (#7515) --------------------------------------
# Which issues GitHub WOULD close, and WHICH closing reference carries each
# one. ONE call for the whole range: scripts/pick_github_refs.py owns the
# rule (a closing keyword closes exactly the ONE reference that follows it,
# whitespace -- NEWLINES INCLUDED -- and an optional colon between).
#
# A FAILED ANALYSIS IS NEVER A ZERO (#10287). MEASURED 2026-12-05: when the
# analysis failed -- a crash, a missing python3, an unreadable revision --
# this script printed `github-closable issues: 0` and exited 0, and
# scripts/run_status.sh (which discards this script's stderr) then read
# `closable 0/100` with the row's status OK: a SILENT ZERO that looked
# healthy, on the very number the run's haul target is measured against.
# So the analysis's EXIT STATUS is read here: a non-zero exit means the
# analysis did not run, and the figures are then `unknown`, never `0`.
#
# THE EXIT CODE of THIS script stays 0: the report WAS produced, and the
# report says `unknown` loudly. A non-zero exit would be invisible to the
# one caller that matters (run_status.sh discards this script's stderr) and
# would say "the ledger broke" when the ledger did not.
GH_FAILED=0
GH_WHY=""
if [ -n "$shas" ]; then
  gh_refs="$("$HERE/pick_github_refs.py" --revs-stdin <<< "$shas")"
  gh_rc=$?
  if [ "$gh_rc" -ne 0 ]; then
    GH_FAILED=1
    GH_WHY="the GitHub-closure analysis FAILED (pick_github_refs.py exited $gh_rc)"
    gh_refs=""
  fi
  while IFS=$'\t' read -r g_sha g_issue g_kw g_where g_shape; do
    [ -n "${g_issue:-}" ] || continue
    GH[$g_issue]=1
    # The shape is named only when it is not the default: the interesting
    # shape is the one the keyword and the reference do NOT share a line.
    g_shape_s=""
    [ "$g_shape" = newline-split ] && g_shape_s=",newline-split"
    GHREF[$g_issue]="${GHREF[$g_issue]:-}${g_sha:0:10} $g_kw($g_where$g_shape_s)  "
  done <<< "$gh_refs"
fi
if [ "$GH_FAILED" = 1 ]; then
  gh_count="unknown"
  echo "$GH_WHY -- the closure figures below are UNKNOWN, not 0"
else
  gh_count="${#GH[@]}"
fi
echo "distinct issues GitHub would close (keyword rule, subject+body, any kind): $gh_count"
# THE HAUL FIGURE, machine-readable. MEASURED 2026-11-03 (the R38 run): a
# `narrow #NNNN:` subject names an issue in PROSE, but `narrow` is NOT a
# GitHub closing keyword -- so such a commit closes NOTHING when the branch
# is pushed, while the subject-only rule counts it. A run whose target is
# "N+ issue CLOSURES" must therefore be measured with GitHub's OWN rule, and
# this line is that number. run_status.sh's `staging` row reads it.
echo "github-closable issues: $gh_count"

# WOULD-CLOSE IS NOT NEWLY-CLOSED (#7515). An issue that was ALREADY CLOSED
# before the range's base commit is one GitHub will not close again for this
# push, so the count above is not comparable with the push's own closed count
# until those are subtracted. The cutoff is the base commit's own date -- the
# state before this range's commits existed -- and the states come from
# `gh api`. A state that cannot be read is reported as unknown and is NEVER
# counted as closed.
#
# AND IT IS NOT NEWLY-CLOSED *NOW* EITHER (#10312). The base-date cutoff only
# sees the closures that happened BEFORE the base commit's date. A closure
# SINCE then -- a hand-close, a merge -- is invisible to it, so the figure
# above OVERSTATES what the push will really close. The ledger therefore asks
# the SAME question at a SECOND cutoff, NOW, and prints the count of issues
# that are OPEN NOW: those are exactly the closures the push will produce.
#
# "NOW" IS ONE EXPLICIT INSTANT, NOT AN IMPLICIT ONE. The timestamp below is
# captured ONCE, with `date -u`, at the moment the state query starts; it is
# handed to the tool as `--now` and printed in the output. So the figure is
# anchored to a stated instant instead of to whatever "the current time"
# each step happened to see, and the reader can tell which instant the
# number was measured at.
closed_state="unknown"
closed_why=""
now_why=""
now_iso=""
base="${RANGE%%..*}"
if [ "$NO_CLOSED" = 1 ]; then
  closed_why="skipped (--no-closed)"
elif [ "$GH_FAILED" = 1 ]; then
  closed_why="the GitHub-closure analysis failed"
elif [ "${#GH[@]}" -eq 0 ]; then
  closed_why="no issue to check"
elif [ "$base" = "$RANGE" ]; then
  closed_why="the range has no base commit"
else
  base_date="$(git log -1 --format=%cI "$base" 2>/dev/null || true)"
  if [ -z "$base_date" ]; then
    closed_why="the range's base commit has no date"
  else
    now_iso="$(date -u +%Y-%m-%dT%H:%M:%SZ 2>/dev/null || true)"
    if [ -z "$now_iso" ]; then
      closed_why="the current time could not be read"
    else
      gh_states="$("$HERE/pick_github_refs.py" --closed-state --before "$base_date" \
                    --now "$now_iso" \
                  <<< "$(printf '%s\n' "${!GH[@]}" | sed 's/^#//' | sort -n)" 2>/dev/null)" \
        || gh_states=""
      if [ -z "$gh_states" ]; then
        closed_why="gh could not be reached"
      else
        already=0; notclosed=0; unknown=0; rows=0
        closed_now=0; open_now=0; unknown_now=0
        while IFS=$'\t' read -r n st ca verdict vnow; do
          [ -n "${n:-}" ] || continue
          rows=$((rows + 1))
          case "$verdict" in
            already-closed) already=$((already + 1)) ;;
            not-closed)     notclosed=$((notclosed + 1)) ;;
            *)              unknown=$((unknown + 1)) ;;
          esac
          # The NOW verdict: the same rule against the second cutoff. With
          # no `--now` the tool prints "-", and then the base verdict is the
          # best answer there is.
          case "${vnow:-$verdict}" in
            already-closed) closed_now=$((closed_now + 1)) ;;
            not-closed)     open_now=$((open_now + 1)) ;;
            *)              unknown_now=$((unknown_now + 1)) ;;
          esac
        done <<< "$gh_states"
        closed_state="known"
        closed_why="$base_date"
        # THE HONEST FIGURE (#10312). It is UNKNOWN -- never 0 -- when the
        # states could not be read (#10287): a broken tool and an empty haul
        # are DIFFERENT answers, and only the first one is a broken tool.
        if [ "$rows" -ne "${#GH[@]}" ]; then
          now_why="the state query returned $rows of ${#GH[@]} issue(s)"
        elif [ "$unknown_now" -eq "${#GH[@]}" ]; then
          now_why="no issue state could be read"
        fi
      fi
    fi
  fi
fi
if [ "$closed_state" = known ]; then
  echo "github-closable issues already closed at push time (base $closed_why): $already"
  echo "github-closable issues not already closed at push time: $notclosed"
  [ "$unknown" -gt 0 ] && echo "github-closable issues whose state is unknown: $unknown"
  if [ -z "$now_why" ]; then
    echo "github-closable issues already closed now ($now_iso): $closed_now"
    echo "github-closable issues open now (newly closable): $open_now"
  else
    echo "github-closable issues already closed now ($now_iso): unknown ($now_why)"
    echo "github-closable issues open now (newly closable): unknown ($now_why)"
  fi
else
  echo "github-closable issues already closed at push time: unknown ($closed_why)"
  if [ "$closed_why" = "no issue to check" ]; then
    # A range with no closing reference closes NOTHING. That is a REAL zero,
    # not an unknown one -- the analysis ran and it found nothing to close.
    echo "github-closable issues open now (newly closable): 0"
  else
    echo "github-closable issues open now (newly closable): unknown ($closed_why)"
  fi
fi

# THE PER-REFERENCE ATTRIBUTION: for every issue GitHub would close, the
# commit, the closing keyword, where the reference sits and whether the
# keyword and the reference share a line.
if [ "${#GH[@]}" -gt 0 ]; then
  echo "-- closing references (the commit and the keyword that carry each issue):"
  while IFS= read -r i; do
    [ -n "$i" ] || continue
    printf '  %-8s %s\n' "$i" "${GHREF[$i]%  }"
  done < <(printf '%s\n' "${!GH[@]}" | sed 's/^#//' | sort -n | sed 's/^/#/')
fi

if [ "$GITHUB_ONLY" = 0 ]; then
if [ "$unattr" -gt 0 ]; then
  echo "UNATTRIBUTED: $unattr commit(s): no refs/notes/$REF note found by SHA or patch-id" \
       "($ambiguous ambiguous: a patch-id shared by noted commits, none or several with the same subject)"
else
  echo "UNATTRIBUTED: 0"
fi
fi   # GITHUB_ONLY
