# Proposal 0227 — An enumerator is always a separate object

| | |
|---|---|
| **Status** | under-review — 2026-12-27; the decisions are in §7 |
| **Tracking issue** | none yet; one is filed for the compiler when the rule lands. Related: [#3255](https://github.com/s8lap/bezel-lang/issues/3255), [#11035](https://github.com/s8lap/bezel-lang/issues/11035) |
| **Target documents** | spec §29.1, §29.2, §36.5 (the callee side of rows 2 and 3), §36.6 (*Calls mint*, clause 6), Appendix C.1 and F (K6.3, the register). rationale §5.26. code-generation reference §4.3 (one row). `DECLINED.md` (one row). The rule cases that §4 lists. No grammar change and no library member. |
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

- READ: the first loop disposes `c`, although `c` is still in scope and its declaration says that it ends with the block. In checked mode the second loop raises `DisposedAccessException`. In unchecked mode it finds no element and reports nothing.
- MEASURED: the prerelease finds three elements, then none, with no error. It does not yet dispose `c` at the end of the loop (#11035).
- The class cannot repair this. Its author sees one object with two jobs, and the caller sees an ordinary collection. Nothing in the signature tells that the sequence can be read once.

The text pays for the exception in ten places: a paragraph in §29.1, a clause in §29.2, a sentence in each of §36.5, §36.6, Appendix C.1 and K6.3, the register row and the headings that count it. v0.380 added another meeting point. A call of `GetEnumerator()` on a fresh object hands the object to the enumerator, so for `new CountUp(3).GetEnumerator()` the object would hold itself.

The compiler has paid too. Five defects came from it: [#2384](https://github.com/s8lap/bezel-lang/issues/2384), [#2443](https://github.com/s8lap/bezel-lang/issues/2443), [#6343](https://github.com/s8lap/bezel-lang/issues/6343), [#6376](https://github.com/s8lap/bezel-lang/issues/6376) and [#6382](https://github.com/s8lap/bezel-lang/issues/6382), two of them double frees. #11035 is open, and so is the first half of [#7595](https://github.com/s8lap/bezel-lang/issues/7595).

No record says what the exception is for. It was noticed in the test suite when v0.258 unified the iterable calls, and written down so that the text would match the compiler.

## 2. The rule ▲

In §29.1, *The self-returning enumerator (recorded seam)* becomes:

> ▲ **An enumerator is a separate object.** `GetEnumerator()` returns a fresh or owned enumerator, so its body may not `return this;` ([§36.6](#sec-factory-methods-and-sourceless-returns), clause 6). The loop disposes the enumerator that it gets, and the collection must outlive the loop. A class that keeps its position in its own fields moves them to a cursor class and returns `new Cursor(this)`, or gives the elements with `yield return` ([§29.3](#sec-iterator-methods)). A source that can be read once offers a method with `yield return`, such as `Lines(): IEnumerable<string>`.

The exception goes from the other places:

- §29.2: the clause from "where the source is" to "the object's own owner". Both bindings are disposed, and they always name two objects.
- §36.5: "One named admission: …".
- §36.6, clause 6: the parenthesis on the self-returning enumerator. The remedy that the clause names gains "for `this`, a separate cursor".
- Appendix C.1 and K6.3: the closing clause of each.
- Appendix F.2: the row of A15 becomes a tombstone. Ten axioms and five tombstones remain. The register keeps its title, since retired numbers stay in it.
- Rationale §5.26: the entry becomes a tombstone that gives the reasons of §1 in two sentences.

### What follows from it

- A class may still implement both interfaces. It returns another object from `GetEnumerator()`.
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
| a reader with `Lines(): IEnumerable<string>` | accepted | the same (MEASURED) |
| `GetAsyncEnumerator()` with `return this;` | rejected | rejected |
| `method Add(x: int): Builder` with `return this;` | accepted | the same |

## 4. Cost

- A class that is its own enumerator needs a rewrite. The usual one moves the position fields and `MoveNext`/`Current` to a second class, about six lines more. With `yield return` the class gets shorter.
- Each loop allocates a cursor. The self-returning form saved that allocation. An iterator method costs one too, and §29.11's operators more than one, so the saving matters only in a loop over a very short sequence that runs very often. There the class can offer an indexer or a `Count`, which a counted loop reads without any enumerator.
- Two rule cases change their verdict or go: `s29_1_0005` becomes a rejection. The ten cases `s28_9_4702`–`4711` use such a class to test getters, and get a cursor class. Their expected output does not change.
- MEASURED: 26 compiler test files hold such a class. Some test the form itself and turn into rejections or go; the others use it as a convenient sequence and get a cursor. The list is taken again when the check is implemented.

Implementation: the check exists. `Ownership.cpp` rejects a returned borrow at these types and lets `this` through by name, and with the return type spelled `owned` it already rejects it. The run-time comparison of the enumerator with its source then has nothing left to find in a program that passes the check. Whether it can go is a compiler decision, since an imported module may have been built before the rule.

Two compiler gaps matter for the diagnostic, which should name a remedy that works. A loop over a class whose own `GetEnumerator()` has a `yield return` body is not implemented, so the diagnostic should offer the cursor class first. And the compiler accepts a loop over a class that lists only `IEnumerator<T>`, or neither interface, which §29 rejects. Without that check, dropping `IEnumerable<T>` from the class would keep the old form working by accident.

## 5. Alternatives

1. Keep the exception. The text stays as it is and the double-job class stays legal. This has a cost at every rule that asks who disposes an enumerator, for a form that nothing in the repository needs.
2. Keep it, with a warning. The reader of a loop still cannot see that the collection ends with it, and every rule keeps its exception.
3. Let the loop skip the disposal of a self-returned enumerator, so that the named object survives. The loop cannot know: through `IEnumerable<T>` the body is invisible. A run-time comparison would decide it, and then the same loop would dispose in one program and not in another. A second loop would still find nothing.
4. Give the protocol a second member for a receiver that is its own enumerator (`DECLINED.md`, #3255). It makes one member mean two things at a direct call and at a call through the interface. That row was open for want of evidence that the form is needed. This proposal answers it: the row becomes `retired`, with the reasons of §1.
5. Forbid a class to implement both interfaces. It rejects more than is wrong, and needs a rule of its own. The two interfaces do no harm on one class when `GetEnumerator()` returns another object.

## 6. Evidence

The probes and the counting script are in [`docs/research/self-returning-enumerator/`](../research/self-returning-enumerator/README.md).

- MEASURED: an enumerator member returns `this` in 26 compiler tests and 11 rule cases, and in no document, library type or compiler source. There are no external users to ask.
- MEASURED: the prerelease rejects the form when the member is declared `owned IEnumerator<T>`, as the interface spells it. Only the shorter spelling compiles.
- MEASURED: both remedies of §2 run, and dispose every object once and in order.

## 7. Decisions asked for

1. Accept the rule of §2 and retire A15. Recommended.
2. Reject the form at once, with no period in which it only warns. Recommended: there are no external users, and the compiler's tests move with the check.

## 8. Critique record

Pending.
