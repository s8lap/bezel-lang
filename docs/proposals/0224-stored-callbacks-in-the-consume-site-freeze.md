# Proposal 0224 — Stored callbacks: a value they hold may not be transferred while they can still run

| | |
|---|---|
| **Status** | under-review — draft |
| **Tracking issue** | [#11184](https://github.com/s8lap/bezel-lang/issues/11184) |
| **Target documents** | spec §28.3.1 (K4.3, K5.1, K5.7), §28.3.9 (*Pending tasks*: the first paragraph, clause 8, the list of admitted transfers), §28.3.12 (clause 5, one phrase), §28.14 (*The caller's captures are storage-bounded*, *Quiescence*, the no-quiescence bullet), Appendix C.3 (one line). rationale §12.10 (one paragraph). code-generation reference (one entry). No grammar change and no standard-library change. |
| **Written against** | spec v0.371 |
| **Change class** | Design change (spec-change process §2): it rejects programs that compile today. |

Unprefixed § are language-spec sections at v0.371. ▲ marks proposed normative text. MEASURED marks a compiler probe or a count listed in §6.

## 0. Summary

An event handler may hold a borrow of an object that a field owns. Nothing stops the same method from sending that object to another domain while the handler can still run:

```bezel
var b := h.F!;
using var sub := ev.Subscribe(lambda(x) => Console.WriteLine(b.Name));
using var s := Domain.Spawn(Serve, (move h.F)!);   // accepted: another domain now owns the object
ev.Raise(1);                                       // a data race inside the handler
```

v0.371 closed this gap for tasks, and for callbacks given to a `TaskScope`. This proposal widens the `TaskScope` clause to everything given to a `scoped` parameter. No new concept is added.

## 1. The problem

§28.14 freezes the captured local source until the bounding object's scope ends. Here that is `h`, and `move h.F` does not consume `h`. *Field paths* follows the value out of `h.F`, but only for a live local borrow, and `b` is not used again. The handler is the one holder that neither rule reads.

A transfer sets no disposed flag, so checked mode does not catch the read. MEASURED on the r48 prerelease in checked mode:

| Program | Today |
|---|---|
| an event handler over `b`, then `move h.F` is sent (`a_field`) | compiles; the handler reads what the other domain wrote |
| the same with `CancellationToken.Register` (`k_register`) | the same |
| the same with a user class that stores a `scoped` callback (`h_user`) | the same |
| `_ev += lambda…` over a borrow of `_f`, then `move _f` is sent in the same method (`g_this`) | the same |
| `new Reader(scoped b)`, then the transfer, then a read (`i_reader`) | compiles; the read faults, or races if it comes earlier |
| the handler over a local `q`, then `move q` (`b_direct`) | rejected, as §28.14 requires |
| the handler over `var b := q;`, then `move q` (`c_alias`) | compiles, against §28.14: a compiler bug ([#11185](https://github.com/s8lap/bezel-lang/issues/11185)) |

## 2. The rule ▲

*Pending tasks* clause 8 becomes:

> ▲ 8. Stored callbacks and borrows. A value given to a `scoped` parameter ([§28.14](#sec-scoped-callback-parameters)) counts as a task started over what it holds: a callback's captures, or the borrow itself. It settles when the scope of the local that is its bounding object ends, and in a `TaskScope` also at a completed `Join()`. Where the bounding object is `this`, it stays pending to the end of the body. §28.14 freezes the captured local itself; this clause adds the value that a captured or stored borrow refers to (`var b := h.F!; using var sub := ev.Subscribe(lambda(x) => Show(b));`, then a transfer of `move h.F`).

The rest follows from the clauses that are there:

- Clause 2 covers a captured variable that is assigned again.
- Clause 3 says what is rejected. A transfer is; an overwrite, a disposal and a discard are not, because the disposed flag catches those. A `move` into another local or into an owned field is allowed too, and the borrow follows the value.
- Clause 7 covers joins, handlers and loops.

One item joins the list of admitted transfers that stay with the programmer:

> ▲ - A stored `async` callback was invoked before the scope of its bounding object ended, and its frame is still running ([§28.14](#sec-scoped-callback-parameters) *Quiescence*). A `TaskScope` drains its callbacks and has no such case.

Two sentences say today that a moved slot value is caught at run time, which is true of an overwrite and a disposal only. K5.7's parenthesis and §28.14's no-quiescence bullet are corrected:

> ▲ §28.14: a later overwrite or disposal of that slot is [K5.6](#sec-kernel-k5)'s posture […]. A `move` that takes the value out of the slot and transfers it sets no flag; in the same body it is rejected ([§28.3.9](#sec-pending-tasks) clause 8), and elsewhere it is under the domain clause ([K4.3](#sec-kernel-k4)).

The remedies are to end the subscription first, with `do … end` around it as §28.14 already recommends, or to make the transfer before subscribing.

## 3. Traced examples

| Program | Now | Then |
|---|---|---|
| `var b := h.F!; using var sub := ev.Subscribe(… b …); Send((move h.F)!);` | accepted, races | rejected |
| the subscription inside `do … end`, the transfer after it (`e_block`) | accepted | accepted |
| the transfer first, then the subscription over another value | accepted | accepted |
| `h.F := new Conn("x");` under the subscription (`f_replace`) | accepted; a later use faults | the same |
| `var c := move h.F;` under the subscription, `c` kept | accepted | accepted |
| the same, and then `Send(move c)` | accepted, races | rejected |
| the handler captures `h` and reads `h.F` when it runs (`d_holder`) | accepted; it finds the field empty | the same; the trust-admission report names the transfer |
| `var b := _f!; _ev += … b …; Send((move _f)!);` | accepted, races | rejected |
| `var b := _f!; _ev += … b …;`, and another method sends `move _f` | accepted | accepted; the programmer's, as for a task |
| `using var r := new Reader(scoped b); Send((move h.F)!);` | accepted | rejected |
| `return move h.F;` while `sub` is in scope | accepted | rejected, as `return q` is for a directly captured `q` |

The last row rejects a correct program, since `sub` ends before the caller sees the value. §28.14 has the same cost today, and the same remedy applies.

## 4. Cost

MEASURED: 21,691 programs in `tests/` and `examples/` were scanned by a syntactic script. 266 store a callback or a `scoped` borrow. In three of them the text after that contains a transfer: two are the rule corpus's own `TaskScope` cases, and one is an error example. No program is known to stop compiling. The scan does not read types, so the check should still run in counting mode before it becomes an error, together with the task rule's.

Words: clause 8 stays about the same length, since it loses its special case for `TaskScope`.

## 5. Alternatives

1. Leave it on trust and list it. It is the same race that proposal 0221 made an error for tasks, visible in one body, with no run-time check.
2. Freeze the slot itself while the subscription lives. It would reject overwrites that checked mode detects, and K5.6 leaves slots unfrozen for good reasons.
3. Events only. The other three routes have the same cause and need the same clause, and the narrower rule is longer to state.
4. Keep an `async` handler's captures pending to the end of the body. It would close the one item left on trust, but it would reject a transfer after `await ev.RaiseAsync(x)` and the end of the subscription, which is correct code with no other way to write it.

Kernel: a derivation from K5.1, as proposal 0221's is. K5.7 already holds that a stored callback's invocation cannot be seen from the body. No axiom changes. Soundness rests on proposal 0221's argument: a stored callback does no more than a pending task may do, namely read what it holds at any moment until it settles. That argument was measured for tasks; the `scoped` form was not modelled.

Implementation: the task rule's fact with another start and another end. It should be built with [#11182](https://github.com/s8lap/bezel-lang/issues/11182), which already needs both for `TaskScope`.

## 6. Evidence

`docs/research/stored-callbacks/`: eleven probes, what the r48 prerelease does with each, and the counting script.

## 7. Decisions

1. Accept the wider clause 8? Recommended: yes.
2. Leave a running `async` handler with the programmer (§5, alternative 4)? Recommended: yes.

## 8. Critique record

None yet.
