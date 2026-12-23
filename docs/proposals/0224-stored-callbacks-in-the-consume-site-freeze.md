# Proposal 0224 — Stored callbacks: a value they hold may not be transferred while they can still run

| | |
|---|---|
| **Status** | graduated-v0.372 — 2026-12-23, with the decisions in §7 (spec §28.3.9 *Pending tasks* clause 8, §28.14); compiler half outstanding |
| **Tracking issue** | [#11184](https://github.com/s8lap/bezel-lang/issues/11184), [#11189](https://github.com/s8lap/bezel-lang/issues/11189) |
| **Target documents** | spec §28.3.1 (K4.3, K5.1, K5.5, K5.7), §28.3.8 (the domain clause and *Reach*), §28.3.9 (*Pending tasks*; *Scope* clause 1), §28.3.12 (clauses 1 and 5), §28.14 (*The caller's captures are storage-bounded*, the registration-lifetime residual, *Quiescence*, the no-quiescence bullet), §28.15 (*The freeze*), §30.14, Appendix C.3. stdlib §2.21 (one remedy) and §6.1 (one phrase). rationale §5.26 (A11) and §12.10. code-generation reference (one entry). Guide 01 §10 (one remedy). `DECLINED.md` (two rows annotated). The rule corpus's `s28_14_0032` quotes a sentence that changes. No grammar change and no library member. |
| **Written against** | spec v0.371 |
| **Change class** | Design change (spec-change process §2): it rejects programs that compile today. |

Unprefixed § are language-spec sections at v0.371. ▲ marks proposed normative text. MEASURED marks a compiler probe or a count listed in §6; READ marks a verdict taken from the text.

## 0. Summary

An event handler may hold a borrow of an object that a field owns. Nothing stops the same method from sending that object to another domain while the handler can still run:

```bezel
var b := h.F!;
using var sub := ev.Subscribe(lambda(x) => Console.WriteLine(b.Name));
using var s := Domain.Spawn(Serve, (move h.F)!);   // accepted: another domain now owns the object
ev.Raise(1);                                       // a data race inside the handler
```

v0.371 closed this gap for tasks, and for callbacks given to a `TaskScope`. This proposal widens the `TaskScope` clause to everything given to a `scoped` parameter. It also closes a second hole that the work on it found: a callback bounded by a `using var` whose scope end disposes nothing.

## 1. The problem

§28.14 freezes the captured local source until the bounding object's scope ends. Here that is `h`, and `move h.F` does not consume `h`. *Field paths* follows the value out of `h.F`, but only for a live local borrow, and `b` is not used again. The handler is the one holder that neither rule reads. A transfer sets no disposed flag, so checked mode does not catch the read.

MEASURED on the r48 prerelease in checked mode:

| Program | Today |
|---|---|
| an event handler over `b`, then `move h.F` is sent (`a_field`) | compiles; the handler reads what the other domain wrote |
| the same with `CancellationToken.Register`, with a user class that stores a `scoped` callback, or with a method reference `h.F!.On` (`k_register`, `h_user`, `r_methodref`) | the same |
| `_ev += lambda…` over a borrow of `_f`, then `move _f` is sent in the same method (`g_this`) | the same |
| `new Reader(scoped b)`, then the transfer, then a read (`i_reader`) | compiles; the read races or faults, depending on the run |
| the handler over a local `q`, then `move q` (`b_direct`) | rejected, as §28.14 requires |
| `using var ev := pub.Ev; ev.Add(… q …);` in a block, and `pub.Ev.Raise(1)` after it (`m_pin_crash`) | compiles and crashes, with no transfer at all |
| the same with `using var tok := src.Token; keep.Add(tok.Register(… q …));` (`w_token`) | the same |

The last two rows are the second hole. §28.14 says that the bounding local "is disposed at that scope end". A `using var` over a borrow or over a token disposes nothing (§28.10).

## 2. The rule ▲

*Pending tasks* clause 8 becomes:

> ▲ 8. Stored callbacks and borrows. A value given to a `scoped` parameter ([§28.14](#sec-scoped-callback-parameters)) counts as a task started over what it holds: a callback's captures, a method reference's receiver, or the borrow itself. Where its bounding object is a `using var` or `await using var` local, it settles when that local's scope ends, and in a `TaskScope` also at a completed `Join()`. Otherwise it stays pending to the end of the body. §28.14 freezes the captured local itself; this clause adds the value that a captured or stored borrow refers to (`var b := h.F!; using var sub := ev.Subscribe(lambda(x) => Show(b));`, then a transfer of `move h.F`).

§28.14, *The caller's captures are storage-bounded*, after the first admitted resolution:

> ▲ A `using var` or `await using var` whose scope end disposes nothing is not such a local: one initialized from a borrow ([§28.10](#sec-using-var-initialized-from-a-borrow)), or one that holds a value of a copyable value type or a runtime-managed value. Neither a capture-bearing callback nor a borrow is admitted under it.

The other clauses of *Pending tasks* apply as they are. A captured variable that is assigned again is covered by clause 2, and joins, handlers and loops by clause 7. Clause 3 says what is rejected. A transfer is. An overwrite, a disposal and a discard are not, because the disposed flag catches those. A `move` into another local or into an owned field is allowed too, and the borrow follows the value.

Two bullets join the list of transfers that stay with the programmer:

> ▲ - A stored callback or borrow outlasts its settlement as this section counts it. An invocation of the callback, or a task that a member of the storing object started, is still running when the scope ends ([§28.14](#sec-scoped-callback-parameters) *Quiescence*); or the storing object was moved out of its bounding object ([§28.14](#sec-scoped-callback-parameters), the registration-lifetime residual). A `TaskScope` drains its callbacks and has no such case.
> ▲ - Another body makes the transfer: a lambda's, a stored callback's own included, or another method's, whether the storing body calls it or, where the bounding object is `this`, it runs later.

### What the trust clauses say

K4.3 records which holders are left on trust against a transfer. A stored callback is not among them, and §28.14 says in several places that checked mode is the backstop, which is true of a disposal and false of a transfer.

> ▲ K4.3, in the list of recorded clauses: … and a value held through a `scoped` parameter, where the bounding object is `this` and another method makes the transfer, or where the storage outlasts its settlement ([§28.3.9](#sec-pending-tasks) *Pending tasks*).

> ▲ §28.14, the no-quiescence bullet, for the sentence on a slot's current value: … and a later overwrite or disposal of that slot (`_s := new Stream();`, `owner.Reset()`) is [K5.6](#sec-kernel-k5)'s posture under this admission exactly as under a plain field-held borrow. A `move` that takes the value out of the slot sets no flag. A transfer of that value is rejected in the same body ([§28.3.9](#sec-pending-tasks) clause 8), and is under [K4.3](#sec-kernel-k4) elsewhere.

> ▲ The same bullet, after "with no recorded trust clause": for the source's life; a transfer by another method is the storage-held clause's.

> ▲ The same bullet, its end, for the sentences on the report: The report prints no line for an overwrite or a disposal of the slot. A `scoped` argument draws a line under the registration-lifetime residual above, and under the storage-held clause ([§28.3.12](#sec-diagnostics), clause 1).

> ▲ §28.3.12 clause 1, in the list: the storage-held clause (a value given to a `scoped` parameter whose bounding object is `this`, where it holds a source other than `this` itself).

The report prints that line where the value is stored, since the transfer is in another method. A handler that captures only `this` draws none. Two cases already have a line: a storing object that is moved out has the registration-lifetime line, and a callback whose invocation may still run has the frame-held line, which clause 1 states for an `async` callback and now states for every callback that returns a `Task`-family value.

A transfer inside a callee has no line at any place the body shows. *Scope* clause 1 lists that as its first residual, for a live local borrow only, and it is widened:

> ▲ §28.3.9 *Scope* clause 1: a callee, a lambda included, that takes a value out of a field and itself transfers it to another domain, while a local borrow of its caller's is live, or a pending task or stored value of its caller's (*Pending tasks*) holds that value

`DECLINED.md` has three rows on this posture. The one on narrowing the admission stands. The one on a K4.3 clause for a scoped construction ([#5680](https://github.com/s8lap/bezel-lang/issues/5680)) and the one on a clause for a span ([#5706](https://github.com/s8lap/bezel-lang/issues/5706)) stand for an overwrite and a disposal, and are reopened for a transfer: no flag is set there, and the static bound is on the source's life, not on where the value goes. Both are annotated.

### Smaller corrections

| Passage | Change |
|---|---|
| K5.1; K5.5, "a task is the one holder read forward" | a task and a stored callback or borrow |
| K5.7, its parenthesis | a borrow of a slot's current value keeps clause 6's posture against an overwrite or a disposal; against a transfer it is clause 1's |
| §28.3.8, "the freeze sees only local borrows of the consumed binding" | and what *Pending tasks* counts |
| §28.3.8 *Reach*, "a fully static bound" | on the source's life; a transfer by another body is excepted |
| §28.3.12 clause 5 | "a pending task's" gains "or a stored value's" |
| *Scope* clause 1, "while a live local borrow" | or a pending task or stored value |
| §28.14, the registration-lifetime residual; rationale §5.26 (A11) | the backstop is there for a disposal, not for a transfer |
| §28.15 *The freeze* | for a value given to a `scoped` parameter, *Pending tasks* clause 8 says how long the freeze lasts, not the holder's last use |
| §30.14, the aliases left to the programmer; Appendix C.3 | name the stored callback |
| stdlib §6.1, "a token is not `IDisposable`, so never a `using var` local" | a token has nothing to dispose, so a `using var` over one is no bound |
| stdlib §2.21 and Guide 01 §10, the remedy "keep the resource in a field, where the freeze does not reach" | the lambda reads the field when it runs (`lambda() => _conn.Rollback()`); a local copy of the field is held like any borrow |

## 3. Traced examples

Each verdict under "Then" is READ.

| Program | Now | Then |
|---|---|---|
| `var b := h.F!; using var sub := ev.Subscribe(… b …); Send((move h.F)!);` | accepted, races | rejected |
| the subscription inside `do … end`, the transfer after it (`e_block`) | accepted | accepted |
| the transfer first, then a subscription over another value | accepted | accepted |
| `h.F := new Conn("x");` under the subscription (`f_replace`) | accepted; a later use is checked mode's to catch | the same |
| `var c := move h.F;` under the subscription, `c` kept | accepted | accepted |
| the same, and then `Send(move c)` | accepted, races | rejected |
| the handler captures `h` and reads `h.F` when it runs (`d_holder`) | accepted | accepted; the report names the transfer |
| `var b := _f!; _ev += … b …; Send((move _f)!);` | accepted, races | rejected |
| a constructor stores `… b …` with `var b := _f!;`, and a method sends `move _f` (`s_ctor_sub`) | accepted, races | accepted; the report names the store |
| `using var r := new Reader(scoped b); Send((move h.F)!);` | accepted | rejected |
| `var b := o.F!; using var sub := ev.Subscribe(… b …); o.SendIt();`, where `SendIt` sends `move F` (`x_callee`) | accepted, races | accepted; the programmer's |
| `using var ev := pub.Ev; ev.Add(… q …);`, and the same with `using var tok := src.Token;` | accepted, can crash | rejected |
| `using var sub := pub.Ev.Subscribe(… q …);` | accepted | accepted, bounded by `sub` |

Correct programs that stop compiling:

| Program | Repair |
|---|---|
| `return (move h.F)!;` while `sub` is in scope (`v_return`); §28.14 rejects `return q` for a captured `q` in the same way | `do … end` around the subscription |
| `sub.Dispose();` or `g.Dismiss();` on a `ScopeGuard`, and then the transfer (`t_dispose_sub`) | the same |
| `_sub := ev.Subscribe(… b …); _sub := null; Send((move _f)!);`, and `_ev -= handler;` before the transfer | make the transfer first, or let the handler read `_f` when it runs |
| `pub.Ev.Add(… b …)` with `var b := pub.F!;`, and then a transfer of `move pub.F` | the same |

No block ends a subscription that `this` bounds, so the last two rows have the weaker repair. A constructor that subscribes a handler over `this` and then moves a field is not affected: `this` is not a borrow of the field.

## 4. Cost

MEASURED: a syntactic script scanned 21,691 programs in `tests/` and `examples/`. 244 method bodies store a callback or a `scoped` borrow, and in 22 cases a later `move` or a later `return` of a name follows. All were read. Two are the rule corpus's `TaskScope` cases that v0.371 already rejects. The others are grammar listings, error examples, and programs in which the callback does not hold the value through a borrow. None of them stops compiling. The script reads no types, so the check should run in counting mode before it becomes an error, together with the task rule's.

## 5. Alternatives

1. Leave it on trust and list it. It is the race that proposal 0221 made an error for tasks, visible in one body, with no run-time check.
2. Freeze the slot itself while the subscription lives. It would reject overwrites that checked mode detects, and K5.6 leaves slots unfrozen for good reasons.
3. Events only. The other routes have the same cause and need the same clause, and the narrower rule is longer to state.
4. Keep an `async` handler's captures pending to the end of the body. It would reject a transfer after `await ev.RaiseAsync(x)` and the end of the subscription, correct code whose only rewrite is a separate method (`u_async_cb`).
5. Settle at an explicit `sub.Dispose()` or at `-=`. §28.14's freeze of the captured local does neither, and two rules for one subscription would be harder to learn. It can be added to both later.
6. Resolve a `using var` over `pub.Ev` to `pub`, instead of refusing it as a bound. Possible later; the direct spelling works today.

Kernel: a derivation from K5.1, as proposal 0221's is. K5.7 already holds that a stored callback's invocation cannot be seen from the body. No axiom changes.

Soundness is reasoned, not modelled. Within the storing body a callback does what a pending task may do: it reads what it holds at any moment until it settles. It differs in that it can run more than once and can itself make the transfer, and that is why a lambda's own transfer is on the list of §2.

Implementation: the task rule's fact with another start and another end. It should be built with [#11182](https://github.com/s8lap/bezel-lang/issues/11182), which already needs both for `TaskScope`. A related compiler bug, a captured alias of a local that is not frozen, is [#11185](https://github.com/s8lap/bezel-lang/issues/11185).

## 6. Evidence

`docs/research/stored-callbacks/`: 26 probes, what the r48 prerelease does with each, and the counting script.

## 7. Decisions

Accepted on 2026-12-23, with these decisions:

1. *Pending tasks* clause 8 is widened to every value given to a `scoped` parameter.
2. A `using var` that disposes nothing is refused as the bound of a capturing callback or a borrow (#11189).
3. The two bullets of §2 stay with the programmer, with the report line where another method makes the transfer.

The corrections made after the critic's second read (§8) were reviewed with the spec wording. That review added two points to the text of v0.372: another method may make the transfer while the storing body is suspended at an `await`, which stays with the programmer; and a callback bounded inside a `try` block is settled in its `catch` and `finally` parts.

## 8. Critique record

One independent critique, 2026-12-23. Verdict: sound with fixes.

| Finding | Outcome |
|---|---|
| A `using var` over a borrow ends the bound early, and crashes without a transfer | §2, the text for §28.14; #11189 |
| A callback's own body, or a second handler, makes the transfer | listed (§2) |
| The storing object is moved out of its bound; an invocation or a member's task runs on | listed (§2) |
| Clause 8 gave no end without a local bound, and left out method references | clause 8 reworded with the critic's text |
| "Under the domain clause (K4.3)" named a clause that did not exist | K4.3 and the report gain it (§2) |
| Eleven passages would contradict the rule | *Smaller corrections* |
| The count looked only at sends that leave the domain | script replaced, every hit read (§4) |
| Correct programs rejected and not listed; no repair for `this` | §3 |
| Two table rows and two README rows claimed more than the probes show | corrected |

The same critic read the revised text: sound, with five corrections, all applied. A `using var` over a token is as empty a bound as one over a borrow. A callee called by the storing body can make the transfer under a local bound too. K4.3 and the report line did not match. The no-quiescence bullet kept two sentences that the new clause contradicts. `DECLINED.md` was answered in part only.
