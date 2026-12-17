"""Self-test for scripts/ownership_gen/ (build-free, no real bezelc).

The generated ownership oracle is the #9543 migration's acceptance gate, so a
change to its generator, its classifier or its comparer silently changes what
"no regression" means.  This suite pins:

  * generation is byte-deterministic, and the committed baseline table covers
    exactly the cells the generator emits (no drift between the two);
  * every enumerated cell is either generated or pruned with a reason that says
    whether it is illegal (with a spec section) or not applicable;
  * the expected values are the programs' own arithmetic: a few are recomputed
    here independently of the generator's tables;
  * every row of the R47 fn-in-record shape set maps to a generated cell;
  * run.py's classifier: uaf / dfree / asan / crash / wrong / leak / clean and
    reject / ice, and an end-to-end run over a FAKE bezelc;
  * diff.py's transitions and its exit status: every failing move fails, every
    improvement passes.
"""
import contextlib
import importlib.util
import io
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
GEN_DIR = ROOT / 'scripts' / 'ownership_gen'


def _load(stem):
    # Loaded under a unique module name: `gen`, `run` and `diff` are names other
    # self-tests in this discovery process could also cache in sys.modules.
    spec = importlib.util.spec_from_file_location('ownership_gen_' + stem, GEN_DIR / (stem + '.py'))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


gen = _load('gen')
run = _load('run')
diff = _load('diff')


def _legal():
    return [c for c in gen.all_cells() if c[4] is None]


class GeneratorTest(unittest.TestCase):
    def test_deterministic_bytes(self):
        with tempfile.TemporaryDirectory() as a, tempfile.TemporaryDirectory() as b:
            gen.write(a)
            gen.write(b)
            for rel in ('manifest.tsv', 'pruned.tsv'):
                self.assertEqual((pathlib.Path(a) / rel).read_bytes(),
                                 (pathlib.Path(b) / rel).read_bytes(), rel)
            names = sorted(os.listdir(os.path.join(a, 'cells')))
            self.assertEqual(names, sorted(os.listdir(os.path.join(b, 'cells'))))
            for n in names:
                self.assertEqual((pathlib.Path(a) / 'cells' / n).read_bytes(),
                                 (pathlib.Path(b) / 'cells' / n).read_bytes(), n)

    def test_every_cell_generated_or_pruned_with_reason(self):
        names = set()
        for name, axes, prog, expected, reason in gen.all_cells():
            self.assertNotIn(name, names)
            names.add(name)
            if reason is not None:
                self.assertIsNone(expected, name)
                self.assertTrue(reason.startswith(('illegal: ', 'n/a: ')), name)
                if reason.startswith('illegal: '):
                    self.assertIn('§', reason, name)
                else:
                    self.assertIsNone(prog, name)
            else:
                self.assertIsNone(reason)
                self.assertTrue(expected.isdigit(), name)
                self.assertIn('for var i in 0..<%d do' % gen.ITER, prog)
                self.assertIn('Console.WriteLine(', prog)

    def test_baseline_covers_exactly_the_generated_cells(self):
        base = GEN_DIR / 'baseline-fnval.tsv'
        rows, _order = diff.read(str(base))
        legal = {c[0]: c[3] for c in _legal()}
        self.assertEqual(set(rows), set(legal))
        for name, r in rows.items():
            self.assertEqual(r['expected'], legal[name], name)

    def test_illegal_baseline_covers_exactly_the_illegal_programs(self):
        rows, _order = diff.read(str(GEN_DIR / 'baseline-illegal.tsv'))
        illegal = {c[0] for c in gen.all_cells() if c[4] is not None and c[2] is not None}
        self.assertEqual(set(rows), illegal)
        self.assertTrue(all(r['class'] in ('rejected', 'accepted') for r in rows.values()))

    def test_expected_values_recomputed_independently(self):
        legal = {c[0]: c[3] for c in _legal()}
        v = [i + len(str(i)) + 1 for i in range(200)]      # n + $"s{n}".Length
        self.assertEqual(legal['fv__lam_cap__local__straight'], str(sum(v)))
        self.assertEqual(legal['fv__lam_cap__local__loop'], str(3 * sum(v)))
        self.assertEqual(legal['fv__mref_static__ref__straight'], str(200 * (7 + 7)))
        self.assertEqual(legal['fv__lam_cap__reassigned__straight'],
                         str(sum(i + v[i] for i in range(200))))
        self.assertEqual(legal['fv__mref_static__comparison__straight'], str(200 * 3))
        self.assertEqual(legal['fv__lam_cap__comparison__straight'], str(200 * 1))
        self.assertEqual(legal['fv__lam_cap__by_value_arg__callee_raises'],
                         str(sum(1000 if i % 2 == 0 else v[i] for i in range(200))))
        self.assertEqual(legal['fv__lam_cap__local__try_before'],
                         str(sum(1000 if i % 3 == 0 else v[i] for i in range(200))))
        self.assertEqual(legal['fv__lam_cap__local__finally'],
                         str(sum(v[i] + 100 + (1000 if i % 4 == 0 else 0) for i in range(200))))
        self.assertEqual(legal['fr__store_self__body__loop'], str(sum(2 * (i + 9) for i in range(200))))
        self.assertEqual(legal['sd__record__inline__callee_raises'], '200')

    def test_sink_rule_prunes_capture_bearing_values_from_holders(self):
        pruned = {c[0]: c[4] for c in gen.all_cells() if c[4] is not None}
        self.assertIn('§28.3', pruned['fv__lam_obj__dict_set__straight'])
        self.assertIn('§28.3', pruned['fv__mref_class__return__loop'])
        self.assertIn('List<T>', pruned['fv__lam_cap__list__straight'])
        legal = {c[0] for c in _legal()}
        # ...but a local, a call-bounded argument and a `ref` local stay legal
        for p in ('local', 'by_value_arg', 'ref', 'capture', 'comparison', 'discard'):
            self.assertIn('fv__lam_obj__%s__straight' % p, legal)

    def test_shapes_coverage_maps_every_shape_to_a_cell(self):
        legal = {c[0] for c in _legal()}
        probes = [p for p, _cell in gen.SHAPES_COVERAGE]
        self.assertEqual(len(probes), 57)
        self.assertEqual(len(set(probes)), 57)
        for probe, cell in gen.SHAPES_COVERAGE:
            self.assertIn(cell, legal, probe)


class RunClassifierTest(unittest.TestCase):
    LEAK = 'SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s).\n'

    def test_classes(self):
        c = run.classify_run
        self.assertEqual(c(0, '5\n', '', '5')[0], 'clean')
        self.assertEqual(c(run.LEAK_EXIT, '5\n', self.LEAK, '5')[:4], ('leak', '5', 12800, 200))
        self.assertEqual(c(run.LEAK_EXIT, '6\n', self.LEAK, '5')[0], 'wrong')
        self.assertEqual(c(0, '6\n', '', '5')[0], 'wrong')
        self.assertEqual(c(1, '', 'ERROR: AddressSanitizer: heap-use-after-free on address 0x1',
                           '5')[0], 'uaf')
        self.assertEqual(c(1, '', 'ERROR: AddressSanitizer: attempting double-free on 0x1',
                           '5')[0], 'dfree')
        r = c(1, '', 'ERROR: AddressSanitizer: heap-buffer-overflow on address', '5')
        self.assertEqual((r[0], r[4]), ('asan', 'heap-buffer-overflow'))
        # a non-zero exit with no sanitizer report is a crash, even with a leak
        self.assertEqual(c(3, '5\n', self.LEAK, '5')[0], 'crash')
        self.assertEqual(c(134, '', '', '5')[0], 'crash')

    def test_compile_classes(self):
        self.assertEqual(run.classify_compile(0, ''), (None, ''))
        cls, diag = run.classify_compile(1, '/x/cells/a.bzl:3:4: no such method `Foo`\n')
        self.assertEqual((cls, diag), ('reject', '3:4: no such method `Foo`'))
        self.assertEqual(run.classify_compile(-11, '')[0], 'ice')
        self.assertEqual(run.classify_compile(1, 'a.bzl:1:1: internal: unexpected\n')[0], 'ice')

    def test_end_to_end_with_a_fake_compiler(self):
        fake = r'''#!/bin/bash
src="$1"; out=""
while [ $# -gt 0 ]; do [ "$1" = -o ] && out="$2"; shift; done
case "$src" in
  *reject*) echo "$src:1:1: rejected here"; exit 1;;
esac
exp=$(grep -o 'EXPECT [0-9]*' "$src" | cut -d' ' -f2)
cat > "$out" <<EOS
#!/bin/bash
echo $exp
case "$src" in *canary*) echo 'ERROR: LeakSanitizer: detected memory leaks' >&2; echo 'SUMMARY: AddressSanitizer: 64 byte(s) leaked in 1 allocation(s).' >&2; exit 86;; esac
case "$src" in *leaky*) echo 'SUMMARY: AddressSanitizer: 64 byte(s) leaked in 1 allocation(s).' >&2; exit 86;; esac
case "$src" in *freed*) echo 'ERROR: AddressSanitizer: heap-use-after-free on address' >&2; exit 86;; esac
exit 0
EOS
chmod +x "$out"
'''
        with tempfile.TemporaryDirectory() as d:
            bz = os.path.join(d, 'bezelc')
            with open(bz, 'w') as f:
                f.write(fake)
            os.chmod(bz, 0o755)
            cells = os.path.join(d, 'g')
            os.makedirs(os.path.join(cells, 'cells'))
            names = ['a_ok', 'b_leaky', 'c_freed', 'd_reject']
            with open(os.path.join(cells, 'manifest.tsv'), 'w') as f:
                f.write('\t'.join(('cell',) + gen.AXES + ('expected', 'program')) + '\n')
                for n in names:
                    with open(os.path.join(cells, 'cells', n + '.bzl'), 'w') as p:
                        p.write('// EXPECT 42\n')
                    f.write('\t'.join([n, 'fnval', 'fn', 'p', 'q', 'straight', '42',
                                       'cells/%s.bzl' % n]) + '\n')
            out = os.path.join(d, 'r.tsv')
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                rc = run.main(['--bezelc', bz, '--cells', cells, '--out', out, '--jobs', '2',
                               '--no-token', '--work', os.path.join(d, 'w'), '--rerun-leaks', '1'])
            self.assertEqual(rc, 0)
            rows, order = diff.read(out)
            self.assertEqual(order, names)
            self.assertEqual([rows[n]['class'] for n in names], ['clean', 'leak', 'uaf', 'reject'])
            self.assertEqual(rows['b_leaky']['leak_bytes'], '64')

    def test_the_asan_canary_refuses_a_build_whose_sanitizer_is_not_on(self):
        """A build whose sanitizer is NOT on must not be measured.

        The oracle trusts a cell that comes back `clean`.  A build that
        silently lost `--sanitize=address` compiles every cell WITHOUT
        instrumentation, so every leak and every use-after-free reads as
        `clean`, `diff.py` finds no failing move and exits 0, and the gate
        passes a build it never measured.  So run.py compiles the tiny
        KNOWN-LEAKING program `canary/leak.bzl` FIRST and ABORTS (exit 2)
        when the leak is not reported - and writes no table at all.
        """
        fake = r'''#!/bin/bash
src="$1"; out=""
while [ $# -gt 0 ]; do [ "$1" = -o ] && out="$2"; shift; done
cat > "$out" <<EOS
#!/bin/bash
exit 0
EOS
chmod +x "$out"
'''
        with tempfile.TemporaryDirectory() as d:
            bz = os.path.join(d, 'bezelc')
            with open(bz, 'w') as f:
                f.write(fake)
            os.chmod(bz, 0o755)
            cells = os.path.join(d, 'g')
            os.makedirs(os.path.join(cells, 'cells'))
            with open(os.path.join(cells, 'manifest.tsv'), 'w') as f:
                f.write('\t'.join(('cell',) + gen.AXES + ('expected', 'program')) + '\n')
                with open(os.path.join(cells, 'cells', 'a_ok.bzl'), 'w') as p:
                    p.write('// EXPECT 42\n')
                f.write('\t'.join(['a_ok', 'fnval', 'fn', 'p', 'q', 'straight', '42',
                                   'cells/a_ok.bzl']) + '\n')
            out = os.path.join(d, 'r.tsv')
            err = io.StringIO()
            with contextlib.redirect_stdout(io.StringIO()), \
                    contextlib.redirect_stderr(err):
                rc = run.main(['--bezelc', bz, '--cells', cells, '--out', out, '--jobs', '2',
                               '--no-token', '--work', os.path.join(d, 'w')])
            self.assertEqual(rc, 2, 'the run must ABORT when the canary does not leak')
            self.assertIn('ASAN CANARY FAILED', err.getvalue())
            self.assertFalse(os.path.exists(out),
                             'a refused run must write NO table')

    def test_an_illegal_cell_must_be_rejected_BY_A_DIAGNOSTIC(self):
        """A non-zero exit is not a rejection: a compiler CRASH is not one.

        `--illegal` mode decides whether the spec's rejection was enforced.
        A compile that fails with no LOCATED diagnostic - a crash banner, an
        empty message - has enforced nothing, so the cell is `ice`, not
        `rejected`; `diff.py` reports `->ice` as a failing move.
        """
        fake = r'''#!/bin/bash
src="$1"; out=""
while [ $# -gt 0 ]; do [ "$1" = -o ] && out="$2"; shift; done
case "$src" in
  *diag_ok*) echo "$src:3:4: borrow of `c` would outlive its source"; exit 1;;
  *diag_missing*) echo "Segmentation fault (core dumped)"; exit 1;;
esac
exit 0
'''
        with tempfile.TemporaryDirectory() as d:
            bz = os.path.join(d, 'bezelc')
            with open(bz, 'w') as f:
                f.write(fake)
            os.chmod(bz, 0o755)
            cells = os.path.join(d, 'g')
            os.makedirs(os.path.join(cells, 'cells'))
            names = ['a_diag_ok', 'b_diag_missing']
            with open(os.path.join(cells, 'illegal.tsv'), 'w') as f:
                f.write('\t'.join(('cell',) + gen.AXES + ('expected', 'program')) + '\n')
                for n in names:
                    with open(os.path.join(cells, 'cells', n + '.bzl'), 'w') as p:
                        p.write('// illegal\n')
                    f.write('\t'.join([n, 'fnval', 'fn', 'p', 'q', 'straight', '',
                                       'cells/%s.bzl' % n]) + '\n')
            out = os.path.join(d, 'r.tsv')
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                rc = run.main(['--bezelc', bz, '--cells', cells, '--out', out, '--illegal',
                               '--jobs', '2', '--no-token', '--work', os.path.join(d, 'w')])
            self.assertEqual(rc, 0)
            rows, _order = diff.read(out)
            self.assertEqual(rows['a_diag_ok']['class'], 'rejected',
                             'a located diagnostic IS a rejection')
            self.assertEqual(rows['b_diag_missing']['class'], 'ice',
                             'a failure with no located diagnostic is NOT a rejection')


def _row(name, cls, out='5', lb='0', la='0'):
    return {'cell': name, 'class': cls, 'stdout': out, 'leak_bytes': lb, 'leak_allocs': la}


class DiffTest(unittest.TestCase):
    def test_transitions(self):
        m = diff.moves
        self.assertEqual(m(_row('x', 'clean'), _row('x', 'leak', lb='64', la='1')), ['clean->leak'])
        self.assertEqual(m(_row('x', 'leak', lb='64', la='1'), _row('x', 'clean')), ['leak->clean'])
        self.assertEqual(m(_row('x', 'leak', lb='64', la='1'), _row('x', 'leak', lb='96', la='1')),
                         ['leak-grew'])
        self.assertEqual(m(_row('x', 'leak', lb='96', la='2'), _row('x', 'leak', lb='64', la='1')),
                         ['leak-shrank'])
        self.assertEqual(m(_row('x', 'leak', lb='64', la='1'), _row('x', 'uaf', out='')), ['leak->uaf'])
        self.assertEqual(m(_row('x', 'clean'), _row('x', 'uaf', out='')), ['->uaf'])
        self.assertEqual(m(_row('x', 'uaf', out=''), _row('x', 'clean')), ['uaf->clean'])
        self.assertEqual(m(_row('x', 'clean'), _row('x', 'wrong', out='6')), ['output'])
        self.assertEqual(m(_row('x', 'clean'), _row('x', 'clean', out='6')), ['output'])
        self.assertEqual(m(_row('x', 'wrong', out='6'), _row('x', 'clean')), ['wrong->ok'])
        self.assertEqual(m(_row('x', 'clean'), _row('x', 'reject', out='')), ['->reject'])
        self.assertEqual(m(_row('x', 'reject', out=''), _row('x', 'clean')), ['reject->compiles'])
        self.assertEqual(m(_row('x', 'clean'), _row('x', 'crash', out='')), ['->crash'])
        self.assertEqual(m(_row('x', 'clean'), None), ['missing'])
        self.assertEqual(m(None, _row('x', 'clean')), ['new'])
        self.assertEqual(m(_row('x', 'leak', lb='64', la='1'), _row('x', 'leak', lb='64', la='1')), [])

    def _tables(self, d, base, cand):
        paths = []
        for nm, rows in (('b.tsv', base), ('c.tsv', cand)):
            p = os.path.join(d, nm)
            run.write_tsv(p, rows)
            paths.append(p)
        return paths

    def test_exit_status(self):
        with tempfile.TemporaryDirectory() as d:
            ok = self._tables(d, [_row('a', 'leak', lb='64', la='1'), _row('b', 'uaf', out='')],
                              [_row('a', 'clean'), _row('b', 'leak', lb='8', la='1')])
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(diff.main(ok + ['--quiet']), 0)
        for cand in ([_row('a', 'leak', lb='64', la='1')],
                     [_row('a', 'uaf', out='')],
                     [_row('a', 'clean', out='9')],
                     [_row('a', 'reject', out='')],
                     []):
            with tempfile.TemporaryDirectory() as d:
                bad = self._tables(d, [_row('a', 'clean')], cand)
                with contextlib.redirect_stdout(io.StringIO()):
                    self.assertEqual(diff.main(bad + ['--quiet']), 1, cand)

    def test_cli(self):
        with tempfile.TemporaryDirectory() as d:
            paths = self._tables(d, [_row('a', 'clean')], [_row('a', 'leak', lb='1', la='1')])
            p = subprocess.run([sys.executable, str(GEN_DIR / 'diff.py')] + paths,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.assertEqual(p.returncode, 1)
            self.assertIn(b'FAIL clean->leak: 1', p.stdout)


if __name__ == '__main__':
    unittest.main()
