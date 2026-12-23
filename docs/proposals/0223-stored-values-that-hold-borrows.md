# Proposal 0223 — Values that hold borrows, stored in fields and collections

| | |
|---|---|
| **Status** | under-review — draft |
| **Tracking issue** | none yet |
| **Target documents** | spec §3.6 (one row), §8.6, §9.7 (six bullets, the generic paragraph, the example), §15.1.2, §15.3, §28.3.1 (K8.4), §28.3.8 (*Property stores*), §28.11, §28.14, §28.15, §30.1 and §30.5 (one phrase each), §35.4, Appendix C (one line). stdlib §1 (*Borrow-bearing statements*), §4.14 to §4.16 and §6.5 (one phrase each). rationale §4.2.6, §5.15.7 and §5.32. code-generation reference (three entries). Guide 05 (one paragraph). `DECLINED.md` (§5). No grammar change and no new library member. |
| **Written against** | spec v0.370, with the texts of proposals [0221](0221-pending-tasks-in-the-consume-site-freeze.md) §2 and [0222](0222-static-results-borrow-from-their-arguments.md) §2 |
| **Depends on** | stage 3 of proposal [0212](0212-borrow-bearing-classes.md), the revision that makes §28.15 an error. This proposal takes effect in that revision or a later one, never before (§2 item 8) |
| **Change class** | Design change (spec-change process §2): it accepts programs that are rejected today, and it reopens two `DECLINED.md` rows with their bars unmet (§5). |

Unprefixed § are language-spec sections at v0.370. ▲ marks proposed normative text. MEASURED marks a model run, a count or a compiler probe listed in §7. QUOTED marks another document's words. HYPOTHESIS marks reasoning that nothing here measures. A value here is short for a value type that holds borrows (§3.6): a record with a plain class-typed field, a span, a `CancellationToken`, or a choice or inline array that holds one of these.

## 0. Summary

A class may keep a borrow of an object. It may not keep a record that holds the same borrow:

```bezel
record Entry(Node: Node, Cost: int);
class Queue
  private _best: Node;                       // allowed today
  private _top: Entry;                       // error today, at every store
  private owned _heap: Array<Entry>;         // the same
```

After stage 3 of proposal 0212, a class that keeps a borrow carries the borrow's sources, and the caller is held to them. That bound does not depend on how the borrow is packed. This proposal uses it for the record as well:

- A value may be stored in a field or a collection. The object that keeps it carries its sources under §28.15, as it would for the borrow alone.
- §9.7's instance-field, collection and capture bullets go, and the temporary bullet becomes the ordinary rule for temporaries. So do the matching bans of §15.1.2, §15.3 and §35.4.
- Four positions stay closed: static fields, positions declared `Object` or an interface, the positions of a task, and a field or collection of the very object that owns what the value borrows.

The recommendation is to accept this, which is less than the idea it started from. The wider form, one rule for every position, is unsound for tasks and for `Object` (§3). The gain is one thing fewer to learn and about 1,000 words fewer, counting the spec and the standard library together. It is not a new ability: no program in the tree needs it, and each can be written today by keeping the parts of the record in fields of their own. If that is thought too little for a design change, declining costs nothing.

## 1. The problem

§9.7 lists where a value may not go. It was written when a class could keep a borrow on trust: the ban kept values out of that trust. Stage 3 removes the trust, and the reason with it.

The ban does not follow the danger. MEASURED on the r48 prerelease:

| Program | Today |
|---|---|
| a class keeps `Entry` (`f1`) | rejected |
| the same class keeps `Entry`'s two parts, a `Node` and an `int` (`f2`) | accepted |
| a queue keeps an `Array<Entry>` (`c1`) | rejected |
| the same queue keeps two parallel arrays (`c2`) | accepted |
| `f2`, and then the `Node` is sent to another domain while the holder is used (`f4`) | accepted, and faults; 0212's stage 3 rejects the transfer |
| `f4` with the record in a local in place of the holder (`f5`) | rejected by the freeze (K5.1) |

A stored value is its parts. Whatever goes wrong with a record in a field goes wrong with its parts in fields, from the same sources. So the ban protects nothing that writing the class out does not lose, and after stage 3 both forms are bounded by the same rule.

## 2. The rule ▲

1. Fields. A value may be stored in a field, an auto-property or an inline-array slot of a class instance. The field is then a borrow field of §28.15 clause 1, and the class is borrow-bearing. An owning choice whose other payloads hold borrows (§35.4) may be a class field on the same terms.
2. Collections. A collection of the borrowing family whose element, key or value type is a value type that holds borrows is a carrier type. A store into it is a later store: it adds the sources of the value placed.
3. Parameters. `scoped` is admitted at a parameter of such a type, with §28.15's meaning. A plain parameter's value may be stored by a constructor into its own object, or into an instance that is purely local to the body. Any other member that keeps it declares `scoped`. A type parameter is read at each instantiation, so `Keep<T>` with `method Put(scoped a: T)` serves `Keep<Item>`, `Keep<Entry>` and `Keep<int>`.
4. What an object owns itself. A value that holds a borrow of what an `owned` field or slot of an object holds is not stored in a field or collection of that object. `_view := _buf.AsSpan();` over an owned `_buf` is an error, and so is `d.SetView(scoped d.Span())` at a caller. A value over `this` is allowed, because an object outlives its own fields. An element read back and stored again in the same object is allowed too, which is what a heap or a sort does.
5. Temporaries. A record may borrow a temporary for as long as the temporary lives, to the end of the full expression: `Sum(new Bag([10, 20, 30]))` is admitted, `var b := new Bag([10, 20, 30]);` is not. K8.4 loses the item of its list that calls the construction itself an escape.
6. Static fields keep the null-source form. In instance fields and collections that form is no longer a separate case: a value whose borrows are all `null` has no sources and adds none.
7. Unchanged: positions declared `Object` or an interface; the parameters, results, elements and suspended locals of `async` methods and iterators; `Task<T>`; and the payload of `AsyncEventSource<T>`, with `CancellationToken` excepted as today. A function value still may not be kept where §28.3.8 bars it. A record still may not be returned past its sources.
8. Dependency. Items 1 to 6 take effect in the revision that lands 0212's stage 3, or later.
   - If stage 3 never lands, this proposal lapses. Under §28.15 as v0.370 has it, a store is only reported, so admitting values would turn a compile-time error into a run-time one. That is the change proposal 0159 was declined for.
   - If stage 3 lands with a per-field opt-out, the opt-out may not be written on a field whose type is a value type that holds borrows or a carrier of one. Without that limit, this proposal lapses as well.
   - One part does not depend on it. The capture bullet of §9.7 repeats §28.3.8's rule on what a closure carries, and can be deleted at any time.

The main text changes, of the 32 listed in `counts/edits.py`:

> ▲ §9.7, for the instance-field and collection bullets: Stored in an instance field of a class or in a collection, the value gives its sources to the instance or collection that holds it, which §28.15 then bounds as it bounds one that holds a class-typed borrow. Three kinds of position stay closed to it: a static field and a position declared `Object` or an interface, below, and the positions of a task or an async event (§30.1, §30.5, stdlib §6.5; a `CancellationToken` excepted, §30.8), whose lifetime no source bounds.

> ▲ §28.15, *The callee side*, after "an owner's child may hold a borrow of its owner": A value that holds a borrow of what an `owned` field or slot of an object holds is not stored in a field or collection of that object: `_view := _buf.AsSpan();` over an owned `_buf` is a compile error, and so is `d.SetView(scoped d.Span())`. Derive the value where it is used. An element or field that is read back and stored again in the same object is not such a value.

## 3. What each ban is for, and traced examples

| Place | Verdict | Reason |
|---|---|---|
| §9.7, stores into a member of a record | keep | It bounds a store into a local value; where a class or collection holds the record, the store is a later store of §28.15 |
| §9.7, construction over a temporary | replace by K8.4 | The temporary's scope bounds it. The compiler already behaves so (`t1` to `t3`) |
| §9.7, instance fields | replace by §28.15 | Same sources, same bound as a class-typed borrow |
| §9.7, `Object` and interface positions | keep | A guarantee that nothing else gives; see below |
| §9.7, static fields | keep | A static outlives every source |
| §9.7, returns | keep, as 0222 leaves it | It is the bound on returned values |
| §9.7, captures | delete | §28.3.8 says the same |
| §9.7, collections | replace by §28.15 and stdlib §1 | A collection of such values becomes a carrier |
| §9.7, the generic paragraph | keep | Its example changes: `Keep<T>` needs `scoped` |
| §8.6 boxing, §12.7 narrowing, §21.10 | keep | They serve the `Object` ban |
| §15.1.2 inline arrays in fields; §15.3 and §35.4 owning choices in fields | replace by §28.15 | They repeat the instance-field bullet |
| §28.3.8, property stores | replace for instances, keep for statics | They repeat the same two bullets |
| §29.4 iterators; §30.1 parameters, results and suspended locals; §30.5 `Task<T>`; stdlib §6.5 | keep | A guarantee that nothing else gives; see below |

Tasks. Proposal 0221 makes a pending task hold its arguments, but only against transfers, and only in the body that started the task. A source that is disposed, overwritten or goes out of scope while the task waits is not frozen, nor is one whose task was started and abandoned inside a callee. For an object those cases are the recorded trust of K4.3. For a value the ban makes them compile errors, so lifting it would lose a static guarantee. The bans stay. The parts of a record may be passed to a task one by one, as objects, so the argument of §1 could be made here too. What differs is the bound: after stage 3 a field has a static one, and a task still has none.

`Object` and interfaces. The idea was that once a plain parameter may not be stored, passing a boxed value to one is harmless. It is not:

```bezel
static method Fire(o: Object) => Task.FireAndForget(Log(o));   // stores nothing, and keeps `o` in a task
```

MEASURED: with an object in place of the value this compiles without a word (`o1`), and the caller may then send the object to another domain while `Log` still reads it. The model finds the race at once when the ban is lifted. Barring methods that return a task would not help, as `Fire` returns none. At a parameter of the value's own type the value itself can reach no `async` method; only the objects taken out of it can. An `Object` parameter loses that.

What a value carries when it comes back out:

- From a field or an element, it carries the holder's binding and the holder's sources (§28.15, clause 3). The compiler already reads elements so (`r1`).
- At a bare type parameter `T` nothing is erased: the value keeps its type at the instantiation, and one narrowed back out carries what the operand carried. `T` is open to such values today (`g3`).
- From an `Object` nothing comes out, as nothing goes in. The one box there is, the receiver of a call, does not outlive the call.

Domains. A transfer has no check at run time, so the routes were gone through one by one. No value that holds a borrow, no class that keeps one and no collection of them is sendable (§30.14). That leaves sending the source while a holder still uses it:

- A local that holds the instance freezes every source it carries, and the freeze follows field paths, so taking an object out of a field and sending that is caught too (§28.3.9). This is the case where the bound does all the work. The model's variant without paths races.
- An object's own field, emptied by one of its methods and sent while that object still stores a value over the content. No local is there to freeze anything. Item 4 rejects the store.
- The same with the value kept elsewhere: `var b := d.Peek();`, then `d.Take()` takes the object out and the caller sends it. The caller knows only that `b` borrows from `d`. MEASURED: this is a gap today, for a plain local borrow with no value and no store in it (`x1`, `x2`). A holder built from `b` has it too, after stage 3 and here alike. It needs its own fix, in §28.3.9 or §28.15, and this proposal does not make it.
- A task abandoned in a callee that was given the holder. This is the trust recorded in K4.3 for any class that keeps a borrow. The value adds a way to reach it, not a new kind.

What item 4 does not catch. The test reads the source that the store names. An owned child gets round it, `_child := new Child(new Entry(_node, 1));`, and so may a second name for the same object. MEASURED: a child that keeps the parts does so today, and it faults when the field is replaced (`s5`) and goes unnoticed when the content is sent away (`s6`). Stage 3 accepts it, because K5.6 does not freeze slots. This proposal lets the child keep the record whole, with the same outcome. So the exact claim is this: no program becomes possible whose failure the same class, written out in parts, does not already have after stage 3. It is not that no accepted program can fail.

### Traced examples

| Program, after stage 3 | Without this proposal | With it |
|---|---|---|
| `class Queue` with a constructor `(top: Entry)` storing `_top := top` | rejected | accepted; the queue carries `top`'s sources |
| `method Push(scoped e: Entry) => _heap.Add(e);` | rejected | accepted |
| `method Push(e: Entry) => _heap.Add(e);` | rejected | rejected: declare `scoped` |
| `var q := new Queue(new Entry(n, 1)); Send(move n); q.Top();` | — | rejected (K5.1): `q` borrows from `n` |
| the same with `n.Dispose();` in place of the transfer | — | rejected (§28.2): the source is certainly disposed |
| `q` declared outside the block that declares `n`, then `q.Push(scoped new Entry(n, 1));` | — | rejected (K2.3) |
| `_heap[i] := _heap[p];` in `Queue` | rejected | accepted |
| `class Doc` with an owned `_buf` and `_view := _buf.AsSpan();` | rejected | rejected (item 4) |
| `_cur := new Entry(_node, 0);` over an owned `_node` | rejected | rejected (item 4) |
| `_self := new Link(this);` for `record Link(To: Doc)` | rejected | accepted |
| `new Pair(new Item()).It.N` | rejected | accepted: 0222 already admits `Wrap(new Item()).It.N` |
| `new Child(new Pair(new Item(), 1))` bound to a local | rejected | rejected (K8.4): `Child` keeps a borrow |
| `static readonly _view: Span<int> := …;` | rejected | rejected |
| `Console.WriteLine(entry)` with an `Object` parameter | rejected | rejected |
| `async method Save(e: Entry): Task` | rejected | rejected |

The twelfth row is why the temporary bullet waits for stage 3. Before it, a constructor may keep the part on trust, and the bullet is the only thing in the way.

## 4. Measurement

Model. The executable model of proposal 0212 was given a record value, a class with an owned field that stores one, and a callee that leaves a task running. Each accepted program that stores a value was also compared with the same program keeping the value in a local.

MEASURED: 3,722,083 programs were checked and 1,438,238 accepted; the sweeps overlap in part.

| Sweep | Programs | Accepted | Can race | Can fault |
|---|---|---|---|---|
| Three locals, up to 6 statements | 983,940 | 410,172 | 900 | 8,322 |
| After `new a; Pair(a); Doc(pair)`, up to 4 more | 230,230 | 81,591 | 79 | 400 |
| The same with a value over a field of `a` | 230,230 | 81,560 | 77 | 3,867 |
| With a nested block, 3 more | 590,761 | 259,285 | 115 | 805 |
| With a destructor that reads the stored value, 4 more | 230,230 | 62,531 | 3 | 288 |
| 120,000 random programs, up to 11 more | 120,000 | 13,707 | 98 | 3,235 |
| With `if`, up to 5 | 313,800 | 145,506 | 192 | 3,510 |
| With `while`, up to 5 | 1,022,892 | 383,886 | 72 | 10,302 |

- The races are of two kinds. In all but two programs a task that a callee abandoned reads an object, or a holder, that was then sent away. That is K4.3's recorded trust, and in most of these programs the task was given the object itself, not a holder. The other two are the member that takes a value out (§3), on a local value.
- The faults come from a slot that was replaced (K5.6), a disposal that does not certainly end every source (K4.2), an object taken out of a field whose new holder ended, and abandoned tasks. Local borrows have all of them today, and checked mode detects them.
- Storing adds no failure of its own. Of the accepted programs that have a twin with the value in a local, 188,024 run as the twin does. One random program is accepted where its twin is rejected: a value read back out also names its holder, so §28.2 is no longer certain that every source is gone, and the error becomes a fault. Sixty differ because a destructor reads the stored value, which a local has no counterpart for.
- Each part of the rule is needed. Without the sources at construction, at a later store or at a read, without field paths, without item 4, or with `Object` open, the sweeps or the self-test accept programs that fail in new ways.

What the model does not cover: generics, real calls and method bodies (each member is one statement), interfaces, inline arrays, choices, collections, awaited tasks, several fields, wrapper children, and a span's own way of reading. Those are reasoned from the text.

Words. MEASURED over drafted text: 32 edits remove 1,612 words from the spec and the standard library and add 574, so 1,038 fewer. Of these, §28.15 and stdlib §1 grow by 124. Appendix C, the rationale and the guides are not counted, nor is the sentence on such values in §28.11's residual paragraph, which 0212's own text replaces. The plan this came from expected several thousand. Most of that belonged to the task and `Object` rules, which stay.

Verdicts. A script over 67,915 programs in `tests/`, the examples and the documents, with its hits read by hand:

| | Rejected today, accepted then | Accepted today, rejected then |
|---|---|---|
| Rule corpus | 7: `s9_7_0007`, `s9_7_0009`, `s9_7_0037`, `s9_7_0038`, `l4_14_0005`, `s35_4_0003`, `s28_11_0018` | none |
| lit | 6 files | none |
| C++ tests | 13 rows in 6 files | none |
| Standard library, documents, examples | none | none |

- Other cases stay rejected with another message: `s9_7_0006`, `s9_7_0015`, `s9_7_0023`, `s9_7_0024`, `s3_6_0012`, `s28_11_0015`, `s28_11_0017`, `s28_11_0023` and `l4_15_0003` in the corpus.
- Something can stop compiling. A local collection of such values is unbounded today against transfers of its sources, and becomes a carrier: `var es: Array<Entry> := [new Entry(n, 1)]; Send(move n); es[0]…` is then an error. That is a gap closed. The script finds 46 programs with such a collection. Those that compile transfer no source.
- `s28_5_9201` expects a program to run that §9.7 rejects today. It would need `scoped` under this proposal, so it is wrong either way. `s9_7_0039` disagrees with §15.1.2 in the same manner.
- The script reads syntax only, and knows the library types by name. It was checked against 32 probes with known answers and by reading every field, collection and generic hit.

## 5. The declined rows, and alternatives

| Row | Its bar | Here |
|---|---|---|
| Retiring the per-kind bans, 0159 option (a) | a measured program that needs such a value in a field, an `async` signature or a task result and that the source-field remedy does not express | Unmet. It is reopened for fields and collections on the row's own ground, below |
| The same with a warning, option (a') | option (a)'s | Not taken up: no position here rests on trust or a warning |
| Retiring the field ban for spans, 0153 option E | a measured program that needs a span field and that the source-field remedy does not express; a proposal, at the subtraction review | Unmet. Its field part is reopened; its `Object`, `Task<T>` and `async` parts stand |
| A trust clause for a boxed value stored through an `Object` parameter | a box whose reads are flag-checked | Stands; the box is not admitted |
| Barring every plain `Object` parameter from being stored | none stated | Stands. Stage 3 comes close to it, and `Fire` shows it is not enough |
| A list of non-storing `Object` positions | a signature that says a parameter is not retained, usable by any member | Unmet. Plain now means "not stored in an object", not "not kept by a task" |
| Flow-tracked `Object` locals; user-declared view interfaces; excluding such values from dispatched generics; captures used after a suspension; borrow-bearing inline arrays in `async` signatures; `AsyncEventSource<T>` payloads | various | Stand; nothing here touches them |

0159's reason. QUOTED, `DECLINED.md`: "it turns a compile-time rejection into a checked-mode fault and, in an unchecked build, undefined behaviour at every field, `async`, task-result and `Object` position". Three of those four positions stay barred here. For the fourth, 0159 would have stored values as class borrows were then stored, on trust. After stage 3 there is no such trust: scope, disposal and transfer of a source are all compile errors at the holder, as they are for a local record. What is left is K5.6, for a local record and a stored one alike, and §3's child, which 0159's reason does hit. It is offered as decision 2.

The bar itself cannot be met, by this or any proposal. The remedy it names always works, since any record can be written out as fields. Its cost is only inconvenience: parallel arrays, or a class allocated for each entry. The most likely case in real code, a class that keeps a `CancellationToken`, has a remedy as well: own a source linked to it (`f8`). So the case for this proposal is regularity, and it should be judged as that.

Alternatives:

1. The whole idea: open `Object` parameters too. Unsound as shown. A modifier that says "not kept, by a task either" would make it sound, but that adds a rule.
2. No item 4. The rule is then exactly the class rule, with no exception to learn, and a class may keep a span over its own buffer. In the model this adds faults and a race that no local copy of the value has. It is the simplest form, and it gives up something static.
3. Item 4 carried through owned children. It needs a new property of types and still leaks through interfaces.
4. Fields first and collections later. Both halves are sound alone, but a collection field is the common case, and half the change leaves both rules to be learned.
5. An additional ban on passing a holder of such values to `async` methods. It would guard little: a class that keeps the parts passes freely, an upcast hides the rest, and a local `Array<Entry>` may be passed today (`c3`).
6. Decline, and delete only the capture bullet. This loses nothing but about 900 words of tidying.

## 6. Kernel, migration and implementation

Kernel: a derivation from K2.3, K2.4, K5.5 and K8.4, by way of the K2 clause that stage 3 adds for instances. K8.4 loses one item of its list. No axiom changes. Item 4 is a stipulation, not a derivation: K5.6 leaves slots unfrozen, and the item keeps values out of that gap where it can be seen. Body locality (proposal 0105 §1): local. A caller reads signatures and the derived property of the type.

Migration: nothing in the tree has to change except the tests above. A class that gains a value field becomes borrow-bearing, so its callers are held to more; that is the point.

Implementation. HYPOTHESIS: small once stage 3 exists, since the compiler already computes the sources of a value (0212 §10 names the functions). Three things come first:

1. A read through a span must test its buffer's flag. MEASURED: a local span over a buffer that a method then replaces reads freed memory without a fault (`s4`), against §28.2. Stored spans would make that more common. A record over an object does fault (`s3`).
2. `Keep<Entry>` compiles today although §9.7 rejects it (`g2`), and so does a class that keeps a `CancellationToken` (`f7`). The checks per instantiation have to work before stage 3 relies on them.
3. The trust report should list stores of values from stage 2 on, so that their number is known at the stage-3 gate.

Diagnostics. At a member: "`Push` keeps `e`, which holds borrows; declare it `scoped`". At item 4: "this span borrows `_buf`, which this object owns and may replace; derive it where it is used".

## 7. Evidence

`docs/research/borrow-holding-values/`, with a README that says how to rerun it: `model/` (the model, its self-test and sweeps), `probes/` (32 programs and what the r48 prerelease does with them), `counts/` (the script for programs and the one for words, with every edit's old and new text).

## 8. Decisions

1. Accept this proposal, to land with or after 0212's stage 3? Recommended: yes, for regularity. Declining is reasonable, since no program needs it. The answer can also wait for the stage-3 gate, when stage 1's report gives real counts.
2. Item 4: exclude values that borrow what the same object owns? Recommended: yes. Without it the rule is simpler and one static guarantee weaker.
3. Keep the ban on `Object` and interface positions, and record the wider form as declined? Recommended: yes.
4. Add no ban on passing holders of such values to `async` methods? Recommended: none, since it would guard little.
5. Delete the capture bullet now, on its own? Recommended: yes; it is a duplicate.

## 9. Critique record

None yet. An independent critique is to follow.
