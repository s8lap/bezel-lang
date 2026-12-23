#!/usr/bin/env bash
# handback_check.sh — the mechanical half of accepting a lane's handback.
#
# WHY. In R21 every handback was verified by hand: is the reported SHA the
# branch tip, is the branch on the current staging base, one trailer per
# commit, no `git config` author leak, no files outside the lane's grant, no
# hardcoded checkout path in a new script, no stale needle for a renamed
# diagnostic, do the tests the commit message names exist. Each was skipped at
# least once (a reported SHA that was a dangling amend; a lane that committed as
# its own `git config` identity; a rename whose needles went vacuous). None of
# them needs judgement, so none of them should need the coordinator.
#
# Usage:
#   scripts/handback_check.sh <lane-branch> [--base REF]
#       [--reported-sha SHA] [--grant GLOB[,GLOB...]] [--author 'Name <email>']
#       [--handback PATH] [--repo PATH (default: this script's checkout)]
#
# --base defaults to $BEZEL_STAGING_REF when set, else origin/main. Mid-batch,
# pass the STAGING branch (`--base <staging-branch>`, or export
# BEZEL_STAGING_REF once): "behind origin/main" is not what an integrator
# picking onto staging needs to know.
#
# --handback names the PRODUCER's handback file (the coordinator's
# logs/<lane>.handback.md); it defaults to $BEZEL_HANDBACK when that is set.
# The `verdict-token` row reads that ONE file and fails it when it renders a
# review verdict.  WITHOUT it the row SKIPs, so the DOCUMENTED invocation
# PASSES it: the runbook's "A lane hands back" row, the peer contract's step
# 4 and docs/ops/triggers.md all name --handback, and a row that never runs
# fixes nothing (rev-n45's note N1: on the invocation as it was documented,
# the row printed SKIP and caught none of the three R44 handbacks that ended
# with a verdict line).  A REVIEW report is not a producer handback -- a
# review report is REQUIRED to end in a verdict line -- so the row warns and
# does not judge a path that is not named like a producer handback.
#
# One PASS / WARN / FAIL / SKIP row per check, then `VERDICT:`.
# Exit 0 when nothing FAILed (WARNs are for the reviewer to read), 1 on a FAIL,
# 64 on bad usage. READ-ONLY: git -C and refs only, never a checkout, so it can
# be run from any worktree against any branch. It does look (read-only) for
# untracked scripts/ files in the worktree that has the branch checked out.
#
# The `ratchet-sweep` row runs the build-free ratchet sweep on the tree under
# review (the worktree that has the branch checked out). It is the mechanical
# half of review-contract check 12. It costs minutes, not seconds: MEASURED
# 145-240 s for the sweep alone on a loaded box (its own header says ~70 s).
# No build, no checkout, and NOTHING WRITTEN IN THE TREE UNDER REVIEW: the
# sweep's own checkers may write scratch OUTSIDE it (a checker's own
# tempfile -- check_internal_residual compiles the corpus into one), which is
# the sweep's pre-existing behaviour and not this row's (rev-n29's note N6).
#
# --grant globs are bash patterns matched against repo-relative paths, where
# `*` also matches `/` (so `src/sema/*` covers subdirectories).
set -uo pipefail

HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(git -C "$HERE/.." rev-parse --show-toplevel 2>/dev/null)" || REPO=""
BRANCH="" BASE="${BEZEL_STAGING_REF:-origin/main}" REPORTED="" GRANT="" AUTHOR=""
HANDBACK="${BEZEL_HANDBACK:-}"
while [ $# -gt 0 ]; do
  case "$1" in
    --base|--reported-sha|--grant|--author|--handback|--repo)
      if [ $# -lt 2 ] || [ -z "$2" ]; then
        echo "handback_check: $1 needs a value" >&2; exit 64
      fi
      case "$1" in
        --base) BASE="$2" ;; --reported-sha) REPORTED="$2" ;; --grant) GRANT="$2" ;;
        --author) AUTHOR="$2" ;; --handback) HANDBACK="$2" ;; --repo) REPO="$2" ;;
      esac
      shift 2 ;;
    -h|--help) sed -n '13,33p' "$0"; exit 0 ;;
    -*) echo "handback_check: unknown flag '$1'" >&2; exit 64 ;;
    *) [ -z "$BRANCH" ] || { echo "handback_check: one branch only" >&2; exit 64; }
       BRANCH="$1"; shift ;;
  esac
done
[ -n "$BRANCH" ] || { echo "usage: $0 <lane-branch> [--base REF] [--reported-sha SHA] [--grant G,G] [--author 'N <e>']" >&2; exit 64; }
[ -n "$REPO" ] || { echo "handback_check: cannot derive a repo (#3413); pass --repo" >&2; exit 64; }

g() { git -C "$REPO" "$@"; }
NFAIL=0 NWARN=0
row() { # status check detail...
  local st="$1" name="$2"; shift 2
  [ "$st" = FAIL ] && NFAIL=$((NFAIL + 1))
  [ "$st" = WARN ] && NWARN=$((NWARN + 1))
  printf '%-4s  %-14s %s\n' "$st" "$name" "$*"
}
indent() { sed 's/^/                    /'; }

# The worktree that has $1 (a branch REF, e.g. refs/heads/lane) checked out,
# printed NUL-terminated and VERBATIM; nothing is printed when there is none.
#
# RECORD-ORIENTED (#10383).  `git worktree list --porcelain` prints a worktree
# path RAW -- it does not C-quote it -- so a path carrying a NEWLINE spans TWO
# LINES and a line-oriented read keeps only the FIRST.  The truncated path is a
# PREFIX of the real one, so `[ -d "$wt" ]` was false for it and the
# untracked-scripts scan was SKIPPED: the row printed a PASS it had never
# earned.  A check that silently does not run is the worst class of this
# defect -- it reports nothing, so nothing looks wrong.
# `git worktree list --porcelain -z` terminates every field with a NUL, so the
# WHOLE path stays inside ONE field.
#
# The path is printed NUL-terminated, not newline-terminated, so a path whose
# LAST byte is a newline survives the read: command substitution strips
# trailing newlines, so a newline-terminated path would lose that byte.
#
# GIT'S VERSION FLOOR: `--porcelain -z` needs git >= 2.36.  On an older git the
# option is rejected, the record-oriented read yields NOTHING (stdout is
# empty), and the line-oriented read -- the BASE's behaviour -- is used
# instead, so this fix cannot make the check weaker on an old git.
wt_for_branch() {
  local f path="" n=0
  while IFS= read -r -d '' f || [ -n "$f" ]; do
    n=$((n + 1))
    case "$f" in
      "worktree "*) path="${f#worktree }" ;;
      # The `branch` field follows its record's `worktree` field, so the path
      # is already known when the branch is read.
      "branch "*)   if [ "${f#branch }" = "$1" ]; then printf '%s\0' "$path"; return 0; fi ;;
    esac
  done < <(g worktree list --porcelain -z 2>/dev/null)
  if [ "$n" -eq 0 ]; then
    # git < 2.36: the option above is rejected and stdout is empty.
    while IFS= read -r f; do
      case "$f" in
        "worktree "*) path="${f#worktree }" ;;
        "branch $1")  printf '%s\0' "$path"; return 0 ;;
      esac
    done < <(g worktree list --porcelain 2>/dev/null)
  fi
  return 0
}

TIP="" BASESHA="" MB=""
FILES=""   # changed paths, base...branch

check_branch() {
  TIP="$(g rev-parse --verify --quiet "$BRANCH^{commit}")"
  if [ -z "$TIP" ]; then row FAIL branch "'$BRANCH' does not resolve to a commit"; return 1; fi
  row PASS branch "$BRANCH @ ${TIP:0:10}"
  BASESHA="$(g rev-parse --verify --quiet "$BASE^{commit}")"
  if [ -z "$BASESHA" ]; then row FAIL base "'$BASE' does not resolve"; return 1; fi
  # `git merge-base` exits non-zero when the histories are UNRELATED. That
  # non-zero was this function's return value, so `if check_branch; then`
  # skipped EVERY remaining check and the script fell through to
  # "VERDICT: PASS" -- the single case that must never pass reported green.
  # (a24-4976 carries root f667b8bf; r23-c28's root is e2aa55d0.)
  MB="$(g merge-base "$BASESHA" "$TIP")" || true
  if [ -z "$MB" ]; then
    row FAIL base "no common ancestor with $BASE -- UNRELATED HISTORIES (roots: $(g rev-list --max-parents=0 "$TIP" | head -1 | cut -c1-10) vs $(g rev-list --max-parents=0 "$BASESHA" | head -1 | cut -c1-10)); not pickable as-is"
    return 1
  fi
  return 0
}

check_reported() {
  [ -n "$REPORTED" ] || { row SKIP reported-sha "no --reported-sha given"; return; }
  local r; r="$(g rev-parse --verify --quiet "$REPORTED^{commit}")"
  if [ -z "$r" ]; then row FAIL reported-sha "'$REPORTED' is not a commit in this repo"; return; fi
  if [ "$r" = "$TIP" ]; then row PASS reported-sha "${r:0:10} is the branch tip"; return; fi
  local where
  if g merge-base --is-ancestor "$r" "$TIP"; then
    where="it is IN the branch, $(g rev-list --count "$r..$TIP") commit(s) behind the tip"
  else
    local brs; brs="$(g branch -a --contains "$r" --format='%(refname:short)' 2>/dev/null | head -n 3 | paste -sd,)"
    if [ -n "$brs" ]; then where="not in $BRANCH; contained in: $brs"
    else where="DANGLING (in no branch; an amended or reset commit?)"; fi
  fi
  row FAIL reported-sha "${r:0:10} != tip ${TIP:0:10}; $where"
}

check_base() {
  local behind; behind="$(g rev-list --count "$TIP..$BASESHA")"
  if g merge-base --is-ancestor "$BASESHA" "$TIP"; then
    row PASS base "$BASE (${BASESHA:0:10}) is an ancestor; behind base by 0"
  else
    row FAIL base "$BASE (${BASESHA:0:10}) is NOT an ancestor; behind base by $behind — rebase the lane"
  fi
}

check_commits() {
  local n; n="$(g rev-list --count "$BASESHA..$TIP")"
  if [ "$n" -eq 0 ]; then row FAIL commits "$BASE..$BRANCH is empty"; return 1; fi
  row PASS commits "$n commit(s) in $BASE..$BRANCH"
  g log --reverse --format='%h %s' "$BASESHA..$TIP" | cut -c1-90 | indent
}

check_trailers() {
  local out
  if out="$(cd "$REPO" && python3 "$HERE/check_commit_trailers.py" --range "$BASESHA..$TIP" 2>&1)"; then
    row PASS trailers "exactly the mandated trailer on every commit"
  else
    row FAIL trailers "check_commit_trailers.py found violations:"
    printf '%s\n' "$out" | indent
  fi
}

check_author() {
  local want="${AUTHOR:-$(g log -1 --format='%an <%ae>' "$BASESHA")}" a bad="" odd="" aname
  while IFS= read -r a; do
    [ -n "$a" ] || continue
    [ "$a" = "$want" ] && continue
    # A leaked identity: an agent that ran `git config user.*` (CLAUDE.md
    # forbids it) names itself, e.g. "Claude Opus 5 <noreply@…>" (seen on
    # main), or leaves the name or email empty. Only the NAME is tested: the
    # harness default identity itself uses an anthropic address.
    #
    # The name is matched with a HERE-STRING, never with a pipe: `grep -q`
    # exits at the FIRST match and closes the read end, so a producer that
    # still has bytes to write dies of SIGPIPE -- and `set -o pipefail` then
    # hands the PIPELINE's status (141) to the caller, which reads "no leak"
    # for a name that names one.  A false miss HERE is a SILENT GREEN: the
    # author row says PASS while the leak is there.
    #
    # `<<<` appends a newline, so an EMPTY name becomes one empty line and
    # would match `^ *$` -- the old `printf '%s' ""` produced NO line at all,
    # so an empty name was never matched by that alternative.  The guard
    # keeps that verdict exactly as it was: an empty name stays "odd", not
    # "bad".  (That the empty name is not caught at all is a SEPARATE
    # defect; it is not this lane's to change here.)
    aname="${a%% <*}"
    if { [ -n "$aname" ] && grep -qiE 'claude|^ *$' <<<"$aname"; } || [[ "$a" == *"<>" ]]; then bad+="$a; "
    else odd+="$a; "; fi
  done < <(g log --format='%an <%ae>' "$BASESHA..$TIP" | sort -u)
  if [ -n "$bad" ]; then row FAIL author "looks like a git-config leak: ${bad%; }"
  elif [ -n "$odd" ]; then row WARN author "differs from expected '$want': ${odd%; }"
  else row PASS author "$want"; fi
}

check_files() {
  FILES="$(g diff --name-only "$MB" "$TIP")"
  row PASS files "$(g diff --shortstat "$MB" "$TIP" | sed 's/^ *//')"
  g diff --stat=100 "$MB" "$TIP" | sed '$d' | head -n 25 | indent
}

check_grant() {
  [ -n "$GRANT" ] || { row SKIP grant "no --grant given"; return; }
  local f glob ok out="" IFS_SAVE="$IFS" globs
  IFS=',' read -ra globs <<< "$GRANT"; IFS="$IFS_SAVE"
  while IFS= read -r f; do
    [ -n "$f" ] || continue
    ok=0
    for glob in "${globs[@]}"; do
      # shellcheck disable=SC2053  # the glob is meant to match as a pattern
      [[ "$f" == $glob ]] && { ok=1; break; }
    done
    [ "$ok" -eq 1 ] || out+="$f"$'\n'
  done <<< "$FILES"
  if [ -z "$out" ]; then row PASS grant "every changed file matches $GRANT"
  else row WARN grant "$(printf '%s' "$out" | grep -c .) file(s) outside $GRANT:"; printf '%s' "$out" | indent; fi
}

check_scripts() {
  # A script that hardcodes an absolute checkout path runs against the wrong
  # tree from any other worktree; ratchet #3413 fails a gate cycle for it.
  local pat='^[^#]*/home/[A-Za-z0-9_.-]+' f hits="" wt wt_disp untracked=""
  while IFS= read -r f; do
    [ -n "$f" ] || continue
    # The file's bytes are matched with a HERE-STRING, never with a pipe:
    # `grep -q` exits at the FIRST match and closes the read end, so `git
    # show` -- which still has bytes to write -- dies of SIGPIPE, and `set -o
    # pipefail` then hands the PIPELINE's status (141) to the caller, which
    # reads "no absolute path" for a file that has one.  A false miss HERE
    # is a SILENT GREEN: the scripts row says PASS while the hardcoded path
    # is there.
    grep -qE "$pat" <<<"$(g show "$TIP:$f" 2>/dev/null)" && hits+="$f "
  done < <(g diff --name-only --diff-filter=AM "$MB" "$TIP" -- 'scripts/*.sh' 'scripts/**/*.sh' 'scripts/hooks/*')
  wt=""
  IFS= read -r -d '' wt < <(wt_for_branch "refs/heads/$BRANCH")
  if [ -n "$wt" ] && [ -d "$wt" ]; then
    while IFS= read -r f; do
      [ -n "$f" ] || continue
      untracked+="$f "
      case "$f" in *.sh|scripts/hooks/*) grep -qE "$pat" "$wt/$f" 2>/dev/null && hits+="$f(untracked) " ;; esac
    done < <(git -C "$wt" ls-files --others --exclude-standard -- scripts/)
  fi
  # The worktree path may carry a NEWLINE (#10383).  A row is ONE line, so
  # the path is shown with its control bytes as '?' -- the row must stay
  # readable and one line per row, because this tool gates the picks.
  wt_disp="$(printf '%s' "$wt" | tr '\000-\037\177' '?')"
  if [ -n "$hits" ]; then row FAIL scripts "hardcoded absolute /home path (#3413): $hits"
  elif [ -n "$untracked" ]; then row WARN scripts "untracked in $wt_disp (not in the handback): $untracked"
  else row PASS scripts "no new scripts/*.sh or scripts/hooks/* with a hardcoded /home path"; fi
}

check_needles() {
  local out n
  if ! out="$(python3 "$HERE/pregate_stale_needles.py" --repo "$REPO" --from-ref \
                --base "$MB" --head "$TIP" 2>&1)"; then
    row WARN needles "pregate_stale_needles.py did not run cleanly:"; printf '%s\n' "$out" | tail -n 5 | indent; return
  fi
  n="$(printf '%s\n' "$out" | grep -c 'CANDIDATE')"
  if [ "$n" -eq 0 ]; then row PASS needles "$(printf '%s\n' "$out" | head -n 1)"
  else row WARN needles "$n candidate stale needle(s) — a renamed diagnostic?"; printf '%s\n' "$out" | grep CANDIDATE | indent; fi
}

check_named_tests() {
  # Identifiers in the commit messages that look like a gtest `Suite.name` or a
  # tests/ path must exist at the tip; a test named in a message but absent from
  # the tree is a renamed, deleted or never-committed row.
  local msgs id suite name missing="" n=0
  msgs="$(g log --format=%B "$BASESHA..$TIP")"
  while IFS= read -r id; do
    [ -n "$id" ] || continue
    n=$((n + 1))
    if [[ "$id" == tests/* ]]; then
      g cat-file -e "$TIP:$id" 2>/dev/null || \
        g cat-file -e "$TIP:scripts/gate/$id" 2>/dev/null || missing+="$id "
    elif [[ "$id" == scripts/* ]]; then
      g cat-file -e "$TIP:$id" 2>/dev/null || missing+="$id "
    else
      suite="${id%%.*}"; name="${id#*.}"
      g grep -qE "\\b$suite\\b.*\\b$name\\b" "$TIP" -- tests/ scripts/gate/tests/ 2>/dev/null || missing+="$id "
    fi
  done < <( { printf '%s\n' "$msgs" | grep -oE '\btests/[-A-Za-z0-9_./-]+\.(cpp|hpp|bzl|py|tsv)\b'
              printf '%s\n' "$msgs" | grep -oE '\b[A-Z][A-Za-z0-9_]{2,}\.[A-Za-z_][A-Za-z0-9_]{2,}\b' \
                | grep -vE '\.(md|py|sh|cpp|hpp|bzl|txt|tsv|json|log|cmake)$'
            } | sort -u )
  if [ "$n" -eq 0 ]; then row SKIP named-tests "no Suite.name or tests/ path in the commit messages"
  elif [ -z "$missing" ]; then row PASS named-tests "all $n named test(s) found at the tip"
  else row WARN named-tests "named in a commit message but not found at the tip: $missing"; fi
}

check_reverts() {
  # A lane that hits a wall records it and pushes on. A REVERT/UAF/NOT LANDED
  # commit in the branch's own history is therefore a blocking finding the
  # candidate diff cannot show: `git show <sha>` is three-way against <sha>^, so
  # when the revert IS the parent, the candidate reads as a clean forward fix.
  # R28: a reviewer returned PICK on a codegen commit whose own parent was
  # "REVERT fix #NNNN: ... introduces a UAF" recording an ASan heap-use-after-free.
  # Scan the branch's ancestry and make the lane answer why it was reverted.
  local hits="" depth="${HANDBACK_REVERT_DEPTH:-12}"
  # Anchored to the START of the subject for REVERT: a commit that merely
  # *mentions* one ("surface a REVERT/UAF ancestor before a pick" — this
  # file's own history) is not itself a revert. Anchoring still catches the
  # real shape, "REVERT fix #5434: ... introduces a UAF".
  #
  # --skip=1: scan ANCESTORS, not the candidate. The candidate is the thing
  # being judged, and a soundness FIX legitimately names the defect it fixes
  # ("retire #4832's operand release in record .Equals: use-after-free",
  # R28) — matching that would WARN every correct repair of a UAF. The revert
  # that matters is always in the ancestry (R28 #5434: the candidate's own
  # parent was the REVERT).
  while IFS= read -r line; do
    [ -n "$line" ] || continue
    hits+="$line"$'\n'
  done < <(g log --first-parent -n "$depth" --skip=1 --format='%h %s' "$TIP" 2>/dev/null \
             | grep -iE '^([0-9a-f]+ )?[^ ]*(revert|reverted)[^ ]* |not landed|not-landed|superseded by|unsafe:|do not land')
  if [ -z "$hits" ]; then
    row PASS reverts "no revert/UAF marker in the last $depth first-parent commits"
  else
    row WARN reverts "ancestor records a revert or unsoundness — the candidate MUST explain why it is now landable:"
    printf '%s' "$hits" | indent
  fi
}

verdict_declarations() {
  # Print the lines of $1 that DECLARE a review verdict.  Exit 1 if there are
  # any, 0 if there are none, 2 if the file could not be read.
  #
  # THE DETECTOR LIVES IN scripts/verdict_tokens.py, beside the NAME-SCOPED
  # HARVEST that reads the SAME rule out of the run's reviews/ directory.
  # One rule, one implementation: a harvest that re-implemented the rule
  # would drift from the row that enforces it, and the drift would be silent.
  python3 "$HERE/verdict_tokens.py" --declarations "$1"
}

check_verdict_token() {
  # A PRODUCER's handback describes work; it does not accept or reject it.
  #
  # WHY. In R44 three producer handbacks ended with a verdict line, and two
  # reviewers flagged it independently (rev-n27, rev-n33). A verdict is a
  # REVIEW's word: every review report in a run is REQUIRED to end in exactly
  # one verdict line, and that line is the coordinator's harvest key. A
  # producer handback that carries one puts a review verdict on a branch that
  # had NO review at all. Worse, one producer handback ended with the token
  # "NO VERDICT", which IS a review verdict (the review contract's escape for
  # a review that could not be completed).
  #
  # THE HAZARD, AND WHY THE RULE IS POSITIONAL ON PURPOSE (#10332).  This row
  # used to name a hazard that was NOT positional -- "a coordinator grepping
  # for the LAST VERDICT: line" -- while the rule it enforced WAS positional,
  # and the issue recorded the mismatch.  MEASURED on this run's producer
  # handbacks -- the run's `logs/*.handback.md` corpus MINUS the #10332 lane's
  # own handback, a 357-file snapshot: 18 lines in 16 handbacks whose VALUE
  # is a real verdict token and that this row does NOT flag -- 15 mid-line, 2
  # in a table cell, 1 that closes a bracket it did not open.  (The corpus
  # GROWS as lanes land, so this is a snapshot figure and not a standing one.
  # The figure this comment carried before was measured over the LIVE corpus
  # instead, which already held the measuring lane's own still-being-written
  # handback, so it never described this corpus; rev-n81's note N2 re-measured
  # the 18 / 16 on it.)
  #
  # The mismatch is CLOSED, and it is closed by changing the HARVEST, not the
  # rule.  rev-n57 §6c ruled on the issue's three options and REQUIRED (b):
  # the harvest is NAME-SCOPED.  The coordinator reads the run's `reviews/`
  # directory -- one file per review -- and takes each report's TERMINAL
  # verdict line, mechanically:
  #
  #     scripts/verdict_tokens.py --harvest <run>/reviews
  #
  # The harvest NEVER reads the producer handbacks, so a handback's mid-line
  # verdict token is a MENTION the harvest cannot see, and the POSITIONAL
  # rule below is exactly right.  Option (a) -- a token-based rule -- was
  # REFUSED: it fires on the corpus's honest prose, and a check that flags
  # honest prose gets disabled, which is worse than the gap.
  #
  # WHAT COUNTS. Only a line that DECLARES a verdict: after the leading
  # whitespace, the markdown block-quote and list markers, a HEADING marker and
  # any bold or italic marks -- BOTH flavours, "**" and "__" as well as "*" and
  # "_" -- are stripped from the front, and the closing emphasis marks are
  # stripped from the back, so the line must BEGIN with "VERDICT:" (or with
  # the bare "NO VERDICT"); the LABEL may carry its own emphasis
  # ("**VERDICT:** ACCEPT"); or the line must be ONE inline-code span whose
  # content declares one ("`VERDICT: ACCEPT`" alone).  Prose that MENTIONS a
  # verdict -- mid-line, or inside a code span that carries other text -- is
  # not a declaration and does not fire: a check that flags honest prose gets
  # disabled, which is worse than the gap (the standing lesson from the
  # drift-pin broadening).
  #
  # TWO NARROWINGS, each measured on this run's real handbacks (rev-n45's
  # note N3: of the run's 340 producer handbacks, 11 would FAIL this row and
  # 3 of them for honest prose):
  #
  #   * a BLOCK-QUOTED line is a quotation -- someone else's text -- and
  #     declares a verdict only when the quote IS the verdict and nothing
  #     else.  "> VERDICT: ACCEPT" declares; "> **NO VERDICT**: the review
  #     could not be completed ..." does not, and two lanes that were
  #     EDITING docs/ops/review-contract.md quoted its own verdict bullet
  #     that way.
  #   * a line that closes a bracket it did not open is a FRAGMENT of an
  #     earlier line, so a token at its start sits inside a bracketed span
  #     that began earlier: prose, not a declaration.  An extra OPENER is
  #     not a fragment -- a parenthetical gloss may span lines.
  #
  # WHAT THE NARROWINGS DO NOT COVER, STATED HONESTLY.  They are CLASS
  # exemptions, not a proof.  The comment used to claim that they "keep every
  # DECLARING shape failing, including every emphasis variant of one"; that
  # was FALSE (rev-n57 §2c: the label-only emphasis and the
  # underscore-plus-gloss families slipped through) and the rule has been
  # WIDENED so that the emphasis claim is TRUE: every emphasis variant of a
  # declaration fires (MEASURED: 14 of 14), the heading marker fires, the
  # label-only emphasis fires and the underscore-plus-gloss family fires.
  # Three shapes are still exemptions, on purpose, and they are NAMED here
  # instead of being papered over: a struck-through line ("~~VERDICT:
  # ACCEPT~~" -- cancelled text), a block quote carrying a trailing gloss
  # ("> VERDICT: ACCEPT -- see notes") and an unmatched closer ("VERDICT:
  # ACCEPT)").
  #
  # WHICH FILE.  Exactly the one --handback names (or $BEZEL_HANDBACK).  A
  # REVIEW report is REQUIRED to end in a verdict line, so the row refuses to
  # judge a path that is not named like a producer handback
  # (<lane>.handback.md): it warns, and says so.  The DOCUMENTED invocation
  # passes --handback (the runbook's "A lane hands back" row, the peer
  # contract's step 4 and docs/ops/triggers.md), so the row is not inert.
  local path="$HANDBACK" hits="" rc=0 base
  if [ -z "$path" ]; then
    row SKIP verdict-token "no --handback given (BEZEL_HANDBACK unset) - the producer handback's verdict token is not checked"
    return
  fi
  if [ ! -f "$path" ]; then
    row WARN verdict-token "the handback file is not there: $path - the producer handback's verdict token is not checked"
    return
  fi
  base="$(basename -- "$path")"
  case "$base" in
    *.handback.md) : ;;
    *) row WARN verdict-token "$base is not named like a producer handback (<lane>.handback.md); a REVIEW report is REQUIRED to end in a verdict line, so this row does not judge it"; return ;;
  esac
  hits="$(verdict_declarations "$path" 2>&1)" || rc=$?
  if [ "$rc" -eq 2 ]; then
    row WARN verdict-token "the handback file could not be read - the producer handback's verdict token is not checked:"
    printf '%s\n' "$hits" | indent
    return
  fi
  if [ "$rc" -eq 0 ]; then
    row PASS verdict-token "the producer handback declares no review verdict"
    return
  fi
  row FAIL verdict-token "the producer handback DECLARES a review verdict - a verdict belongs in a REVIEW report, and the harvest reads the run's reviews/ directory by name, so a handback that renders one puts a review verdict on a branch that has NO review. Say the verdict in prose instead:"
  printf '%s\n' "$hits" | indent
}

check_ratchets() {
  # #10295: the ratchet sweep, run on the TREE UNDER REVIEW.
  #
  # WHY this row exists. The review contract's check 12 tells a reviewer to
  # run scripts/ratchet_sweep.sh on the tree under review, but prose is
  # unenforced: in R44 three RED ratchets reached staging through ACCEPT /
  # ACCEPT-W-NOTES reviews because no reviewer ran the sweep (#10295). This row
  # is the mechanical half of that check, and it runs BEFORE a reviewer is
  # dispatched, so a red tree never reaches the review queue. It cannot drift:
  # ratchet_sweep.sh DERIVES its check list from the gate
  # (scripts/gate_full_cycle.sh) instead of repeating it here.
  #
  # THE THREE OUTCOMES, and why the third is neither PASS nor FAIL.
  #   PASS - the sweep is green on the tree under review.
  #   FAIL - a ratchet is RED there. That is a finding, not a note:
  #     review-contract check 12 says a RED the reviewed commit introduced is a
  #     REJECT, and a RED that is pre-existing on the base must be MEASURED
  #     against the base and named in the report.
  #   WARN - the sweep COULD NOT MEASURE. A ratchet that cannot run refuses
  #     to report green: check_internal_residual exits 2 with "build/bezelc is
  #     STALE (...)" when the tree's compiler is older than its newest src/
  #     file (#5011), and check_dangling_capture exits 2 when there is no
  #     compile database. The sweep counts every non-zero exit as a RED, so a
  #     naive "FAIL on non-zero" would manufacture a false red out of a stale
  #     binary -- which this run has already been fooled by once. A refusal is
  #     therefore a state of its own: the sweep did not measure, and the row
  #     says what to do about it.
  #
  # THE TWO RED CLASSES, AND WHY THE EXIT CODE ALONE CANNOT TELL THEM APART
  # (#10375).  The sweep has TWO ways to call a ratchet RED:
  #   1. the checker exited non-zero -- a finding (exit 1) or a refusal
  #      (exit 2);
  #   2. the checker exited ZERO but printed NO ratchet identity, so its
  #      verdict names no tree and cannot be traced to one (#10365).
  # Class 2 has rc2 == 0 on a direct re-run, so a row that classified a RED
  # by its exit code alone read class 2 as "refused to measure" and reported a
  # WARN -- while the SWEEP reported a RED and scripts/pregate.sh judges the
  # sweep by its exit code, so the gate refused to launch.  A protection that
  # reports green-ish to a reviewer and red to the gate is the shape this
  # family keeps paying for, so the row now re-derives the sweep's OWN
  # predicate on the bytes the re-run printed (see the classification loop
  # below).  MEASURED before the change: on the real tree with
  # scripts/check_coverage_currency.py reverted to the base (md5-proven), the
  # sweep said "1 of 28 RED" and this row said WARN; after it, the same tree
  # says FAIL and names the ratchet.
  #
  # THE CONDITION ON THAT INVARIANT. "A ratchet that cannot run refuses to
  # report green" is a property of the REPO'S OWN sweep, and this row
  # DELEGATES to the tree under review's own scripts/ratchet_sweep.sh:
  # measuring a tree with the tree's own tools is exactly what a gate on that
  # tree would do, and using the coordinator's copy would be the wrong-tree
  # measurement. So the row's PASS is only as trustworthy as THAT sweep: a
  # commit that edits scripts/ratchet_sweep.sh (or a scripts/check_*.py) so an
  # exit-2 refusal is no longer a RED weakens THIS ROW's verdict too.
  # MEASURED by rev-n29 on a scratch branch: the row reported "PASS
  # ratchet-sweep ratchet_sweep: 26/26 PASS" while two ratchets refused to
  # measure. That is DELIBERATE, not an oversight: the gate has the same
  # property, and a commit that edits a gate verdict path is out of a lane's
  # scope and gets its own review. A commit touching those files is therefore
  # NOT protected by this row and still needs review-contract check 12's
  # human sweep on the reviewed SHA. The sweep's own fail-closed exit code is
  # pinned by scripts/gate/tests/test_handback_check_ratchet_row.py, so such
  # a weakening is caught by the self-test suite instead of by this row.
  #
  # THE SWEEP MAY ANSWER FROM ITS STORE. When this very state was swept before
  # and was all PASS, the summary line says "reused: measured <when>". A RED is
  # never stored, and scripts/pregate.sh sweeps with --fresh.
  #
  # The tree under review is the branch TIP, and it is measured in the
  # worktree that has the branch checked out: that worktree is the tip's tree
  # (git keeps a branch's worktree at the branch ref) AND it is the only tree
  # that carries a build/ to measure with. A worktree with uncommitted
  # changes is a DIFFERENT tree -- measuring it would be the wrong-tree
  # measurement the runbook warns about (Gate protocol, step 4) -- so the row
  # reports that it could not measure instead of measuring the wrong tree.
  local wt head dirty out rc summary reds viol refuse why chk out2 rc2
  # NOT the record-oriented read above, ON PURPOSE (#10383).  This site is
  # FAIL-CLOSED: a truncated path fails `[ -d "$wt" ]`, so the row REFUSES to
  # sweep and says so in a WARN ("the tree under review could not be swept")
  # instead of sweeping a prefix that names no worktree.  That is the RIGHT
  # outcome, not a lucky one -- sweeping the truncated path would be
  # strictly WORSE, because `git -C "<prefix>" rev-parse HEAD` searches UP the
  # directory tree and can return a DIFFERENT repository's HEAD, i.e. exactly
  # the wrong-tree measurement the runbook warns about.  #10383 owns the
  # `scripts` row above, whose read was FAIL-OPEN; changing this one would
  # redefine the ratchet-sweep ROW's behaviour, which that issue does not own.
  wt="$(g worktree list --porcelain | awk -v b="refs/heads/$BRANCH" '/^worktree /{w=substr($0,10)} $0=="branch " b {print w}')"
  if [ -z "$wt" ] || [ ! -d "$wt" ]; then
    row WARN ratchet-sweep "no worktree has $BRANCH checked out - the tree under review could not be swept"
    return
  fi
  if [ ! -r "$wt/scripts/ratchet_sweep.sh" ]; then
    row WARN ratchet-sweep "$wt/scripts/ratchet_sweep.sh is not there - the tree under review could not be swept"
    return
  fi
  head="$(git -C "$wt" rev-parse --verify --quiet HEAD)"
  if [ "$head" != "$TIP" ]; then
    row WARN ratchet-sweep "the worktree with $BRANCH checked out is at ${head:0:10}, not the tip ${TIP:0:10} - the tree under review could not be swept"
    return
  fi
  dirty="$(git -C "$wt" status --porcelain | head -n 10)"
  if [ -n "$dirty" ]; then
    row WARN ratchet-sweep "the worktree with $BRANCH checked out has uncommitted changes - the tree under review could not be swept (the tree under review is the TIP: commit, remove or move them aside, then re-run):"
    printf '%s\n' "$dirty" | indent
    return
  fi
  out="$(cd "$wt" && timeout 900 bash scripts/ratchet_sweep.sh 2>&1)"; rc=$?
  summary="$(printf '%s\n' "$out" | grep -E '^ratchet_sweep: ' | tail -n 1)"
  reds="$(printf '%s\n' "$out" | grep -E '^[A-Za-z0-9_.-]+[[:space:]]+FAIL$' | awk '{print $1}')"
  if [ "$rc" -eq 0 ] && [ -z "$reds" ]; then
    row PASS ratchet-sweep "${summary:-the sweep is green on the tree under review}"
    return
  fi
  if [ -z "$reds" ]; then
    if [ "$rc" -eq 124 ]; then
      # The sweep was still running when the cap hit: it measured PART of the
      # tree. That is the same state as a refusal -- the tree is not
      # certified, but nothing was violated.
      row WARN ratchet-sweep "the sweep did not finish within 900 s - the tree under review is NOT certified; re-run it when the machine is quieter"
      return
    fi
    # The sweep died, or derived no checks: it measured nothing. Fail closed
    # -- a sweep that measured nothing must never look green.
    row FAIL ratchet-sweep "the sweep did not run (exit $rc) - the tree under review is NOT certified (${summary:-no summary line}):"
    printf '%s\n' "$out" | tail -n 6 | indent
    return
  fi
  # Classify every RED. The repo's own convention separates the two cases:
  # "a ratchet that cannot run must never report green" -> exit 2 (a refusal
  # to measure), a violation -> exit 1. The sweep counts every non-zero exit
  # as a RED, so a refusal would be manufactured into a red; re-run each RED
  # check alone and read its exit code. (The re-run is cheap in the refusal
  # case: the guards run before any measurement.)
  viol=""; refuse=""; why=""
  for chk in $reds; do
    if [ ! -r "$wt/scripts/$chk.py" ]; then
      viol="$viol $chk"
      why="$why
$chk: the tree has no scripts/$chk.py, so its RED cannot be classified - treated as a violation"
      continue
    fi
    out2="$(cd "$wt" && timeout 600 python3 "scripts/$chk.py" --strict 2>&1)"; rc2=$?
    # #10375: class 2 of the two RED classes -- the checker exited ZERO but
    # printed NO ratchet identity -- is a VIOLATION here too, and the exit
    # code alone cannot see it (rc2 == 0).  So the row re-derives the sweep's
    # OWN predicate on the bytes the re-run printed: a checker that exited 0
    # and printed no identity is the class the sweep calls RED, and a RED
    # the row downgrades to a WARN is a protection that reports green-ish to
    # a reviewer while the gate refuses to launch.
    #
    # The predicate is the SWEEP's own regex (scripts/ratchet_sweep.sh), kept
    # in step with it -- and the step is PINNED, not merely asserted in this
    # comment.  #10381: the pin that shipped with #10375 held in only 2 of 6
    # directions, and the direction that reproduces #10375 with the suite
    # green was one of the four that did NOT hold, so the mechanism that
    # exists to make this copy safe did not catch the case it exists for.
    # The reason is structural, and it is worth naming: this row consults its
    # copy of the predicate only where the sweep already had a RED, so the
    # rows could reach it in the NEGATIVE direction ("this output has NO
    # identity") and in the POSITIVE one ("this output HAS one") -- but never
    # where the two copies DISAGREE about a shape both of them see, which is
    # exactly where the sweep calls RED and this row called WARN.
    #
    # So the pin is now THREE rows in
    # scripts/gate/tests/test_handback_check_ratchet_row.py, and each covers
    # a direction the other two cannot:
    #   * the two copies must be the SAME TEXT -- so ANY drift between them,
    #     in either direction, on any shape, turns a test red;
    #   * the identity scripts/ratchet_identity.py REALLY emits must be
    #     ACCEPTED by both copies -- so a change to the shape both copies
    #     encode turns a test red too; and
    #   * this row must FAIL a checker whose output the sweep rejects -- the
    #     shape the sweep calls RED and this row would call green, which is
    #     the direction that reproduces #10375.
    #
    # WHAT THE PIN DOES NOT COVER, so the claim is not a blanket one: a
    # change applied to BOTH copies AND to the module at once leaves every
    # row green.  That is correct -- then nothing has diverged -- but it does
    # mean the pin certifies the two copies' AGREEMENT and their agreement
    # with the module's shape, not that either copy is the RIGHT predicate.
    # That is what the sweep's own contract row is for.
    #
    # ONLY rc2 == 0 is re-classified.  exit 1 stays a violation, exit 2 stays
    # a refusal, and every other exit code keeps its "did not reproduce"
    # meaning: this ADDS a class, it does not move an existing one.
    #
    # The identity is asked with a HERE-STRING, never with a pipe: `grep -q`
    # exits at the FIRST match and closes the read end, so a checker whose
    # output is longer than the pipe holds still has bytes to write, dies of
    # SIGPIPE, and `set -o pipefail` then hands the PIPELINE's status (141)
    # to the caller -- which reads "printed NO ratchet identity" for a
    # checker that printed one.  A false miss HERE is a FALSE RED: this row
    # reports a VIOLATION that is not there, and the handback check FAILs on
    # a clean tree.
    if [ "$rc2" -eq 0 ] && ! grep -qE '\[tree=[^]]+ @ [^]]+ checker=[^]]+ dirty=(yes|no|unknown)\]' <<<"$out2"; then
      viol="$viol $chk"
      why="$why
$chk: VIOLATION (exit 0, but it printed NO ratchet identity) - its verdict names no tree, so it cannot be traced to one (#10365). The sweep calls this RED too, and the gate judges the sweep by its exit code, so no gate may be launched on this tree.
$(printf '%s\n' "$out2" | head -n 3 | sed 's/^/| /')"
      continue
    fi
    # #11332: A TREE WHOSE STATE WAS NOT MEASURED is not a clean tree.  The
    # identity says `dirty=unknown` when `git status` gave no answer, and a
    # ratchet that certifies a tree whose state it does not know certifies
    # nothing -- so the third value is a VIOLATION here too, with its own
    # message (the checker DID print an identity, so the row above does not
    # apply).  The two copies of the predicate must agree, so this row and
    # the sweep's own check take the same shape.
    if [ "$rc2" -eq 0 ] && grep -qE '\[tree=[^]]+ @ [^]]+ checker=[^]]+ dirty=unknown\]' <<<"$out2"; then
      viol="$viol $chk"
      why="$why
$chk: VIOLATION (exit 0, but it printed dirty=unknown) - the tree state was NOT MEASURED (git status gave no answer), so its verdict names no state (#11332). The sweep calls this RED too, and the gate judges the sweep by its exit code, so no gate may be launched on this tree.
$(printf '%s\n' "$out2" | head -n 3 | sed 's/^/| /')"
      continue
    fi
    if [ "$rc2" -eq 1 ]; then
      viol="$viol $chk"
      why="$why
$chk: VIOLATION (exit 1)
$(printf '%s\n' "$out2" | head -n 3 | sed 's/^/| /')"
    else
      refuse="$refuse $chk"
      if [ "$rc2" -eq 2 ]; then
        why="$why
$chk: refused to measure (exit 2) - it would not report green
$(printf '%s\n' "$out2" | head -n 3 | sed 's/^/| /')"
      elif [ "$rc2" -eq 124 ]; then
        why="$why
$chk: did not finish within 600 s (the sweep's own per-check budget is 300 s) - NOT certified"
      else
        why="$why
$chk: its sweep RED did not reproduce on a direct re-run (exit $rc2) - NOT certified"
      fi
    fi
  done
  if [ -z "$viol" ]; then
    row WARN ratchet-sweep "the sweep could NOT measure: $(printf '%s' "$refuse" | wc -w | tr -d ' ') ratchet(s) refused to measure - do what each names below and re-run; the other ratchet(s) PASSED (${summary})"
    printf '%s\n' "${why#$'\n'}" | indent
    return
  fi
  row FAIL ratchet-sweep "$(printf '%s' "$viol" | wc -w | tr -d ' ') RED on the tree under review: $(printf '%s' "$viol" | sed 's/^ *//' | paste -sd, -) (${summary}). A RED the commit introduced is a REJECT; a RED that is pre-existing on the base must be MEASURED against the base and named (review-contract check 12)."
  printf '%s\n' "${why#$'\n'}" | indent
}

echo "handback_check: $BRANCH vs $BASE  (repo $REPO)"
if check_branch; then
  check_reported
  check_base
  if check_commits; then
    check_trailers; check_author; check_files; check_grant
    check_scripts; check_needles; check_named_tests; check_reverts
    check_verdict_token; check_ratchets
  fi
fi
if [ "$NFAIL" -gt 0 ]; then echo "VERDICT: FAIL ($NFAIL fail, $NWARN warn)"; exit 1; fi
if [ "$NWARN" -gt 0 ]; then echo "VERDICT: PASS-WITH-WARNINGS ($NWARN warn) — read them"; exit 0; fi
echo "VERDICT: PASS"
