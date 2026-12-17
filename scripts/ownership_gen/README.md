# The generated ownership oracle (#9543 foundation)

Ownership defects used to be found one shape at a time: a reviewer hand-built a probe
matrix, and every cell that still leaked became an issue. This directory replaces that
with a generator that enumerates the space, and it is the acceptance gate for the
managed-value migration of #9543: **zero new use-after-free, leaks non-increasing,
outputs unchanged.** It starts with function values.

| File | What it is |
|---|---|
| `gen.py` | Deterministic cell generator: one small Bezel program per cell, plus its expected stdout |
| `run.py` | Compiles every cell with `bezelc --sanitize=address` and runs it with leak detection; writes a TSV |
| `canary/leak.bzl` | The tiny program that leaks ON PURPOSE: `run.py` compiles it FIRST and refuses to run without a reported leak |
| `diff.py` | Compares two TSVs (base vs candidate) and exits 1 on any failing move |
| `baseline-fnval.tsv` | `run.py` on staging `r30-c1` = `8741aaedf` (the published shared build) |
| `baseline-illegal.tsv` | `run.py --illegal` on the same build |
| `../gate/tests/test_ownership_gen.py` | Build-free self-test (pregate runs it with the other gate self-tests) |

## Cells

Every program runs its body 200 times (the house leak oracle) and prints one number.
`gen.py` computes that number from the program's own arithmetic, never from a compiler.
So a cell catches a wrong value as well as a leak or an early free. Each program uses
only the stdlib names in `docs/Bezel_For_Code_Generation.md` §5. A cell that the spec
rejects is **pruned**: `pruned.tsv` records the reason and the section.

**`fnval`: function values (`() -> int`).** The full cross product of three axes.

- **Producer (14):**
  - a lambda capturing an `int` and a `string`;
  - a capture-free lambda;
  - static, record-receiver and class-receiver method references;
  - a lambda capturing a class local;
  - a call returning a function;
  - field, property-getter and `Array` element reads;
  - `??` of two;
  - a `case` arm binding;
  - generic `Id<T>` at a function type, over a call result and over a capturing lambda.
- **Position (22):**
  - a local, a reassigned local, a capture;
  - a per-step class field and a field that lives across all steps;
  - a record component, by construction and by `with`;
  - `Array` Add, indexer and literal;
  - `List` (pruned: not a stdlib type);
  - `LinkedList`, `Dictionary` indexer and `Add`, `Queue`, `Stack`;
  - return, `out`, by-value argument, `ref`;
  - discard, and a comparison operand.
- **Flow (8):**
  - straight-line, loop body;
  - `try` with a raise before the store, and after it;
  - early `return`, `finally`;
  - a later argument raises; the callee raises.

**`fnrec`: a function value in a record component.** These are the 57 shapes of the R47
fn-in-record review set (`/var/tmp/bezel-scratch/r47-c-fnrec/shapes.tsv`), written as 38
templates. Each template is crossed with the record kind (a body record, a positional
record, a nullable component) and two flows. `gen.SHAPES_COVERAGE` maps every row of that
file to its cell.

**`seed`: rev-c-m07's unwind seeds, generalised.** An argument passed when the callee
raises, or when a later argument raises. It is crossed with the value kind (record,
owning choice, owned class, function value, string) and the argument form (an inline
temporary or a named local).

**Pruning, by the spec (v0.361).**
- §28.3's sink rule keeps a function value with a non-empty source set out of every
  function-typed holder: a field, a record component, any collection slot, a return, an
  `out` location. A lambda that captures only an `int` and a `string` has an empty set
  (provenance clause 1), so it stays legal everywhere.
- A lambda or method reference that captures a class local (`c`) is legal only at a local,
  a capture, a by-value argument, `ref`, discard and comparison.
- §9.4: a positional record's components are read-only.
- Stdlib §4: `List<T>` is not defined.

## Running it

```sh
python3 scripts/ownership_gen/gen.py --out /var/tmp/bezel-scratch/<lane>/og
D=$(scripts/shared_build.sh path --tree <ref>)       # or a lane's build/bezelc
scripts/dev_heavy.sh probe python3 scripts/ownership_gen/run.py \
    --bezelc $D/bezelc --cells /var/tmp/bezel-scratch/<lane>/og --out cand.tsv --jobs 5
python3 scripts/ownership_gen/diff.py scripts/ownership_gen/baseline-fnval.tsv cand.tsv
# the illegal cells: every one must stay rejected
scripts/dev_heavy.sh probe python3 scripts/ownership_gen/run.py --illegal \
    --bezelc $D/bezelc --cells /var/tmp/bezel-scratch/<lane>/og --out cand-illegal.tsv
python3 scripts/ownership_gen/diff.py scripts/ownership_gen/baseline-illegal.tsv cand-illegal.tsv
```

- **Run time.** A whole run is about 2 minutes at `--jobs 5` (1816 cells).
- **Shared build pool.** Every compile goes through `scripts/build_token.sh`, so it takes a
  token from the machine-wide jobserver.
- **The ASan canary.** `run.py` compiles `canary/leak.bzl` FIRST, with the same
  `--sanitize=address --link=system` flags the cells use, and runs it with leak detection.
  If the leak is not reported, the run **aborts** (exit 2) and writes no table. The oracle
  trusts a cell that comes back `clean`, and a build that silently lost `--sanitize=address`
  compiles every cell WITHOUT instrumentation: every leak and every use-after-free would
  read as `clean`, `diff.py` would find no failing move and exit 0, and the gate would pass
  a build it never measured. The canary's leak is a property of the PROGRAM — 64 bytes
  from libc's `malloc` through an FFI declaration (§32.1), which nothing in Bezel owns —
  so it does not ride on a defect this campaign will fix, and it cannot stop leaking when
  the campaign succeeds. (`--illegal` mode is exempt: it compiles with `-c` and never
  executes anything, and the canary's check is about a RUN.)
- **`--illegal` rejects by DIAGNOSTIC.** An illegal cell must be rejected by a located
  diagnostic (`path:line:col: text`, the compiler's canonical form), not merely by a
  non-zero exit: a compiler that crashes exits non-zero too, and a crash is not a
  rejection. A compile that fails with no located diagnostic is classed `ice`, and
  `diff.py` reports `->ice` as a failing move.
- **LSan noise.** A leaking cell is re-run twice and keeps its smallest leak. Two
  back-to-back baseline runs gave 0 moves.
- **`diff.py` fails on:** clean->leak, a leak that grew, any move into
  uaf/double-free/other ASan error, a new crash, any stdout change, a cell that no longer
  compiles, a missing cell, and (for `--illegal` tables) a program that is newly accepted.
- **`diff.py` reports, without failing:** leak->clean, uaf->clean/leak, reject->compiles
  and new cells.

After a migration step lands, regenerate the baseline on the new staging tip and commit
it with the step.

## Baseline (staging `r30-c1` = `8741aaedf`)

**`baseline-fnval.tsv`: 1816 legal cells** (1636 fnval, 160 fnrec, 20 seed). 896
enumerated cells are pruned: 298 illegal, 598 not applicable.

| Class | Cells |
|---|---|
| clean | 1277 |
| leak | 402 (248 fnval, 150 fnrec, 4 seed) |
| use-after-free | **6** |
| wrong output | 0 |
| crash / ICE | 0 / 0 |
| reject (a spec-legal program the compiler refuses) | **131** |

**`baseline-illegal.tsv`: 254 illegal programs** (the sink-rule and `List` cells).
158 are rejected. **96 are accepted.**

### Defects on the baseline (not filed by this lane)

1. **UAF: a `with` component from a generic call result.** 6 cells,
   `fv__generic_T__record_with__*` (every flow):
   ```
   var r := r0 with(F := K.Id<() -> int>(K.Make(n, s)));
   r.F();
   ```
   This reads a closure that `bz_closure_release` has already freed. The same value is
   clean at `new FnRec(...)` and at every other position. The other producers at `with`
   only leak.
2. **Over-rejection: a set-erasing position with a capture-free set.** 129 cells,
   `fv__generic_T_lam__*`. `K.Id<() -> int>(lambda() => n + s.Length)` is rejected with
   "function value carries captured borrow(s)". The lambda captures only an `int` and a
   `string`, which contribute nothing to its source set (§28.3 provenance clause 1,
   v0.361), so the set-erasing position must admit it. The same lambda is accepted at
   every holder.
3. **Over-rejection: an unmarked move-only argument.** 2 cells,
   `sd__choice__local__*`. `KS.TakeOwn(a)`, with `a` an owning choice, is rejected with
   "write `M(move a)`". §15.3 (v0.361) says the argument is written unmarked and that
   `move` there is rejected.
4. **Silent acceptance: a capture-bearing closure in a collection.** 96 illegal cells,
   `fv__{lam_obj,mref_class}__{array_add,array_set,array_lit,linkedlist,dict_set,dict_add,queue,stack}__*`.
   A lambda or method reference whose source set is {a class local} is stored into a
   collection, and the compiler accepts it. §28.3's sink rule says "any collection slot" is
   a function-typed holder, which admits only a capture-free value. The field, record,
   return and `out` twins are rejected.
5. **Leak shapes, already the #9543 class.**
   - Every `case`-arm-bound function value leaks.
   - Every fnrec shape over the body record leaks.
   - The seed generalisation adds two inline-temporary leaks when a later argument
     raises: `sd__record__inline__later_arg_raises` (7290 B / 400) and
     `sd__string__inline__later_arg_raises` (7290 B / 400).
