"""conformance.py — the spec-example conformance harness, ported from
run_conformance.sh (#3010 gate-infra migration; per Plan-A 5.1).

WHAT THIS DOES
  For each non-`skip` case in manifest.tsv:
    - classify the fragment by a content heuristic and wrap it in the standard
      module/class/Main harness (or compile it as a library / as-is program),
    - compile it under a MemoryMax/swap=0 cgroup cage with a 30 s timeout,
    - check the manifest expectation: `error` ⇒ must compile-fail;
      `compiles` ⇒ no crash/signal; `run:X` ⇒ stdout first line; `rc:N` ⇒ exit.
  Exit code 70 (runtime unhandled-exception) is acceptable for `compiles`;
  >=128 / 139 / 134 is a crash/signal ⇒ FAIL.

WHY PYTHON
  The bash harness had no unit tests and — the load-bearing gap, per Plan-A 5.1
  — NO `PASS>0` guard: if the manifest loop read nothing (manifest moved/empty,
  or every case `skip`), then PASS=0, FAIL=0 ⇒ exit 0, a SILENT GREEN over a run
  that validated nothing. main() now FAILS LOUD when PASS==0. The wrap
  heuristics, crash classification, and expectation evaluation are pure
  functions of the source/exit text, so they are unit-tested directly
  (test_conformance.py); the subprocess cage is the only non-pure seam and is
  injectable via the `run` callable.

MEMORY DISCIPLINE
  Every bezelc call AND every compiled-program run is caged at MemoryMax=4G,
  no swap, under `timeout 30`. The cage is a per-worker cgroup inside ONE
  delegated scope in bezel-heavy.slice per run (see "The per-case cage" below);
  one corpus run at a time machine-wide.

Stdlib only (subprocess/tempfile/re/csv); no pytest, no new deps (#3010).
"""

import fcntl
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

# -----------------------------------------------------------------------
# Wrap modes (mirror run_conformance.sh wrap_fragment's emitted mode strings)
# -----------------------------------------------------------------------
WRAP_AS_IS_PROGRAM = "as-is-program"  # has `module` + `method Main` → run as-is
WRAP_AS_IS_LIB = "as-is-lib"          # has `module`, no Main → compile as library
WRAP_LIB = "lib"                      # wrapped with `module Conf;`, compile -c
WRAP_STMT = "stmt"                    # wrapped as Main-body statements

# Per-case compile/run timeout (seconds), inside the cage. per the bash harness
# comment block.
CASE_TIMEOUT_S = 30

# -----------------------------------------------------------------------
# The per-case cage: MemoryMax=4G, no swap, `timeout CASE_TIMEOUT_S`, around
# every bezelc invocation and every compiled-program run (#3010 memory
# discipline).
#
# Where it lives (2026-10-03 desktop freeze). It used to be one
# `systemd-run --user --scope` per call with no Slice=, which (a) put every
# case in app.slice, the interactive desktop's own CPU group, uncapped and
# outside both the bezel slices and the jobserver, and (b) created ~2k
# transient units per corpus run (1.7M over one 12-day uptime), backlogging
# the systemd user manager that also runs the desktop session. With a few
# 12-job runs overlapping, the desktop stayed unusable for 30 minutes.
#
# Now a run re-execs itself into ONE delegated scope in bezel-heavy.slice
# (enter_run_cage, called by the entry points) and holds the machine-wide
# corpus lock. Each concurrent worker reuses its own child cgroup carrying the
# same 4G / no-swap limits, and anything a case leaves behind is killed via
# cgroup.kill. Without a delegated scope (a caller that never entered one, or
# delegation unavailable) each call falls back to its own scope, still in
# bezel-heavy.slice, never app.slice.
# -----------------------------------------------------------------------
_CAGE_SLICE = "bezel-heavy.slice"
_CASE_LIMITS = (("memory.max", "4G"), ("memory.swap.max", "0"))
_CAGE_ARGV = ["systemd-run", "--user", "--scope", "-q",
              "-p", "Slice=" + _CAGE_SLICE,
              "-p", "MemoryMax=4G", "-p", "MemorySwapMax=0",
              "--", "timeout", str(CASE_TIMEOUT_S)]
# The whole run's scope: a ceiling over all workers together.
_RUN_SCOPE_ARGV = ["systemd-run", "--user", "--scope", "-q",
                   "-p", "Slice=" + _CAGE_SLICE, "-p", "Delegate=yes",
                   "-p", "MemoryMax=10G", "-p", "MemorySwapMax=0", "--"]
_IN_RUN_CAGE_ENV = "BEZEL_CONFORMANCE_RUN_CAGE"
_RUN_LOCK_PATH = os.environ.get("BEZEL_CORPUS_LOCK",
                                "/var/tmp/bezel-scratch/corpus-run.lock")
# The case enters its worker cgroup, then execs timeout. A failed entry exits
# 125 with _ENTER_FAILED in its output, and caged_run raises on it: a
# nonzero rc from a case that never ran would otherwise vacuously pass every
# `reject` row.
_ENTER_FAILED = "conformance cage: cannot enter"
_ENTER_SH = ('echo $$ > "$0" || { echo "' + _ENTER_FAILED + ' $0" >&2;'
             ' exit 125; }; exec "$@"')


class _WorkerPool:
    """Reusable per-worker child cgroups of the delegated run scope."""

    def __init__(self, root):
        self._root = root
        self._free = []
        self._made = 0
        self._lock = threading.Lock()

    @staticmethod
    def setup(root):
        # cgroup v2 "no internal processes": the run's own process moves into
        # a leaf before controllers can be enabled for the worker children.
        # Writing a pid to cgroup.procs moves the whole thread group.
        os.mkdir(os.path.join(root, "main"))
        _write(os.path.join(root, "main", "cgroup.procs"), str(os.getpid()))
        _write(os.path.join(root, "cgroup.subtree_control"), "+memory +pids")
        return _WorkerPool(root)

    def acquire(self):
        with self._lock:
            if self._free:
                return self._free.pop()
            self._made += 1
            path = os.path.join(self._root, "w%d" % self._made)
        os.mkdir(path)
        for knob, value in _CASE_LIMITS:
            _write(os.path.join(path, knob), value)
        return path

    def release(self, path):
        # Kill whatever the case left running (a backgrounded child outlives
        # `timeout`); a reused worker must start empty.
        try:
            if _read(os.path.join(path, "cgroup.procs")).strip():
                _write(os.path.join(path, "cgroup.kill"), "1")
                deadline = time.monotonic() + 5
                while "populated 1" in _read(os.path.join(path,
                                                          "cgroup.events")):
                    if time.monotonic() > deadline:
                        return  # still dying: retire it rather than reuse it
                    time.sleep(0.01)
        except OSError:
            return  # cannot verify it is empty: retire it rather than reuse it
        with self._lock:
            self._free.append(path)


def _write(path, text):
    with open(path, "w") as f:
        f.write(text)


def _read(path):
    with open(path) as f:
        return f.read()


_pool = None
_pool_init_lock = threading.Lock()
_pool_tried = False


def _worker_pool():
    """The delegated-scope pool, or None (fall back to a scope per call)."""
    global _pool, _pool_tried
    with _pool_init_lock:
        if _pool_tried:
            return _pool
        _pool_tried = True
        if os.environ.get(_IN_RUN_CAGE_ENV) != str(os.getpid()):
            return None
        try:
            rel = [l[3:] for l in _read("/proc/self/cgroup").splitlines()
                   if l.startswith("0::")][0].strip()
            _pool = _WorkerPool.setup("/sys/fs/cgroup" + rel)
        except (OSError, IndexError) as e:
            print("conformance cage: no delegated cgroup (%s); falling back to "
                  "one scope per case" % e, file=sys.stderr)
        return _pool


def enter_run_cage(script, argv):
    """Entry-point prologue: re-exec `script argv` inside one delegated scope in
    bezel-heavy.slice (unless already there), then take the machine-wide corpus
    lock. Without systemd-run it returns and every call cages itself."""
    if os.environ.get(_IN_RUN_CAGE_ENV) != str(os.getpid()) \
            and shutil.which("systemd-run"):
        # `systemd-run --scope` execs the command itself, so the pid is kept:
        # the marker names exactly this process, never a child that inherits it.
        os.environ[_IN_RUN_CAGE_ENV] = str(os.getpid())
        sys.stdout.flush()
        sys.stderr.flush()
        os.execvp("systemd-run", _RUN_SCOPE_ARGV +
                  [sys.executable, os.path.abspath(script)] + list(argv))
    os.makedirs(os.path.dirname(_RUN_LOCK_PATH), exist_ok=True)
    fd = os.open(_RUN_LOCK_PATH, os.O_RDWR | os.O_CREAT, 0o644)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        print("conformance: another corpus run holds %s; waiting"
              % _RUN_LOCK_PATH, file=sys.stderr, flush=True)
        fcntl.flock(fd, fcntl.LOCK_EX)
    # fd stays open (and locked) until the process exits.

# -----------------------------------------------------------------------
# Wrap heuristic — PURE function of the source text.
# Mirrors run_conformance.sh wrap_fragment()'s grep cascade.
# -----------------------------------------------------------------------

# Step 1: already-declared module (grep -qE over the whole body).
_MODULE_RE = re.compile(r'^\s*module\s+\w', re.MULTILINE)
_MAIN_RE = re.compile(r'\bmethod\s+Main\b')

# `first_nonblank`: the first line matching `^[[:space:]]*[^[:space:]/]` — the
# first non-blank line that does not start with `/` (a comment leader). grep -m1.
_FNS_LINE_RE = re.compile(r'^[ \t]*[^ \t/]')

# Steps 2-6: applied to the first-nonblank line. Translations of the bash EREs.
# v0.247 corpus regeneration: `choice` joined the type-declaration alternation,
# and TypeAliasDecl (`type X := T;`) / ExternBlock (`extern "lib" ... end;`)
# gained lib-wrap dispatch — all three are TopDecls per spec Appendix A.1, but
# the original cascade predates their appearance as fragment-leading forms in
# the docs, so such fragments fell through to the stmt wrap and could never
# compile.
# v0.242 (#3052): `closed` joined A.3's `Modifier` production as the dedicated
# spelling of the retired `sealed abstract` pair, and the docs' §11.7 worked
# example leads with `public closed class Shape`. Without it here the cascade
# fell through to the stmt wrap and the fragment could never compile.
_TYPE_DECL_RE = re.compile(
    r'^\s*(?:(?:public|private|internal)\s+)?'
    r'(?:(?:sealed|abstract|closed|static)\s+)*'
    r'(?:class|record|enum|interface|choice)\s+\w')
# Visibility prefix admitted since the v0.247 regeneration: §26.1 defaults
# extensions to internal, so the docs' fragments now spell `public extension`.
_EXT_RE = re.compile(r'^\s*(?:(?:public|private|internal)\s+)?extension\b')
_TYPEALIAS_RE = re.compile(r'^\s*type\s+\w')
_EXTERN_BLOCK_RE = re.compile(r'^\s*extern\b')
_IMPORT_RE = re.compile(r'^\s*import\s+')
_METHOD_RE = re.compile(
    r'^\s*(?:(?:public|private|internal|protected)\s+)?'
    r'(?:(?:static|virtual|override|abstract|async|pure)\s+)*'
    r'(?:method|property|constructor|destructor)\s+')
_FIELD_RE = re.compile(
    r'^\s*(?:(?:public|private|internal)\s+)?'
    r'(?:(?:owned|readonly|static)\s+)?_?\w+\s*:\s*\w')


def first_nonblank_line(code):
    """The first non-blank, non-`/`-leading line, mirroring
    `grep -m1 -E '^[[:space:]]*[^[:space:]/]'`. None when no line qualifies
    (the bash then falls through every first-nonblank check to the default)."""
    for line in code.splitlines():
        if _FNS_LINE_RE.match(line):
            return line
    return None


def _indent_four(code):
    """Replicate `sed 's/^/    /'`: prepend four spaces to every line. sed
    treats a trailing newline as a line terminator (no phantom final empty
    line), so one trailing newline is stripped and re-added. The compiler does
    not care about a trailing newline; matching sed keeps the wrapped source
    byte-close to the bash harness for the equivalence proof."""
    trailing_nl = code.endswith("\n")
    body = code[:-1] if trailing_nl else code
    indented = "\n".join("    " + line for line in body.split("\n"))
    return indented + ("\n" if trailing_nl else "")


# -----------------------------------------------------------------------
# Synthesized `Main` signature.
#
# The stmt/mixed wraps put the block's statements in a synthesized `Main`. A
# block whose statements contain a top-level `await` — the docs' §30 async
# fragments — then fails on "`await` is valid only inside an `async` method or
# `async` lambda", which is a property of the SCAFFOLDING, not of the document:
# spec §33.2 (v0.306) admits `public static async method Main(): Task` as one of
# the four accepted entry-point signatures. Promoting the synthesized signature
# when, and only when, the body needs it is therefore enclosing scaffolding in
# exactly the sense wrap_mixed already is: no token of the document is added,
# rewritten, reordered, or dropped. Measured on this corpus: 25 cases carry the
# await-outside-async diagnostic and every one of them loses it under the
# promotion.
#
# `await` is detected as a whole word not preceded by `.` (so `x.await` — not
# Bezel, but possible in a doc's prose-ish block — does not trigger) and not
# inside a line comment. A false positive is harmless: an `async` Main with no
# `await` is well-formed (§30.1 does not require one), so the promotion can only
# add capability.
# -----------------------------------------------------------------------

_AWAIT_RE = re.compile(r'(?<![\w.])await(?![\w])')


def _strip_line_comments(code):
    """Drop `//` tails so a mention of `await` in a comment does not promote the
    signature. Naive w.r.t. `//` inside a string literal, which would only ever
    cost a harmless promotion (see above)."""
    return "\n".join(re.sub(r'//.*$', '', line) for line in code.splitlines())


def needs_async_main(body):
    """True when the synthesized `Main` must be `async` to hold `body`."""
    return bool(_AWAIT_RE.search(_strip_line_comments(body)))


def main_header(body, indent="  "):
    """The synthesized `Main` declaration line for a statement body, per §33.2's
    accepted signatures."""
    if needs_async_main(body):
        return indent + "public static async method Main(): Task\n"
    return indent + "public static method Main()\n"


# -----------------------------------------------------------------------
# The instance-body variant of the statement wrap.
#
# WHY: §2.7's *Enclosing-type members* rule admits a bare reference to an
# enclosing type's member, but under the static-context restriction — a static
# body has no `this`. So a bare name naming an INSTANCE member is a compile
# error in a static body, and legal in an instance one. env.bzl's `//@ member`
# entries are the enclosing-type members a fragment assumes; when one of them is
# an instance field, splicing it beside a fragment whose statements the stmt wrap
# has placed in `static method Main` produces a program §2.7 rejects — the
# harness's own scaffolding, not the document's block, was what made it ill
# formed. Measured: `codegen_0070` (spec §7.4) and `guide2_0003` (Guide 2 §1),
# the same `var local := _field; … Use(local);` fragment from three documents.
#
# So when a case opts into an INSTANCE member, the statements move into a
# synthesized INSTANCE method beside `Main`, which constructs a `W` and calls it
# — the same shape the documents write them in, and the same entry point the
# program had before. Enclosing scaffolding in exactly the sense `main_header`
# and `wrap_mixed` already are: no token of the document is added, rewritten,
# reordered, or dropped.
#
# `RunFragment` is the instance method's name. It is spelled with a collision
# check, not by taste: `Run` is ALREADY an env.bzl entry (`//@ member Run`,
# spec §22.13), and `Main` is the entry point. `RunFragment` appears nowhere in
# cases/, env.bzl, or preamble.bzl.
#
# The invocation spelling is copied from a PASSING lit row,
# `tests/lit/arrow_body_declared_unit_return_no_degrade_note_3434.bzl` (its
# RUN line asserts `NODIAG` — no error, no warning): a static `Main` that binds
# `using var c := new Counter();` and calls an instance method on it, `c.Once();`.
# -----------------------------------------------------------------------

ENV_INSTANCE_BODY_METHOD = "RunFragment"


def instance_method_header(body, indent="  "):
    """The synthesized INSTANCE method that carries a statement body which must
    reach an instance member by bare name. Mirrors main_header's §33.2 promotion:
    a body containing a top-level `await` needs an `async` method."""
    if needs_async_main(body):
        return indent + "public async method %s(): Task\n" % ENV_INSTANCE_BODY_METHOD
    return indent + "public method %s()\n" % ENV_INSTANCE_BODY_METHOD


def instance_main_call(body):
    """The synthesized `Main` body that constructs a `W` and calls the instance
    method on it. `await`ed exactly when the method it calls is `async`."""
    if needs_async_main(body):
        return ("    using var w := new W();\n"
                "    await w.%s();\n" % ENV_INSTANCE_BODY_METHOD)
    return ("    using var w := new W();\n"
            "    w.%s();\n" % ENV_INSTANCE_BODY_METHOD)


def stmt_body(body, instance_body=False):
    """The method scaffolding that carries a statement body: by default the
    synthesized `static method Main()`; with `instance_body` set, an instance
    method holding the statements beside a `Main` that constructs a `W` and
    calls it. In both shapes the method carrying the statements is emitted
    BEFORE any other method, so `splice_env`'s `local` anchor lands the ambient
    locals beside the statements that read them."""
    if not instance_body:
        # An empty body indents to four spaces, which would replace the blank
        # line the pre-§2.7 template emitted; skip it so a case with no
        # statement group wraps byte-identically to before.
        return (main_header(body) + (_indent_four(body) if body else "")
                + "\n  end Main;\n")
    return (instance_method_header(body) + _indent_four(body)
            + "\n  end %s;\n" % ENV_INSTANCE_BODY_METHOD
            + "\n" + main_header(body) + instance_main_call(body)
            + "  end Main;\n")


def classify_wrap(code, instance_body=False):
    """Return (wrap_mode, wrapped_src) for a fragment body. A pure translation
    of run_conformance.sh wrap_fragment()'s heuristic cascade; the wrapped_src
    concatenations mirror the bash printf/cat templates exactly.

    `instance_body` is the §2.7 flag from `stmt_body`: set when the case's env
    binds an instance member, so the statement wrap hosts the fragment's
    statements in an instance method rather than a static one. It is consulted
    only by the statement wrap — every other mode puts the block inside a type
    or leaves the document's own scaffolding alone."""
    fn = first_nonblank_line(code)

    # 1. Already has a module declaration?
    if _MODULE_RE.search(code):
        if _MAIN_RE.search(code):
            return WRAP_AS_IS_PROGRAM, code
        return WRAP_AS_IS_LIB, code

    # 2. Type declaration at module level → wrap as library.
    if fn is not None and _TYPE_DECL_RE.match(fn):
        return WRAP_LIB, "module Conf;\n\n" + code

    # 3. Extension block at module scope (§26.x) → wrap as library.
    if fn is not None and _EXT_RE.match(fn):
        return WRAP_LIB, "module Conf;\n\n" + code

    # 3b. Type alias / extern block at module scope (TopDecls per spec
    # Appendix A.1) → wrap as library. Added at the v0.247 regeneration.
    if fn is not None and (_TYPEALIAS_RE.match(fn) or _EXTERN_BLOCK_RE.match(fn)):
        return WRAP_LIB, "module Conf;\n\n" + code

    # 4. Import statement → hoist the leading import block and dispatch on the
    # remainder (v0.247 regeneration). The original template appended an empty
    # `class W`, which only compiles when everything after the imports is a
    # declaration; an import-led fragment whose remainder is STATEMENTS (the
    # docs' LINQ examples) then leaves them stranded at module level. Splitting
    # lets the remainder take whichever wrap it needs, with the imports re-homed
    # directly after the module line (SourceFile ::= ModuleDecl Import* TopDecl*,
    # spec A.1).
    if fn is not None and _IMPORT_RE.match(fn):
        lines = code.splitlines(keepends=True)
        i = 0
        while i < len(lines) and (
                _IMPORT_RE.match(lines[i]) or not lines[i].strip()
                or lines[i].lstrip().startswith("//")):
            i += 1
        lead, rest = "".join(lines[:i]), "".join(lines[i:])
        if not lead.endswith("\n"):
            lead += "\n"
        if not rest.strip():
            return (WRAP_STMT,
                    "module Conf;\n" + code
                    + "\nclass W\n  public static method Main() end Main;\nend W;\n")
        mode, wrapped_rest = classify_wrap(rest, instance_body)
        # insert the import block right after the synthesized module line
        rl = wrapped_rest.splitlines(keepends=True)
        for j, line in enumerate(rl):
            if _MODULE_RE.match(line):
                wrapped = "".join(rl[:j + 1]) + lead + "".join(rl[j + 1:])
                break
        else:
            wrapped = lead + wrapped_rest
        return mode, wrapped

    # 5. Method/property/ctor/dtor declaration → wrap inside a class, library.
    if fn is not None and _METHOD_RE.match(fn):
        return WRAP_LIB, "module Conf;\nclass W\n" + code + "\nend W;\n"

    # 6. Field declaration → wrap inside a class (with a Main), library.
    if fn is not None and _FIELD_RE.match(fn):
        return (WRAP_LIB,
                "module Conf;\nclass W\n" + code
                + "\n  public static method Main() end Main;\nend W;\n")

    # 7. Default: treat as statements in Main — or, when the case's env binds an
    # instance member, in a synthesized instance method (§2.7; see stmt_body).
    return (WRAP_STMT,
            "module Conf;\nclass W\n" + stmt_body(code, instance_body)
            + "end W;\n")


# -----------------------------------------------------------------------
# The composite ("mixed") wrap — opt-in via the manifest note `wrap:mixed`.
#
# WHY: classify_wrap dispatches the WHOLE block on its FIRST line, so a block
# that mixes top-level declarations with top-level statements (the docs'
# standard "here is the type, here is a call on it, here is what it resolves
# to" shape) can never compile: whichever wrap the first line picks strands the
# other half. The v0.247 corpus regeneration recorded exactly that as skip
# rule R7 — `skip:mixed`, "no single wrap can hold both" — for 36 cases, and
# #683 found the same thing for extension blocks.
#
# One wrap CAN hold both, because SourceFile ::= ModuleDecl Import* TopDecl*
# (spec Appendix A.1) admits declarations and a class beside each other: sort
# the block's top-level items into imports / module declarations / class
# members / statements, and emit
#
#     module Conf;  <imports>  <module decls>
#     class W  <members>  public static method Main()  <statements>  end Main;
#     end W;
#
# This adds only ENCLOSING scaffolding. No token inside the block is rewritten,
# reordered within its group, or dropped — the corpus's value is that it runs
# the documents verbatim, so a case is never made to compile by editing what
# the document says.
#
# Item boundaries use the column-0 invariant the docs' fenced blocks hold to: a
# top-level item starts in column 0 and its body is indented. A column-0
# continuation keyword (`end`/`else`/`elif`/`catch`/`finally`) belongs to the
# item in progress, and an absorbed `end` closes it.
# -----------------------------------------------------------------------

_COL0_RE = re.compile(r'^\S')
_ITEM_CONT_RE = re.compile(r'^(?:end\b|else\b|elif\b|catch\b|finally\b)')
_ITEM_END_RE = re.compile(r'^end\b')

_ITEM_MODDECL_RE = re.compile(
    r'^\s*(?:(?:public|private|internal)\s+)?'
    r'(?:(?:sealed|abstract|closed|static)\s+)*'
    r'(?:class|record|enum|interface|choice|extension|type|extern)\b')
_ITEM_MEMBER_RE = re.compile(
    r'^\s*(?:(?:public|private|internal|protected)\s+)?'
    r'(?:(?:static|virtual|override|abstract|async|pure|sealed|readonly|owned'
    r'|scoped)\s+)*'
    r'(?:method|property|constructor|destructor|const)\s+')
_ITEM_FIELD_RE = re.compile(
    r'^\s*(?:public|private|internal|protected)\s+'
    r'(?:(?:owned|readonly|static|scoped)\s+)*_?\w+\s*:\s*\S')
# A CLASS declaration — the kind of top-level item a member declaration ahead
# of it in the same doc block belongs to (see `member_owner_class`). A record,
# an enum, an interface, a choice, an extension, a type alias and an extern
# block are module declarations too, but a member cannot live in any of them,
# so only `class` can own one.
_ITEM_CLASS_RE = re.compile(
    r'^\s*(?:(?:public|private|internal)\s+)?'
    r'(?:(?:sealed|abstract|closed|static)\s+)*'
    r'class\b')


def _is_lead_in(lines):
    """True when everything accumulated so far is blank or a `//` comment — a
    lead-in that belongs to the item it precedes, not an item of its own.
    Without this a doc comment above a declaration would be split off and, being
    codeless, sorted into the statement group: legal, but it would tear the
    document's own annotation away from what it annotates."""
    for line in lines:
        s = line.strip()
        if s and not s.startswith("//"):
            return False
    return True


def split_top_level_items(code):
    """Split a doc block into its top-level items, preserving text exactly.
    ''.join(split_top_level_items(code)) == code."""
    lines = code.splitlines(keepends=True)
    items = []
    cur = []
    for line in lines:
        if not cur or not line.strip() or not _COL0_RE.match(line):
            cur.append(line)
            continue
        if _ITEM_CONT_RE.match(line):
            cur.append(line)
            if _ITEM_END_RE.match(line):
                items.append("".join(cur))
                cur = []
            continue
        if _is_lead_in(cur):
            cur.append(line)
            continue
        items.append("".join(cur))
        cur = [line]
    if cur:
        items.append("".join(cur))
    return items


def item_head_line(item):
    """The item's first non-blank, non-comment line, or '' when it has none.
    The line every top-level-item judgement below is made on."""
    for line in item.splitlines():
        s = line.strip()
        if s and not s.startswith("//"):
            return line
    return ""


def classify_top_level_item(item):
    """'import' | 'moddecl' | 'member' | 'stmt' for one top-level item. Judged
    on the item's first non-blank, non-comment line (comments and blank lines
    ride along with the item they precede)."""
    head = item_head_line(item)
    if not head.strip():
        return "stmt"
    if _IMPORT_RE.match(head):
        return "import"
    if _ITEM_MODDECL_RE.match(head):
        return "moddecl"
    if _ITEM_MEMBER_RE.match(head) or _ITEM_FIELD_RE.match(head):
        return "member"
    return "stmt"


def member_owner_class(items, kinds, member_index):
    """The index of the top-level item that OWNS the member declaration at
    `member_index` — the first CLASS declaration that FOLLOWS it in the same
    doc block and closes with its own `end`. -1 when there is none.

    WHY: a member declaration written at the top level of a doc block is
    written as a member of the class the block goes on to declare. spec §12.4's
    sealing example is exactly that shape —

        public sealed override method Speak(): string => "Woof!";
        public sealed class Bulldog: Dog
          // ...
        end Bulldog;

    — the `sealed override` is Bulldog's member: it seals the `Speak` that
    `Dog` declares (which overrides `Animal`'s virtual `Speak`). The mixed
    wrap used to sort such a member into the synthesized `class W`, which has
    NO base, and §12.1 refuses an `override` that matches no virtual member an
    ancestor declares — so the case failed on the harness's own scaffolding
    rather than on the document. The member has to land in the class the
    document declares, where the ancestor it names is in scope.

    Only a CLASS can own a member (a record, an enum, an interface, a choice,
    an extension, a type alias and an extern block are module declarations
    too, and a member cannot live in any of them), and only a class that
    closes with its own `end` can host one."""
    for j in range(member_index + 1, len(items)):
        if kinds[j] != "moddecl":
            continue
        if not _ITEM_CLASS_RE.match(item_head_line(items[j])):
            continue
        if _class_close_index(items[j]) < 0:
            continue  # a class with no closing `end` cannot host a member
        return j
    return -1


def _class_close_index(class_item):
    """The index of the line that closes `class_item` — its own column-0 `end`
    — or -1 when the item has none. The LAST such line is the class's own: a
    nested declaration inside the body is indented, so its `end` is too."""
    idx = -1
    for i, line in enumerate(class_item.splitlines(keepends=True)):
        if _ITEM_END_RE.match(line):
            idx = i
    return idx


def splice_member_into_class(class_item, member_item):
    """`class_item` with `member_item` spliced into its body, immediately
    before the class's own closing `end`.

    The member's bytes are untouched: it is moved, whole, and nothing inside
    it is rewritten, re-indented or dropped — the same discipline the mixed
    wrap keeps for the block's own text."""
    lines = class_item.splitlines(keepends=True)
    idx = _class_close_index(class_item)
    return "".join(lines[:idx]) + member_item + "".join(lines[idx:])


def wrap_mixed(code, instance_body=False):
    """The composite wrap. Always yields a `Main`, so the case is an executable
    program (WRAP_STMT) and its run phase is checked like any other.

    `instance_body` carries the same §2.7 flag as classify_wrap: the statement
    group goes into an instance method beside `Main` when the case's env binds
    an instance member, OR when the case declares its OWN instance member and
    bare-calls it (see `member_group_binds_instance_member`). The `member` group
    is unaffected — it is already inside `class W`, where an instance member is
    in scope for an instance method."""
    items = split_top_level_items(code)
    kinds = [classify_top_level_item(item) for item in items]
    # A member declaration that a class declaration FOLLOWS in the same block
    # belongs to that class (`member_owner_class`): it is moved into the
    # class's body, because the synthesized `class W` has no base and so cannot
    # hold an `override` (spec §12.1).
    owner = {}
    for i, kind in enumerate(kinds):
        if kind != "member":
            continue
        j = member_owner_class(items, kinds, i)
        if j >= 0:
            owner.setdefault(j, []).append(i)
    moved = set(m for ms in owner.values() for m in ms)
    groups = {"import": [], "moddecl": [], "member": [], "stmt": []}
    for i, (item, kind) in enumerate(zip(items, kinds)):
        if i in moved:
            continue
        text = item
        for m in owner.get(i, []):
            text = splice_member_into_class(text, items[m])
        groups[kind].append(text)
    stmts = "".join(groups["stmt"])
    # §2.7 bites on the case's OWN `member` group exactly as on an env member: a
    # fragment that declares an instance method and then calls it by bare name
    # puts that call in the synthesized static `Main`, which has no `this` to
    # reach through. The statements move to the instance carrier instead.
    instance_body = (instance_body
                     or member_group_binds_instance_member(groups["member"], stmts))
    # An empty statement group leaves nothing in the static body for §2.7 to
    # object to (spec_0059/spec_0166 are property DECLARATIONS — their
    # instance-field reads are already inside an instance property of class W),
    # so the instance carrier would only add scaffolding. Keep the old shape.
    instance_body = instance_body and bool(stmts.strip())
    out = ["module Conf;\n"]
    out += groups["import"]
    out += groups["moddecl"]
    out.append("\nclass W\n")
    out += groups["member"]
    out.append(stmt_body(stmts, instance_body))
    out.append("end W;\n")
    return WRAP_STMT, "".join(out)


# -----------------------------------------------------------------------
# Ambient bindings — env.bzl, opt-in per case via the note `env:a,b,c`.
#
# WHY: the corpus's largest skip class by far is `skip:incomplete-fragment`
# (176 rows at the v0.247 regeneration). Measured against this tree's bezelc,
# 160 of those 176 fail on an UNBOUND NAME — a prose-context local or helper
# the surrounding text assumes and the block does not declare. The wrap is not
# the problem; the fragment is a sentence with a pronoun in it.
#
# preamble.bzl already establishes the answer for illustrative *types*
# ("Many spec example fragments reference illustrative helper TYPES that the
# surrounding prose assumes exist … without defining them in the fragment").
# env.bzl is the same mechanism one level down, for the values and members
# those fragments assume, with two disciplines that keep it honest:
#
#   1. Each entry is opted into BY NAME, per case. Nothing is ambient by
#      default, so a reader sees exactly which assumption each row was granted.
#   2. Each entry's type must be FORCED BY THE FRAGMENT'S OWN TEXT (or stated
#      in the prose), and env.bzl records that derivation beside the entry.
#      Choosing a binding by trying spellings until the compiler stops
#      complaining is circular, and worse than circular here: it measures
#      accept-anything holes rather than conformance. That is not hypothetical
#      — an auto-solver written to size this bucket "solved" cases by binding
#      called names to `int` (#3153, a call on a non-callable compiles and is
#      dropped) and by binding `?.` receivers to `int` (#3155, `?.` never
#      resolves its member). Both are filed; neither is a binding.
#
# An entry whose anchor is missing FAILS the case loudly. A silently-unapplied
# ambient would make its row pass for a reason nobody chose.
# -----------------------------------------------------------------------

ENV_LOCAL = "local"      # a statement at the top of the Main body
ENV_MEMBER = "member"    # a member of the synthesized class W
ENV_TYPE = "type"        # a top-level declaration beside the module's others

_ENV_HEADER_RE = re.compile(r'^//@\s+(local|member|type)\s+(\S+)\s*$')
# Matches both synthesized `Main` spellings — the plain one and the §33.2
# `async … : Task` promotion (see main_header). A `local` env binding anchors on
# whichever one the wrap emitted; before the promotion existed this regex saw
# only the plain form, and an async-promoted case would have failed `env-error`.
#
# The second alternative is the instance carrier method of `stmt_body`'s §2.7
# variant, with the same two spellings. A `local` must bind in the method that
# HOLDS THE FRAGMENT'S STATEMENTS, which under that variant is `RunFragment`,
# not `Main`. `stmt_body` emits the carrier before `Main`, and `splice_env`
# splices at the FIRST match, so listing both here puts the locals in the
# carrier without any ordering assumption inside splice_env.
_ENV_MAIN_ANCHOR_RE = re.compile(
    r'^(\s*)public static (?:async )?method Main\(\)(?:\s*:\s*Task)?\s*$'
    r'|^(\s*)public (?:async )?method %s\(\)(?:\s*:\s*Task)?\s*$'
    % re.escape(ENV_INSTANCE_BODY_METHOD))
_ENV_CLASS_ANCHOR_RE = re.compile(r'^class W\s*$')

# A `member` entry is an INSTANCE member unless its declaration carries the
# `static` modifier. `env.bzl` declares both under the same `//@ member` kind:
# `Use` is `private static method Use(x: string) end Use;` while `_field` is
# `private _field: string? := null;`. Both are read by the same kind of modifier
# prefix (`_ITEM_MEMBER_RE` / `_ITEM_FIELD_RE`), so one regex over the
# visibility+modifier run classifies both declaration forms, and the `static`
# token anywhere in that run is the discriminator.
_ENV_STATIC_MEMBER_RE = re.compile(
    r'^\s*(?:(?:public|private|internal|protected)\s+)?'
    r'(?:(?:static|virtual|override|abstract|async|pure|sealed|readonly|owned'
    r'|scoped)\s+)*static\s+')


def env_binds_instance_member(names, entries):
    """True when any of the named `member` entries declares an INSTANCE member of
    the synthesized class — the §2.7 condition that forces the statement wrap
    into an instance body. `local` and `type` entries are excluded: a local is a
    statement in the carrier itself, and a type is a module-level declaration."""
    for n in names:
        if n not in entries:
            continue  # splice_env raises EnvError for it; not this predicate's job
        kind, body = entries[n]
        if kind != ENV_MEMBER:
            continue
        for line in body.splitlines():
            s = line.strip()
            if not s or s.startswith("//"):
                continue  # the derivation prose is not the declaration
            if not _ENV_STATIC_MEMBER_RE.match(line):
                return True
            break  # this entry IS static; a later one may still be an instance
    return False


# The same §2.7 question asked of the fragment's OWN `member` group rather than
# of env.bzl. `_MEMBER_DECL_NAME_RE` captures the DECLARED NAME off a member or
# field head (`_ITEM_MEMBER_RE` / `_ITEM_FIELD_RE` already discriminate the two
# declaration forms); `_ENV_STATIC_MEMBER_RE` is reused verbatim as the
# instance-vs-static discriminator, so a `static` method declared by the fragment
# is excluded on exactly the terms env.bzl entries are.
_MEMBER_DECL_NAME_RE = re.compile(
    r'^\s*(?:(?:public|private|internal|protected)\s+)?'
    r'(?:(?:static|virtual|override|abstract|async|pure|sealed|readonly|owned'
    r'|scoped)\s+)*'
    r'(?:method|property)\s+(\w+)')
_ITEM_FIELD_NAME_RE = re.compile(
    r'^\s*(?:public|private|internal|protected)\s+'
    r'(?:(?:owned|readonly|static|scoped)\s+)*(_?\w+)\s*:\s*\S')


def member_group_binds_instance_member(member_items, stmts):
    """True when the fragment's OWN `member` group declares an instance member
    that its `stmt` group then reaches by BARE NAME — the §2.7 condition that
    forces those statements into an instance body (see stmt_body), the same
    condition `env_binds_instance_member` asks of env.bzl.

    WHY a second predicate, and why it needs the name. spec_0139 declares
    `public method Log(...)` in its own member group and calls `Log(...)` from
    its statements; `wrap:mixed` put those calls in the synthesized
    `static method Main`, and §2.7 rejects them — the harness's scaffolding, not
    the document's block, was what made the program ill formed. No `env:` entry
    is involved, so the env predicate could not see it (and `//@ member Log`
    would collide with the fragment's own declaration in `class W`).

    The DECLARATION alone does not decide this — the CALL does. A fragment may
    legitimately declare an instance member and never mention it from a
    statement, and moving those statements into an instance carrier would add
    scaffolding to a row that already passes: `codegen_0081` declares
    `public method WithValue(...)` and its statements only do
    `var p := new Port(8080); var opt: Port? := null;`. So the predicate tests
    the reference, not the declaration. A `static` member is excluded both ways
    (`_ENV_STATIC_MEMBER_RE`): a static body reaches a static member by bare name
    without a `this`, so `spec_0116`'s `private static method Classify` must not
    trigger it.

    A member group that declares a TYPE never reaches here: `classify_top_level_item`
    sorts `class`/`record`/`enum`/`interface`/`choice`/`extension`/`type`/`extern`
    heads into `moddecl`, ahead of the member test, so `public record Port`
    (codegen_0081) is a module-level declaration and not an enclosing-type member
    at all. The `(?<![\\w.])` guard keeps a qualified `w.Log(...)` from counting as
    the bare name §2.7 is about."""
    if not stmts.strip():
        return False  # nothing lands in the static body; nothing for §2.7 to reject
    body = _strip_line_comments(stmts)
    for item in member_items:
        head = item_head_line(item)
        if not head.strip():
            continue
        m = (_MEMBER_DECL_NAME_RE.match(head)
             or _ITEM_FIELD_NAME_RE.match(head))
        if not m:
            continue  # a constructor/destructor/const head names no callable member
        if _ENV_STATIC_MEMBER_RE.match(head):
            continue  # static: reachable from a static body by bare name
        if re.search(r'(?<![\w.])%s(?![\w])' % re.escape(m.group(1)), body):
            return True
    return False


class EnvError(Exception):
    """An env entry could not be applied — an unknown name or a missing anchor.
    Raised rather than swallowed: see the module comment above."""


def parse_env(text):
    """Parse env.bzl into {name: (kind, text)}. Entries are introduced by a
    `//@ <kind> <name>` header line and run to the next header or EOF; the
    prose between the header and the code is the derivation record and rides
    along into the emitted source as comments."""
    entries = {}
    name = kind = None
    body = []
    for line in (text or "").splitlines(keepends=True):
        m = _ENV_HEADER_RE.match(line.rstrip("\n"))
        if m:
            if name is not None:
                entries[name] = (kind, "".join(body))
            kind, name = m.group(1), m.group(2)
            body = []
            continue
        if name is not None:
            body.append(line)
    if name is not None:
        entries[name] = (kind, "".join(body))
    return entries


def env_names(notes):
    """The ordered, de-duplicated env entry names a manifest note asks for."""
    out = []
    for token in note_tokens(notes):
        if not token.startswith("env:"):
            continue
        for n in token[len("env:"):].split(","):
            n = n.strip()
            if n and n not in out:
                out.append(n)
    return sorted(out)


def splice_env(wrapped_src, names, entries):
    """Insert the named ambient bindings at their anchors. `type` entries go
    beside the module's other top-level declarations (after the module line and
    any imports, per `SourceFile ::= ModuleDecl Import* TopDecl*`, spec Appendix
    A.1), `member` entries directly inside `class W`, and `local` entries at the
    top of the `Main` body, ahead of the fragment's own statements."""
    by_kind = {ENV_TYPE: [], ENV_MEMBER: [], ENV_LOCAL: []}
    for n in names:
        if n not in entries:
            raise EnvError("no env entry named `%s`" % n)
        kind, body = entries[n]
        by_kind[kind].append(body)

    if by_kind[ENV_TYPE]:
        wrapped_src = splice_preamble(wrapped_src, "".join(by_kind[ENV_TYPE]))

    lines = wrapped_src.splitlines(keepends=True)
    out = []
    placed = {ENV_MEMBER: not by_kind[ENV_MEMBER], ENV_LOCAL: not by_kind[ENV_LOCAL]}
    for line in lines:
        out.append(line)
        if not placed[ENV_MEMBER] and _ENV_CLASS_ANCHOR_RE.match(line.rstrip("\n")):
            out.extend(by_kind[ENV_MEMBER])
            placed[ENV_MEMBER] = True
            continue
        m = _ENV_MAIN_ANCHOR_RE.match(line.rstrip("\n"))
        if not placed[ENV_LOCAL] and m:
            out.extend(_indent_four(b) for b in by_kind[ENV_LOCAL])
            placed[ENV_LOCAL] = True
    for kind, ok in placed.items():
        if not ok:
            raise EnvError(
                "no anchor for the `%s` env entries in the wrapped source "
                "(a `%s` binding needs the mixed wrap, which always emits "
                "`class W` and a `Main`)"
                % (kind, kind))
    return "".join(out)


# -----------------------------------------------------------------------
# Manifest `notes` is a `;`-separated token list. Tokens the harness acts on:
#   preamble    — splice preamble.bzl (existing behaviour)
#   wrap:mixed  — use wrap_mixed instead of the classify_wrap cascade
#   env:a,b,c   — splice these env.bzl ambient bindings
# Any other token (`chained:1`, a skip rationale, free prose) is provenance
# only. Exact-token matching keeps prose that merely CONTAINS a keyword — e.g.
# `name-collides-with-preamble (Shape/…)` — from switching behaviour on.
# -----------------------------------------------------------------------

def note_tokens(notes):
    return {t.strip() for t in (notes or "").split(";") if t.strip()}


# -----------------------------------------------------------------------
# Preamble splice — for notes=preamble cases. Mirrors the awk splice.
# -----------------------------------------------------------------------

_SPLICE_MODULE_LINE_RE = re.compile(r'^[ \t]*module[ \t]')


_SPLICE_IMPORT_LINE_RE = re.compile(r'^[ \t]*import[ \t]')


def splice_preamble(wrapped_src, preamble_text):
    """Insert preamble_text after the first `module ...` line AND any imports
    that immediately follow it (SourceFile ::= ModuleDecl Import* TopDecl*,
    spec Appendix A.1 — a declaration spliced between the module line and an
    import would make the import ill-placed). Derived from the awk splice in
    run_conformance.sh for `notes=preamble` cases; the import hop was added at
    the v0.247 regeneration. awk's `getline` + `print` line-terminates every
    preamble line, so a missing trailing newline on the preamble file is
    supplied here."""
    pad = preamble_text if preamble_text.endswith("\n") else preamble_text + "\n"
    lines = wrapped_src.splitlines(keepends=True)
    out = []
    i = 0
    spliced = False
    while i < len(lines):
        out.append(lines[i])
        if not spliced and _SPLICE_MODULE_LINE_RE.match(lines[i]):
            # hop over the contiguous import block (blank lines included)
            j = i + 1
            while j < len(lines) and (
                    _SPLICE_IMPORT_LINE_RE.match(lines[j])
                    or not lines[j].strip()):
                out.append(lines[j])
                j += 1
            out.append(pad)
            spliced = True
            i = j
            continue
        i += 1
    return "".join(out)


# -----------------------------------------------------------------------
# Crash classification + run-expectation evaluation — PURE.
# -----------------------------------------------------------------------

def is_crash(rc):
    r"""per run_conformance.sh: SIGSEGV/SIGABRT/etc. surface as either
    128+signal (shell $? form, e.g. 139 for SIGSEGV) or negative -N
    (Python subprocess.run on Unix, e.g. -11 for SIGSEGV). Exit 70 is the
    runtime unhandled-exception code and is NOT a crash."""
    return rc < 0 or rc >= 128 or rc in (134, 139)


def _first_line(text):
    """`cat | tr -d '\\r' | head -1`: first line of text with all CR stripped."""
    no_cr = text.replace("\r", "")
    nl = no_cr.find("\n")
    return no_cr if nl < 0 else no_cr[:nl]


def _snippet(log, cut_chars, head_bytes, strip_dir=None):
    """`head -c N | tr '\\n' ' ' | cut -c1-M`: a flat one-line preview of the
    compile log. ASCII diagnostics only — byte vs char slicing coincides.

    A bezelc diagnostic opens with the absolute path of the file it compiled,
    and `cut_chars`/`head_bytes` budget characters over the WHOLE line, path
    included — so the surviving message length is a function of how deep the
    checkout happens to live, and a deep enough one truncates the message to
    nothing (#4556). `strip_dir`, when given, is the directory the compiled
    file lived in (the case corpus's `cases/`, or a doc-example run's per-run
    tmpdir); its prefix (plus the path separator) is removed from the raw log
    BEFORE the head/cut budget is spent, so the budget goes to the diagnostic
    rather than to wherever the caller's checkout happens to be — the case id
    is already the report's own first column, so the path carries no
    information the report lacks."""
    text = log or ""
    if strip_dir:
        text = text.replace(str(strip_dir).rstrip(os.sep) + os.sep, "")
    flat = text[:head_bytes].replace("\n", " ")
    return flat[:cut_chars]


def evaluate_run(expectation, run_rc, run_stdout):
    """Evaluate a stmt/program case's RUN phase against its expectation. Pure.
    Returns (passed, kind, detail): passed is True/False; for a failure `kind`
    is the bracketed category and `detail` the text after it; for a pass both
    are empty. Mirrors run_conformance.sh's run-phase decision tree."""
    crash = is_crash(run_rc)
    if expectation == "compiles":
        if crash:
            return False, "crash/signal", "exit code {}".format(run_rc)
        return True, "", ""
    if expectation.startswith("run:"):
        expected = expectation[len("run:"):]
        actual = _first_line(run_stdout)
        if actual == expected:
            return True, "", ""
        return False, "wrong-result", "expected='{}' got='{}'".format(expected, actual)
    m = re.match(r'^rc:(\d+)$', expectation)
    if m:
        expected_rc = int(m.group(1))
        if run_rc == expected_rc:
            return True, "", ""
        return False, "wrong-result", "expected exit {} got {}".format(expected_rc, run_rc)
    # Unknown expectation — pass iff it ran without crashing.
    if crash:
        return False, "crash/signal", "exit code {}".format(run_rc)
    return True, "", ""


# -----------------------------------------------------------------------
# Manifest reading — faithful TSV split (no quote processing, like bash read).
# -----------------------------------------------------------------------

def read_manifest(path):
    """Read manifest.tsv into a list of case dicts. Splits on TAB with no quote
    handling (mirrors `IFS=$'\\t' read -r ...`); skips the `case-id` header row
    and blank lines. Fields shorter than 6 are padded so `notes` is always
    present (empty when the manifest omits it)."""
    rows = []
    with open(path, encoding="utf-8") as f:
        for raw in f:
            line = raw.rstrip("\n").rstrip("\r")
            if line == "":
                continue
            fields = line.split("\t")
            if fields[0] == "case-id":
                continue
            while len(fields) < 6:
                fields.append("")
            rows.append({
                "case_id": fields[0], "doc": fields[1], "section": fields[2],
                "cls": fields[3], "expectation": fields[4], "notes": fields[5],
            })
    return rows


# -----------------------------------------------------------------------
# The caged subprocess seam.
# -----------------------------------------------------------------------

def caged_run(cmd, cwd=None):
    """Run cmd in the 4G/no-swap per-case cage + `timeout`, merging
    stderr into stdout. Returns (rc, combined_text). timeout's exit is 124.
    This is the ONLY non-pure seam in a case run; run_case accepts it via the
    `run` parameter so tests inject a fake and never touch bezelc/systemd."""
    # stdin is /dev/null, not inherited: a case program that reads console
    # input must see end-of-input, or its verdict becomes a property of the
    # machine the gate runs on (a TTY blocks to the shard ceiling; a pipe
    # feeds it data the case never asked for).
    pool = _worker_pool()
    worker = pool.acquire() if pool else None
    if worker:
        argv = ["sh", "-c", _ENTER_SH, os.path.join(worker, "cgroup.procs"),
                "timeout", str(CASE_TIMEOUT_S)] + list(cmd)
    else:
        argv = _CAGE_ARGV + list(cmd)
    try:
        proc = subprocess.run(argv, cwd=cwd,
                              stdin=subprocess.DEVNULL,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    finally:
        if worker:
            pool.release(worker)
    text = proc.stdout.decode("utf-8", errors="replace")
    if worker and proc.returncode == 125 and _ENTER_FAILED in text:
        raise RuntimeError(text.strip())
    return proc.returncode, text


# -----------------------------------------------------------------------
# Run one case. `run` is injectable (production: caged_run; tests: a fake).
# Returns (status, kind, detail) — see evaluate_run for the shape.
# -----------------------------------------------------------------------

def run_case(case, bezelc, cases_dir, tmpdir, preamble_text, run=caged_run,
             env_entries=None):
    case_id = case["case_id"]
    src_path = os.path.join(cases_dir, case_id + ".bzl")
    if not os.path.isfile(src_path):
        return "FAIL", "compile-error", "source file missing"

    with open(src_path, encoding="utf-8") as f:
        code = f.read()

    tokens = note_tokens(case.get("notes"))
    names = env_names(case.get("notes"))
    # §2.7: a bare name reaching an enclosing type's INSTANCE member is a compile
    # error in a static body. When the case's env binds one, the statement wrap
    # hosts the fragment in an instance method instead (see stmt_body).
    instance_body = env_binds_instance_member(names, env_entries or {})
    if "wrap:mixed" in tokens:
        wrap_mode, wrapped = wrap_mixed(code, instance_body)
    else:
        wrap_mode, wrapped = classify_wrap(code, instance_body)
    if "preamble" in tokens and preamble_text is not None:
        wrapped = splice_preamble(wrapped, preamble_text)
    if names:
        try:
            wrapped = splice_env(wrapped, names, env_entries or {})
        except EnvError as e:
            return "FAIL", "env-error", str(e)

    wrap_file = os.path.join(tmpdir, case_id + "_wrapped.bzl")
    with open(wrap_file, "w", encoding="utf-8") as f:
        f.write(wrapped)

    out_exe = os.path.join(tmpdir, case_id + "_out")
    flags = ["-c", "-o", out_exe] if wrap_mode in (WRAP_LIB, WRAP_AS_IS_LIB) \
        else ["-o", out_exe]

    compile_rc, compile_log = run([bezelc] + flags + [wrap_file])

    # timeout check FIRST (before the error-class branch), as in the bash.
    if compile_rc == 124:
        return "FAIL", "timeout", "compile timed out"

    if case["cls"] == "error":
        if compile_rc != 0:
            return "PASS", "", ""
        snippet = _snippet(compile_log, 80, 120, strip_dir=tmpdir)
        return "FAIL", "missing-diagnostic", "compiled without error: " + snippet

    if compile_rc != 0:
        snippet = _snippet(compile_log, 120, 200, strip_dir=tmpdir)
        return "FAIL", "compile-error", snippet

    if wrap_mode in (WRAP_LIB, WRAP_AS_IS_LIB):
        # Library mode: compile success is the whole check. (The bash prints a
        # distinct "[lib-only; no run check]" suffix when the expectation was
        # neither compiles nor n/a; reproduce it for output parity.)
        if case["expectation"] in ("compiles", "n/a"):
            return "PASS", "", ""
        return "PASS", "", "[lib-only; no run check]"

    if not (os.path.exists(out_exe) and os.access(out_exe, os.X_OK)):
        return "PASS", "", "[compiled; no runnable artifact]"

    run_rc, run_log = run([out_exe])
    if run_rc == 124:
        return "FAIL", "timeout", "run timed out"

    passed, kind, detail = evaluate_run(case["expectation"], run_rc, run_log)
    if passed:
        return "PASS", "", ""
    return "FAIL", kind, detail


def _format_line(status, case_id, kind, detail):
    """The per-case print line, matching run_conformance.sh exactly."""
    if status == "PASS":
        return "PASS " + case_id + ((" " + detail) if detail else "")
    return "FAIL " + case_id + " [" + kind + "] " + detail


# -----------------------------------------------------------------------
# CLI main. exit 1 on FAIL>0 AND on PASS==0 (the Plan-A 5.1 silent-green guard).
# -----------------------------------------------------------------------

def _here_dir():
    return os.path.dirname(os.path.abspath(__file__))


def main(argv, base_dir=None, run=caged_run):
    """Run the conformance sweep and print the per-case + summary report.

    `base_dir` (default: this module's directory) locates manifest.tsv, cases/,
    and preamble.bzl; `run` (default: caged_run) is the subprocess seam run_case
    uses. Both are injectable so test_conformance.py can drive a synthetic
    manifest under a fake `run` without touching bezelc/systemd — that is how
    the Plan-A 5.1 PASS>0 silent-green guard is unit-pinned.

    Returns 0 iff every non-skip case passed AND at least one passed; 1
    otherwise (FAIL>0 OR PASS==0)."""
    if len(argv) < 1 or argv[0] in ("-h", "--help"):
        print("Usage: run_conformance.py <bezelc-binary>", file=sys.stderr)
        return 1
    bezelc = argv[0]
    if not os.access(bezelc, os.X_OK):
        print("ERROR: bezelc binary not found or not executable: " + bezelc,
              file=sys.stderr)
        return 1

    here = base_dir or _here_dir()
    cases_dir = os.path.join(here, "cases")
    manifest = os.path.join(here, "manifest.tsv")
    preamble_file = os.path.join(here, "preamble.bzl")
    preamble_text = None
    if os.path.isfile(preamble_file):
        with open(preamble_file, encoding="utf-8") as f:
            preamble_text = f.read()
    env_file = os.path.join(here, "env.bzl")
    env_entries = {}
    if os.path.isfile(env_file):
        with open(env_file, encoding="utf-8") as f:
            env_entries = parse_env(f.read())

    if not os.path.isfile(manifest):
        print("ERROR: manifest not found: " + manifest, file=sys.stderr)
        return 1

    scratch = "/var/tmp/bezel-scratch"
    try:
        os.makedirs(scratch, exist_ok=True)
    except OSError:
        scratch = None  # fall back to the system temp dir below
    tmpdir = tempfile.mkdtemp(
        prefix="conf_run.", dir=(scratch if scratch and os.path.isdir(scratch)
                                 else None))

    counts = {"PASS": 0, "FAIL": 0, "SKIP": 0}
    fail_kinds = {}

    print("=== Conformance sweep ===")
    print("bezelc: " + bezelc)
    print("")

    try:
        for case in read_manifest(manifest):
            if case["cls"] == "skip":
                counts["SKIP"] += 1
                continue
            status, kind, detail = run_case(
                case, bezelc, cases_dir, tmpdir, preamble_text, run=run,
                env_entries=env_entries)
            counts[status] += 1
            if status == "FAIL":
                fail_kinds[kind] = fail_kinds.get(kind, 0) + 1
            print(_format_line(status, case["case_id"], kind, detail))
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)

    print("")
    print("=== Results ===")
    print("PASS:    {}".format(counts["PASS"]))
    print("FAIL:    {}".format(counts["FAIL"]))
    print("SKIP:    {}".format(counts["SKIP"]))
    print("")
    print("Failure breakdown:")
    # Mirror the bash's fixed ordering of failure categories.
    for kind in ("compile-error", "wrong-result", "crash/signal",
                 "missing-diagnostic", "timeout", "env-error"):
        print("  {:20} {}".format(kind + ":", fail_kinds.get(kind, 0)))

    if counts["FAIL"] > 0:
        return 1
    # per Plan-A 5.1: a green over a run that validated NOTHING is not green.
    # If the manifest loop read no passable case (manifest moved/empty, or every
    # case `skip`), FAIL LOUD rather than exit 0 over PASS=0/FAIL=0.
    if counts["PASS"] == 0:
        print("## CONFORMANCE FAILURE: PASS=0 — no case passed. The manifest is "
              "empty, missing, or every case is 'skip'; a green over a run that "
              "validated nothing is NOT green (Plan-A 5.1).", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
