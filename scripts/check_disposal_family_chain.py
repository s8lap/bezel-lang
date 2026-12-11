#!/usr/bin/env python3
"""check_disposal_family_chain.py — ratchet: the built-in disposal-family chain
table (`kBuiltinDisposalFamilyHeads`, src/common/BuiltinRegistry.cpp) against
the STANDARD LIBRARY DOCUMENT.

THE RESIDUAL THIS CLOSES. #7424's own final paragraph recorded it: "a FUTURE
standard-library interface extending `IDisposable` would silently miss again —
which is why the MECHANICAL DERIVATION is the remedy, not a two-row patch".
The table was still HAND-WRITTEN when the residual was handed to this lane:
ten (head, parent) rows, transcribed by hand from the stdlib document, with
no mechanism that would notice a new stdlib interface extending `IDisposable`.

WHAT THIS CHECKER DOES. It parses `docs/Bezel_Standard_Library.md` and DERIVES
the disposal family from the document itself:

  * every `public interface` declaration in the document is read, with its
    extension clause (its bases), its `where` constraints (which are NOT
    extension clauses and are discarded), and the § it is declared under;
  * the family is the TRANSITIVE CLOSURE of `IDisposable` over the extension
    graph — the interfaces that extend `IDisposable` "directly or transitively"
    (stdlib §2.10);
  * each member's CHAIN PARENT is the base it extends that is ITSELF in the
    family — the nearest ancestor the §28.12 diagnostic walks
    ("`X` extends `parent`, which extends `IDisposable`").

It then compares that derivation against the source, in three independent
places, and FAILS CLOSED on any disagreement:

  1. the CODE TABLE `kBuiltinDisposalFamilyHeads` — the machine-readable
     (head, parent) pairs, plus the `std::array<..., N>` size;
  2. the CODE TABLE's declared SIZE — a family of N members must be declared
     with N, so a table that gained a row without gaining a size (or the
     reverse) is caught;
  3. the SOURCE COMMENT BLOCK above the table — the hand-written list of the
     family with the § each member is declared under. That block is a SECOND
     hand-written transcription of the same fact, and it is the one a reader
     consults, so it is checked against the document too.

This is a BUILD-FREE SOURCE ratchet: it reads the document and the source as
text. It does not compile anything.

EXIT CODES:
  0  the document and the source agree
  1  they disagree (a member is missing, extra, or has a different parent;
     a § attribution is wrong)
  2  the checker could not parse its inputs (FAIL CLOSED — never a green).
     That includes a declaration the parser cannot see: the number of
     `interface` declarations a LOOSE detector counts must equal the number
     the parser read (#7504); a declaration header is joined across its
     continuation lines (Appendix A.3's `Inheritance` is not line-bounded),
     and across a blank line or an own-line `//` comment between the
     interface's name and its base list (#7669). It also includes a document
     whose block-comment DELIMITERS do not BALANCE — an unterminated `/*` or
     a `*/` that closes nothing (#10281). The scanner that strips the
     comments is STRING-AWARE (spec §18.4 / §18.5 / §18.6 / §18.7), so a
     `/*` that is the text of a string literal is not a comment opener and
     opens no comment that swallows the declarations after it (#10290).

Usage: scripts/check_disposal_family_chain.py [--strict] [--self-test]

  --strict    the mode the gate runs (the verdict is the same either way;
              the flag exists so the gate's invocation shape is uniform).
  --self-test prove the checker FIRES: run the comparison against mutated
              copies of the two inputs in which a member is removed, a parent
              is changed, a row is deleted from the comment block, and a §
              attribution is changed — and require every mutation to be
              detected. A checker that cannot detect a mismatch proves
              nothing when it reports a match.
"""

import contextlib
import io
import os
import re
import sys

# #10334: every verdict line names the TREE and the CHECKER that produced it.
# Fail-soft on purpose: three committed gate tests copy a checker into a
# synthetic tree without its neighbours and assert an exact exit code, so a
# hard import would turn those rows red.  The fallback SAYS the identity is
# unknown rather than dropping it silently.
try:
    from ratchet_identity import suffix as _ratchet_suffix
except ImportError:
    def _ratchet_suffix(*_a, **_k):
        return (' [tree=unknown checker=unknown'
                ' (scripts/ratchet_identity.py is missing)]')

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

STDLIB = os.path.join(REPO, "docs", "Bezel_Standard_Library.md")
SRC = os.path.join(REPO, "src", "common", "BuiltinRegistry.cpp")
HPP = os.path.join(REPO, "src", "common", "BuiltinRegistry.hpp")

ROOT = "IDisposable"

# The declaration: `public interface Name<params>: Base, Base`. The generic
# parameter list may contain a variance (`out T`) and commas, so it is
# matched as a balanced-ish `<...>` chunk rather than word by word.
IFACE_RE = re.compile(
    r"^public interface\s+([A-Za-z_][A-Za-z0-9_]*)\s*(<[^<>]*>)?\s*(.*)$"
)

# A `where` continuation line of a declaration (stdlib §2.19 spells two of
# them on the lines below the declaration).
WHERE_CONT_RE = re.compile(r"^\s+where\b")

# A `where` clause at the START of a continuation line: the header's
# CONSTRAINT region, which Appendix A.3 places AFTER the extension clause.
WHERE_CLAUSE_RE = re.compile(r"where\b")

# The BINDING colon of a constraint clause: Appendix A.3's
# `GenericConstraints ::= "where" Identifier ":" Constraint ("," Constraint)* ","?"`.
# A Type is a qualified name with optional generic arguments
# (`Type ::= TypeNoNullable "?"?`), so a Type never carries a colon: every
# OTHER colon in the constraint region is an extension clause that FOLLOWS
# the constraint.
CONSTRAINT_BIND_RE = re.compile(r"\bwhere\s+[A-Za-z_][A-Za-z0-9_]*\s*:")

# A numbered stdlib section heading — `### 4.2 Owning collection interfaces`.
SECTION_RE = re.compile(r"^#{3,4}\s+(\d+\.\d+)\b")

# The code table and its declared size.
TABLE_RE = re.compile(
    r"std::array<BuiltinDisposalFamilyHead,\s*(\d+)>\s*"
    r"kBuiltinDisposalFamilyHeads\s*=\s*\{\{(.*?)\}\}\s*;",
    re.S,
)
ROW_RE = re.compile(r"\{\s*\"([^\"]*)\"\s*,\s*\"([^\"]*)\"\s*\}")

# The comment block's table header — the rows BELOW it are the family list.
CMT_HEADER_RE = re.compile(r"^\s*//\s+interface\s+extends\s+stdlib\s*$")

# A comment line carrying a trailing § attribution.
CMT_ROW_RE = re.compile(r"^\s*//(?P<body>.*?)\s+§(?P<sec>\d+(?:\.\d+)*)\s*$")

# The header's family rows (#7496): `//   Name<..>   (root)   §2.10` or
# `//   Name<..>   extends Parent<..>   §4.2`, three spaces of indent.
HPP_ROW_RE = re.compile(
    r"^//   (?P<name>[A-Za-z_][A-Za-z0-9_]*(?:<[^<>]*>)?)\s+"
    r"(?:\(root\)|extends\s+(?P<parent>[A-Za-z_][A-Za-z0-9_]*(?:<[^<>]*>)?))"
    r"\s+§(?P<sec>\d+(?:\.\d+)*)\s*$"
)
HPP_ANCHOR = "The family, and where each member is declared"

IDENT_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")


def die(msg, code=2):
    sys.stderr.write("check_disposal_family_chain: %s\n" % msg)
    sys.exit(code)


def read(path):
    try:
        with open(path, encoding="utf-8") as fh:
            return fh.read()
    except OSError as exc:
        die("cannot read %s: %s" % (path, exc))


def split_top_level(text, sep=","):
    """Split `text` on `sep`, ignoring separators nested inside `<...>`."""
    out, depth, cur = [], 0, []
    for ch in text:
        if ch == "<":
            depth += 1
        elif ch == ">":
            depth = max(0, depth - 1)
        if ch == sep and depth == 0:
            out.append("".join(cur))
            cur = []
        else:
            cur.append(ch)
    out.append("".join(cur))
    return out


# A LOOSE declaration detector, independent of IFACE_RE: any line that opens
# with optional modifiers and `interface Name`. It exists only to CROSS-CHECK
# the parser's count (#7504) — a declaration the strict parser did not see is a
# FAIL-CLOSED error, never a silent skip.
LOOSE_IFACE_RE = re.compile(
    r"^\s*(?:(?:public|private|internal|sealed|abstract)\s+)*interface"
    r"(?:\s+[A-Za-z_][A-Za-z0-9_]*\s*(?:<|:|where\b|$)|\s*$)"
)


def _unbalanced(text):
    return text.count("<") > text.count(">")


def header_continues(header, nxt):
    """Does the declaration header `header` continue on the line `nxt`?

    Spec Appendix A.3: `Inheritance ::= ":" InheritItem ("," InheritItem)*
    ","?` is NOT line-bounded, so the extension clause may start on a
    continuation line (`:` first on the line), the base list may be split
    after a `,`, and a generic parameter list may span lines (#7504).

    The base list may also be split BEFORE a `,` — a continuation line that
    STARTS with a `,` continues the list (#10279). The `":" in h` guard keeps
    the "no extension clause yet" shape (a comma with no `:`) out of the
    join, so it stays a no-base-list declaration.

    A `where` clause is part of the header too (#10284): the header's
    CONSTRAINT region follows the extension clause, so the join must REACH
    it — and reach what comes after it — or the extension clause that
    follows a constraint is never seen and is dropped silently. The join
    stops at a `where` line no more.
    """
    h = header.rstrip()
    s = nxt.strip()
    if not s:
        return False
    if _unbalanced(h):
        return True
    if h.endswith(",") or h.endswith(":"):
        return True
    if s.startswith(":"):
        return True
    if s.startswith(",") and ":" in h:
        return True
    if WHERE_CLAUSE_RE.match(s):
        return True
    return False


def _extension_clause_in_constraints(text):
    """The extension clause that FOLLOWS a constraint, or None.

    Appendix A.3 puts `Inheritance?` BEFORE `GenericConstraints*`:

        InterfaceDecl ::= Visibility? "interface" Identifier GenericParams?
                          Inheritance? GenericConstraints*
                          InterfaceMember* "end" Identifier? ";"

    so the constraint region holds the BINDING colon of each `where` clause
    and nothing else — a Type is a qualified name with optional generic
    arguments, so it never carries a colon. Any other colon is an extension
    clause that follows the constraint: a shape the grammar does not admit
    and the compiler REJECTS (MEASURED: `expected 'method', 'property',
    'event', or 'static method'/'static operator' in interface body`).

    Returns the offending text, or None when the constraint region is a legal
    one.
    """
    pos = 0
    while True:
        m = CONSTRAINT_BIND_RE.search(text, pos)
        if not m:
            tail = text[pos:]
            return tail if ":" in tail else None
        head = text[pos:m.start()]
        if ":" in head:
            return head
        pos = m.end()


def _char_literal_end(ln, i):
    """The index just past the CHAR LITERAL that opens at `ln[i]`, or None.

    Appendix A.3: `CharLiteral ::= "'" CharContent "'"`, and `CharContent`
    is ONE Unicode scalar or ONE escape sequence — so a char literal can
    never hold a two-character comment delimiter, and skipping it as a unit
    is enough. It matters for one shape: a char literal that holds a double
    quote (`'"'`) would otherwise be read as the start of a string.
    """
    n = len(ln)
    if i + 2 < n and ln[i + 1] == "\\":
        # one escape sequence: a backslash and the character it escapes
        return i + 4 if i + 3 < n and ln[i + 3] == "'" else None
    return i + 3 if i + 2 < n and ln[i + 2] == "'" else None


def _hole_end(ln, i):
    """The index just past the `}` that closes the interpolation hole that
    opens at `ln[i]`, or None when the hole is not closed on this line.

    A hole's own braces and its nested strings do not end the literal
    (spec §18.5), so both are skipped as units.
    """
    n = len(ln)
    depth = 0
    j = i
    while j < n:
        c = ln[j]
        if c == '"':
            k = _string_end(ln, j)
            if k is None:
                return None
            j = k
            continue
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return j + 1
        j += 1
    return None


def _string_end(ln, i):
    """The index just past the STRING LITERAL that opens at `ln[i]`, or None
    when there is no literal there or it is not closed on this line.

    Appendix A.3 gives FOUR string forms and every one of them can hold a
    comment delimiter, so all four are recognised:

      * `"…"`   — a plain string (spec §18.4): a `\\` escapes the next
        character.
      * `@"…"`  — a verbatim string (spec §18.6): there is no `\\` escape and
        `""` denotes a single `"`.
      * `$"…"`  — an interpolated string (spec §18.5): a `\\` escapes the next
        character and a `{…}` hole is skipped as a unit.
      * `$@"…"` — a verbatim interpolated string (spec §18.7).

    A literal must be CLOSED ON ITS LINE. The document the checker reads is
    MARKDOWN, so a `"` in prose is a quotation mark and not a string: a quote
    with no closing quote on its own line is ordinary text, and the scan
    continues after it. That keeps a prose quote from swallowing the rest of
    the document — the failure #10281's remedy warns about — and a
    documentation code sample's literal is closed on its line anyway.
    """
    n = len(ln)
    if ln.startswith('@"', i):
        verbatim, start, interp = True, i + 2, False
    elif ln.startswith('$@"', i):
        verbatim, start, interp = True, i + 3, True
    elif ln.startswith('$"', i):
        verbatim, start, interp = False, i + 2, True
    elif ln[i:i + 1] == '"':
        verbatim, start, interp = False, i + 1, False
    else:
        return None
    j = start
    while j < n:
        c = ln[j]
        if verbatim:
            if c == '"':
                if j + 1 < n and ln[j + 1] == '"':
                    j += 2          # `""` is one literal quote
                    continue
                return j + 1
            if interp and c == "{":
                k = _hole_end(ln, j)
                if k is None:
                    return None
                j = k
                continue
            j += 1
            continue
        if c == "\\":
            j += 2                  # the escaped character
            continue
        if c == '"':
            return j + 1
        if interp and c == "{":
            k = _hole_end(ln, j)
            if k is None:
                return None
            j = k
            continue
        j += 1
    return None


def _strip_comments(text):
    """Every line of `text` with its COMMENTS removed, and the block-comment
    DELIMITER LEDGER.

    Spec §1.5 lists THREE comment forms: `// ...` runs to the end of the
    line, `/* ... */` does not nest and MAY SPAN LINES, and `/// ...` is a
    documentation comment (a `//` comment). A `/* ... */` comment may start on
    one line and close on another, so the block-comment state is threaded
    through the whole document: a line inside one carries no code at all.

    The scanner is STRING-AWARE: a comment delimiter inside a string literal
    is TEXT, not a delimiter (spec §18.4 / §18.5 / §18.6 / §18.7), so a `/*`
    that is the text of a literal never opens a comment. The compiler's lexer
    is string-aware too, so the two agree on where a comment starts (#10290).
    Before that, a `/*` inside a literal opened a block comment that swallowed
    the declarations after it, and the loose-detector cross-check could not
    see it either (it counts on the SAME stripped text) — so a checker that
    swallowed a declaration reported CLEAN: the fail-open measured on the
    #10271 tip and left as #10290's residual by #10281's balance count.

    The LEDGER records every block-comment delimiter the scanner saw — an
    "open", a "close", a "stray" (a `*/` that closed nothing) and an
    "unterminated" (an opener whose comment is still open at the end of the
    document) — so the caller can check that they BALANCE. A REAL unbalanced
    comment is still refused (#10281): the count is what catches a `/*` with
    no `*/` after it, and a `*/` that closes nothing.

    Returns (codes, ledger): `codes` is one comment-free line per input
    line, and `ledger` is a list of (kind, line_no) in the order the events
    happened.
    """
    codes = []
    ledger = []
    inside = False
    open_line = None
    for line_no, ln in enumerate(text.splitlines(), 1):
        out = []
        i = 0
        n = len(ln)
        while i < n:
            if inside:
                if ln.startswith("*/", i):
                    inside = False
                    ledger.append(("close", line_no))
                    open_line = None
                    i += 2
                else:
                    i += 1
                continue
            # A LITERAL is scanned before the comment forms: a `/*` or `//`
            # inside a string literal is TEXT (spec §18.4), so it opens no
            # comment and is recorded in no ledger row (#10290).
            lit = None
            if ln[i] in '"@$':
                lit = _string_end(ln, i)
            elif ln[i] == "'":
                lit = _char_literal_end(ln, i)
            if lit is not None:
                out.append(ln[i:lit])
                i = lit
                continue
            if ln.startswith("//", i):
                break
            if ln.startswith("/*", i):
                inside = True
                open_line = line_no
                ledger.append(("open", line_no))
                i += 2
                continue
            if ln.startswith("*/", i):
                # §1.5's `/* ... */` does not nest, so a `*/` that closes no
                # open comment is not part of any legal comment form. The two
                # characters are still emitted as text, exactly as before.
                ledger.append(("stray", line_no))
                out.append(ln[i])
                i += 1
                continue
            out.append(ln[i])
            i += 1
        codes.append("".join(out))
    if inside:
        ledger.append(("unterminated", open_line))
    return codes, ledger


def _require_balanced_comments(ledger, what):
    """The block-comment DELIMITERS must BALANCE — else FAIL CLOSED.

    WHAT "BALANCED" MEANS, for the three comment forms §1.5 allows:

      * `// ...` — a LINE comment. It runs to the end of the line, so it
        opens no block comment and closes none: it always balances on its
        own and contributes nothing to the count.
      * `/* ... */` on ONE line — a block comment. It does not nest. It
        contributes one opener and one closer, on that line.
      * `/* ... */` SPANNING LINES — a block comment. It contributes one
        opener on the line it opens on and one closer on the line it closes
        on. The lines it spans carry no code.

    So a document's block comments balance iff every closer has an opener
    before it AND every opener has a closer after it: the running count of
    openers minus closers never falls below zero, and it is zero at the end
    of the document. Anything else is UNBALANCED, and there are exactly two
    ways to be unbalanced:

      * "stray"       — a `*/` that closes no open comment. §1.5's block
        comment does not nest, so such a `*/` cannot be part of any legal
        comment form.
      * "unterminated" — a `/*` whose comment is still open at the end of
        the document.

    WHY THE CHECKER FAILS CLOSED HERE. A `/*` that opens a comment and a `*/`
    that closes one must PAIR: a real block comment that is never closed
    swallows the rest of the document, taking every declaration after it with
    it, and the loose-detector cross-check cannot see it either — it counts
    on the SAME stripped text — so a checker that swallowed a declaration
    then reported CLEAN: a fail-open, measured on the #10271 tip (#10281).
    An unbalanced document is therefore REFUSED, never reported clean.

    Since #10290 the scanner is string-AWARE, so a `/*` that is the text of a
    string literal is not a comment opener at all: the count no longer has to
    catch that shape, and a document whose only "unbalanced" delimiter is
    inside a literal is READ (with its declarations read), not refused. The
    count still catches a REAL unbalanced comment — a `/*` with no `*/` after
    it, and a `*/` that closes nothing.

    The compiler holds the same line: an unterminated block comment is an
    error (src/lexer/Lexer.cpp: "unterminated block comment"), and a `*/`
    that closes nothing is a parse error.
    """
    for kind, line_no in ledger:
        if kind == "stray":
            die("the `*/` on line %d closes no block comment — spec §1.5's "
                "`/* ... */` does not nest, so the comment delimiters do not "
                "balance in %s — FAIL CLOSED" % (line_no, what))
        if kind == "unterminated":
            die("the block comment opened on line %d is never closed (`/*` "
                "with no `*/` after it) — the comment delimiters do not "
                "balance in %s — FAIL CLOSED. A real block comment that is "
                "never closed swallows the declarations after it, so the "
                "document is refused rather than read with them silently "
                "dropped" % (line_no, what))


def _is_skippable(code):
    """Is `code` WHITESPACE between a declaration's name and its base list?

    `code` is a line with its COMMENTS already removed (`_strip_comments`): a
    blank line and an own-line comment are whitespace — Appendix A.3's
    `Inheritance` is not line-bounded, so a header may continue after either
    of them (#7669). Spec §1.5's third form is a `/* ... */` comment, and it
    may span lines, so a line inside one carries no code and is whitespace
    too (#10271). A line that carries text is not skippable — it is either
    the continuation itself or the end of the declaration.
    """
    return not code.strip()


def parse_declarations(text, what="the stdlib document"):
    """Every `public interface` declaration in the document.

    Returns a list of dicts: name (bare), spelling (as declared), bases
    (bare names of the EXTENSION CLAUSE), section (the § it is declared
    under), line (1-based). A declaration HEADER is joined across its
    continuation lines before it is parsed (#7504) — and across a blank line
    or an own-line comment between the name and the base list (#7669) —
    and the number of declarations found is cross-checked against a looser
    detector so a shape the parser cannot see FAILS CLOSED instead of being
    skipped.

    Every line is scanned with its COMMENTS removed (spec §1.5): the
    compiler does not see a declaration that sits inside a comment, so
    neither does this parser — and a trailing comment on the base-list line
    does not hide the rest of the base list (#10271). The scanner is
    STRING-AWARE (spec §18.4 / §18.5 / §18.6 / §18.7), so a `/*` that is
    the text of a string literal opens no comment at all (#10290).

    The document's block-comment DELIMITERS must BALANCE, or the document is
    REFUSED (rc=2, FAIL CLOSED): a real block comment that is never closed
    swallows the declarations after it, and the loose-detector cross-check
    cannot see it (it counts on the SAME stripped text), so a checker that
    swallowed a declaration would report CLEAN (#10281).
    """
    lines = text.splitlines()
    # Each line with its comments removed. A `/* ... */` comment may span
    # lines (§1.5), so the block-comment state is threaded through the whole
    # document: a line inside one carries no code at all. The delimiter
    # ledger says whether the comments balance (#10281).
    codes, ledger = _strip_comments(text)
    _require_balanced_comments(ledger, what)
    decls = []
    section = None
    i = 0
    while i < len(lines):
        line = codes[i]
        m = SECTION_RE.match(line)
        if m:
            section = m.group(1)
        dm = IFACE_RE.match(line)
        if not dm:
            i += 1
            continue
        j = i + 1
        # Rebuild the header across its continuation lines. The first line is
        # re-matched after joining so a generic list split over lines works.
        # A blank line or an own-line comment does NOT end the header:
        # the extension clause may start after it (#7669, #10271).
        joined = line
        while j < len(lines):
            nxt = codes[j]
            if _is_skippable(nxt):
                # Look past the blank line / own-line comment and continue
                # only if the first MEANINGFUL line below them continues the
                # header; otherwise the declaration ends here.
                k = j
                while k < len(lines) and _is_skippable(codes[k]):
                    k += 1
                if k < len(lines) and header_continues(joined, codes[k]):
                    joined = joined.rstrip() + " " + codes[k].strip()
                    j = k + 1
                    continue
                break
            if not header_continues(joined, nxt):
                break
            joined = joined.rstrip() + " " + nxt.strip()
            j += 1
        dm = IFACE_RE.match(joined)
        name = dm.group(1)
        params = dm.group(2) or ""
        rest = dm.group(3)
        spelling = name + params
        # A `where` clause may continue on the following lines; it is a
        # CONSTRAINT, not an extension clause, so it is dropped — but it must
        # be consumed so that a `where T: X` line is never mistaken for one.
        while j < len(lines) and WHERE_CONT_RE.match(codes[j]):
            j += 1
        header = rest
        wm = re.search(r"\bwhere\b", header)
        if wm:
            # The header's CONSTRAINT region follows the extension clause
            # (Appendix A.3: `Inheritance?` precedes `GenericConstraints*`),
            # so the extension clause is what comes BEFORE the `where` and
            # the constraint region is what comes after it. The region is a
            # CONSTRAINT, not an extension clause, and the compiler reads it
            # as one: `Parser::parseInheritance` runs BEFORE
            # `Parser::parseGenericConstraints` (src/parser/Parser_Decls.cpp
            # :499 / :503), so a comma-leading list after a `where` clause is
            # the next ConstraintItem, never an InheritItem (MEASURED: a
            # `where T: IDisposable` constraint on an interface that extends
            # `IDisposable` after the constraint is NOT satisfied, while the
            # same spelling without the constraint IS).
            #
            # What the constraint region must NOT carry is an EXTENSION
            # CLAUSE: the grammar puts `Inheritance?` first, and the
            # compiler REJECTS such a declaration. Dropping it silently
            # would read the declaration with NO base list — it would drop
            # out of the disposal family and the checker would say CLEAN —
            # so the document is REFUSED (#10284).
            constraints = header[wm.start():]
            header = header[:wm.start()]
            stray = _extension_clause_in_constraints(constraints)
            if stray is not None:
                die("the extension clause %r follows a `where` clause in the "
                    "declaration of `%s` (stdlib line %d) — Appendix A.3 "
                    "places `Inheritance?` BEFORE `GenericConstraints*`, so a "
                    "base list cannot follow a constraint, and the compiler "
                    "REJECTS such a declaration — FAIL CLOSED"
                    % (stray.strip(), name, i + 1))
        header = header.strip()
        bases = []
        if header.startswith(":"):
            for piece in split_top_level(header[1:]):
                piece = piece.strip()
                if not piece:
                    continue
                bm = re.match(r"^([A-Za-z_][A-Za-z0-9_]*)\s*(<[^<>]*>)?$", piece)
                if not bm:
                    die("unparsed base %r in the extension clause of `%s` "
                        "(stdlib line %d) — FAIL CLOSED" % (piece, name, i + 1))
                bases.append(bm.group(1))
        elif header:
            die("unparsed extension clause of `%s` (stdlib line %d): %r — "
                "FAIL CLOSED" % (name, i + 1, header))
        decls.append({
            "name": name,
            "spelling": spelling,
            "bases": bases,
            "section": section,
            "line": i + 1,
        })
        i = j
    loose = sum(1 for ln in codes if LOOSE_IFACE_RE.match(ln))
    if loose != len(decls):
        die("the loose interface detector sees %d declarations but the "
            "parser read %d — a declaration shape the parser cannot see "
            "(stdlib document) — FAIL CLOSED" % (loose, len(decls)))
    return decls


def derive_family(decls):
    """The disposal family, derived from the document.

    Returns (family, sections, spellings) where `family` maps a bare member
    name to its CHAIN PARENT (the base it extends that is itself in the
    family; "" for the root `IDisposable`).
    """
    by_name = {}
    for d in decls:
        if d["name"] in by_name:
            die("`%s` is declared more than once in the stdlib document — "
                "FAIL CLOSED" % d["name"])
        by_name[d["name"]] = d
    if ROOT not in by_name:
        die("the stdlib document declares no `%s` — FAIL CLOSED" % ROOT)

    family = {ROOT: ""}
    changed = True
    while changed:
        changed = False
        for d in decls:
            if d["name"] in family:
                continue
            for b in d["bases"]:
                if b in family:
                    family[d["name"]] = b
                    changed = True
                    break
    # The chain parent of each member is the base it extends that is ITSELF a
    # family member — the nearest ancestor the §28.12 diagnostic walks.
    parents = {}
    for d in decls:
        if d["name"] not in family:
            continue
        if d["name"] == ROOT:
            parents[d["name"]] = ""
            continue
        ins = [b for b in d["bases"] if b in family]
        if not ins:
            die("`%s` is in the disposal family but extends no family member — "
                "FAIL CLOSED" % d["name"])
        if len(ins) > 1:
            die("`%s` extends %d family members (%s) — the chain table can "
                "hold only one parent, so this needs a DECISION — FAIL CLOSED"
                % (d["name"], len(ins), ", ".join(ins)))
        parents[d["name"]] = ins[0]
    # The chain must terminate at the root.
    for name in parents:
        seen, cur = set(), name
        while cur:
            if cur in seen:
                die("the disposal chain through `%s` is cyclic — FAIL CLOSED"
                    % name)
            seen.add(cur)
            cur = parents.get(cur, "")
    sections = {d["name"]: d["section"] for d in decls}
    spellings = {d["name"]: d["spelling"] for d in decls}
    return parents, sections, spellings


def parse_code_table(text):
    """The code table's (head, parent) pairs and its declared size."""
    m = TABLE_RE.search(text)
    if not m:
        die("no `kBuiltinDisposalFamilyHeads` table found in "
            "src/common/BuiltinRegistry.cpp — FAIL CLOSED")
    size = int(m.group(1))
    rows = ROW_RE.findall(m.group(2))
    if not rows:
        die("`kBuiltinDisposalFamilyHeads` has no rows — FAIL CLOSED")
    table = {}
    for head, parent in rows:
        if head in table:
            die("`%s` appears twice in `kBuiltinDisposalFamilyHeads` — "
                "FAIL CLOSED" % head)
        table[head] = parent
    return table, size


def comment_block(text):
    """The contiguous comment block directly above the code table."""
    lines = text.splitlines()
    idx = None
    for i, line in enumerate(lines):
        if "kBuiltinDisposalFamilyHeads" in line and "=" in line:
            idx = i
            break
    if idx is None:
        die("no `kBuiltinDisposalFamilyHeads` declaration found in "
            "src/common/BuiltinRegistry.cpp — FAIL CLOSED")
    start = idx
    while start > 0 and re.match(r"^\s*//", lines[start - 1]):
        start -= 1
    return lines[start:idx]


def comment_rows(text):
    """The comment block's family rows: (body, section) for each §-row."""
    block = comment_block(text)
    header = None
    for i, line in enumerate(block):
        if CMT_HEADER_RE.match(line):
            header = i
            break
    if header is None:
        die("no family table header found in the comment block above "
            "`kBuiltinDisposalFamilyHeads` — FAIL CLOSED")
    rows = []
    for line in block[header + 1:]:
        m = CMT_ROW_RE.match(line)
        if not m:
            continue
        rows.append((m.group("body"), m.group("sec")))
    if not rows:
        die("the comment block above `kBuiltinDisposalFamilyHeads` lists no "
            "family rows — FAIL CLOSED")
    return rows


def mention_index(body, spelling):
    """The index of the first WHOLE-name mention of `spelling` in `body`.

    -1 when there is none. "Whole name" means the characters on either side
    are not identifier characters, so `IDisposable` does not match inside
    `IAsyncDisposable`.
    """
    start = 0
    while True:
        k = body.find(spelling, start)
        if k < 0:
            return -1
        before = body[k - 1] if k > 0 else " "
        after = body[k + len(spelling):k + len(spelling) + 1] or " "
        if not (before.isalnum() or before == "_") and \
           not (after.isalnum() or after == "_"):
            return k
        start = k + 1


def row_owner(body, spellings):
    """The member a comment row is ABOUT: its FIRST named member.

    A row's own name is its first column; the second column names the
    member's PARENT, which is a family member too and would otherwise be
    attributed to the row. The leftmost mention wins.
    """
    best, best_at = None, None
    for name, spelling in spellings.items():
        k = mention_index(body, spelling)
        if k < 0:
            continue
        if best_at is None or k < best_at:
            best, best_at = name, k
    return best


def header_rows(text):
    """The header comment's family rows: (name, parent-or-None, section).

    The block in src/common/BuiltinRegistry.hpp is a SECOND hand-written
    transcription of the family, in a different style from the .cpp block
    (#7496). It starts at the anchor sentence and is the run of `//` lines
    that follows; rows are the ones HPP_ROW_RE reads.
    """
    lines = text.splitlines()
    start = None
    for i, line in enumerate(lines):
        if HPP_ANCHOR in line:
            start = i
            break
    if start is None:
        die("no `%s` anchor in src/common/BuiltinRegistry.hpp — FAIL CLOSED"
            % HPP_ANCHOR)
    rows = []
    for line in lines[start + 1:]:
        if not line.startswith("//"):
            break
        m = HPP_ROW_RE.match(line)
        if m:
            rows.append((m.group("name"), m.group("parent"), m.group("sec")))
    if not rows:
        die("the family block in src/common/BuiltinRegistry.hpp lists no "
            "rows — FAIL CLOSED")
    return rows


def compare_header(spellings, parents, sections, hpp_text):
    """Compare the .hpp family block against the derived family."""
    problems = []
    seen = {}
    for name, parent, sec in header_rows(hpp_text):
        bare = IDENT_RE.match(name).group(0)
        if bare in seen:
            problems.append("the BuiltinRegistry.hpp family block lists `%s` "
                            "twice" % bare)
        seen[bare] = (name, parent, sec)
    for bare in sorted(parents):
        if bare not in seen:
            problems.append(
                "`%s` is in the disposal family but is MISSING from the "
                "family block in src/common/BuiltinRegistry.hpp"
                % spellings[bare])
            continue
        name, parent, sec = seen[bare]
        if name != spellings[bare]:
            problems.append(
                "the BuiltinRegistry.hpp family block spells `%s` as `%s`"
                % (spellings[bare], name))
        want_parent = parents[bare]
        got_parent = IDENT_RE.match(parent).group(0) if parent else ""
        if got_parent != want_parent:
            problems.append(
                "the BuiltinRegistry.hpp family block gives `%s` the parent "
                "`%s` but the stdlib document says `%s`"
                % (spellings[bare], got_parent or "(root)",
                   want_parent or "(root)"))
        if sec != sections[bare]:
            problems.append(
                "the BuiltinRegistry.hpp family block attributes `%s` to §%s "
                "but the stdlib document declares it in §%s"
                % (spellings[bare], sec, sections[bare]))
    for bare in sorted(set(seen) - set(parents)):
        problems.append(
            "the BuiltinRegistry.hpp family block lists `%s`, which does not "
            "extend `IDisposable` in the stdlib document" % bare)
    return problems


def compare(doc_text, src_text, hpp_text=None):
    """The whole comparison. Returns a list of problem strings (empty = clean)."""
    problems = []
    decls = parse_declarations(doc_text)
    if len(decls) < 20:
        die("only %d `public interface` declarations parsed from the stdlib "
            "document — the parser has probably broken — FAIL CLOSED"
            % len(decls))
    parents, sections, spellings = derive_family(decls)
    table, size = parse_code_table(src_text)

    # 1 + 2: the code table must BE the derived family.
    derived = set(parents)
    listed = set(table)
    for missing in sorted(derived - listed):
        problems.append(
            "`%s` extends `IDisposable` in the stdlib document "
            "(stdlib §%s) but is NOT in `kBuiltinDisposalFamilyHeads` — a "
            "record/enum/choice listing it would be ADMITTED although §28.12 "
            "forbids it" % (spellings[missing], sections[missing]))
    for extra in sorted(listed - derived):
        problems.append(
            "`%s` is in `kBuiltinDisposalFamilyHeads` but the stdlib document "
            "does not extend `IDisposable` — the table over-claims" % extra)
    for name in sorted(derived & listed):
        if table[name] != parents[name]:
            problems.append(
                "`%s`'s chain parent is `%s` in the stdlib document but "
                "`%s` in `kBuiltinDisposalFamilyHeads`"
                % (name, parents[name] or "(root)", table[name] or "(root)"))
    if size != len(table):
        problems.append(
            "`kBuiltinDisposalFamilyHeads` declares %d entries but carries %d "
            "rows" % (size, len(table)))
    if size != len(derived):
        problems.append(
            "`kBuiltinDisposalFamilyHeads` declares %d entries but the stdlib "
            "document's disposal family has %d members"
            % (size, len(derived)))

    # 3: the comment block is a second hand-written transcription.
    rows = comment_rows(src_text)
    observed = {}
    for body, sec in rows:
        owner = row_owner(body, {n: spellings[n] for n in derived})
        if owner is None:
            continue
        observed.setdefault(owner, set()).add(sec)
    for name in sorted(derived):
        if name not in observed:
            problems.append(
                "`%s` is in the disposal family but is MISSING from the "
                "comment block above `kBuiltinDisposalFamilyHeads`"
                % spellings[name])
            continue
        if observed[name] != {sections[name]}:
            problems.append(
                "the comment block attributes `%s` to §%s but the stdlib "
                "document declares it in §%s"
                % (spellings[name], "/".join(sorted(observed[name])),
                   sections[name]))
    # 4: the header's block is a third hand-written transcription (#7496).
    if hpp_text is not None:
        problems.extend(compare_header(spellings, parents, sections,
                                       hpp_text))
    return problems


def self_test():
    """Prove the checker FIRES on mutated inputs."""
    doc = read(STDLIB)
    src = read(SRC)
    hpp = read(HPP)
    problems = compare(doc, src, hpp)
    if problems:
        die("SELF-TEST FAILED: the real document and the real source already "
            "disagree:\n  " + "\n  ".join(problems))
    decls = parse_declarations(doc)
    parents, sections, spellings = derive_family(decls)
    victim = sorted(n for n in parents if n != ROOT)[0]

    # (a) a member removed from the code table.
    m = TABLE_RE.search(src)
    victim_row = '{"%s", "%s"}' % (victim, parents[victim])
    body = m.group(2).replace(victim_row, "")
    dropped = src[:m.start(2)] + body + src[m.end(2):]
    if dropped == src:
        die("SELF-TEST FAILED: could not delete the code-table row for "
            "`%s`" % victim)
    if not compare(doc, dropped):
        die("SELF-TEST FAILED: a code table missing `%s` was NOT detected"
            % victim)
    # (b) a parent changed.
    wrong = src.replace('{"%s", "%s"}' % (victim, parents[victim]),
                        '{"%s", "%s"}' % (victim, "IDisposable"
                                          if parents[victim] != "IDisposable"
                                          else "IAsyncDisposable"), 1)
    if wrong == src:
        wrong = src.replace('{"%s", "%s"}' % (victim, parents[victim]),
                            '{"%s", ""}' % victim, 1)
    if not compare(doc, wrong):
        die("SELF-TEST FAILED: a changed chain parent for `%s` was NOT "
            "detected" % victim)
    # (c) a row deleted from the comment block.
    sp = spellings[victim]
    nodoc = re.sub(r"^\s*//.*%s.*§[\d.]+\s*$\n" % re.escape(sp), "", src,
                   count=1, flags=re.M)
    if nodoc == src:
        die("SELF-TEST FAILED: could not delete the comment-block row for "
            "`%s`" % sp)
    if not compare(doc, nodoc):
        die("SELF-TEST FAILED: a comment block missing `%s` was NOT detected"
            % sp)
    # (d) a § attribution changed (the member's OWN row only).
    sec = sections[victim]
    other = "4.2" if sec != "4.2" else "4.13"
    moved_lines = []
    hit = 0
    for line in src.splitlines(True):
        stripped = line.lstrip()
        if (hit == 0 and stripped.startswith("//")
                and mention_index(stripped, sp) >= 0
                and stripped.rstrip().endswith("§" + sec)):
            line = line.rstrip("\n").rstrip()[:-len("§" + sec)] + "§" + other + "\n"
            hit = 1
        moved_lines.append(line)
    moved = "".join(moved_lines)
    if hit != 1:
        die("SELF-TEST FAILED: could not change the § attribution of `%s`"
            % sp)
    if not compare(doc, moved):
        die("SELF-TEST FAILED: a wrong § attribution for `%s` was NOT "
            "detected" % sp)
    # (e) PARSER FIXTURES (#7504): legal Bezel spellings of a declaration
    # header that a line-bounded parser MISSES. Each fixture is appended to
    # the real document as a NEW interface extending `IDisposable`; the
    # comparison must report it as absent from the code table. A parser that
    # skips the shape reports agreement — the exact fail-open #7504 measured.
    fixtures = {
        "G1 extension clause on a continuation line":
            "public interface IFakeProbe\n  : IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n",
        "G4 base list split after a comma":
            "public interface IFakeProbe: IReadOnlyCollection<int>,\n"
            "    IDisposable\n  method Dispose();\nend IFakeProbe;\n",
        "G5 trailing comma then a continuation":
            "public interface IFakeProbe: IDisposable,\n    IEquatable<int>\n"
            "  method Dispose();\nend IFakeProbe;\n",
        # #10279: the base list split BEFORE a comma — the continuation line
        # STARTS with a `,`. The compiler admits the spelling (bezelc rc=0)
        # and reads BOTH bases; a checker that stops at the comma reads the
        # first base only, so the interface drops out of the disposal family
        # and the checker says CLEAN — the fail-open of #7504 / #7669.
        "G8 base list split BEFORE a comma":
            "public interface IFakeProbe: IEquatable<int>\n  , IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n",
        # #10279: the same, with an own-line comment between the header and
        # the comma-leading continuation.
        "G9 base list split BEFORE a comma, after an own-line comment":
            "public interface IFakeProbe: IEquatable<int>\n"
            "  // the disposable base is below\n  , IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n",
        "G6 generic parameter list split over two lines":
            "public interface IFakeProbe<out T,\n    U>: IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n",
        "G7 single line (control)":
            "public interface IFakeProbe: IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n",
        "H2 blank line between the name and the base list":
            "public interface IFakeProbe\n\n  : IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n",
        "H3 own-line comment between the name and the base list":
            "public interface IFakeProbe\n  // the extension clause is below\n"
            "  : IDisposable\n  method Dispose();\nend IFakeProbe;\n",
        # §1.5's third comment form: a `/* ... */` comment, which may also
        # span lines. #10271: the checker read the declaration WITHOUT its
        # base list (the fail-open) or refused the document outright.
        "H8 own-line block comment between the name and the base list":
            "public interface IFakeProbe\n  /* a block comment */\n"
            "  : IDisposable\n  method Dispose();\nend IFakeProbe;\n",
        "H9 a trailing line comment on the base-list line":
            "public interface IFakeProbe: IDisposable // a trailing comment\n"
            "  method Dispose();\nend IFakeProbe;\n",
        "H10 a trailing block comment on the base-list line":
            "public interface IFakeProbe: IDisposable /* a trailing comment */\n"
            "  method Dispose();\nend IFakeProbe;\n",
        "H11 a multi-line block comment between the name and the base list":
            "public interface IFakeProbe\n  /* a block comment\n"
            "     spanning lines */\n  : IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n",
    }
    base_n = len(decls)
    for label, snippet in fixtures.items():
        mutated = doc.rstrip("\n") + "\n\n" + snippet
        try:
            got = parse_declarations(mutated)
        except SystemExit:
            die("SELF-TEST FAILED: fixture %s made the parser die instead of "
                "parsing it" % label)
        if len(got) != base_n + 1:
            die("SELF-TEST FAILED: fixture %s parsed %d declarations, "
                "expected %d" % (label, len(got), base_n + 1))
        try:
            found = compare(mutated, src)
        except SystemExit:
            die("SELF-TEST FAILED: fixture %s made the comparison die" % label)
        if not any("IFakeProbe" in p for p in found):
            die("SELF-TEST FAILED: fixture %s (a new interface extending "
                "`IDisposable`) was NOT detected" % label)
    # (f) a header shape the parser cannot read must FAIL CLOSED (rc=2), not
    # be skipped: the name on one line, the whole declaration unreadable.
    blind = doc.rstrip("\n") + "\n\npublic interface\n  IFakeProbe: IDisposable\n"
    try:
        with contextlib.redirect_stderr(io.StringIO()):
            parse_declarations(blind)
    except SystemExit as exc:
        if exc.code != 2:
            die("SELF-TEST FAILED: an unreadable header exited %r, not 2"
                % (exc.code,))
    else:
        die("SELF-TEST FAILED: an interface whose header the parser cannot "
            "read was silently accepted")
    # (g) the .hpp family block (#7496): a row deleted, a parent changed and a
    # § attribution changed must each be detected.
    hrows = header_rows(hpp)
    hv = [r for r in hrows if r[1] is not None]
    name, parent, sec = hv[0]
    vline = [ln for ln in hpp.splitlines(True)
             if HPP_ROW_RE.match(ln.rstrip("\n")) and
             ln.startswith("//   " + name)][0]
    hmut = {
        "a deleted row": hpp.replace(vline, "", 1),
        "a changed parent": hpp.replace(vline, vline.replace(
            "extends " + parent, "extends IDisposableX"), 1),
        "a changed section": hpp.replace(vline, vline.replace(
            "§" + sec, "§9.9"), 1),
    }
    for label, mutated in hmut.items():
        if mutated == hpp:
            die("SELF-TEST FAILED: could not apply the .hpp mutation (%s)"
                % label)
        if not compare(doc, src, mutated):
            die("SELF-TEST FAILED: %s in the BuiltinRegistry.hpp family "
                "block was NOT detected" % label)
    # (h) #10281: a document whose block-comment DELIMITERS do not BALANCE
    # must FAIL CLOSED (rc=2), never be reported clean. A REAL block comment
    # that is never closed swallows the declarations after it, and the
    # loose-detector cross-check cannot see it (it counts on the SAME
    # stripped text), so a checker that swallowed them reported CLEAN: the
    # fail-open measured on the #10271 tip. Each fixture below must be
    # refused, and refused for the RIGHT reason (the unbalanced-comment
    # diagnostic), so none of them is a vacuous pass. Since #10290 the
    # scanner is string-AWARE, so a `/*` that is the TEXT of a string
    # literal is not a comment opener at all — that shape moved to (j),
    # where it must be READ.
    unbalanced = {
        "P2 an unterminated `/*` at the end of a line":
            "public interface IFakeProbe: IDisposable\n"
            "  method Dispose();\n"
            "  /* a block comment that is never closed\n"
            "end IFakeProbe;\n",
        "P3 a `*/` with no opener":
            "public interface IFakeProbe: IDisposable\n"
            "  method Dispose();\n"
            "  */\nend IFakeProbe;\n",
    }
    for label, snippet in unbalanced.items():
        mutated = doc.rstrip("\n") + "\n\n" + snippet
        err = io.StringIO()
        try:
            with contextlib.redirect_stderr(err):
                parse_declarations(mutated, "the %s fixture" % label)
        except SystemExit as exc:
            if exc.code != 2:
                die("SELF-TEST FAILED: fixture %s exited %r, not 2"
                    % (label, exc.code))
        else:
            die("SELF-TEST FAILED: fixture %s (unbalanced comment delimiters) "
                "was silently accepted — the declarations after the phantom "
                "opener were swallowed" % label)
        if "do not balance" not in err.getvalue():
            die("SELF-TEST FAILED: fixture %s failed closed, but NOT with the "
                "unbalanced-comment diagnostic: %r" % (label, err.getvalue()))
    # (i) the CONTROL for (h): a block comment that SPANS LINES and DOES
    # balance must still be handled exactly as before — the document parses
    # and the declaration after the comment is read (spec §1.5's third
    # comment form). The balance check must not fire on it.
    balanced = (
        "public interface IFakeProbe: IDisposable\n"
        "  method Dispose();\nend IFakeProbe;\n\n"
        "/* a block comment\n   spanning lines */\n\n"
        "public interface IFakeProbe2: IDisposable\n"
        "  method Dispose();\nend IFakeProbe2;\n"
    )
    try:
        got = parse_declarations(doc.rstrip("\n") + "\n\n" + balanced,
                                 "the balanced-control fixture")
    except SystemExit as exc:
        die("SELF-TEST FAILED: a balanced multi-line block comment made the "
            "parser exit %r — the balance check must not fire on it"
            % (exc.code,))
    names = [d["name"] for d in got if d["name"].startswith("IFakeProbe")]
    if names != ["IFakeProbe", "IFakeProbe2"]:
        die("SELF-TEST FAILED: a balanced multi-line block comment changed "
            "the declarations read: %r" % (names,))
    # (j) #10290: a comment delimiter inside a STRING LITERAL is TEXT, not a
    # delimiter (spec §18.4 / §18.5 / §18.6 / §18.7), so a `/*` that is the
    # text of a literal opens NO comment. The compiler's lexer is
    # string-aware, so the checker and the compiler agree on where a comment
    # starts — and the checker must READ such a document, with every
    # declaration in it, instead of refusing it (#10281's count caught the
    # shape by refusing it) or swallowing the declarations after the phantom
    # opener (the fail-open: the loose-detector cross-check counts on the
    # SAME stripped text, so it cannot see a swallowed declaration either,
    # and the checker said CLEAN).
    #
    # Q1 is #10281's own P1 fixture, whose expectation FLIPS: it was
    # REFUSED (the count fired on the phantom opener), and it must now be
    # READ with both of its declarations. Q2 is #10290's literal repro: a
    # phantom opener in a string literal and a REAL `/* ... */` comment
    # LATER in the document — the counts balance, so the document is read
    # and the declaration between them is read too.
    literals = {
        "Q1 a `/*` inside a string literal between two declarations":
            "public interface IFakeProbe: IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n\n"
            'Some prose with the text "/*" in it.\n\n'
            "public interface IFakeProbe2: IDisposable\n"
            "  method Dispose();\nend IFakeProbe2;\n",
        "Q2 a `/*` inside a string literal, then a real block comment later":
            'Some prose with the text "/*" in it.\n\n'
            "public interface IFakeProbe: IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n\n"
            "/* a real block comment in the document */\n\n"
            "public interface IFakeProbe2: IDisposable\n"
            "  method Dispose();\nend IFakeProbe2;\n",
    }
    for label, snippet in literals.items():
        mutated = doc.rstrip("\n") + "\n\n" + snippet
        try:
            got = parse_declarations(mutated, "the %s fixture" % label)
        except SystemExit as exc:
            die("SELF-TEST FAILED: fixture %s was REFUSED (exit %r) — a "
                "comment delimiter inside a string literal is TEXT, not a "
                "delimiter (spec §18.4), so the document must be read"
                % (label, exc.code))
        names = [d["name"] for d in got if d["name"].startswith("IFakeProbe")]
        if names != ["IFakeProbe", "IFakeProbe2"]:
            die("SELF-TEST FAILED: fixture %s read %r, expected both "
                "declarations — a `/*` inside a string literal opened a "
                "comment and swallowed them" % (label, names))
        # The fail-open itself: the declarations must be DETECTED, not
        # reported clean.
        found = compare(mutated, src)
        if not any("IFakeProbe" in p for p in found):
            die("SELF-TEST FAILED: fixture %s (a new interface extending "
                "`IDisposable`) was NOT detected — the checker said CLEAN "
                "with the declaration swallowed" % label)
    # (k) #10284: a base list that FOLLOWS a `where` clause is not a base
    # list at all. Appendix A.3 puts `Inheritance?` BEFORE
    # `GenericConstraints*`, and the compiler reads the base list BEFORE the
    # constraint region (`Parser::parseInheritance` runs before
    # `Parser::parseGenericConstraints`, src/parser/Parser_Decls.cpp:499 /
    # :503), so a comma-leading list after a `where` clause is the next
    # ConstraintItem — never an InheritItem — and an EXTENSION CLAUSE after
    # one is REJECTED (the compiler: "expected 'method', 'property',
    # 'event', or 'static method'/'static operator' in interface body").
    # Each fixture below must be REFUSED rather than read with its base list
    # dropped: a dropped base list reads the declaration with NO bases, it
    # drops out of the disposal family, and the checker says CLEAN.
    ill_formed = {
        "R1 a base list after an own-line `where` clause":
            "public interface IFakeProbe: IEquatable<int>\n"
            "  where T: class\n"
            "  : IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n",
        "R2 a base list after a same-line `where` clause":
            "public interface IFakeProbe: IEquatable<int> where T: class\n"
            "  : IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n",
    }
    for label, snippet in ill_formed.items():
        mutated = doc.rstrip("\n") + "\n\n" + snippet
        err = io.StringIO()
        try:
            with contextlib.redirect_stderr(err):
                parse_declarations(mutated, "the %s fixture" % label)
        except SystemExit as exc:
            if exc.code != 2:
                die("SELF-TEST FAILED: fixture %s exited %r, not 2"
                    % (label, exc.code))
        else:
            die("SELF-TEST FAILED: fixture %s (a base list after a `where` "
                "clause) was silently accepted — the checker read the "
                "declaration with its base list DROPPED, so it dropped out "
                "of the disposal family and the checker said CLEAN" % label)
        if "Inheritance?" not in err.getvalue():
            die("SELF-TEST FAILED: fixture %s failed closed, but NOT with the "
                "extension-clause-after-a-constraint diagnostic: %r"
                % (label, err.getvalue()))
    # (l) the CONTROL for (k): the shape #10284 NAMES — a comma-leading list
    # after a `where` clause — is a CONSTRAINT list, and the compiler reads
    # it as one. MEASURED on the compiler: an interface whose
    # `, IDisposable` follows a `where` clause does NOT satisfy a
    # `where T: IDisposable` constraint, while the same spelling WITHOUT
    # the `where` clause does. So the checker must read the same base set the
    # compiler reads (`IEquatable` alone) and must NOT read the
    # comma-leading list as a base list — and it must not refuse the
    # document either.
    controls = {
        "S1 a comma-leading list after a same-line `where` clause":
            "public interface IFakeProbe: IEquatable<int> where T: class\n"
            "  , IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n",
        "S2 a comma-leading list after an own-line `where` clause":
            "public interface IFakeProbe: IEquatable<int>\n"
            "  where T: class\n"
            "  , IDisposable\n"
            "  method Dispose();\nend IFakeProbe;\n",
    }
    for label, snippet in controls.items():
        mutated = doc.rstrip("\n") + "\n\n" + snippet
        try:
            got = parse_declarations(mutated, "the %s fixture" % label)
        except SystemExit as exc:
            die("SELF-TEST FAILED: fixture %s was REFUSED (exit %r) — a "
                "comma-leading list after a `where` clause is the next "
                "ConstraintItem, not a base list (Appendix A.3), and the "
                "compiler reads it that way" % (label, exc.code))
        mine = [d for d in got if d["name"] == "IFakeProbe"]
        if not mine or tuple(mine[0]["bases"]) != ("IEquatable",):
            die("SELF-TEST FAILED: fixture %s read the bases %r, expected "
                "('IEquatable',) — the constraint region is not an extension "
                "clause" % (label, mine[0]["bases"] if mine else None))
    print("check_disposal_family_chain --self-test: OK (the .hpp family block "
          "is compared too: %d rows read; a removed member, a "
          "changed parent, a deleted comment row and a wrong § attribution "
          "are each detected; %d declaration-header fixtures (continuation "
          "line, split base list, split generic list, a blank line and an "
          "own-line //, /* ... */ or multi-line /* ... */ comment before the "
          "base list, and a trailing // or /* ... */ comment on the base-list "
          "line) are parsed and detected, an unreadable header fails "
          "closed, %d unbalanced-comment fixtures (an unterminated `/*`, a "
          "`*/` with no opener) are REFUSED rather than read with the "
          "declarations after them swallowed, a balanced multi-line "
          "/* ... */ comment is still handled exactly as before, %d "
          "string-literal fixtures (a `/*` inside a string literal, with and "
          "without a real block comment after it) are READ with every "
          "declaration in them, %d base-list-after-a-constraint fixtures are "
          "REFUSED rather than read with the base list dropped, and %d "
          "comma-leading-after-a-constraint controls keep reading the base "
          "set the compiler reads; the real document and the real source "
          "agree on %d family members out of %d parsed interfaces)"
          % (len(hrows), len(fixtures), len(unbalanced), len(literals),
             len(ill_formed), len(controls), len(parents), base_n))
    return 0


def main():
    if "--self-test" in sys.argv:
        return self_test()
    problems = compare(read(STDLIB), read(SRC), read(HPP))
    if problems:
        out = ["check_disposal_family_chain: MISMATCH between "
               "docs/Bezel_Standard_Library.md and "
               "src/common/BuiltinRegistry.cpp / .hpp"]
        out.extend("  " + p for p in problems)
        out[0] += _ratchet_suffix(REPO)
        sys.stderr.write("\n".join(out) + "\n")
        return 1
    decls = parse_declarations(read(STDLIB))
    parents, sections, spellings = derive_family(decls)
    print("check_disposal_family_chain: clean (%d `public interface` "
          "declarations in the stdlib document; %d of them extend "
          "`IDisposable` directly or transitively and agree with "
          "`kBuiltinDisposalFamilyHeads` on every head and every chain "
          "parent; the %d-row family block in BuiltinRegistry.hpp agrees "
          "too)" % (len(decls), len(parents), len(header_rows(read(HPP))))
          + _ratchet_suffix(REPO))
    return 0


if __name__ == "__main__":
    sys.exit(main())
