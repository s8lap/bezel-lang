#!/usr/bin/env python3
"""check_aot_support_includes.py - keep the compiler's internal headers out of
the headers that nearly every test includes.

WHY. Some 5000 of the 5900 test files include tests/support/aot_support.hpp.
Until R49 it included the JIT harness header, and through it the parser, the
AST, sema, ownership and codegen. A one-line change in src/sema/SemaContext.hpp
therefore recompiled about 5400 test objects, of which only some 800 include a
sema header for themselves. This check fails when one of the shared headers
reaches such a header again, directly or through any chain of includes.

WHAT IT READS. The #include lines, as text, resolved the way the test build
resolves them: the including file's directory, then tests/, then src/. An
#include inside an #if branch counts, whichever branch the build takes. A
header of the LLVM or the standard library is not followed.

REMEDY. Do not include the internal header from the shared one. A test that
needs it includes it itself; an options or result type that the harness passes
on belongs in a header of its own, such as src/support/CodegenOptions.hpp.

Usage:  scripts/check_aot_support_includes.py [--strict] [--self-test]
Exit 0 = no shared header reaches an internal header. Exit 1 = one does.
Exit 2 = the check could not measure (a shared header is missing, or an
include that names a src/ directory does not resolve). --strict is accepted for
the ratchet sweep; there is no baseline, so the check is always strict.
"""

import os
import re
import sys
import tempfile

try:
    from ratchet_identity import suffix as _ratchet_suffix
except ImportError:
    def _ratchet_suffix(*_a, **_k):
        return (' [tree=unknown checker=unknown'
                ' (scripts/ratchet_identity.py is missing)]')

NAME = 'check_aot_support_includes'
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# The headers that a test needs only to run the compiler and check the result.
SHARED = (
    'tests/support/aot_support.hpp',
    'tests/support/aot_result_asserts.hpp',
    'tests/test_harness.hpp',
)
INTERNAL_DIRS = ('src/sema/', 'src/parser/', 'src/ast/', 'src/ownership/',
                 'src/codegen/')

_INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*(["<])([^">]+)[">]', re.M)
_BLOCK_COMMENT = re.compile(r'/\*.*?\*/', re.S)


class CannotMeasure(Exception):
    pass


def includes_of(repo, path):
    """The repo-relative paths of the project headers that path includes."""
    with open(os.path.join(repo, path), encoding='utf-8') as f:
        text = _BLOCK_COMMENT.sub('', f.read())
    out = []
    for quote, name in _INCLUDE.findall(text):
        search = ['tests', 'src']
        if quote == '"':
            search.insert(0, os.path.dirname(path))
        for d in search:
            candidate = os.path.normpath(os.path.join(d, name))
            if os.path.isfile(os.path.join(repo, candidate)):
                out.append(candidate)
                break
        else:
            top = name.split('/')[0]
            if '/' in name and os.path.isdir(os.path.join(repo, 'src', top)):
                raise CannotMeasure('%s includes %s, which does not resolve'
                                    % (path, name))
    return out


def violations(repo):
    """One include chain, shared header first, per internal header reached."""
    found = []
    for shared in SHARED:
        if not os.path.isfile(os.path.join(repo, shared)):
            raise CannotMeasure('%s does not exist' % shared)
        chains = {shared: [shared]}
        queue = [shared]
        while queue:
            path = queue.pop(0)
            if path.startswith(INTERNAL_DIRS):
                found.append(chains[path])
                continue        # report the way in, not what lies behind it
            for target in includes_of(repo, path):
                if target not in chains:
                    chains[target] = chains[path] + [target]
                    queue.append(target)
    return found


def self_test():
    clean = {
        'tests/support/aot_support.hpp':
            '#include <string>\n#include "support/jit_result.hpp"\n'
            '// #include "sema/SemaContext.hpp"\n'
            '/*\n#include "sema/SemaContext.hpp"\n*/\n'
            '#include "llvm/ADT/StringRef.h"\n',
        'tests/support/aot_result_asserts.hpp': '#include "jit_result.hpp"\n',
        'tests/test_harness.hpp': '#include <vector>\n',
        'tests/support/jit_result.hpp': '#include "support/Diagnostic.hpp"\n',
        'src/support/Diagnostic.hpp': '',
        'src/sema/SemaContext.hpp': '#include "ast/Node.hpp"\n',
        'src/ast/Node.hpp': '',
        'src/parser/Parser.hpp': '',
        'src/ownership/Ownership.hpp': '',
        'src/codegen/LlvmBackend.hpp': '',
    }
    asserts = 'tests/support/aot_result_asserts.hpp'
    result = 'tests/support/jit_result.hpp'
    cases = [('a clean tree', {}, 0)]
    for h in ('sema/SemaContext', 'ast/Node', 'parser/Parser',
              'ownership/Ownership', 'codegen/LlvmBackend'):
        cases.append(('a direct include of %s.hpp' % h,
                      {asserts: '#include "%s.hpp"\n' % h}, 1))
    cases += [
        # jit_result.hpp is reached from two shared headers.
        ('an include two headers away',
         {result: '#include "sema/SemaContext.hpp"\n'}, 2),
        ('an angle-bracket include',
         {asserts: '#include <sema/SemaContext.hpp>\n'}, 1),
        ('an indented include in an #if branch',
         {asserts: '#if 0\n  #  include "../../src/ast/Node.hpp"\n#endif\n'}, 1),
        ('an include that does not resolve',
         {asserts: '#include "sema/Gone.hpp"\n'}, None),
        ('a missing shared header', {'tests/test_harness.hpp': None}, None),
    ]
    failed = 0
    with tempfile.TemporaryDirectory(prefix='aot-includes-selftest-') as root:
        for i, (label, change, want) in enumerate(cases):
            repo = os.path.join(root, str(i))
            for path, text in dict(clean, **change).items():
                if text is None:
                    continue
                full = os.path.join(repo, path)
                os.makedirs(os.path.dirname(full), exist_ok=True)
                with open(full, 'w', encoding='utf-8') as f:
                    f.write(text)
            try:
                got = len(violations(repo))
            except CannotMeasure:
                got = None
            if got != want:
                sys.stderr.write('%s --self-test: FAIL: %s: expected %s, got '
                                 '%s (None = cannot measure)\n'
                                 % (NAME, label, want, got))
                failed += 1
    if failed:
        return 1
    print('%s --self-test: PASS (%d cases)' % (NAME, len(cases)))
    return 0


def main(argv):
    unknown = set(argv) - {'--strict', '--self-test'}
    if unknown:
        sys.stderr.write('%s: unknown argument %s\n'
                         % (NAME, ' '.join(sorted(unknown))))
        return 2
    if '--self-test' in argv:
        return self_test()
    try:
        found = violations(REPO)
    except CannotMeasure as e:
        sys.stderr.write('%s: CANNOT MEASURE: %s%s\n'
                         % (NAME, e, _ratchet_suffix(REPO)))
        return 2
    if found:
        print('%s: FAIL: %d include chain(s) from a shared test header to an '
              'internal header%s' % (NAME, len(found), _ratchet_suffix(REPO)))
        for chain in found:
            print('  ' + ' -> '.join(chain))
        print('  An edit to that header would recompile nearly every test. '
              'See REMEDY in scripts/%s.py.' % NAME)
        return 1
    print('%s: OK (%d shared headers reach no internal header)%s'
          % (NAME, len(SHARED), _ratchet_suffix(REPO)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
