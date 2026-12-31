# Proposal 0228 — A value named in a binding atom lives as long as any temporary

| | |
|---|---|
| **Status** | under-review — draft of 2026-12-31 |
| **Tracking issue** | none yet; the compiler half gets one if the proposal is accepted. Related: [#2123](https://github.com/s8lap/bezel-lang/issues/2123), [#11634](https://github.com/s8lap/bezel-lang/issues/11634) |
| **Target documents** | spec §17.15, §15.4, §30.5, §35.5, §36.4, §37.6, Appendix C.3 and F (K8.5). rationale §3.12, §5.24. `DECLINED.md`. The rule cases that §4 lists. No grammar change and no library member. |
| **Written against** | spec v0.389 |
| **Change class** | Design change (spec-change process §2): it moves a disposal and admits programs that the text rejects. |

Unprefixed § are language-spec sections at v0.389. ▲ marks proposed normative text. MEASURED marks a compiler probe or a count (§6). READ marks a verdict taken from the text.

## 0. Summary

A binding atom names a value inside an expression: `(var r := Make(); r.Name.Length)`. When the value is owned, it is disposed as soon as the parentheses close. A temporary without a name lives to the end of the whole statement. So giving a temporary a name shortens its life, and the text needs a boundary, an escape rule and an exception to say so.

This proposal removes the difference. A binding of the atom lives as long as a temporary at the same place would. The name still ends with the parentheses.

## 1. The problem

The language has one boundary for temporaries, the full expression (K8). Rationale §5.24 says why it has to be the largest expression: "any narrower boundary disposes a temporary while an enclosing expression may still hold a borrow into it, and every sub-maximal candidate we examined was either unsound or an arbitrary line no reader could predict." The binding atom is such a narrower boundary. It costs three rules:

- K8.5 makes the atom the boundary of its owned bindings, and §17.15, §36.4, §37.6 and Appendix C.3 repeat it.
- An escape rule keeps a borrow of such a binding inside the parentheses. `Console.WriteLine((var r := Make(); r).Name);` is rejected, although `Console.WriteLine(Make().Name);` is legal.
- An exception decides when the other temporaries in the atom end. They live to the end of the statement, unless one was made after an owned binding, since it may borrow from that binding. That was [#11634](https://github.com/s8lap/bezel-lang/issues/11634), and the exception exists only because the two lifetimes differ.

Two atoms that look alike therefore end their objects at different times:

```bezel
Use((var i := new Cell().F; i.N));    // the Cell lives to the end of the statement
Use((var c := new Cell(); c.F.N));    // the Cell ends before the call of Use
```

## 2. The rule ▲

K8.5 becomes:

> ▲ 5. A binding atom ([§17.15](#sec-the-binding-atom)) is no boundary. Its bindings live to the end of the full expression that the atom stands in, and clause 4 holds a borrow of one to that bound. A binding whose initializer is an owned production is a temporary under clause 1, which a [K3](#sec-kernel-k3) position in the atom may consume by its name.

In §17.15, the bullet on an owned production, the bullet on other temporaries with its exception, and the paragraph on escape become:

> ▲ - An owned production makes its binding a temporary with a name ([K8.5](#sec-kernel-k8)). Within the atom it is an ordinary named owned binding: [K3](#sec-kernel-k3)'s consuming positions (an `owned` argument, an explicit `Dispose()`) discharge it. If none does, it is disposed as every temporary is, at the end of the full expression that the atom stands in. No must-use warning is drawn.
>
> ▲ No part of an atom is a full expression of its own, so all temporaries in it end there, in reverse order of production. In `Console.WriteLine((var i := new Item(5); new Probe(i).Get()));` the line is written first, and then the `Probe` and the `Item` are disposed.
>
> ▲ The name of a binding ends with the atom. A borrow of the binding may reach the rest of the full expression, as in `(var r := Make(); r).Name`, and may not outlive it ([K8.4](#sec-kernel-k8)). Bind at statement level (`using var`, [§37.4](#sec-using-var)) when the value must outlive the expression.

The other places lose their part of the old rule:

- §17.15, on a named owned binding as the body: the sentence "In both cases an owned binding of the atom itself is never the atom's value" goes. The two sentences before it then hold for the atom's own bindings too.
- §37.6: the two paragraphs from *Binding-atom bindings are named temporaries* become one sentence, which points to K8.5. The comment in the example says "at the end of the initializer".
- §36.4, the atom's row: "a named unbound owned temporary bounded by the atom, disposed at the atom's completion if undischarged" becomes "a temporary with a name (K8.5)", and the sentence on escape goes.
- §15.4: the binding atom goes from the list of boundaries.
- §30.5: "K8.5's atom boundary governs it" becomes "K8 governs it".
- §35.5: the reference to K8.5 goes. K8.3 decides there.
- Appendix C.3: the atom's row keeps its last sentence.
- Rationale §3.12: the words on the boundary clause go, and §5.24 gets two sentences with the reasons of §1.

About 500 words of rule text become about 200.

### What follows from it

- An atom that is the whole initializer, right-hand side or statement behaves as today. Its end is the end of the full expression.
- Conditions stay per evaluation (K8.2): in `while (var r := Next(); r.Ok) do` each `r` ends before the next test.
- In the scrutinee of a `case`, a binding lives through the construct (K8.3), so an arm may use a borrow of it.
- A `for` loop over a borrow of a binding stays rejected (§39.4), as over any temporary.
- A read of the name is a read of a binding and no fresh production. It is a borrow at an `owned` slot, and a query over it does not take it over (§39.4 *Queries over a fresh value*).
- Clauses that borrow, copy or `move` from outside, contract clauses, and the rule that the body takes no marker are unchanged.

## 3. Traced examples

READ, except where a cell says otherwise. `Make` returns `owned`, and `Say` writes its argument and returns a number.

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

- A lock is held longer. This is the one real loss. An atom releases a guard before the rest of the statement runs, and then it would not. The second lock in the table waits forever, and no diagnostic says so, because the locks are not reentrant (stdlib §6.2). `m.Acquire()` without a name already behaves this way. The remedy is a `case` with one arm, or a statement of its own. No program in the documents or in the ergonomics study names a guard in an atom.
- An object that stores a borrow in a plain field may meet the end of its source. In `(var p := new Probe(x); p.Get()) + Eat(move x)` the `Probe` ends before `x` is taken today, and then after it. If its destructor reads `x`, the read faults in checked mode. The unnamed form `new Probe(x).Get() + Eat(move x)` has this residual already (§39.1, *Storing a borrow in a field*).
- MEASURED: 37 test and case files have an atom with an owned clause, of 133 that use the form. In 30 of them it stands inside a larger expression, so an expected order of output may move. Most use the atom only to fit an object into one line. The list is taken again when the check is implemented.
- Rule cases: `s17_15_7983` gets a new output, since its line is written before the disposals. `s17_15_7984` keeps its output and quotes another sentence. `s17_15_0006`, `s17_15_0007`, `s28_3_0044` and `s28_3_0045` keep their verdicts and outputs, with a new `rule:` line, and the two that reject get K8.4's diagnostic.

Implementation: the atom's own boundary and its escape check go. The atom's temporaries join the mechanism that ends unnamed ones. That mechanism has open defects: MEASURED, the prerelease ends `Make(1).N` before the rest of the statement and never ends the `Cell` in `new Cell().F.N` ([#7402](https://github.com/s8lap/bezel-lang/issues/7402), [#8106](https://github.com/s8lap/bezel-lang/issues/8106)). An atom is the more reliable form today. So the compiler half should follow those fixes. What #2123 lists on a value consumed on some paths only stays to be done; the part on stores that leave the atom goes.

## 5. Alternatives

1. Keep the boundary. It ends an object as soon as its name is gone, which suits a lock, and it agrees with a `case` in an expression. It costs the three rules of §1, and it makes a name change a lifetime.
2. Reject an owned production in a clause. This removes a little more text and most of the compiler's checks, and #2123 with them. A `case` with one arm says the same with today's timing: `(case Make() of var r => r.Name.Length)` (MEASURED). It rejects working programs, 37 test files among them, and every other `var` in the language accepts an owned value. It is the better choice if the longer hold of a lock is judged worse than a refusal.
3. End the bindings with the atom, and the other temporaries too. #11634 declined this (readings B and C), since a borrow of such a temporary may be the atom's value.
4. Keep the rule and warn when a guard is named in an atom that is not the whole statement. It treats one symptom of a boundary that §1 finds hard to explain. As an addition to §2, a warning for a lock that a temporary holds while the same statement takes it again would serve unnamed guards too. It is a question of its own.

## 6. Evidence

The probes and the counting script are in [`docs/research/binding-atom-lifetime/`](../research/binding-atom-lifetime/README.md).

- MEASURED: 13 probes, each atom beside its form without a name.
- MEASURED: no guide, library example or program of the ergonomics study has an atom with an owned clause. The study has 63 programs, and the form occurs in 5 of its 243 files, never with an owned value. In the spec it occurs only where §17.15 and §37.6 explain it.
- There are no external users to ask.

## 7. Decisions to make

1. The rule of §2, or alternative 2. Recommended: the rule of §2.
2. Whether the compiler half waits for #7402 and #8106. Recommended: yes.
