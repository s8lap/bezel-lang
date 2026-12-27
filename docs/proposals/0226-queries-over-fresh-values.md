# Proposal 0226 — A query takes over the fresh value it is called on

| | |
|---|---|
| **Status** | graduated-v0.380 — 2026-12-27, with the decisions in §7 (spec §39.4 *Queries over a fresh value*, §15.4, §41.1); compiler half outstanding |
| **Tracking issue** | [#11616](https://github.com/s8lap/bezel-lang/issues/11616) |
| **Target documents** | spec §39.4 (its second paragraph, *Temporaries as sources*, *Chained queries*), §15.4, §36.6 (*Calls mint*, clause 4), §37.6, §41.1, Appendix C.1 and F (K3.3, K6). stdlib §5 (the `First` row). rationale §5.24. code-generation reference (item 5 of the ownership rules). Guide 01 §6, Guide 05 §4 and §6. `DECLINED.md` (two rows). The rule cases that §4 lists. No grammar change and no library member. |
| **Written against** | spec v0.379 |
| **Change class** | Design change (spec-change process §2): it admits programs that the text rejects. |

Unprefixed § are language-spec sections at v0.379. ▲ marks proposed normative text. MEASURED marks a compiler probe or a count (§6). READ marks a verdict taken from the text.

## 0. Summary

This loop is rejected, because the array that `Split` returns is disposed before the first iteration:

```bezel
for var w in line.Split(' ').Where(lambda(s) => s.Length > 0) do
  Console.WriteLine(w);
end;
```

v0.379 already lets a query take over another query that it is called on, which keeps `xs.Where(p).Select(f)` legal. This proposal extends that to any fresh value: the query holds the array and disposes it with itself. The loop above then works, and so do a declaration and, for strings and values, a `return`. No temporary lives longer than it does today. The array simply gets a new owner.

## 1. The problem

A query runs when it is enumerated, so it must not outlive what it reads. §39.4 therefore rejects a query over a fresh collection wherever the query is kept:

| Program | v0.379 |
|---|---|
| `for var w in line.Split(' ').Where(p) do` | rejected |
| `using var q := Make().Where(p);` | rejected |
| `static method Words(path: string): IEnumerable<string> => File.ReadAllLines(path).Where(p);` | rejected |
| `method GetEnumerator(): owned IEnumerator<int> => new Array<int>(0).GetEnumerator();` | rejected |
| `Make().Where(p).Count()` | accepted: the query is used up in the expression |

The repair for the first two is to name the array on a line of its own. The third cannot do that, since a local array ends with the method. It can end in `.ToArray()`, which builds a second array and runs the whole query at once, or become an iterator method.

The error is hard to explain. `for var w in line.Split(' ') do` is accepted, and `.Where(…)` after it is not.

## 2. The rule ▲

In §39.4, *Chained queries* becomes:

> ▲ **Queries over a fresh value.** A deferred query operator ([§29.11](#sec-multiple-enumeration)), and a call of the member that gives an enumerator ([§29.1](#sec-iterator-protocol): `GetEnumerator()` and its owning and asynchronous forms), take over an unbound owned temporary that is their receiver ([K3.3](#sec-kernel-k3)). It may be a collection, an object of a user's class, another query, or an iterable that a call returns. It passes over when the call returns normally. The result holds it, disposes it after its own cleanup, and carries the sources that it carries. In `for var w in line.Split(' ').Where(p) do` the query holds the array, and both are disposed when the loop ends. In `var q := xs.Where(p).Select(f);` the query `q` holds the first query and has the source `xs`.
>
> A collection that is held, directly or through a query that was taken over, stays alive until the result itself is disposed. For a collection that owns its elements the result is then a source of each element, so `var x := q.First();` stays valid for as long as `q` does. The elements of a collection that borrows them keep the sources that they had. A copy ([§41.1](#sec-collection-element-ownership)) into a collection that is taken over lands where the result lands, so `return local.ToArray().Where(p);` is rejected as `return local.ToArray();` is. For a query that holds an iterator's result, or an object that is its own enumerator, [§29.11](#sec-multiple-enumeration) and axiom A15 say how long an element lives.
>
> A result whose elements are class or interface references, or values that carry one ([§9.7](#sec-records-and-disposal)), may not leave the body while it holds, directly or through a query, an owning collection or an object of a user's class. A `return`, a `yield return`, a store into a field, a collection or a captured variable, and a move into an `owned` parameter are rejected, because the receiving side cannot see that the elements end with the query. The declared type decides: an iterable that a call returns does not count as a collection here.
>
> A temporary is not taken over where it carries a borrow of another temporary ([§40.2](#sec-borrow-bearing-classes)), as in `new Bag(new Db()).Where(p)`. Nor is it in any other position: an argument (`xs.Concat(ys.Where(p))`), the receiver of `Drain()` or of any other method of a user, and an object that is only reached through a field (`new Cell().Items.Where(p)`). There the query may not leave the expression.

The sentence in *Temporaries as sources* that rejects `Make().Where(p)` goes. The one on `new Cell().Items` stays. K3.3, K6.5 and the first paragraph of §37.6 name "an unbound owned temporary that a query or an enumerator takes over" where they now name an iterable frame. §41.1 and §15.4, which read the elements of a query at the sources that it carries, add the query itself where it holds a collection that owns its elements, and read the landing place of a copy as above.

### What follows from it

- No axiom changes, and K8 is untouched. Every temporary still ends with its full expression, or is transferred before that.
- A query that holds no owning collection is unchanged. `var top := xs.Where(p).OrderBy(k).ToArray();` over a named `xs` stays legal, because the elements have the source `xs`.
- `var a := LoadAll().Where(p).ToArray();` over class elements stays rejected (§41.1), and so does `ws.AddRange(LoadAll().Where(p))`. The query is a source of the elements, and it is a temporary there.
- A borrow of an element cannot outlive the query. In a loop, `best := x;` with `best` declared outside is rejected.
- The limit on leaving the body does not reach strings and plain values, so `return Make().Select(lambda(x) => x.Name);` is accepted. Nor does it reach an `Array<T>`, which borrows its class elements from elsewhere. §41.1 checks those where the array is filled.
- The limit rejects no program that is accepted today. K6.5 already rejects every query over a fresh value that leaves its expression.
- An object that is held is disposed synchronously, as every implicit disposal is (§37.9). One that needs `await using` should be named.

## 3. Traced examples

READ, with `Make(): owned OwningArray<Item>` and a class `Item` that has a destructor.

| Program | v0.379 | Then |
|---|---|---|
| `for var x in Make().Where(p) do … break; end;` | rejected | accepted; the query and the array are disposed at the `break` |
| `using var q := Make().Where(p); var x := q.First(); Use(x);` | rejected | accepted; `x` is valid until `q` ends |
| `IEnumerable<string> => File.ReadAllLines(path).Where(p)` | rejected | accepted; the caller's query holds the array |
| `using var e := Make().GetEnumerator();` | rejected | accepted; `e` holds the array |
| `static method Kept(): IEnumerable<Item> => Make().Where(p);` | rejected | rejected: the query holds an array that owns its elements |
| `new Array<Animal>(0).GetEnumerator()` in a `return` | rejected | accepted; the array owns no element |
| `xs.Where(p).OrderBy(k).ToArray()` over a named `xs` | accepted | the same |
| `for var x in new Bag(new Db()).Where(p) do`, `Bag` storing the `Db` as a borrow | rejected | rejected |
| `return local.ToArray().Where(p);` over a scope-bound `local` of class elements | rejected | rejected: the copy would leave with the query |
| `ws.AddRange(xs.Sorted(c).Where(p))` over a named `xs` | accepted | the same: the elements have the source `xs` |
| `return Make().Select(lambda(x) => x.Name);` | rejected | accepted; the elements are strings |
| `Make().Where(p).Count()` | accepted | the same; the array is disposed at the end of the statement |
| `Make().Where(p).Select(f)` in a loop | rejected | accepted; one query is bound and holds the other two values |
| `for var x in Make().Drain() do` | rejected | rejected |
| `for var x in new Cell().Items do` | rejected | rejected |
| `for var x in new Src().Rows() do`, `Rows` a user's iterator method | rejected | rejected |

## 4. Cost

- One paragraph of §39.4 becomes four, and about ten passages change a few words. The concept is already in the text.
- The limit on leaving the body is a second thing to know. Without it, `Kept().ToArray()` in another method would compile and leave an array of disposed items. An iterator method over a local owning collection has that problem today (§29.11), and this rule does not add to it.
- Three kinds of loop over a temporary stay rejected (the last three rows above). A reader has to know that a query operator takes its receiver over and that a user's method does not. The signature cannot say so: `Where` is known to the compiler, and a user's method declares a plain receiver.
- One order can change in an accepted program, where the operator has a fresh argument. In `Make().Where(new Limit(3).Check).Count()` the array was made before the `Limit`, so it is disposed after it today. A query that holds the array disposes it before the `Limit`. This shows only where both destructors have an effect.
- The rule cases that change from rejected to accepted are `s39_4_7950`, `s39_4_7952` and `s39_4_7958`. `s39_4_7951` quotes a sentence that goes. The list is taken again at graduation.

Implementation: most of it exists. The library's query over a fresh collection already receives the collection and frees it ([#6380](https://github.com/s8lap/bezel-lang/issues/6380)), and an enumerator over a fresh object of a user's class already owns that object ([#2440](https://github.com/s8lap/bezel-lang/issues/2440)). What is missing is the disposal of an owning collection's elements, and the check itself, which v0.379 asks for and no compiler has yet.

## 5. Alternatives

1. Keep the rejection. It is one line for a loop, and a rewrite for a method that returns a query. The most natural way to write each is then an error.
2. Let the loop keep its temporaries. This was the first draft. In its narrow form, a temporary lives to the end of the loop if the source borrows from it. It would also admit `new Cell().Items`, `new Src().Rows()`, `Make().Drain()` and `xs.Concat(ys.Where(p))` as loop sources. But it is a third exception to "a temporary ends with its full expression", it reaches about ten more passages, among them `await` and `.Result`, and it does nothing for a declaration or a `return`. It can be added later if such loops turn out to be common.
3. Let the loop keep every temporary, as C++23 does. A shorter rule, but it changes programs that work. In `for var n in counts.Lock().Value.ToArray() do` over numbers, the lock is released before the loop now, and would be held through it. A body that takes the lock again would block forever.
4. Extend the life of any temporary that a declaration borrows from. K8.4 and rationale §5.24 decline it: the end of the temporary would follow a variable that can be moved or returned. A take-over has no such problem, because the query is the one owner wherever it goes.
5. Include `Drain()`. A drain view does not dispose its collection (stdlib §4.5), so the view would need a second form. It can follow later.
6. A lazy `Split` in the library. It would help that method and no other.

`DECLINED.md` holds "Keeping every temporary of a `for` source alive to the end of the loop" as deferred. That row is about alternative 3 and stays. It now notes that this rule covers its commonest case and that alternative 3 would change accepted programs.

A second row rejects "Admitting a temporary as the receiver of a loop's query while refusing it as an argument". Its reason is that K6 puts both in the query's source set. This rule has that result, and reopens the row, which now says so. The reason no longer holds: a receiver that is taken over leaves the source set, as v0.379 already says of a query that is a receiver. An argument stays in it. The row becomes superseded when the rule lands.

## 6. Evidence

The probes and scripts are in [`docs/research/fresh-query-sources/`](../research/fresh-query-sources/README.md).

- MEASURED: the prerelease accepts every program of §1. For an owning array it never disposes the array, whether the query is kept or used up in the expression.
- MEASURED: in the compiler's tests, 12 files call `GetEnumerator()` on a fresh value, 25 times in all. 18 of them are on a `new Array<…>`, mostly in a user class that returns `new Array<int>(0).GetEnumerator()`. Eight rule cases did the same until v0.379 made it an error and they had to be rewritten.
- MEASURED: a query over a fresh collection as a loop source is rare in the ergonomics study, one task of 63. It was there in the first version, which nobody had corrected. This evidence is thin. The case for the rule rests more on the enumerators, and on the rule being half in the text already.

## 7. Decisions

Decided on 2026-12-27, all as recommended:

1. The rule of §2 is accepted.
2. A query over an owning collection of class elements may not leave the body, as §2 says. Admitting it later breaks no program.
3. `GetEnumerator()` on a fresh collection is included. It is the most common of the forms, and v0.379 already includes it for the result of an iterator method.

## 8. Critique record

One independent critique of the first draft (alternative 2), 2026-12-27. Verdict: sound with fixes. Its three blocking findings were about the loop rule: read literally, it moved a disposal in loops that are accepted today; read narrowly, it let a loop outlive an object that the kept temporary refers to; and it contradicted K8.4. It also named the design of this proposal as a missing alternative. The proposal was then rewritten around that design.

The same critic read the new text. Verdict: sound with fixes, all applied:

| Finding | Outcome |
|---|---|
| Making the query the source of every element rejects `xs.Where(p).OrderBy(k).ToArray()`, and §41.1 would not see the query over an owning collection | §2, second paragraph; §15.4 and §41.1 become targets |
| An iterator with an `owned` parameter disposes it when the enumeration ends | §2, second paragraph |
| A caller of a method that returns such a query could keep disposed elements | the limit on leaving the body |
| A fresh object that borrows from another temporary | not taken over |
| A `rejected` row was reopened without saying so | §5 |
| `.ToArray()` is a repair for the `return` form at strings and values | §1 |

A final read found three more points:

| Finding | Outcome |
|---|---|
| A copy of a local's elements could leave inside a query | §2, second paragraph: the copy lands where the result lands |
| The suggested repair also made the query a source of elements that it only borrows | not taken: it would reject `ws.AddRange(xs.Sorted(c).Where(p))`, which §15.4 accepts |
| The limit on leaving the body missed records that carry a reference, and covered strings that a `Select` produces | §2, third paragraph |

The review of the spec text found holes that §2 has too. Spec §39.4 (v0.380) is the rule, and it differs from §2 in five points:

- An `Array<Array<int>>` may own the arrays of a literal, so the limit no longer asks whether a collection owns its elements. A borrowing collection that the expression itself makes, by a constructor call or a copy, may still leave. One that a call returns may not.
- A borrow of an element is always checked against the query, as an element of a named collection is checked against the collection.
- The sources that a held collection or object carries are read by §40.2 in this revision already.
- An iterable that a call returns is taken over also where it carries a borrow of a temporary, and the result carries that source.
- The list of positions names `out` and `ref` locations, properties, choice payloads and the slots of owning inline arrays.
