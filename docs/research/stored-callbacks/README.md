# Stored callbacks: probes and count for proposal 0224

Compiler: prerelease `r48-25714df8`, `--checked-disposal`. It implements none of v0.371.

| Probe | What it does | Result |
|---|---|---|
| `a_field` | event handler over a borrow of `h.F`; `move h.F` is sent | compiles; `handler 99`, the other domain's write |
| `b_direct` | handler over a local `q`; `move q` is sent | rejected (§28.14) |
| `c_alias` | handler over `var b := q;`; `move q` is sent | compiles; `handler 99` (#11185) |
| `d_holder` | handler over `h`, reading `h.F` when it runs | compiles; the field is empty when the handler runs |
| `e_block` | subscription ended by `do … end` before the transfer | compiles; correct |
| `f_replace` | `h.F` is overwritten under the subscription | compiles; the old value is disposed and flagged |
| `g_this` | `_ev +=` over a borrow of `_f`; the same method sends `move _f` | compiles; `handler 99` |
| `h_user` | `a_field` with a user class that stores the callback | compiles; `handler 99` |
| `i_reader` | a class that keeps a `scoped` borrow | compiles; `DisposedAccessException` after the other domain disposed the value |
| `j_reader_direct` | the same over a local `q`; `move q` is sent | rejected (§28.14) |
| `k_register` | `CancellationToken.Register` | compiles; `handler 99` |

Rerun: `bezelc --checked-disposal -o out probes/<name>.bzl && ./out`.

`python3 count.py`, from the repository root, lists programs in which a stored callback or `scoped` borrow is followed by a transfer in the same body. It reads syntax only. Result on `main` at 71bfb2059: 21,691 programs, 266 with a stored callback or borrow, 3 with a later transfer (`guide4_0014`, `s28_3_9_0158`, `s28_3_9_0159`).
