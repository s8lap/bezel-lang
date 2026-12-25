#!/usr/bin/env python3
"""check_builtin_declared_bases.py - ratchet: the built-in declared-base table
(kBuiltinDeclaredTypes, src/common/BuiltinDeclaredBases.hpp) against the
STANDARD LIBRARY DOCUMENT.

The table is what the declared-supertype relation (src/sema/
DeclaredSupertypes.cpp) reads for a built-in class or interface. A type
with a row is COMPLETE: the relation may conclude "no conversion" from it
(spec section 5.1, Reference conversions). So a row that misses a base
turns a valid conversion into a refusal, and this check FAILS CLOSED on:

  1. a row whose head, arity, kind, base list or section differs from the
     document's declaration (every declaration of one type must agree);
  2. a public class or interface the document declares that has no row and
     is not listed below as an example type of the document's prose (of the
     records only the two of RECORD_ROWS have a row, and must have one);
  3. a row the document does not declare, unless it is a PROSE row: a
     relation the document states in a sentence, quoted below and searched
     for in the document;
  4. a compiler-reserved class or interface head (kHeapPointerReference-
     Builtins, kBuiltinInterfaceHeads, src/common/BuiltinRegistry.cpp) with
     no row, unless listed below with the reason;
  5. a built-in exception row whose class base differs from
     kBuiltinExceptionHierarchy, or a row whose kind differs from
     kBuiltinInterfaceHeads;
  6. a declared array size that differs from the number of rows.

Build-free: reads the document and the sources as text.

Exit codes: 0 agree; 1 disagree; 2 an input could not be parsed (never a
green).

Usage: scripts/check_builtin_declared_bases.py [--strict] [--self-test]
                                               [--emit]
"""

import importlib.util
import os
import re
import sys

# every verdict line names the tree and the checker that produced it (#10334)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
try:
    from ratchet_identity import suffix as _ratchet_suffix
except ImportError:
    def _ratchet_suffix(*_a, **_k):
        return (' [tree=unknown checker=unknown'
                ' (scripts/ratchet_identity.py is missing)]')

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STDLIB = os.path.join(REPO, "docs", "Bezel_Standard_Library.md")
TABLE = os.path.join(REPO, "src", "common", "BuiltinDeclaredBases.hpp")
REGISTRY = os.path.join(REPO, "src", "common", "BuiltinRegistry.cpp")

_spec = importlib.util.spec_from_file_location(
    "check_disposal_family_chain",
    os.path.join(REPO, "scripts", "check_disposal_family_chain.py"))
chain = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(chain)

# Types the document declares at column 0 to illustrate a rule. They are
# not standard-library types and the compiler does not know them.
EXAMPLE_TYPES = {
    "Shape", "Order", "Invoice", "Circle", "Node", "Button", "TickObserver",
    "TickBus", "App", "Job", "WorkerCtx", "Pool", "Sessions",
}

# Declared by the document as a class, and not a row: the reason.
NOT_A_ROW = {
    "String": "the compiler's `string` is a primitive (spec 3.4); its "
              "conformances are rule 5's (primitiveConformsToStdlibIface)",
}

# Relations the document states in a sentence, not in a declaration.
# (head, arity) -> (kind, bases, section, the sentence fragment)
PROSE = {
    ("Task", 1): ("class", "Task", "6.7",
                  "The parameter type `Task` accepts any subtype: `Task`, `Task<T>`, and `OwningTask<T>`"),
    ("OwningTask", 1): ("class", "Task", "6.7",
                        "The parameter type `Task` accepts any subtype: `Task`, `Task<T>`, and `OwningTask<T>`"),
}

# Reserved heads with no row, and why. A head here is OUTSIDE the relation:
# the relation answers "unknown" for it and concludes nothing.
NO_ROW = {
    "__Buffer": "an internal head, not a type of the document",
    "CancellationToken": "a record (stdlib 6.1); the table holds classes and interfaces",
}

# The records that have a row. A record converts to the interfaces it lists
# and to nothing else (spec 5.1, 9.6), so a row makes it complete. Only these
# two have one: the spans convert between each other by rules of their own
# (stdlib 4.14, 4.15), and a record without type arguments is decided by the
# predicates of spec 14.2 rule 2. A record without a row is outside the
# relation.
RECORD_ROWS = {("Range", 1), ("DictionaryEntry", 2)}

# A type the document declares once per category of its type argument. The
# row holds the form for a class argument, the relation applies it to a class
# argument only (DeclaredSupertypes.cpp), and the document must still show
# exactly these forms.
BY_CATEGORY = {
    ("OwningBuffer", 1): {"IEnumerable<$0?>", ""},
}

# A numbered heading of any depth: `## 5. ...`, `### 4.2 ...`.
SECTION_RE = re.compile(r"^#{2,4}\s+(\d+(?:\.\d+)*)\.?\s")

DECL_RE = re.compile(
    r"^public\s+(?:(?:abstract|sealed|static)\s+)*(class|interface|record)\s+"
    r"([A-Za-z_][A-Za-z0-9_]*)\s*(<[^<>]*>)?\s*(.*)$")
LOOSE_RE = re.compile(
    r"^public\s+(?:(?:abstract|sealed|static)\s+)*(?:class|interface|record)\b")
ROW_RE = re.compile(
    r'\{\s*"([^"]*)"\s*,\s*(\d+)\s*,\s*K::(Class|Interface|Record)\s*,\s*"([^"]*)"\s*,'
    r'\s*"([^"]*)"\s*\}')
TABLE_RE = re.compile(
    r"std::array<BuiltinDeclaredType,\s*(\d+)>\s*kBuiltinDeclaredTypes\s*=\s*"
    r"\{\{(.*?)\n\}\};", re.S)


def die(msg, code=2):
    sys.stderr.write("check_builtin_declared_bases: %s\n" % msg)
    sys.exit(code)


def split_top(text):
    out, depth, cur = [], 0, ""
    for ch in text:
        if ch == "<":
            depth += 1
        elif ch == ">":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur)
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur)
    return [p.strip() for p in out if p.strip()]


def normalize(expr, params):
    """The base list with the type parameters as $0.. and no spaces."""
    def sub(m):
        w = m.group(0)
        return "$%d" % params.index(w) if w in params else w
    return re.sub(r"[A-Za-z_][A-Za-z0-9_]*", sub, expr).replace(" ", "")


def parse_document(text):
    """Every public class / interface declared at column 0."""
    lines = text.splitlines()
    codes, ledger = chain._strip_comments(text)
    chain._require_balanced_comments(ledger, "the stdlib document")
    decls, section, i = [], None, 0
    while i < len(lines):
        line = codes[i]
        sm = SECTION_RE.match(line)
        if sm:
            section = sm.group(1)
        if not DECL_RE.match(line):
            i += 1
            continue
        joined, j = line, i + 1
        while j < len(lines):
            nxt = codes[j]
            if chain._is_skippable(nxt):
                k = j
                while k < len(lines) and chain._is_skippable(codes[k]):
                    k += 1
                if k < len(lines) and chain.header_continues(joined, codes[k]):
                    joined = joined.rstrip() + " " + codes[k].strip()
                    j = k + 1
                    continue
                break
            if not chain.header_continues(joined, nxt):
                break
            joined = joined.rstrip() + " " + nxt.strip()
            j += 1
        dm = DECL_RE.match(joined)
        kind, name, plist, rest = dm.group(1), dm.group(2), dm.group(3), dm.group(4)
        params = []
        if plist:
            for p in split_top(plist[1:-1]):
                p = re.sub(r"^(?:out|in)\s+", "", p)
                if not re.match(r"^[A-Za-z_][A-Za-z0-9_]*$", p):
                    die("unparsed type parameter %r of %s (stdlib line %d)"
                        % (p, name, i + 1))
                params.append(p)
        if kind == "record" and (name, len(params)) not in RECORD_ROWS:
            # outside the relation; its header (a positional list may span
            # lines) is not read
            decls.append({"kind": kind, "head": name, "arity": len(params),
                          "bases": "", "section": section, "line": i + 1})
            i = j
            continue
        if rest.startswith("("):        # a primary constructor's parameters
            depth = 0
            for pos, ch in enumerate(rest):
                depth += ch == "("
                depth -= ch == ")"
                if depth == 0:
                    rest = rest[pos + 1:].lstrip()
                    break
            else:
                die("unbalanced primary constructor of %s (stdlib line %d)"
                    % (name, i + 1))
        wm = re.search(r"\bwhere\b", rest)
        header = (rest[:wm.start()] if wm else rest).strip()
        header = header.rstrip(";").strip()    # a positional record ends in `;`
        bases = ""
        if header.startswith(":"):
            pieces = split_top(header[1:])
            for piece in pieces:
                if not re.match(r"^[A-Za-z_][A-Za-z0-9_<>,?\s]*$", piece):
                    die("unparsed base %r of %s (stdlib line %d)"
                        % (piece, name, i + 1))
            bases = ",".join(normalize(p, params) for p in pieces)
        elif header:
            die("unparsed declaration header of %s (stdlib line %d): %r"
                % (name, i + 1, header))
        decls.append({"kind": kind, "head": name, "arity": len(params),
                      "bases": bases, "section": section, "line": i + 1})
        i = j
    loose = sum(1 for ln in codes if LOOSE_RE.match(ln))
    if loose != len(decls):
        die("the loose detector sees %d declarations, the parser read %d"
            % (loose, len(decls)))
    return decls


def parse_table(text):
    m = TABLE_RE.search(text)
    if not m:
        die("kBuiltinDeclaredTypes not found in %s" % TABLE)
    body = "\n".join(l for l in m.group(2).splitlines()
                     if not l.strip().startswith("//"))
    rows = [{"head": r[0], "arity": int(r[1]),
             "kind": r[2].lower(),
             "bases": r[3], "section": r[4]} for r in ROW_RE.findall(body)]
    if not rows:
        die("kBuiltinDeclaredTypes has no parsable row")
    if body.count("{") != len(rows):
        die("kBuiltinDeclaredTypes has a row the parser cannot read "
            "(%d braces, %d rows)" % (body.count("{"), len(rows)))
    return int(m.group(1)), rows


def registry_list(text, name):
    m = re.search(r"std::array<[^>]*>\s*%s\s*=\s*\{(.*?)\n\};" % re.escape(name),
                  text, re.S)
    if not m:
        die("%s not found in %s" % (name, REGISTRY))
    body = "\n".join(l for l in m.group(1).splitlines()
                     if not l.strip().startswith("//"))
    return re.findall(r'"([^"]*)"', body)


def exception_parents(text):
    m = re.search(r"kBuiltinExceptionHierarchy\s*=\s*\{\{(.*?)\n\}\};", text, re.S)
    if not m:
        die("kBuiltinExceptionHierarchy not found in %s" % REGISTRY)
    return dict(re.findall(r'\{\s*"([^"]*)"\s*,\s*"([^"]*)"\s*\}', m.group(1)))


def compare(doc_text, table_text, registry_text):
    problems = []
    decls = parse_document(doc_text)
    size, rows = parse_table(table_text)
    if size != len(rows):
        problems.append("the table is declared with %d rows and holds %d"
                        % (size, len(rows)))
    by_key = {}
    for d in decls:
        by_key.setdefault((d["head"], d["arity"]), []).append(d)
    for key, ds in sorted(by_key.items()):
        if ds[0]["kind"] == "record" and key not in RECORD_ROWS:
            continue    # outside the relation: an example or a value type
        if key in BY_CATEGORY:
            if {d["bases"] for d in ds} != BY_CATEGORY[key]:
                problems.append(
                    "%s/%d: the document's forms by category are %r, expected %r"
                    % (key[0], key[1], sorted(d["bases"] for d in ds),
                       sorted(BY_CATEGORY[key])))
            continue
        for d in ds[1:]:
            if (d["kind"], d["bases"]) != (ds[0]["kind"], ds[0]["bases"]):
                problems.append(
                    "the document declares %s/%d twice with different bases "
                    "(lines %d and %d)" % (key[0], key[1], ds[0]["line"], d["line"]))
    seen = set()
    for r in rows:
        key = (r["head"], r["arity"])
        if key in seen:
            problems.append("two rows for %s/%d" % key)
        seen.add(key)
        if r["kind"] == "record" and key not in RECORD_ROWS:
            problems.append("%s/%d: a record row that RECORD_ROWS does not name" % key)
        if key in by_key:
            d = by_key[key][0]
            for f in ("kind", "bases", "section"):
                if r[f] != d[f]:
                    problems.append(
                        "%s/%d: the table has %s %r, the document (line %d) has %r"
                        % (key[0], key[1], f, r[f], d["line"], d[f]))
        elif key in PROSE:
            kind, bases, section, sentence = PROSE[key]
            if (r["kind"], r["bases"], r["section"]) != (kind, bases, section):
                problems.append("%s/%d: the row differs from its PROSE entry" % key)
            if sentence not in doc_text:
                problems.append(
                    "%s/%d: the sentence that states its bases is no longer "
                    "in the document: %r" % (key[0], key[1], sentence))
        else:
            problems.append(
                "%s/%d has a row, but the document declares no such public "
                "class or interface and no PROSE entry states it" % key)
    for key, ds in sorted(by_key.items()):
        if ds[0]["kind"] == "record" and key not in RECORD_ROWS:
            continue
        if (key not in seen and key[0] not in EXAMPLE_TYPES
                and key[0] not in NOT_A_ROW):
            problems.append(
                "the document declares %s %s/%d (line %d, section %s) and the "
                "table has no row for it" % (ds[0]["kind"], key[0], key[1],
                                             ds[0]["line"], ds[0]["section"]))
    heads = {r["head"] for r in rows}
    ifaces = set(registry_list(registry_text, "kBuiltinInterfaceHeads"))
    reserved = set(registry_list(registry_text, "kHeapPointerReferenceBuiltins")) | ifaces
    for h in sorted(reserved):
        if h not in heads and h not in NO_ROW:
            problems.append(
                "the reserved head %s (BuiltinRegistry.cpp) has no row and no "
                "NO_ROW reason" % h)
    for r in rows:
        if r["head"] in ifaces and r["kind"] != "interface":
            problems.append("%s is in kBuiltinInterfaceHeads and its row says class"
                            % r["head"])
    parents = exception_parents(registry_text)
    for r in rows:
        if r["head"] in parents and r["arity"] == 0:
            first = r["bases"].split(",")[0] if r["bases"] else ""
            if first != parents[r["head"]]:
                problems.append(
                    "%s: the row's class base is %r, kBuiltinExceptionHierarchy "
                    "has %r" % (r["head"], first, parents[r["head"]]))
    return problems, decls, rows


def emit(doc_text):
    decls = parse_document(doc_text)
    out, seen = [], set()
    for d in decls:
        key = (d["head"], d["arity"])
        if key in seen or d["head"] in EXAMPLE_TYPES or d["head"] in NOT_A_ROW:
            continue
        if d["kind"] == "record" and key not in RECORD_ROWS:
            continue
        seen.add(key)
        out.append((d["section"], d["line"], d))
    for (head, arity), (kind, bases, section, _s) in PROSE.items():
        out.append((section, 10**9, {"head": head, "arity": arity, "kind": kind,
                                     "bases": bases, "section": section}))
    out.sort(key=lambda x: ([int(p) for p in x[0].split(".")], x[1]))
    for _sec, _ln, d in out:
        print('    {"%s", %d, K::%s, "%s", "%s"},' % (
            d["head"], d["arity"], d["kind"].capitalize(), d["bases"],
            d["section"]))
    sys.stderr.write("%d rows\n" % len(out))


def self_test():
    doc = open(STDLIB, encoding="utf-8").read()
    table = open(TABLE, encoding="utf-8").read()
    reg = open(REGISTRY, encoding="utf-8").read()
    base, _d, rows = compare(doc, table, reg)
    if base:
        die("self-test needs a clean tree first: %s" % base[0], 1)
    failures = []

    def must_fail(name, d, t, r, needle):
        probs, _x, _y = compare(d, t, r)
        if not any(needle in p for p in probs):
            failures.append("%s: expected a problem containing %r, got %r"
                            % (name, needle, probs[:2]))

    must_fail("a base dropped from a row", doc,
              table.replace('"IList<$0>,ICollectionLiteralTarget<Array<$0>,$0>"',
                            '"IList<$0>"', 1), reg, "Array/1: the table has bases")
    must_fail("a new document class", doc + "\n### 99.1 New\npublic class Brand9: Stream\n",
              table, reg, "Brand9/0")
    must_fail("a new base in the document",
              doc.replace("public class FileStream: Stream",
                          "public class FileStream: Stream, IFormattable", 1),
              table, reg, "FileStream/0: the table has bases")
    must_fail("a row the document does not declare", doc,
              table.replace('{"FileStream", 0,', '{"FileStreamX", 0,', 1), reg,
              "FileStreamX/0 has a row")
    must_fail("the prose sentence removed",
              doc.replace("accepts any subtype", "accepts some subtypes"),
              table, reg, "no longer in the document")
    must_fail("a wrong size", doc,
              re.sub(r"(std::array<BuiltinDeclaredType,\s*)(\d+)",
                     lambda m: m.group(1) + str(int(m.group(2)) + 1), table,
                     count=1),
              reg, "is declared with")
    must_fail("a reserved head without a row", doc, table,
              reg.replace('"FileStream",', '"FileStream", "Brand8",', 1),
              "the reserved head Brand8")
    if failures:
        for f in failures:
            sys.stderr.write("check_builtin_declared_bases: SELF-TEST FAILED: %s\n" % f)
        return 1
    print("check_builtin_declared_bases: self-test OK (7 mutations refused)")
    return 0


def main():
    args = sys.argv[1:]
    doc = open(STDLIB, encoding="utf-8").read()
    if "--emit" in args:
        emit(doc)
        return 0
    if "--self-test" in args:
        return self_test()
    table = open(TABLE, encoding="utf-8").read()
    reg = open(REGISTRY, encoding="utf-8").read()
    problems, decls, rows = compare(doc, table, reg)
    if problems:
        for p in problems:
            sys.stderr.write("check_builtin_declared_bases: %s\n" % p)
        sys.stderr.write("check_builtin_declared_bases: RED: %d problem(s)\n"
                         % len(problems))
        return 1
    print("check_builtin_declared_bases: clean (%d rows, %d document "
          "declarations)" % (len(rows), len(decls)) + _ratchet_suffix(REPO))
    return 0


if __name__ == "__main__":
    sys.exit(main())
