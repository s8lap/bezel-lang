# The self-returning enumerator: evidence

Probes and counts behind [proposal 0227](../../proposals/0227-no-self-returning-enumerator.md). Compiler: the prerelease `r48-25714df8`, with `--checked-disposal`, 2026-12-27.

| Probe | Result |
|---|---|
| `a_self_twice.bzl`: a named object that is its own enumerator, looped over twice | `first 3`, `second 0`, no error. The destructor runs at the end of `Main` and not at the end of the loop ([#11035](https://github.com/s8lap/bezel-lang/issues/11035)) |
| `a_self_twice.bzl` with the member declared `owned IEnumerator<int>`, as the interface spells it | rejected: "a borrow cannot be returned as an `owned` value". Rule case `s29_1_0005` fails for the same reason |
| `b_cursor.bzl`: `GetEnumerator()` returns `new Cursor(this)` | runs. Each loop starts afresh, and each cursor and each bag is closed once |
| `c_lines.bzl`: a reader that is read once, through a method with `yield return` | runs. The reader is closed once |
| `d_iterator_body.bzl`: `yield return` in `GetEnumerator()` itself | "not yet implemented: codegen for this for statement" at the loop |
| `e_no_enumerable_listed.bzl`: a class that lists only `IEnumerator<int>` and returns `this` at its own type | runs. Spec §29 rejects the loop: "there is no duck-typing fallback" |
| `f_header_then_rest.bzl`: one loop with `break`, then a second loop, over two calls of `Lines()` on a named reader | runs. The second loop goes on at line 2, and the reader is closed once |

`count.py` lists the files in which an enumerator member returns `this`: 26 compiler tests and 11 rule cases. No document, library type or compiler source has one, and no asynchronous or owning form occurs.
