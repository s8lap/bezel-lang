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
  local want="${AUTHOR:-$(g log -1 --format='%an <%ae>' "$BASESHA")}" a bad="" odd=""
  while IFS= read -r a; do
    [ -n "$a" ] || continue
    [ "$a" = "$want" ] && continue
    # A leaked identity: an agent that ran `git config user.*` (CLAUDE.md
    # forbids it) names itself, e.g. "Claude Opus 5 <noreply@…>" (seen on
    # main), or leaves the name or email empty. Only the NAME is tested: the
    # harness default identity itself uses an anthropic address.
    if printf '%s' "${a%% <*}" | grep -qiE 'claude|^ *$' || [[ "$a" == *"<>" ]]; then bad+="$a; "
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
  local pat='^[^#]*/home/[A-Za-z0-9_.-]+' f hits="" wt untracked=""
  while IFS= read -r f; do
    [ -n "$f" ] || continue
    g show "$TIP:$f" 2>/dev/null | grep -qE "$pat" && hits+="$f "
  done < <(g diff --name-only --diff-filter=AM "$MB" "$TIP" -- 'scripts/*.sh' 'scripts/**/*.sh' 'scripts/hooks/*')
  wt="$(g worktree list --porcelain | awk -v b="refs/heads/$BRANCH" '/^worktree /{w=substr($0,10)} $0=="branch " b {print w}')"
  if [ -n "$wt" ] && [ -d "$wt" ]; then
    while IFS= read -r f; do
      [ -n "$f" ] || continue
      untracked+="$f "
      case "$f" in *.sh|scripts/hooks/*) grep -qE "$pat" "$wt/$f" 2>/dev/null && hits+="$f(untracked) " ;; esac
    done < <(git -C "$wt" ls-files --others --exclude-standard -- scripts/)
  fi
  if [ -n "$hits" ]; then row FAIL scripts "hardcoded absolute /home path (#3413): $hits"
  elif [ -n "$untracked" ]; then row WARN scripts "untracked in $wt (not in the handback): $untracked"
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
  python3 - "$1" <<'PY'
import re
import sys

# The CLOSED verdict-token set: the review contract's verdict list (ACCEPT,
# ACCEPT-W-NOTES, ACCEPT-HOLD, REJECT, NO VERDICT) plus this script's own
# verdicts (PASS, PASS-WITH-WARNINGS, FAIL).  Nothing else is a verdict and
# nothing is invented here; the alternatives are ordered longest-first so
# ACCEPT-W-NOTES is not read as ACCEPT.
TOKENS = ("ACCEPT-W-NOTES", "ACCEPT-HOLD", "PASS-WITH-WARNINGS",
          "NO VERDICT", "ACCEPT", "PASS", "FAIL", "REJECT")
_DECL = re.compile(r"^(?:VERDICT:[ \t]*(?:%s)|NO VERDICT)"
                   % "|".join(re.escape(t) for t in TOKENS))
_BOUND = re.compile(r"[A-Za-z0-9_-]")
# The decoration a declaration may carry: leading whitespace, block-quote
# markers, list markers, bold/italic marks.  Inline code is NOT stripped:
# a backticked token is a MENTION, not the line's own content.
#
# The emphasis marks come in BOTH flavours: "**" (bold), "__" (bold), "*"
# (italic) and "_" (italic).  A single "_" belongs here: "_VERDICT: ACCEPT_"
# is an italic declaration, and without it the whole family slipped past the
# row (rev-n45's note N2 -- the leading "_" was never stripped, and the
# trailing "_" tripped _BOUND, which counts "_" as a word character).
_DECOR = re.compile(r"^(?:[ \t]+|>[ \t]*|[-*+][ \t]+|[0-9]+[.)][ \t]+"
                    r"|\*\*|__|\*|_)+")
# The CLOSING emphasis marks: the same set, at the END of the line.  They
# are decoration too, so they are stripped before the boundary test below --
# otherwise "**VERDICT: ACCEPT**" would be read as the token "ACCEPT" followed
# by a run of emphasis marks that _BOUND happens to match.
_TRAIL = re.compile(r"[*_]+$")
# A line that is nothing but ONE inline-code span (exactly two backticks),
# possibly followed by sentence punctuation.
_CODE_SPAN = re.compile(r"^`(.*)`[ \t]*[.,;:!?]*$", re.S)
# The verdict ALONE on a line: the token, an optional parenthetical gloss and
# optional sentence punctuation, and nothing else.  A block quote declares a
# verdict only when its content is exactly this (see declares()).
#
# The gloss may nest ONE level of parentheses: "> VERDICT: ACCEPT (see the
# contract (v0.131))" is still a quote that IS the verdict, and a gloss that
# cannot nest would silently stop declaring it (MEASURED: the first cut of
# _ONLY used a non-nesting gloss and that shape stopped FAILING).
_GLOSS = r"(?:\((?:[^()]|\([^()]*\))*\))?"
_ONLY = re.compile(r"^(?:VERDICT:[ \t]*(?:%s)|NO VERDICT)[ \t]*%s[ \t]*[.,;:!?]*$"
                   % ("|".join(re.escape(t) for t in TOKENS), _GLOSS))
# The bracket pairs whose balance tells a FRAGMENT from a declaration.
_BRACKETS = (("(", ")"), ("[", "]"), ("{", "}"))


def strip_decoration(line):
    prev = None
    while prev != line:
        prev = line
        line = _DECOR.sub("", line, count=1)
    return line


def is_fragment(text):
    """True when the line's CONTENT closes a bracket it did not open.

    Such a line continues a bracketed span that began on an EARLIER line, so
    a token at its start sits inside that span: the line is prose that
    mentions the token, not a declaration of it.  MEASURED on this run's
    real handbacks: the honest-prose line "VERDICT: REJECT) found an
    **over-rejection**: ..." closes the parenthesis its PREVIOUS line opened.
    An extra OPENER is not a fragment: a parenthetical gloss may span lines.

    The test runs on the DECORATION-STRIPPED text, so a markdown marker that
    happens to be a bracket -- the ")" of an ordered list item, "1) " -- is
    not mistaken for an unclosed bracket.
    """
    for opener, closer in _BRACKETS:
        if text.count(closer) > text.count(opener):
            return True
    return False


def declares(raw):
    """True when the line `raw` DECLARES a verdict (as opposed to mentioning one)."""
    text = strip_decoration(raw)
    if is_fragment(text):
        return False
    if raw.lstrip().startswith(">"):
        # A BLOCK QUOTE is someone else's text: it declares a verdict only
        # when the quote IS the verdict and nothing else.  A quoted line that
        # carries more -- "> **NO VERDICT**: the review could not be
        # completed ..." -- is a quotation of a text that MENTIONS a verdict.
        # MEASURED: two of this run's producer handbacks (both lanes editing
        # docs/ops/review-contract.md) quote the contract's own verdict
        # bullet that way, and a check that flags honest prose gets disabled.
        body = _TRAIL.sub("", text.rstrip())
        if _ONLY.match(body):
            return True
        span = _CODE_SPAN.match(body)
        return span is not None and _ONLY.match(span.group(1)) is not None
    match = _DECL.match(text)
    if match is None:
        # The line may be ONE inline-code span whose CONTENT declares a
        # verdict: "`VERDICT: ACCEPT`" on its own is a declaration, while a
        # line that merely mentions the token inside prose is not.  More than
        # one span on the line means the tokens are quoted, not declared.
        if text.count("`") != 2:
            return False
        span = _CODE_SPAN.match(text)
        if span is None:
            return False
        text = span.group(1)
        match = _DECL.match(text)
        if match is None:
            return False
    rest = _TRAIL.sub("", text[match.end():])
    return not (rest and _BOUND.match(rest))


try:
    with open(sys.argv[1], "r", errors="replace") as handle:
        lines = handle.readlines()
except OSError as exc:
    sys.stderr.write("verdict-token: cannot read %s: %s\n" % (sys.argv[1], exc))
    sys.exit(2)

hits = []
for number, raw in enumerate(lines, 1):
    text = raw.rstrip("\r\n")
    if declares(text):
        hits.append("%d: %s" % (number, text.strip()[:100]))
if hits:
    sys.stdout.write("\n".join(hits) + "\n")
    sys.exit(1)
sys.exit(0)
PY
}

check_verdict_token() {
  # A PRODUCER's handback describes work; it does not accept or reject it.
  #
  # WHY. In R44 three producer handbacks ended with a verdict line, and two
  # reviewers flagged it independently (rev-n27, rev-n33). The hazard is
  # concrete: a coordinator grepping the logs for the LAST "VERDICT:" line
  # could read a REVIEW verdict for a branch that had NO review at all --
  # every review report in a run is REQUIRED to end in exactly one verdict
  # line, so that token is the coordinator's harvest key. Worse, one producer
  # handback ended with the token "NO VERDICT", which IS a review verdict
  # (the review contract's escape for a review that could not be completed),
  # so a grep for that token catches a producer handback spuriously.
  #
  # WHAT COUNTS. Only a line that DECLARES a verdict: after the leading
  # whitespace, the markdown block-quote and list markers and any bold or
  # italic marks -- BOTH flavours, "**" and "__" as well as "*" and "_" --
  # are stripped from the front, and the closing emphasis marks are stripped
  # from the back, so the line must BEGIN with "VERDICT:" (or with the bare
  # "NO VERDICT"); or the line must be ONE inline-code span whose content
  # declares one ("`VERDICT: ACCEPT`" alone).  Prose that MENTIONS a verdict
  # -- mid-line, or inside a code span that carries other text -- is not a
  # declaration and does not fire: a check that flags honest prose gets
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
  # Both narrowings keep every DECLARING shape failing, including every
  # emphasis variant of one.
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
  row FAIL verdict-token "the producer handback DECLARES a review verdict - a coordinator grepping for the last VERDICT: line would read it as a review verdict for a branch that has NO review. Say the verdict in prose instead:"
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
  # The tree under review is the branch TIP, and it is measured in the
  # worktree that has the branch checked out: that worktree is the tip's tree
  # (git keeps a branch's worktree at the branch ref) AND it is the only tree
  # that carries a build/ to measure with. A worktree with uncommitted
  # changes is a DIFFERENT tree -- measuring it would be the wrong-tree
  # measurement the runbook warns about (Gate protocol, step 4) -- so the row
  # reports that it could not measure instead of measuring the wrong tree.
  local wt head dirty out rc summary reds viol refuse why chk out2 rc2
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
