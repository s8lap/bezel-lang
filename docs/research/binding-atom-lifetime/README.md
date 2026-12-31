# Owned values in a binding atom: evidence

Probes and counts behind [proposal 0228](../../proposals/0228-binding-atom-values-live-with-the-statement.md). Compiler: the prerelease `r48-25714df8`, with `--checked-disposal`, 2026-12-31. The probes share one set of classes: an `Item` prints `end N` when it is disposed, and a `Probe` reads the `Item` that it borrows in its destructor.

| Probe | Expression | Printed |
|---|---|---|
| `a_atom_order` | `(var r := Make(1); r.N) + Say("after")` | `end 1`, `after`, `2` |
| `b_plain_order` | `Make(1).N + Say("after")` | `end 1`, `after`, `2`. The spec asks for `after`, `end 1` (K8.1) |
| `c_atom_lend` | `Console.WriteLine((var r := Make(1); r).N)` | rejected: the borrow leaves the atom |
| `d_plain_lend` | `Console.WriteLine(new Cell().F.N)` | `3`. The `Cell` is never disposed ([#7402](https://github.com/s8lap/bezel-lang/issues/7402)) |
| `e_atom_outlive` | `var q := (var r := Make(1); r);` | rejected: the borrow leaves the atom |
| `f_plain_outlive` | `var q := new Cell().F;` | accepted, although the spec rejects it (K8.4, #7402) |
| `g_atom_eat` | `(var p := new Probe(x); p.Get()) + Eat(move x)` | `probe sees 7`, `14` |
| `h_plain_eat` | `new Probe(x).Get() + Eat(move x)` | `probe sees 7`, `14`. The spec ends the `Probe` after `Eat` |
| `i_case_order` | `(case Make(1) of var r => r.N) + Say("after")` | `end 1`, `after`, `2` |
| `j_atom_consume` | `(var r := Make(1); Eat(move r)) + Say("after")` | `after`, `2`. `Eat` does not dispose its parameter in an `=>` body ([#9133](https://github.com/s8lap/bezel-lang/issues/9133)) |
| `k_atom_probe` | `Console.WriteLine((var i := new Item(5); new Probe(i).Get()))` | `probe sees 5`, `end 5`, `5` |
| `l_atom_lock` | `(var g := m.Acquire(); 1) + (var h := m.Acquire(); 2)` | `3` |
| `n_two` | `Console.WriteLine((var a := Make(1); var b := Make(2); a.N + b.N))` | `end 2`, `end 1`, `3` |

`count.py` lists the tests and rule cases that have a binding atom with an owned clause: 37 files of the 133 that use the form. In 30 of them such an atom stands inside a larger expression, where proposal 0228 moves the disposal. No standard-library example, guide or program of the [ergonomics study](../ergonomics-study/) has one.
