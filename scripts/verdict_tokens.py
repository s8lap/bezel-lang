#!/usr/bin/env python3
"""verdict_tokens.py — the CLOSED verdict-token set, the DECLARATION rule, and
the NAME-SCOPED harvest of review verdicts.

WHY THIS FILE EXISTS.  The `verdict-token` row of scripts/handback_check.sh
exists because every review report in a run is REQUIRED to end in exactly one
verdict line, so that line is the coordinator's harvest key — and a PRODUCER's
handback that carries one can be read as a review verdict for a branch that had
NO review at all (rev-n27's caveat C1, rev-n33).

The rule that row enforces is POSITIONAL: a line DECLARES a verdict when, after
the leading markdown decoration is stripped, the line's CONTENT begins with
"VERDICT:" (or with the bare "NO VERDICT"), or when the line is ONE inline-code
span whose content declares one.  The hazard that row names is NOT positional
("a coordinator grepping for the LAST VERDICT: line").  #10332 recorded the
mismatch and asked for a decision; rev-n57 §6c ruled on it: **option (b) — make
the harvest NAME-SCOPED** — the coordinator reads the run's `reviews/` directory
(one file per review) instead of grepping the producer handbacks.  Option (a)
(token-based) was REFUSED: it fires on the corpus's honest prose, and a check
that flags honest prose gets disabled, which is worse than the gap.

So the harvest lives HERE, beside the rule: `--harvest DIR` reads the review
reports by NAME and takes each report's TERMINAL verdict line.  It never reads
a producer handback, so a handback's mid-line verdict token is a MENTION the
harvest cannot see, and the positional rule in the row is exactly right.

TWO TOKEN SETS, AND THEY ARE DISJOINT.  The detector's closed set is the
review contract's five (ACCEPT, ACCEPT-W-NOTES, ACCEPT-HOLD, REJECT, NO
VERDICT) PLUS the check script's own three (PASS, PASS-WITH-WARNINGS, FAIL),
because BOTH readers of a declaration have to tell a CHECK verdict from a
review one.  The ROW flags a producer handback that declares ANY of the eight,
and a producer's pasted `handback_check.sh` output lands in its handback AS A
DECLARATION (MEASURED with the detector below: 6 handbacks of this run's
357-handback corpus carry 8 declaring lines whose token is a CHECK verdict).
The HARVEST needs the three
for the other side: a REVIEW report pastes check output too (MEASURED in the
next paragraph), and the harvest has to call that "a CHECK verdict, not one
of the review contract's five" instead of "does not declare a verdict".  The
harvest only ever accepts the review contract's FIVE: the terminal line of a
review report is a review verdict, and a check verdict pasted at the end of a
report is not one.  That is what makes the name-scoped harvest safe to
automate.

THE HARVEST RULE IS "THE TERMINAL LINE", NOT "THE ONLY LINE".  MEASURED with
the detector below over this run's real review reports -- the run's `reviews/`
directory, pattern `rev-*.md`, 357 reports as of 2026-12-06 09:33 (+1300),
whose contents md5 to 3edf20f80f370befe644938e75ccb166 taken in name order:
22 carry MORE than one declaring line, 28 extra declaring lines in all -- 17
pasted CHECK verdicts (11 FAIL, 2 PASS, 4 PASS-WITH-WARNINGS -- what
`handback_check.sh` prints) and 11 pasted REVIEW verdicts (7 REJECT,
3 ACCEPT-W-NOTES, 1 NO VERDICT -- a review quoting the verdict it is answering,
or the verdict of the review it replaces).  11 of the 22 carry a pasted CHECK
verdict; 11 of them a pasted REVIEW verdict.  So a harvest that required
"exactly one declaring line in the file" would fail 22 real reports, and the
harvest takes the LAST non-blank line and requires it to declare one of the
five.  (The corpus GROWS as reviews land, so this is a dated snapshot of the
357 reports named here and NOT a standing figure: the figure MOVES with the
corpus.  RE-DERIVE IT with the RECIPE below -- run over the corpus named here it
prints the six figures this paragraph carries, and it prints that corpus's md5,
so a reader can tell whether the corpus they hold is the one these figures were
measured on.  A recipe that does not run is worse than no recipe:
`--declarations` takes a FILE and cannot be handed a directory, so it is NOT
the recipe for this figure.)

THE RECIPE -- run it from the repository root with the run's `reviews/`
directory as the argument.  It is written FLUSH LEFT so that it can be copied
verbatim ONCE THE DIRECTORY IS SUBSTITUTED into the `<REPORTS-DIR>` placeholder
on the command line -- and that placeholder sits INSIDE DOUBLE QUOTES, so the
substituted path reaches `sys.argv[1]` as ONE argument even when it contains a
SPACE (unquoted, the shell SPLIT the path at the space, and the recipe measured
the truncated prefix and reported that measurement with exit 0).  The shell
still acts on `$`, a backtick, `"` and `\\` inside double quotes, so a path
holding one of those has to be escaped by the reader (a backslash before each
of them).  Pasted unsubstituted the recipe measures nothing -- python takes the
literal text `<REPORTS-DIR>` as `sys.argv[1]`, the glob finds no report there,
and the guard below exits non-zero -- so a literal paste never reports a
measurement.  And it FAILS (non-zero exit) when it measures nothing: the guard
is a `sys.exit`, not an `assert`, so it holds under `PYTHONOPTIMIZE=1` too.

python3 - "<REPORTS-DIR>" <<'PY'
import glob, hashlib, sys
sys.path.insert(0, "scripts")
import verdict_tokens as v
C = set(v.TOKENS) - set(v.REVIEW_TOKENS)
P = sorted(glob.glob(sys.argv[1] + "/rev-*.md"))
if not P:
    sys.exit("no rev-*.md under " + sys.argv[1])
T = [[t for t in map(v.declaration_token, v._read_lines(p)) if t] for p in P]
E = [t for d in T for t in d[:-1]]
cr = {i for i, d in enumerate(T) if any(t in C for t in d[:-1])}
rr = {i for i, d in enumerate(T) if any(t not in C for t in d[:-1])}
print("multi=%d extra=%d check=%d review=%d check_reports=%d review_reports=%d"
      % (sum(len(d) > 1 for d in T), len(E), sum(t in C for t in E),
         sum(t not in C for t in E), len(cr), len(rr)))
print("corpus_md5=%s"
      % hashlib.md5(b"".join(open(p, "rb").read() for p in P)).hexdigest())
PY

Usage:
  scripts/verdict_tokens.py --declarations FILE   # the row's detector
  scripts/verdict_tokens.py --harvest DIR [--pattern GLOB]

Exit codes: 0 = clean, 1 = a finding, 2 = a usage or IO error (never "green").
"""

import argparse
import glob
import os
import re
import sys

# The CLOSED verdict-token set: the review contract's verdict list (ACCEPT,
# ACCEPT-W-NOTES, ACCEPT-HOLD, REJECT, NO VERDICT) plus the check script's own
# verdicts (PASS, PASS-WITH-WARNINGS, FAIL).  Nothing else is a verdict and
# nothing is invented here; the alternatives are ordered longest-first so
# ACCEPT-W-NOTES is not read as ACCEPT.
TOKENS = ("ACCEPT-W-NOTES", "ACCEPT-HOLD", "PASS-WITH-WARNINGS",
          "NO VERDICT", "ACCEPT", "PASS", "FAIL", "REJECT")

# The review contract's own FIVE.  These are the only tokens a review report
# may END in, and they are disjoint from the check script's three.
REVIEW_TOKENS = ("ACCEPT-W-NOTES", "ACCEPT-HOLD", "NO VERDICT", "ACCEPT", "REJECT")

_TOKEN_ALT = "|".join(re.escape(t) for t in TOKENS)

# An EMPHASIS RUN, longest first so "***" is not read as "*" plus "**".
_EMPH = r"(?:\*\*\*|___|\*\*|__|\*|_)"

# A line DECLARES a verdict when its CONTENT starts with "VERDICT:" followed by
# the token, or with the bare "NO VERDICT".  The LABEL may carry its own
# emphasis ("**VERDICT:** ACCEPT" is a declaration whose label is bold): the
# emphasis runs sit between the colon and the token, and the token itself may
# be emphasised too.  MEASURED: before the emphasis runs were allowed there,
# the whole label-only-emphasis family slipped past the row (rev-n57 §2c).
_DECL = re.compile(r"^(?:VERDICT:[ \t]*(?:%s)*[ \t]*(%s)|NO VERDICT)" % (_EMPH, _TOKEN_ALT))

# The token's own boundary: a word character right after the token means the
# token is a PREFIX of a longer word ("ACCEPTEDISH" is not "ACCEPT").  The
# underscore is the awkward one: the row's own comment names "_BOUND counts _ as
# a word character" as the root cause of the underscore family's gap, because
# the closing mark of "_VERDICT: ACCEPT_" is the same character as the one in
# an identifier.  So an underscore is a word character only when another word
# character follows it ("ACCEPT_foo"); on its own, or before whitespace or
# punctuation, it is an EMPHASIS MARK.
_BOUND = re.compile(r"[A-Za-z0-9_-]")

# The decoration a declaration may carry: leading whitespace, block-quote
# markers, list markers, HEADING markers, bold/italic marks.  Inline code is
# NOT stripped: a backticked token is a MENTION, not the line's own content.
#
# The emphasis marks come in BOTH flavours: "**" (bold), "__" (bold), "*"
# (italic) and "_" (italic).  A single "_" belongs here: "_VERDICT: ACCEPT_"
# is an italic declaration, and without it the whole family slipped past the
# row (rev-n45's note N2 -- the leading "_" was never stripped, and the
# trailing "_" tripped _BOUND, which counts "_" as a word character).
#
# The HEADING marker belongs here for the same reason: "## VERDICT: ACCEPT" is
# a declaration, and the shape is natural in this repo's producer handbacks
# (rev-n57 §6d ruled it into #10332).
_DECOR = re.compile(r"^(?:[ \t]+|>[ \t]*|[-*+][ \t]+|[0-9]+[.)][ \t]+"
                    r"|#{1,6}[ \t]+|\*\*|__|\*|_)+")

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
# verdict only when its content is exactly this (see declaration_token()).
#
# The gloss may nest ONE level of parentheses: "> VERDICT: ACCEPT (see the
# contract (v0.131))" is still a quote that IS the verdict, and a gloss that
# cannot nest would silently stop declaring it (MEASURED: the first cut of
# _ONLY used a non-nesting gloss and that shape stopped FAILING).
_GLOSS = r"(?:\((?:[^()]|\([^()]*\))*\))?"
_ONLY = re.compile(r"^(?:VERDICT:[ \t]*(?:%s)*[ \t]*(%s)|NO VERDICT)[ \t]*%s[ \t]*[.,;:!?]*$"
                   % (_EMPH, _TOKEN_ALT, _GLOSS))

# The bracket pairs whose balance tells a FRAGMENT from a declaration.
_BRACKETS = (("(", ")"), ("[", "]"), ("{", "}"))


def strip_decoration(line):
    """The line's CONTENT: leading and trailing markdown decoration removed."""
    prev = None
    while prev != line:
        prev = line
        line = _DECOR.sub("", line, count=1)
    return _TRAIL.sub("", line)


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


def _wordlike(rest):
    """True when the text right after the token CONTINUES THE WORD.

    The underscore is the awkward case and the reason this is not a plain
    character class: the closing mark of "_VERDICT: ACCEPT_" and the
    underscore of "ACCEPT_foo" are the same character.  So an UNDERSCORE RUN
    is an emphasis mark when what follows it is not a word character (the
    run of a bold span, "__VERDICT: ACCEPT__ (partial fix)"), and part of an
    identifier when a word character follows it.
    """
    if not rest:
        return False
    if rest[0] == "_":
        run = re.match(r"_+", rest).group(0)
        after = rest[len(run):]
        return bool(after) and bool(_BOUND.match(after[0]))
    return bool(_BOUND.match(rest[0]))


def declaration_token(raw):
    """The verdict token this line DECLARES, or None when it declares none.

    A line DECLARES a verdict (as opposed to mentioning one) when, after the
    leading markdown decoration is stripped, the line's CONTENT begins with
    "VERDICT:" (or with the bare "NO VERDICT"); or when the line is ONE
    inline-code span whose content declares one ("`VERDICT: ACCEPT`" alone).
    Prose that MENTIONS a verdict -- mid-line, or inside a code span that
    carries other text -- is not a declaration: a check that flags honest
    prose gets disabled, which is worse than the gap (the standing lesson
    from the drift-pin broadening).

    TWO NARROWINGS, each measured on this run's real handbacks (rev-n45's
    note N3: of the run's producer handbacks, several would FAIL this rule and
    some of them for honest prose):

      * a BLOCK-QUOTED line is a quotation -- someone else's text -- and
        declares a verdict only when the quote IS the verdict and nothing
        else.  "> VERDICT: ACCEPT" declares; "> **NO VERDICT**: the review
        could not be completed ..." does not, and two lanes that were
        EDITING docs/ops/review-contract.md quoted its own verdict bullet
        that way.
      * a line that closes a bracket it did not open is a FRAGMENT of an
        earlier line, so a token at its start sits inside a bracketed span
        that began earlier: prose, not a declaration.  An extra OPENER is
        not a fragment -- a parenthetical gloss may span lines.
    """
    text = strip_decoration(raw)
    if is_fragment(text):
        return None
    if raw.lstrip().startswith(">"):
        # A BLOCK QUOTE is someone else's text: it declares a verdict only
        # when the quote IS the verdict and nothing else.
        body = _TRAIL.sub("", text.rstrip())
        match = _ONLY.match(body)
        if match is not None:
            return match.group(1) or "NO VERDICT"
        span = _CODE_SPAN.match(body)
        if span is None:
            return None
        match = _ONLY.match(span.group(1))
        if match is None:
            return None
        return match.group(1) or "NO VERDICT"
    match = _DECL.match(text)
    if match is None:
        # The line may be ONE inline-code span whose CONTENT declares a
        # verdict: "`VERDICT: ACCEPT`" on its own is a declaration, while a
        # line that merely mentions the token inside prose is not.  More than
        # one span on the line means the tokens are quoted, not declared.
        if text.count("`") != 2:
            return None
        span = _CODE_SPAN.match(text)
        if span is None:
            return None
        text = span.group(1)
        match = _DECL.match(text)
        if match is None:
            return None
    rest = _TRAIL.sub("", text[match.end():])
    if _wordlike(rest):
        return None
    return match.group(1) or "NO VERDICT"


def declares(raw):
    """True when the line `raw` DECLARES a verdict (as opposed to mentioning one)."""
    return declaration_token(raw) is not None


def _read_lines(path):
    """The file's lines, without their line terminators."""
    with open(path, "r", errors="replace") as handle:
        text = handle.read()
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    return [line.rstrip("\r") for line in lines]


def declarations(path):
    """The lines of `path` that declare a verdict, as "N: text"."""
    try:
        lines = _read_lines(path)
    except OSError as exc:
        sys.stderr.write("verdict-token: cannot read %s: %s\n" % (path, exc))
        raise SystemExit(2)
    hits = []
    for number, text in enumerate(lines, 1):
        if declares(text):
            hits.append("%d: %s" % (number, text.strip()[:100]))
    return hits


def harvest(directory, pattern):
    """The NAME-SCOPED harvest: one row per review report, by FILE NAME.

    A review report is harvested by its NAME and its TERMINAL line.  The
    producer handbacks in the run's log directory are never read: that is the
    whole point of the name-scoped harvest (#10332 option (b)).
    """
    if not os.path.isdir(directory):
        sys.stderr.write("verdict-harvest: not a directory: %s\n" % directory)
        return 2
    paths = sorted(glob.glob(os.path.join(directory, pattern)))
    if not paths:
        sys.stderr.write("verdict-harvest: no file matching %r in %s -- a harvest "
                         "that measured nothing must never look green\n"
                         % (pattern, directory))
        return 2
    ok = 0
    failures = []
    for path in paths:
        name = os.path.basename(path)
        try:
            lines = _read_lines(path)
        except OSError as exc:
            failures.append((name, "cannot be read: %s" % exc))
            continue
        nonblank = [n for n, text in enumerate(lines, 1) if text.strip()]
        if not nonblank:
            failures.append((name, "the file is empty"))
            continue
        last = nonblank[-1]
        token = declaration_token(lines[last - 1])
        if token is None:
            failures.append((name, "the last non-blank line (%d) does not declare a "
                                    "verdict: %r" % (last, lines[last - 1].strip()[:70])))
            continue
        if token not in REVIEW_TOKENS:
            failures.append((name, "the last non-blank line (%d) declares %r, which is a "
                                    "CHECK verdict, not one of the review contract's five"
                                    % (last, token)))
            continue
        ok += 1
        print("PASS %-44s VERDICT: %s" % (name, token))
    for name, why in failures:
        print("FAIL %-44s %s" % (name, why))
    print("----")
    print("verdict-harvest: %d/%d reviews carry a terminal review verdict"
          % (ok, len(paths)))
    return 1 if failures else 0


def main(argv):
    parser = argparse.ArgumentParser(
        prog="verdict_tokens.py",
        description="the closed verdict-token set, the declaration rule, and the "
                    "name-scoped harvest of review verdicts")
    parser.add_argument("--declarations", metavar="FILE",
                        help="print the lines of FILE that declare a verdict "
                             "(exit 1 if there are any)")
    parser.add_argument("--harvest", metavar="DIR",
                        help="harvest the terminal review verdict of every report in DIR")
    parser.add_argument("--pattern", default="rev-*.md", metavar="GLOB",
                        help="the review reports to harvest (default: rev-*.md)")
    args = parser.parse_args(argv)
    if args.declarations and args.harvest:
        sys.stderr.write("verdict_tokens: --declarations and --harvest are exclusive\n")
        return 2
    if args.declarations:
        hits = declarations(args.declarations)
        if hits:
            sys.stdout.write("\n".join(hits) + "\n")
            return 1
        return 0
    if args.harvest:
        return harvest(args.harvest, args.pattern)
    parser.print_usage(sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
