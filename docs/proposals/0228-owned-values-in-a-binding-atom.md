# Proposal 0228 — Owned values in a binding atom

| | |
|---|---|
| **Status** | under-review — draft of 2026-12-31, revised after its critique (§8) |
| **Tracking issue** | none yet; the compiler half gets one if the proposal is accepted. Related: [#2123](https://github.com/s8lap/bezel-lang/issues/2123), [#11634](https://github.com/s8lap/bezel-lang/issues/11634) |
| **Target documents** | spec §17.15, §15.4, §30.5, §35.5, §36.4, §37.6, Appendix C.3 and F (K8.3, K8.5). With the refusal also §22.16 and two comments in Appendix A.7. rationale §3.12, §5.24. `DECLINED.md`. The rule cases that §4 lists. No change to what the grammar accepts, and no library member. |
| **Written against** | spec v0.389 |
| **Change class** | Design change (spec-change process §2): one way moves a disposal and admits programs that the text rejects, and the other rejects programs that it admits. |

Unprefixed § are language-spec sections at v0.389. ▲ marks proposed normative text. MEASURED marks a compiler probe or a count (§6). READ marks a verdict taken from the text.

## 0. Summary

A binding atom names a value inside an expression: `(var r := Make(); r.Name.Length)`. When the value is owned, it is disposed as soon as the parentheses close. A temporary without a name lives to the end of the whole statement. So giving a temporary a name shortens its life, and the text needs a boundary, an escape rule and an exception to say so.

There are two ways to remove the difference, and this proposal sets out both:

- The statement rule (§2): a binding of the atom lives as long as a temporary at the same place would. The name still ends with the parentheses.
- The refusal (§5): an atom does not bind an owned value at all. A `case` with one arm says the same where the value is only read, and a statement says it always.

The draft began from the statement rule. The critique showed that it needs more text and costs more than the draft had said, and that the refusal breaks far less than it had counted. The recommendation in §7 is therefore the refusal.

## 1. The problem

The boundary for temporaries is the full expression (K8). Rationale §5.24 says why it has to be the largest expression: "any narrower boundary disposes a temporary while an enclosing expression may still hold a borrow into it, and every sub-maximal candidate we examined was either unsound or an arbitrary line no reader could predict." The binding atom is such a narrower boundary. (The scrutinee of a `case` in an expression is another, K8.3, and both ways keep it.) The atom costs three rules:

- K8.5 makes the atom the boundary of its owned bindings, and §17.15, §36.4, §37.6 and Appendix C.3 repeat it.
- An escape rule keeps a borrow of such a binding inside the parentheses. `Console.WriteLine((var r := Make(); r).Name);` is rejected, although `Console.WriteLine(Make().Name);` is legal.
- An exception decides when the other temporaries in the atom end. They live to the end of the statement, unless one was made after an owned binding, since it may borrow from that binding. That was [#11634](https://github.com/s8lap/bezel-lang/issues/11634), and the exception exists only because the two lifetimes differ.

Two atoms that look alike therefore end their objects at different times:

```bezel
Use((var i := new Cell().F; i.N));    // the Cell lives to the end of the statement
Use((var c := new Cell(); c.F.N));    // the Cell ends before the call of Use
```

## 2. The statement rule ▲

K8.5 becomes:

> ▲ 5. A binding atom ([§17.15](#sec-the-binding-atom)) is no boundary. Its bindings live to the end of the full expression that the atom stands in, and clause 4 holds a borrow of one to that bound. A binding that the same `var` statement would make an owned one is a temporary under clause 1. A [K3](#sec-kernel-k3) position in the atom may consume it by its name. So may the position that the atom occupies, where the value of the body, or of an arm in it, is a move-only binding ([K3.12](#sec-kernel-k3)). On a path that consumed it, the binding is not disposed at the boundary. As the source of a borrow or a frame, the binding counts as an unbound owned temporary of that full expression, in every rule that names one. A read of its name is no fresh production.
>
> ▲ In K8.3: Where the scrutinee makes a temporary, or the match is an owning one ([§35.5](#sec-owning-match)), a temporary made in an arm ends when the arm completes, before the bindings of the arm and before the scrutinee, since it may borrow from them. A borrow of it does not leave the arm. The value of the arm is not such a temporary: an owned result belongs to the expression that the `case` stands in.

In §17.15, the bullet on an owned production, the bullet on other temporaries with its exception, and the paragraph on escape become:

> ▲ - An owned production makes its binding a temporary with a name ([K8.5](#sec-kernel-k8)). Within the atom it is an ordinary named owned binding: [K3](#sec-kernel-k3)'s consuming positions (an `owned` argument, an explicit `Dispose()`) discharge it. A move-only binding that is written as the body moves to the position that the atom occupies, where that position consumes. If nothing consumes the binding, it is disposed as every temporary is, at the end of the full expression that the atom stands in. No must-use warning is drawn.
>
> ▲ Neither a clause nor the body is a full expression of its own. A temporary in one ends there too, in reverse order of production, unless a narrower full expression inside the atom contains it, such as a condition or the scrutinee of a `case`. In `Console.WriteLine((var i := new Item(5); new Probe(i).Get()));` the line is written first, and then the `Probe` and the `Item` are disposed.
>
> ▲ The name of a binding ends with the atom. A borrow of the binding may reach the rest of the full expression, as in `(var r := Make(); r).Name`, and may not outlive it ([K8.4](#sec-kernel-k8)). Bind at statement level (`using var`, [§37.4](#sec-using-var)) when the value must outlive the expression.

The other places lose their part of the old rule:

- §17.15, on a named owned binding as the body: the sentence "In both cases an owned binding of the atom itself is never the atom's value" goes. The two sentences before it then hold for the atom's own bindings too. In the paragraph above it, "an atom cannot transfer its own binding out as its result" is limited to a binding of class or interface type, and so is the matching remark of rationale §3.12.
- §37.6: the two paragraphs from *Binding-atom bindings are named temporaries* become one sentence, which points to K8.5. The comment in the example says "at the end of the initializer".
- §36.4, the atom's row: "a named unbound owned temporary bounded by the atom, disposed at the atom's completion if undischarged" becomes "a temporary with a name (K8.5)", and the sentence on escape goes.
- §15.4: the binding atom goes from the list of boundaries.
- §30.5: "K8.5's atom boundary governs it" becomes "K8 governs it".
- §35.5: the reference to K8.5 goes. K8.3 decides there.
- Appendix C.3: the atom's row keeps its last sentence.
- Rationale §3.12: the words on the boundary clause go, and §5.24 gets two sentences with the reasons of §1.

About 650 words of rule text become about 450, the clause for the arm of a `case` included.

That clause is needed because the exception of #11634 has a second case. In `(case new Item(5) of var i => (var p := new Probe(i); p.Get()))` the `Probe` ends with the atom today, before the `Item` (MEASURED). With the statement rule alone the `Item` ends with the `case` and the `Probe` with the statement, and a destructor that reads the `Item` faults in checked mode. The unnamed `new Probe(i).Get()` in the arm has this gap in the text already. So has an arm over `new Cell().F`, which borrows from a temporary, and an arm of an owning match, whose payload bindings end with the arm. The clause has a cost of its own: `(case Make(1) of var r => new Cell().F).N`, which the text admits today, is rejected.

### What follows from it

- An atom that is the whole initializer, right-hand side or statement behaves as today. Its end is the end of the full expression.
- Conditions stay per evaluation (K8.2): in `while (var r := Next(); r.Ok) do` each `r` ends before the next test.
- In the scrutinee of a `case`, a binding lives through the construct (K8.3), so an arm may use a borrow of it.
- A `for` loop over a borrow of a binding stays rejected (§39.4), as over any temporary.
- A read of the name is a read of a binding and no fresh production. It is a borrow at an `owned` slot, and a query over it does not take it over (§39.4 *Queries over a fresh value*).
- Clauses that borrow, copy or `move` from outside, contract clauses, and the rule that the body takes no marker are unchanged.

## 3. Traced examples

READ, except where a cell says otherwise. The last column is the statement rule. With the refusal, every atom in the table is rejected at its clause, and the last row stays as it is. `Make` returns `owned`, and `Say` writes its argument and returns a number.

| Program | v0.389 | Then |
|---|---|---|
| `var n := (var r := Make(1); r.N);` | `r` ends with the declaration | the same |
| `(var r := Make(1); r.N) + Say("after")` | `r` ends before `Say` (MEASURED) | `r` ends after `Say`, as in `Make(1).N + Say("after")` |
| `Console.WriteLine((var r := Make(1); r).N);` | rejected (MEASURED) | accepted |
| `var q := (var r := Make(1); r);` | rejected (MEASURED) | rejected: `q` would outlive the temporary (K8.4) |
| `Console.WriteLine((var i := new Item(5); new Probe(i).Get()));` | probe, item, then the line (MEASURED) | the line, probe, item |
| `(var r := Make(1); Eat(move r))` | `Eat` takes `r` | the same |
| `var y := (var s := MakeSlot(); s);`, `Slot` an owning choice | rejected | accepted: `s` moves into `y`, as in `var y := s;` |
| `(var g := m.Acquire(); 1) + (var h := m.Acquire(); 2)`, `m` a `Mutex` | runs (MEASURED) | blocks: `g` still holds the lock |
| `(case m.Acquire() of var g => 1) + (case m.Acquire() of var h => 2)` | runs | the same: a `case` is its own boundary (K8.3) |

## 4. Cost

These are the costs of the statement rule. §5 gives those of the refusal.

- The effect of a disposal comes later, and nothing reports it. `(var w := new Out(); w.Put()) + Out.Flushed`, where the destructor of `Out` sets `Flushed` to 100, gives 100 today (MEASURED), and then 0. A file that a destructor closes before the same statement reads it is the practical case.
- A transfer later in the statement may become an error. The disposal of a bound enumerator is a use (§39.2, *Frame locals*), and a guard of a `Locked<T>` counts as a borrow of the lock (§30.12). So `(var e := Each(xs).GetEnumerator(); (if e.MoveNext() then e.Current else 0)) + Eat(move xs)` is legal today, and then K5.1 rejects it (READ).
- A lock is held longer. An atom releases a guard before the rest of the statement runs, and then it would not, also where the rest contains an `await`. Rationale §5.24 (*Loop sources*) defers longer-lived sources of a `for` loop because of this cost, up to the end of the loop. Here the hold ends with the statement. The second lock in the table waits forever, and no diagnostic says so, because the locks are not reentrant (stdlib §6.2). `m.Acquire()` without a name already behaves this way. The remedy is a `case` with one arm, or a statement of its own. No program in the documents or in the ergonomics study names a guard in an atom.
- An object that stores a borrow in a plain field may meet the end of its source. In `(var p := new Probe(x); p.Get()) + Eat(move x)` the `Probe` ends before `x` is taken today, and then after it. If its destructor reads `x`, the read faults in checked mode. The unnamed form `new Probe(x).Get() + Eat(move x)` has this residual already (§39.1, *Storing a borrow in a field*).
- MEASURED: 13 test and case files have an atom with an owned clause, of 79 that use the form. All but one of them test the atom itself. In two, `s17_15_7983` and `s17_15_7984`, the atom stands inside a larger expression, so an order of output may move.
- Rule cases: `s17_15_7983` gets a new output, since its line is written before the disposals. `s17_15_7984` keeps its output and quotes another sentence. `s17_15_0006`, `s17_15_0007`, `s17_15_7980` to `s17_15_7982`, `s28_3_0044` and `s28_3_0045` keep their verdicts and outputs, with a new `rule:` line. `s17_15_0006` and `s28_3_0045`, which reject, get K8.4's diagnostic.

Implementation: the atom's own boundary and its escape check go. The atom's temporaries join the mechanism that ends unnamed ones. That mechanism has open defects: MEASURED, the prerelease ends `Make(1).N` before the rest of the statement and never ends the `Cell` in `new Cell().F.N` ([#7402](https://github.com/s8lap/bezel-lang/issues/7402), [#8106](https://github.com/s8lap/bezel-lang/issues/8106)). An atom is the more reliable form today. So the compiler half should follow those fixes. What #2123 lists on a value consumed on some paths only stays to be done; the part on stores that leave the atom goes.

## 5. The refusal ▲, and other alternatives

### 5.1 The refusal

An atom binds a value or a borrow, and never an owned value. The part of §17.15 on owned productions becomes:

> ▲ - A binding of an atom never owns. A clause is a compile error where the same `var` statement would make an owned binding. That is so for an owned production, a call that returns a task or a query included ([§36.5](#sec-announcement-table)), for a conditional whose arms are owned, for a marked transfer (`var y := move x;`), and for a move-only value that is constructed, or moved from another binding ([§15.3](#sec-move-only-value-types)). The diagnostic names the two forms that bind an owned value: a `case` with one arm, `(case Make() of var r => r.Name.Length)`, whose scrutinee ends with the `case` ([K8.3](#sec-kernel-k8)), and a statement, `using var` or `var`.
>
> ▲ - A clause is no full expression of its own, and neither is the body. A temporary that is only a part of one belongs to the full expression that the atom stands in, and lives to its end ([K8](#sec-kernel-k8)), unless a narrower boundary inside the atom contains it, such as a condition or a `case`.

K8.3 gets the clause of §2 on a temporary that an arm makes. The refusal depends on it. The exception of #11634 protects `(var i := new Item(5); new Probe(i).Get())` today. In the rewritten `(case new Item(5) of var i => new Probe(i).Get())` the text lets the `Probe` outlive the `Item`, and only this clause stops that.

Then K8.5 goes, with the two paragraphs of §37.6 and, in §17.15, the paragraph on escape and the sentences on a body that names a binding of the atom itself. In §36.4 the atom's row keeps the classification by the body and loses the rest. §15.4 and §35.5 lose their mention, and in §30.5 K8 governs the clause. The example with an atom in §37.6 becomes a `case`. In §22.16 the sentences on owned productions and on a marked transfer in an atom go, since the rule now holds everywhere. The two comments in grammar A.7 that admit `move x` in a clause change, Appendix C.3 names the new error, and rationale §3.12 and `DECLINED.md` follow. About 650 words of rule text become about 250, the clause on K8.3 included. No lifetime changes except that of a temporary in such an arm, and there the prerelease already behaves as the clause says (MEASURED).

What it gives up:

- `(var r := Make(); r.Name.Length)` is rejected, although every other `var` accepts an owned value. For one clause the remedy is as short, and ends the object at the same point (MEASURED). For two owned clauses it is a `case` in a `case`.
- The refusal also meets values that a reader may not see as owned: the array in `(var p := s.Split(','); p[0] + p[1])` and the query in `(var q := xs.Where(f); q.Count())`. The diagnostic has to explain it.
- An arm that names a scrutinee of class or interface type binds a borrow. So `(var r := Make(); (if r.Ok then Eat(move r) else 0))` has no form left inside an expression, and needs a statement. The compiler does not support this program today (#2123).
- The program needs a rewrite. MEASURED: of 13 test files with an owned clause, 12 test the atom itself. No document outside §17.15 and §37.6, and no study program, has one.

Most of the compiler's checks for the atom go, and what #2123 lists for owned bindings goes with them. The compiler half need not wait for #7402 and #8106. It has to wait for another defect: MEASURED, the prerelease crashes in a `case` over an owned call that returns `null`, `(case Find(0) of var r => (if r is null then 0 else r.N))`, where the atom gives 0.

### 5.2 Others

1. Keep the boundary. It ends an object as soon as its name is gone, which suits a lock, and it agrees with a `case` in an expression. It costs the three rules of §1, and it makes a name change a lifetime.
2. End the bindings with the atom, and the other temporaries too. #11634 declined this (readings B and C), since a borrow of such a temporary may be the atom's value.
3. Keep the rule and warn when a guard is named in an atom that is not the whole statement. It treats one symptom of the boundary and leaves its rules.

## 6. Evidence

The probes and the counting script are in [`docs/research/binding-atom-lifetime/`](../research/binding-atom-lifetime/README.md).

- MEASURED: 17 probes, the main shapes beside their forms without a name.
- MEASURED: no guide, library example or program of the ergonomics study has an atom with an owned clause. The study has 63 programs, and the form occurs in 5 of its 243 files, never with an owned value. In the spec it occurs only where §17.15 and §37.6 explain it.
- There are no external users to ask.

## 7. Decisions to make

1. The refusal (§5.1), the statement rule (§2), or no change. Recommended: the refusal. It removes the most text, changes no lifetime silently, and leaves the full expression and the `case` as the only two boundaries. The evidence does not decide this: no known program would meet the refusal, and none would meet the costs of the statement rule (§6). The statement rule is better if `(var r := Make(); r.N)` should stay legal, and its price is a longer hold for locks and files that nothing reports.
2. With the statement rule only: whether the compiler half waits for #7402 and #8106. Recommended: yes.
3. With no change only: whether K8.3 still gets the clause of §2 on a temporary that an arm makes. Both ways contain it. The gap is there today for unnamed temporaries. Recommended: yes.

## 8. Critique record

One independent critique, 2026-12-31: ACCEPT-W-NOTES, eight findings, all applied.

- The count of affected tests was wrong. The script took the opening of a C++ raw string for an atom. It said 37 files of 133, and 30 where a disposal moves. The corrected script says 13 of 79, and 2. This count had been the main argument against the refusal, and the recommendation has changed.
- The new K8.5 disposed a move-only body that the atom also moved out. It names that move now.
- With the statement rule alone, an object made in the arm of a `case` expression outlives the value that it borrows. §2 has the clause on K8.3.
- "No part of an atom is a full expression of its own" was false for a condition or a scrutinee inside it.
- The cost of a later disposal was understated: silent changes of a value, transfers that become errors, `await`, and the earlier decision on `for` sources.
- The refusal was described unfairly in both directions.
- Three rule cases were missing from the list, and two statements on the scope of the change and of the probes were too broad.

A second read of the revision, by the same reviewer on the same day: ACCEPT-W-NOTES, seven findings. The refusal needs the clause on K8.3, which had been a decision of its own. That clause ended the value of the arm too, and missed two kinds of scrutinee. The refusal missed a move-only value that moves in without a marker. The `case` that replaces an atom crashes in the prerelease on `null`. The word counts and the costs of the refusal were too low.
