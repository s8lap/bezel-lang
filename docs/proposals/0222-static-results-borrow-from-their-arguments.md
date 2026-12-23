# Proposal 0222 — Static results: a static method without `owned` lends from its arguments

| | |
|---|---|
| **Status** | under-review — draft, 2026-12-23 |
| **Tracking issue** | [#3054](https://github.com/s8lap/bezel-lang/issues/3054) (proposal 0088's, whose stage 2 this would replace) |
| **Target documents** | spec §28.3.5 (rows 4, 5, 7 and 8), §28.3.6 (*Factory methods and sourceless returns*, its notes 1 and 3 and its example), §28.3.8 (items 3 and 4 of the return bullet), §9.7 (the return bullet, its generic paragraph and its example), Appendix C.3. rationale §5.7. code-generation reference (the announcement table, rule 1 below it, row 19 of the rejected shapes). Guide 01 (one bullet). `DECLINED.md` (§5). No grammar change and no standard-library change. |
| **Written against** | spec v0.370, `origin/main` at `3c4589d43` |
| **Change class** | Design change (spec-change process §2): it accepts programs that are rejected today, and it reopens four `DECLINED.md` rows, some with their bars unmet (§5). |

Unprefixed § are language-spec sections at v0.370. ▲ marks proposed normative text. MEASURED marks a model run, a count or a compiler probe listed in §7; HYPOTHESIS marks reasoning that nothing here measures.

## 0. Summary

Without `owned`, an instance method's class-typed result is a borrow, and so is a function value's. A static method's is an error, even where the body plainly lends one of its arguments:

```bezel
static method Pick(a: Res, b: Res): Res => (if a.Size() > b.Size() then a else b);   // error today
static method Pick<T>(a: T, b: T): T => …;                                          // accepted
var pick: (Res, Res) -> Res := lambda(a, b) => …;                                   // accepted
```

This proposal reads a static method as what it is, a function value that captures nothing. Without `owned`, its result borrows from its arguments. The same holds for a result that is a value carrying borrows, such as a span. A static method that makes a new object still has to say `owned`, and the compiler still catches it when it does not.

The language then has one sentence for all callables: without `owned` you are lent the result, and with `owned` it is yours.

## 1. The problem

The rules differ by the way the same function is written. MEASURED on the r48 prerelease:

| The function | As a static method | Written another way |
|---|---|---|
| picks one of two objects | rejected (`r1`) | generic: accepted (`r2`) |
| wraps an object in a record | rejected (`r3`) | a lambda: accepted (`r4`) |
| the longer of two spans | rejected (`r9`) | generic: accepted (`r9b`) |
| returns a span it was given, or part of it | over an array: rejected (`r7`) | over a string, still a static method: accepted (`r5`), against §9.7 |

Rationale §5.7 records the first row as "the concrete-selector cliff", and names its remedy: add a type parameter "for no generic reason". The remedy does not reach a helper that returns something held by an argument, `static method Home(p: Person): Address => p.Address;`, since the result's type is not an argument's type.

The rule is also easy to miss. MEASURED: 17 cases of the rule corpus declare such a static method on the way to testing something else, and expect the program to run. All 17 are wrong under the spec today. The compiler accepts the six that were run; it does not yet enforce the rule for every type. At least 6 C++ test programs do the same.

## 2. The rule ▲

1. At the call. The result of a static method or operator is a borrow, never owned, where its declared return type (nullability stripped) is a class or interface type that no other row of the announcement table claims. Its sources are those that each plain argument contributes (§28.3.5, *The sources an argument contributes*). A result of a value type that holds borrows carries the same sources, and so does an owning choice that holds borrows. This is what the table's function-value column says today, with no captures to add.
2. At the declaration. A static method or operator with such a class or interface return type is rejected where no plain parameter can contribute a source: `static method Make(): Res`, `static method Make(name: string): Res`. A parameter can contribute if its declared type is a class or interface type, a function type, a value type that holds borrows, or a type parameter that admits one of these.
3. In the body. Each return path supplies `null`, a borrow whose source is a plain parameter or is reached through one, or static storage. A new object, or a borrow of a local, an `owned` parameter or a temporary, is rejected at the return. For a value that holds borrows, each borrow it carries meets the same test. These are the terms a lambda meets today (*Concrete-slot function bodies*).
4. Unchanged: `owned` results, tasks and iterables, a bare type parameter `T` (row 5, which counts only the parameters that mention `T`), function-typed results, static property getters, and every instance and extension member, whose results borrow from the receiver alone.

`ref`, `out`, `owned` and `scoped` arguments are not plain and contribute nothing. A static interface member follows the same rule at its own declaration.

What a caller gets is then read from the signature, without the body and without comparing types: `owned` means owned, and its absence means borrowed.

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
| `static method Lookup(k: Key): Res => _table[k];` over a static `_table` | rejected | accepted; the result is bounded by `k` too |
| `static method Find(xs: Array<Res>, ok: (Res) -> bool): Res?` | rejected | accepted; the result is bounded by what `ok` captures too |
| `x.With(y)`, an extension member returning `new Two(this, y)` | rejected | rejected |

The rows for `Lookup` and `Find` show the price. The caller's bound is wider than the truth, because the signature does not say which argument is lent. For `Find` the generic form is more exact, as its predicate also mentions `T` only through its parameter; for `Lookup` a static property that lends the table is.

The last row stays. An instance or extension call counts only its receiver, so that `repo.Find(new Key(3))` does not become a borrow of the key. Counting the arguments there would reject calls that compile today. No static method can lend today, so no static call has that problem.

## 4. Measurement

The kernel model was given a static call whose result is a borrow of its first argument, of its second, or of static storage, and one that lends a field of either. Three versions of the caller's side were run: the rule, one that counts only the first argument, and one that counts none. The programs are those that contain such a call. Proposal 0221's rule was on, so that no race of its kind is counted here.

MEASURED:

| Sweep | Version | Accepted | Races, unreported | Races, reported | Can fault |
|---|---|---|---|---|---|
| Three locals, 5 statements | the rule | 5,508 | 0 | 0 | 24 |
| | first argument | 5,520 | 0 | 12 | 24 |
| | none | 5,610 | 0 | 42 | 72 |
| Three locals with fields, 5 statements | the rule | 9,240 | 0 | 0 | 60 |
| | first argument | 9,258 | 0 | 18 | 60 |
| | none | 9,384 | 0 | 60 | 132 |
| After `var c := Pick(a, b);`, 4 more | the rule | 293,375 | 0 | 0 | 11,884 |
| | first argument | 306,611 | 0 | 5,889 | 17,200 |
| | none | 357,831 | 0 | 16,210 | 54,382 |
| 300,000 random bodies ending in a transfer and a use, up to 12 statements, with calls, parameters and tasks | the rule | 10,201 | 0 | 505 | 597 |
| | first argument | 10,283 | 0 | 573 | 613 |
| | none | 10,489 | 8 | 728 | 669 |

- Under the rule no accepted program races without a line in the report. The faults that remain come from a value that is disposed explicitly on some path while the borrow is live, which checked mode detects for every borrow.
- Leaving out an argument lets in races, so the whole set is needed.

The model has one class with one field, two arguments, and no span, record, closure, interface or generic. It checks the caller's side. The body's side is the lambda's rule, which the spec already has, and nothing here measures it.

Counts, MEASURED by a script over the tree and by reading its hits:

- The standard library has no non-generic static method that returns a class or a borrow-carrying value without `owned`. None of its signatures changes meaning.
- Four rule-corpus cases go from rejected to accepted and need new expectations: `s28_3_0001`, `s28_3_6_9715`, `s9_7_0019`, `s9_7_0021`. In `l2_14_0006` the error moves into the body.
- The 17 cases of §1 become correct.
- 26 C++ test rows in 12 files assert a rejection that goes away. §6 lists the files.

What stops compiling: a static method that returns a borrow-holding value carrying no borrow, `static method None(like: Res): Handle => new Handle(null);`, is admitted today, and nothing bounds its result. Its result would now be bounded by `like`. MEASURED: the prerelease bounds it already (`r12`), and the tree has no such method.

## 5. The declined rows, and alternatives

Proposal 0088 met the same problem in 2026-08. Its stage 1, a better error message and the paragraph in rationale §5.7, was accepted. Its stage 2, a `sourced` marker on the return type, is `deferred` until a standard-library module or a user program needs a concrete selector. It also declined doing without a marker. That decline is the main thing this proposal has to answer. Its form was different: an unmarked static method was to count as lending where its return type matched a parameter's type, and as a factory otherwise.

| 0088's reason against an unmarked form | Here |
|---|---|
| It is a heuristic; the classification should be read from the declared return type | Nothing is matched. An unmarked class-typed return is a borrow at every static method |
| Adding an unrelated `Res` parameter turns a factory into a lender | An unmarked static method is never a factory. Adding a plain parameter does widen what the result is bounded by, and it can turn a declaration that was rejected into one whose body is |
| `Clone(template: Res): Res` means a new object, and would be rejected "mysteriously" in the body | It is rejected in the body, with a message that says to declare `owned`. An interface's static member has no body, so there a forgotten `owned` shows only at the types that implement it |

The other rows:

- "Parameter-sourced borrow-bearing record returns" is rejected until a caller-side rule announces the sources, with the table's function-value cell as the model, and until there is a program that cannot be an instance or extension member. Item 1 is that rule. `Longer` over two spans is the program: an extension member may lend only its receiver.
- "Bringing a `where T: value` return under row 5" stays declined, since such a return stays in row 7. The effect the row describes does come about, `Id<Pair>` being admitted, because row 7 now covers it as it covers every other borrow-holding value. Its bar, a measured member that needs this, is not met.
- "Static-method arm of the static-storage borrow admission" was retired because the caller had no rule and took the result as owned. Item 1 is the missing rule. A static method with no parameter that can contribute still may not lend static storage.

Alternatives:

1. The `sourced` marker: `static method Pick(a: Res, b: Res): sourced Res`. It keeps the present error for a forgotten `owned` at the declaration, interface members included, and it says to the reader that this static method lends. It costs a contextual keyword in the grammar, and a second way to say what the absence of `owned` says on every other callable. As designed, it counts only parameters whose type matches or mentions the result's, so `Home(p: Person)` and `Wrap(i: Item)` stay rejected. It would also need a rule for spans and records. It is the alternative to choose if a static method should never lend without saying so.
2. Keep the rule and enforce it. The 17 corpus cases and 6 tests are corrected, and helpers are written as generics.
3. Count only parameters whose type is, or mentions, the result's. It bounds `Lookup` better and cannot express `Home`. It also compares types, which is 0088's objection.
4. Count the arguments of instance and extension calls as well. Declined in §3.
5. Decide from the body. Declined by proposal 0048 §8: an edit to the body would change every caller.

## 6. Kernel classification, migration and implementation

Kernel: a derivation from K2.4, only sources the caller can re-establish, by the signature-level count the table already uses for function values. No axiom is added. The announcement table's static cells in rows 4, 7 and 8 become its function-value cells without the captures. Body locality (proposal 0105 §1): local.

Text removed: §28.3.6's argument that a static return names no owner shrinks to the case with no contributing parameter; items 3 and 4 of §28.3.8's return bullet go; §9.7's paragraph on why a record return differs from a frame return goes; rationale §5.7's cliff paragraph becomes a record.

Migration: nothing that compiles and conforms today stops compiling, except §4's `None(like)`. HYPOTHESIS: the caller's side is the code that generic static calls use, given a wider set; the body's side is the check lambdas have. The compiler also has to stop accepting what it accepts wrongly today, such as a static method that returns a new object at an interface type (`l5_9685`).

Diagnostics. At the declaration, where nothing can contribute: "static method `Make` returns `Res` without `owned`, and has no parameter the result could borrow from; declare `owned Res`". At a return: "`Clone` lends its result, because its return type does not say `owned`; this is a new object: declare `owned Res`".

C++ test files with rows to change, found by reading: `static_method_borrow_return_1547` (5), `borrow_return_owning_type_1007` (6), `record_direct_new_non_borrow_arg_2150` (3), `named_arg_borrow_bearing_field_walker_2268` (3), `escape_deeper` (2), and one each in `ienumerable_borrow_return_rejected_9783`, `record_borrow_escape_receiver_4811`, `span_field_store_1251`, `borrow_escape`, `record_span_field_escape_2127`, `escape_closure_record` and `sorted_sorteddict_ienumerable_coercion_compareto_4099`.

## 7. Evidence

- Model: `docs/research/soundness/bzcore-l1/bzcore.py`, statements `sta` and `staf` and switch `results`; `examples/tasks_and_results.py`; `run_tasks_and_results.sh`; outputs `out/results_*.txt` and `out/tasks_and_results_shapes.txt`.
- Probes: `docs/research/static-results/`.

## 8. Decisions

1. No marker (this proposal), proposal 0088's `sourced` marker, or no change. Recommended: no marker. It removes a special case instead of adding a keyword, and it reopens 0088's decline on the grounds in §5.
2. Include borrow-holding values, spans among them, or only class and interface results. Recommended: include them, so that both follow one sentence.
3. Admit static storage in the body of such a method, or keep it to property getters. Recommended: admit it, as a lambda may return it today.

## 9. Critique record

(Pending.)
