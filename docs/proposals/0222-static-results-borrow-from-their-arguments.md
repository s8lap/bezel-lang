# Proposal 0222 — Static results: a static method without `owned` lends from its arguments

| | |
|---|---|
| **Status** | graduated-v0.371 — 2026-12-23, with the decisions in §8 (spec §28.3.6); compiler half outstanding |
| **Tracking issue** | [#3054](https://github.com/s8lap/bezel-lang/issues/3054) (proposal 0088's, whose stage 2 this replaces) |
| **Target documents** | spec §28.3.1 (K1.5), §28.3.4 (the *Any call* row), §28.3.5 (rows 1, 4, 7 and 8, *Bare-type-parameter returns*' callee side and its note on `Pick`, *The sources an argument contributes* items 3 and 5), §28.3.6 (*Factory methods and sourceless returns*, its notes and its example), §28.3.8 (the field-store bullet, clause 2; items 2 to 4 of the return bullet), §9.7 (the return bullet, its generic paragraph and its example), §11.8, §15.4 (fresh literals at a static return), §27.1.1 and §27.6 (derived-interface slots), §28.6 (two sentences), Appendix C.3. rationale §5.7. code-generation reference (the announcement table, rule 1 below it, the rows on static returns). Guide 01 (one bullet). Tour (one sentence). `DECLINED.md` (§5). No grammar change and no standard-library change. |
| **Written against** | spec v0.370, `origin/main` at `3c4589d43` |
| **Change class** | Design change (spec-change process §2): it accepts programs that are rejected today, rejects a few that are accepted (§4), and reopens four `DECLINED.md` rows, some with their bars unmet (§5). |

Unprefixed § are language-spec sections at v0.370. ▲ marks proposed normative text. MEASURED marks a model run, a count or a compiler probe listed in §7; HYPOTHESIS marks reasoning that nothing here measures.

## 0. Summary

Without `owned`, an instance method's class-typed result is a borrow, and so is a function value's. A static method's is an error, even where the body plainly lends one of its arguments:

```bezel
static method Pick(a: Res, b: Res): Res => (if a.Size() > b.Size() then a else b);   // error today
static method Pick<T>(a: T, b: T): T => …;                                          // accepted
var pick: (Res, Res) -> Res := lambda(a, b) => …;                                   // accepted
```

This proposal reads a static method as what it is, a function value that captures nothing. Without `owned`, its result borrows from its arguments. The same holds for a result that is a value carrying borrows, such as a span. A static method that makes a new object still has to say `owned`, and the compiler still catches it when it does not.

A class or interface result then reads the same at every callable: without `owned` you are lent it, and with `owned` it is yours. Tasks and iterables stay as they are, owned without the marker. Whom the result borrows from still differs: the receiver for an instance or extension member, the arguments for a static method.

## 1. The problem

The rules differ by the way the same function is written. MEASURED on the r48 prerelease:

| The function | As a static method | Written another way |
|---|---|---|
| picks one of two objects | rejected (`r1`) | generic: accepted (`r2`) |
| wraps an object in a record | rejected (`r3`) | a lambda: accepted (`r4`) |
| the longer of two spans | rejected (`r9`) | generic: accepted (`r9b`) |
| returns a span it was given | `ReadOnlyArraySpan`: rejected (`r7`) | `ReadOnlyStringSpan`, still a static method: accepted (`r5`), as §9.7 exempts string spans |

Rationale §5.7 records the first row as "the concrete-selector cliff", and names its remedy: add a type parameter "for no generic reason". The remedy does not reach a helper that returns something held by an argument, `static method Home(p: Person): Address => p.Address;`, since the result's type is not an argument's type.

The rule is also easy to miss. MEASURED: 17 cases of the rule corpus declare such a static method on the way to testing something else, and expect it to be accepted, against the spec. The compiler accepts all 17; it does not yet enforce the rule for every type. Thirteen of them copy one pair of helpers, so this is about five separate slips. All are test helpers, not user programs.

## 2. The rule ▲

1. At the call. The result of a static method or operator is a borrow, never owned, where its declared return type (nullability stripped) is a class or interface type that no other row of the announcement table claims. Its sources are those that each plain argument contributes (§28.3.5, *The sources an argument contributes*).
2. Values that hold borrows. Where the result's type, after substitution, is a value type that holds borrows (§3.6), the value carries the same sources, at every declared return kind but a bare `T` in row 5: a concrete record, span or choice, an `owned T`, and a `T` constrained `where T: value`. Rows 1, 7 and 8 say this of a function value today.
3. At the declaration. A static method or operator with a class or interface return type under item 1 is rejected where no plain parameter can contribute a source: `static method Make(): Res`, `static method Make(name: string): Res`. A parameter can contribute if its declared type is a class or interface type, a function type, a value type that holds borrows (a move-only one included), or a type parameter that admits one of these.
4. In the body. Each return path supplies one of:
   - `null`, or a runtime-managed value at an `Object` or interface return type, such as a box or a string, which has no owner (K1.6);
   - a borrow whose source is a plain parameter that can contribute, or is reached through one;
   - static storage, as for a lambda: a bare read of a static field or property. What is reached through such a read is not static storage (§28.3.8).

   A new object, or a borrow of a local, an `owned` parameter or a temporary, is rejected at the return. A move-only parameter counts as `owned`, since the call moves it in; only the borrows it carries may be returned. For a value that holds borrows, each borrow it carries meets the same test. These are the terms a lambda meets today (*Concrete-slot function bodies*).
5. Interface members. A static method that implements a static interface member is read, at the call and in its body, by the member's declared return and by the parameters that the member's row counts. A witness for `static method Pick(a: T, b: Key): T` may lend from `a` alone, although it is written with a class type. A method that implements several such members meets each member's row in its body, and a direct call counts the union of their sources.
6. Function values. A function value whose result is a borrow is not usable at a function type whose return is mint-announcing, and a method or property reference whose result is a borrow is not formed against one. `var f: (IOrderedEnumerable<int>) -> IEnumerable<int> := P.Pass;` would turn a lent object into one the caller disposes. §27.1.1 now rests that conversion on there being no unmarked static method of this kind. The same gap exists today, by the spec's words, for instance methods, property references and function values; the compiler refuses the two forms that were tried (`r14`, `r16`).
7. Unchanged: `owned` results at class and interface types, tasks and iterables, a bare type parameter `T` in row 5 (which counts only the parameters that mention `T`), function-typed results, static property getters, and every instance and extension member, whose results borrow from the receiver alone.

`ref`, `out`, `owned` and `scoped` arguments are not plain and contribute nothing, with one exception: an argument of a move-only type contributes the borrows it carries, whether or not its parameter is spelled `owned`, since §15.3 makes the two spellings the same. A function value needs this exception today (`r17`).

What a caller gets is read from the signature, without the body and without comparing types.

## 3. Traced examples

| Program | Today | Proposed |
|---|---|---|
| `static method Pick(a: Res, b: Res): Res => a;` | rejected | accepted |
| `var r := Pick(x, y); Keep(move y); r.Use();` | — | rejected (K5.1): `r` borrows from `x` and `y` |
| `var r := Pick(x, y); r.Use(); Keep(move y);` | — | accepted |
| `Pick(new Res(1), y).Use();` | — | accepted: the temporary lives to the end of the statement |
| `var r := Pick(new Res(1), y);` | — | rejected: a borrow of a temporary escapes |
| `static method Home(p: Person): Address => p.Address;` | rejected | accepted |
| `static method Wrap(i: Item): Pair => new Pair(i);` | rejected | accepted |
| `static method Longer(a: ReadOnlySpan<int>, b: ReadOnlySpan<int>): ReadOnlySpan<int>` | rejected | accepted |
| `static method Clone(r: Res): Res => new Res(r.Size());` | rejected at the declaration | rejected at the return: "declare `owned Res`" |
| `static method Make(): Res => new Res(1);` | rejected at the declaration | the same |
| `static method Default(like: Res): Res => _default;` over a static field | rejected | accepted; the result is bounded by `like` |
| `static method Lookup(k: Key): Res => _table[k];` over a static `_table` | rejected | rejected: the element is not static storage |
| `static method Find(xs: Array<Res>, ok: (Res) -> bool): Res?` | rejected | accepted; the result is bounded by what `ok` captures too |
| `static method Build<T>(i: Item): owned T where T: IMk<T> => T.Mk(i);` at a record that holds `i` | rejected in the witness | accepted; the result is bounded by `i` |
| `static method First(a: [2 owned]Res?, like: Res): Res => a[0] ?? like;` | rejected | rejected at the return: `a` dies in the call |
| `static method Parse(s: Src): Loaded`, a choice with a case that may borrow, returning the case that does not | accepted, unbounded | accepted; the result is bounded by `s` |
| `x.With(y)`, an extension member returning `new Two(this, y)` | rejected | rejected |

The rows for `Default` and `Find` show the price: the caller's bound is wider than the truth, because the signature does not say which argument is lent.

- A key or a predicate counts. `Util.Find(xs, new Key(3))` borrows from the temporary key, so its result cannot be kept past the statement. An instance method that forwards its own argument, `method Get(k: Key): Res => Util.Find(_items, k);`, is rejected, because its result may borrow only from the receiver.
- The generic form is more exact. `First<T>(xs: Array<T>, ok: (T) -> bool): T` does not count `ok`, and a key whose type does not mention `T` is not counted either. Where the type fits, the generic remains the better way to write such a helper, and rationale §5.7 should go on saying so.

The last row stays rejected. An instance or extension call counts only its receiver, so that `repo.Find(new Key(3))` does not become a borrow of the key. Counting the arguments there would reject calls that compile today. No concrete static method can lend today, so the only static calls the rule breaks are those of §4's `Parse`. But a new static helper has the defect that instance methods are spared.

## 4. Measurement

The kernel model was given a static call whose result is a borrow of its first argument, of its second, or of static storage, and one that lends a field of either. Three versions of the caller's side were run: the rule, one that counts only the first argument, and one that counts none. The programs are those that contain such a call. Proposal 0221's rule was on, so that no race of its kind is counted here.

MEASURED:

| Sweep | Version | Accepted | Races, unreported | Races, reported | Reported, never race | Can fault |
|---|---|---|---|---|---|---|
| Three locals, 5 statements | the rule | 5,508 | 0 | 0 | 0 | 24 |
| | first argument | 5,520 | 0 | 12 | 0 | 24 |
| | none | 5,610 | 0 | 42 | 0 | 72 |
| Three locals with fields, 5 statements | the rule | 9,240 | 0 | 0 | 0 | 60 |
| | first argument | 9,258 | 0 | 18 | 0 | 60 |
| | none | 9,384 | 0 | 60 | 0 | 132 |
| After `var c := Pick(a, b);`, 4 more | the rule | 293,375 | 0 | 0 | 38 | 11,884 |
| | first argument | 306,611 | 0 | 5,889 | 55 | 17,200 |
| | none | 357,831 | 0 | 16,210 | 50 | 54,382 |
| 300,000 random bodies ending in a transfer and a use, up to 12 statements, with calls, parameters and tasks | the rule | 10,201 | 0 | 505 | 1,922 | 597 |
| | first argument | 10,283 | 0 | 573 | 1,922 | 613 |
| | none | 10,489 | 8 | 728 | 1,924 | 669 |

- Under the rule no accepted program in these sweeps races without a line in the report.
- The faults that remain are of kinds that every borrow has today, and checked mode detects them. In the exhaustive sweeps a value is disposed explicitly while the borrow is live. In the random ones most come from calls that replace a field and from tasks that outlive a local.
- Leaving out an argument lets in races, so the whole set is needed.

The model has one class with one field, two arguments, and no span, record, choice, closure, interface or generic. It checks the caller's side of item 1. The body's side is the lambda's rule, which the spec already has. Items 2, 5 and 6 are reasoned from the text.

Counts, MEASURED by scripts over the tree and by reading their hits:

- The standard library has no non-generic static method that returns a class or a borrow-carrying value without `owned`. None of its signatures changes meaning.
- Four rule-corpus cases go from rejected to accepted and need new expectations: `s28_3_0001`, `s28_3_6_9715`, `s9_7_0019`, `s9_7_0021`. In `l2_14_0006` the error moves into the body.
- Of the 17 cases of §1, 16 become correct. `s7_5_9920` also declares a method with no parameter, and stays wrong. So do 14 more cases that expect to run: they return a new object, a box or a static value from a method that has nothing to borrow from.
- At least 28 C++ test rows in 13 files assert a rejection that goes away. §6 lists the files.

What stops compiling or is bounded more tightly: a static method whose result type may hold a borrow and whose body returns a value that holds none. Such a method is admitted today, and nothing bounds its result. Its result would be bounded by its arguments.

```bezel
choice Loaded  Ok(owned d: Doc), Bad(at: Src?);  end Loaded;
static method Parse(s: Src): Loaded => Loaded.Ok(new Doc(s.N));
static method LoadFile(n: int): Loaded
  using var s := new Src(n);
  return Parse(s);                 // compiles today (`r13`); would be rejected
end LoadFile;
```

A static method cannot return the borrowing case today, so such a type is of little use there. Under the rule `Parse` may return `Bad(s)`, and the bound is what makes that safe. There is no local repair for a method that never returns it: the type has to say so, with an `owned` payload or a type of its own. `Result<T, E>` owns both its payloads and is not affected. MEASURED: a script looked for static methods that take an argument which can lend and that return a record or choice which may hold a borrow. Apart from this proposal's own probes it found 17 in the tree. Fourteen return a borrow of an argument, two return a borrow of a local and are rejected, one is generic over value types, and none has this shape. The script reads declarations only and knows a few library types, so it can miss some.

## 5. The declined rows, and alternatives

Proposal 0088 met the same problem in 2026-08. Its stage 1, a better error message and the paragraph in rationale §5.7, was accepted. Its stage 2, a `sourced` marker on the return type, is `deferred` until a standard-library module or a user program needs a concrete selector. It also declined doing without a marker. That decline is the main thing this proposal has to answer. Its form was different: an unmarked static method was to count as lending where its return type matched a parameter's type, and as a factory otherwise.

| 0088's reason against an unmarked form | Here |
|---|---|
| It is a heuristic; the classification should be read from the declared return type | Nothing is matched. An unmarked class-typed return is a borrow at every static method |
| Adding an unrelated `Res` parameter turns a factory into a lender | An unmarked static method is never a factory. Adding a plain parameter does widen what the result is bounded by, and it can turn a declaration that was rejected into one whose body is |
| `Clone(template: Res): Res` means a new object, and would be rejected "mysteriously" in the body | It is rejected in the body, with a message that says to declare `owned`. An interface's static member has no body, so there a forgotten `owned` shows only at the types that implement it |

0088 also declined counting any parameter type without a marker, as the first form "in different clothes". That is the form nearest to this one. The answers are the same: it is not matched, and it never makes a factory.

The other rows:

- "Parameter-sourced borrow-bearing record returns" is rejected until a caller-side rule announces the sources, with the table's function-value cell as the model, and until there is a program that cannot be an instance or extension member. Item 2 is that rule. `Longer` over two spans is the program: an extension member may lend only its receiver.
- "Bringing a `where T: value` return under row 5" stays declined, since such a return stays in row 7. The effect the row describes does come about, `Id<Pair>` being admitted, because item 2 covers it with every other value that holds borrows. Its bar, a measured member that needs this, is not met.
- "Static-method arm of the static-storage borrow admission" was retired because the caller had no rule and took the result as owned. Item 1 is the missing rule. A static method with no parameter that can contribute still may not lend static storage.
- "Counting every function-typed argument" (a predicate's captures) is rejected for a bare `T`, because it would reject useful code. That row stays. For a concrete result this proposal does count them, as the function-value cell does. A narrower count is possible later: a callback that can only return an `int` or a `bool` cannot hand its captures back. It would have to change the function-value cell as well.

Alternatives:

1. A marker: `static method Pick(a: Res, b: Res): sourced Res`. It keeps today's error for a forgotten `owned` at the declaration, interface members included, and it tells the reader that this static method lends. It costs a contextual keyword, and a second way to say what the absence of `owned` says on every other callable. It comes in two forms:
   - with 0088's source set, only the parameters whose type matches or mentions the result's. `Home(p: Person)` and `Wrap(i: Item)` stay rejected;
   - with this proposal's source set. It accepts everything this proposal accepts and has the same bounds. This is the stronger form, and the one to choose if a static method should never lend without saying so.

   0088 holds the marker back until a standard-library module or a user program needs a concrete selector. Test helpers do not meet that condition, for the marker or for this proposal.
2. Keep the rule and enforce it. The corpus cases and tests are corrected, and helpers are written as generics.
3. Count only parameters whose type is, or mentions, the result's. It would not count a key, and it cannot express `Home`. It also compares types, which is 0088's objection.
4. Count the arguments of instance and extension calls as well. Declined in §3.
5. Decide from the body. Declined by proposal 0048 §8: an edit to the body would change every caller.

## 6. Kernel classification, migration and implementation

Kernel: a derivation from K2.4, only sources the caller can re-establish, by the signature-level count the table already uses for function values. No axiom is added, but K1.5's sentence on static callees changes: a plain class return is admissible where a parameter can contribute. The announcement table's static cells in rows 1, 4, 7 and 8 become its function-value cells without the captures. Body locality (proposal 0105 §1): local.

Text removed: §28.3.6's argument that a static return names no owner shrinks to the case with no contributing parameter; items 3 and 4 of §28.3.8's return bullet go; §9.7's paragraph on why a record return differs from a frame return goes; rationale §5.7's cliff paragraph becomes a record.

Migration: nothing that compiles and conforms today stops compiling, except the callers of §4's `Parse`. HYPOTHESIS: the caller's side is the code that generic static calls use, given a wider set; the body's side is the check lambdas have. The compiler also has to stop accepting what it accepts wrongly today, such as a static method that returns a new object at an interface type (`l5_9685`).

Item 6 and the exception for move-only arguments are worth having whatever is decided here, since function values and instance methods need them today.

Diagnostics. At the declaration, where nothing can contribute: "static method `Make` returns `Res` without `owned`, and has no parameter the result could borrow from; declare `owned Res`". At a return: "`Clone` lends its result, because its return type does not say `owned`; this is a new object: declare `owned Res`".

C++ test files with rows to change, found by reading, so there may be more: `static_method_borrow_return_1547` (5), `borrow_return_owning_type_1007` (6), `record_direct_new_non_borrow_arg_2150` (3), `named_arg_borrow_bearing_field_walker_2268` (3), `escape_deeper` (2), `owning_collection_receiver_field_borrow_return_2269` (2), and one each in `ienumerable_borrow_return_rejected_9783`, `record_borrow_escape_receiver_4811`, `span_field_store_1251`, `borrow_escape`, `record_span_field_escape_2127`, `escape_closure_record` and `sorted_sorteddict_ienumerable_coercion_compareto_4099`.

## 7. Evidence

- Model: `docs/research/soundness/bzcore-l1/bzcore.py`, statements `sta` and `staf` and switch `results`; `examples/tasks_and_results.py`; `run_tasks_and_results.sh`; outputs `out/results_*.txt` and `out/tasks_and_results_shapes.txt`.
- Probes and one count: `docs/research/static-results/`.

## 8. Decisions

Accepted on 2026-12-23, with these decisions:

1. No marker. A static method without `owned` lends. This reverses proposal 0088's decline of an unmarked form, and it replaces that proposal's stage 2 when it graduates.
2. Values that hold borrows are included, spans, records and choices among them. The price is §4's `LoadFile`.

The fixes made after the critic's second read (§9) are reviewed with the spec wording, before graduation.

## 9. Critique record

One independent critique, 2026-12-23. Verdict: sound with fixes.

| Finding | Outcome |
|---|---|
| An `owned T` result at a value that holds borrows had no bound at a static member | §2 item 2 covers rows 1, 7 and 8 together |
| A witness could lend from a parameter its interface member does not count | §2 item 5 |
| `Lookup` was admitted, but an element reached through a static field is not static storage | §2 item 4 and §3 corrected |
| A lending method reference could be retyped to a slot that mints | §2 item 6 |
| A move-only parameter is consumed without a marker | §2 item 4 |
| The cost for choices was missing, and the claim that the compiler already bounds them was false | §4; decision 2 |
| About ten more passages would contradict the rule | targets extended |
| Runtime-managed results had no case | §2 item 4 |
| Not all 17 corpus cases become correct, 14 others stay wrong, and two C++ rows were missed | §1, §4 and §6 corrected |
| `r5` was called a compiler gap; the spec exempts string spans | §1 corrected |
| Faults were put down to explicit disposal alone; one column was left out | §4 corrected |
| "One sentence for all callables" was too strong, and the price of counting keys and predicates was understated | §0 and §3 corrected |
| `sourced` was compared only in its weaker form | §5 alternative 1 gives both |

The same critic read the revised text once more and found no new objection to the design. It asked for the exception for move-only arguments, the sentence on a method that implements two members, the wider wording of item 6, and corrections to §3 and to the count in §4. All are made.

The critic would choose no marker, with these repairs, and the marker with the full source set as second choice.
