#!/usr/bin/env python3
"""The PROBING half of the semantic claim checker for review_base_leg.git().

Two measurements are made of `scripts/review_base_leg.py`:

  * `measure(path)` - the RAISING SET of `git()`: it calls `git()` once per
    row over 48 `repo` values and 29 ARGUMENT values and records whether the
    call RETURNED or RAISED, and for a raise: the exception class, the
    exception's own message, and the site it came from.

  * `analyze(path)` - the REACHABILITY of a raising shape: it walks the AST,
    finds every call to git() / git_lines() / git_zlines() / certify() /
    top_level_problem(), and classifies every argument position.  A name is
    resolved IN THE SCOPE WHERE IT IS USED, and a REBINDING COUNTS: the
    binding list per scope is ordered by line, and a use resolves against the
    LAST binding of that name that precedes it, then the enclosing scopes (a
    closure), then the module.  (Issue #10384's N-3: the flat, scope-blind
    name set the #10371 fix-forward used reported 0 UNPROVEN on a file in
    which `td = 123` was injected.)

  * `origin_names(path)` - the IDENTIFIERS every non-literal argument
    position depends on.  That is what the docstring's enumeration of the
    argument origins has to NAME, so that the enumeration cannot overstate
    its own coverage.  (Issue #10384's N-4.)

  * `origin_provenance(path)` - the PROVENANCE of each of those
    identifiers: the KIND of value bound to it where it reaches git() (a
    literal in this file, a module constant, an argv string, a git
    command's own output, or a path).  Naming an identifier is not enough:
    a docstring that called a path an "argv string" would satisfy a naming
    check and be wrong.  (Issue #10386's N-B.)

Nothing here uses `assert`: the file is run under PYTHONOPTIMIZE=1 as well as
under the default interpreter, where an `assert` would be stripped and a
check built on one would pass vacuously (issue #10379's lesson).

`sys.dont_write_bytecode` is set before any other import runs, so importing
this module never writes a `__pycache__` entry beside it.
"""

import ast
import importlib.util
import os
import shutil
import subprocess
import sys
import tempfile
import traceback

sys.dont_write_bytecode = True

# The PROVENANCE kinds an origin name can have: the KIND of value bound to
# it where it reaches git().  The docstring's enumeration has to call each
# name the kind the measurement finds, not merely NAME it.  (Issue #10386.)
PROV_LITERAL = 'literal-in-this-file'
PROV_MODULE_CONST = 'module-constant'
PROV_ARGV = 'argv-string'
PROV_GIT_OUTPUT = 'git-output'
PROV_PATH = 'path'

def load(path):
    spec = importlib.util.spec_from_file_location('rbl_under_test', path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


# ---------------------------------------------------------------- the values

class Indexy:
    """An object that is NOT an int but implements __index__."""
    def __init__(self, n):
        self.n = n

    def __index__(self):
        return self.n


class MyInt(int):
    """An int SUBCLASS (not bool)."""


class MyStr(str):
    """A str SUBCLASS."""


class MyBytes(bytes):
    """A bytes SUBCLASS."""


class PathLikeStr:
    """os.PathLike returning a str."""
    def __fspath__(self):
        return '/tmp'


class PathLikeBytes:
    """os.PathLike returning bytes."""
    def __fspath__(self):
        return b'/tmp'


class PathLikeInt:
    """os.PathLike whose __fspath__ returns an INT -- not a path at all."""
    def __fspath__(self):
        return 123


class PathLikeNone:
    """os.PathLike whose __fspath__ returns None."""
    def __fspath__(self):
        return None


class PathLikeRaises:
    """os.PathLike whose __fspath__ itself raises."""
    def __fspath__(self):
        raise RuntimeError('boom from __fspath__')


def build_repo_values(open_dir_fd, open_file_fd):
    """(label, value) rows for the `repo` slot."""
    return [
        # --- ordinary paths (controls) ---
        ('str /tmp', '/tmp'),
        ('str ""', ''),
        ('bytes b"/tmp"', b'/tmp'),
        ('MyStr("/tmp")', MyStr('/tmp')),
        ('MyBytes(b"/tmp")', MyBytes(b'/tmp')),
        ('PathLikeStr()', PathLikeStr()),
        ('PathLikeBytes()', PathLikeBytes()),
        # --- file descriptors ---
        ('int 0 (stdin)', 0),
        ('int 1 (stdout)', 1),
        ('int 2 (stderr)', 2),
        ('int 123 (closed)', 123),
        ('int 9999 (closed)', 9999),
        ('int -1', -1),
        ('bool True', True),
        ('bool False', False),
        ('MyInt(123)', MyInt(123)),
        ('Indexy(123)', Indexy(123)),
        ('Indexy(0)', Indexy(0)),
        ('int OPEN DIRECTORY fd', open_dir_fd),
        ('int OPEN FILE fd', open_file_fd),
        ('MyInt(OPEN DIRECTORY fd)', MyInt(open_dir_fd)),
        ('Indexy(OPEN DIRECTORY fd)', Indexy(open_dir_fd)),
        # --- out-of-range integers: is `int` uniformly "a file descriptor"? ---
        ('int 2**31', 2 ** 31),
        ('int 2**63-1', 2 ** 63 - 1),
        ('int 2**63', 2 ** 63),
        ('int 2**64', 2 ** 64),
        ('int 2**70', 2 ** 70),
        ('int -2**70', -(2 ** 70)),
        ('MyInt(2**70)', MyInt(2 ** 70)),
        ('Indexy(2**70)', Indexy(2 ** 70)),
        # --- neither a path nor a file descriptor ---
        ('None', None),
        ('float 1.5', 1.5),
        ('float 1.0', 1.0),
        ('list []', []),
        ('tuple ()', ()),
        ('dict {}', {}),
        ('set {1}', {1}),
        ('complex 1j', 1j),
        ('bytearray', bytearray(b'/tmp')),
        ('memoryview', memoryview(b'/tmp')),
        ('object()', object()),
        ('PathLikeInt()', PathLikeInt()),
        ('PathLikeNone()', PathLikeNone()),
        ('PathLikeRaises()', PathLikeRaises()),
        # --- the two exclusions the previous lanes measured ---
        ('str with NUL byte', '/tmp/plain\x00x'),
        ('surrogate str', '/tmp/\udcff'),
        ('bytes with NUL byte', b'/tmp/plain\x00x'),
        # NB: `\udcff` is NOT a valid escape in a bytes literal (SyntaxWarning in
        # 3.15, an error later), so the bytes twin is the RAW byte that
        # surrogateescape DECODES such a str from.
        ('raw non-UTF-8 byte', b'/tmp/\xff'),
    ]


def build_arg_values():
    """(label, value) rows for the ARGUMENT slot."""
    return [
        ('str "rev-parse"', 'rev-parse'),
        ('bytes b"ls-files"', b'ls-files'),
        ('MyStr("rev-parse")', MyStr('rev-parse')),
        ('MyBytes(b"ls-files")', MyBytes(b'ls-files')),
        ('PathLikeStr()', PathLikeStr()),
        ('PathLikeBytes()', PathLikeBytes()),
        ('PathLikeInt()', PathLikeInt()),
        ('PathLikeNone()', PathLikeNone()),
        ('PathLikeRaises()', PathLikeRaises()),
        ('int 123', 123),
        ('int 0', 0),
        ('bool True', True),
        ('bool False', False),
        ('MyInt(123)', MyInt(123)),
        ('Indexy(123)', Indexy(123)),
        ('float 1.5', 1.5),
        ('None', None),
        ('list []', []),
        ('tuple ()', ()),
        ('dict {}', {}),
        ('set {1}', {1}),
        ('complex 1j', 1j),
        ('bytearray', bytearray(b'ls-files')),
        ('memoryview', memoryview(b'ls-files')),
        ('object()', object()),
        # --- the NUL-byte shape and its neighbours ---
        ('str with NUL byte', 'ls-fi\x00les'),
        ('bytes with NUL byte', b'ls-fi\x00les'),
        ('surrogate str', 'ls-\udcffiles'),
        ('raw non-UTF-8 byte', b'ls-\xffiles'),
    ]


def origin_of(tb):
    """Which of the three call sites raised, from the traceback's frames."""
    frames = traceback.extract_tb(tb)
    where = []
    for fr in frames:
        base = os.path.basename(fr.filename)
        if base in ('genericpath.py', 'posixpath.py', 'ntpath.py'):
            where.append('os.path(%s:%d)' % (base, fr.lineno))
        elif base == 'subprocess.py':
            where.append('subprocess.py:%d' % fr.lineno)
        elif base == 'os.py':
            where.append('os.py:%d' % fr.lineno)
    return where[-1] if where else (frames[-1].filename if frames else '?')


def try_call(mod, repo, args):
    """-> dict(kind='returned'|'raised', ...)."""
    try:
        rc, out = mod.git(repo, *args)
    except BaseException as exc:  # noqa: BLE001 -- the point is to catch them all
        return {
            'kind': 'raised',
            'exc_type': type(exc).__name__,
            'exc_msg': str(exc),
            'origin': origin_of(exc.__traceback__),
        }
    return {'kind': 'returned', 'rc': rc, 'out': out}


def measure(path):
    """Measure the raising set of git() in the module at `path`.

    The battery needs a REAL DIRECTORY to hand to `git()` as the working
    directory, and a file inside it, so that an open-directory file
    descriptor is a row.  Both live in a TEMPORARY directory that is removed
    again: the measurement must not depend on, or leave anything in, another
    lane's scratch tree.
    """
    mod = load(path)
    real_dir = tempfile.mkdtemp(prefix='rbl-claimcheck-')
    probe_file = os.path.join(real_dir, 'a-file')
    with open(probe_file, 'w') as f:
        f.write('not a directory\n')

    open_dir_fd = os.open(real_dir, os.O_RDONLY | os.O_DIRECTORY)
    open_file_fd = os.open(probe_file, os.O_RDONLY)
    try:
        repo_rows = []
        for label, val in build_repo_values(open_dir_fd, open_file_fd):
            r = try_call(mod, val, ('rev-parse', '--git-dir'))
            r['slot'] = 'repo'
            r['label'] = label
            r['valtype'] = type(val).__name__
            repo_rows.append(r)
        arg_rows = []
        for label, val in build_arg_values():
            r = try_call(mod, real_dir, (val,))
            r['slot'] = 'arg'
            r['label'] = label
            r['valtype'] = type(val).__name__
            arg_rows.append(r)
    finally:
        os.close(open_dir_fd)
        os.close(open_file_fd)
        shutil.rmtree(real_dir, ignore_errors=True)
    return mod, repo_rows, arg_rows


def shape_key(row):
    """The docstring's taxonomy: slot x exception class x raising site."""
    return (row['slot'], row['exc_type'], row['origin'].split('(')[0])


def summarise(rows):
    """-> {shape_key: [labels]} for the raising rows only."""
    shapes = {}
    for r in rows:
        if r['kind'] != 'raised':
            continue
        shapes.setdefault(shape_key(r), []).append(r['label'])
    return shapes


def is_subprocess_text_stdout_strip(node):
    """`<subprocess.run(...)>.stdout.strip()` -> str."""
    if not (isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute)
            and node.func.attr == 'strip'):
        return False
    inner = node.func.value
    if not (isinstance(inner, ast.Attribute) and inner.attr == 'stdout'):
        return False
    call = inner.value
    return (isinstance(call, ast.Call)
            and isinstance(call.func, ast.Attribute)
            and call.func.attr == 'run')


def target_names(node):
    """Every Name bound by an assignment target."""
    out = []
    for n in ast.walk(node):
        if isinstance(n, ast.Name):
            out.append(n.id)
    return out


def _is_os_path(node):
    """`os` or `os.path` - the module the PATH_FUNCS live in."""
    if isinstance(node, ast.Name) and node.id == 'os':
        return True
    return (isinstance(node, ast.Attribute) and node.attr == 'path'
            and isinstance(node.value, ast.Name) and node.value.id == 'os')


class Binding(object):
    __slots__ = ('name', 'line', 'kind', 'value')

    def __init__(self, name, line, kind, value):
        self.name = name
        self.line = line
        self.kind = kind
        self.value = value


class Scope(object):
    """One lexical scope: the module, a function, a lambda or a comprehension."""

    def __init__(self, kind, node, parent):
        self.kind = kind
        self.node = node
        self.parent = parent
        self.bindings = []
        self.globals = set()
        self.nonlocals = set()
        self.params = []          # positional parameter names, in order
        self.vararg = None
        self.kwarg = None

    def bind(self, name, line, kind, value):
        self.bindings.append(Binding(name, line, kind, value))

    def lookup(self, name, line):
        """The binding of `name` in effect at `line` (the LAST one before it)."""
        best = None
        for b in self.bindings:
            if b.name != name:
                continue
            if b.line is None or b.line >= line:
                continue          # not yet in effect at this point
            if best is None or b.line >= best.line:
                best = b
        return best


class Analyzer(object):
    def __init__(self, tree):
        self.tree = tree
        self.scopes = {}          # id(node) -> Scope
        self.call_scope = {}      # id(Call) -> Scope
        self.call_nodes = {}      # name -> [Call]
        self.funcs = {}           # name -> Scope (the function's own scope)
        self.module = Scope('module', tree, None)
        self.scopes[id(tree)] = self.module
        self._walk_body(tree.body, self.module)

    # ------------------------------------------------------------ collection
    def _walk_body(self, body, scope):
        for stmt in body:
            self._walk_stmt(stmt, scope)

    def _walk_stmt(self, st, scope):
        if isinstance(st, (ast.FunctionDef, ast.AsyncFunctionDef)):
            scope.bind(st.name, st.lineno, 'def', None)
            for d in st.decorator_list:
                self._walk_expr(d, scope)
            for d in st.args.defaults:
                self._walk_expr(d, scope)
            for d in st.args.kw_defaults:
                if d is not None:
                    self._walk_expr(d, scope)
            new = Scope('function', st, scope)
            self.scopes[id(st)] = new
            self.funcs.setdefault(st.name, new)
            for a in (list(st.args.posonlyargs) + list(st.args.args)):
                new.bind(a.arg, -1, 'param', None)
                new.params.append(a.arg)
            if st.args.vararg:
                new.bind(st.args.vararg.arg, -1, 'vararg', None)
                new.vararg = st.args.vararg.arg
            if st.args.kwarg:
                new.bind(st.args.kwarg.arg, -1, 'kwarg', None)
                new.kwarg = st.args.kwarg.arg
            self._walk_body(st.body, new)
            return
        if isinstance(st, ast.ClassDef):
            scope.bind(st.name, st.lineno, 'def', None)
            for d in st.decorator_list:
                self._walk_expr(d, scope)
            self._walk_body(st.body, scope)
            return
        if isinstance(st, ast.Global):
            scope.globals.update(st.names)
            return
        if isinstance(st, ast.Nonlocal):
            scope.nonlocals.update(st.names)
            return
        if isinstance(st, ast.Assign):
            for t in st.targets:
                for n in target_names(t):
                    scope.bind(n, st.lineno, 'assign', st.value)
            self._walk_expr(st.value, scope)
            return
        if isinstance(st, ast.AnnAssign):
            for n in target_names(st.target):
                scope.bind(n, st.lineno, 'assign', st.value)
            if st.value is not None:
                self._walk_expr(st.value, scope)
            return
        if isinstance(st, ast.AugAssign):
            for n in target_names(st.target):
                scope.bind(n, st.lineno, 'augassign', None)
            self._walk_expr(st.value, scope)
            return
        if isinstance(st, (ast.With, ast.AsyncWith)):
            for item in st.items:
                self._walk_expr(item.context_expr, scope)
                if item.optional_vars is not None:
                    for n in target_names(item.optional_vars):
                        scope.bind(n, st.lineno, 'with', item.context_expr)
            self._walk_body(st.body, scope)
            return
        if isinstance(st, (ast.For, ast.AsyncFor)):
            for n in target_names(st.target):
                scope.bind(n, st.lineno, 'for', None)
            self._walk_expr(st.iter, scope)
            self._walk_body(st.body, scope)
            self._walk_body(st.orelse, scope)
            return
        if isinstance(st, (ast.Import, ast.ImportFrom)):
            for a in st.names:
                scope.bind(a.asname or a.name.split('.')[0], st.lineno,
                           'import', None)
            return
        if isinstance(st, ast.Try):
            self._walk_body(st.body, scope)
            for h in st.handlers:
                if h.name:
                    scope.bind(h.name, st.lineno, 'except', None)
                self._walk_body(h.body, scope)
            self._walk_body(st.orelse, scope)
            self._walk_body(st.finalbody, scope)
            return
        for child in ast.iter_child_nodes(st):
            if isinstance(child, ast.stmt):
                self._walk_stmt(child, scope)
            else:
                self._walk_expr(child, scope)

    def _walk_expr(self, e, scope):
        if isinstance(e, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)):
            self._walk_stmt(e, scope)
            return
        if isinstance(e, ast.Lambda):
            new = Scope('function', e, scope)
            self.scopes[id(e)] = new
            for a in (list(e.args.posonlyargs) + list(e.args.args)):
                new.bind(a.arg, -1, 'param', None)
                new.params.append(a.arg)
            if e.args.vararg:
                new.bind(e.args.vararg.arg, -1, 'vararg', None)
                new.vararg = e.args.vararg.arg
            self._walk_expr(e.body, new)
            return
        if isinstance(e, (ast.ListComp, ast.SetComp, ast.GeneratorExp,
                          ast.DictComp)):
            new = Scope('function', e, scope)
            self.scopes[id(e)] = new
            for gen in e.generators:
                for n in target_names(gen.target):
                    new.bind(n, getattr(gen, 'lineno', 0), 'comprehension',
                             None)
            for gen in e.generators:
                self._walk_expr(gen.iter, new)
                for c in gen.ifs:
                    self._walk_expr(c, new)
            if isinstance(e, ast.DictComp):
                self._walk_expr(e.key, new)
                self._walk_expr(e.value, new)
            else:
                self._walk_expr(e.elt, new)
            return
        if isinstance(e, ast.Call):
            self.call_scope[id(e)] = scope
            f = e.func
            name = f.id if isinstance(f, ast.Name) else (
                f.attr if isinstance(f, ast.Attribute) else None)
            if name:
                self.call_nodes.setdefault(name, []).append(e)
            self._walk_expr(e.func, scope)
            for a in e.args:
                self._walk_expr(a, scope)
            for kw in e.keywords:
                self._walk_expr(kw.value, scope)
            return
        for child in ast.iter_child_nodes(e):
            self._walk_expr(child, scope)

    # ---------------------------------------------------------- resolution
    def resolve_name(self, name, scope, line, seen=()):
        """-> (kind, detail).  SCOPED: the binding in effect at `line`."""
        key = (id(scope), name, line)
        if key in seen:
            return 'UNPROVEN', 'recursive binding for %s' % name
        seen = seen + (key,)
        s = scope
        while s is not None:
            if name in s.globals:
                s = self.module
            elif name in s.nonlocals and s.parent is not None:
                s = s.parent
                continue
            b = s.lookup(name, line)
            if b is not None:
                return self.classify_binding(b, s, seen)
            s = s.parent
        return 'UNPROVEN', ('name %s is not bound to a proven str in any '
                            'enclosing scope' % name)

    def classify_binding(self, b, scope, seen):
        if b.kind == 'param':
            return self.forwarded(scope, scope.params.index(b.name), seen)
        if b.kind == 'vararg':
            return self.forwarded_vararg(scope, seen)
        if b.kind == 'kwarg':
            return 'UNPROVEN', 'a **kwargs parameter is not proven str'
        if b.kind in ('assign', 'with'):
            return self.classify_value(b.value, scope, b.line, seen)
        return 'UNPROVEN', '%s binding of %s is not a proven str' % (b.kind,
                                                                    b.name)

    def classify_value(self, node, scope, line, seen=()):
        if node is None:
            return 'UNPROVEN', 'no value'
        if isinstance(node, ast.Constant):
            if isinstance(node.value, str):
                return 'str-literal', repr(node.value)[:60]
            return 'UNPROVEN', 'a non-str constant'
        if isinstance(node, ast.Name):
            return self.resolve_name(node.id, scope, line, seen)
        if isinstance(node, ast.Starred):
            k, d = self.classify_value(node.value, scope, line, seen)
            return ('forwarded-' + k) if k != 'UNPROVEN' else 'UNPROVEN', '*' + d
        if isinstance(node, ast.BinOp) and isinstance(node.op, (ast.Mod,
                                                                ast.Add)):
            l, _ = self.classify_value(node.left, scope, line, seen)
            r, _ = self.classify_value(node.right, scope, line, seen)
            if 'UNPROVEN' in (l, r):
                return 'UNPROVEN', ast.dump(node)[:90]
            return 'str-format', ast.dump(node)[:70]
        if isinstance(node, ast.JoinedStr):
            for part in node.values:
                if isinstance(part, ast.FormattedValue):
                    k, _ = self.classify_value(part.value, scope, line, seen)
                    if k == 'UNPROVEN':
                        return 'UNPROVEN', ast.dump(node)[:80]
            return 'str-fstring', 'an f-string of proven-str parts'
        if isinstance(node, ast.Tuple):
            for e in node.elts:
                if self.classify_value(e, scope, line, seen)[0] == 'UNPROVEN':
                    return 'UNPROVEN', ast.dump(e)[:80]
            return 'str-tuple', 'tuple of %d proven-str' % len(node.elts)
        if isinstance(node, ast.IfExp):
            a, _ = self.classify_value(node.body, scope, line, seen)
            b, _ = self.classify_value(node.orelse, scope, line, seen)
            if 'UNPROVEN' in (a, b):
                return 'UNPROVEN', ast.dump(node)[:80]
            return 'str-ifexp', 'both branches proven-str'
        if isinstance(node, ast.Attribute):
            return self.classify_attribute(node, scope, line, seen)
        if isinstance(node, ast.Call):
            return self.classify_call(node, scope, line, seen)
        return 'UNPROVEN', ast.dump(node)[:90]

    def classify_attribute(self, node, scope, line, seen):
        # `args.base_ref` where `args` is an ArgumentParser namespace: the
        # option's value is a str ONLY when the enclosing function rejects the
        # empty case before the call (argparse's `nargs='?'` default is None).
        base = node.value
        if isinstance(base, ast.Name):
            k, d = self.resolve_name(base.id, scope, line, seen)
            if k == 'argparse-namespace':
                if self._empty_case_rejected(scope, base.id, node.attr, line):
                    return 'str-attr', '%s.%s (the empty case is rejected ' \
                                      'before the use)' % (base.id, node.attr)
                return 'UNPROVEN', ('%s.%s could be None: the enclosing '
                                    'function does not reject the empty case'
                                    % (base.id, node.attr))
        return 'UNPROVEN', ast.dump(node)[:80]

    def _empty_case_rejected(self, scope, ns_name, attr, line):
        """Is there an `if not NS.attr: ...error/exit...` before `line`?"""
        s = scope
        while s is not None:
            for stmt in ast.walk(s.node):
                if not isinstance(stmt, ast.If):
                    continue
                if getattr(stmt, 'lineno', 0) >= line:
                    continue
                names = {n.attr for n in ast.walk(stmt.test)
                         if isinstance(n, ast.Attribute)}
                if attr not in names:
                    continue
                for sub in ast.walk(stmt):
                    if isinstance(sub, ast.Call):
                        f = sub.func
                        nm = f.attr if isinstance(f, ast.Attribute) else (
                            f.id if isinstance(f, ast.Name) else None)
                        if nm in ('error', 'exit'):
                            return True
            s = s.parent
        return False

    def classify_call(self, node, scope, line, seen):
        f = node.func
        if isinstance(f, ast.Attribute):
            if f.attr == 'TemporaryDirectory':
                return 'str-tempdir', 'tempfile.TemporaryDirectory()'
            if f.attr in PATH_FUNCS and _is_os_path(f.value):
                return 'str-path', 'os.path.%s()' % f.attr
            if f.attr == 'parse_args':
                return 'argparse-namespace', 'parse_args()'
        if is_subprocess_text_stdout_strip(node):
            return 'str-stdout', 'subprocess.run().stdout.strip()'
        if isinstance(f, ast.Name):
            fs = self.funcs.get(f.id)
            if fs is not None and self._returns_str(fs, 0, seen):
                return 'str-call', '%s() [every return is proven-str]' % f.id
        return 'UNPROVEN', ast.dump(node)[:90]

    def _returns_str(self, fscope, depth, seen=()):
        if depth > 3:
            return False
        rets = []
        stack = list(fscope.node.body)
        while stack:
            n = stack.pop()
            if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef,
                              ast.Lambda)):
                continue
            if isinstance(n, ast.Return) and n.value is not None:
                rets.append(n.value)
            stack.extend(ast.iter_child_nodes(n))
        if not rets:
            return False
        for r in rets:
            if self.classify_value(r, fscope, getattr(fscope.node, 'lineno', 0),
                                   seen)[0] == 'UNPROVEN':
                return False
        return True

    # ------------------------------------------------------------ forwarding
    def forwarded(self, fscope, pos, seen=()):
        """Resolve a positional parameter by its call sites."""
        name = fscope.node.name
        sites = self.call_nodes.get(name, [])
        if not sites:
            return 'UNPROVEN', 'no call sites for %s' % name
        verdicts = []
        for call in sites:
            if pos >= len(call.args):
                continue
            cscope = self.call_scope.get(id(call), self.module)
            k, d = self.classify_value(call.args[pos], cscope, call.lineno,
                                       seen)
            verdicts.append((k, d))
        if not verdicts:
            return 'UNPROVEN', 'no positional arg at %d for %s' % (pos, name)
        if any(k == 'UNPROVEN' for k, _ in verdicts):
            bad = [d for k, d in verdicts if k == 'UNPROVEN'][0]
            return 'UNPROVEN', 'a caller of %s passes %s' % (name, bad)
        return 'forwarded-str', '%d call site(s) of %s, all proven-str' % (
            len(verdicts), name)

    def forwarded_vararg(self, fscope, seen=()):
        """Resolve a `*args` parameter by the EXTRA positionals at its sites."""
        name = fscope.node.name
        sites = self.call_nodes.get(name, [])
        if not sites:
            return 'UNPROVEN', 'no call sites for %s' % name
        nfixed = len(fscope.params)
        verdicts = []
        for call in sites:
            cscope = self.call_scope.get(id(call), self.module)
            for extra in call.args[nfixed:]:
                k, d = self.classify_value(extra, cscope, call.lineno, seen)
                verdicts.append((k, d))
            if call.keywords:
                verdicts.append(('UNPROVEN', 'a keyword argument reaches %s'
                                 % name))
        if not verdicts:
            return 'UNPROVEN', 'no extra positional arg for %s' % name
        if any(k == 'UNPROVEN' for k, _ in verdicts):
            bad = [d for k, d in verdicts if k == 'UNPROVEN'][0]
            return 'UNPROVEN', 'a caller of %s passes %s' % (name, bad)
        return 'forwarded-str', '%d extra positional(s) at the call sites of ' \
                                 '%s, all proven-str' % (len(verdicts), name)

    # ---------------------------------------------------------- PROVENANCE
    # The KIND of value a name is bound to.  Unlike `classify_value`, which
    # asks "is this a str?", this asks "WHERE does this value come from?",
    # which is what the docstring's enumeration has to say.  (Issue #10386.)

    def find_binding(self, name, scope, line, seen=()):
        """-> (binding, scope) or (None, None).  Mirrors `resolve_name`."""
        s = scope
        while s is not None:
            if name in s.globals:
                s = self.module
            elif name in s.nonlocals and s.parent is not None:
                s = s.parent
                continue
            b = s.lookup(name, line)
            if b is not None:
                return (b, s)
            s = s.parent
        return (None, None)

    def _is_constant_value(self, node):
        """Is this a literal (or a collection of literals) written here?"""
        if isinstance(node, ast.Constant):
            return True
        if isinstance(node, (ast.Tuple, ast.List, ast.Set)):
            return all(self._is_constant_value(e) for e in node.elts)
        return False

    def provenance_name(self, name, scope, line, seen=()):
        """-> (set_of_kinds, detail).  The kind of value bound to `name`."""
        key = (id(scope), name, line)
        if key in seen:
            return (set(), 'a recursive binding for %s' % name)
        seen = seen + (key,)
        b, bscope = self.find_binding(name, scope, line, seen)
        if b is None:
            return (set(), 'the name %s is bound in no enclosing scope' % name)
        if bscope.kind == 'module':
            # A MODULE-level binding is a constant of this file: the
            # docstring calls such an origin "a module constant".
            if self._is_constant_value(b.value):
                return ({PROV_MODULE_CONST},
                        'the module-level constant %s' % name)
            return self.provenance_value(b.value, bscope, b.line, seen)
        if b.kind == 'param':
            pos = bscope.params.index(b.name)
            kinds, detail = self.provenance_forwarded(bscope, pos, seen)
            if not kinds:
                return (set(), 'the parameter %s has no proven provenance'
                        % name)
            return (kinds, detail)
        if b.kind in ('assign', 'with'):
            return self.provenance_value(b.value, bscope, b.line, seen)
        return (set(), 'the %s binding of %s is not classifiable' % (b.kind,
                                                                    name))

    def provenance_value(self, node, scope, line, seen=()):
        """-> (set_of_kinds, detail)."""
        if node is None:
            return (set(), 'no value')
        if isinstance(node, ast.Constant):
            if isinstance(node.value, str):
                return ({PROV_LITERAL}, 'a literal in this file')
            return (set(), 'a non-str constant')
        if isinstance(node, ast.Name):
            return self.provenance_name(node.id, scope, line, seen)
        if isinstance(node, ast.Attribute):
            base = node.value
            if isinstance(base, ast.Name):
                k, _ = self.resolve_name(base.id, scope, line, seen)
                if k == 'argparse-namespace':
                    return ({PROV_ARGV}, '%s.%s (an argv string)'
                            % (base.id, node.attr))
            return (set(), ast.dump(node)[:80])
        if isinstance(node, ast.Call):
            f = node.func
            if isinstance(f, ast.Attribute):
                if f.attr == 'TemporaryDirectory':
                    return ({PROV_PATH}, 'a temporary-directory path')
                if f.attr in PATH_FUNCS and _is_os_path(f.value):
                    return ({PROV_PATH}, 'the path os.path.%s() returns'
                            % f.attr)
            if is_subprocess_text_stdout_strip(node):
                return ({PROV_GIT_OUTPUT}, "a git command's own output")
            if isinstance(f, ast.Name):
                fs = self.funcs.get(f.id)
                if fs is not None:
                    return self.provenance_call(fs, seen)
            return (set(), ast.dump(node)[:80])
        if isinstance(node, (ast.Tuple, ast.List, ast.Set)):
            if self._is_constant_value(node):
                return ({PROV_LITERAL}, 'a literal collection')
            return (set(), ast.dump(node)[:80])
        return (set(), ast.dump(node)[:90])

    def provenance_call(self, fscope, seen=()):
        """-> (set_of_kinds, detail).  What the function RETURNS."""
        kinds = set()
        details = []
        for r in self._returns(fscope):
            ks, d = self.provenance_value(
                r, fscope, getattr(fscope.node, 'lineno', 0), seen)
            kinds |= ks
            details.append(d)
        if not kinds:
            return (set(), 'no return value')
        return (kinds, '; '.join(details))

    def _returns(self, fscope):
        """The `return` expressions of a function, nested defs excluded."""
        out = []
        stack = list(fscope.node.body)
        while stack:
            n = stack.pop()
            if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef,
                              ast.Lambda)):
                continue
            if isinstance(n, ast.Return) and n.value is not None:
                out.append(n.value)
            stack.extend(ast.iter_child_nodes(n))
        return out

    def provenance_forwarded(self, fscope, pos, seen=()):
        """-> (set_of_kinds, detail).  A parameter, by its call sites."""
        name = fscope.node.name
        sites = self.call_nodes.get(name, [])
        kinds = set()
        details = []
        for call in sites:
            if pos >= len(call.args):
                continue
            cscope = self.call_scope.get(id(call), self.module)
            ks, d = self.provenance_value(call.args[pos], cscope, call.lineno,
                                         seen)
            kinds |= ks
            details.append(d)
        if not details:
            return (set(), 'the parameter %s has no positional call site'
                    % name)
        return (kinds, '; '.join(details))


def analyze(path):
    """-> (rows, unproven_count).  rows = (lineno, call, argindex, kind, why)."""
    with open(path) as fh:
        tree = ast.parse(fh.read())
    az = Analyzer(tree)
    rows = []
    for node in ast.walk(tree):
        if not isinstance(node, ast.Call):
            continue
        f = node.func
        name = f.id if isinstance(f, ast.Name) else (
            f.attr if isinstance(f, ast.Attribute) else None)
        if name not in GIT_CALLS:
            continue
        scope = az.call_scope.get(id(node))
        if scope is None:
            continue
        args = list(node.args) + [kw.value for kw in node.keywords]
        for i, a in enumerate(args):
            kind, detail = az.classify_value(a, scope, node.lineno)
            rows.append((node.lineno, name, i, kind, detail))
    rows.sort()
    return rows


GIT_FAMILY = ('git', 'git_lines', 'git_zlines', 'certify', 'top_level_problem')
GIT_CALLS = GIT_FAMILY

# The `os.path` functions that return a `str`.
PATH_FUNCS = ('join', 'abspath', 'realpath', 'normpath', 'expanduser',
              'dirname', 'basename')


def _origin_ids(node, varargs):
    """The identifiers a NON-LITERAL argument expression depends on.

    A string literal has no identifier: it is "a literal in this file", which
    the docstring's enumeration names as a CLASS.  Everything else contributes
    the identifier the value comes from, so that the enumeration can name it.
    """
    if isinstance(node, ast.Constant):
        return set()
    if isinstance(node, ast.Name):
        if node.id in varargs:
            return set()          # a pure forward of the enclosing *args
        return {node.id}
    if isinstance(node, ast.Attribute):
        # `args.base_ref` -> the OPTION's name.  The namespace (`args`) is not
        # the origin of the VALUE; the option is.
        return {node.attr}
    if isinstance(node, ast.Starred):
        return _origin_ids(node.value, varargs)
    if isinstance(node, ast.BinOp):
        return (_origin_ids(node.left, varargs)
                | _origin_ids(node.right, varargs))
    if isinstance(node, ast.IfExp):
        return (_origin_ids(node.body, varargs)
                | _origin_ids(node.orelse, varargs))
    if isinstance(node, ast.Call):
        out = set()
        for a in node.args:
            out |= _origin_ids(a, varargs)
        for kw in node.keywords:
            out |= _origin_ids(kw.value, varargs)
        return out
    if isinstance(node, (ast.Tuple, ast.List, ast.Set)):
        out = set()
        for e in node.elts:
            out |= _origin_ids(e, varargs)
        return out
    if isinstance(node, ast.Subscript):
        return _origin_ids(node.value, varargs)
    return set()


def origin_names(path):
    """-> (names, unnamed).

    `names` is the sorted set of identifiers that a NON-LITERAL argument
    position at a call of the git() family depends on.  `unnamed` counts the
    non-literal positions whose origin could not be named at all -- a
    position the docstring's enumeration therefore cannot be checked against.

    The enclosing function's own `*args` / `**kwargs` parameter is NOT an
    origin: it forwards what its callers pass, and naming it would say
    nothing about the value that reaches `git()`.
    """
    with open(path) as fh:
        tree = ast.parse(fh.read())
    enclosing = {}
    for node in ast.walk(tree):
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            for sub in ast.walk(node):
                enclosing[id(sub)] = node
    names = set()
    unnamed = 0
    for node in ast.walk(tree):
        if not isinstance(node, ast.Call):
            continue
        f = node.func
        fname = f.id if isinstance(f, ast.Name) else (
            f.attr if isinstance(f, ast.Attribute) else None)
        if fname not in GIT_FAMILY:
            continue
        enc = enclosing.get(id(node))
        varargs = set()
        if enc is not None:
            if enc.args.vararg:
                varargs.add(enc.args.vararg.arg)
            if enc.args.kwarg:
                varargs.add(enc.args.kwarg.arg)
        for a in list(node.args) + [kw.value for kw in node.keywords]:
            if isinstance(a, ast.Constant) and isinstance(a.value, str):
                continue                     # a literal in this file
            if (isinstance(a, ast.Starred) and isinstance(a.value, ast.Name)
                    and a.value.id in varargs):
                continue                     # a pure forward
            ids = _origin_ids(a, varargs)
            if ids:
                names |= ids
            else:
                unnamed += 1
    return sorted(names), unnamed


def _origin_id_nodes(node, varargs):
    """-> [(id, node)] for the identifiers an argument expression names.

    The NODE is carried along because the PROVENANCE of an identifier is
    resolved in the scope and at the line where it is USED, not where it is
    bound: the same name can be bound to different kinds of value in
    different scopes.
    """
    if isinstance(node, ast.Constant):
        return []
    if isinstance(node, ast.Name):
        if node.id in varargs:
            return []
        return [(node.id, node)]
    if isinstance(node, ast.Attribute):
        return [(node.attr, node)]
    if isinstance(node, ast.Starred):
        return _origin_id_nodes(node.value, varargs)
    if isinstance(node, ast.BinOp):
        return (_origin_id_nodes(node.left, varargs)
                + _origin_id_nodes(node.right, varargs))
    if isinstance(node, ast.IfExp):
        return (_origin_id_nodes(node.body, varargs)
                + _origin_id_nodes(node.orelse, varargs))
    if isinstance(node, ast.Call):
        out = []
        for a in node.args:
            out += _origin_id_nodes(a, varargs)
        for kw in node.keywords:
            out += _origin_id_nodes(kw.value, varargs)
        return out
    if isinstance(node, (ast.Tuple, ast.List, ast.Set)):
        out = []
        for e in node.elts:
            out += _origin_id_nodes(e, varargs)
        return out
    if isinstance(node, ast.Subscript):
        return _origin_id_nodes(node.value, varargs)
    return []


def origin_provenance(path):
    """-> (kinds_by_name, detail_by_name).

    `kinds_by_name` maps each identifier a NON-LITERAL argument position
    depends on to the SET of provenance kinds measured for it, and
    `detail_by_name` says where each kind was seen.  A name with several
    kinds is a name whose value is not the same thing at every call site
    (`base_ref` is an argv string in `main()` and a git sha in the
    self-test) -- and the docstring's enumeration has to say so.
    """
    with open(path) as fh:
        tree = ast.parse(fh.read())
    az = Analyzer(tree)
    enclosing = {}
    for node in ast.walk(tree):
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            for sub in ast.walk(node):
                enclosing[id(sub)] = node
    kinds = {}
    detail = {}
    for node in ast.walk(tree):
        if not isinstance(node, ast.Call):
            continue
        f = node.func
        fname = f.id if isinstance(f, ast.Name) else (
            f.attr if isinstance(f, ast.Attribute) else None)
        if fname not in GIT_FAMILY:
            continue
        scope = az.call_scope.get(id(node))
        if scope is None:
            continue
        enc = enclosing.get(id(node))
        varargs = set()
        if enc is not None:
            if enc.args.vararg:
                varargs.add(enc.args.vararg.arg)
            if enc.args.kwarg:
                varargs.add(enc.args.kwarg.arg)
        for a in list(node.args) + [kw.value for kw in node.keywords]:
            if isinstance(a, ast.Constant) and isinstance(a.value, str):
                continue                     # a literal in this file
            if (isinstance(a, ast.Starred) and isinstance(a.value, ast.Name)
                    and a.value.id in varargs):
                continue                     # a pure forward
            for name, idnode in _origin_id_nodes(a, varargs):
                if isinstance(idnode, ast.Name):
                    ks, d = az.provenance_name(name, scope, idnode.lineno)
                else:
                    ks, d = az.provenance_value(idnode, scope, idnode.lineno)
                if not ks:
                    continue
                kinds.setdefault(name, set()).update(ks)
                detail.setdefault(name, [])
                if d not in detail[name]:
                    detail[name].append(d)
    return ({n: sorted(k) for n, k in kinds.items()},
            {n: ' | '.join(ds) for n, ds in detail.items()})

