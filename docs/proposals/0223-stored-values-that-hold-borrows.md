# Proposal 0223 — Values that hold borrows, stored in fields and collections

| | |
|---|---|
| **Status** | under-review — deferred to the stage-3 gate of proposal 0212 |
| **Tracking issue** | [#8411](https://github.com/s8lap/bezel-lang/issues/8411), proposal 0212's |
| **Target documents** | listed in §6 |
| **Written against** | spec v0.371 |
| **Depends on** | stage 3 of proposal [0212](0212-borrow-bearing-classes.md), the revision that makes §28.15 an error. This proposal takes effect in that revision or a later one, never before |
| **Change class** | Design change (spec-change process §2): it accepts programs that are rejected today, and it reopens two `DECLINED.md` rows with their bars unmet (§5) |

Unprefixed § are language-spec sections at v0.371. ▲ marks proposed normative text. MEASURED marks a model run, a count or a compiler probe listed in §7. QUOTED marks another document's words. HYPOTHESIS marks reasoning that nothing here measures. A value here is short for a value type that holds borrows (§3.6): a record with a plain class-typed field, a span, a `CancellationToken`, or a choice or inline array that holds one of these.

## 0. Summary

A class may keep a borrow of an object. It may not keep a record that holds the same borrow:

```bezel
record Entry(Node: Node, Cost: int);
class Queue
  private _best: Node;                       // allowed today
  private _top: Entry;                       // error today, at every store
  private owned _heap: Array<Entry>;         // the same
```

After stage 3 of proposal 0212, a class that keeps a borrow carries the borrow's sources, and its callers are held to them. This proposal would use that bound for the record as well. A value could then be stored in a field or a collection, and the matching bans of §9.7, §15.1.2, §15.3 and §35.4 would go. Three positions would stay closed: static fields, positions declared `Object` or an interface, and the positions of a task.

The recommendation is to defer. The design holds together only on stage 3's final text, which is not written, and one case that stage 3 leaves open would become easier to reach (§2). No program in the tree needs the change. Its best use is a generic container written by a user, which today cannot hold such a record at all (§1). The decision belongs at the stage-3 gate, where the counts from 0212's report will say how much that is worth.

## 1. The problem

§9.7 keeps values out of places where a class could keep a borrow on trust. Stage 3 removes that trust, and the reason for the ban with it. MEASURED on the r48 prerelease:

| Program | Today |
|---|---|
| a class keeps `Entry` (`f1`) | rejected |
| the same class keeps `Entry`'s two parts, a `Node` and an `int` (`f2`) | accepted |
| a queue keeps an `Array<Entry>` (`c1`) | rejected |
| the same queue keeps two parallel arrays (`c2`) | accepted |
| `f2`, and then the `Node` is sent to another domain while the holder is used (`f4`) | accepted, and faults; stage 3 rejects the transfer |
| `f4` with the record in a local in place of the holder (`f5`) | rejected by the freeze (K5.1) |

So for a record or a span whose parts can be read, the ban is a rule about packing: the class can be written with the parts. That remedy is missing in two cases.

- A generic container. `class Heap<T>` with `private owned _items: Array<T>;` serves `Heap<Node>` and `Heap<int>`, and is rejected at `Heap<Entry>`. Its author cannot split `T`. The user has to write the heap again for each record, or allocate a class for each entry.
- A `CancellationToken`. Its source is private, so its parts cannot be kept. A class can own a source linked to it instead (`f8`), which is a different object.

## 2. The rule ▲

1. Fields. A value may be stored in a field, an auto-property or an inline-array slot of a class instance. The field is then a borrow field of §28.15 clause 1, and the class is borrow-bearing.
2. Move-only values. An owning choice that holds borrows (§35.4) may be an `owned` field. The definition of a carrier type grows to take in every move-only value type that holds borrows, not only one with an `owned` payload of a carrier type. Such a choice is then a carrier under clause 2, and so is its class. The rules for an `owned` parameter of a carrier type cover a parameter of such a type.
3. Collections. These are carrier types too, where the type argument named is a value type that holds borrows, and a store into one adds the sources of the value placed:
   - a borrowing collection, by its element, key or value type, `Counter<K>` included;
   - `OwningBuffer<T>`, by `T`. MEASURED: a class that fills one from its constructor lets the borrow escape (`b1`), and stdlib §1's list would not catch it;
   - `OwningDictionary<K, V>`, by `K`, since it borrows its keys.
4. Parameters. `scoped` is admitted at a parameter of such a type, with §28.15's meaning. A constructor may store a plain parameter's value into its own object; any other member that keeps one declares `scoped`. A type parameter is read at each instantiation, so `Push(scoped item: T)` serves `Heap<Node>`, `Heap<Entry>` and `Heap<int>`.
5. Awaited results. A frame leaves a `CancellationToken` out of its sources (§28.3.8, §30.8). The instance that an `await` yields may have kept the token, so §28.15 clause 4 counts the token's source as well. Without that, the instance carries nothing and outlives the source (`k1`).
6. Temporaries. A record may borrow a temporary to the end of the full expression: `Sum(new Bag([10, 20, 30]))` is admitted, `var b := new Bag([10, 20, 30]);` is not. K8.4 loses the item of its list that calls the construction itself an escape.
7. The null-source form stays for static fields. In a field or a collection it needs no case of its own, as it adds no source.
8. Unchanged: `Object` and interface positions; the parameters, results, elements and suspended locals of `async` methods and iterators; `Task<T>`; the payload of `AsyncEventSource<T>`; returns.

Dependency. Before stage 3, §28.15 only reports, and admitting these stores would turn a compile-time error into a run-time one. That is what proposal 0159 was declined for. If stage 3 never lands, this proposal lapses. If it lands with a per-field opt-out, the opt-out has to exclude fields of these types and of their carriers, or this proposal lapses as well. No part goes ahead alone: until stage 3 a constructor may keep a record's part on trust, so the temporary bullet is still needed, and §9.7's capture bullet, although §28.3.8 repeats it, is what stdlib §4.19 cites.

What 0212's stage 3 has to settle first:

1. An object that keeps a borrow of what its own `owned` field holds, when a member takes that object out and the caller sends it to another domain. Today the borrow is on a recorded trust clause and is reported where it is stored. Stage 3 admits the store, since an owner's child may borrow from its owner, and retires the clause, so the race is then neither rejected nor reported (`s6`). Where the field is only replaced, the later read is a checked-mode fault (K5.6; `s2`, `s5`), and stage 3 should say whether that is enough. It is a matter of classes, with no value in it. This proposal adds a second way in: `_view := _buf.AsSpan();` over an owned `_buf`.
2. Whether `OwningDictionary<K, V>` is a carrier at a class-typed `K`. 0212 §8.6 reads its key slot as a store of a borrow, but stdlib §1's list does not name the type. The list should also say that `Counter<K>` is a borrowing collection.
3. The opt-out, 0212's question Q2.
4. Its own text about values: §8.6 (§9.7's collection bullet bounds them), §8.7 (`scoped` has no effect at such a type argument), §8.8 (the instance-field bullet) and §8.10 (the span row stands).
5. A line in the stage-1 report for each value kept in parts and each generic type refused at such a value. Those counts decide this proposal.

## 3. What each ban is for, and traced examples

| Place | Verdict | Reason |
|---|---|---|
| §9.7, instance fields; §15.1.2, §15.3 and §35.4, the same for inline arrays and owning choices | replace by §28.15 | Same sources, same bound as a class-typed borrow |
| §9.7, collections | replace by §28.15 and stdlib §1 | Such a collection becomes a carrier |
| §9.7, construction over a temporary | replace by K8.4 | The temporary's scope bounds it; the compiler already behaves so (`t1` to `t3`) |
| §9.7, captures | delete, with the rest | §28.3.8 says the same |
| §9.7, member stores; §28.3.8, property stores | keep, reworded | Where a class or collection holds the record, the store is a later store of §28.15 |
| §9.7, static fields and returns | keep | A static outlives every source; the return bullet is the bound on results |
| §9.7, `Object` and interface positions; §8.6 and §12.7, which serve them | keep | Nothing else gives this guarantee; see below |
| §29.4, §30.1, §30.5 and stdlib §6.5, tasks and iterators | keep | The same |

Tasks. A pending task holds its arguments against transfers, and only in the body that started it (§28.3.9). Disposal, overwriting and scope end are not frozen, nor is anything when a callee started the task and abandoned it. For an object those cases are the recorded trust of K4.3. For a value they are compile errors today. After stage 3 a field has a static bound and a task still has none, so these bans stay.

`Object` and interfaces. The idea was that once a plain parameter may not be stored, a boxed value passed to one is harmless. It is not, because plain means "not stored in an object", not "not kept by a task":

```bezel
static method Fire(o: Object) => Task.FireAndForget(Log(o));   // stores nothing, and keeps `o` in a task
```

MEASURED: with an object in place of the value this compiles without a report line (`o1`), and the caller may send the object to another domain while `Log` reads it. The model finds the race when the ban is lifted. At a parameter of the value's own type, the value itself can reach no `async` method.

What comes back out. A value read from a field or an element carries the holder's binding and the holder's sources (§28.15 clause 3; the compiler already reads elements so, `r1`). At a bare `T` nothing is erased, and a value narrowed back out carries what the operand carried. From an `Object` nothing comes out, as nothing goes in.

Domains. A transfer has no check at run time. No value that holds a borrow, no class that keeps one and no collection of them is sendable (§30.14). That leaves the source, sent while a holder still uses it:

- A local that holds the instance freezes every source it carries, and the freeze follows field paths. This is where the bound does its work.
- An object taken out by a member and then sent, `d.Take()`, while a local borrows it: recorded trust, which §28.3.12 clause 5 reports at the transfer (`x1`, `x2`; the prerelease predates that line). A holder built from the borrow adds no new kind.
- A holder given to a task that a callee abandons: recorded trust in K4.3, for a class that keeps any borrow.
- An object that keeps a borrow of its own field's content: point 1 of §2's list.

### Traced examples

| Program, after stage 3 | Without this proposal | With it |
|---|---|---|
| `class Queue` with a constructor `(top: Entry)` storing `_top := top` | rejected | accepted; the queue carries `top`'s sources |
| `method Push(scoped e: Entry) => _heap.Add(e);` | rejected | accepted |
| `method Push(e: Entry) => _heap.Add(e);` | rejected | rejected: declare `scoped` |
| `var q := new Queue(new Entry(n, 1)); Send(move n); q.Top();` | — | rejected (K5.1): `q` borrows from `n` |
| the same with `n.Dispose();` in place of the transfer | — | rejected (§28.2): the source is certainly disposed |
| the same with `if c then n.Dispose(); end;` | — | accepted; a checked-mode fault if `c` holds (K4.2), as for a local record |
| `q` declared outside the block that declares `n`, then `q.Push(scoped new Entry(n, 1));` | — | rejected (K2.3) |
| `_heap[i] := _heap[p];` in `Queue`; `q.Push(scoped q.Top());` | rejected | accepted |
| `_view := _buf.AsSpan();` over an owned `_buf` | rejected | as stage 3 decides for a class; with no rule for it, accepted, and a fault once `_buf` is replaced (K5.6) |
| `new Pair(new Item()).It.N` | rejected | accepted, as `Wrap(new Item()).It.N` is |
| `new Child(new Pair(new Item(), 1))` bound to a local, where `Child` keeps the `Item` | rejected | rejected (K8.4) |
| `Console.WriteLine(entry)`, with an `Object` parameter; `async method Save(e: Entry): Task` | rejected | rejected |

## 4. Measurement

Model. The executable model of proposal 0212 was given a record value, a class with an owned field that stores one, and a callee that leaves a task running. The self-borrow case is left open, as stage 3 leaves it for classes.

MEASURED: eight sweeps checked 3,722,083 programs, partly the same ones, and accepted 1,597,681. Of those, 1,618 can race and 35,306 can fault.

- Races. In 1,563 programs a task that a callee abandoned reads an object, or a holder, that was then sent away: K4.3's recorded trust, and mostly with the object itself as the argument. The other 55 take an object out of a holder and send it while something still borrows it. With the self-borrow case barred, 2 of these remain, both on a local value, as in `x1`.
- Faults come from a slot that was replaced (K5.6), a disposal that is not certain to end every source (K4.2), an object taken out of a field whose new holder ended, and abandoned tasks. Local borrows have all of these today, and checked mode detects them.
- Comparison with a local. 191,028 accepted programs could be run again with the stored value kept in a local. All but 61 ran the same: 60 differ because a destructor reads the stored value, and in one a certain disposal is no longer certain once the value has been read back out of its holder. The other 564,913 accepted programs that store a value do something a local has no form of, such as replacing the holder's own field. They were not compared, so this says nothing about them.
- Each part of the rule is needed: with any one switched off, a sweep or the self-test accepts a program that fails in a new way.

The model does not cover generics, real calls and bodies (each member is one statement), interfaces, inline arrays, choices, collections, tokens, awaited tasks, several fields, wrapper children or a span's own way of reading. Two of the holes that the critique found, in §2 items 3 and 5, were in that part.

Words. An estimate, made for the first draft and before §6's list was complete: 1,602 words out of the spec and the standard library and 493 in, about 1,100 fewer. The passages found since will change both numbers.

Verdicts. A script over 67,976 programs in `tests/`, the examples and the documents, with its hits read by hand:

| | Rejected today, accepted then | Accepted today, rejected then |
|---|---|---|
| Rule corpus | 7: `s9_7_0007`, `s9_7_0009`, `s9_7_0037`, `s9_7_0038`, `l4_14_0005`, `s35_4_0003`, `s28_11_0018` | none |
| lit | 6 files | none |
| C++ tests | 13 rows in 6 files | none |
| Standard library, documents, examples | none | none |

- These stay rejected with another message: `s9_7_0006`, `s9_7_0015`, `s9_7_0023`, `s9_7_0024`, `s9_7_0371`, `s3_6_0012`, `s28_11_0015`, `s28_11_0017`, `s28_11_0023`, `s35_3_0008`, `l4_14_0003` and `l4_15_0003`.
- `s9_7_0039` expects a program to run that §15.1.2 rejects today.
- The script reads syntax and knows the library types by name, so it can miss some.

Migration has two costs, although the tree shows neither.

- A class whose value field only ever holds the null-source form becomes borrow-bearing, because the property is read from the declaration. Its constructor's plain arguments then bound it, kept or not: `return new Holder(log);` over a local `log` compiles today (`n1`) and would be rejected. The repair is to remove the field or pass the argument to a member instead.
- A local collection of values becomes a carrier, so a source may no longer be transferred while the collection is in use. That closes a gap.

## 5. The declined rows, and alternatives

| Row | Its bar | Here |
|---|---|---|
| Retiring the per-kind bans, 0159 option (a), and (a') with a warning | a measured program that needs such a value in a field, an `async` signature or a task result and that the source-field remedy does not express | Unmet. (a) is reopened for fields and collections; (a') is not taken up |
| Retiring the field ban for spans, 0153 option E | a measured program that needs a span field and that the source-field remedy does not express | Unmet. Reopened for the field alone |
| Trust for a boxed value stored through an `Object` parameter; a rule against storing any plain `Object` parameter; a list of non-storing `Object` positions | a flag-checked box; none stated; a signature that says a parameter is not kept, usable by any member | Stand. `Fire` shows that "not stored" is not enough |
| Flow-tracked `Object` locals; declared view interfaces; dispatched generics; captures after a suspension; inline arrays in `async` signatures; `AsyncEventSource<T>` payloads | various | Stand; not touched |

0159's reason. QUOTED, `DECLINED.md`: "it turns a compile-time rejection into a checked-mode fault and, in an unchecked build, undefined behaviour at every field, `async`, task-result and `Object` position". Three of the four positions stay barred here. At a field, stage 3 makes scope, certain disposal and transfer of a source compile errors. Two things are left to checked mode, as for a local record: a slot that is replaced (K5.6) and a disposal that is not certain to end every source (K4.2). To that extent 0159's reason still applies, on top of the self-borrow case.

The bar. A generic container would meet it, if a real program had one at such a value. The tree has only the test cases `s9_7_0023`, `s9_7_0024` and `s3_6_0012`. That is what the count at the gate should look for.

Alternatives:

1. One rule for every position. Unsound for tasks and for `Object` (§3). A modifier that says "not kept, by a task either" would help, and is one more rule.
2. Bar a value from the object that owns what it borrows. The first draft did. A caller cannot decide it: `d.SetView(scoped d.Span())` borrows from what `d` owns and `q.Push(scoped q.Top())` does not, and the two have the same signatures. It also missed owned children. The case belongs to stage 3, for classes and values together.
3. Fields without tokens. This saves §2 item 5, and leaves an exception to learn.
4. Decline. This loses the generic container and about 1,000 words of tidying.

## 6. Kernel, targets and implementation

Kernel: a derivation from K2.3, K2.4, K5.5 and K8.4, by way of the K2 clause that stage 3 adds for instances. K8.4 loses one item of its list. No axiom changes. Body locality (proposal 0105 §1): local.

Targets. Most of this text will change before the gate, so it is listed and not drafted:

- spec §3.6 (one row); §8.6; §9.7 (*Member stores*, the temporary, instance-field, `Object`, static, return, capture and collection bullets, the generic paragraph, the example); §15.1.2; the opening of §15.3 and its field paragraph; §22.3; §28.3.1 (K8.4); §28.3.8 (*Property stores*, whose last clause has to be rewritten); §28.11 (the operations table, *Storing a borrow* with clause 3, the residual, *Value-copy members*); §28.14; §28.15 (clauses 1 to 3, the carrier definition, the source set, *The callee side*); §30.1; §30.5; §35.3; §35.4;
- the other uses of §9.7's rule on temporaries: §9.8, §15.4, §22.3, §28.3.11, §28.14, §35.3;
- Appendix C.3: the bullets on choices that hold borrows, on a record's one source set and on a value at an interface-typed `scoped` parameter;
- stdlib §1 (*Borrow-bearing statements*), §4.14, §4.15, §4.16, §4.19 (its argument that no span outlives `FrozenArray<T>.From` rests on §9.7's bans) and §6.5;
- proposal 0212's stage-3 text, §8.6, §8.7, §8.8 and §8.10;
- rationale §4.2.6, §5.15.7 and §5.32; the code-generation reference; Guide 05; `DECLINED.md`.

Implementation. HYPOTHESIS: small once stage 3 exists, since the compiler already computes the sources of a value. These gaps come first, all MEASURED:

1. A local span over a buffer that a method then replaces reads freed memory without a fault (`s4`), against §28.2. Stored spans would make that more common.
2. `Keep<Entry>` compiles although §9.7 rejects it (`g2`), and so do a class that keeps a `CancellationToken` (`f7`) and a record over a temporary placed in a local collection and read later (`t6`).

## 7. Evidence

`docs/research/borrow-holding-values/`, with a README that says how to rerun it: `model/`, `probes/` (36 programs and what the r48 prerelease does with them) and `counts/`.

## 8. Decisions

Decided on 2026-12-23:

1. Deferred to the stage-3 gate of proposal 0212, to be decided there on its final text and its report's counts.
2. The five points of §2 are handed to stage 3 now ([#8411](https://github.com/s8lap/bezel-lang/issues/8411)). The first two are its own, whatever becomes of this proposal.

One question is left for the gate: whether to keep the `Object`, interface and task bans. The recommendation is to keep them.

## 9. Critique record

One independent critique, 2026-12-23. Verdict: unsound as written, sound with fixes; defer to the stage-3 gate. Each finding was checked against the text, and none was rejected; one was narrowed.

| Finding | Outcome |
|---|---|
| `OwningBuffer<T>` at such a value is no carrier, so its sources are lost; `Counter<K>` and `OwningDictionary<K, V>` keys are open | §2 item 3 |
| An owning choice in an `owned` field is neither a borrow field nor a carrier | §2 item 2 |
| An awaited result that keeps a token carries nothing | §2 item 5 |
| `x1` and `x2` are recorded trust; `s6` is the unrecorded case, and it is 0212's | §3 corrected. Narrowed: `s6` is reported today, where the child stores the borrow; it is unrecorded once stage 3 retires the clause |
| The bar on values that borrow what the same object owns cannot be decided at a call | Dropped; §5 alternative 2 |
| K4.2 was left out; most accepted programs had no local twin; "the remedy always works" is false | §4, §5 and §1 corrected; the generic container added |
| "A stored value is its parts" fails for a token | §1 |
| Missing targets | Listed in §6, not drafted |
| A null-source field makes its class borrow-bearing | §4 |
| Corpus cases, a compiler gap and the README's timing | §4, §6, README |
| Deleting the capture bullet is not free | Folded in; nothing goes ahead alone |
