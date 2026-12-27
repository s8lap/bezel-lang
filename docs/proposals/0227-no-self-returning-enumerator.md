# Proposal 0227 — An enumerator is always a separate object

| | |
|---|---|
| **Status** | graduated-v0.381 — 2026-12-27, with the decisions in §7 (spec §29.1 *An enumerator is a separate object*); compiler half outstanding |
| **Tracking issue** | [#11628](https://github.com/s8lap/bezel-lang/issues/11628) (compiler half). Related: [#3255](https://github.com/s8lap/bezel-lang/issues/3255), [#11035](https://github.com/s8lap/bezel-lang/issues/11035) |
| **Target documents** | spec §29.1, §29.2, §36.5 (the callee side of rows 2 and 3), §36.6 (*Calls mint*, clauses 5 and 6), Appendix C.1 and F (K6.3, the register). rationale §5.26. code-generation reference §4.3 (one row). `DECLINED.md` (two rows changed, two added). The rule cases that §4 lists. No grammar change and no library member. |
| **Written against** | spec v0.380 |
| **Change class** | Design change (spec-change process §2): it rejects programs that the text accepts, and retires axiom A15. |

Unprefixed § are language-spec sections at v0.380. ▲ marks proposed normative text. MEASURED marks a compiler probe or a count (§6). READ marks a verdict taken from the text.

## 0. Summary

A class may be both a sequence and its own enumerator today, by returning `this`:

```bezel
public class CountUp: IEnumerable<int>, IEnumerator<int>
  // MoveNext and Current
  public method GetEnumerator(): owned IEnumerator<int>
    return this;
  end GetEnumerator;
end CountUp;
```

This is the only place where a borrow may be returned as a fresh enumerator. It needs an axiom of its own (A15) and a special disposal, and it surprises whoever loops over the object. No document, library type or compiler source uses it.

This proposal removes the exception. `return this;` is then rejected by the rule that rejects every other borrow there, and `GetEnumerator()` returns a separate object. No rule is added.

## 1. The problem

The loop owns the enumerator that it asks for, and disposes it. When the enumerator is the collection itself, the loop disposes an object that somebody else owns:

```bezel
using var c := new CountUp(3);
for var x in c do … end;     // three elements; c is disposed here
for var x in c do … end;     // c has been disposed, and its cursor is at the end
```

- READ: the first loop disposes `c`, although `c` is still in scope and its declaration says that it ends with the block. In checked mode the second loop raises `DisposedAccessException`. In unchecked mode it is undefined behavior (§37.1).
- MEASURED: the prerelease finds three elements, then none, with no error. It does not yet dispose `c` at the end of the loop (#11035).
- The class cannot repair this. Its author sees one object with two jobs, and the caller sees an ordinary collection. Nothing in the signature tells that the sequence can be read once.

The form also contradicts two sentences of the protocol. §29.1 says that `GetEnumerator()` "produces a fresh enumerator positioned just before the first element", and §29.11 that each call "produces an independent enumerator".

The text pays for the exception in seven places: a paragraph in §29.1, a clause in §29.2, a sentence in each of §36.5, §36.6, Appendix C.1 and K6.3, and the register row. v0.380 added another meeting point. A call of `GetEnumerator()` on a fresh object hands the object to the enumerator, so for `new CountUp(3).GetEnumerator()` the object would hold itself.

The compiler has paid too. At least five defects came from it: [#2384](https://github.com/s8lap/bezel-lang/issues/2384), [#2443](https://github.com/s8lap/bezel-lang/issues/2443), [#6343](https://github.com/s8lap/bezel-lang/issues/6343), [#6376](https://github.com/s8lap/bezel-lang/issues/6376) and [#6382](https://github.com/s8lap/bezel-lang/issues/6382), two of them double frees. #11035 is open, and so is the first half of [#7595](https://github.com/s8lap/bezel-lang/issues/7595).

No record says what the exception is for. It was noticed in the test suite when v0.258 unified the iterable calls, and written down so that the text would match the compiler.

## 2. The rule ▲

In §29.1, *The self-returning enumerator (recorded seam)* becomes:

> ▲ **An enumerator is a separate object.** `GetEnumerator()` returns a fresh or owned enumerator, so its body may not `return this;` ([§36.6](#sec-factory-methods-and-sourceless-returns), clause 6). The enumerator borrows the collection, which must outlive it. A loop keeps a fresh source until its enumerator is disposed ([§29.2](#sec-desugaring-of-for)), and an enumerator that is asked of a fresh object holds that object ([§39.4](#sec-deferred-activation)). A class that keeps its position in its own fields moves them to a cursor class, which may be nested ([§11.6](#sec-nested-types)), and returns `new Cursor(this)`, or gives the elements with `yield return` ([§29.3](#sec-iterator-methods)). A source that can be read once may offer an iterator method instead, such as `Lines(): IEnumerable<string>`. A static one that takes the source as an `owned` parameter ([§29.8](#sec-iterators-with-owned-parameters)) ends it with the loop.

The exception goes from the other places:

- §29.2: the clause from "where the source is" to "the object's own owner". Both bindings are disposed.
- §36.5: "One named admission: …".
- §36.6, clause 5: the list of admitted sources gains "a `new` expression", which it admits today without naming it. The code-generation reference gets the same words.
- §36.6, clause 6: the parenthesis on the self-returning enumerator. The remedy that the clause names gains "for `this`, a separate cursor".
- Appendix C.1 and K6.3: the closing clause of each.
- Appendix F.2: the row of A15 becomes a tombstone. Ten axioms and five tombstones remain, and the sentence that counts them changes. The register keeps its title, since retired numbers stay in it.
- Rationale §5.26: its count changes too, and the entry becomes a tombstone that gives the reasons of §1 in two sentences.

### What follows from it

- A class may still implement both interfaces. It returns another object from `GetEnumerator()`.
- One object can still be both, by a route that needs no exception: an object that owns itself through an `owned` field can move itself out (§41.2 *Cycles leak*). The loop then owns it, and one disposal is right.
- An alias of `this` (`var t := this; return t;`) is a borrow and is rejected too, as it is today: A15 admits the word `this` only.
- The owning and asynchronous members (`GetOwningEnumerator()`, `GetAsyncEnumerator()`, `GetOwningAsyncEnumerator()`) do not change. A15 never named them, so `return this;` is already rejected there.
- There is no way around the rule by another return type. A member that returns the class's own type does not implement `IEnumerable<T>` (§11.2), and a `for` loop accepts no source that does not implement it (§29).
- `return this;` for call chaining (§36.4, `sb.Append(x)`) is a different rule and stays. It returns a borrow as a borrow.
- The compiler may still reuse one object for a sequence and its first enumerator where a program cannot tell. That is an optimization, as it is for iterator methods.

## 3. Traced examples

READ, except where the last column says otherwise.

| Program | v0.380 | Then |
|---|---|---|
| `GetEnumerator(): owned IEnumerator<int>` with `return this;` | accepted | rejected |
| the same, declared `IEnumerator<int>` | accepted | rejected |
| `GetEnumerator()` with `return new Cursor(this);`, two loops over a named object | accepted | the same; both loops see every element (MEASURED) |
| `for var x in new Bag(1) do`, `Bag` using a cursor | accepted | the same; the cursor is disposed first, then the bag (MEASURED) |
| `GetEnumerator()` with `yield return` in its body | accepted | the same |
| a named reader with `Lines(): IEnumerable<string>` | accepted | the same (MEASURED) |
| the header of a file in one loop, `break`, the rest in a second loop, over a self-returning reader | the second loop uses a disposed object | the class is rejected |
| the same with two calls of `Lines()` on a named reader | accepted | the same; the second loop goes on where the first stopped (MEASURED) |
| `for var s in new Reader(p) do`, a self-returning reader | accepted | the class is rejected |
| `for var s in new Reader(p).Lines() do` | rejected (§39.4) | rejected; name the reader, or use the next row |
| `for var s in LinesOf(new Reader(p)) do`, `LinesOf(owned r: Reader)` a static iterator method | accepted | the same (MEASURED) |
| `GetAsyncEnumerator()` with `return this;` | rejected | rejected |
| `method Add(x: int): Builder` with `return this;` | accepted | the same |

## 4. Cost

- A class that is its own enumerator needs a rewrite. The usual one moves the position fields and `MoveNext`/`Current` to a second class, about six lines more. With `yield return` the class gets shorter.
- A reader that is made in the loop header needs a name or a static iterator method, as the table shows. The self-returning form allowed it directly.
- `Lines(): IEnumerable<string>` does not say "once" either. A second loop over a reader at its end finds nothing, and only the documentation can warn of it. What improves is that the loop no longer disposes the reader.
- Each direct loop allocates a cursor, which the self-returning form saved. It matters only in a loop over a very short sequence that runs very often. There the class can offer an indexer and a `Count`, which a counted loop reads without any enumerator.
- The rule case `s29_1_0005` becomes a rejection. The ten cases `s28_9_4702`–`4711` use such a class to test getters, and get a cursor class. Their expected output does not change.
- MEASURED: 26 compiler test files hold such a class. Some test the form itself and turn into rejections or go; the others use it as a convenient sequence and get a cursor. The list is taken again when the check is implemented.

Implementation: the check exists. `Ownership.cpp` rejects a returned borrow at these types and lets `this` through by name, and with the return type spelled `owned` it already rejects it. The run-time comparison of the enumerator with its source then has nothing left to find in a program that passes the check. Whether it can go is a compiler decision, since an imported module may have been built before the rule.

Two compiler gaps matter for the diagnostic, which should name a remedy that works. A loop over a class whose own `GetEnumerator()` has a `yield return` body is not implemented, so the diagnostic should offer the cursor class first. And the compiler accepts a loop over a class that lists only `IEnumerator<T>`, or neither interface, which §29 rejects. Without that check, dropping `IEnumerable<T>` from the class would keep the old form working by accident.

## 5. Alternatives

1. Keep the exception. The text stays as it is and the double-job class stays legal. This has a cost at every rule that asks who disposes an enumerator, for a form that nothing in the repository needs.
2. Keep it, with a warning. The reader of a loop still cannot see that the collection ends with it, and every rule keeps its exception.
3. Let the loop skip the disposal of a self-returned enumerator, so that the named object survives. The loop cannot know: through `IEnumerable<T>` the body is invisible. A run-time comparison would decide it, and then the same loop would dispose in one program and not in another. A second loop would still find nothing.
4. Give the protocol a second member for a receiver that is its own enumerator (`DECLINED.md`, #3255). It makes one member mean two things at a direct call and at a call through the interface. The row asks for a measured cost of the run-time check, and for a predicate that gives one answer at both calls. Neither has come. With A15 gone there is no form to serve, so the row becomes `rejected`, and a new `retired` row records A15. A third row, on a call chain that starts at a `new` expression, gives A15 as its reason and will name the announcement table instead.
5. Let a `for` loop take an owned `IEnumerator<T>` as its source. That is the honest type for a source that can be read once (§29.3 calls it single-use), and the loop would dispose it. It is a new form of loop with its own questions, and nothing here needs it, since the iterator methods of §3 cover the use. It is deferred, not declined, and can be added later without breaking a program. `DECLINED.md` gets a row for it.
6. Forbid a class to implement both interfaces. It rejects more than is wrong, and needs a rule of its own. The two interfaces do no harm on one class when `GetEnumerator()` returns another object.

### A gap in §40.2

READ: §40.2 *Owned erasure* does not let an owned value that carries a source reach an `owned` return slot whose type is not a carrier type. `new Cursor(this)` carries `this`, and `IEnumerator<T>` is not a carrier type (stdlib §1). So the replacement that §2 names, and any other user-written enumerator that stores a borrow of a class or interface, would become an error once *Staging* ends. In this revision the section changes no verdict, so all of them are legal.

The gap is older than this proposal and does not depend on it. It is a question about §40.2, to be answered before stage 2 of proposal 0212, and it gets an issue of its own. The answer is not one short sentence. The declared type of the member announces that the frame carries sources, but the caller counts only those of the receiver and of the plain arguments. A cursor over an `owned` parameter that itself holds a borrow must therefore stay rejected (`static method Walk(owned v: View): IEnumerator<int> => new ViewCursor(move v);`). So must one that is returned through a generic declaration (`Make(): owned T` at `T = IEnumerator<int>`), where the type announces nothing.

## 6. Evidence

The probes and the counting script are in [`docs/research/self-returning-enumerator/`](../research/self-returning-enumerator/README.md).

- MEASURED: an enumerator member returns `this` in 26 compiler tests and 11 rule cases, and in no document, library type or compiler source. There are no external users to ask.
- MEASURED: the prerelease rejects the form when the member is declared `owned IEnumerator<T>`, as the interface spells it. Only the shorter spelling compiles.
- MEASURED: the cursor and the two iterator methods of §3 run, and dispose every object once and in order.

## 7. Decisions

Decided on 2026-12-27, all as recommended:

1. The rule of §2 is accepted, and A15 is retired.
2. The form is rejected at once, with no period in which it only warns. There are no external users, and the compiler's tests move with the check.
3. The gap in §40.2 (§5) is a question of its own, to be settled before stage 2 of proposal 0212.

## 8. Critique record

One independent critique, 2026-12-27. Verdict: sound with fixes. It confirmed that no rule is wrong or left dangling without A15.

| Finding | Outcome |
|---|---|
| §40.2 *Owned erasure* would reject `return new Cursor(this);` once it takes effect | §5, a question of its own |
| The unchecked second loop is undefined behavior, not an empty loop | §1 |
| `Lines()` does not say "once", and a fresh reader loses its loop | §2, §3 and §4 |
| "They always name two objects" is false for an object that owns itself | the clause went; §2 names the case |
| "The collection must outlive the loop" is wrong for a fresh source | §2, the paragraph for §29.1 |
| The lists of places were incomplete, clause 5 did not name a `new` expression, and one row of `DECLINED.md` was misread | §2, §5 |
| A loop over an owned enumerator was missing as an alternative | §5, alternative 5: deferred |
| §29.1 and §29.11 already contradict the form | §1 |
| `#6378` as a sixth defect | not taken: it concerns a fresh object that `GetEnumerator()` returns |

The same critic read the revision. Its one blocking point was about a sentence that the revision had added to §40.2 to close the gap: it let a cursor outlive what an `owned` argument borrows. The sentence is out, and §5 describes the gap instead. The critic agreed on `#6378` and found the rest correct.
