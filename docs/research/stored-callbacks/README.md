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
| `h_user` | `a_field` with a user class that stores the callback | compiles; `handler 99` or `DisposedAccessException`, depending on the run |
| `i_reader` | a class that keeps a `scoped` borrow | compiles; either, as `h_user` |
| `j_reader_direct` | the same over a local `q`; `move q` is sent | rejected (§28.14) |
| `k_register` | `CancellationToken.Register` | compiles; `handler 99` |
| `l_pin` | the callback is bounded by `using var ev := pub.Ev;` in a block | compiles; `handler 99` |
| `m_pin_crash` | the same, with the captured local in the block and no transfer | compiles; crashes in both modes (#11189) |
| `n_self_transfer` | the handler itself sends `move h.F` and is invoked again | compiles; `handler 7`, then `handler 99` |
| `o_other_handler` | a second handler makes the transfer | compiles; the first handler prints 99 after the transfer |
| `p_moved_out` | the event source is moved out of its bounding object | compiles; `handler 99` |
| `q_task_lambda` | a lambda that returns a task, on an `AsyncEventSource` | compiles; `show 99` |
| `r_methodref` | the handler is a method reference on `h.F!` | compiles; `on 99` |
| `s_ctor_sub` | the constructor subscribes, another method sends | compiles; `handler 99` |
| `t_dispose_sub` | the subscription is disposed before the transfer | compiles; correct |
| `u_async_cb` | `await ev.RaiseAsync(x)`, the end of the subscription, then the transfer | compiles; correct |
| `v_return` | `return (move h.F)!` under the subscription | compiles; correct |
| `w_token` | the callback is bounded by `using var tok := src.Token;` | compiles; crashes (#11189) |
| `x_callee` | a method called under the subscription sends the value | compiles; `handler 99` |
| `y_chain_pin` | `using var p := o.P; p.Ev.Add(…)`, the bound a pin at the head of a chain | compiles; crashes (#11189) |
| `z_getter` | the borrow is read through a getter, the callback is bounded by `this` | compiles; `handler 99` or `DisposedAccessException`, depending on the run |

`d_holder` and `f_replace` print nothing from the handler: `Raise` drops an exception that a handler throws (#11188). Probes `l_pin` to `z_getter` were written by the critic.

Rerun: `bezelc --checked-disposal -o out probes/<name>.bzl && ./out`.

`python3 count.py`, from the repository root, lists method bodies in which a stored callback or `scoped` borrow is followed by a `move` or by a `return` of a name. It reads syntax only. Result on `main` at 71bfb2059: 21,691 programs, 244 bodies that store one, 4 with a later `move` out of a field, 4 with a later `move` of a local, and 14 with a later `return` of a name.
