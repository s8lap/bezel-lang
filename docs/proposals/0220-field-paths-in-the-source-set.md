# Proposal 0220 — Field paths: a borrow records the field it was read through, and follows the value when it is moved out

| | |
|---|---|
| **Status** | graduated-v0.370 — stage A and the report graduated v0.369 (spec §28.3.9 *Field paths* and §28.3.12 clause 5), stage B v0.370 (spec §28.7 *Use after a certain end*), both 2026-12-22. The field-path form with the decisions in §8; an earlier form's acceptance was withdrawn the same day (§9) |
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

K2 already lists a field path as something a borrow can come from. This proposal uses that. `b` records that it was read through `a.f`, and when `a.f` is moved into `c`, `b` becomes a borrow of `c`. The rule that already rejects `var b := c; … move c; b.M();` then rejects the program above.

Stage A applies this to transfers, where the failure is a race with no reliable run-time check. Stage B applies them to uses of a borrow whose value is certainly disposed, where checked mode already faults. The compiler rejects what the method body itself shows. Where the answer depends on the caller or on a body it cannot see, the trust-admission report names the site instead.

## 1. The problem

As the checks use it today, the source set (K2) answers how long a borrow may live. The freeze (K5) needs a different fact: which value the borrow refers to. For a borrow of a local the two coincide. For a borrow of a field they part as soon as the field's value moves.

§28.3.9 *Scope* clause 1 therefore leaves the shape to the programmer as a K4.3 obligation. Disposal sets no flag on a transferred object, so checked mode is not a dependable backstop.

MEASURED on the r48 prerelease, with a nullable field and the bare `move a.f`: the direct form, the same form through an alias of the borrow, through an alias of the holder, through two parameters that are one object, through a callee's `move`, and through a getter all compile with no error and no trust-admission line. All six read an object that another domain owns. A borrow taken from inside the moved value (`doc.page!.First()`) does the same, and there checked mode raised in 5 of 8 runs.

## 2. The rule ▲

### 2.1 Sources with paths

1. A path is a root and the owned fields read from it: `a`, `a.f`, `a.g.f`. A null-forgiving `!` and a narrowing do not change it. The root is a local, a parameter, `this` or static storage.
2. `var b := r.f;` has the source `s.f` for every source `s` of `r` that is an exact path, so after `var h := a;`, `h.f` is `a.f`. For a source of `r` that is not an exact path, `b` has that source, with "inside" (item 3), and also `r.f`, rooted at `r` itself.
3. A borrow that a call, an accessor or an indexer returns, or that a pattern binds to a payload, is somewhere inside each source it has today: inside `doc.page` for `doc.page.First()`, inside `doc.page.Lines` for `doc.page.Lines[0]`. The value itself counts as inside.
4. A read of a plain (non-`owned`) field gives an unknown place, since the holder does not own the value. K2.3's bound by the holder stays.
5. Paths go wherever sources go today: into re-borrows, captures, borrow-bearing values, frames and `ref` locations, and through joins as a union. The holder bound (K2.3) is computed as today.
6. When an owned value moves from a path to a new place, every source that begins with the old path begins with the new place instead. The new place is a binding (`var c := move a.f`, `var d := move c`) or a field (`a.f := move c`, `node.next := move head`). For a store through a borrow `h`, the new places are those a read of `h.f` gives, the "inside" sources of `h` included. This holds with or without `with`, and through `!`, a cast, parentheses, `??`, and the arms of an `if` or `case` expression. An owned value that is never bound counts as bound to a hidden local.
7. Where `r` has several sources, `r.f` names several places; a place known only to be inside a cut path (item 8) is uncertain in the same way. A move out of it adds the new source beside the old ones, and a write to it adds an unknown place, because neither is certain. Neither changes the sources of `r` itself: ownership is a tree, so the value at `r.f` is not `r` and does not own `r`.
8. Otherwise a source whose place is overwritten, disposed, reassigned or out of scope becomes an unknown place. A path longer than eight fields is somewhere inside its first eight.

Everything is computed within one body, with the fixpoint K7 already requires. The bound in item 8 keeps the sets finite in a class that owns a value of its own type. More sources never remove a rejection, and the checks of §2.2 and §2.4 read the solved sets, so the result does not depend on the order of solving.

### 2.2 Stage A: transfers

A consume that K5 freezes today is also frozen while a live local borrow has a source that begins with the consumed binding. This covers drop-on-overwrite of a binding (K5.2) and the transfers (K5.1), except a `move` into a local or a store into an owned field. There the value stays in the body's view and the borrow follows it by item 6. A property setter and a collection slot are not owned fields. Nor is the exception made where the holder has a source inside a lock's guard or static storage: another domain may reach the value there once the lock is released, so that store stays a frozen transfer. What K5 rejects today at those two sites, a borrow taken from the local itself, stays rejected.

A `move` out of a field directly into a consuming position, `Domain.Spawn(W, move a.f with e)`, is a transfer of a hidden local, and is frozen while a live borrow has a source that begins with `a.f`.

### 2.3 Stage B: uses of a dead value

A use of a borrow is an error where, on every path to the use, the borrow had one source, that source was an exact path, no unseen code (§2.4) that could reach the value had run since it was read or moved, no value that may be the same object had been moved out of a field since, and the value at that exact path was then disposed. For an overwrite the window ends where its right-hand side begins, as in §28.7. The disposals are the explicit ones, drop-on-overwrite of a binding or a field, and the implicit disposal at scope end.

The disposal of an owner does not count for the values it owned, because its destructor may have moved them out (K9.3).

§28.7's *Use after a dominating field write* stays as it is. Stage B adds three shapes that rule leaves to run time: an alias of the local, a taker that is disposed, and a taker whose scope ends.

### 2.4 What is reported, and what stays with the programmer

Under `--report-trust-admissions`, a transfer that is not frozen is reported while a live local borrow may be the same object as the transferred value or lie inside it, and only the caller or unseen code decides. The transfers are those of §2.2: a `move` into a local or a store into a field is not reported. The test is deliberately broad and tracks no objects.

Unseen code is the list §28.7 gives for its window, with lazy static initialization added: calls, constructors included, accessors, user-defined operators, function-value invocations, `await`, `yield return` and the disposal of another value.

An owned local is exposed once unseen code can have reached its value: it, or a borrow rooted at it, was a receiver or an argument or was stored in a field, a collection or a closure, a call returned it, an exposed value was stored in one of its fields, or it was taken out of an exposed local or out of a place not rooted at an owned local. A new object is exposed when its constructor was given an argument that can hold a reference. An `owned` parameter is exposed from the start. Exposure passes on with a move and does not end. A borrow is reachable unless every source it has is rooted at an owned local that is not exposed.

The check keeps a set of pairs, a borrow and an owned local that may be one object or one inside the other. A transfer is reported when a live borrow is paired with the transferred local. A pair is added in these cases:

- unseen code runs: every reachable borrow with every exposed owned local, those the code returned included. An `out owned` result, an awaited value and an iterator's element count as returned.
- `c` is moved out of a field, for each borrow `b` with a source outside that field, when the root of a source of `b`, or the root of the field, is not an owned local, or `b` was reachable when unseen code ran since it was read, or `b` is somewhere inside a value that owned the field, or `b` is already paired with that field's root.

A borrow is never paired with a value taken out of its own field. A pair passes to a re-borrow of the borrow, to the local a value moves to, and to the root of the field it is stored in. After a store through a borrow `h`, what follows the value also takes the pairs of `h`. The types must allow the pair: the static type of `b` can be that of the transferred value, or of something a value of that type can hold, its subclasses' fields included. Two unrelated classes cannot be one object. `Object`, an interface and a type parameter allow everything.

The usual sources are two parameters, or `this` and a parameter, that the caller may have made one object; a getter; a method that takes a value out of a field; and a call that may have exchanged two fields.

These are not rejected because most such code displaces nothing (§4). `var b := p.f;` beside a transfer out of `q.f` is ordinary code when `p` and `q` differ.

Two cases have no line at the transfer, and like every guarantee of Appendix C.3 the rule assumes that no object owns itself (§28.13's *Cycles leak*). A constructor given nothing that can hold a reference can still store `this` in a static field; that store has its own report line today. And a callee can move the value out of the field and send it to another domain itself. The caller holds `b` across the call and sees no transfer. K4.3 keeps both obligations, and closing the second needs a fact in the callee's signature (§5).

## 3. Traced examples

`R` declares `owned f: Q`, `W` takes an `owned` parameter, and `a` is a local holding a fresh `R`.

| Program | Today | Stage A | Stage B |
|---|---|---|---|
| `var b := a.f; var c := move a.f with new Q(); Domain.Spawn(W, move c); b.M();` | accepted | rejected | rejected |
| `var line := doc.page.First(); var p := move doc.page; Domain.Spawn(W, move p); line.M();` | accepted | rejected | rejected |
| the first program with `var d := b;` and `d.M()` | accepted | rejected | rejected |
| the first program with `var h := a;` and `move h.f` | accepted | rejected | rejected |
| `var h := o.g; var b := h.f; var r := move o.g with …; … move r … b.M();` (the owner moved, not the value) | accepted | rejected | rejected |
| parameters `p`, `q`: `var b := p.f; var c := move q.f with new Q(); … move c … b.M();` | accepted | reported | reported |
| `b.M()` moved before the transfer | accepted | accepted | accepted |
| `var b := a.f;` read after the replacing `move` | accepted | accepted | accepted |
| `var b := a;` (a borrow of the holder), then the same transfer, then `b.M()` | accepted | accepted | accepted |
| `var c := move a.f with new Q(); b.M();` with `c` kept | accepted | accepted | accepted |
| `var c := move a.f with new Q(); a.f := c; b.M();` (the value put back) | accepted | accepted | accepted |
| `var c := move a.f with new Q(); d.f := c; Domain.Spawn(W2, move d); b.M();` | accepted | rejected | rejected |
| `var pg := doc.page; var old := move doc.page with …; archive.Add(move old); pg.M();` | accepted | rejected | rejected |
| `var d := b; a.f := new Q(); d.M();` | accepted, faults | accepted, faults | rejected |
| `var c := move a.f with new Q(); c.Dispose(); b.M();` | accepted, faults | accepted, faults | rejected |

The row that borrows the holder is what the earlier experiment got wrong. It kept only the fact that some borrow of `a` was live, and could not tell a borrow of `a` from a borrow of `a.f`. That caused 510 needless rejections out of 552.

The last of the added rejections, `archive.Add(move old)`, is correct code when `archive` is in the same domain and keeps the value. It is rejected today when `pg` borrows from a local, because an `owned` argument is a transfer wherever it goes.

## 4. Measurement

The executable kernel model runs every program within a bound on every path. "Today" is the kernel with K5.3-b. The extended model adds an owned field inside an owned field, plain parameters that may be one object, a call that may overwrite a field, one that may exchange two fields, a getter, a method that may return its receiver, a method that may return the displaced value, calls that use an object an earlier call kept, a constructor that registers its object, a call that rebinds a borrow through `ref`, and a linked list. Each race is matched to the report at the raced object's own transfer. "Needless" means that no run of the rejected program is bad. Programs that only copy a dead borrow and never read it are left out of the table; §28.7 rejects such a copy today.

MEASURED:

| Sweep | Accepted today | Can race today | Stage A rejects, bad on some run | Stage A rejects, needless | Stage B adds | Reported, can race | Reported, never races |
|---|---|---|---|---|---|---|---|
| Locals and fields, 5 statements | 142,986 | 6 | 12 | 0 | 294 | 0 | 0 |
| After `var b := a.f;`, 4 more, with calls | 24,984 | 43 | 51 | 0 | 879 | 22 | 7 |
| After `var b := a.F;`, 4 more, with calls | 24,984 | 43 | 0 | 0 | 28 | 43 | 12 |
| After `var c := a.f;` on a parameter, 4 more | 182,922 | 400 | 344 | 0 | 3,037 | 210 | 94 |
| The same with two parameters, 3 more | 10,042 | 4 | 2 | 0 | 72 | 3 | 0 |
| After `var b := a.g; var c := b.f;`, 3 more | 7,998 | 10 | 11 | 0 | 400 | 5 | 0 |
| After `Swap(a, b);`, 3 more, with kept objects | 16,088 | 4 | 0 | 0 | 2 | 4 | 12 |
| After `a` is handed to a call and `a.f` replaced, 3 more, with kept objects | 64,727 | 9 | 0 | 0 | 3 | 9 | 0 |
| 4 statements, with `if` and `while` | 1,387,401 | 96 | 36 | 0 | 228 | 72 | 0 |
| 600,000 random bodies of 4 to 9 statements, with everything above | 280,068 | 48 | 11 | 0 | 103 | 40 | 218 |
| 600,000 more, each ending in a transfer and a use | 201,092 | 9,060 | 774 | 0 | 273 | 8,313 | 27,939 |
| After `var b := a.next;` on a list, 4 more | 40,372 | 62 | 184 | 0 | 3,439 | 0 | 0 |
| 300,000 of the second random kind, with lists | 108,090 | 3,628 | 318 | 0 | 141 | 3,323 | 11,405 |

- No accepted program races without a report at that transfer, under either stage, in any sweep. Nothing is newly accepted.
- No sweep contains a needless rejection. The earlier forms had two to four kinds; the borrow now follows a value that is stored or moved to another local.
- Four kinds of correct code are rejected that the sweeps do not show, because the model has no such statement or reaches it only with five more. A same-domain `owned` argument (§3). A call result that the moved value never owned, `var lg := doc.page.GetLog();`, since item 3 cannot tell. And two holders chosen together, `if x then r := a; s := d; else r := d; s := a; end;` with a borrow from `r.f` and a transfer out of `s.f`. And a second borrow of the node a loop has walked to: after `while … do cur := cur.next; end;`, `var rest := move cur.next; out.Add(move rest); cur.Touch();` is accepted, but the same with a copy `var k := cur;` and `k.Touch()` is not, since `cur.next` and `k` have overlapping paths. For a borrow of a local, the first three are rejected today. The remedy is the same in each: read the borrow again, or before.
- The report is noisy. In the best sweeps most of the reported transfers can race. In the random programs it is about one in 6 in the first row and one in 4 in the second. That is why these are reported and not rejected.

Limits. The model has one field per class, two levels deep, a list node that owns the next one, and no nullable field, lock, static storage, closure, collection, borrow-bearing record, choice or frame. It has no callee that transfers a value itself, and it lets a parameter appear in mid-body, which adds reports that cannot race. Those parts of §2 are reasoned, not measured. The model says nothing about the rate in real programs. Proposal 0210 scanned 743 slot-`move` sites in `tests/` and `docs/` and found no instance of the direct form. Aliased parameters have not been scanned.

The tree count (2026-12-22, before stage B graduated). A prototype of both checks ran inside the compiler's front end at `925905626`, over every `.bzl` file in the repository and the programs held as strings in the C++ tests, those built from a shared header joined where that was mechanical. MEASURED:

| | Programs |
|---|---|
| Compile without an error | 16,227 |
| of these, hold a local borrow of an owned field | 104 |
| of these, also dispose of, overwrite or move out of an owned field | 70 |
| Hold a use stage A or stage B rejects | 16 |

The 16 are 9 corpus cases written for stage A, 6 probes of this proposal, and one probe of an earlier study that shows the same defect. Stage B alone accounts for 2, both probes. The prototype ignores calls, which counts too much. It does not follow a borrow through a join of different sources, a record, a closure or a pattern, which counts too little. So the other 55 programs that hold both (one of the 16, a `move` written directly in a transfer, is outside the 70) a borrow of an owned field and an operation that could end or move the value were read by hand, and neither stage rejects one. Programs that do not compile are not in the figures, most of them fragments or tests of other errors. The count shows that the tree pays nothing. With 104 programs that have the ingredients, it says little about other code.

## 5. Declined rows reopened, and alternatives

`DECLINED.md` defers "Freezing the transfer of a slot-displaced value" until a model separates a borrow of the field from a borrow of the holder and measures no needless rejection. This model makes the separation. It measures no needless rejection in its sweeps. The four kinds §4 names outside them remain. Three are rejected today for a borrow of a local, so rejecting them for a field makes the rule uniform. The fourth is rare, and using the walking borrow itself avoids it. So the bar is relaxed for them (§8).


1. Keep the report only (proposal 0210 as it stands). Declined: the current compiler does not implement it, it needs a flag few builds pass, and it names only the direct form.
2. Give every owned value a name, and track which names each field may hold. This was the earlier form of this proposal. Declined: it needed names for values from earlier loop rounds and for whatever unseen code may have stored, it rejected a field read again after the `move`, and it still missed a borrow taken from inside the moved value.
3. Freeze the replacing `move` while a borrow of the field is live. Declined: the borrow stays valid while the taker holds the value, and K5.6 declines a freeze on fields.
4. Require exclusive access to an object before moving out of its field, as Rust does. Declined: it is the exclusive-writer rule the language leaves out by design (rationale §1).
5. Reject what is reported. Declined on §4's figures and on ordinary code: `var cur := buf.Current; var m := buf.Next(); ch.Send(move m); cur.Use();` displaces nothing in most buffers.
6. Record in a method's signature that its result may come out of a field, or that it sends such a value away. Deferred. It would close §2.4, but it is a new announcement every caller reads, and an effect derived from the body is what `DECLINED.md` already turns down for interfaces. The bar is a count of real reported sites.
7. Loosen the holder bound, so that after the exchange `b` may outlive `a` while `c` keeps the value. Sound in principle, and left for later: this proposal only adds rejections.

Collection slots are not paths. "The same slot" is not a fact about a path, since an insertion shifts it, which is `DECLINED.md`'s ground for proposal 0210's slot leg. A borrow of an element is inside the collection (item 3), so a transfer of the collection is frozen, and a transfer of a value taken out of a slot is reported.

## 6. Kernel classification, migration and implementation

Kernel: stage A is a derivation from K5.1 with the subject of K5's "borrow of its current value" made exact. Stage B is a derivation from §28.2's dominated-use error. K2.1 already admits a field path as a source; what is new is that a source keeps the path and that a `move` rewrites it. K5.6 keeps its meaning for a write that disposes the old value. A `move` out of a field straight into another domain is the one new freeze at a field, and K5.6 has to say so. Body locality (proposal 0105 §1): local.

T3 in proposal 0047 still needs a condition. For a program in which no transfer is reported and no callee transfers a value it took out of a field, T3 holds without the slot-kill clause.

Migration. The replacing `move … with` does not compile yet, so stage A can reach today's code only through the bare `move` at a nullable field. HYPOTHESIS: few tests change. The common linked-list and put-back shapes stay accepted. The implementing change must first run in counting mode over `tests/` and the examples and report each rejected site. Stage B lands only after the same count, which §4 now holds.

Implementation. Each source in the flow state gains a list of fields and an "inside" mark, and a `move` rewrites the sources that begin with the moved path. The report needs three more facts per body: the exposed locals, the borrows unseen code has run past, and the pairs to report. HYPOTHESIS: the freeze costs what it costs now, and the pairs are bounded by live borrows times owned locals.

Diagnostic for the opening program, at `move c`: "cannot transfer `c`: `b`, read from `a.f` at line 2, refers to the same object and is used later at line 5; `c` took that object out of `a.f` at line 3". The remedies are to use `b` before the transfer, or to read `a.f` again after the `move`. The second is accepted, at every depth and after any call.

## 7. Evidence

- Model: `docs/research/soundness/bzcore-l1/bzcore.py`, switch `K5_paths`; `examples/read_paths.py`; outputs `out/read_paths_*.txt`.
- Probes: `docs/research/read-paths/`.

## 8. Decisions

The rework (§2) was accepted on 2026-12-22, with these decisions:

1. Stage A lands as an error.
2. Stage B lands as an error, once the tree has been counted (§6). It adds to §28.7's rule and replaces none of it.
3. The needless rejections of §4 are accepted, and the deferred `DECLINED.md` row's bar of none is relaxed for them. The four shapes accepted then are gone; the kinds in §4 are what remains, the last of which has no counterpart for a local.
4. What depends on the caller or on an unseen body, two parameters included, is reported and not rejected. A signature marker is considered only after real sites are counted.

The fixes made after the last recheck (§9) are reviewed with the spec wording, before stage A graduates.

## 9. Critique record

The first form gave each owned value a name. Three critiques on 2026-12-22 found it wrong each time, always in the part that estimated which objects unseen code may have changed.

- The first returned REFUTED: moving the owner of the borrowed value, a method returning its receiver, and a call exchanging two fields raced unreported, and correct loops were rejected.
- The second returned SOUND-WITH-FIXES: an object kept by an earlier call raced unreported.
- An independent check, after acceptance, returned NOT-READY for stage A. A borrow from inside the moved value raced unreported. A field read again after the `move` was rejected once any call had run on its holder. A local passed by `ref` and a constructor that registers its object raced unreported. The set of names grew quickly with calls and depth.

Every one of these programs is a worked shape in `examples/read_paths.py`. The path form replaces the names, and leaves what unseen code may have done to the report alone.

A fourth critic reviewed the path form and found the design sound: stage A and stage B ready with fixes, the report not ready as worded. No race went unreported in the model. The changes:

- What `h.f` names depended on whether `h` had one source or several, so the verdict depended on the solving order. Items 2 and 7 now take the union.
- The report's text left out pairs the model carries and values never bound. §2.4 now states the pairs, and item 6 the hidden local.
- Stage B's text excluded its own examples, since `new Q()` is a call. The window now ends as §28.7's does.
- A push onto the front of a linked list, with the bare `move`, would have been rejected. A store into a field no longer freezes a borrow that can follow the value.
- Plain fields, `??` and arms, subclass fields and `owned` parameters had no rule. They do now.

The same critic rechecked the revision. Stage B and most of the earlier findings were settled, and the change that lets a borrow follow a stored value had gaps, now closed:

- A store through a borrow obtained from a call lost track of what that borrow lay inside, and raced unreported.
- Cutting a list at the node a loop had walked to was rejected. The model had no list and now has one.
- A store under a lock or into static storage would have published the value unseen.
- A path cut at eight fields lost its root.

A fifth critic reviewed the spec text of v0.369 and returned NOT READY: the design held, the wording did not yet say it. What changed in the rule itself:

- A write or a `move` at a path of exactly eight fields treated the cut place as certain, so another borrow of the same node lost its root and raced unreported. Such a place is now uncertain (item 7), in the model too, with worked shapes at seven, eight and nine fields.
- A callee that exchanged a value through a borrow from inside a local was covered by the model and not by §2.4's words. They now say so.

The rest was wording: the spec had to say that paths only add to today's freeze, that at the two excepted positions only the holder source counts, and that a value taken out of a collection slot is reported.

A sixth critic reviewed the spec text of v0.370 and returned READY-WITH-FIXES: the design held and the model agreed. The rule's words now differ from §2.3 in these places, each a narrowing or a clarification:

- A pair no longer includes a borrow's own root or taker, which had left the rule with nothing to reject.
- An overwrite of a binding is not an end here, since stage A freezes it already.
- A reassigned root and a thrown value make the source unknown. The model did this already.
- A place whose type can hold a runtime-managed value has no certain end by overwrite, discard or scope exit, and a value of a move-only type has none at all.
- A local stored in a field of an unexposed local is not exposed by that, as in the model.
