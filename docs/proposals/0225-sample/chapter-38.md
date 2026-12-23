# Sample for proposal 0225: chapter 38, Moving and replacing

*Not normative. This is what one chapter of [proposal 0225](../0225-regrouping-section-28.md) would look like after both steps: §28.3.7, §28.7, §28.8 and §28.8.1 of spec v0.372, brought together and rewritten in short paragraphs. No rule is meant to change, apart from the sentences where today's text is wrong, which the proposal lists in §5. Two rules of §28.7, Use after a dominating field write and Use after a certain end, are about using a borrow and go to chapter 39. References to §28 and K are today's, so that the links work.*

## 38. Moving and replacing

An owned value has one holder at a time. This chapter says how the value passes from one holder to the next, and what happens to a value that a new one displaces. The [consume table](../../Bezel_Language_Spec.md#sec-consume-table) (§28.3.1) lists every position that consumes an owned value; the rules here use it.

### 38.1 Where `move` is written

Reading an owned local `x` in one of the consume table's positions consumes `x`. Afterwards `x` is in the post-state that the table gives:

- At a transfer, `x` is moved-from. It may not be read until it is reassigned, and it has no disposal obligation.
- At an explicit disposal (row K3.9), `x` is explicitly disposed.

Reading `x` in a borrowing position leaves it unchanged. An unmarked read of a named owned class- or interface-typed binding in a local binding or assignment is a borrow: `var b := a;` never consumes `a` ([K3.13](../../Bezel_Language_Spec.md#sec-kernel-k3)). Under `using var` the unmarked read is an error ([§28.10](../../Bezel_Language_Spec.md#sec-using-var)).

For a class- or interface-typed binding the transfer is marked with `move`, unless the target or a keyword such as `throw` already announces it ([K3.13](../../Bezel_Language_Spec.md#sec-kernel-k3)). Move-only values move without a marker, except as the scrutinee of an owning match, `case move c of …` ([§15.3](../../Bezel_Language_Spec.md#sec-move-only-value-types)). The table's Spelling column decides every position. The common ones are:

| Where the value goes | Spelling |
|---|---|
| an `owned` argument ([§22.3](../../Bezel_Language_Spec.md#sec-parameter-modifiers)) | `M(move x)` |
| a local binding or assignment | `var y := move x;`, `y := move x;`, `using var y := move x;` ([§28.10](../../Bezel_Language_Spec.md#sec-using-var)) |
| an `owned` field or an owning-collection slot | no marker |
| a property or indexer declared `set(owned)` ([§23.3](../../Bezel_Language_Spec.md#sec-block-form-properties)), the stdlib owning collections' indexers included | no marker: `cache.Current := c;` |
| `return` under an `owned` return type or an unmarked mint-announcing one ([K3.2](../../Bezel_Language_Spec.md#sec-kernel-k3)) | no marker |
| anywhere, from a fresh producer | no marker: no live binding is invalidated |

Three spellings are errors:

1. `move` on a borrow or on a fresh producer.
2. A marked reassignment of a local or plain parameter that is in the borrowed state (the state-match rule, [§28.3.3](../../Bezel_Language_Spec.md#sec-ownership-state-of-locals)).
3. `move x` on a binding at a marker-free position: `return move x;` under an `owned` return, `throw move x`, `_ := move x;`, a store to an `owned` field, an owning-collection slot, or a `set(owned)` property or indexer, such as `sink._f := move x;`, a Pattern B `await move t` ([§30.5](../../Bezel_Language_Spec.md#sec-result-lifetime-and-task-disposal)), and an owning iterator's `yield return move x;`. Each site has one spelling, and the diagnostic names it.

Example. The marker is written where nothing else announces the transfer, and nowhere else:

```bezel
class Item(name: string)
  public property Name: string => name;
end Item;

class Sink
  public owned Kept: Item? := null;

  public method Keep(owned i: Item) => Kept := i;    // an `owned` field store: no marker
end Sink;

using var s := new Sink();
var a := new Item("a");
s.Keep(move a);                                      // an `owned` argument: the marker is required
s.Keep(move new Item("n"));                          // error: a fresh producer takes no marker
var d := new Item("d");
s.Kept := move d;                                    // error: an `owned` field announces the consume
```

Example. An unmarked alias is a borrow, so the marker on it has nothing to transfer:

```bezel
class Item(name: string)
  public property Name: string => name;
end Item;

using var owner := new Item("o");
var b := owner;                      // the aliasing idiom: a borrow; `owner` keeps the value
var c := move b;                     // error: `b` is a borrow; there is nothing to transfer
```

### 38.2 What a transfer gives a local

A local takes the owned state from a marked transfer exactly as it would from a fresh producer. This holds for:

- a fresh declaration: `var y := move x;`, `using var y := move x;`
- a local not yet initialized: `var y: Res; … y := move x;`
- a nullable local that has been `null` since its declaration, with or without a written initializer: `var best: Res? := null; … best := move cur;`
- an unclassified local: `var o: Object := 7; … o := move c;`

The last three follow from the adoption clause of [§28.3.3](../../Bezel_Language_Spec.md#sec-ownership-state-of-locals).

Example. The marked assignment lets a loop keep the best value and dispose the rest:

```bezel
var best: Res? := null;
for var i in 0..<count do
    var cur := new Res(i);
    if best = null or cur.Score() > best!.Score() then
        best := move cur;          // transfer; the displaced best is disposed (§38.5)
    else
        cur.Dispose();             // or let cur auto-drop with the must-use warning
    end;
    // after the if: cur is moved-from on the taken path, disposed on the other —
    // the §28.3.3 join rules (maybe-consumed) forbid reading it; scope-end disposal is per-path.
end;
// best: owned; discharge or auto-drop per the standard rules.
```

A `using var` is owned and also bound to its scope. It can be borrowed from but not moved out of (axiom [A5](../../Bezel_Language_Spec.md#sec-axiom-register)). A value that must be transferred out is held in an owned local that is not a `using var`:

```bezel
// Wrapper's constructor takes `owned inner: Buffer`; CloneBuffer(): owned Buffer.
public method Wrap(s: Buffer): owned Wrapper
  using var copy := s.CloneBuffer();   // copy is owned + scope-bound
  return new Wrapper(move copy);       // ERROR: cannot move out of a `using var`
end Wrap;

public method Wrap2(owned s: Buffer): owned Wrapper
  return new Wrapper(move s);          // OK: s is moved into Wrapper's constructor
                                       // s is now in moved-from state
end Wrap2;
```

### 38.3 Captured owned bindings

A closure can run at any point after it is formed. It therefore cannot consume a binding that it captures, since no check of a single body's liveness could see the kill (derives: [K2](../../Bezel_Language_Spec.md#sec-kernel-k2), [K5.5](../../Bezel_Language_Spec.md#sec-kernel-k5)).

1. Inside a closure, a captured owned binding is always in the borrow state. This covers an owned local and an `owned` parameter of the enclosing body. Reads borrow.
2. These are compile errors there: an assignment to the binding, a marked transfer from it, an explicit `Dispose()` or discard of it, and every other use that consumes it. A `ref` or `out` argument that names the binding counts as an assignment. The method reference `d.Dispose` over a captured owned `d` is [§27.6](../../Bezel_Language_Spec.md#sec-method-references)'s formation error, as over every receiver.
3. For this rule a local is owned if its declaring body gives it an owned value anywhere, before or after the closure is formed: by its initializer, by an assignment, as an `out owned` recipient, as an owned iteration variable ([§29.2](../../Bezel_Language_Spec.md#sec-desugaring-of-for)), or as an arm binding of an owning match ([§35.5](../../Bezel_Language_Spec.md#sec-owning-match)).
4. A closure creates no obligation in a captured local or parameter either. Storing an owned value in one is a compile error, whatever state the local is in. An owned value here is any owned production, a marked transfer or an `out owned` result.
5. These rules do not affect any other assignment to a captured local ([§27.5](../../Bezel_Language_Spec.md#sec-closures)). Where the declaring body never makes the local owned, a closure may store a value, a runtime-managed value, `null` or a borrow in it. The local then carries the borrow's sources ([§28.3.8](../../Bezel_Language_Spec.md#sec-borrow-lifetime-rules), provenance clause 1).

```bezel
var o: Object? := 1;
var f := lambda() => do o := 4; end;         // ERROR: the body makes `o` owned below
o := new Item();

var last: Item? := null;
var g := lambda() => do last := new Item(); end;   // ERROR: a closure cannot give `last` an owned value
var h := lambda() => do last := cached; end;       // OK: a borrow; `last` carries `cached`'s sources
```

There are three remedies:

- Return the value from the closure under an `owned` return type, and store it in the declaring body.
- Where the callback's type returns nothing, store the value in an `owned` field of a captured object. A second run then disposes the first value on overwrite (§38.5).
- A callback that must consume a value takes an `owned` parameter, and the caller transfers the value to it ([§28.9](../../Bezel_Language_Spec.md#sec-runtime-managed-types)).

### 38.4 Ownership in signatures

`owned` on a parameter or a return type marks a transfer across the call.

- When a parameter is `owned`, the caller gives up ownership and may not use the argument after the call ([K3.3](../../Bezel_Language_Spec.md#sec-kernel-k3)).
- When a return type is `owned`, the caller receives ownership and is responsible for disposal ([K3.2](../../Bezel_Language_Spec.md#sec-kernel-k3)).

```bezel
public method TakeOwnership(owned resource: Stream)
  _resource := resource;     // moves into owned field; the previous
                             // _resource is disposed by the assignment (§38.5)
end TakeOwnership;

public static method NewBuffer(size: int): owned Array<byte>
  return new Array<byte>(size, 0);   // sized ctor (stdlib §4.4); owned by virtue of new, returned as owned
end NewBuffer;
```

A `new` expression produces an owned value ([K1.5](../../Bezel_Language_Spec.md#sec-kernel-k1)). The value reaches an owned location (an `owned` field, a `using var`, an `owned` parameter, an `owned` return), or the same method disposes it explicitly. A plain `var` that is neither moved nor disposed is dropped at the end of its scope, with the must-use warning ([K3.14](../../Bezel_Language_Spec.md#sec-kernel-k3), [§28.3.10](../../Bezel_Language_Spec.md#sec-owned-local-discharge-requirement)). The obligation is met on every path; the warning only marks an implicit drop.

Implicit boxing ([§8.6](../../Bezel_Language_Spec.md#sec-boxing)) is not a `new` expression and creates no obligation. The boxed wrapper is a runtime-managed value ([§28.9](../../Bezel_Language_Spec.md#sec-runtime-managed-types), [K1.6](../../Bezel_Language_Spec.md#sec-kernel-k1)), so `Console.WriteLine(42)` has nothing to dispose.

**A raise from the consuming call does not hand the obligation back.** The transfer of an `owned` argument completes when the call is entered.

1. A raise after that point leaves the caller's binding moved-from, as on the normal edge. The raise may come from the callee's body, or from a constructor's field initializers or body ([§22.9](../../Bezel_Language_Spec.md#sec-owned-fields-and-exception-safety)).
2. The value is then disposed on the callee's side: as an undischarged `owned` parameter ([§28.3.10](../../Bezel_Language_Spec.md#sec-owned-local-discharge-requirement)), or by [§22.9](../../Bezel_Language_Spec.md#sec-owned-fields-and-exception-safety)'s construction unwinding once it has reached an `owned` field. Nothing leaks, and a `catch` arm may not dispose the argument again, since the binding is unreadable there.
3. A raise before the call is entered, such as from a later argument, finds the value still with the caller. It is an unbound temporary, a `move` result included, and the caller's unwinding disposes it ([§28.3.11](../../Bezel_Language_Spec.md#sec-unbound-owned-temporaries)). The operand named by that `move` is already moved-from.

One holder has the value at every instant, on both edges (Appendix [C.3](../../Bezel_Language_Spec.md#sec-appendix-c-resource-management)). A callee that must not take ownership when it fails says so in its signature: it takes a plain parameter, or returns a verdict.

### 38.5 Overwriting an owned location

**Assignment to an owned field or owned local disposes the displaced value** (derives: [K3.11](../../Bezel_Language_Spec.md#sec-kernel-k3)).

1. The right-hand side is evaluated.
2. If the previous value is live, it is disposed. A value is live if it is not `null` and, for a binding, not moved-from. The disposal is null-guarded and dynamically dispatched, like the disposal at a scope's end.
3. The new value is stored.

With this rule, every owned value is disposed exactly once on every path.

```bezel
public method Resize(newSize: int)
  _buffer := new Array<byte>(newSize, 0);   // sized ctor (stdlib §4.4); previous _buffer disposed here, implicitly
end Resize;
```

The rule covers every owned location:

- an `owned` field, an `owned` parameter and a plain-`var` owned local
- an `out owned` slot in the callee ([§22.4](../../Bezel_Language_Spec.md#sec-inline-out-declarations))
- a slot of an owning collection ([§28.11](../../Bezel_Language_Spec.md#sec-collection-element-ownership)) or an owning inline array ([§15.1.1](../../Bezel_Language_Spec.md#sec-owning-inline-arrays))
- a local or instance field of a move-only value type, when the whole value is reassigned ([§15.3](../../Bezel_Language_Spec.md#sec-move-only-value-types), *Whole-value reassignment*). An owning choice is disposed as a single value ([§35.4](../../Bezel_Language_Spec.md#sec-choice-classification)). An owning inline array is disposed per live slot, in reverse slot order. §15.3 defines the per-slot details, including slots whose object was already disposed, and a right-hand side that itself moves the local, such as the self-assignment `arr := arr;`, which does nothing.

It does not cover:

- a `using var`, which cannot be reassigned ([§28.10](../../Bezel_Language_Spec.md#sec-using-var))
- an admitted mutable static. A fresh owned value stored in one is discharged into process lifetime, so no such static holds a value under a disposal obligation ([§22.12](../../Bezel_Language_Spec.md#sec-static-members) rule 2, [§22.13](../../Bezel_Language_Spec.md#sec-static-initialization-order)).
- the replacing `move` (§38.6), whose exchange disposes nothing

An explicit `field.Dispose();` before the assignment is still legal and changes nothing, because `Dispose` is idempotent ([§28.2](../../Bezel_Language_Spec.md#sec-the-idisposable-contract)). The store is then the point where the disposed block is freed ([§28.2](../../Bezel_Language_Spec.md#sec-checked-disposal)). The same holds for an owned local that was explicitly disposed and is reassigned.

**Overwrite while borrowed.** What happens depends on the location:

| Location | While a local borrow of its value is live |
|---|---|
| a plain-`var` owned local, an `owned` parameter, or a local of a move-only value type | the assignment is a compile error, by the freeze ([K5.2](../../Bezel_Language_Spec.md#sec-kernel-k5), [§28.3.9](../../Bezel_Language_Spec.md#sec-consume-site-freeze)) |
| a local or `owned` parameter already disposed, discarded or moved from on every path that reaches the assignment | the assignment is allowed and disposes nothing. A borrow that survived still names the old value, and a use of it that an explicit disposal dominates is [§28.2](../../Bezel_Language_Spec.md#sec-checked-disposal)'s error. |
| an `owned` field, a field of a move-only value type, or a slot of an owning collection or owning inline array | the assignment is allowed ([K5.6](../../Bezel_Language_Spec.md#sec-kernel-k5)). A later use of the borrow raises `DisposedAccessException` in checked disposal mode and is undefined unchecked, except where chapter 39 rejects it. A borrow of a move-only field itself addresses the field's storage and reads the new value ([§9.4](../../Bezel_Language_Spec.md#sec-value-receivers-are-borrows)); a borrow of an object that the old value owned faults as above. |

Where the binding still owns its value on some path to the assignment, the first row applies ([K5.2](../../Bezel_Language_Spec.md#sec-kernel-k5)).

**Ordering and exceptions.** If the right-hand side raises, the location is untouched and still owned ([K9.5](../../Bezel_Language_Spec.md#sec-kernel-k9)). Disposing by hand before the assignment has no such guarantee: it leaves a disposed value in the field while the constructor raises.

Disposers are expected not to raise ([§28.4](../../Bezel_Language_Spec.md#sec-the-destructor)). If the displaced value's disposer does:

1. The store is abandoned and the exception propagates. The unwind disposes the new value, as an unbound owned temporary ([§28.3.11](../../Bezel_Language_Spec.md#sec-unbound-owned-temporaries)).
2. The location keeps the displaced value, now logically disposed. A non-nullable location is never emptied ([K9.2](../../Bezel_Language_Spec.md#sec-kernel-k9)), and a binding stays owned. The block is not freed yet.
3. The holder keeps its obligation. A later read is [K4.1](../../Bezel_Language_Spec.md#sec-kernel-k4)'s backstop: `DisposedAccessException` in checked disposal mode, undefined unchecked.
4. The next release point calls `Dispose()`, which does nothing, and frees the block once. A release point is the containing object's cascade, the scope's end, the collection's cascade or removing operation, or the next overwrite.

For an owning inline array, the disposal is one pass over all its live slots, and the steps above apply once, after the pass. A slot disposer that raises does not stop the pass: the remaining live slots are disposed, and a later raise supersedes an earlier one ([§28.4](../../Bezel_Language_Spec.md#sec-the-destructor), [§31.2](../../Bezel_Language_Spec.md#sec-try-catch-finally)). The store is then abandoned, and the new array, with its slots intact, is disposed by the unwind. Each slot that the pass disposed keeps its logically disposed object, and so do an owning choice's payloads ([§35.4](../../Bezel_Language_Spec.md#sec-choice-classification)). Such a slot is still live by [§15.3](../../Bezel_Language_Spec.md#sec-move-only-value-types)'s test, so [§15.1.1](../../Bezel_Language_Spec.md#sec-owning-inline-arrays)'s slot invariant holds, and the array's next release point frees each object once.

### 38.6 The `move` expression

`move` takes one of three operands ([A.7](../../Bezel_Language_Spec.md#sec-expressions)):

| Form | Meaning |
|---|---|
| `move x` | the marked transfer of a local binding or an `owned` parameter (§38.1, [K3.4](../../Bezel_Language_Spec.md#sec-kernel-k3)) |
| `move x.f`, or the bare field name `move _f` for `move this._f` | takes the value of an `owned` field ([K9.1](../../Bezel_Language_Spec.md#sec-kernel-k9)) and stores a replacement in the same step |
| `move coll[i]` | the same for an owning slot: one of an owning collection, of a span over one, or of an owning inline array. [§28.11](../../Bezel_Language_Spec.md#sec-move-on-a-collection-slot) lists the receivers. |

Only `move x` on a binding is limited by position. It may stand in the consume table's rows whose spelling is `move x`. Elsewhere it is rejected (axiom [A7](../../Bezel_Language_Spec.md#sec-axiom-register)), and so it is at a marker-free position. A `move` of a field or a slot has no such limit ([A.7](../../Bezel_Language_Spec.md#sec-expressions)).

A static field is not eligible ([K9.4](../../Bezel_Language_Spec.md#sec-kernel-k9)). A fresh producer (a `new` expression, a call that returns `owned T`, an owned operator result) takes no `move` at any position: `move (new Cell(1))` is a compile error, and the remedy is to drop the `move`.

A moved-from binding is unreadable until it is reassigned. A field or slot is never left in that state ([K9.2](../../Bezel_Language_Spec.md#sec-kernel-k9)). The rest of this section speaks of fields and applies to slots alike.

#### The replacing `move`

`move loc with e`, where `loc` is an owned field `x.f` or an owning slot `coll[i]`, stores the value of `e` in that field or slot and yields its previous value, owned, in one step with no state in between. A `with` clause on a `move` of a binding is an error ([A.7](../../Bezel_Language_Spec.md#sec-expressions)).

**The replacement.** `e` is an owned value for the location's declared type: a fresh producer, a `move` result, or a named owned binding. The position is marker-free, so a named binding is written without `move`; it is left moved-from, and the freeze applies ([K3.1](../../Bezel_Language_Spec.md#sec-kernel-k3)). `null` is allowed where the declared type is nullable. A borrow is rejected ([§28.6](../../Bezel_Language_Spec.md#sec-leak-prevention)), and so is a `using var` (axiom [A5](../../Bezel_Language_Spec.md#sec-axiom-register)).

**Leaving out the `with` clause.** Where the location's declared type is nullable, `move x.f` alone stores `null`. The type is read as declared: `T?` or a nullable slot type counts, and a bare type parameter `T` does not, whatever its substitution. Everywhere else the clause is required, in a destructor body too ([K9.3](../../Bezel_Language_Spec.md#sec-kernel-k9)). The error names the remedies:

- `move x.f with fresh`, or a nullable declaration
- at a slot of an `OwningArray<T>` or `OwningDictionary<K, V>`, also `PopAt` or `PopValue` ([§28.11](../../Bezel_Language_Spec.md#sec-move-on-a-collection-slot))
- in a destructor body, at a field that the destructor's class declares, also the field's explicit `Dispose()`

```bezel
public method Replace(): owned Stream
  return move _resource with new FileStream(_path, FileMode.Open);   // the field holds the fresh stream; the old one is returned
end Replace;

public method ProcessAndReplace()
  using var old := move _resource with new FileStream(_path, FileMode.Open);
  // ... use old ...
end ProcessAndReplace;                        // old disposed here

private owned _log: Logfile?;                 // nullable: a bare take stores null

public method Detach(): owned Logfile?
  return move _log;                           // the field holds null afterwards
end Detach;
```

```bezel
public method Wrong(): owned Stream
  return move _resource;          // ERROR: `_resource` is non-nullable — write `move _resource with fresh`,
end Wrong;                        //        or declare it `Stream?`
```

**The receiver.** `x` in `move x.f` is any object expression: `this`, a parameter, a borrowed one included, a local, or an element borrow such as `move pool[i].Child with fresh`. Its field `f` must be `owned` and accessible at the site ([§13](../../Bezel_Language_Spec.md#sec-visibility)). A `move` through a binding that is moved-from or explicitly disposed reads that binding, and is rejected or warned about as any read is ([§28.3.3](../../Bezel_Language_Spec.md#sec-ownership-state-of-locals), [§28.2](../../Bezel_Language_Spec.md#sec-checked-disposal)).

**Order of evaluation** ([K9.5](../../Bezel_Language_Spec.md#sec-kernel-k9)).

1. The receiver, then the index, then `e`. The receiver and the index are operands of the `move`, so a consume of the holder's binding inside `e` is frozen, as it is at a call's receiver ([K5](../../Bezel_Language_Spec.md#sec-kernel-k5) clause 5).
2. The checks that read the location: an owning indexer's bounds or key check, and the null test of `!` (`move x.f!`, `move x.f! with e`, [§17.8](../../Bezel_Language_Spec.md#sec-the-null-forgiving-operator)). They run after `e`, so nothing that `e` does can invalidate them, such as resizing the collection, emptying the field or suspending at an `await`.
3. The exchange. It runs no user code and disposes nothing, so it is not an overwrite (§38.5).

**Exceptions.** A raise in step 1 or 2 leaves the location unchanged. A replacement already produced is an unbound owned temporary, and the unwind disposes it ([§28.3.11](../../Bezel_Language_Spec.md#sec-unbound-owned-temporaries)). Examples are an index out of range, a `KeyNotFoundException` at an absent key, a `NullReferenceException` under `!` at a location that holds `null`, and a constructor that raises in `e`.

**The result.** Its static type is the location's declared type, without its nullability under `!`. It is discharged like any other owned value: bound (`var old := move _r with fresh;`, `using var old := move _r;`), passed to an `owned` parameter, returned under an `owned` return type, or disposed at the end of its full expression if left unbound.

**No location ever holds a hole** ([K9.2](../../Bezel_Language_Spec.md#sec-kernel-k9)). A non-nullable owned field or slot holds a live value at every instant, and a nullable one holds a live value or `null`. Only bindings can be moved-from ([K1](../../Bezel_Language_Spec.md#sec-kernel-k1)). Therefore:

- Nothing needs restoring after a `move`, and no exit path carries an obligation.
- No other code can see the location between the take and the store.
- The `move` may stand anywhere in a body: before or after a call, across an `await`, inside a `try`.
- A nullable field that a bare take leaves `null` is an ordinary null field. The holder's cascade disposes nothing through it, and a later read gives `null`.

**A borrow of the value taken.** A borrow taken before the exchange follows the value to the taker. A `move` into a local or an owned field is not frozen. A `move` that stands directly at another frozen position of the consume table, such as an `owned` argument or a `return`, is frozen while the borrow lives. So is a later consume by the taker at such a position, except a `move` into a local or a store into an owned field. [§28.3.9](../../Bezel_Language_Spec.md#sec-field-paths) *Field paths* gives the rule, and the locals and fields that the exception leaves out. For a value taken from a collection slot, and where the body does not show the take, the posture of a slot overwrite applies ([K5.6](../../Bezel_Language_Spec.md#sec-kernel-k5), the domain clause [K4.3](../../Bezel_Language_Spec.md#sec-kernel-k4), and [K4.1](../../Bezel_Language_Spec.md#sec-kernel-k4)'s backstop in checked mode).

**As an argument.** `move x.f with e` may be an `owned` argument. The exchange completes while the arguments are evaluated, so the field holds its replacement on the call's normal edge and on its exception edge:

```bezel
public method TransferToHelper()
  TakeOwnership(move _resource with new FileStream(_path, FileMode.Open));   // owned argument; the field is never empty
end TransferToHelper;
```

#### Constructors and destructors

In a constructor body, a non-nullable field has no value to move before its first assignment. A `move x.f` before it is a definite-assignment error, like any other read of an unassigned non-nullable field ([§7.9](../../Bezel_Language_Spec.md#sec-definite-assignment-for-non-nullable-fields)). After it, the replacing `move` is allowed as in any other body.

In a destructor body, the fields of the object being torn down are owned locations like any others ([K9.3](../../Bezel_Language_Spec.md#sec-kernel-k9)). `move x.f with e` exchanges, `move x.f` at a nullable field stores `null`, and a non-nullable field is not taken bare. Two needs have their own form:

- To release a field's value before the rest of the body runs, dispose it in place: `_resource.Dispose();` ([§28.6](../../Bezel_Language_Spec.md#sec-who-may-dispose)). Only the class that declares the field may do so; an inherited field is a borrow there. The field then holds a logically disposed value, and the cascade's own call ([§28.4](../../Bezel_Language_Spec.md#sec-the-destructor) step 2) does nothing.
- To hand the value onward, declare the field nullable or exchange it.

So the cascade meets only live values and nulls, whatever a derived class's destructor did first. A base destructor that reads a `protected` field it declares finds a live value, `null` at a nullable field, or a value that an explicit `Dispose()` left logically disposed ([K4.1](../../Bezel_Language_Spec.md#sec-kernel-k4)). A field of another object, and an owning slot, follow the same rules in a destructor as elsewhere.

#### The `with` clause beside the other two uses of `with`

`with` is also the record-update suffix ([§9.5](../../Bezel_Language_Spec.md#sec-non-destructive-update-with)) and the cancellation clause of `await for` ([§30.7](../../Bezel_Language_Spec.md#sec-asynchronous-programming-async-iterators)). [§9.5](../../Bezel_Language_Spec.md#sec-non-destructive-update-with)'s tie-break decides every spelling.

- A `with` followed by `(` and `Identifier :=` is the record-update suffix, and binds to the operand. `move r with(X := 1)` is `move (r with(X := 1))`, which moves a record value and is rejected. The diagnostic suggests the replacing form with its replacement in parentheses, `move loc with (e)`.
- In an `await for` header, the `with` after the source is the cancellation clause. A replacing `move` used as the source is written in parentheses: `await for var x in (move _src with fresh) with token do … end;`.
