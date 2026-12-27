# Queries over fresh values: evidence for proposal 0226

Measured on 2026-12-27 with the prerelease compiler `r48-25714df8` and `--checked-disposal`. In the probes, `Item` prints `d1`, `d2` when it is disposed.

| Probe | Shape | Output |
|---|---|---|
| `h_wrap` | `for var w in "a  b c".Split(' ').Where(p) do` | `a b c` |
| `a_where` | `for var x in Make().Where(p) do` | `1 2 after`; the array is never disposed |
| `t1_bound` | `using var q := Make().Where(p);`, then a loop over `q` | the same |
| `t2_return` | a method that returns `Make().Where(p)`, then a loop over its result | the same |
| `t3_enum` | `using var e := Make().GetEnumerator();` | the same |
| `t4_consumed` | `Make().Where(p).Count()` | `2 after`; the array is never disposed |
| `t6_named`, `n5_desugar` | the array bound with `using var` first | every item is disposed once, before `after` |
| `b_field` | `for var x in new Cell().Items do` | runs; the cell is never disposed |
| `c_drain` | `for var x in Make().Drain() do` | runs |
| `n2_each` | `for var x in new Src().Each() do`, `Each` an iterator method that returns `IEnumerable<int>` | runs; the object is never disposed |

`shapes.py` counts the calls of a query operator, of `Drain()` and of a `GetEnumerator()` form on a fresh value. `loops.py` counts loop sources. Both are text searches and read no types. Run them from the repository root.
