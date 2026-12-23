# Proposal 0221 — Pending tasks: a value may not be transferred while a task started over it may still be running

| | |
|---|---|
| **Status** | under-review — draft, 2026-12-23 |
| **Tracking issue** | none yet |
| **Target documents** | spec §28.3.1 (K5.1, K5.5, K6.4), §28.3.9 (*Frame locals*, *Field paths*), §28.3.12 (clause 5), §30.1 (*Borrowed parameters, `this`, and captures are held until settlement*). rationale §12.10 (one paragraph). code-generation reference (the freeze entry and one rejected shape). Guide 04 (§1's abandonment paragraph). No grammar change and no standard-library change. |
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

MEASURED on the r48 prerelease, in checked mode with the trust-admission report on. All three compile, with no line in the report:

| Program | Result, 8 runs each |
|---|---|
| the program of §0 (`t12_task_pending`) | `DisposedAccessException` in every run, since the other domain happens to dispose first |
| `Task.FireAndForget(Show(a));`, then the transfer (`t20_abandoned`) | exit 0 and no message: the fault stays in a task nobody awaits |
| two tasks, the first `await` raises, and the value of the second is transferred after the handler (`t23_handler`) | the same |

The object is owned by another domain when the task reads it. A run that raises does so by timing.

## 2. The rule ▲

1. A call, a function-value invocation included, whose result is a freshly minted `Task`, `Task<T>` or `OwningTask<T>` starts a task over the sources its frame carries (K6): its receiver, what its plain arguments contribute, and what the captures of its plain function-typed arguments contribute, transitively. A `CancellationToken` is excepted, as at any frame. The receiver of an `async` lambda's invocation is the function value, so its captures count.
2. Until the task has certainly settled, those sources count as the sources of a live local borrow at the transfers that K5.1 freezes: rows K3.1–K3.4, K3.7 and K3.12 of the consume table. They do not count at an overwrite (K5.2), at a disposal, a discard or a `throw`, or for how long a borrow may live (K2.3).
3. *Field paths* applies as it does to any borrow. A `move` into a local and a store into an owned field stay admitted, and the task's source follows the value to its new place.
4. A task has certainly settled after each of these, whether the operation completes or raises:
   - an `await` of the task, or of a local whose one source is the task's local;
   - `t.Wait()`, or a read of `t.Result`;
   - the same three on an aggregate made by `Task.WhenAll`, which settles every task given to it. A task is given to it by being named in an array literal that is the argument or initializes the local passed as the argument, or by having been added with `Add` to the local collection that is passed.
5. The mark belongs to the task, not to its local. It follows a `move` of the task to another local and into a local collection. When the local is assigned again, goes out of scope or is disposed, or the task goes to a callee, a field, or `Task.FireAndForget`, the task runs on, and it stays pending to the end of the body. `Task.WhenAny` settles nothing, and neither does a loop that awaits a collection's elements one by one.
6. At a join a task is pending if it is pending on any path that reaches the join. A `catch` or `finally` part starts with the tasks that were pending at any point of the protected body that can raise. Loops take K7's fixpoint.
7. A pending task counts as a live local borrow in clause 5 of the trust-admission report as well. Where only the caller or unseen code decides whether the transferred value is one the task holds, the transfer is reported.

An unbound `await ShowAsync(a);` is never pending afterwards, so the ordinary form of asynchronous code is untouched.

A task that a `TaskScope` runs needs nothing new: the scope admits a capturing callback under §28.14's bound, which already freezes the captures while the scope lives.

Two obligations stay with the programmer under K4.3's frame clause. A callee may start a task over a plain parameter, abandon it and return; its caller sees only the call. And a value moved into an owned field while a task over it is pending may be transferred later by another method.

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
| tasks over `a` and `d`, `await` only the first, then transfer `a` | accepted | accepted |
| tasks over `a` and `d`; the first `await` raises; the handler transfers `d` | accepted, races | rejected |
| `static async method Load(): OwningTask<Conn>` that starts `Show(c)`, does not await it, and does `return c;` | accepted, may race | rejected at the return |
| `using var t := Show(a); keep.Add(move a); await t;` with `keep` in the same domain | accepted, correct | rejected |

The last row is the cost. `keep` holds the object past the task, so the program is right, and the body does not show the compiler why. An iterator or a plain borrow has the same cost today: `keep.Add(move a)` is rejected while either is live. The repair is to store first and start the task from the new holder:

```bezel
keep.Add(move a);
using var t := Show(keep[keep.Count - 1]);
await t;
```

For a task that nobody awaits, the repair is the one Guide 04 already gives: let the task own its input.

## 4. Measurement

The kernel model at v0.370, *Field paths* included, was given tasks, two task locals, a local collection of tasks, and `Task.WhenAll`. Between any two statements each running task may read its argument and whatever that argument owns. The bounds are small and every path is run. "Last use" is the form that `DECLINED.md` records: the task's local counts as a borrow only while the local is used later.

MEASURED:

| Sweep (programs that start a task) | Accepted today | Can race today | Proposed: rejects, can race | Proposed: rejects, needless | Reported, can race | Reported, never races | Races "last use" leaves unreported |
|---|---|---|---|---|---|---|---|
| Two locals, 6 statements | 90,826 | 9,648 | 9,648 | 0 | 0 | 30 | 7,878 |
| Three locals with fields, 5 statements | 107,730 | 5,550 | 5,196 | 0 | 354 | 18 | 5,208 |
| Two locals, 5 statements, with `if` | 26,956 | 3,822 | 3,822 | 0 | 0 | 32 | 3,058 |
| Two locals, 5 statements, with `while` | 74,920 | 6,612 | 6,612 | 0 | 0 | 22 | 6,248 |
| After a collection and one started task, 4 more | 25,755 | 2,965 | 2,965 | 0 | 0 | 7 | 2,108 |
| 300,000 random bodies ending in a transfer and a use, up to 12 statements, with calls, parameters and handlers | 11,384 | 2,054 | 1,359 | 5 | 695 | 1,735 | 457 |

- Under the proposed rule no accepted program races without a line in the report, in any sweep.
- "Last use" leaves most races in the exhaustive sweeps, because an abandoned task has no later use. That is why the rule asks whether the task has settled.
- The 5 needless rejections start a task over a getter's result, and then take a value out of the getter's own object and transfer it. The body does not show that the two differ. A plain borrow is rejected there today.
- The report is noisy in random programs: about 7 of 10 reported transfers there cannot race.

"Needless" is relative to the model's sink, which sends every transferred value to another domain. A transfer within the domain, §3's last row, is not in the model at all.

The model does not have: a task in a field, a captured local, a task passed to a callee, an array literal given to `WhenAll`, `Wait` or `Result`, `yield return`, or two domains whose steps interleave. Those parts of §2 are reasoned, not measured.

MEASURED, the tree at `3c4589d43`. A script read every `.bzl` file, documentation block and C++ test string that names a task, 3,564 of them. They hold 1,696 starts that are not awaited in place. It looked for a later `move x` or `return x;` of a name used in such a start, and found one, `s27_5_7625`, where the name is a string and nothing is transferred. So the count finds no program in the tree that the rule would reject. The script does not follow aliases or control flow. The tree is mostly tests, so this says nothing about how common the shape is in real programs, right or wrong.

## 5. The declined row, and alternatives

`DECLINED.md` declines "Tracing a task local as a live borrow of its carried sources", proposal 0149's option D. Its reasons are that a task's borrows are backstopped by the disposed flag, and that a freeze would turn the residuals the report names into rejections. Its bar is a route by which a span enters a task's frame without a static rule of its own. This proposal does not meet that bar. It argues that the reason does not cover transfers:

- A transfer sets no flag. §30.1 says so of this very case, and K5.1 gives the same reason for freezing every other holder.
- MEASURED: the prerelease prints no report line for the programs of §1.
- The declined form traces the local. §4 shows that this would miss most of the races and would still have the cost of §3's last row.

For disposal and overwrite the row's reason holds, and this proposal leaves them alone. The row that declines forbidding the disposal of an unsettled task is untouched as well.

Alternatives:

1. Reject only a transfer the compiler can see leaving the domain (`Domain.Spawn`, a channel send), and report the others. It accepts §3's last row. It also splits K5.1, which today asks only whether a value is transferred and never where it goes, and it leaves `Launch(move a)` to the report when `Launch` spawns the domain. This is the best alternative if the cost of the last row is judged too high.
2. Report and never reject. A race then needs a flag few builds pass. The body shows everything needed for an error.
3. Freeze disposal and overwrite too. Declined above.
4. Treat a loop that awaits every element of a collection as settling it. It needs the compiler to prove that the loop visits all of them. `Task.WhenAll` says it directly.
5. Do nothing. §30.1 keeps an obligation whose breach is silent, in the one place where the other holders are checked.

## 6. Kernel classification, migration and implementation

Kernel: a derivation from K5.1. K5.5's list of holders gains the pending task, for K5.1's rows only, and K6.4's sentence that a task's borrows are not traced narrows to disposal, overwrite and scope. No axiom is added. K4.3's frame clause loses what one body shows. Body locality (proposal 0105 §1): local, since the start is read from the callee's signature, as K6.2 has it.

Migration: programs that transfer a value under a pending task stop compiling. The change must run in counting mode over `tests/` before it lands as an error, as proposal 0220's did.

Implementation: a forward fact per task, beside the flow state the freeze already keeps. It is not the freeze's liveness, which runs backward from the uses of a local. HYPOTHESIS: the cost is small, since a body holds few tasks. The freeze implementation of *Field paths* has to land first.

Diagnostic for §0's program, at `move a`: "cannot transfer `a`: the task started at line 2 borrows it and may still be running". The remedies are to await the task first, or, where nobody awaits it, to give it the value (`owned`).

Corpus: 14 accepted and rejected cases from §3 and one per bullet of §2's item 4. No existing case changes (§4).

## 7. Evidence

- Model: `docs/research/soundness/bzcore-l1/bzcore.py`, switch `K6_pending` (off by default); `examples/tasks_and_results.py`; `run_tasks_and_results.sh`; outputs `out/tasks_*.txt` and `out/tasks_and_results_shapes.txt`, the latter with 32 worked programs.
- Probes and the count: `docs/research/pending-tasks/`.

## 8. Decisions

1. Reopen the declined row for transfers, its bar unmet, on §5's grounds. Recommended.
2. Reject at every transfer K5.1 freezes, or only where the value visibly leaves the domain (alternative 1). Recommended: every transfer, so that a task is treated as any other holder of a borrow.

## 9. Critique record

(Pending.)
