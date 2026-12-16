#!/usr/bin/env python3
"""lane_brief.py — write a lane brief that carries SLOTS ONLY.

The standing rules live in CLAUDE.md, docs/ops/lane-contract.md and
docs/ops/review-contract.md; the slot list lives in docs/ops/templates/
fix-brief.md and review-brief.md. A brief that restates a rule can restate it
wrongly, and a coordinator's private generator script drifts from the contract
(R47, 2026-12-16: a copied R45 generator still told 20 lanes to poll the
jobserver, a rule CLAUDE.md itself forbade, and named a shared-build lookup
that broke on the first docs-only pick). This script is the committed
generator: it emits the template's slots and points at everything else.

  scripts/lane_brief.py fix    --lane L --worktree W --issues "#1 #2" \
        --model M --pool P --assignment FILE|TEXT [options] > brief.md
  scripts/lane_brief.py review --lane L --under-review BRANCH --shas "S1 S2" \
        --issues "#1" --model M --pool P --focus FILE|TEXT [options] > brief.md
  scripts/lane_brief.py --self-test

Text-valued options accept a path to an existing file (its content is used)
or literal text. Every option the template marks as a slot is printed, with
"(none)" where the coordinator gave nothing, so an empty slot is visible.
"""
import argparse
import os
import sys

STAGING_DEFAULT = os.environ.get("BEZEL_STAGING_REF", "r30-c1")


def text(v):
    if v and os.path.isfile(v):
        with open(v, encoding="utf-8") as f:
            return f.read().rstrip("\n")
    return (v or "").rstrip("\n")


def slot(v):
    v = text(v)
    return v if v.strip() else "(none)"


def read_first(kind, run_facts):
    contract = ("docs/ops/lane-contract.md" if kind == "fix"
                else "docs/ops/review-contract.md")
    lines = [
        "## Read first, in full",
        "",
        f"1. `git show {STAGING_DEFAULT}:CLAUDE.md` (the staging ref's copy; the main checkout lags).",
        f"2. `{contract}` — binding; it holds every standing rule this brief does not restate"
        " (build and test commands, fail-without, oracles, commits, trailer, handback fields,"
        " the 50 KB read limit and write-the-report-as-you-go).",
    ]
    if kind == "fix":
        lines.append("3. `docs/ops/review-contract.md` — what your reviewer will check.")
    if run_facts:
        lines.append(f"{len(lines) - 1}. The run facts: `{run_facts}`.")
    lines.append(f"{len(lines) - 1}. This brief: the slots of `docs/ops/templates/{kind}-brief.md`.")
    return "\n".join(lines)


def fix_brief(a):
    branch = a.branch or a.lane
    out = [f"# Producer lane `{a.lane}`", "", read_first("fix", a.run_facts), "",
           "## Run", "",
           f"- **Lane / branch:** `{a.lane}` / `{branch}`; worktree `{a.worktree}`.",
           f"  First command: `cd {a.worktree} && git switch -c {branch} {a.base}"
           f" && scripts/lane_setup.sh --owner {branch}` (if `git switch` refuses, STOP and report).",
           f"- **Base:** `{a.base}` (re-read `git log -1 {a.base}` before you hand back).",
           f"- **Issues:** {a.issues} — `gh issue view <N> --comments` before you plan.",
           f"- **Model / effort:** `{a.model}` / {a.effort}. **Pool:** `{a.pool}`.",
           f"- **Trailer:** `{a.trailer}`" if a.trailer else
           "- **Trailer:** the model that writes the commit (lane contract item 15).",
           f"- **Scratch:** `/var/tmp/bezel-scratch/{a.lane}/`.",
           f"- **Handback:** `{a.handback or '(coordinator dir)/logs/' + a.lane + '.handback.md'}`.",
           "", "## The assignment", "", slot(a.assignment), "",
           "## Hot files", "",
           f"- **Yours:** {slot(a.hot)}",
           f"- **Not yours (another lane holds them):** {slot(a.not_hot)}",
           "", "## Out of scope", "",
           f"- {slot(a.out_of_scope)}",
           "- Any deferral or new defect: report it as issue material in your handback (lane"
           " contract item 18); the coordinator files it.",
           "", "## Areas and oracles", "",
           f"- **Areas:** {slot(a.areas)}",
           f"- **ASan:** {slot(a.asan)}",
           f"- **Corpus:** {slot(a.corpus)}",
           "", "## Run overrides", "", slot(a.overrides), ""]
    return "\n".join(out)


def review_brief(a):
    out = [f"# Review lane `{a.lane}` (non-author review)", "", read_first("review", a.run_facts), "",
           "## Run", "",
           f"- **Lane:** `{a.lane}` (the pick ledger's `reviewer` field). Read-only: commit nothing"
           " except cherry-picks onto your own pick branch.",
           f"- **Under review:** branch `{a.under_review}`, commits in authored order: {a.shas};"
           f" the producer's worktree `{a.lane_worktree or '(not given)'}` is NOT yours: never edit it.",
           f"- **Producer handback:** {slot(a.producer_handback)}",
           f"- **Issues:** {a.issues}.",
           f"- **Base for the base leg:** the commit the stack sits on. Staging tip for staleness:"
           f" `{a.base}`. If the branch is behind, cherry-pick it onto `{a.base}` in a throwaway"
           f" worktree `/mnt/fast/worktrees/{a.lane}` (branch `{a.lane}-pick`) and report the"
           " rebased SHAs.",
           f"- **Model / effort:** `{a.model}` / {a.effort}. **Pool:** `{a.pool}`.",
           f"- **Scratch:** `/var/tmp/bezel-scratch/{a.lane}/` (corpus candidates in"
           " `corpus-candidates/` there).",
           f"- **Report:** `{a.handback or '(coordinator dir)/logs/' + a.lane + '.review.md'}`,"
           " ending in exactly one `VERDICT:` line naming the SHAs to pick, in order.",
           f"- **Prior reports:** {slot(a.prior)}",
           "", "## What to treat as the risk", "",
           "All checks of `review-contract.md` apply; this focus ADDS to them, never replaces them.", "",
           slot(a.focus), "",
           "## Areas and oracles", "",
           f"- **Areas:** {slot(a.areas)}",
           f"- **ASan:** {slot(a.asan)}",
           f"- **Corpus:** {slot(a.corpus)}",
           "", "## Run overrides", "", slot(a.overrides), ""]
    return "\n".join(out)


def parser():
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("--self-test", action="store_true")
    sub = p.add_subparsers(dest="kind")
    for kind in ("fix", "review"):
        s = sub.add_parser(kind)
        s.add_argument("--lane", required=True)
        s.add_argument("--issues", required=True)
        s.add_argument("--model", required=True)
        s.add_argument("--pool", required=True)
        s.add_argument("--effort", default="medium")
        s.add_argument("--base", default=STAGING_DEFAULT)
        s.add_argument("--run-facts")
        s.add_argument("--handback")
        s.add_argument("--areas")
        s.add_argument("--asan")
        s.add_argument("--corpus")
        s.add_argument("--overrides")
        if kind == "fix":
            s.add_argument("--worktree", required=True)
            s.add_argument("--branch")
            s.add_argument("--assignment", required=True)
            s.add_argument("--hot")
            s.add_argument("--not-hot")
            s.add_argument("--trailer")
            s.add_argument("--out-of-scope")
        else:
            s.add_argument("--under-review", required=True)
            s.add_argument("--shas", required=True)
            s.add_argument("--focus", required=True)
            s.add_argument("--producer-handback")
            s.add_argument("--prior")
            s.add_argument("--lane-worktree")
    return p


FORBIDDEN = ("available", "build_jobserver.py status", "gh issue create", "path r30-c1)")


def self_test():
    p = parser()
    f = fix_brief(p.parse_args(["fix", "--lane", "L1", "--worktree", "/mnt/fast/worktrees/w",
                                "--issues", "#1", "--model", "m", "--pool", "P",
                                "--assignment", "do X", "--run-facts", "/x/RUN.md"]))
    r = review_brief(p.parse_args(["review", "--lane", "R1", "--under-review", "b",
                                   "--shas", "a1 b2", "--issues", "#1", "--model", "m",
                                   "--pool", "P", "--focus", "risk Y"]))
    checks = [
        ("fix names the lane contract", "docs/ops/lane-contract.md" in f),
        ("review names the review contract", "docs/ops/review-contract.md" in r),
        ("fix carries the assignment", "do X" in f),
        ("review carries the focus", "risk Y" in r),
        ("empty slots are visible", "(none)" in f and "(none)" in r),
        ("run facts are referenced", "/x/RUN.md" in f),
        ("numbering is contiguous", "\n4. The run facts" in f and "\n5. This brief" in f),
        ("review says the contract's checks all apply", "never replaces" in r),
        ("fix has an Out of scope slot", "## Out of scope" in f),
        ("review names the producer's worktree as not its own", "NOT yours" in r),
    ] + [(f"no retired rule: {w!r}", w not in f and w not in r) for w in FORBIDDEN]
    bad = [n for n, ok in checks if not ok]
    for n, ok in checks:
        print(("ok   " if ok else "FAIL ") + n)
    return 1 if bad else 0


def main():
    a = parser().parse_args()
    if a.self_test:
        return self_test()
    if a.kind == "fix":
        sys.stdout.write(fix_brief(a))
    elif a.kind == "review":
        sys.stdout.write(review_brief(a))
    else:
        parser().print_help()
        return 64
    return 0


if __name__ == "__main__":
    sys.exit(main())
