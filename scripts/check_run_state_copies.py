#!/usr/bin/env python3
"""check_run_state_copies.py - keep the prose copies of a run's state in
agreement with EACH OTHER, and with the one live source a script can reach
(#10352).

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

  ARM 2 (the live source). The one fact with a live source a SCRIPT can
  reach is `origin/main`: the copies claim "origin/main IS NOW <sha>", and
  `git rev-parse origin/main` is that sha's own authority. ARM 2 requires the
  claimed sha to be a prefix of the live one. If `origin/main` cannot be
  resolved in this checkout, ARM 2 is reported as NOT MEASURED and skipped.

WHAT THIS CHECK DOES NOT MEASURE, AND WHY. The live heartbeat automation's
id, its `expires` bound and the pool size live in the orchestrator's server,
not in this repository, and they are NOT reachable from a script: the
`opencode` API exposes `session.*` but has no automation operation --

    $ opencode api automation.list
    UnknownError: ... [cause]: Error: Operation not found: automation.list

so ARM 2 cannot be extended to the automation id without inventing a source.
The consequence is stated plainly: if EVERY copy named the SAME DEAD
automation id, this check would PASS. It catches a copy that disagrees with
the others, and it catches a claimed `origin/main` that has moved; it cannot
catch four copies that are wrong together. That gap is why the prose copies
carry the live source's values verbatim, and why this check's manifest below
is one edit away from being re-pointed at the next run.

A SECOND LIMIT, STATED BECAUSE IT IS THE ONE THAT BIT THIS RUN. A needle must
distinguish a STALE POINTER from TRUE HISTORY. So this check reads the run's
end from the automation's machine-form `expires` bound and NOT from the prose
"2026-12-07 16:36 NZDT", because CLAUDE.md's Gates bullet also carries the
R38-ext end ("2026-11-07 02:00 NZDT") -- a DATED, TRUE historical end that
the same bullet's R44 clause explicitly supersedes. A date count could not
tell those two apart. For the same reason the gate-status vocabulary is a
CLOSED list of whole sentences, and the 2026-12-04 answer ("No gate, keep
banking") is NOT in it: the copies keep that answer as a DATED quotation, and
a checker that flagged it would be flagging true history.

USAGE:
    scripts/check_run_state_copies.py --self-test
    scripts/check_run_state_copies.py --strict
    scripts/check_run_state_copies.py --report

EXIT CODES:
    0  the copies agree with each other, and with `origin/main` where that
       could be measured
    1  the copies DISAGREE, or a claimed `origin/main` is not the live one
    2  the check could not measure (a copy is missing, or its region is gone)
       - FAIL CLOSED, never a green
"""

import argparse
import os
import re
import subprocess
import sys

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
GATE_MARKERS = {
    "RAN": ("THE GATE ALREADY RAN AND PUSHED",
            "its gate RAN and PUSHED"),
    "NORUN": ("there is NO GATE in this run",
              "THERE IS NO GATE IN THIS RUN",
              "THIS RUN DOES NOT GATE AT ALL",
              "THIS RUN NEVER GATES AND NEVER PUSHES",
              "NO-GATE instance"),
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
            "manifest" % (list(anchors), kind, spec["path"]))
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


def evaluate(copies, live_sha=None):
    """copies: sequence of (label, facts).  Returns (problems, agreed)."""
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

    # ARM 2: the live source a SCRIPT can reach.  `origin/main` is the one.
    status = agreed.get(FACT_GATE_STATUS)
    sha = agreed.get(FACT_ORIGIN_SHA)
    if status == "RAN" and not sha:
        problems.append(
            "the copies say the gate RAN but name no commit for `origin/main`, "
            "so the live-source arm cannot check them")
    if sha and live_sha:
        if not live_sha.startswith(sha):
            problems.append(
                "the copies say `origin/main` is %r, but the live `origin/main` "
                "is %s" % (sha, live_sha))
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

    problems, agreed = evaluate(synthetic_copies(), LIVE)
    chk("five identical copies agree", not problems)
    chk("the agreed facts are the ones the copies state",
        agreed.get(FACT_AUTOMATION_ID) == "aut_245b6700e001TnKAlB6SmWuLwD"
        and agreed.get(FACT_POOL) == "4"
        and agreed.get(FACT_RUN_END) == "2026-12-07T16:36:00+13:00"
        and agreed.get(FACT_GATE_STATUS) == "RAN"
        and agreed.get(FACT_ORIGIN_SHA) == "1c2c61064")

    stale = dict(SYNTHETIC)
    stale["docs/proposals/papers/campaigns/closures-cells.md"] = (
        stale["docs/proposals/papers/campaigns/closures-cells.md"]
        .replace("aut_245b6700e001TnKAlB6SmWuLwD", "aut_23f205d3d002WCRb49Eg4od0Vr"))
    problems, _ = evaluate(synthetic_copies(stale), LIVE)
    chk("a copy naming a different automation id is detected",
        any("DISAGREE" in p and FACT_AUTOMATION_ID in p for p in problems))

    stale = dict(SYNTHETIC)
    stale["docs/proposals/papers/campaigns/closures-cells.md"] = (
        stale["docs/proposals/papers/campaigns/closures-cells.md"]
        .replace("Pool: 4 MiniMax agents", "Pool: 6 MiniMax agents"))
    problems, _ = evaluate(synthetic_copies(stale), LIVE)
    chk("a copy naming a different pool size is detected",
        any("DISAGREE" in p and FACT_POOL in p for p in problems))

    stale = dict(SYNTHETIC)
    stale["docs/proposals/papers/campaigns/closures-cells.md"] = (
        stale["docs/proposals/papers/campaigns/closures-cells.md"]
        .replace("**THE GATE ALREADY RAN AND PUSHED**",
                 "**there is NO GATE in this run**"))
    problems, _ = evaluate(synthetic_copies(stale), LIVE)
    chk("a copy claiming the run does not gate is detected",
        any("DISAGREE" in p and FACT_GATE_STATUS in p for p in problems))

    stale = dict(SYNTHETIC)
    stale["docs/proposals/papers/campaigns/closures-cells.md"] = (
        stale["docs/proposals/papers/campaigns/closures-cells.md"]
        .replace("Pool: 4 MiniMax agents", ""))
    problems, _ = evaluate(synthetic_copies(stale), LIVE)
    chk("a copy that stops stating the pool is detected",
        any("does not state" in p and FACT_POOL in p for p in problems))

    stale = dict(SYNTHETIC)
    for label in stale:
        stale[label] = stale[label].replace("1c2c61064", "deadbeefff")
    problems, _ = evaluate(synthetic_copies(stale), LIVE)
    chk("a claimed `origin/main` that is not the live one is detected",
        any("live `origin/main`" in p for p in problems))

    # TRUE HISTORY must not be flagged: the dated 2026-12-04 answer is kept by
    # the copies as a quotation, and the R38-ext end is a dated historical end.
    history = dict(SYNTHETIC)
    history["CLAUDE.md"] = history["CLAUDE.md"] + (
        "**⇒ THE RUN'S END IS 2026-11-07 02:00 NZDT (SATURDAY)** (the R38-ext\n"
        "end; the R44 clause above supersedes it).\n")
    problems, _ = evaluate(synthetic_copies(history), LIVE)
    chk("a dated historical run end is not flagged",
        not problems)

    # A copy whose gate status cannot be read must FAIL, not pass.
    stale = dict(SYNTHETIC)
    stale["docs/proposals/papers/campaigns/closures-cells.md"] = (
        stale["docs/proposals/papers/campaigns/closures-cells.md"]
        .replace("**THE GATE ALREADY RAN AND PUSHED**", ""))
    problems, _ = evaluate(synthetic_copies(stale), LIVE)
    chk("a copy that stops saying which way the gate went is detected",
        any("does not state" in p and FACT_GATE_STATUS in p for p in problems))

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
        print("check_run_state_copies: ERROR: " + str(exc), file=sys.stderr)
        print("check_run_state_copies: FAIL (could not measure)", file=sys.stderr)
        return 2
    live_sha = live_origin_sha()
    if live_sha is None:
        print("check_run_state_copies: NOTE: `origin/main` is not resolvable in "
              "this checkout -- the live-source arm was NOT MEASURED")
    problems, agreed = evaluate(copies, live_sha)
    if problems:
        sys.stdout.flush()
        print("check_run_state_copies: FAIL -- the copies of the run's state "
              "disagree:", file=sys.stderr)
        for problem in problems:
            print("  - " + problem, file=sys.stderr)
        return 1
    print("check_run_state_copies: OK -- %d copies agree"
          % len(copies))
    print("   automation id   %s" % agreed.get(FACT_AUTOMATION_ID))
    print("   run end         %s" % agreed.get(FACT_RUN_END))
    print("   pool            %s" % agreed.get(FACT_POOL))
    print("   gate status     %s" % agreed.get(FACT_GATE_STATUS))
    print("   origin/main     %s" % agreed.get(FACT_ORIGIN_SHA))
    if live_sha:
        print("   live origin/main %s" % live_sha)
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
