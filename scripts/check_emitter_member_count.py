#!/usr/bin/env python3
"""check_emitter_member_count.py - ratchet the SIZE of class Emitter.

R49 is splitting `class Emitter` (src/codegen/LlvmBackend_impl.hpp) into
cohesive classes.  Every member of Emitter is visible to every codegen file,
so a new one rebuilds all of them.  This ratchet keeps four counts of the class
and refuses a RISE of any of them.

WHERE A NEW MEMBER GOES: to the class or helper header that uses it.  Emitter
only when it needs the state of the function body being lowered and no
extracted class fits; then say why in the commit body and raise the baseline
with `--update --force`.

COUNTED, at any access level:
  methods, data_members   what is written directly in the class: methods
                          (overloads, templates, constructors and the
                          destructor one each) and data members (static ones
                          too, one per declarator);
  nested_types            each class, struct, union and enum declared in the
                          class, at any depth (forward declarations too);
  nested_members          the methods and fields of those nested types.
                          Enumerators are neither.
NOT COUNTED: `using`, `typedef`, `friend`, `static_assert`, comments,
literals, preprocessor lines and what a function body declares.

A macro used where a member is declared is expanded if it is a list macro
(`#define LIST(X) X(a, b) X(c, d)`) inside a nested type: one member per entry.
Any other use of a macro the header defines, except in a constructor's
initialiser list, is refused (exit 2), because what it declares cannot be
counted.  So are `#include` inside the class and `NAME(...)` in front of a
declaration, which is a macro of another header.

NOT SEEN: members Emitter inherits, so a new base class passes; and a macro of
another header that is used without parentheses, which reads as a type name.

BUILD-FREE: the header is read as text.

Exit codes:
  0  no count rose
  1  a count rose (--strict, or a refused --update)
  2  the header or the baseline could not be read (FAIL CLOSED)

Usage:  scripts/check_emitter_member_count.py [--strict] [--self-test]
                                              [--update [--force]] [--list]
"""
import argparse
import pathlib
import re
import sys
import tempfile

# #10334: every verdict line names the TREE and the CHECKER that produced it.
# Fail-soft: a test may copy a checker into a tree without its neighbours.
try:
    from ratchet_identity import suffix as _ratchet_suffix
except ImportError:
    def _ratchet_suffix(*_a, **_k):
        return (' [tree=unknown checker=unknown'
                ' (scripts/ratchet_identity.py is missing)]')

ROOT = pathlib.Path(__file__).resolve().parent.parent
HEADER = 'src/codegen/LlvmBackend_impl.hpp'
BASELINE = ROOT / 'scripts' / 'emitter_member_count.baseline'
CLASS_NAME = 'Emitter'
COUNTERS = ('methods', 'data_members', 'nested_types', 'nested_members')

RE_LEXEME = re.compile(
    r'//(?:\\\n|[^\n])*'
    r'|/\*.*?\*/'
    r'|(?<![A-Za-z0-9_])(?:u8|u|U|L)?R"(?P<delim>[^ ()\\\t\n"]*)\(.*?\)(?P=delim)"'
    r'|"(?:\\.|[^"\\\n])*"'
    # The lookbehind keeps a digit separator (1'000) from opening a literal.
    r"|(?<![A-Za-z0-9_])(?:u8|u|U|L)?'(?:\\.|[^'\\\n])+'",
    re.DOTALL)
RE_PREPROCESSOR = re.compile(r'^[ \t]*#(?:\\\n|[^\n])*', re.MULTILINE)
RE_TOKEN = re.compile(r'[A-Za-z_]\w*|\d[\w\'.]*|::|->|<=>|\S')
RE_IDENT = re.compile(r'[A-Za-z_]\w*\Z')
# A macro: its name, its parameters if it is function-like, its (continued) body.
RE_MACRO = re.compile(r'^[ \t]*#[ \t]*define[ \t]+(\w+)(?:\(([^)\n]*)\))?'
                      r'((?:\\\n|[^\n])*)', re.MULTILINE)
RE_INCLUDE = re.compile(r'[ \t]*#[ \t]*include')

ACCESS = ('public', 'protected', 'private')
SPECIFIERS = ('static', 'const', 'constexpr', 'constinit', 'inline', 'mutable',
              'volatile', 'thread_local')
TYPE_KEYS = ('class', 'struct', 'union', 'enum')
NOT_MEMBERS = ('using', 'typedef', 'friend', 'static_assert')
# A `(` after one of these does not start a parameter list.
PAREN_OPERATORS = ('decltype', 'alignas', 'noexcept', 'sizeof',
                   '__attribute__', 'explicit')
# The names that may follow a parameter list.
AFTER_PARAMETERS = ('const', 'volatile', 'noexcept', 'override', 'final',
                    'requires', 'try', '__attribute__')


class Unparsable(Exception):
    pass


def blank_lexemes(text):
    """Blank comments and literals."""
    def blank(m):
        # As the compiler does, a comment becomes ONE space: a multi-line
        # comment inside a macro body must not end the macro.
        return ' ' if m.group(0).startswith(('//', '/*')) else ' "" '
    return RE_LEXEME.sub(blank, text)


def clean(text):
    """Blank comments, literals and preprocessor lines; an #include leaves `#`."""
    return RE_PREPROCESSOR.sub(
        lambda m: '#' if RE_INCLUDE.match(m.group(0)) else '',
        blank_lexemes(text))


def list_entries(param, body):
    """The names a list macro's entries declare, or None if it is not one."""
    toks = RE_TOKEN.findall(body.replace('\\\n', ' '))
    names = []
    i = 0
    while i < len(toks):
        if toks[i] != param or toks[i + 1:i + 2] != ['(']:
            return None
        end = skip_group(toks, i + 1)
        args = toks[i + 2:end - 1]
        # X(TYPE, NAME, ...): the name follows the first top-level comma.
        j = 0
        while j < len(args) and args[j] != ',':
            j = skip_group(args, j) if args[j] in ('(', '<', '{') else j + 1
        names.append(args[j + 1] if j + 1 < len(args) else args[0])
        i = end
    return names or None


def header_macros(text):
    """-> {name: a list macro's entry names, else None} of the header's macros."""
    return {m.group(1): m.group(2) and list_entries(m.group(2).strip(), m.group(3))
            for m in RE_MACRO.finditer(blank_lexemes(text))}


def skip_group(toks, i):
    """toks[i] opens a group; -> the index just past its closer."""
    opener = toks[i]
    closer = {'{': '}', '(': ')', '[': ']', '<': '>'}[opener]
    depth = 0
    for j in range(i, len(toks)):
        if toks[j] == opener:
            depth += 1
        elif toks[j] == closer:
            depth -= 1
            if depth == 0:
                return j + 1
    raise Unparsable('unbalanced `%s`' % opener)


def class_tokens(text):
    """The tokens between the braces of the one definition of Emitter."""
    cleaned = clean(text)
    heads = list(re.finditer(r'^class\s+%s\b[^;{]*\{' % CLASS_NAME, cleaned,
                             re.MULTILINE))
    if len(heads) != 1:
        raise Unparsable('expected one definition of `class %s`, found %d'
                         % (CLASS_NAME, len(heads)))
    toks = RE_TOKEN.findall(cleaned[heads[0].end() - 1:])
    return toks[1:skip_group(toks, 0) - 1]


def strip_prefix(decl):
    """Drop attributes, a template clause and the specifiers."""
    i = 0
    while i < len(decl):
        if decl[i] == '[':
            i = skip_group(decl, i)
        elif decl[i] == 'template' and decl[i + 1:i + 2] == ['<']:
            i = skip_group(decl, i + 1)
        elif decl[i] == 'alignas':
            i = skip_group(decl, i + 1)
        elif decl[i] in SPECIFIERS:
            i += 1
        else:
            break
    return decl[i:]


def is_type_head(decl):
    """Do these tokens, up to a `{` or `;`, define or declare a nested type?"""
    d = strip_prefix(decl)
    if not d or d[0] not in TYPE_KEYS:
        return False
    i = 1
    if d[i:i + 1] in (['class'], ['struct']):
        i += 1
    while d[i:i + 1] == ['[']:
        i = skip_group(d, i)
    while i < len(d) and (RE_IDENT.match(d[i]) or d[i] == '::'):
        # Two names in a row (`struct X* p`, `struct X f`) is a use of X.
        if (i + 1 < len(d) and RE_IDENT.match(d[i]) and RE_IDENT.match(d[i + 1])
                and d[i + 1] != 'final'):
            return False
        i += 1
    if d[i:i + 1] == ['<']:
        i = skip_group(d, i)
    return i == len(d) or d[i] == ':'


def function_paren(decl):
    """The index of the parameter list's `(`, or None for a data member."""
    d = decl
    i = 0
    while i < len(d):
        t = d[i]
        if t == 'operator':
            j = i + 1
            if d[j:j + 2] == ['(', ')']:
                j += 2
            while j < len(d) and d[j] != '(':
                j += 1
            return j if j < len(d) else None
        if t in PAREN_OPERATORS and d[i + 1:i + 2] == ['(']:
            i = skip_group(d, i + 1)
        elif t in ('<', '['):
            i = skip_group(d, i)
        elif t in ('=', '{'):
            return None
        elif t == '(':
            # `void (*fp)(int)` and `int (&r)[3]` are data.
            if d[i + 1:i + 2] and d[i + 1] in ('*', '&'):
                return None
            return i
        else:
            i += 1
    return None


def declarator_names(decl):
    """One name per declarator of a data-member declaration."""
    names = []
    last = None
    initialised = False
    i = 0
    while i < len(decl):
        t = decl[i]
        if t == '(' and decl[i + 1:i + 2] and decl[i + 1] in ('*', '&') \
                and not initialised:
            end = skip_group(decl, i)
            idents = [x for x in decl[i:end] if RE_IDENT.match(x)]
            last = idents[-1] if idents else last
            names.append(last or '?')
            initialised = True
            i = end
            continue
        if t in ('(', '{', '[') or (t == '<' and not initialised):
            if t != '<' and not initialised:
                names.append(last or '?')
                initialised = True
            i = skip_group(decl, i)
            continue
        if t in ('=', ':') and not initialised:
            names.append(last or '?')
            initialised = True
        elif t == ',':
            # Inside an initialiser, `a<b, c>` has commas too: only a comma
            # that is followed by a declarator ends this one.
            j = i + 1
            while j < len(decl) and decl[j] in ('*', '&', 'const', 'volatile'):
                j += 1
            follows = decl[j + 1:j + 2]
            # `(*fp)(int)` and `(&r)[3]`.
            in_parens = (decl[j:j + 1] == ['('] and follows
                         and follows[0] in ('*', '&')
                         and decl[skip_group(decl, j):][:1] in (['('], ['[']))
            if not initialised:
                names.append(last or '?')
            elif in_parens:
                pass
            elif not (j < len(decl) and RE_IDENT.match(decl[j])
                      and (not follows
                           or follows[0] in (',', '=', '{', '[', ':'))):
                i += 1
                continue
            initialised = False
        elif RE_IDENT.match(t):
            last = t
        i += 1
    if not initialised and last:
        names.append(last)
    return names


def split_at_commas(decl):
    """The parts of `decl` between the commas that are outside any group."""
    parts = [[]]
    i = 0
    while i < len(decl):
        end = skip_group(decl, i) if decl[i] in ('(', '[', '{', '<') else i + 1
        if decl[i] == ',':
            parts.append([])
        else:
            parts[-1] += decl[i:end]
        i = end
    return parts


def in_initialiser_list(decl):
    """Is the end of `decl` inside a constructor's initialiser list?"""
    head = strip_prefix(decl)
    paren = function_paren(head)
    return paren is not None and ':' in head[skip_group(head, paren):]


def type_key_and_name(decl):
    """('struct', 'Name') for the tokens of a nested type's head."""
    d = strip_prefix(decl)
    i = 1
    if d[i:i + 1] in (['class'], ['struct']):
        i += 1
    while d[i:i + 1] == ['[']:
        i = skip_group(d, i)
    named = d[i:i + 1] and RE_IDENT.match(d[i])
    return d[0], d[i] if named else '<anonymous>'


def scan_body(toks, macros, scope, found):
    """Add the declarations of one class body to `found`.

    `scope` is '' for class Emitter itself, else the nested type's path.
    """
    method_key = 'nested_members' if scope else 'methods'
    data_key = 'nested_members' if scope else 'data_members'

    def data(names):
        found[data_key] += [scope + n for n in names]

    def nested(decl, body=()):
        key, name = type_key_and_name(decl)
        found['nested_types'].append(scope + name)
        if key != 'enum':
            scan_body(body, macros, scope + name + '::', found)

    decl = []
    nested_type = False   # past the body of a nested type, at its declarators
    i = 0

    def refuse(what):
        raise Unparsable('%s may declare members of %s: this checker cannot '
                         'count them' % (what, scope[:-2] or CLASS_NAME))

    def method(head, paren):
        after = head[skip_group(head, paren):]
        if after and RE_IDENT.match(after[0]) \
                and after[0] not in AFTER_PARAMETERS:
            # `MACRO(...) void f()`, or `void f() MACRO`.  A constructor also
            # has nothing in front of its name.
            own_name = (scope[:-2] or CLASS_NAME).split('::')[-1]
            refuse('the macro `%s`' % (
                head[0] if paren == 1 and head[0] != own_name else after[0]))
        name = head[paren - 1]
        if 'operator' in head[:paren]:
            name = ''.join(head[head.index('operator'):paren])
        elif head[paren - 2:paren - 1] == ['~']:
            name = '~' + name
        found[method_key].append(scope + name)

    def declarators(head):
        """One declaration may declare several functions and data members."""
        paren = function_paren(head)
        if paren is None:
            data(declarator_names(head))
            return
        close = skip_group(head, paren)
        before = [head[:paren]]
        if 'operator' not in before[0]:
            before = split_at_commas(before[0])
        for part in before[:-1]:
            data(declarator_names(part))
        first, *rest = split_at_commas(head[close:])
        method(before[-1] + head[paren:close] + first, len(before[-1]))
        for part in rest:
            declarators(part)

    while i < len(toks):
        t = toks[i]
        if t == '#':
            refuse('an #include')
        if t in macros and not in_initialiser_list(decl):
            if decl or not scope or not macros[t] \
                    or toks[i + 1:i + 2] != ['(']:
                refuse('the macro `%s`' % t)
            data(macros[t])
            i = skip_group(toks, i + 1)
            continue
        if t == ':' and len(decl) == 1 and decl[0] in ACCESS:
            decl = []
        elif t == ';':
            head = strip_prefix(decl)
            if nested_type:
                data(declarator_names(decl))
            elif head and head[0] not in NOT_MEMBERS and is_type_head(decl):
                nested(decl)   # a forward declaration
            elif head and head[0] not in NOT_MEMBERS:
                declarators(head)
            decl, nested_type = [], False
        elif t == '{':
            end = skip_group(toks, i)
            head = strip_prefix(decl)
            paren = None if nested_type else function_paren(head)
            if not nested_type and is_type_head(decl):
                nested(decl, toks[i + 1:end - 1])
                decl, nested_type = [], True
            elif paren is not None:
                close = skip_group(head, paren)
                # In a constructor's initialiser list, `a_{x}` is not the body.
                in_init_list = ':' in head[close:]
                if in_init_list and (RE_IDENT.match(head[-1])
                                     or head[-1] == '>'):
                    decl += ['{', '}']
                else:
                    if head[0] != 'friend':
                        method(head, paren)
                    decl = []
            else:
                decl += ['{', '}']
            i = end
            if not decl and i < len(toks) and toks[i] == ';' \
                    and not nested_type:
                i += 1
            continue
        elif t in ('(', '['):
            end = skip_group(toks, i)
            decl += toks[i:end]
            i = end
            continue
        else:
            decl.append(t)
        i += 1
    if decl or nested_type:
        raise Unparsable('%s ends inside a declaration'
                         % (scope[:-2] or 'class ' + CLASS_NAME))


def members(text):
    """-> {counter: [names]} of class Emitter."""
    found = {key: [] for key in COUNTERS}
    scan_body(class_tokens(text), header_macros(text), '', found)
    return found


def measure(root):
    path = pathlib.Path(root) / HEADER
    try:
        text = path.read_text(encoding='utf-8')
    except OSError as exc:
        raise Unparsable('cannot read %s: %s' % (path, exc))
    return members(text)


def read_baseline(path):
    try:
        text = pathlib.Path(path).read_text(encoding='utf-8')
    except OSError as exc:
        raise Unparsable('cannot read the baseline %s: %s' % (path, exc))
    base = {m.group(1): int(m.group(2))
            for m in re.finditer(r'^(\w+) (\d+)$', text, re.MULTILINE)}
    missing = [k for k in COUNTERS if k not in base]
    if missing:
        raise Unparsable('the baseline %s has no %s' % (path, ', '.join(missing)))
    return base


def write_baseline(path, counts):
    pathlib.Path(path).write_text(
        '# Members of class Emitter (%s).\n'
        '# Regenerate with scripts/check_emitter_member_count.py --update.\n'
        % HEADER
        + ''.join('%s %d\n' % (k, counts[k]) for k in COUNTERS),
        encoding='utf-8')


def rises(counts, base):
    return ['%s ROSE: baseline %d, tree has %d (+%d).'
            % (k, base[k], counts[k], counts[k] - base[k])
            for k in COUNTERS if counts[k] > base[k]]


ADVICE = (
    'A new member of class Emitter rebuilds every codegen file.  Put it in the '
    'class or helper header that uses it (SymbolQueries, TypeIdentity, '
    'TypeInstantiator, WitnessResolver, or a new class), or make it a free '
    'function that takes what it needs.  It belongs in Emitter only when it '
    'needs the state of the function body being lowered and no extracted '
    'class fits: then say why in the commit body and run '
    'python3 scripts/check_emitter_member_count.py --update --force.  '
    'To see the names, compare --list output with the base.')


def update(root, baseline_path, force=False):
    """-> (rc, message).  A rise is refused without `force`."""
    counts = {k: len(v) for k, v in measure(root).items()}
    if not force and pathlib.Path(baseline_path).exists():
        problems = rises(counts, read_baseline(baseline_path))
        if problems:
            return 1, 'REFUSES to raise a count: %s\n%s' % (
                ' '.join(problems), ADVICE)
    write_baseline(baseline_path, counts)
    return 0, 'banked %s' % _counts_line(counts)


def _counts_line(counts):
    return ' '.join('%s=%d' % (k, counts[k]) for k in COUNTERS)


# ---------------------------------------------------------------------------
# SELF-TEST
# ---------------------------------------------------------------------------

# 10 methods, 8 data members, 4 nested types and 5 nested members.
SAMPLE = r'''
#define SAMPLE_LIST(X) \
    /* a comment over
       two lines */ \
    X(int, fromMacro_)
#define SAMPLE_FIELDS int a_; int b_;
class Emitter;
class Emitter {
#define SAMPLE_IN_CLASS(X) \
    X(int, a_) /* over
                 two lines */ \
    X(int, b_)
public:
    Emitter(int& ctx) : ctx_{ctx}, n_(0) {}
    ~Emitter();
    std::unique_ptr<int> run() {
        const char* s = "int inString_; void inString(); {";
        char c = '{';
        return nullptr;
    }
    template <typename T, int N = 1'000>
    static T twice(T v, std::string_view sep = "}", Opts o = {});
    bool operator<(const Emitter&) const;
    Emitter& operator=(const Emitter&) = delete;
    [[nodiscard]] struct Tag* tag() const noexcept(true) { return nullptr; }
    auto size() const -> std::size_t;
    void last();
private:
    friend class Other;
    using Map = std::map<int, int>;
    static_assert(sizeof(int) == 4, ";");
    // int inComment_; void inComment();
    /* int inBlock_; { */
    const char* raw() { return R"x(int inRaw_; })x"; }
    struct Nested {
        explicit Nested(int v) : inner_{v} {}
        int inner_;
        void innerMethod() { int local_; }
        SAMPLE_LIST(DECLARE)
    };
    enum class Kind : unsigned { A, B };
    struct Forward;
#ifdef SAMPLE
#endif
    int& ctx_;
    int n_ = 0, m_{1};
    std::function<void(int, int)> callback_;
    static constexpr std::array<int, 2> kTable = {1, 2};
    void (*hook_)(int) = nullptr;
    struct { int inner_; } anonymous_;
    std::map<std::string, std::pair<int, int>> byName_ =
        std::map<std::string, std::pair<int, int>>();
};
'''


def self_test():
    """Prove the counter still counts and that a rise still fails."""
    def fail(msg):
        sys.stderr.write('check_emitter_member_count --self-test: FAIL: %s\n'
                         % msg)
        sys.exit(1)

    want = {
        'methods': ['Emitter', '~Emitter', 'run', 'twice', 'operator<',
                    'operator=', 'tag', 'size', 'last', 'raw'],
        'data_members': ['ctx_', 'n_', 'm_', 'callback_', 'kTable', 'hook_',
                         'anonymous_', 'byName_'],
        'nested_types': ['Nested', 'Kind', 'Forward', '<anonymous>'],
        'nested_members': ['Nested::Nested', 'Nested::inner_',
                           'Nested::innerMethod', 'Nested::fromMacro_',
                           '<anonymous>::inner_'],
    }
    got = members(SAMPLE)
    if got != want:
        fail('the sample parsed as %r' % got)

    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        header = root / HEADER
        header.parent.mkdir(parents=True)
        baseline = root / 'baseline'

        def tree(extra=''):
            header.write_text(SAMPLE.replace('private:\n', 'private:\n' + extra),
                              encoding='utf-8')
            counts = {k: len(v) for k, v in measure(root).items()}
            return rises(counts, read_baseline(baseline))

        header.write_text(SAMPLE, encoding='utf-8')
        update(root, baseline)
        if tree():
            fail('the unchanged tree was reported as a rise')
        def expect(problems, counters, what):
            if [p.split()[0] for p in problems] != counters:
                fail('%r gave %r' % (what, problems))
            if update(root, baseline)[0] != 1:
                fail('--update accepted the rise %r' % what)

        for extra, counters in (
                ('    void added();\n', ['methods']),
                ('    bool added() { return 1; }\n', ['methods']),
                ('    bool added_ = false;\n', ['data_members']),
                ('    Nested added_;\n', ['data_members']),
                ('    enum Added { C };\n', ['nested_types']),
                ('    struct Added;\n', ['nested_types']),
                ('    struct Added { int f_; };\n',
                 ['nested_types', 'nested_members']),
                ('    struct { int f_; } added_;\n',
                 ['data_members', 'nested_types', 'nested_members'])):
            expect(tree(extra), counters, extra)
        # New state inside a nested type that already exists, and one more
        # declarator in a declaration that already exists.
        for old, new, counter in (
                ('int inner_;\n        void', 'int inner_, more_;\n        void',
                 'nested_members'),
                ('int inner_;\n        void', 'int inner_; void g();\n        void',
                 'nested_members'),
                ('    X(int, fromMacro_)', '    X(int, fromMacro_) X(int, more_)',
                 'nested_members'),
                ('int n_ = 0, m_{1};', 'int n_ : 3, m_ : 4, more_ : 5;',
                 'data_members'),
                ('int n_ = 0, m_{1};', 'int n_ = 0, m_{1}, *const more_ = &n_;',
                 'data_members'),
                ('void (*hook_)(int) = nullptr;',
                 'void (*hook_)(int) = nullptr, (*more_)(int);',
                 'data_members'),
                ('void (*hook_)(int) = nullptr;',
                 'int (*hook_)(int), (&more_)[3];', 'data_members'),
                ('void last();', 'void last(), more() const;', 'methods'),
                ('void last();', 'int last(), more_;', 'data_members'),
                ('void last();', 'int more_, last();', 'data_members')):
            if old not in SAMPLE:
                fail('the sample lost %r' % old)
            header.write_text(SAMPLE.replace(old, new, 1), encoding='utf-8')
            counts = {k: len(v) for k, v in measure(root).items()}
            expect(rises(counts, read_baseline(baseline)), [counter], new)
        if tree('    // void c();\n    static_assert(true, "struct S {};");\n'):
            fail('a comment or a string was counted')
        if update(root, baseline, force=True)[0] != 0:
            fail('--update --force refused')
        header.write_text(SAMPLE.replace('    ~Emitter();\n', ''),
                          encoding='utf-8')
        if update(root, baseline)[0] != 0 \
                or read_baseline(baseline)['methods'] != 9:
            fail('--update did not bank a fall')
        for hidden in ('    SAMPLE_LIST(D)\n', '    static SAMPLE_LIST(D)\n',
                       '    SAMPLE_FIELDS\n', '    mutable SAMPLE_FIELDS\n',
                       '    FROM_ANOTHER_HEADER(D)\n',
                       '#include "members.inc"\n'):
            try:
                members(SAMPLE.replace('    void last();\n',
                                       hidden + '    void last();\n'))
            except Unparsable:
                continue
            fail('%r in the class was not refused' % hidden)
        for old, new, macro in (
                ('void last();', 'void last() AN_ATTRIBUTE;', 'AN_ATTRIBUTE'),
                ('~Emitter();', 'Emitter() AN_ATTRIBUTE;', 'AN_ATTRIBUTE'),
                ('void last();', 'A_MACRO(D) void last();', 'A_MACRO')):
            try:
                members(SAMPLE.replace(old, new, 1))
                message = 'nothing'
            except Unparsable as exc:
                message = str(exc)
            if '`%s`' % macro not in message:
                fail('%r was refused as %r' % (new, message))
    print('check_emitter_member_count --self-test: PASS')
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--strict', action='store_true',
                    help='gate mode: a rise is a failure')
    ap.add_argument('--self-test', action='store_true',
                    help='prove the detector still detects')
    ap.add_argument('--update', action='store_true',
                    help='bank a fall (refuses to raise a count)')
    ap.add_argument('--force', action='store_true',
                    help='with --update, bank a rise (deliberate)')
    ap.add_argument('--list', action='store_true',
                    help='print every counted member name')
    a = ap.parse_args()

    try:
        if a.self_test:
            return self_test()
        if a.list:
            for key, names in measure(ROOT).items():
                for name in sorted(names):
                    print(key, name)
            return 0
        if a.update:
            rc, message = update(ROOT, BASELINE, force=a.force)
            sys.stderr.write('check_emitter_member_count --update: %s%s\n'
                             % (message, _ratchet_suffix(ROOT)))
            return rc
        counts = {k: len(v) for k, v in measure(ROOT).items()}
        base = read_baseline(BASELINE)
    except Unparsable as exc:
        sys.stderr.write('check_emitter_member_count: %s%s\n'
                         % (exc, _ratchet_suffix(ROOT)))
        return 2
    problems = rises(counts, base)
    if problems:
        sys.stderr.write('check_emitter_member_count: %s%s\n%s\n'
                         % (' '.join(problems), _ratchet_suffix(ROOT), ADVICE))
        return 1 if a.strict else 0
    for k in COUNTERS:
        if counts[k] < base[k]:
            print('check_emitter_member_count: NOTE: %s FELL %d -> %d and is '
                  'not banked yet. Bank it with: python3 '
                  'scripts/check_emitter_member_count.py --update'
                  % (k, base[k], counts[k]))
    print('check_emitter_member_count: OK (%s)' % _counts_line(counts)
          + _ratchet_suffix(ROOT))
    return 0


if __name__ == '__main__':
    sys.exit(main())
