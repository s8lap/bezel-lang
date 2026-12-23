#!/usr/bin/env bash
# pick_issues.sh — THE rules for which issues a commit names, and whether it
# is a fix. Single source for pick_stage.sh, pick_ledger.sh and (through the
# ledger) run_status.sh's "fixes banked" figure.
#
# ISSUES. A commit's issues are the #NNN (three or more digits) in its SUBJECT
# line only, in order, de-duplicated: `fix #4807/#4808` -> both,
# `fix #5023+#3904` -> both. A subject with none names 0 issues.
# WHY the subject only: bodies are full of cross-references ("regressed by
# #4501", "see #3243"); counting them reported 200 distinct issues over
# 466a28e2..origin/main where the real figure was ~71.
#
# KIND. Whether a commit is a fix is RECORDED by pick_stage.sh --kind
# (fix|test|bank|infra) in the refs/notes/bezel-picks note; only kind=fix
# commits count toward "fixes banked". The subject-only rule alone was not
# enough: banking, test-only and infra commits routinely name the issue they
# relate to ("Bank … from #5032", "test #5035 …"). For a commit with no note
# (picked before notes existed, or by hand), --infer-kind falls back to a
# subject heuristic, and the ledger marks the result as inferred:
#   fix   if the subject starts with fix / fix-forward / narrow / close
#         (case-insensitive, optionally after a `sema: ` / `codegen test: `
#         style area prefix), OR ends with `(#NNN)` and does not start with
#         bank / test / lit / regression pin;
#   other otherwise.
#
# --github. The ISSUES rule above says which issues a commit MENTIONS. It is
# not what GitHub closes. With --github the script prints the issues GitHub
# WOULD CLOSE, by GitHub's measured rule (#7512): a closing keyword (close /
# closes / closed / fix / fixes / fixed / resolve / resolves / resolved, case-
# insensitive, as a whole word) closes exactly the ONE reference immediately
# following it (only whitespace and an optional `:` between), in the SUBJECT
# OR the BODY. So `fix #A #B` closes only #A, a body line `Fixes #C` closes
# #C, `narrow #D` and `issue #G` close nothing, and a prose "if a lane closes
# #F" DOES close #F (quoting gives no protection). Same #N shape, order and
# de-duplication as the default mode, except for the DIGITS: the CLOSURE
# reference is `#` plus ONE OR MORE digits (#10400 -- it used to be three or
# more, so a one- or two-digit reference was invisible to the tool although
# GitHub's parser closes it), while the default mode's house rule above counts
# only three-or-more-digit #NNN. The two rules DIFFER on purpose: the default
# mode counts the issues a commit NAMES, the --github mode models what GitHub
# CLOSES, and GitHub's parser has no digit floor. The default output is
# unchanged; the two are reported side by side by pick_ledger.sh.
# WHITESPACE between the keyword and the reference INCLUDES A NEWLINE: a
# keyword at the end of a line and the #NNN at the start of the next still
# close (MEASURED 2026-12-04: commits 8d231fa9c5 and fbe222134d closed
# #3500 and #3310 that way). The rule itself lives in
# scripts/pick_github_refs.py, the single source for both modes below.
#
# --github-refs prints ONE LINE PER CLOSING REFERENCE instead of the issue
# set, so a reader can see WHICH keyword carries WHICH issue:
#   <issue> TAB <keyword> TAB <subject|body> TAB <same-line|newline-split>
#
# Usage:  <commit message> | scripts/pick_issues.sh     # prints "#A #B" or ""
#         scripts/pick_issues.sh <rev>                  # same, for a commit
#         scripts/pick_issues.sh --infer-kind [<rev>]   # prints fix | other
#         scripts/pick_issues.sh --github [<rev>]       # issues GitHub would close
#         scripts/pick_issues.sh --github-refs [<rev>]  # one line per reference
set -uo pipefail

HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"

subject() { if [ -n "${1:-}" ]; then git log -1 --format=%s "$1"; else head -n 1; fi; }

if [ "${1:-}" = --infer-kind ]; then
  s="$(subject "${2:-}")"
  area='^([A-Za-z0-9_./-]+( [A-Za-z0-9_./-]+)?: )?'
  # The subject is matched with a HERE-STRING, never with a pipe: `grep -q`
  # exits at the FIRST match and closes the read end, so the producer still
  # has bytes to write, dies of SIGPIPE, and `set -o pipefail` then hands the
  # PIPELINE's status (141) to the caller -- which reads "no match" for a
  # subject that matches.  A false miss HERE is a SILENT MISS: a `fix #N`
  # subject is not recognised as a fix, so the pick never reaches it.
  if grep -qiE "${area}(fix|fix-forward|narrow|close)([^A-Za-z]|$)" <<<"$s"; then
    echo fix
  elif grep -qE '\(#[0-9]{3,}\)[[:space:]]*$' <<<"$s" \
       && ! grep -qiE '^(bank|test|lit|regression pin)' <<<"$s"; then
    echo fix
  else
    echo other
  fi
  exit 0
fi

if [ "${1:-}" = --github ]; then
  # The rule lives in scripts/pick_github_refs.py; this is its entry point.
  if [ -n "${2:-}" ]; then
    exec "$HERE/pick_github_refs.py" --issues --rev "$2"
  else
    exec "$HERE/pick_github_refs.py" --issues --stdin
  fi
fi

if [ "${1:-}" = --github-refs ]; then
  if [ -n "${2:-}" ]; then
    exec "$HERE/pick_github_refs.py" --rev "$2"
  else
    exec "$HERE/pick_github_refs.py" --stdin
  fi
fi

subject "${1:-}" | grep -oE '#[0-9]{3,}' | awk '!seen[$0]++' | paste -sd' '
exit 0
