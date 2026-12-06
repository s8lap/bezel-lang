#!/usr/bin/env python3
"""GitHub's closing-keyword rule, as a house tool (#7512, #7515).

THE MODEL. GitHub closes an issue from a commit message (or a pull request
description) when a CLOSING KEYWORD is followed by a REFERENCE to the issue:

  * the keyword is one of close / closes / closed / fix / fixes / fixed /
    resolve / resolves / resolved, case-insensitive, as a WHOLE WORD;
  * the reference is `#` followed by ONE OR MORE digits (#10400: the rule was
    `#` plus THREE OR MORE digits, so a closing keyword next to a one-digit
    reference -- which GitHub's parser reads as a closing reference to that
    issue -- was invisible to this tool);
  * a keyword closes exactly ONE reference: the FIRST one that follows it.
    `fix #A #B` closes #A alone; a second reference needs its own keyword;
  * only WHITESPACE and an optional `:` may sit between the keyword and the
    reference. WHITESPACE INCLUDES A NEWLINE -- see the MEASURED note below;
  * the keyword must PRECEDE the reference: a reference with no keyword
    before it is a mention, not a closure. `narrow #N` and `issue #N` close
    nothing; a prose "if a lane closes #F" DOES close #F;
  * the rule reads the SUBJECT and the BODY.

MEASURED 2026-12-04 on this repository's own history (the newline clause).
Two commits whose closing reference is SPLIT ACROSS A NEWLINE -- the keyword
at the end of one line, the `#NNN` at the start of the next -- closed their
issue, and GitHub's own `closed` event names THAT commit as the closer:

    8d231fa9c5  closed #3500   ("...with fix" / "  #3500(a) exact repro")
    fbe222134d  closed #3310   ("...two live defects fixed" / "  #3310  NOT ruled")

Both commits' subjects bind no issue at all, so the newline-split pair was
the only possible closing reference. The older model (keyword and reference
on the SAME line) therefore UNDER-counts: 46 newline-split references exist in
this repository's history and the old rule counted none of them.

WHAT IT PRINTS. One line per closing reference:

    <issue> TAB <keyword> TAB <where> TAB <shape>

  <issue>  #N
  <keyword> the closing keyword, as written
  <where>  subject | body -- where the REFERENCE sits (the subject is what a
           reader sees in a commit list; the body is what an auditor reads)
  <shape>  same-line | newline-split -- whether the keyword and the reference
           share a line

With `--issues` it prints the ISSUE SET instead: the distinct `#N`s in
first-occurrence order, space-separated (the shape pick_issues.sh --github
has always printed).

With `--closed-state` it answers the OTHER half of #7515 -- "would close" is
not "newly closed". It reads issue numbers on stdin and asks GitHub (`gh api`)
for each one's state and closed_at, then says whether the issue was ALREADY
CLOSED at a given instant (the `--before` cutoff, which the ledger sets to the
range's base commit -- the state before the range's commits existed):

    <issue> TAB <state> TAB <closed_at> TAB <already-closed|not-closed|unknown>

An issue that was already closed at the cutoff is one GitHub will NOT close
again for this push: the "would close" count must subtract it to be
comparable with the push's own closed count. `unknown` means the question
could not be answered (no `gh`, no network, no such issue) -- the caller
counts those separately and never treats them as closed.

THE SECOND CUTOFF (#10312). `--before` alone cannot see a closure that
happened AFTER the range's base commit -- a hand-close, a merge -- so a figure
subtracted at the base's date still counts an issue the push will NOT close.
`--now <ISO8601>` adds a SECOND verdict column, the same question asked at a
second instant:

    <issue> TAB <state> TAB <closed_at> TAB <verdict-at--before> TAB <verdict-at--now>

The two columns are the SAME rule against TWO cutoffs: an issue was closed at
a cutoff when GitHub reports it closed AND its `closed_at` is at (or before)
that instant. The `--now` column is what the honest haul figure is built from:
the issues that are OPEN NOW are exactly the closures the push will produce.

`--now` is a CUTOFF, not a clock: the tool NEVER reads the current time
itself, so the caller decides the one instant the whole computation is
anchored to (the ledger captures it once with `date -u` and passes it in).
With no `--now`, the fifth column is `-`.

THE EXIT-STATUS CONTRACT (#10287). A zero exit means THE ANALYSIS RAN: every
revision given was read and every closing reference it holds was printed. A
non-zero exit means THE ANALYSIS DID NOT RUN -- a revision could not be read,
no revisions were given, or the tool was misused. The two are DIFFERENT
ANSWERS and only the second is a broken tool, so a caller MUST read a
non-zero exit as "the figure is UNKNOWN", never as "0". MEASURED 2026-12-05:
`messages_for` used to swallow a `git log` failure and return an empty list,
so the ledger read the failure as "this range closes nothing" and printed
`github-closable issues: 0` -- a silent zero that looked healthy.

Usage:
    pick_github_refs.py --rev <sha> [--rev <sha>...]   # one line per reference
    pick_github_refs.py --revs-stdin                   # revs on stdin, one per line
    pick_github_refs.py --stdin                        # ONE commit message on stdin
    pick_github_refs.py --issues ...                   # the issue set instead
    pick_github_refs.py --closed-state --before <ISO> [--now <ISO>]
"""
import argparse
import concurrent.futures
import datetime as dt
import json
import re
import subprocess
import sys

KEYWORDS = r'(?:close[sd]?|fix(?:e[sd])?|resolve[sd]?)'
# group 1: the keyword, group 2: the separator (whitespace and an optional
# colon), group 3: the reference.
#
# THE DIGITS WIDENED, THE ADJACENCY DID NOT (#10400). The reference used to be
# `#[0-9]{3,}` -- THREE OR MORE digits -- so a body carrying a closing keyword
# next to a ONE- or TWO-digit reference (which GitHub's parser reads as a
# closing reference to that issue) matched NOTHING and the tool's silence read
# as safety. The reference is now `#[0-9]+`: ONE OR MORE digits.
#
# WHAT WAS NOT TOUCHED. The separator group `(\s*:?\s*)` is byte-identical to
# what it was: only WHITESPACE and an optional `:` may sit between the keyword
# and the reference. That is the STRICT form -- the one that models GitHub's
# parser. It is NOT the loose candidate-finder form (the same keyword, then up
# to 12 arbitrary non-`#` characters, then `#` plus digits), which is
# DOCUMENTED to cry wolf -- it flags `closed, and 2 (#6477` -- and which must
# keep doing so. Widening the DIGITS is what this change does; loosening the
# ADJACENCY is what it must never do.
REF = re.compile(r'(?<![A-Za-z0-9_])(' + KEYWORDS + r')(\s*:?\s*)(#[0-9]+)',
                 re.IGNORECASE)


def analyse(message):
    """The closing references of one commit message."""
    subject_end = message.find('\n')
    if subject_end < 0:
        subject_end = len(message)
    refs = []
    for m in REF.finditer(message):
        sep = m.group(2)
        refs.append({
            "issue": m.group(3),
            "keyword": m.group(1),
            "where": "subject" if m.start(3) < subject_end else "body",
            "shape": "newline-split" if "\n" in sep else "same-line",
        })
    return refs


def issue_set(refs):
    """The distinct issues, first-occurrence order."""
    seen = set()
    out = []
    for r in refs:
        if r["issue"] in seen:
            continue
        seen.add(r["issue"])
        out.append(r["issue"])
    return out


def repo_slug():
    """owner/name of the repo this checkout tracks, or None."""
    p = subprocess.run(["git", "remote", "get-url", "origin"],
                       capture_output=True, text=True)
    url = p.stdout.strip()
    if not url:
        return None
    m = re.search(r"[:/]([^/:]+/[^/]+?)(?:\.git)?$", url)
    return m.group(1) if m else None


def _parse_time(s):
    if not s:
        return None
    try:
        return dt.datetime.fromisoformat(s.replace("Z", "+00:00"))
    except ValueError:
        return None


def _verdict(state, closed_at, cutoff, inclusive):
    """The verdict of one issue against ONE cutoff instant.

    The SAME rule against two cutoffs is the whole point (#10312): an issue
    was closed at a cutoff when GitHub reports it closed AND its `closed_at`
    is at (or before) that instant. `inclusive` says whether the cutoff
    instant itself counts as closed -- the `--now` cutoff is inclusive (the
    snapshot is taken AT that second, so a closure in that second is already
    in it), the `--before` cutoff keeps the exclusive rule it always had.

    `already-closed` means GitHub will NOT close the issue again for this
    push; `not-closed` means it will; `unknown` means the question could not
    be answered -- never silently "not closed".
    """
    if state != "closed":
        # Still open: this push would close it, so it is not already closed.
        return "not-closed"
    ct, bt = _parse_time(closed_at), _parse_time(cutoff)
    if ct is None or bt is None:
        return "unknown"
    if (ct <= bt) if inclusive else (ct < bt):
        return "already-closed"
    return "not-closed"


def issue_state(num, slug, before, now=None):
    """(state, closed_at, verdict, verdict_now) for one issue number.

    `verdict` is the verdict at the `--before` cutoff and `verdict_now` the
    verdict at the `--now` cutoff; with no `--now` the last one is "-".
    """
    unknown = ("unknown", "", "unknown", "-" if now is None else "unknown")
    if not slug:
        return unknown
    try:
        p = subprocess.run(
            ["gh", "api", "repos/%s/issues/%s" % (slug, num)],
            capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.SubprocessError):
        return unknown
    if p.returncode != 0:
        return unknown
    try:
        j = json.loads(p.stdout)
    except ValueError:
        return unknown
    state = j.get("state") or "unknown"
    closed_at = j.get("closed_at") or ""
    verdict = _verdict(state, closed_at, before, inclusive=False)
    verdict_now = _verdict(state, closed_at, now, inclusive=True) if now else "-"
    return (state, closed_at, verdict, verdict_now)


def closed_state(numbers, slug, before, now=None, jobs=8):
    """One row per issue: number, state, closed_at, verdict, verdict_now."""
    rows = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = {pool.submit(issue_state, n, slug, before, now): n for n in numbers}
        for fut in concurrent.futures.as_completed(futures):
            n = futures[fut]
            try:
                state, closed_at, verdict, verdict_now = fut.result()
            except Exception:                                  # noqa: BLE001
                state, closed_at, verdict = "unknown", "", "unknown"
                verdict_now = "-" if now is None else "unknown"
            rows.append((n, state, closed_at, verdict, verdict_now))
    rows.sort(key=lambda r: int(r[0]))
    return rows


def messages_for(revs):
    """(ok, [(sha, message)]) for the given revisions, in the order given.

    `ok` is False when the revisions could NOT be read. That is a DIFFERENT
    answer from "there are no closing references in them", and the difference
    matters: the ledger counts the second and must report the first (#10287).
    So the failure is reported, never swallowed -- a swallowed `git log`
    failure used to reach the ledger as an empty result and be printed as
    `github-closable issues: 0`, a silent zero that read healthy.
    """
    if not revs:
        return True, []
    p = subprocess.run(
        ["git", "log", "--no-walk=unsorted", "--stdin", "--format=%H%x1f%B%x1e"],
        input="\n".join(revs) + "\n", capture_output=True, text=True)
    if p.returncode != 0:
        sys.stderr.write("pick_github_refs: git log failed: %s\n" % p.stderr.strip())
        return False, []
    out = []
    for rec in p.stdout.split("\x1e"):
        rec = rec.strip("\n")
        if not rec:
            continue
        sha, _, body = rec.partition("\x1f")
        out.append((sha.strip(), body))
    return True, out


def main(argv=None):
    ap = argparse.ArgumentParser(add_help=True, description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--rev", action="append", default=[], metavar="SHA",
                    help="a revision to analyse (repeatable)")
    ap.add_argument("--revs-stdin", action="store_true",
                    help="read revisions from stdin, one per line")
    ap.add_argument("--stdin", action="store_true",
                    help="read ONE commit message from stdin")
    ap.add_argument("--issues", action="store_true",
                    help="print the issue set instead of one line per reference")
    ap.add_argument("--closed-state", action="store_true",
                    help="ask GitHub for each issue's state (issue numbers on stdin)")
    ap.add_argument("--before", metavar="ISO8601",
                    help="the cutoff for --closed-state: an issue closed before it "
                         "was ALREADY closed")
    ap.add_argument("--now", metavar="ISO8601",
                    help="a SECOND cutoff for --closed-state: the instant the "
                         "caller snapshotted the states. The verdict at it is "
                         "the fifth column. It is a CUTOFF, never a clock: "
                         "this tool does not read the current time")
    ap.add_argument("--repo", metavar="OWNER/NAME",
                    help="the repo to ask (default: this checkout's origin remote)")
    args = ap.parse_args(argv)

    if args.closed_state:
        if not args.before:
            sys.stderr.write("pick_github_refs: --closed-state needs --before\n")
            return 2
        slug = args.repo or repo_slug()
        numbers = []
        for ln in sys.stdin:
            n = ln.strip().lstrip("#")
            if n.isdigit():
                numbers.append(n)
        for num, state, closed_at, verdict, verdict_now in closed_state(
                numbers, slug, args.before, args.now):
            # The separator is a TAB, and bash's `read` collapses runs of IFS
            # whitespace -- so an empty closed_at would SHIFT the columns. It
            # is printed as "-" instead.
            print("%s\t%s\t%s\t%s\t%s" % (num, state, closed_at or "-", verdict,
                                          verdict_now))
        return 0

    if args.stdin and (args.rev or args.revs_stdin):
        sys.stderr.write("pick_github_refs: --stdin takes no revisions\n")
        return 2

    if args.stdin:
        refs = analyse(sys.stdin.read())
        if args.issues:
            print(" ".join(issue_set(refs)))
        else:
            for r in refs:
                print("%s\t%s\t%s\t%s" % (r["issue"], r["keyword"], r["where"], r["shape"]))
        return 0

    revs = list(args.rev)
    if args.revs_stdin:
        revs += [ln.strip() for ln in sys.stdin if ln.strip()]
    if not revs:
        sys.stderr.write("pick_github_refs: no revisions given\n")
        return 2

    all_refs = []
    ok, messages = messages_for(revs)
    if not ok:
        # THE ANALYSIS DID NOT RUN. A non-zero exit says so, so the caller
        # reports an UNKNOWN figure instead of a silent 0 (#10287).
        return 3
    for sha, body in messages:
        refs = analyse(body)
        all_refs.extend(refs)
        if args.issues:
            continue
        for r in refs:
            print("%s\t%s\t%s\t%s\t%s" % (sha, r["issue"], r["keyword"], r["where"], r["shape"]))
    if args.issues:
        print(" ".join(issue_set(all_refs)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
