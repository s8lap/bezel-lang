# Proposal 0220 — Value names: a borrow records which value it refers to, and the name follows the value out of a field

| | |
|---|---|
| **Status** | under-review — drafted 2026-12-22 |
| **Tracking issue** | [#7434](https://github.com/s8lap/bezel-lang/issues/7434) (its option 2); related: [#7432](https://github.com/s8lap/bezel-lang/issues/7432) (the model extension this uses), [#7479](https://github.com/s8lap/bezel-lang/issues/7479) (the report entry this replaces in part), [#5923](https://github.com/s8lap/bezel-lang/issues/5923) (the replacing `move`) |
| **Target documents** | spec §28.3.1 (K2, K4.3, K5's opening, K5.5, K5.6, K9.1), §28.3.9 (*Scope* clause 1), §28.3.12 (clause 3 and the zero-report exclusions), §28.7 (*Use after a dominating field write*), §28.8.1 (one sentence). rationale §5.31 (one paragraph). code-generation reference §4.6 and §7.2 (one entry each). Guide 01 (one sentence). proposal 0047 (T3's condition). No grammar change. |
| **Written against** | spec v0.368, `origin/main` at `3e1645878` |
| **Change class** | Design change (spec-change process §2): it changes what compiles, and it reopens two `DECLINED.md` rows, proposal 0206's widening row and proposal 0210's residual row, on the bar both state: a source set that names a field's value. |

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

Stage A applies names to transfers, where the failure is a race with no reliable run-time check. Stage B applies them to uses of a borrow whose value is certainly disposed, where checked mode already faults. Where a method body the caller cannot see decides which value moved, neither stage rejects. The trust-admission report names the site instead.

## 1. The problem

The kernel's source set (K2) answers how long a borrow may live. The freeze (K5) needs a different fact: which value the borrow refers to. For a borrow of a local the two coincide. For a borrow of a field they part as soon as the field's value moves.

§28.3.9 *Scope* clause 1 therefore leaves the shape to the programmer as a K4.3 obligation. Disposal sets no flag on a transferred object, so checked mode is not a dependable backstop.

MEASURED on the r48 prerelease, with a nullable field and the bare `move a.f`: the direct form, the same form through an alias of the borrow, through an alias of the holder, through two parameters that are one object, through a callee's `move`, and through a getter all compile with no error and no trust-admission line. All six read an object that another domain owns.

## 2. The rule ▲

### 2.1 Names

1. Every production of an owned value gives it a fresh name. An owned field has an occupant, and the occupant has a name.
2. A binding or a borrow has a set of names it may refer to. A join takes the union, as K2.2 does for sources.
3. `var b := r.f;` gives `b` the names of `r.f`'s occupant, beside its existing source `r`. A re-borrow, a capture, a borrow-bearing value or a frame carries the names of the borrows it holds, wherever it carries their sources today.
4. `move r.f with e`, or a bare `move r.f`, gives the taker the occupant's names and gives `r.f` those of `e`, or none for `null`. A store `r.f := e` gives `r.f` the names of `e`.
5. The field is found by the holder's name, not its spelling. After `var h := a;`, `h.f` and `a.f` are one field.
6. Two holders are distinct when one of them is an owned value the body itself produced or received, and it has not since been stored where the other could reach it. Any other two holders of compatible type may be one object: two plain parameters, or a parameter and `this`. A write through one then adds names to the other's field and removes none.
7. Unseen code may replace the occupant of any field it can reach. After it, such a field's occupant has its old names and one fresh name. Unseen code is the list §28.7 already gives for its window: calls, accessors, user-defined operators, function-value invocations, `await`, `yield return` and the disposal of another value.

Everything is computed within one body. Loops use the fixpoint K7 already requires. A site has one name, so the sets are finite.

### 2.2 Stage A: transfers

A consume that K5 freezes today is also frozen while a live local borrow has a name in common with the consumed value. This covers the transfers (K5.1) and drop-on-overwrite of a binding (K5.2). The site-announced kills stay unfrozen (K5.3).

The replacing `move` itself, written into a local, is not frozen: `b` stays usable for as long as `c` holds the object. Written directly into a consuming position, `Domain.Spawn(W, move a.f with e)`, it is a transfer and is frozen.

### 2.3 Stage B: uses of a dead value

A disposal certainly ends a value when the disposed location has exactly one name. The value's owned fields end with it. The disposals are the explicit ones, drop-on-overwrite of a binding or a field, and the implicit disposal at scope end.

A use of a borrow is an error where every name it has was certainly ended on every path to the use. This contains §28.7's *Use after a dominating field write* and extends it to four shapes it leaves to run time: an alias of the local, a taker that is disposed, a taker whose scope ends, and a value ended by the holder's disposal on one path and by the field's overwrite on another. §28.7's window becomes a consequence of item 7: after unseen code the field has two names, so nothing is certain.

### 2.4 What stays with the programmer

The names of a value are not known to the caller in two cases:

- the borrow comes from a getter or a method (`var b := a.F;`);
- the owned value comes from a method that may have taken it out of a field (`var c := a.Take();`).

Rejecting these would reject ordinary code, since most such calls displace nothing (§4). Under `--report-trust-admissions` the transfer is reported when the two values may be one object: the receivers may be one object and the types admit it.

One case has no line in the caller. A callee can move the value out of the field and send it to another domain itself. The caller holds `b` across the call and sees no transfer. K4.3 keeps this obligation, and closing it needs a fact in the callee's signature (§5).

## 3. Traced examples

`R` declares `owned f: Q`, `W` takes an `owned` parameter, and `a` is a local holding a fresh `R`.

| Program | Today | Stage A | Stage B |
|---|---|---|---|
| `var b := a.f; var c := move a.f with new Q(); Domain.Spawn(W, move c); b.M();` | accepted | rejected | rejected |
| the same with `var d := b;` and `d.M()` | accepted | rejected | rejected |
| the same with `var h := a;` and `move h.f` | accepted | rejected | rejected |
| parameters `p`, `q`: `var b := p.f; var c := move q.f with new Q(); … move c … b.M();` | accepted | rejected | rejected |
| `b.M()` moved before the transfer | accepted | accepted | accepted |
| `var b := a.f;` read after the replacing `move` | accepted | accepted | accepted |
| `var b := a;` (a borrow of the holder), then the same transfer, then `b.M()` | accepted | accepted | accepted |
| `var c := move a.f with new Q(); b.M();` with `c` kept | accepted | accepted | accepted |
| `var c := move a.f with new Q(); a.f := c; b.M();` (the value put back) | accepted | rejected | rejected |
| `var d := b; a.f := new Q(); d.M();` | accepted, faults | accepted, faults | rejected |
| `var c := move a.f with new Q(); c.Dispose(); b.M();` | accepted, faults | accepted, faults | rejected |

The seventh row is what the earlier experiment got wrong. It kept only the fact that some borrow of `a` was live, and could not tell a borrow of `a` from a borrow of `a.f`. That caused 510 needless rejections out of 552.

The ninth row is a needless rejection. The put-back is a transfer of `c`, and `var b := c; a.f := c; b.M();` is rejected today for the same reason. The repair is to read `b` again from `a.f`.

## 4. Measurement

The executable kernel model runs every program within a bound on every path. "Today" is the kernel with K5.3-b. The extended model adds plain parameters that may be one object, a call that may overwrite the field, a getter, and a method that may return the displaced value. "Needless" means that no run of the rejected program is bad. Programs that only copy a dead borrow and never read it are left out of the table; §28.7 rejects such a copy today.

MEASURED:

| Sweep | Accepted today | Can race today | Stage A rejects: bad on some run / needless | Stage B adds | Races left, all reported | Reported, never race |
|---|---|---|---|---|---|---|
| locals and fields, 5 statements | 142,986 | 6 | 12 / 6 | 294 | 0 | 0 |
| after `var b := a.f;`, 4 more, with calls | 21,091 | 42 | 54 / 18 | 836 | 21 | 21 |
| after `var b := a.F;`, 4 more, with calls | 21,091 | 42 | 0 / 0 | 27 | 42 | 42 |
| after `var c := a.f;` on a parameter, 4 more, 4 names | 127,138 | 376 | 344 / 234 | 2,815 | 192 | 278 |
| the same with two parameters, 3 more | 6,956 | 4 | 5 / 3 | 0 | 2 | 4 |
| 4 statements, with `if` and `while` | 931,611 | 96 | 36 / 24 | 222 | 72 | 72 |

- No accepted program races without a report line, under either stage, in any sweep. Nothing is newly accepted.
- Every needless rejection keeps the value in the program: it is put back into a field, or the taker hands it to another local (`var d := move c;`). Today both are rejected for a borrow of a local too.
- Of the reported transfers, about half can race. That is why the unseen-body cases are reported and not rejected.

Limits. The model has one field per class, no closures, collections or frames, and no callee that transfers a value itself. It says nothing about the rate in real programs. Proposal 0210 scanned 743 slot-`move` sites in `tests/` and `docs/` and found no instance of the direct form. Aliased parameters and stage B have not been scanned.

## 5. Alternatives

1. Keep the report only (proposal 0210 as it stands). Declined: the current compiler does not implement it, it needs a flag few builds pass, and it names only the direct form.
2. Add the taker to the source set of each local read directly from the field. This rejects the direct form, but misses an alias of the holder and two parameters that are one object, and it needs a separate clause for each way of carrying a borrow.
3. Freeze the replacing `move` while a borrow of the field is live. Declined: the borrow stays valid while the taker holds the value, and K5.6 declines a freeze on fields.
4. Require exclusive access to an object before moving out of its field, as Rust does. Declined: it is the exclusive-writer rule the language leaves out by design (rationale §1).
5. Reject the unseen-body cases. Declined on §4's figures and on ordinary code: `var cur := buf.Current; var m := buf.Next(); ch.Send(move m); cur.Use();` displaces nothing in most buffers.
6. Record in a method's signature that its result may come out of a field, or that it sends such a value away. Deferred. It would close §2.4, but it is a new announcement every caller reads, and an effect derived from the body is what `DECLINED.md` already turns down for interfaces. The bar is a count of real reported sites.
7. Loosen the holder bound, so that after the exchange `b` may outlive `a` while `c` keeps the value. Sound in principle, and left for later: this proposal only adds rejections. The same goes for the two needless shapes of §4: the name follows the value into the next local or field, so K5.1 could admit them.

Collection slots stay outside. "The same slot" is not a fact about a path, since an insertion shifts it, which is `DECLINED.md`'s ground for proposal 0210's slot leg. Paths of more than one owned field are liftable: `a.g.f` is the field `f` of `a.g`'s occupant.

## 6. Kernel classification, migration and implementation

Kernel: stage A is a derivation from K5.1 with the subject of K5's "borrow of its current value" made exact. Stage B is a derivation from §28.2's dominated-use error. K2 gains the names beside the sources, and K5.6 keeps its meaning: a write to a field is still never frozen. Body locality (proposal 0105 §1): local.

T3 in proposal 0047 still needs a condition. For a program in which no transfer is reported and no callee transfers a value it took out of a field, T3 holds without the slot-kill clause.

Migration. The replacing `move … with` does not compile yet, so stage A can reach today's code only through the bare `move` at a nullable field. HYPOTHESIS: few or no tests change. The implementing change must first run in counting mode over `tests/` and the examples and report each rejected site. Stage B lands only after the same count.

Implementation. The checker already keeps a field-root fact for §28.7's rule. That fact becomes a map from a holder's name and a field to a set of names, kept in the flow state and joined where source sets are joined. The freeze's test then compares names as well as sources. HYPOTHESIS: the cost is proportional to the live borrows at each consume, as now.

Diagnostic for the opening program, at `move c`: "cannot transfer `c`: `b`, read from `a.f` at line 2, refers to the same object and is used later at line 5; `c` took that object out of `a.f` at line 3". The remedies are to use `b` before the transfer, or to read `a.f` again after the `move`.

## 7. Evidence

- Model: `docs/research/soundness/bzcore-l1/bzcore.py`, switch `K5_names`; `examples/value_names.py`; outputs `out/value_names_*.txt`.
- Probes: `docs/research/value-names/`.

## 8. Decisions needed

1. Stage A as an error. Recommended: yes.
2. Stage B as an error, once counted over the tree. Recommended: yes. It replaces a special rule with a general one and removes its window text.
3. The put-back shape (§3, ninth row). Recommended: leave it rejected, for consistency with a borrow taken from the local.
4. The unseen-body cases. Recommended: report them, and count real sites before considering a signature marker.
