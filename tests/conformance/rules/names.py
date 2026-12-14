#!/usr/bin/env python3
"""Check the corpus against the documented standard-library surface.

    names.py [--docs DIR] [--case ID] [--strict]

A recurring failure mode in generated Bezel is code that looks plausible and
uses types or methods the stdlib does not define (`MemoryStream`, `File.Open`,
`ToList`, `Tuple`). CLAUDE.md forbids it; this measures it. The index is built
from the fenced `bezel` blocks of `Bezel_Standard_Library.md` and
`Bezel_For_Code_Generation.md` — the same source a human would check by hand.

Two reports:

* **unknown type** — a PascalCase name used in a type position that is neither
  declared in the case, a type parameter, a primitive, nor documented.
* **unknown member** — `T.m(...)` where `T` IS a documented type and `m` is not
  in its documented surface.

This is a REPORT, not a proof: the extraction is regex-shaped and the member
tier misses inherited and extension members, so a finding is a thing to check,
not a verdict. It is deliberately not wired into the gate for that reason.
"""

import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import corpus  # noqa: E402

FENCE_RE = re.compile(r'```bezel\n(.*?)```', re.DOTALL)
TYPE_DECL_RE = re.compile(
    r'^\s*(?:public\s+|internal\s+|private\s+|protected\s+)?'
    r'(?:static\s+|abstract\s+|closed\s+|sealed\s+)*'
    r'(class|interface|record|enum|choice)\s+([A-Za-z_]\w*)')
ALIAS_RE = re.compile(r'^\s*type\s+([A-Za-z_]\w*)')
IMPORT_ALIAS_RE = re.compile(r'^\s*import\s+[\w.]+\s+as\s+([A-Za-z_]\w*)\s*;')
MEMBER_RE = re.compile(
    r'\b(?:method|property|const)\s+(?:operator\s+\S+|([A-Za-z_]\w*))')
ENUM_CONST_RE = re.compile(r'^\s*([A-Z]\w*)\s*(?:,|;|:=|\()')
GENERIC_PARAM_RE = re.compile(r'<([^<>()]*)>')
# A type-parameter LIST, anchored on the declaration it belongs to:
# `class Pair<TFirst, TSecond>` / `method Describe<T>`. GENERIC_PARAM_RE
# alone cannot tell that apart from a generic INSTANTIATION like
# `Array<Widget>`, which is a USE of a type and must still be reported when
# the type is invented. Anchoring on the declaration keyword keeps the two
# apart, so widening the spelling test below cannot silence a real finding.
TYPE_PARAM_DECL_RE = re.compile(
    r'\b(?:class|interface|record|enum|choice|method)\s+[A-Za-z_]\w*\s*'
    r'<([^<>()]*)>')
# A type parameter is any PascalCase name in a declaration list — `T`, `TKey`
# and `TFirst` are all conventional. The old 1-to-3-character test was a
# proxy for "looks like a type parameter" that happened to be both too tight
# for real names and too loose to mean anything (`Foo` passed it), so it is
# replaced by anchoring, which is what actually distinguishes the two.
TYPE_PARAM_RE = re.compile(r'^[A-Z]\w*$')

PRIMITIVES = {
    "bool", "byte", "sbyte", "short", "ushort", "int", "uint", "long", "ulong",
    "float", "double", "decimal", "char", "string", "Object", "Boolean", "Byte",
    "SByte", "Int16", "UInt16", "Int32", "UInt32", "Int64", "UInt64", "Single",
    "Double", "Decimal", "Char", "String",
}
# Names the language itself provides, outside any stdlib block.
LANGUAGE = {"Task", "OwningTask", "CancellationToken", "Subscription", "Main"}

# Members the language provides on types that declare them nowhere: Object's
# virtuals (spec §8), IDisposable's generated Dispose (§28.4), and the members
# the compiler puts on EVERY enum (§10.4, §5.4, v0.293).
UNIVERSAL_MEMBERS = {
    "ToString", "Equals", "GetHashCode", "Dispose",
    "NameOf", "FromUnderlyingOrNull", "FromNameOrNull",
}

TYPE_POSITION_RES = (
    # The type name must not be the SUFFIX of a numeric literal: `1L` is a
    # long literal (spec Appendix A.1: `DecLiteral ::= Digit ("_"* Digit)*
    # IntSuffix?`, `IntSuffix ::= "L" | "U" | "UL" | "LU"`), and the `\d*`
    # below ate the `1`, so the `L` read as a type name. A name is a name — it
    # does not follow a word character — which is the same guard the generic
    # form carries.
    re.compile(r':\s*(?:owned\s+|scoped\s+)?\[?\d*\s*(?:owned)?\]?\s*'
               r'(?<![.\w])([A-Z]\w*)'),
    re.compile(r'\bnew\s+([A-Z]\w*)'),
    re.compile(r'\b(?:is|as)\s+(?:not\s+)?([A-Z]\w*)'),
    # `Array<int>` binds tight; `a.Kg < b` and `x <> y` are not generics.
    re.compile(r'(?<![.\w])([A-Z]\w*)<(?![>=])'),
    re.compile(r'\b(?:typeof|default)\(\s*([A-Z]\w*)'),
    re.compile(r'^\s*(?:public|internal|private|protected)?\s*\w*\s*'
               r'(?:class|interface|record|enum|choice)\s+\w+\s*'
               r'(?:<[^>]*>)?\s*(?:\([^)]*\))?\s*:\s*([A-Z]\w*)'),
)
# The owner must START a chain: in `gen.Item.DayOfWeek` / `tcs.Task.Result` the
# PascalCase `Item` / `Task` follows a `.`, so it is a member read off a value
# (a field, a property), never a static use of a documented type of that name.
# Module qualifiers are stripped before this runs, so `System.Math.Abs` still
# reaches `Math.Abs`.
STATIC_USE_RE = re.compile(r'(?<![.\w])([A-Z]\w*)\.([A-Za-z_]\w*)')


# The stdlib document is organised as `## N. `Module.Name`` headings, and an
# auto-imported module says so in its own heading. Spec §2.3 then carves out
# the handful of types that are always available despite living in a module that
# is not: "Importing `System.Threading` is not required to use `Subscription`,
# `CancellationToken`, or any of the six event types; it is required for
# `CancellationTokenSource`, `Mutex`, and the other threading types."
MODULE_HEADING_RE = re.compile(r'^##\s+\d+\.\s+`([A-Za-z][\w.]*)`(.*)$')
ANY_TOP_HEADING_RE = re.compile(r'^##\s+\d+\.')
# `### 10.5 `System.Interop`: `Ptr<T>`` — a subsection that switches module
# inside a chapter whose own heading is not a module name.
SUB_MODULE_HEADING_RE = re.compile(r'^###\s+[\d.]+\s+`([A-Za-z][\w.]+\.[\w.]+)`\s*:')

ALWAYS_AVAILABLE_DESPITE_MODULE = frozenset({
    # spec §2.3, "Events, subscription, cancellation" and "Task family".
    "Subscription", "CancellationToken",
    "IEvent", "IAsyncEvent", "EventSource", "AsyncEventSource",
    "ISharedEvent", "SharedEventSource",
    "Task", "OwningTask",
})

# Auto-imported modules whose stdlib heading does not say so. Spec §2.3 and the
# stdlib's own §5 body both state System.Collections.Linq is auto-imported
# (v0.278) while its `## 5.` heading omits the marker every other auto-imported
# chapter carries. Reported as #4412; until the heading is fixed, this list
# keeps the check from demanding an import the language does not want.
AUTO_IMPORTED_DESPITE_HEADING = frozenset({"System.Collections.Linq"})


def build_module_index(docs_dir):
    """type name -> the module that declares it, for modules needing an import.

    Six §28.12 cases named `Task` with no `import System.Threading;` and would
    have failed to resolve it before reaching any rule under test. The check is
    mechanical, so it should not have been a reader's job."""
    path = os.path.join(docs_dir, "Bezel_Standard_Library.md")
    modules, of_type = {}, {}
    if not os.path.exists(path):
        return of_type
    with open(path, encoding="utf-8") as f:
        lines = f.read().split("\n")
    current, fenced, block = None, False, []
    for line in lines:
        head = MODULE_HEADING_RE.match(line) if not fenced else None
        if head:
            current = head.group(1)
            modules[current] = ("auto-imported" not in head.group(2).lower()
                                and current not in AUTO_IMPORTED_DESPITE_HEADING)
            continue
        if not fenced and ANY_TOP_HEADING_RE.match(line):
            # A chapter that is not a module ("9. Primitive type members",
            # "10. FFI-boundary types") must CLEAR the module, or its types
            # inherit the previous chapter's and the check demands an import
            # for them. `Ptr<T>` landed in System.Diagnostics this way.
            current = None
            continue
        if not fenced:
            sub = SUB_MODULE_HEADING_RE.match(line)
            if sub:
                current = sub.group(1)
                modules.setdefault(
                    current, current not in AUTO_IMPORTED_DESPITE_HEADING)
                continue
        if line.startswith("```"):
            if fenced:
                for bline in block:
                    decl = TYPE_DECL_RE.match(bline)
                    if decl and current and modules.get(current):
                        of_type.setdefault(decl.group(2), current)
                block = []
            fenced = not fenced
            continue
        if fenced:
            block.append(line)
    for name in ALWAYS_AVAILABLE_DESPITE_MODULE:
        of_type.pop(name, None)
    return of_type


# The sections that state the import and name-resolution rules. A case there may
# be *about* naming a type without its import, which is the same shape this
# check reports — the reserved-name check has the same exception for the same
# reason.
IMPORT_RULE_SECTIONS = frozenset({"2.2", "2.3", "2.7", "2.8.3"})


def missing_imports(source, module_of_type):
    """Types the case names whose module it never imports."""
    imported = set(re.findall(r'^\s*import\s+([A-Za-z][\w.]*)', source,
                              re.MULTILINE))
    declared = declared_in(source)
    missing = {}
    for line in source.split("\n"):
        code = STRING_RE.sub('""', line.split("//")[0])
        if re.match(r'\s*(module|import)\b', code):
            continue
        generic_calls = generic_call_names(code)
        for rx in TYPE_POSITION_RES:
            for m in rx.finditer(code):
                name = m.group(1)
                module = module_of_type.get(name)
                if module and module not in imported and name not in declared:
                    # `App<int>(lambda() => 3)` is a generic METHOD call, not a
                    # generic type: the name before the angle brackets is the
                    # member being called, and the case's own member needs no
                    # import. `new Array<int>()` is the one shape where a
                    # generic TYPE is applied and parentheses follow it.
                    if name in generic_calls \
                            and not re.search(r'\bnew\s+' + re.escape(name),
                                              code):
                        continue
                    missing[name] = module
    return sorted(missing.items())


def build_index(docs_dir):
    """type name -> set of member names, from the documents' bezel blocks."""
    index = {}
    for name in ("Bezel_Standard_Library.md", "Bezel_For_Code_Generation.md"):
        path = os.path.join(docs_dir, name)
        if not os.path.exists(path):
            continue
        with open(path, encoding="utf-8") as f:
            text = f.read()
        for block in FENCE_RE.findall(text):
            current = None
            for line in block.split("\n"):
                decl = TYPE_DECL_RE.match(line)
                if decl:
                    current = decl.group(2)
                    index.setdefault(current, set())
                    continue
                alias = ALIAS_RE.match(line)
                if alias:
                    index.setdefault(alias.group(1), set())
                    continue
                if current is None:
                    continue
                if re.match(r'^\s*end\b', line):
                    current = None
                    continue
                for m in MEMBER_RE.finditer(line):
                    if m.group(1):
                        index[current].add(m.group(1))
                c = ENUM_CONST_RE.match(line)
                if c:
                    # A payload-bearing choice case — `Ok(owned value: T),` —
                    # is a member of its choice. The comma split below cannot
                    # see it: the part is `Ok(owned value: T)`, which is not a
                    # bare identifier, so `Result.Ok` read as an unknown member.
                    index[current].add(c.group(1))
                    # A constant line lists several: `Low, Medium, High;`
                    for part in line.split("//")[0].strip(" ;").split(","):
                        name = part.strip().split(":=")[0].strip()
                        if re.match(r'^[A-Z]\w*$', name):
                            index[current].add(name)
    # The exception hierarchy is stated as prose and tables in spec §31.4 rather
    # than as one declaration block, so pick the names up wherever the documents
    # write them in backticks.
    for name in ("Bezel_Language_Spec.md", "Bezel_Standard_Library.md"):
        path = os.path.join(docs_dir, name)
        if not os.path.exists(path):
            continue
        with open(path, encoding="utf-8") as f:
            text = f.read()
        for exc in re.findall(r'`([A-Z]\w*Exception)`', text):
            index.setdefault(exc, set())
        # A built-in interface the hierarchy states in prose (spec §31.4's
        # failure marker, v0.356): "the built-in interface `IFailure`".
        for iface in re.findall(r'built-in interface `([A-Z]\w*)`', text):
            index.setdefault(iface, set())
    return index


def declared_in(source):
    """Type names and type parameters the case declares for itself."""
    names = set()
    for line in source.split("\n"):
        # A declaration starts a line or follows a `;` on it: a one-line
        # `interface ISink ... end ISink; class Sk: ISink ...` declares both.
        for segment in line.split(";"):
            decl = TYPE_DECL_RE.match(segment)
            if decl:
                names.add(decl.group(2))
        alias = ALIAS_RE.match(line)
        if alias:
            names.add(alias.group(1))
    for line in source.split("\n"):
        alias = IMPORT_ALIAS_RE.match(line)
        if alias:
            names.add(alias.group(1))
    for group in GENERIC_PARAM_RE.findall(source):
        for part in group.split(","):
            part = part.strip().replace("in ", "").replace("out ", "").strip()
            if TYPE_PARAM_RE.match(part):
                names.add(part)
    for group in TYPE_PARAM_DECL_RE.findall(source):
        for part in group.split(","):
            part = part.strip().replace("in ", "").replace("out ", "").strip()
            if TYPE_PARAM_RE.match(part):
                names.add(part)
    return names


STRING_RE = re.compile(r'@?\$?"(?:\\.|""|[^"\\])*"')

# Appendix B.1's unconditionally reserved words. A parameter named `base` is
# how spec §32.8's own example acquired doc defect #3067, so this is a real
# class of mistake, not a hypothetical one.
RESERVED = set("""
abstract and as async await base bool break byte case catch char choice class
closed const constructor continue decimal default destructor do double elif else
end ensures enum extension extern false finally float for if import in int
interface internal invariant is lambda long method mod module move nameof new
not null or out owned override private property protected public readonly record
ref requires return sbyte sealed short static string then this throw true try
type typeof uint ulong ushort using var virtual when where while with yield
""".split())

DECL_RES = (
    re.compile(r'\bvar\s+([A-Za-z_]\w*)'),
    re.compile(r'\bconst\s+([A-Za-z_]\w*)\s*:'),
    re.compile(r'\b(?:method|property|class|record|interface|choice|enum)\s+'
               r'([A-Za-z_]\w*)'),
)
PARAM_LIST_RE = re.compile(r'\(([^()]*)\)')
PARAM_RE = re.compile(r'^\s*(?:ref\s+|out\s+owned\s+|out\s+|owned\s+|scoped\s+)?'
                      r'([A-Za-z_]\w*)\s*:')
MEMBER_DECL_RE = re.compile(
    r'\b(?:method|property|const)\s+(?:operator\s+\S+|([A-Za-z_]\w*))')
# A field declaration binds its name in the enclosing type's scope — rule 1's
# second step, "the enclosing type's accessible members" (spec §2.7, v0.361).
# `public static ModX: int := 3;` is the shape s2_7_9725 has: the head `ModX`
# is found there, so the module qualifier is never consulted.
FIELD_RE = re.compile(
    r'^\s*(?:public\s+|internal\s+|private\s+|protected\s+)?'
    r'(?:static\s+|readonly\s+|const\s+|volatile\s+|property\s+)*'
    r'([A-Za-z_]\w*)\s*:')
# The module the source declares (Appendix A.2's `ModuleDecl ::= "module"
# QualifiedName ";"`). Spec §2.1: "Every source file declares its module on
# its first non-comment line", and "A module name is a single identifier or
# a sequence of identifiers separated by dots. The dotted form is a single
# name; it does not establish nesting."
MODULE_DECL_RE = re.compile(
    r'^\s*module\s+([A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*)\s*;')


def members_declared_in(source):
    """Members the case declares for itself — including inside an `extension`
    block, which is how a case legitimately puts a new member on a documented
    type. The index cannot know those, so the case's own declarations count."""
    return {m.group(1) for m in MEMBER_DECL_RE.finditer(source) if m.group(1)}


def locals_declared_in(source):
    """Locals and parameters the case declares (`var X`, `using var X`,
    `const X`, `(X: T)`), by the same patterns the reserved-name check reads."""
    found = set()
    for line in source.split("\n"):
        code = STRING_RE.sub('""', line.split("//")[0])
        for rx in DECL_RES[:2]:
            found.update(m.group(1) for m in rx.finditer(code))
        for group in PARAM_LIST_RE.findall(code):
            for part in group.split(","):
                m = PARAM_RE.match(part)
                if m:
                    found.add(m.group(1))
    return found


def own_module(source):
    """The module the source declares, or None.

    Spec §2.1 puts the declaration on the source's first non-comment line,
    so only that line is read: a `module X;` inside a string literal or a
    comment is not the declaration. The name is the WHOLE dotted name — the
    dotted form is a single name and does not establish nesting (§2.1) — so
    `module A.B.C;` declares the module `A.B.C`, not a module `A` with a
    member `B.C`.
    """
    for line in source.split("\n"):
        stripped = line.strip()
        if not stripped or stripped.startswith("//"):
            continue
        m = MODULE_DECL_RE.match(line)
        return m.group(1) if m else None
    return None


def bound_bare_names(source, always_available=(), declared=(), locals=()):
    """The names a chain's head can resolve to in rule 1.

    Spec §2.7 rule 1 (v0.361): "Resolve the leftmost segment `A` as a bare
    name: local scope, then the enclosing type's accessible members in the
    position given below, then the current module's declarations, then
    unambiguous imported bare names (per §2.2's collision rule), then import
    aliases."

    `declared` and `locals` are the case's own type declarations and its
    locals and parameters — the sets the caller already has. The enclosing
    type's FIELD and METHOD declarations are read here, because they bind a
    name in the enclosing scope too (§2.7 rule 1's second step).

    The checker reads a FILE, not a scope: it cannot know which binding is in
    scope at which point, so it takes the union of the file's bindings. That
    union is the safe direction — a name it takes for bound is one it
    declines to treat as a module qualifier, which leaves the finding it
    reports today rather than inventing one.
    """
    names = set(always_available) | set(declared) | set(locals)
    for line in source.split("\n"):
        code = STRING_RE.sub('""', line.split("//")[0])
        names.update(m.group(1) for m in FIELD_RE.finditer(code))
        names.update(m.group(1) for m in MEMBER_DECL_RE.finditer(code)
                     if m.group(1))
    return names


def reserved_declarations(source):
    """Declaration-position identifiers that are unconditionally reserved."""
    found = set()
    for line in source.split("\n"):
        code = STRING_RE.sub('""', line.split("//")[0])
        # `where T: class` is a constraint, not a declaration: in
        # `extension Array<T> where T: class public method Any()` the word after
        # it is the member's modifier, not a declared name.
        code = re.sub(r':\s*class\b', ':', code)
        for rx in DECL_RES:
            for m in rx.finditer(code):
                if m.group(1) in RESERVED:
                    found.add(m.group(1))
        for group in PARAM_LIST_RE.findall(code):
            for part in group.split(","):
                m = PARAM_RE.match(part)
                if m and m.group(1) in RESERVED:
                    found.add(m.group(1))
    return sorted(found)


def generic_call_names(code):
    """Names used as a generic METHOD call: `Name<…>(`.

    The angle-bracket span may itself hold a nested generic
    (`F<Array<int>>(a)`), so the span is scanned with a depth counter: a
    pattern that stops at the first `>` cannot see the `(` that makes the
    shape a call, and it then reports the method's OWN name as an invented
    type (case s14_1_0010). The `new` exclusion stays in the caller — a
    generic TYPE is constructed with `new`, and that is a type use."""
    names = set()
    for m in re.finditer(r'(?<![.\w])([A-Z]\w*)\s*<', code):
        depth = 1
        i = m.end()
        while i < len(code) and depth:
            if code[i] == '<':
                depth += 1
            elif code[i] == '>' and code[i - 1] != '-':
                # `->` is a function type's arrow (`F<() -> int>(x)`), not a
                # closing angle bracket.
                depth -= 1
            i += 1
        if depth:
            continue
        j = i
        while j < len(code) and code[j].isspace():
            j += 1
        if j < len(code) and code[j] == '(':
            names.add(m.group(1))
    return names


def always_available_names(index, module_of_type):
    """The names §2.3 makes available without an import.

    The documented types that need no import are the always-available names
    (spec §2.3, v0.361): the documented types that no import-requiring
    module declares, plus the primitive type names and the language's own.
    The types that DO live in such a module are the ones the difference
    between this set and the whole index is made of.

    The gate resolves every case against this set, so a self-test that
    resolves against a WIDER set exercises a language the gate never runs,
    and can be green while the gate is red (issue #10703)."""
    return ((set(index) - set(module_of_type)) | PRIMITIVES | LANGUAGE)


def check_source(source, index, module_of_type=None, always_available=None):
    own_types = declared_in(source)
    # A local or parameter the case declares under a documented type's name
    # (`using var Path := new StringBuilder();`) shadows that type (§2.7), so
    # `Path.Insert(...)` is a member of the local's value, not of `Path`.
    own_values = locals_declared_in(source)
    module_of_type = module_of_type or {}
    if always_available is None:
        # The documented types that need no import are the always-available
        # names (spec §2.3); the caller passes the set so that the corpus
        # computes it once rather than once per case. A caller that passes
        # NO module map gets the default set — every documented type, which
        # is WIDER than the gate's set by the documented types that need an
        # import (#10703). The gate's own set is `always_available_names(
        # index, module_of_type)` with the real module map.
        always_available = always_available_names(index, module_of_type)
    # A module qualifier (`System.Exception`, `System.Threading.Task`) is not a
    # type name: §2.3 v0.338 reaches an always-available type "by its module's
    # qualified name". Strip the qualifier, longest module first, and check the
    # type it qualifies.
    # The auto-imported modules are §2.3's table rows; the rest come from the
    # module index.
    qualifiers = sorted(set(module_of_type.values()) |
                        {"System", "System.Text",
                         "System.Collections.Generic",
                         "System.Collections.Linq"},
                        key=len, reverse=True)
    # The source's OWN module qualifies its own declarations (spec §2.7 rule
    # 2, v0.361: "match the longest dotted prefix of the chain against an
    # imported module's full name (or the current module's)") — but rule 2 is
    # reached only where rule 1 resolved NOTHING: the rule's word is
    # "Otherwise", and rule 1 resolves the head as a bare name first. The own
    # module's name is therefore a qualifier only where its head is not bound:
    # a local, a member of the enclosing type, a declaration of the module, or
    # an always-available name (spec §2.3) takes the chain first.
    # The corpus's own §2.7 cases say so: a module named `Math` leaves the
    # always-available `System.Math` to rule 1 (s2_7_9729), and a nested type
    # named like the module is found first (s2_7_9726).
    own = own_module(source)
    own_qualifier = None
    if own:
        # Rule 1 resolves the LEFTMOST segment, so that is the segment whose
        # binding decides: `module A.B.C;` names ONE module (§2.1), and a head
        # `A` that resolves as a bare name shadows the whole dotted prefix.
        if own.split(".")[0] not in bound_bare_names(source,
                                                      always_available,
                                                      own_types, own_values):
            own_qualifier = own
    known_types = own_types | PRIMITIVES | LANGUAGE | set(index)
    known_members = UNIVERSAL_MEMBERS | members_declared_in(source)
    unknown_types = set()
    unknown_members = set()
    for line in source.split("\n"):
        code = line.split("//")[0]
        # A string literal holds prose and format specifiers (`{v:F2}`), not
        # type names; a module or import line holds a dotted module path.
        code = STRING_RE.sub('""', code)
        if re.match(r'\s*(module|import)\b', code):
            continue
        if own_qualifier:
            # The own module's qualifier is the HEAD of a chain, so it cannot
            # follow a dot: `foo.ModX.Bar` is a member read, not a
            # qualification. The WHOLE dotted name is matched, so `A.B.C.` is
            # stripped and `A.B.` (a different module) is not.
            code = re.sub(r'(?<![.\w])' + re.escape(own_qualifier)
                          + r'\.(?=[A-Z])', '', code)
        for mod in qualifiers:
            code = re.sub(r'\b' + re.escape(mod) + r'\.(?=[A-Z])', '', code)
        generic_calls = generic_call_names(code)
        for rx in TYPE_POSITION_RES:
            for m in rx.finditer(code):
                name = m.group(1)
                if name in known_types:
                    continue
                # `method Describe<T>(…)` declares a generic METHOD; the name
                # before the angle brackets is the member, not a type.
                if re.search(r'\b(?:method|property|class|record|interface|'
                             r'choice|enum)\s+' + re.escape(name) + r'\b', code):
                    continue
                # `Classify<int>(x)` is a generic method CALL; `new Array<int>()`
                # and a bare `Array<int>` annotation are types. The call shape
                # is read with a depth counter, so a NESTED type argument
                # (`F<Array<int>>(a)`) is still a call.
                if name in generic_calls \
                        and not re.search(r'\bnew\s+' + re.escape(name), code):
                    continue
                unknown_types.add(name)
        for m in STATIC_USE_RE.finditer(code):
            owner, member = m.group(1), m.group(2)
            if owner in index and index[owner] \
                    and owner not in own_types \
                    and owner not in own_values \
                    and member not in index[owner] \
                    and member not in known_members:
                unknown_members.add(owner + "." + member)
    return sorted(unknown_types), sorted(unknown_members)


def main(argv, base_dir=None):
    base = base_dir or os.path.dirname(os.path.abspath(__file__))
    repo = os.path.dirname(os.path.dirname(os.path.dirname(base)))
    ap = argparse.ArgumentParser(prog="names.py")
    ap.add_argument("--docs", default=os.path.join(repo, "docs"))
    ap.add_argument("--case", default="")
    ap.add_argument("--strict", action="store_true",
                    help="exit 1 when anything is reported")
    args = ap.parse_args(argv)

    index = build_index(args.docs)
    module_of_type = build_module_index(args.docs)
    # The documented types that need no import are the always-available names
    # (spec §2.3): rule 1 finds one of them before rule 2's module qualifier
    # is consulted, so a module named after one of them is not a qualifier.
    always_available = always_available_names(index, module_of_type)
    cases_dir = os.path.join(base, "cases")
    expects, sections, diagnostics = {}, {}, {}
    manifest = os.path.join(base, "manifest.tsv")
    if os.path.exists(manifest):
        for row in corpus.read_manifest(manifest):
            expects[row["case-id"]] = row["expect"]
            sections[row["case-id"]] = row["section"]
            diagnostics[row["case-id"]] = row["check"]
    findings = 0
    for name in sorted(os.listdir(cases_dir)):
        if not name.endswith(".bzl"):
            continue
        case_id = name[:-len(".bzl")]
        if args.case and args.case not in case_id:
            continue
        with open(os.path.join(cases_dir, name), encoding="utf-8") as f:
            source = corpus.strip_header(f.read())
        types, members = check_source(source, index, module_of_type,
                                      always_available)
        imports = [] if sections.get(case_id) in IMPORT_RULE_SECTIONS \
            else missing_imports(source, module_of_type)
        # A reject case may be ABOUT declaring a reserved name; only a case that
        # expects to compile has a problem here.
        reserved = [] if expects.get(case_id) == "reject" \
            else reserved_declarations(source)
        # …and a reject case may be about an unresolvable NAME, in which case the
        # unknown type is the rule under test rather than an invented API. The
        # signature is tight: the case rejects, and its `diagnostic:` — which the
        # contract requires to be the rule's own wording — names that identifier.
        if expects.get(case_id) == "reject":
            frag = diagnostics.get(case_id, "")
            # The diagnostic quotes the name in backticks (`Foo`).
            named = set(re.findall(r'[A-Za-z_]\w*', frag))
            types = [t for t in types if t not in named]
            # The same holds for an undeclared MEMBER (`Environment.Newline`
            # where only `NewLine` is declared): the member is the rule under
            # test when the reject diagnostic names it. The manifest's check
            # column is case-folded, so compare case-insensitively.
            named_ci = {n.lower() for n in named}
            members = [m for m in members
                       if m.rsplit(".", 1)[-1].lower() not in named_ci]
        if types or members or reserved or imports:
            findings += 1
            print(case_id)
            if types:
                print("  unknown type:   " + ", ".join(types))
            if members:
                print("  unknown member: " + ", ".join(members))
            if reserved:
                print("  reserved name:  " + ", ".join(reserved))
            if imports:
                print("  missing import: " + ", ".join(
                    "{} (import {};)".format(n, m) for n, m in imports))
    print("\n{} documented types indexed, {} of them behind an explicit "
          "import; {} cases with findings"
          .format(len(index), len(module_of_type), findings))
    return 1 if (args.strict and findings) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
