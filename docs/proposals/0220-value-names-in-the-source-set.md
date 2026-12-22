# Proposal 0220 — Value names: a borrow records which value it refers to, and the name follows the value out of a field

| | |
|---|---|
| **Status** | under-review — accepted 2026-12-22 and withdrawn to review the same day: an independent check returned NOT-READY for stage A (§10); being reworked around field paths |
| **Tracking issue** | [#7434](https://github.com/s8lap/bezel-lang/issues/7434) (its option 2); related: [#7432](https://github.com/s8lap/bezel-lang/issues/7432) (the model extension this uses), [#7479](https://github.com/s8lap/bezel-lang/issues/7479) (the report entry this replaces in part), [#5923](https://github.com/s8lap/bezel-lang/issues/5923) (the replacing `move`) |
| **Target documents** | spec §28.3.1 (K2, K4.3, K5's opening, K5.5, K5.6, K9.1), §28.3.9 (*Scope* clause 1), §28.3.12 (clause 3 and the zero-report exclusions), §28.7 (*Use after a dominating field write*), §28.8.1 (one sentence). rationale §5.31 (one paragraph). code-generation reference §4.6 and §7.2 (one entry each). Guide 01 (one sentence). proposal 0047 (T3's condition). No grammar change. |
| **Written against** | spec v0.368, `origin/main` at `3e1645878` |
| **Change class** | Design change (spec-change process §2): it changes what compiles, and it reopens three `DECLINED.md` rows (§5): proposal 0206's widening row and proposal 0210's residual row, whose stated bar it meets, and the deferred freeze of a slot-displaced value, whose bar it misses. |

Unprefixed § are language-spec sections at v0.368. ▲ marks proposed normative text. MEASURED marks a model run or a compiler probe listed in §7; HYPOTHESIS marks reasoning that nothing here measures.

## 0. Summary

Today a borrow of a field records only the object that holds the field. When the field's value is moved out, the borrow still names the old holder, so the compiler does not see that the borrow and the new owner refer to one object:

```bezel
var a := new R(new Q());
var b := a.f;                      // recorded today: borrowed from a
var c := move a.f with new Q();    // c now owns the object b refers to
Domain.Spawn(W, move c);           // accepted: no live borrow names c
b.M();                             // a data race
```

This proposal gives every owned value a name. A field has a current occupant with a name of its own, and `move` carries the name to the new owner. A borrow keeps its holder, as today, and also records the names of the values it may refer to. The rule that already rejects `var b := c; … move c; b.M();` then rejects the program above, with no special case for fields.

Stage A applies names to transfers, where the failure is a race with no reliable run-time check. Stage B applies them to uses of a borrow whose value is certainly disposed, where checked mode already faults. The compiler rejects what the method body itself shows. Where the answer depends on the caller or on a body it cannot see, the trust-admission report names the site instead.

## 1. The problem

The kernel's source set (K2) answers how long a borrow may live. The freeze (K5) needs a different fact: which value the borrow refers to. For a borrow of a local the two coincide. For a borrow of a field they part as soon as the field's value moves.

§28.3.9 *Scope* clause 1 therefore leaves the shape to the programmer as a K4.3 obligation. Disposal sets no flag on a transferred object, so checked mode is not a dependable backstop.

MEASURED on the r48 prerelease, with a nullable field and the bare `move a.f`: the direct form, the same form through an alias of the borrow, through an alias of the holder, through two parameters that are one object, through a callee's `move`, and through a getter all compile with no error and no trust-admission line. All six read an object that another domain owns.

## 2. The rule ▲

### 2.1 Names

1. Every production of an owned value gives it a fresh name. A value's owned field has an occupant, and the occupant has a name, at every depth.
2. A binding or a borrow has a set of names it may have. A join takes the union, as K2.2 does for sources.
3. `var b := r.f;` gives `b` the names of `r.f`'s occupant, beside its existing source `r`. A re-borrow, a capture, a borrow-bearing value or a frame carries the names of the borrows it holds, wherever it carries their sources today.
4. `move r.f with e`, or a bare `move r.f`, gives the taker the occupant's names and gives `r.f` those of `e`, or none for `null`. A store `r.f := e` gives `r.f` the names of `e`.
5. The field is found by the holder's name, not its spelling. After `var h := a;`, `h.f` and `a.f` are one field.
6. A write is certain, and so removes the field's old names, only where the holder has exactly one name and that name stands for one object. Otherwise the new names are added.
7. In a loop, a production names a new object each round. When it runs again, the values it produced earlier take a second name, "older", which stands for all of them. No write through an older name is certain, and no disposal of one is.
8. A name is opaque unless a production visible in the body made it. Parameters, `this`, results of calls and accessors, static fields, plain (non-`owned`) fields, catch bindings and the occupants of an opaque value's fields are all opaque. Any two opaque names of compatible type may be one object. An opaque name may also be any value of compatible type that had been exposed by then. Every other pair of different names is two objects.
9. A value is exposed once unseen code can reach it, or once a borrow of it is stored in a plain field, a collection or a closure. Whatever it owns, then or later, is exposed with it. Exposure does not end.
10. Unseen code may replace the occupant of any field of an opaque or exposed value, whether or not that value is passed to it: an earlier call may have kept it. After it, each such field keeps its names and gains an opaque name of its own. Unseen code is the list §28.7 gives for its window: calls, constructors included, accessors, user-defined operators, function-value invocations, `await`, `yield return` and the disposal of another value. A write through `x` does the same to the field of any object that may be `x`.

Everything is computed within one body. Loops use the fixpoint K7 already requires. Items 7 and 10 give each site a bounded number of names, except through a class that owns a value of its own type. There, a chain deeper than a fixed length shares one opaque name.

### 2.2 Stage A: transfers

A consume that K5 freezes today is also frozen while a live local borrow has a name in common with the consumed value, or with anything the value owns, at any depth. This covers the transfers (K5.1) and drop-on-overwrite of a binding (K5.2). The site-announced kills stay unfrozen (K5.3).

The replacing `move` itself, written into a local, is not frozen: `b` stays usable for as long as `c` holds the object. Written directly into a consuming position, `Domain.Spawn(W, move a.f with e)`, it is a transfer and is frozen.

### 2.3 Stage B: uses of a dead value

A disposal certainly ends a value when the disposed location has exactly one name and it is not an older one. The value's owned fields end with it, by the same test. The disposals are the explicit ones, drop-on-overwrite of a binding or a field, and the implicit disposal at scope end.

A use of a borrow is an error where the borrow has at least one name and every name it has was certainly ended on every path to the use.

§28.7's *Use after a dominating field write* stays as it is. Stage B adds four shapes that rule leaves to run time: an alias of the local, a taker that is disposed, a taker whose scope ends, and a value ended by the holder's disposal on one path and by the field's overwrite on another.

### 2.4 What is reported, and what stays with the programmer

Under `--report-trust-admissions`, a transfer that is not frozen is reported while a live local borrow may be one object with the consumed value, or with anything it owns, by item 8. The usual sources are:

- two parameters, or `this` and a parameter, that the caller may have made one object;
- a borrow that comes from a getter or a method (`var b := a.F;`, or `a.Configure()` returning `this`);
- an owned value that comes from a method which may have taken it out of a field (`var c := a.Take();`);
- a call that may have exchanged two fields, or a later call on an object that kept one of them.

These are not rejected because most such code displaces nothing (§4). `var b := p.f;` beside a transfer out of `q.f` is ordinary code when `p` and `q` differ.

One case has no line in the caller. A callee can move the value out of the field and send it to another domain itself. The caller holds `b` across the call and sees no transfer. K4.3 keeps this obligation, and closing it needs a fact in the callee's signature (§5).

## 3. Traced examples

`R` declares `owned f: Q`, `W` takes an `owned` parameter, and `a` is a local holding a fresh `R`.

| Program | Today | Stage A | Stage B |
|---|---|---|---|
| `var b := a.f; var c := move a.f with new Q(); Domain.Spawn(W, move c); b.M();` | accepted | rejected | rejected |
| the same with `var d := b;` and `d.M()` | accepted | rejected | rejected |
| the same with `var h := a;` and `move h.f` | accepted | rejected | rejected |
| `var h := o.g; var b := h.f; var r := move o.g with …; … move r … b.M();` (the owner moved, not the value) | accepted | rejected | rejected |
| parameters `p`, `q`: `var b := p.f; var c := move q.f with new Q(); … move c … b.M();` | accepted | reported | reported |
| `b.M()` moved before the transfer | accepted | accepted | accepted |
| `var b := a.f;` read after the replacing `move` | accepted | accepted | accepted |
| `var b := a;` (a borrow of the holder), then the same transfer, then `b.M()` | accepted | accepted | accepted |
| `var c := move a.f with new Q(); b.M();` with `c` kept | accepted | accepted | accepted |
| `var c := move a.f with new Q(); a.f := c; b.M();` (the value put back) | accepted | rejected | rejected |
| `var d := b; a.f := new Q(); d.M();` | accepted, faults | accepted, faults | rejected |
| `var c := move a.f with new Q(); c.Dispose(); b.M();` | accepted, faults | accepted, faults | rejected |

The eighth row is what the earlier experiment got wrong. It kept only the fact that some borrow of `a` was live, and could not tell a borrow of `a` from a borrow of `a.f`. That caused 510 needless rejections out of 552.

The tenth row is a needless rejection. The put-back is a transfer of `c`, and `var b := c; a.f := c; b.M();` is rejected today for the same reason. The repair is to read `b` again from `a.f`.

## 4. Measurement

The executable kernel model runs every program within a bound on every path. "Today" is the kernel with K5.3-b. The extended model adds an owned field inside an owned field, plain parameters that may be one object, a call that may overwrite a field, one that may exchange two fields, a getter, a method that may return its receiver, a method that may return the displaced value, and calls that use an object an earlier call kept. Each race is matched to the report at the raced object's own transfer. "Needless" means that no run of the rejected program is bad. Programs that only copy a dead borrow and never read it are left out of the table; §28.7 rejects such a copy today.

MEASURED:

| Sweep | Accepted today | Can race today | Stage A rejects, bad on some run | Stage A rejects, needless | Stage B adds | Reported, can race | Reported, never races |
|---|---|---|---|---|---|---|---|
| Locals and fields, 5 statements | 142,986 | 6 | 12 | 6 | 294 | 0 | 0 |
| After `var b := a.f;`, 4 more, with calls | 24,984 | 43 | 54 | 18 | 877 | 22 | 25 |
| After `var b := a.F;`, 4 more, with calls | 24,984 | 43 | 0 | 0 | 2 | 43 | 101 |
| After `var c := a.f;` on a parameter, 4 more | 182,922 | 400 | 354 | 244 | 3,033 | 210 | 346 |
| The same with two parameters, 3 more | 10,042 | 4 | 2 | 2 | 71 | 3 | 6 |
| After `var b := a.g; var c := b.f;`, 3 more | 7,998 | 10 | 11 | 5 | 471 | 5 | 5 |
| After `Swap(a, b);`, 3 more, with kept objects | 14,744 | 2 | 0 | 0 | 0 | 2 | 20 |
| After `a` is handed to a call and `a.f` replaced, 3 more, with kept objects | 50,993 | 9 | 0 | 0 | 3 | 9 | 117 |
| 4 statements, with `if` and `while` | 1,387,401 | 96 | 36 | 24 | 234 | 72 | 72 |
| 600,000 random bodies of 4 to 9 statements, with everything above | 261,092 | 30 | 15 | 10 | 115 | 26 | 365 |
| 600,000 more, each ending in a transfer and a use | 190,602 | 5,628 | 769 | 19 | 211 | 4,880 | 18,736 |

- No accepted program races without a report at that transfer, under either stage, in any sweep. Nothing is newly accepted.
- Nearly every needless rejection keeps the value in the program: it is put back into a field, or the taker hands it to another local (`var d := move c;`). Today both are rejected for a borrow of a local too.
- A third needless shape needs a longer loop than the sweeps hold: a body that keeps values from two earlier rounds, borrows from one and transfers from the other. Both are "older", so the transfer is frozen.
- A fourth shape appears in 5 random programs. An unseen call may have replaced a field's owner, the body takes that owner and then takes the value out of it, and the write is not certain, so the owner still counts as owning the value.
- The report is noisy. In the best sweeps half of the reported transfers can race, about one in fifteen in the first random row and one in five in the second. That is the reason these are reported and not rejected.

Limits. The model has one field per class, two levels deep, and no nullable field, closure, collection, borrow-bearing record, choice or frame. It has no callee that transfers a value itself, and it lets a parameter appear in mid-body, which adds reports that cannot race. Those parts of §2.1 are reasoned, not measured. The random programs of the first kind contain few races, so the soundness evidence is the last row and the exhaustive sweeps. The model says nothing about the rate in real programs. Proposal 0210 scanned 743 slot-`move` sites in `tests/` and `docs/` and found no instance of the direct form. Aliased parameters and stage B have not been scanned.

## 5. Declined rows reopened, and alternatives

`DECLINED.md` defers "Freezing the transfer of a slot-displaced value" until a model separates a borrow of the field from a borrow of the holder and measures no needless rejection. This model makes the separation. It does not reach zero: the four shapes of §4 remain. The bar is relaxed for them (§8). The two common shapes are rejected today for a borrow of a local, so rejecting them for a field makes the rule uniform, and the other two are rare. Alternative 7's last sentence is a later repair for the two common ones.


1. Keep the report only (proposal 0210 as it stands). Declined: the current compiler does not implement it, it needs a flag few builds pass, and it names only the direct form.
2. Add the taker to the source set of each local read directly from the field. This rejects the direct form, but misses an alias of the holder and a move of the owner, and it needs a separate clause for each way of carrying a borrow.
3. Freeze the replacing `move` while a borrow of the field is live. Declined: the borrow stays valid while the taker holds the value, and K5.6 declines a freeze on fields.
4. Require exclusive access to an object before moving out of its field, as Rust does. Declined: it is the exclusive-writer rule the language leaves out by design (rationale §1).
5. Reject what is reported. Declined on §4's figures and on ordinary code: `var cur := buf.Current; var m := buf.Next(); ch.Send(move m); cur.Use();` displaces nothing in most buffers.
6. Record in a method's signature that its result may come out of a field, or that it sends such a value away. Deferred. It would close §2.4, but it is a new announcement every caller reads, and an effect derived from the body is what `DECLINED.md` already turns down for interfaces. The bar is a count of real reported sites.
7. Loosen the holder bound, so that after the exchange `b` may outlive `a` while `c` keeps the value. Sound in principle, and left for later: this proposal only adds rejections. The same goes for the two common needless shapes of §4: the name follows the value into the next local or field, so K5.1 could admit them.

Collection slots stay outside. "The same slot" is not a fact about a path, since an insertion shifts it, which is `DECLINED.md`'s ground for proposal 0210's slot leg. Paths of several owned fields are covered: `a.g.f` is the field `f` of `a.g`'s occupant.

## 6. Kernel classification, migration and implementation

Kernel: stage A is a derivation from K5.1 with the subject of K5's "borrow of its current value" made exact. Stage B is a derivation from §28.2's dominated-use error. K2 gains the names beside the sources, and K5.6 keeps its meaning: a write to a field is still never frozen. Body locality (proposal 0105 §1): local.

T3 in proposal 0047 still needs a condition. For a program in which no transfer is reported and no callee transfers a value it took out of a field, T3 holds without the slot-kill clause.

Migration. The replacing `move … with` does not compile yet, so stage A can reach today's code only through the bare `move` at a nullable field. HYPOTHESIS: few or no tests change. The implementing change must first run in counting mode over `tests/` and the examples and report each rejected site. Stage B lands only after the same count.

Implementation. The checker already keeps a field-root fact for §28.7's rule. That fact becomes a map from a holder's name and a field to a set of names, kept in the flow state and joined where source sets are joined. The freeze's test then compares names as well as sources. HYPOTHESIS: the cost is proportional to the live borrows at each consume, as now.

Diagnostic for the opening program, at `move c`: "cannot transfer `c`: `b`, read from `a.f` at line 2, refers to the same object and is used later at line 5; `c` took that object out of `a.f` at line 3". The remedies are to use `b` before the transfer, or to read `a.f` again after the `move`.

## 7. Evidence

- Model: `docs/research/soundness/bzcore-l1/bzcore.py`, switch `K5_names`; `examples/value_names.py`; outputs `out/value_names_*.txt`.
- Probes: `docs/research/value-names/`.

## 8. Decisions (2026-12-22)

1. Stage A lands as an error.
2. Stage B lands as an error, once the tree has been counted (§6). It adds to §28.7's rule and replaces none of it.
3. The four needless shapes of §4 are accepted, and the deferred `DECLINED.md` row's bar of none is relaxed for them. The two common ones match today's rule for a borrow of a local.
4. What depends on the caller or on an unseen body, two parameters included, is reported and not rejected. A signature marker is considered only after real sites are counted.

Before graduation, the changes made after the second critique round (§9) need a non-author check.

## 9. Critique record

A non-author critique of the first draft (2026-12-22) returned REFUTED as worded, with the idea judged repairable. Its counterexamples are now worked shapes in `examples/value_names.py`.

- Moving the owner of the borrowed value raced unreported. The freeze and the report now compare everything the value owns (§2.2, §2.4), and the model has a second field level.
- One name stood for several objects in a loop, which hid a race and rejected correct loops. Item 7 is new.
- A method returning its receiver, and a call exchanging two fields, raced unreported. Items 8 to 10 replace the first draft's test for distinct objects.
- An empty set of names counted as "every name ended". §2.3 now requires at least one.
- The first draft claimed to contain §28.7's rule and lost part of it. That rule now stays.
- The first draft rejected two parameters that may be one object. They are now reported, since the body does not show it.
- The deferred `DECLINED.md` row was not named. §5 now argues it.
- The race count credited any report in the program. It now uses the raced object's own transfer.

A second round by the same critic returned SOUND-WITH-FIXES.

- An object kept by an earlier call raced unreported, because a call reached only its receiver and arguments. Items 9 and 10 now make exposure permanent.
- One call gave every field it could reach the same opaque name, which rejected correct code. Each field now gets its own.
- Values from two earlier rounds of a loop share the name "older". §4 discloses the needless rejection.
- Item 8 listed the opaque values and missed static fields, plain fields and catch bindings. It now lists what is not opaque.
- Races on copying a borrow were not counted. They are now.

## 10. The independent check (2026-12-22)

A second critic returned NOT-READY for stage A. The text above is unchanged and is known to be wrong in these places.

- A borrow taken from inside the moved value races with no error and no report: `var line := doc.page.First(); var p := move doc.page; Domain.Spawn(W, move p); line.M();`. §2.4's claim that one case has no line, and §6's condition for T3, are false. Confirmed on the r48 compiler: it compiles with no trust-admission line, and 5 of 8 runs raised `DisposedAccessException`.
- After any call on the holder, moving a nested field out and reading the field again is rejected, which is the remedy §6 gives. Confirmed in the model.
- A local passed by `ref` to unseen code, and a constructor that registers its object, race with no report.
- §2.1's names multiply with calls and depth, and the bound for recursive classes is not stated.

The rework records the field path a borrow was read through and re-sources the borrow when that path is moved out. K2 already lists a field path as a source.
