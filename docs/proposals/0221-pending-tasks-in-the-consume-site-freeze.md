# Proposal 0221 — Pending tasks: a value may not be transferred while a task started over it may still be running

| | |
|---|---|
| **Status** | graduated-v0.371 — 2026-12-23, with the decisions in §8 (spec §28.3.9 *Pending tasks*); compiler half outstanding |
| **Tracking issue** | [#11182](https://github.com/s8lap/bezel-lang/issues/11182) |
| **Target documents** | spec §28.3.1 (K4.3, K5.1, K5.5, K6.4), §28.3.8 (*Reach*), §28.3.9 (*Frame locals*, *Field paths*), §28.3.12 (clause 5), §28.14 (one sentence), §30.1 (*Borrowed parameters, `this`, and captures are held until settlement*), §30.14 (its example of a pending frame). rationale §12.10 and the sentence that pending frames are invisible to a body-local rule. code-generation reference (the freeze entry and one rejected shape). Guide 04 (§1's abandonment paragraph). No grammar change and no standard-library change. |
| **Written against** | spec v0.370, `origin/main` at `3c4589d43` |
| **Change class** | Design change (spec-change process §2): it rejects programs that compile today, and it reopens one `DECLINED.md` row without meeting its stated bar (§5). |

Unprefixed § are language-spec sections at v0.370. ▲ marks proposed normative text. MEASURED marks a model run, a count or a compiler probe listed in §7; HYPOTHESIS marks reasoning that nothing here measures.

## 0. Summary

A task keeps borrows of its receiver and its plain arguments until it settles. The consume-site freeze sees every other holder of a borrow, an iterator frame included, but not a task:

```bezel
var a := new Conn("a");
using var t := ShowAsync(a);                // the task reads `a` when it resumes
using var s := Domain.Spawn(Serve, move a); // accepted: another domain now owns `a`
await t;                                    // a data race inside ShowAsync
await s;
```

This proposal closes that gap for transfers. From the call that starts a task until the task has certainly settled, a value the task borrows may not be transferred. Awaiting the task first is the usual repair. Disposing or overwriting the value stays as it is today, because checked mode detects those.

## 1. The problem

§30.1 states the obligation: the borrowed object must not be transferred to another domain before the task settles. It leaves the check to the programmer, "because a frame-held borrow is invisible to the consume-site freeze", and adds that "its violation has no runtime backstop". K5.1 freezes a transfer for exactly that reason, no flag being set, and freezes it under an iterator frame. A task is the one frame it leaves out.

MEASURED on the r48 prerelease, in checked mode, 8 runs each. All three compile:

| Program | Result |
|---|---|
| the program of §0 (`t12_task_pending`) | `DisposedAccessException` in every run, since the other domain happens to dispose first |
| `Task.FireAndForget(Show(a));`, then the transfer (`t20_abandoned`) | exit 0 and no message: the fault stays in a task nobody awaits |
| two tasks, the first `await` raises, and the value of the second is transferred after the handler (`t23_handler`) | the same |

Where the other domain writes to the object instead of disposing it, nothing faults at all: in the probes `t30` to `t37` the task prints the value that the other domain wrote.

The missing message is the compiler's gap, not the spec's: §30.10 says that `Task.FireAndForget` logs an exception, and §28.3.12 asks for a report line where a task that holds a borrow is abandoned. The case for this proposal does not rest on it.

The object is owned by another domain when the task reads it. A run that raises does so by timing.

## 2. The rule ▲

1. Start. A call, a function-value invocation included, starts a task where its result, or the recipient of an `out owned` argument, is a freshly minted `Task`-family value, or an owned collection of them that the call hands over (`owned OwningArray<Task>`). The task holds the sources of the call's frame (K6): its receiver, what its plain arguments contribute, and what the captures of its plain function-typed arguments contribute, transitively, a `CancellationToken` excepted. It also holds the sources that a frame carries where that frame is the receiver or an argument (`Drain(Each(a))`). An `async` lambda's captures count, the function value being the receiver.
2. Captured variables. A task whose frame captures a variable, directly or through a function value it holds, holds every value the variable is given until the task settles, not only the one it had at the start.
3. Effect. Until a task has certainly settled, no value it holds may be transferred: at rows K3.1–K3.4, K3.7 and K3.12 of the consume table a task counts as a live borrow does. There are two exceptions: a `move` into a local, and a store into an owned field that no other domain can reach. *Field paths* makes the same two for a borrow read through a field, and its limits apply: a field of an object in static storage or under a lock's guard is not excepted. The object stays where it is there, and the task's source follows it to its new place. An overwrite (K5.2), a disposal, a discard and a `throw` are not affected, nor is how long a borrow may live (K2.3).
4. Settled. A task has certainly settled after:
   - an `await` of the task, or of a local whose one source is the task's local, that completes or raises. For an `OwningTask<T>` that was lent to a call, captured by a closure, or stored as a borrow before, only one that completes, since a second `await` raises;
   - `t.Wait()` or a read of `t.Result` that completes. Inside a domain both can raise while the task still runs (§30.3);
   - either of these on an aggregate made by `Task.WhenAll`, which settles every task given to it;
   - an `await` of a `TaskScope`'s `Join()` that completes, for the tasks of item 8;
   - an `await for` over `Task.WhenEach` that ends without `break`, `return` or an exception.
5. Given to an aggregate. A task is given to `Task.WhenAll` or `Task.WhenEach` through a local collection: by being an element of the literal that initializes it, by `Add`, or by being in the collection when a call handed it over. The collection counts only while the body does nothing else with it than `Add` to it, read its `Count`, `move` it to another local, and pass it to `WhenAll`, `WhenEach` or `WhenAny`. After any other use, `Clear`, an assignment to a slot and a call that borrows it included, its tasks stay pending to the end of the body.
6. Otherwise pending. The mark belongs to the task, not to its local. It follows a `move` of the task to another local and into a local collection. When the local is assigned again, goes out of scope or is disposed, or the task is moved to a callee, to a field, or to `Task.FireAndForget`, the task runs on, and it stays pending to the end of the body. `Task.WhenAny` settles nothing. Neither does a loop that awaits a collection's elements, nor a test of `IsCompleted`.
7. Joins. A task is pending at a join if it is pending on any path that reaches it. A `catch` or `finally` part is reached from each point of the protected body that can raise, with item 4 applied first: a task whose own `await` raised is settled there. Loops take K7's fixpoint.
8. Scopes. A callback given to a `TaskScope` counts as a task started over its captures, which settles at a completed `Join()` or when the scope ends. §28.14 already freezes a captured local. This item adds the value a captured borrow refers to: `var b := h.F!; scope.Spawn(lambda() => Show(b));` and then a transfer of `move h.F`. Other `scoped` callbacks have the same gap without any task (`t41`): it is not part of this proposal and needs an issue of its own.
9. Report. A pending task counts as a live local borrow in clause 5 of the trust-admission report as well. Where only the caller or unseen code decides whether the transferred value is one the task holds, the transfer is reported.

An unbound `await ShowAsync(a);` is never pending afterwards, so the ordinary form of asynchronous code is untouched.

What stays with the programmer, under K4.3's frame clause:

- A callee may start a task over a plain parameter and return while it runs, having abandoned it or stored it in its receiver or in another argument (`t39`). Its caller sees only the call. A lambda that does this in the same body is the same case: `var f := lambda() => Task.FireAndForget(Show(a)); f();`.
- An object may keep a task in a field and be returned. The caller sees an ordinary object.
- A value moved into an owned field while a task over it is pending may be transferred later by another method.

## 3. Traced examples

`Show` is `async` and takes a plain `Conn`; `Serve` takes an `owned` one; `a` and `d` are owned locals.

| Program | Today | Proposed |
|---|---|---|
| §0's program | accepted, races | rejected at `move a` |
| the same with `await t;` before the spawn | accepted | accepted |
| `await Show(a);`, then the transfer | accepted | accepted |
| `Task.FireAndForget(Show(a));`, then the transfer | accepted, races | rejected |
| `using var t := Show(a);` in an inner block, the transfer after it | accepted, races | rejected |
| `if c then await t; end if;`, then the transfer | accepted, races on one path | rejected |
| `using var t := Show(a); a.Dispose(); await t;` | accepted, faults | accepted, faults |
| `var c := move a; await t;`, then `move c` | accepted | accepted |
| `var c := move a;`, then `move c` before `await t;` | accepted, races | rejected |
| three tasks over `a` added to `pending`, `await Task.WhenAll(move pending);`, then the transfer | accepted | accepted |
| the same with `pending.Clear();` before the `await` | accepted, races | rejected |
| `var f := async lambda() => …a…; using var t := f(); a := new Conn("b");`, then the transfer of the new `a` | accepted, races | rejected |
| a non-`async` helper: `try t.Wait(); catch … end try;`, then the transfer | accepted, races inside a domain | rejected |
| `var ts := StartAll(a); await Task.WhenAll(move ts);`, then the transfer | accepted | accepted |
| `using var t := Drain(Each(a));`, then the transfer | accepted, races | rejected |
| tasks over `a` and `d`, `await` only the first, then transfer `a` | accepted | accepted |
| tasks over `a` and `d`; the first `await` raises; the handler transfers `d` | accepted, races | rejected |
| `static async method Load(): OwningTask<Conn>` that starts `Show(c)`, does not await it, and does `return c;` | accepted, may race | rejected at the return |
| `using var t := Show(a); keep.Add(move a); await t;` with `keep` in the same domain | accepted, correct | rejected |

The last row is the main cost. `keep` holds the object past the task, so the program is right, and the body does not show the compiler why. An iterator or a plain borrow has the same cost today: `keep.Add(move a)` is rejected while either is live. The repair is to store first and start the task from the new holder:

```bezel
keep.Add(move a);
using var t := Show(keep[keep.Count - 1]);
await t;
```

Other correct programs are rejected too:

- Starting background work and then returning the object: `var q := new Conn("q"); Task.FireAndForget(Show(q)); return q;`. It works while the caller stays in the domain (`t38`). The caller sees an owned object and no sign of the task, so nothing would stop it from sending the object on. The object cannot be given to the task, since the caller needs it. The way out is to start the work after the object has reached its holder.
- `try … return c; finally await t; end try;`. The task has settled before the caller gets `c`, but not at the `return`. Await before returning.
- A transfer in the branch where `t.IsCompleted` is true. Await the task there; it completes at once.

For any other task that nobody awaits, the repair is the one Guide 04 already gives: let the task own its input.

## 4. Measurement

The kernel model at v0.370, *Field paths* included, was given tasks, two task locals, a local collection of tasks, `Task.WhenAll`, lambdas that capture a variable, `Clear`, and a `Wait` that can raise. Between any two statements each running task may read what it holds and whatever that owns. The bounds are small and every path is run. "Last use" is the form that `DECLINED.md` records: the task's local counts as a borrow only while the local is used later.

MEASURED:

| Sweep (programs that start a task) | Accepted today | Can race today | Proposed: rejects, can race | Proposed: rejects, needless | Reported, can race | Reported, never races | Races "last use" leaves unreported |
|---|---|---|---|---|---|---|---|
| Two locals, 6 statements | 90,826 | 9,648 | 9,648 | 0 | 0 | 38 | 7,878 |
| Three locals with fields, 5 statements | 107,730 | 5,550 | 5,196 | 0 | 354 | 18 | 5,208 |
| Two locals, 5 statements, with `if` | 26,956 | 3,822 | 3,822 | 0 | 0 | 32 | 3,058 |
| Two locals, 5 statements, with `while` | 74,920 | 6,612 | 6,612 | 0 | 0 | 22 | 6,248 |
| After a collection and one started task, 4 more | 25,755 | 2,965 | 2,965 | 0 | 0 | 9 | 2,108 |
| Captured variables: three locals, 5 statements | 98,844 | 6,075 | 6,075 | 0 | 0 | 0 | 5,553 |
| Captured variables with fields, 4 statements | 9,486 | 327 | 315 | 0 | 12 | 0 | 315 |
| Captured variables with `if` and `while`, 4 statements | 17,460 | 1,424 | 1,424 | 0 | 0 | 2 | 1,356 |
| Captured variables and `Clear`, after a collection and one task, 4 more | 48,181 | 5,167 | 5,167 | 0 | 0 | 14 | 3,784 |
| `Wait` that can raise, with handlers, 5 statements | 11,124 | 854 | 854 | 0 | 0 | 0 | 686 |
| 300,000 random bodies ending in a transfer and a use, up to 12 statements, with calls, parameters, handlers and all of the above | 21,127 | 4,089 | 2,710 | 11 | 1,379 | 2,905 | 965 |

- Under the proposed rule no accepted program in these sweeps races without a line in the report.
- "Last use" leaves most races in the exhaustive sweeps, because an abandoned task has no later use. That is why the rule asks whether the task has settled.
- The random sweep has 11 needless rejections. The one it prints starts a task over a getter's result, and then takes a value out of the getter's own object and transfers it. The body does not show that the two differ, and a plain borrow is rejected there today.
- The report is noisy in random programs: about two of three reported transfers there cannot race.

"Needless" is relative to the model's sink, which sends every transferred value to another domain. A transfer within the domain, §3's last row, is not in the model at all.

The model covers item 2 of §2 and most of items 1 and 3 to 7. It does not have: a frame in an argument, a `finally` part, a static or guarded holder, the consume table's rows K3.7 and K3.12, a task in a field, a task passed to a callee, `out owned` recipients, slots of a collection of tasks, `Result`, `WhenEach`, `OwningTask`, `TaskScope`, `yield return`, or two domains whose steps interleave. Those parts are reasoned, not measured. The first version of this rule failed in exactly the places its model did not reach (§9).

MEASURED, the tree at `3c4589d43`. A script read every `.bzl` file, documentation block and C++ test string that contains `Task` or `async`, 3,646 of them. They hold 1,088 starts that are not awaited in place. It looked for a later `move x` or `return x;` of a name used in such a start and found six, all false when read: two return an `int`, and four move the collection that the tasks were added to into `WhenAll`. So the count finds no program in the tree that the rule would reject. The script follows no aliases and no control flow. The tree is mostly tests, so this says nothing about how common the shape is in real programs, right or wrong.

## 5. The declined row, and alternatives

`DECLINED.md` declines "Tracing a task local as a live borrow of its carried sources", proposal 0149's option D. Its reasons are that a task's borrows are backstopped by the disposed flag, and that a freeze would turn the residuals the report names into rejections. Its bar is a route by which a span enters a task's frame without a static rule of its own. This proposal does not meet that bar. It argues that the reason does not cover transfers:

- A transfer sets no flag. §30.1 says so of this very case, and K5.1 gives the same reason for freezing every other holder.
- The declined form traces the local. §4 shows that this would miss most of the races and would still have the cost of §3's last row.

For disposal and overwrite the row's reason holds, and this proposal leaves them alone. The row that declines forbidding the disposal of an unsettled task is untouched as well.

Alternatives:

1. Reject only a transfer the compiler can see leaving the domain (`Domain.Spawn`, a channel send), and report the others. It accepts §3's last row. It also splits K5.1, which today asks only whether a value is transferred and never where it goes, and it leaves `Launch(move a)` to the report when `Launch` spawns the domain. It also accepts §3's program that starts work and returns the object. This is the best alternative if those costs are judged too high.
2. Report and never reject. A race then needs a flag few builds pass, although the body usually shows enough for an error.
3. Freeze disposal and overwrite too. Declined above.
4. Treat a loop that awaits every element of a collection as settling it. It needs the compiler to prove that the loop visits all of them. `Task.WhenAll` says it directly.
5. Do nothing. §30.1 keeps an obligation whose breach is silent, in the one place where the other holders are checked.

## 6. Kernel classification, migration and implementation

Kernel: a derivation from K5.1. K5.5's list of holders gains the pending task, for K5.1's rows only, and K6.4's sentence that a task's borrows are not traced narrows to disposal, overwrite and scope. No axiom is added. K4.3's frame clause keeps the three residuals of §2. Body locality (proposal 0105 §1): local, since the start is read from the callee's signature, as K6.2 has it.

Migration: programs that transfer a value under a pending task stop compiling. The change must run in counting mode over `tests/` before it lands as an error, as proposal 0220's did.

Implementation: a forward fact per task, beside the flow state the freeze already keeps. It is not the freeze's liveness, which runs backward from the uses of a local. HYPOTHESIS: the cost is small, since a body holds few tasks. The freeze implementation of *Field paths* has to land first.

Diagnostic for §0's program, at `move a`: "cannot transfer `a`: the task started at line 2 borrows it and may still be running". The remedies are to await the task first, or, where nobody awaits it, to give it the value (`owned`).

Corpus: one case for each row of §3 and for each bullet of §2's item 4. No existing case is known to change (§4).

## 7. Evidence

- Model: `docs/research/soundness/bzcore-l1/bzcore.py`, switch `K6_pending` (off by default); `examples/tasks_and_results.py`; `run_tasks_and_results.sh`; outputs `out/tasks_*.txt` and `out/tasks_and_results_shapes.txt`, the latter with 41 worked programs on this rule.
- Probes and the count: `docs/research/pending-tasks/`.

## 8. Decisions

Accepted on 2026-12-23, with these decisions:

1. The declined row on tracing a task local is reopened for transfers, its bar unmet, on §5's grounds. For disposal and overwrite it stands.
2. The rejection applies at every transfer K5.1 freezes, not only where the value visibly leaves the domain. The costs in §3 are accepted.

The fixes made after the critic's second read (§9) are reviewed with the spec wording, before graduation.

## 9. Critique record

One independent critique, 2026-12-23. Verdict: sound with fixes. Its programs were compiled and run; those that decided something are now in the probe folder.

| Finding | Outcome |
|---|---|
| A `Wait()` that raises does not settle the task (`t30`) | §2 item 4 |
| `WhenAll` was credited with tasks no longer in the collection (`t31`) | §2 item 5 |
| A lambda reads the variable, not the value it had at the start (`t32`) | §2 item 2. The model then showed that the first repair was too narrow: the new value may be moved on before the transfer |
| A frame given as an `owned` argument carries borrows (`t33`) | §2 item 1 |
| "Nothing new for `TaskScope`" was false for a value taken out of a field (`t34`) | §2 item 8 |
| A task handed back through `out owned` or in a collection (`t35`, `t36`) | §2 item 1 |
| A lambda that abandons a task (`t37`) | listed as staying with the programmer |
| §30.14, §28.3.8, K4.3 and a rationale sentence would contradict the rule | added to the targets |
| *Field paths* does not admit a `move` of a borrowed local, so "as any borrow" was wrong | §2 item 3 states the two exceptions itself |
| Handlers contradicted the settlement rule | §2 item 7 |
| Correct programs rejected and not disclosed; `WhenEach` got no credit | §3; §2 item 4 |
| The missing report line was used as an argument against the declined row | dropped; §1 says it is a compiler gap |
| The count called awaited starts unawaited, and stopped too early | script replaced, figures corrected in §4 |

The same critic read the revised text once more. The remaining holes and gaps it found are closed in §2: an owned field that another domain can reach (item 3), an `OwningTask` awaited by a closure first (item 4), collections that a call hands over (items 1 and 5), and `Join()` (item 8). A task that a callee stores in an argument is now listed as staying with the programmer.

The review of the spec text (v0.371) found two more ways in which a task is handed over unseen, as the result of an awaited task and as an iterator's element. They are listed with the shapes that stay with the programmer (spec §28.3.9 *Pending tasks*), as is the transfer that is only reported. It also found that an `out` parameter could be read as a local in item 3's exception; the spec excludes it.
