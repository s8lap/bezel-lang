#!/usr/bin/env python3
"""check_run_state_copies.py - keep the prose copies of a run's state in
agreement with EACH OTHER, and with the one live source a script can reach:
the history of `origin/main` (#10352).

It measures AGREEMENT, not TRUTH. Four copies that are wrong TOGETHER pass it.

WHY THIS EXISTS. A campaign run's state -- its pool size, its end, the id of
its heartbeat automation, and whether the run gates -- is hand-maintained in
FOUR prose copies (CLAUDE.md's heartbeat/Gates/Pools bullets,
docs/ops/heartbeat.md's R44 section, master-plan.md §6, and the campaign docs'
coordinator blocks). Nothing kept them in sync, and the result was measured:
the SAME false present-tense "there is NO GATE in this run" sentence and the
SAME dead automation id survived in FOUR places, and only a reviewer who
happened to read the fourth place found it (#10352, after #10350 and #10351
fixed the first three).

Measured on the tree this check landed on:

    $ git grep -c 'aut_23f205d3d002WCRb49Eg4od0Vr' -- .
    docs/proposals/papers/campaigns/builtin-call-admission.md:1
    docs/proposals/papers/campaigns/closures-cells.md:1

    $ grep -rl 'heartbeat.md' scripts/      -> 0
    $ grep -rl 'master-plan.md' scripts/    -> 0
    $ grep -rl 'CLAUDE.md' scripts/         -> only docstrings/comments

so no script read these files at all, and `scripts/check_docs.sh` (which
covers the ten NORMATIVE documents) does not reach any of them.

WHAT THIS CHECK MEASURES, PRECISELY. Two arms:

  ARM 1 (cross-copy agreement). Each copy states a set of facts about the run:
  the heartbeat automation's id, the run's end (the automation's `expires`
  bound), the pool size, the gate status ("the gate already ran and pushed"
  or "there is no gate in this run"), and the commit `origin/main` reached.
  ARM 1 requires that every copy states every REQUIRED fact, that a copy does
  not state two different values for one fact, and that all the copies state
  the SAME value for each fact. A copy that goes stale is therefore a FAIL,
  not a silent divergence.

  ARM 2 (the one live source a SCRIPT can reach). That source is `origin/main`:
  the copies claim "`origin/main` IS NOW <sha>", and `git rev-parse origin/main`
  is that ref's own authority. ARM 2 requires the claimed commit to be an
  ANCESTOR of the live `origin/main` (`git merge-base --is-ancestor`, the same
  question `scripts/pregate.sh` already asks of its own base). Equality is
  ACCEPTED and is NOT required: a commit is its own ancestor, so the claimed
  commit being the live tip passes. See the THIRD LIMIT below for why requiring
  equality has no fixed point. If `origin/main` cannot be resolved in this
  checkout, ARM 2 is reported as NOT MEASURED and skipped.

WHAT THIS CHECK DOES NOT MEASURE, AND WHY. The live heartbeat automation's
id, its `expires` bound and the pool size live in the orchestrator's server,
not in this repository, and they are NOT reachable from a script: the
`opencode` API exposes `session.*` but has no automation operation --

    $ opencode api automation.list
    UnknownError: ... [cause]: Error: Operation not found: automation.list

so ARM 2 cannot be extended to the automation id without inventing a source.
The consequence is stated plainly: if EVERY copy named the SAME DEAD
automation id, this check would PASS. It catches a copy that disagrees with
the others, and it catches a claimed `origin/main` that is not on the live
one's history; it cannot catch four copies that are wrong together. That gap is
why the prose copies carry the live source's values verbatim, and why this
check's manifest below is one edit away from being re-pointed at the next run.

A SECOND LIMIT, STATED BECAUSE IT IS THE ONE THAT BIT THIS RUN. A needle must
distinguish a STALE POINTER from TRUE HISTORY. So this check reads the run's
end from the `expires` bound and NOT from the prose "2026-12-07 16:36 NZDT",
because CLAUDE.md's Gates bullet also carries the R38-ext end ("2026-11-07
02:00 NZDT") -- a DATED, TRUE historical end that the same bullet's R44 clause
explicitly supersedes. A date count could not tell those two apart. For the
same reason the gate-status vocabulary is a CLOSED list of whole sentences, and
the 2026-12-04 answer ("No gate, keep banking") is NOT in it: the copies keep
that answer as a DATED quotation, and a checker that flagged it would be
flagging true history. (Precisely: `RE_EXPIRES` matches a HAND-TRANSCRIBED copy
of the machine form -- the copies carry `expires 2026-12-07T16:36:00+13:00`,
while the live automation's own bound carries milliseconds,
`2026-12-07T16:36:00.000+13:00`, which `RE_EXPIRES` does not match. What is
compared is therefore copy against copy, never copy against the live bound.)

A THIRD LIMIT, AND IT IS THE ONE THAT DECIDES ARM 2'S SHAPE. The copies'
sentence is a DATED RECORD of this run's gate push ("R44's gate pushed
`1c2c61064`"), not a pointer that tracks `origin/main` forever -- and
`origin/main` advances with every push, INCLUDING THE GATE'S OWN. A check that
required the claimed sha to EQUAL the live one therefore has no fixed point: it
is GREEN in the window between one push and the next, and RED on the tree that
push lands, so the gate that pushes is green and the tree it pushes is red
(MEASURED with a real `git push` to a bare remote: commit A pushed, then a
commit whose copies name A; `OK -- 5 copies agree`, exit 0, before
`git push origin HEAD:refs/heads/main`, and `FAIL ... the copies say
`origin/main` is '81555cbab', but the live `origin/main` is 8023e44de...`, exit
1, on that SAME tree after it). The only way to silence that arm is to rewrite
the five copies to name the POST-push sha -- i.e. to falsify a dated record --
and that rewrite is itself a commit, whose push moves `origin/main` again. So
ARM 2 asks the question a dated record can answer: is the commit the copies
name on the live `origin/main`'s HISTORY? A sha that was never pushed is not,
and is still caught.

WHAT ANCESTRY NO LONGER CATCHES, STATED RATHER THAN GLOSSED. A claimed commit
that IS on main's history but is MANY PUSHES OLD. The equality test caught that;
ancestry does not and cannot, while the claim is a dated record. Concretely: a
copy that still named R38-ext's `origin/main` would pass this arm today. ARM 1
still requires all five copies to name the SAME commit, so the failure mode is
five copies naming an old tip together -- the same "wrong together" limit ARM 1
already carries for the automation id.

WHAT ARM 2 STILL DEPENDS ON, STATED RATHER THAN GLOSSED. It reads
`refs/remotes/origin/main`, so it is not independent of that ref -- but an
ADVANCE of the ref, which is what any push or any fetch does, cannot change its
verdict (ancestry is preserved by a fast-forward), so an unrelated fetch cannot
turn this check RED. Two things can, and both are named in the failure text:
a `main` that was REWRITTEN out from under the claimed commit, and a checkout
whose tracking ref is BEHIND the claimed commit (the claimed object is then
absent, which the check reports as "no such commit in this repository -- either
it was never pushed, or this checkout has not fetched it"). `scripts/pregate.sh`
fetches before it sweeps (line 96), BUT THAT FETCH IS BEST-EFFORT --
`git fetch -q origin 2>/dev/null || pf_note+="(fetch failed, using cached
$BASE) "` -- so an OFFLINE pregate still sweeps against a CACHED ref, and this
arm can then report a claimed commit as absent or not-on-history when the only
fault is that the fetch failed. That is the one shape where the arm's failure
text points at the copies and the real fault is elsewhere; the message names
"not fetched" for exactly this reason.

USAGE:
    scripts/check_run_state_copies.py --self-test
    scripts/check_run_state_copies.py --strict
    scripts/check_run_state_copies.py --report

EXIT CODES:
    0  the copies agree with each other, and the commit they claim for
       `origin/main` is on the live `origin/main`'s history (where that could
       be measured)
    1  the copies DISAGREE, or a claimed `origin/main` is not an ancestor of
       the live one (or is no commit this repository contains)
    2  the check could not measure (a copy is missing, or its region is gone)
       - FAIL CLOSED, never a green
"""

import argparse
import os
import re
import subprocess
import sys

# #10334: the verdict line names the TREE and the CHECKER that produced it.
# Fail-soft on purpose: a committed gate test copies a checker into a
# synthetic tree without its neighbours and asserts an exact exit code, so a
# hard import would turn that row red.  The fallback SAYS the identity is
# unknown rather than dropping it silently.
try:
    from ratchet_identity import suffix as _ratchet_suffix
except ImportError:
    def _ratchet_suffix(*_a, **_k):
        return (' [tree=unknown checker=unknown'
                ' (scripts/ratchet_identity.py is missing)]')

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# ---------------------------------------------------------------------------
# THE MANIFEST: where each copy of the run's state lives, and how the region
# that carries it is found.  A new run re-points these anchors (RUN_TAG and
# the anchors derived from it); a copy that is renamed or moved makes the
# region unresolvable, and the check FAILS CLOSED rather than skipping it.
# ---------------------------------------------------------------------------
RUN_TAG = "R44"

COPIES = (
    {"label": "CLAUDE.md",
     "path": "CLAUDE.md",
     "kind": "lines",
     "anchors": ("⇒ %s (" % RUN_TAG,)},
    {"label": "docs/ops/heartbeat.md",
     "path": "docs/ops/heartbeat.md",
     "kind": "section",
     "anchors": ("## %s (" % RUN_TAG,)},
    {"label": "docs/proposals/papers/master-plan.md",
     "path": "docs/proposals/papers/master-plan.md",
     "kind": "lines",
     "anchors": ("%s (2026-12-04, owner directive): THE RUN'S END IS" % RUN_TAG,)},
    {"label": "docs/proposals/papers/campaigns/builtin-call-admission.md",
     "path": "docs/proposals/papers/campaigns/builtin-call-admission.md",
     "kind": "lines",
     "anchors": ("- %s coordinator" % RUN_TAG,)},
    {"label": "docs/proposals/papers/campaigns/closures-cells.md",
     "path": "docs/proposals/papers/campaigns/closures-cells.md",
     "kind": "lines",
     "anchors": ("- %s coordinator" % RUN_TAG,)},
)

# ---------------------------------------------------------------------------
# THE FACTS.  REQUIRED facts must be stated by every copy; OPTIONAL facts may
# be stated by none, but if any copy states one they must all state the same.
# ---------------------------------------------------------------------------
RE_AUTOMATION_ID = re.compile(r"aut_[A-Za-z0-9]{16,}")
RE_EXPIRES = re.compile(
    r"expires\s+([0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}\+[0-9]{2}:[0-9]{2})")
RE_POOL = re.compile(r"pool\s*(?:is|:)\s*\**\s*(\d+)\s*MiniMax", re.IGNORECASE)
RE_ORIGIN_SHA = re.compile(
    r"`origin/main`\s*(?:IS(?: NOW)?|=)\s*`([0-9a-f]{7,40})`")

# The gate status is a CLOSED vocabulary of whole sentences.  A copy that
# states none of them is a FAIL ("unrecognised"), because a copy that has
# stopped saying which way the gate went is exactly how this defect returns.
#
# EVERY NORUN MARKER HERE HAS MATCHED REAL COPY-REGION TEXT ON THIS REPOSITORY'S
# HISTORY.  Measured over the 14 revisions that changed a marker count in the
# five copies (7 commits, each with its first parent; 70 copy-regions, of which
# 19 did not resolve and are EXCLUDED): "there is NO GATE in this run" 28 hits,
# "THIS RUN NEVER GATES AND NEVER PUSHES" 8, "NO-GATE instance" 10,
# "NO-GATE REGIME" 26, "THIS RUN DOES NOT GATE AT ALL" 2.  So "NO-GATE
# instance" is neither a typo nor a marker that "could never fire": it was the
# R44 section HEADING in docs/ops/heartbeat.md -- `## R44 (2026-12-04 →
# 2026-12-07) — the MiniMax-only, NO-GATE instance` -- from 7f3070ffa until
# 50878863f, and it matched that region at 10 revision/copy pairs.
#
# Two of these entries are NOT individually load-bearing, and the difference
# matters.  "NO-GATE instance" is redundant ON THE MEASURED HISTORY only --
# another marker also matched at every revision where it did -- so dropping it
# changes no verdict there, but it would turn a future run that uses only that
# phrasing (a no-gate run with a "NO-GATE instance" heading) from a pass into a
# fail-closed red.  It is therefore kept.  The uppercase "THERE IS NO GATE IN
# THIS RUN" is redundant BY CONSTRUCTION: `extract_facts` case-folds both the
# region and the marker, so it is the SAME matcher as the first entry and can
# never add coverage.  It is the one genuinely dead entry, and it is removed;
# `no two markers are the same matcher after case-folding` in --self-test keeps
# the next one from being added.
#
# No NORUN marker occurs in today's tree -- all five copies say the gate RAN --
# and that is not a defect.  A marker is a DETECTOR for a phrasing a copy might
# use; a phrasing that is in no marker fails CLOSED (the copy then "does not
# state the gate status"), never green.  --self-test drives every marker to
# prove the WIRING (a copy carrying it is read as NORUN); it does not and
# cannot prove that a marker matches any real prose.
GATE_MARKERS = {
    "RAN": ("THE GATE ALREADY RAN AND PUSHED",
            "its gate RAN and PUSHED"),
    "NORUN": ("there is NO GATE in this run",
              "THIS RUN DOES NOT GATE AT ALL",
              "THIS RUN NEVER GATES AND NEVER PUSHES",
              "NO-GATE instance",
              "NO-GATE REGIME"),
}

FACT_AUTOMATION_ID = "automation id"
FACT_RUN_END = "run end (the automation's `expires` bound)"
FACT_POOL = "pool size"
FACT_GATE_STATUS = "gate status"
FACT_ORIGIN_SHA = "the commit `origin/main` reached"

REQUIRED_FACTS = (FACT_AUTOMATION_ID, FACT_RUN_END, FACT_POOL, FACT_GATE_STATUS)
OPTIONAL_FACTS = (FACT_ORIGIN_SHA,)


class CheckError(Exception):
    """The check could not measure. Always a failure, never a pass."""


# ---------------------------------------------------------------------------
# region extraction
# ---------------------------------------------------------------------------

def region_lines(text, kind, anchors, path=""):
    """Return the lines of `text` that carry this copy's run state."""
    lines = text.splitlines()
    if kind == "lines":
        picked = [ln for ln in lines
                  if any(a in ln for a in anchors)]
    elif kind == "section":
        picked = []
        inside = False
        for ln in lines:
            if not inside:
                if any(a in ln for a in anchors):
                    inside = True
                    picked.append(ln)
                continue
            if ln.startswith("## "):
                break
            picked.append(ln)
    else:
        raise CheckError("unknown region kind %r" % kind)
    if not picked:
        raise CheckError(
            "no region found for anchors %r (kind %s) in %s — the run's copies "
            "have moved, or the run tag changed: re-point this script's "
            "manifest" % (list(anchors), kind, path))
    return picked


def read_copy(spec):
    path = os.path.join(REPO, spec["path"])
    if not os.path.isfile(path):
        raise CheckError("copy is missing: %s" % spec["path"])
    with open(path, "r", encoding="utf-8") as handle:
        text = handle.read()
    lines = region_lines(text, spec["kind"], spec["anchors"], spec["path"])
    return "\n".join(lines), len(lines)


# ---------------------------------------------------------------------------
# fact extraction
# ---------------------------------------------------------------------------

def extract_facts(region):
    """Map fact name -> sorted tuple of the values the region states."""
    facts = {}
    facts[FACT_AUTOMATION_ID] = tuple(sorted(set(RE_AUTOMATION_ID.findall(region))))
    facts[FACT_RUN_END] = tuple(sorted(set(RE_EXPIRES.findall(region))))
    facts[FACT_POOL] = tuple(sorted(set(RE_POOL.findall(region))))
    facts[FACT_ORIGIN_SHA] = tuple(sorted(set(RE_ORIGIN_SHA.findall(region))))

    statuses = set()
    lowered = region.lower()
    for status, markers in GATE_MARKERS.items():
        for marker in markers:
            if marker.lower() in lowered:
                statuses.add(status)
    facts[FACT_GATE_STATUS] = tuple(sorted(statuses))
    return facts


def evaluate(copies, live_sha=None, is_ancestor=None):
    """copies: sequence of (label, facts).  Returns (problems, agreed).

    `is_ancestor(claimed, live)` answers ARM 2's question and returns one of
    the ANCESTOR_* constants.  It is a PARAMETER so that --self-test can drive
    every branch of ARM 2 without a repository; `strict()` passes the git-backed
    `origin_ancestry`.
    """
    problems = []
    agreed = {}

    for label, facts in copies:
        for fact in REQUIRED_FACTS:
            if not facts.get(fact):
                problems.append(
                    "%s: does not state the %s" % (label, fact))
        for fact in list(REQUIRED_FACTS) + list(OPTIONAL_FACTS):
            values = facts.get(fact) or ()
            if len(values) > 1:
                problems.append(
                    "%s: states %d different values for the %s: %s"
                    % (label, len(values), fact, ", ".join(values)))

    for fact in list(REQUIRED_FACTS) + list(OPTIONAL_FACTS):
        seen = {}
        for label, facts in copies:
            values = facts.get(fact) or ()
            if values:
                seen.setdefault(values[0], []).append(label)
        if len(seen) > 1:
            problems.append(
                "the copies DISAGREE about the %s: %s"
                % (fact, "; ".join("%s says %r" % (labs[0], val)
                                   for val, labs in sorted(seen.items()))))
        elif seen:
            agreed[fact] = next(iter(seen))

    # ARM 2: the one live source a SCRIPT can reach.  `origin/main` is it, and
    # the question is ANCESTRY, not equality: an equality test has no fixed
    # point, because the gate's own push moves `origin/main` past the sha the
    # pushed tree names (the THIRD LIMIT in this module's docstring).
    status = agreed.get(FACT_GATE_STATUS)
    sha = agreed.get(FACT_ORIGIN_SHA)
    if status == "RAN" and not sha:
        problems.append(
            "the copies say the gate RAN but name no commit for `origin/main`, "
            "so the live-source arm cannot check them")
    if sha and live_sha:
        if is_ancestor is None:
            # FAIL CLOSED.  A caller that supplies no ancestry oracle must not
            # get a green with ARM 2 silently switched off -- that is how a
            # check stops measuring while still reporting agreement.
            problems.append(
                "the copies name %r for `origin/main`, but no ancestry oracle "
                "was supplied, so the live-source arm could not be measured — "
                "failing closed rather than reporting a green" % (sha,))
        else:
            verdict = is_ancestor(sha, live_sha)
            if verdict == ANCESTOR_NO:
                problems.append(
                    "the copies name %r for `origin/main`, but that commit is "
                    "NOT an ancestor of the live `origin/main` (%s) — the claim "
                    "is not on main's history" % (sha, live_sha))
            elif verdict == ANCESTOR_NO_OBJECT:
                problems.append(
                    "the copies name %r for `origin/main`, and this repository "
                    "contains no such commit, or that abbreviation is AMBIGUOUS "
                    "here — either it was never pushed, or this checkout has not "
                    "fetched it (the live `origin/main` is %s)"
                    % (sha, live_sha))
            elif verdict == ANCESTOR_UNAVAILABLE:
                problems.append(
                    "the copies name %r for `origin/main`, and git could not be "
                    "run to check it against the live `origin/main` (%s) — "
                    "failing closed rather than reporting a green"
                    % (sha, live_sha))
    return problems, agreed


# ---------------------------------------------------------------------------
# the live source
# ---------------------------------------------------------------------------

def live_origin_sha():
    """`git rev-parse origin/main`, or None when it cannot be resolved."""
    try:
        out = subprocess.run(
            ["git", "-C", REPO, "rev-parse", "--verify", "origin/main^{commit}"],
            capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.SubprocessError):
        return None
    if out.returncode != 0:
        return None
    value = out.stdout.strip()
    return value if re.fullmatch(r"[0-9a-f]{40}", value) else None


# ARM 2's three answers, plus the two ways it can fail to answer.  They are
# distinct on purpose: "not on main's history" and "no such commit here" send an
# operator to different places (re-point the copies vs. fetch), and neither may
# become a silent green.
ANCESTOR_YES = "yes"
ANCESTOR_NO = "no"
ANCESTOR_NO_OBJECT = "no-object"
ANCESTOR_UNAVAILABLE = "unavailable"


def origin_ancestry(claimed, live):
    """Is `claimed` on `live`'s history?  One of the ANCESTOR_* constants.

    `git merge-base --is-ancestor` exits 0 for yes and 1 for no; 128 (or any
    other status) means git could not resolve one of the names -- for an
    abbreviated `claimed` that is the "never pushed, or not fetched" case.
    """
    try:
        out = subprocess.run(
            ["git", "-C", REPO, "merge-base", "--is-ancestor", claimed, live],
            capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.SubprocessError):
        return ANCESTOR_UNAVAILABLE
    if out.returncode == 0:
        return ANCESTOR_YES
    if out.returncode == 1:
        return ANCESTOR_NO
    return ANCESTOR_NO_OBJECT


# ---------------------------------------------------------------------------
# the self-test
# ---------------------------------------------------------------------------

SYNTHETIC = {
    "CLAUDE.md":
        "**⇒ R44 (2026-12-04, owner directive): THE RUN'S END IS "
        "2026-12-07 16:36 NZDT.**\n"
        "**⇒ R44 (2026-12-05, owner directive): THE GATE ALREADY RAN AND PUSHED "
        "-- `origin/main` IS NOW `1c2c61064`.** The heartbeat is an "
        "automation (id `aut_245b6700e001TnKAlB6SmWuLwD`, `expires "
        "2026-12-07T16:36:00+13:00`).\n"
        "**⇒ R44 (2026-12-04, owner directive): THIS RUN'S POOL IS **4 MINIMAX "
        "LANES**.**\n",
    "docs/ops/heartbeat.md":
        "## R44 (2026-12-04 → 2026-12-07)\n"
        "2. **THE GATE ALREADY RAN AND PUSHED.** **`origin/main` IS `1c2c61064`**\n"
        "3. id **`aut_245b6700e001TnKAlB6SmWuLwD`**, `expires "
        "2026-12-07T16:36:00+13:00`.\n"
        "1. **The pool is 4 MiniMax agents.**\n",
    "docs/proposals/papers/master-plan.md":
        "**R44 (2026-12-04, owner directive): THE RUN'S END IS 2026-12-07 16:36 "
        "NZDT (MONDAY)** ... the answer to the gate question **was** *\"No gate, "
        "keep banking\"* -- **superseded on 2026-12-05** ... **THE GATE ALREADY "
        "RAN AND PUSHED** ... **`origin/main` IS NOW `1c2c61064`** ... Pool: 4 "
        "MiniMax agents in total ... (id `aut_245b6700e001TnKAlB6SmWuLwD`, "
        "`expires 2026-12-07T16:36:00+13:00`).\n",
    "docs/proposals/papers/campaigns/builtin-call-admission.md":
        "- R44 coordinator (OpenCode MiniMax-M4). The run ends **2026-12-07 "
        "16:36 NZDT (MONDAY)** ... **`origin/main` IS NOW `1c2c61064`** ... "
        "**THE GATE ALREADY RAN AND PUSHED** ... Pool: 4 MiniMax agents ... (id "
        "`aut_245b6700e001TnKAlB6SmWuLwD`, `expires 2026-12-07T16:36:00+13:00`).\n",
    "docs/proposals/papers/campaigns/closures-cells.md":
        "- R44 coordinator (OpenCode MiniMax-M4). The run runs **2026-12-04 → "
        "2026-12-07 16:36 NZDT (MONDAY)** ... **`origin/main` IS NOW "
        "`1c2c61064`** ... **THE GATE ALREADY RAN AND PUSHED** ... Pool: 4 "
        "MiniMax agents ... (id `aut_245b6700e001TnKAlB6SmWuLwD`, `expires "
        "2026-12-07T16:36:00+13:00`).\n",
}

LIVE = "1c2c610642e561fb1cfe831005c45189b7e62c00"
CLAIMED_SHA = "1c2c61064"
# A LATER `origin/main` -- what the tree looks like the moment the gate's own
# push lands.  It deliberately does NOT start with CLAIMED_SHA: the equality
# (prefix) test this check used to apply is RED on it, the ancestry test is
# GREEN.  See the THIRD LIMIT in the module docstring.
LIVE_LATER = "162fd21132ac4c4543f823147903cd98f3c31f19"
# A live `origin/main` the claimed commit is NOT on the history of.
LIVE_UNRELATED = "0f1e2d3c4b5a69788796a5b4c3d2e1f0091827364"


def synthetic_ancestry(claimed, live):
    """The self-test's stand-in for `origin_ancestry`.

    Keeps --self-test repository-free (no git, no checkout) while still driving
    every branch ARM 2 has, including the one the equality test got wrong.
    """
    if claimed != CLAIMED_SHA:
        return ANCESTOR_NO_OBJECT
    if live in (LIVE, LIVE_LATER):
        return ANCESTOR_YES
    if live == LIVE_UNRELATED:
        return ANCESTOR_NO
    return ANCESTOR_NO_OBJECT


def synthetic_copies(overrides=None):
    overrides = overrides or {}
    out = []
    for spec in COPIES:
        text = overrides.get(spec["label"], SYNTHETIC[spec["label"]])
        out.append((spec["label"], extract_facts(text)))
    return out


def self_test():
    """Prove the detector still detects. Build-free and synthetic.

    A checker that cannot detect a mismatch proves nothing when it reports a
    match, so the gate runs this first -- the same rule every sibling ratchet
    in this family follows.
    """
    ok = True

    def chk(description, condition):
        nonlocal ok
        print("  [%s] %s" % ("ok" if condition else "FAIL", description))
        if not condition:
            ok = False

    problems, agreed = evaluate(synthetic_copies(), LIVE, synthetic_ancestry)
    chk("five identical copies agree", not problems)
    chk("the agreed facts are the ones the copies state",
        agreed.get(FACT_AUTOMATION_ID) == "aut_245b6700e001TnKAlB6SmWuLwD"
        and agreed.get(FACT_POOL) == "4"
        and agreed.get(FACT_RUN_END) == "2026-12-07T16:36:00+13:00"
        and agreed.get(FACT_GATE_STATUS) == "RAN"
        and agreed.get(FACT_ORIGIN_SHA) == CLAIMED_SHA)

    stale = dict(SYNTHETIC)
    stale["docs/proposals/papers/campaigns/closures-cells.md"] = (
        stale["docs/proposals/papers/campaigns/closures-cells.md"]
        .replace("aut_245b6700e001TnKAlB6SmWuLwD", "aut_23f205d3d002WCRb49Eg4od0Vr"))
    problems, _ = evaluate(synthetic_copies(stale), LIVE, synthetic_ancestry)
    chk("a copy naming a different automation id is detected",
        any("DISAGREE" in p and FACT_AUTOMATION_ID in p for p in problems))

    stale = dict(SYNTHETIC)
    stale["docs/proposals/papers/campaigns/closures-cells.md"] = (
        stale["docs/proposals/papers/campaigns/closures-cells.md"]
        .replace("Pool: 4 MiniMax agents", "Pool: 6 MiniMax agents"))
    problems, _ = evaluate(synthetic_copies(stale), LIVE, synthetic_ancestry)
    chk("a copy naming a different pool size is detected",
        any("DISAGREE" in p and FACT_POOL in p for p in problems))

    # Every NORUN marker is a detector for a false present-tense claim, so drive
    # each one: a copy carrying it must be read as NORUN and must therefore
    # disagree with the four copies that say the gate RAN.  This proves the
    # WIRING, not that the marker matches any real prose -- see the note above
    # GATE_MARKERS for the measured hits each one has on this repo's history.
    for marker in GATE_MARKERS["NORUN"]:
        stale = dict(SYNTHETIC)
        stale["docs/proposals/papers/campaigns/closures-cells.md"] = (
            stale["docs/proposals/papers/campaigns/closures-cells.md"]
            .replace("**THE GATE ALREADY RAN AND PUSHED**", "**%s**" % marker))
        problems, _ = evaluate(synthetic_copies(stale), LIVE, synthetic_ancestry)
        chk("the NORUN marker %r is detected" % marker,
            any("DISAGREE" in p and FACT_GATE_STATUS in p for p in problems))

    # A marker that is the SAME matcher as another after case-folding can never
    # add coverage -- it is dead weight that reads as vocabulary.  "THERE IS NO
    # GATE IN THIS RUN" was exactly that against "there is NO GATE in this run"
    # and is gone; this row keeps the next one from being added.
    folded = {}
    for status, markers in GATE_MARKERS.items():
        for marker in markers:
            folded.setdefault((status, marker.lower()), []).append(marker)
    chk("no two gate markers are the same matcher after case-folding",
        all(len(v) == 1 for v in folded.values()))

    stale = dict(SYNTHETIC)
    stale["docs/proposals/papers/campaigns/closures-cells.md"] = (
        stale["docs/proposals/papers/campaigns/closures-cells.md"]
        .replace("Pool: 4 MiniMax agents", ""))
    problems, _ = evaluate(synthetic_copies(stale), LIVE, synthetic_ancestry)
    chk("a copy that stops stating the pool is detected",
        any("does not state" in p and FACT_POOL in p for p in problems))

    # ARM 2.  The claimed commit is on the history of a LATER `origin/main` --
    # which is what every tree that follows a push looks like, the gate's own
    # push included.  This row is the one the equality test could not pass.
    problems, _ = evaluate(synthetic_copies(), LIVE_LATER, synthetic_ancestry)
    chk("a claimed `origin/main` that is an ANCESTOR of a later live "
        "`origin/main` is not flagged", not problems)

    problems, _ = evaluate(synthetic_copies(), LIVE_UNRELATED, synthetic_ancestry)
    chk("a claimed `origin/main` that is not on the live one's history is "
        "detected",
        any("NOT an ancestor" in p for p in problems))

    stale = dict(SYNTHETIC)
    for label in stale:
        stale[label] = stale[label].replace(CLAIMED_SHA, "deadbeefff")
    problems, _ = evaluate(synthetic_copies(stale), LIVE, synthetic_ancestry)
    chk("a claimed `origin/main` this repository does not contain is detected",
        any("no such commit" in p for p in problems))

    stale = dict(SYNTHETIC)
    for label in stale:
        stale[label] = stale[label].replace(CLAIMED_SHA, "")
    problems, _ = evaluate(synthetic_copies(stale), LIVE, synthetic_ancestry)
    chk("copies that say the gate RAN but name no commit are detected",
        any("name no commit" in p for p in problems))

    # The two ways ARM 2 can fail to ANSWER, which must both fail closed rather
    # than report a green.  Without these rows --self-test would not cover every
    # branch of ARM 2, and the claim that it does would be false.
    problems, _ = evaluate(synthetic_copies(), LIVE,
                           lambda claimed, live: ANCESTOR_UNAVAILABLE)
    chk("a claimed `origin/main` git could not be asked about is detected",
        any("could not be run" in p for p in problems))

    problems, _ = evaluate(synthetic_copies(), LIVE, None)
    chk("a claimed `origin/main` with no ancestry oracle supplied is detected",
        any("no ancestry oracle" in p for p in problems))

    # TRUE HISTORY must not be flagged: the dated 2026-12-04 answer is kept by
    # the copies as a quotation, and the R38-ext end is a dated historical end.
    history = dict(SYNTHETIC)
    history["CLAUDE.md"] = history["CLAUDE.md"] + (
        "**⇒ THE RUN'S END IS 2026-11-07 02:00 NZDT (SATURDAY)** (the R38-ext\n"
        "end; the R44 clause above supersedes it).\n")
    problems, _ = evaluate(synthetic_copies(history), LIVE, synthetic_ancestry)
    chk("a dated historical run end is not flagged",
        not problems)

    # A copy whose gate status cannot be read must FAIL, not pass.
    stale = dict(SYNTHETIC)
    stale["docs/proposals/papers/campaigns/closures-cells.md"] = (
        stale["docs/proposals/papers/campaigns/closures-cells.md"]
        .replace("**THE GATE ALREADY RAN AND PUSHED**", ""))
    problems, _ = evaluate(synthetic_copies(stale), LIVE, synthetic_ancestry)
    chk("a copy that stops saying which way the gate went is detected",
        any("does not state" in p and FACT_GATE_STATUS in p for p in problems))

    # A copy whose REGION cannot be found must fail closed with a CheckError
    # that names the path -- never a traceback, and never a silent skip.  This
    # row drives the path that used to raise NameError instead (measured on
    # HEAD 25899a9f0: `NameError: name 'spec' is not defined`, so the documented
    # message never printed and the documented exit 2 came out as exit 1).  The
    # manifest is run-scoped, so re-pointing it is the FIRST thing the next run
    # does.
    try:
        region_lines("no anchors in this text\n", "lines",
                     ("- %s coordinator" % RUN_TAG,),
                     "docs/proposals/papers/campaigns/closures-cells.md")
        raised = None
    except CheckError as exc:
        raised = str(exc)
    chk("a region that cannot be found fails closed with a message naming the "
        "path",
        raised is not None
        and "closures-cells.md" in raised
        and "re-point this script's manifest" in raised)

    print("check_run_state_copies --self-test: "
          + ("OK" if ok else "FAILED"))
    return 0 if ok else 1


# ---------------------------------------------------------------------------
# the modes
# ---------------------------------------------------------------------------

def collect():
    copies = []
    for spec in COPIES:
        region, nlines = read_copy(spec)
        copies.append((spec["label"], extract_facts(region)))
        print("  %-56s %4d line(s) of run state"
              % (spec["label"], nlines))
    return copies


def report(copies, live_sha):
    for label, facts in copies:
        print("== %s" % label)
        for fact in (FACT_AUTOMATION_ID, FACT_RUN_END, FACT_POOL,
                     FACT_GATE_STATUS, FACT_ORIGIN_SHA):
            values = facts.get(fact) or ()
            print("   %-42s %s" % (fact, ", ".join(values) if values else "-"))


def strict():
    try:
        copies = collect()
    except CheckError as exc:
        print("check_run_state_copies: ERROR: " + str(exc)
              + _ratchet_suffix(REPO), file=sys.stderr)
        print("check_run_state_copies: FAIL (could not measure)"
              + _ratchet_suffix(REPO), file=sys.stderr)
        return 2
    live_sha = live_origin_sha()
    if live_sha is None:
        print("check_run_state_copies: NOTE: `origin/main` is not resolvable in "
              "this checkout -- the live-source arm was NOT MEASURED")
    problems, agreed = evaluate(copies, live_sha, origin_ancestry)
    if problems:
        sys.stdout.flush()
        print("check_run_state_copies: FAIL -- the copies of the run's state do "
              "not agree, or a claimed `origin/main` is not on the live one's "
              "history:" + _ratchet_suffix(REPO), file=sys.stderr)
        for problem in problems:
            print("  - " + problem, file=sys.stderr)
        return 1
    print("check_run_state_copies: OK -- %d copies agree"
          % len(copies) + _ratchet_suffix(REPO))
    print("   automation id   %s" % agreed.get(FACT_AUTOMATION_ID))
    print("   run end         %s" % agreed.get(FACT_RUN_END))
    print("   pool            %s" % agreed.get(FACT_POOL))
    print("   gate status     %s" % agreed.get(FACT_GATE_STATUS))
    print("   origin/main     %s" % agreed.get(FACT_ORIGIN_SHA))
    if live_sha:
        print("   live origin/main %s (the claimed commit is on its history)"
              % live_sha)
    return 0


def main(argv):
    parser = argparse.ArgumentParser(
        description="keep the prose copies of a run's state in agreement")
    parser.add_argument("--self-test", action="store_true",
                        help="prove the detector still detects (build-free)")
    parser.add_argument("--strict", action="store_true",
                        help="gate mode: the copies must agree")
    parser.add_argument("--report", action="store_true",
                        help="print the facts each copy states")
    args = parser.parse_args(argv)

    if args.self_test:
        return self_test()
    if args.report:
        try:
            copies = collect()
        except CheckError as exc:
            print("check_run_state_copies: ERROR: " + str(exc), file=sys.stderr)
            return 2
        report(copies, live_origin_sha())
        return 0
    if args.strict:
        return strict()

    parser.print_help()
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
