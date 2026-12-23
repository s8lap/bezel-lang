# Second sample for proposal 0225: chapter 38 with every sentence kept

*Not normative. The same text as [the rewritten sample](chapter-38.md), but only moved and split: §28.3.7, §28.8, §28.7 and §28.8.1 of spec v0.372, with new headings and paragraph breaks. A script has confirmed that the words are the same and in the same order within each section. Section numbers in the text are still today's.*

## 38. Moving and replacing

### 38.1 Move semantics for owned locals

Reading an owned local `x` in one of the [consume table](../../Bezel_Language_Spec.md#sec-consume-table)'s positions transfers ownership out of `x`: afterward `x` is in the table's post-state — moved-from at the transfer rows (it may not be read again until reassigned, and it has no disposal obligation), explicitly-disposed at row K3.9. Reading an owned local in a borrowing position leaves `x` unchanged, and an unmarked read of a named owned binding in a local binding/assignment position is a borrow — the aliasing idiom `var b := a;` never silently consumes `a` ([K3.13](../../Bezel_Language_Spec.md#sec-kernel-k3)).

Where the transfer is spelled and where it is marker-free is the table's Spelling column, stated once there: the marker at the call site — `M(move x)` ([§22.3](../../Bezel_Language_Spec.md#sec-parameter-modifiers)) — and in local binding and assignment positions — `var y := move x;`, `y := move x;`, `using var y := move x;` ([§28.10](../../Bezel_Language_Spec.md#sec-using-var) adoption); no marker at the marker-free positions — an `owned` field or owning-collection slot, `return` under an `owned` return type or an unmarked mint-announcing return type ([K3.2](../../Bezel_Language_Spec.md#sec-kernel-k3)), or a user-declared `set(owned)` property or indexer ([§23.3](../../Bezel_Language_Spec.md#sec-block-form-properties): `cache.Current := c;` consumes without a call-site marker, exactly as at the stdlib owning-collection indexer-set, whose setters are themselves declared `set(owned)`) — and none anywhere for a fresh producer (no live binding is invalidated).

Three spelling errors follow, mirroring the call-site marker's rules: the marker on a borrow or fresh-producer right-hand side; a marked reassignment into a borrowed-state LHS (the state-match rule above); and the marker at a marker-free position — `return move x;` under an `owned` return, `throw move x`, `_ := move x;`, an owned-field or `set(owned)` store spelled `sink._f := move x;`, a Pattern B `await move t` ([§30.5](../../Bezel_Language_Spec.md#sec-result-lifetime-and-task-disposal)), an owning iterator's `yield return move x;` — one spelling per site: the announcement is the spelling there, and the diagnostic names it.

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

A fresh declaration (`var y := move x;`, `using var y := move x;`), an uninitialized LHS (`var y: Res; … y := move x;`), or a polymorphic-null LHS (`var best: Res? := null; … best := move cur;` — the null-literal producers row) adopts owned state from the marked transfer, exactly as it would from a fresh producer — the last two by the adoption clause of *Ownership state of locals*, which an unclassified LHS (`var o: Object := 7; … o := move c;`) takes as well.

The marked assignment form is what makes the loop-accumulator pattern expressible — keep the best, dispose the rest:

```bezel
var best: Res? := null;
for var i in 0..<count do
    var cur := new Res(i);
    if best = null or cur.Score() > best!.Score() then
        best := move cur;          // transfer; the displaced best is disposed (§28.7)
    else
        cur.Dispose();             // or let cur auto-drop with the must-use warning
    end;
    // after the if: cur is moved-from on the taken path, disposed on the other —
    // the §28.3 join rules (maybe-consumed) forbid reading it; scope-end disposal is per-path.
end;
// best: owned; discharge or auto-drop per the standard rules.
```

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

A `using var` is owned but is additionally bound to its scope: it cannot be moved out of, only borrowed from (axiom [A5](../../Bezel_Language_Spec.md#sec-axiom-register)). A value that must be transferred out is introduced as a non-`using var` owned local instead.

### 38.2 Captured owned bindings

**Captured owned bindings (derives: [K2](../../Bezel_Language_Spec.md#sec-kernel-k2) + [K5.5](../../Bezel_Language_Spec.md#sec-kernel-k5)).**

Inside a closure, a captured owned binding — an owned local or `owned` parameter of the enclosing body — is uniformly in borrow state: reads borrow (the producers rows above), and assignment to it, a marked transfer from it, an explicit `Dispose()` or discard of it, and every other owned-consuming use of it are compile errors — a closure cannot consume, reassign, or dispose a captured owned binding (a closure-side consume would be a kill no body-local liveness can see — K5.5's decidability bound; the move-only closure rule of [§28.9](../../Bezel_Language_Spec.md#sec-runtime-managed-types), "the closure does not own the array", is the same principle).

The reference form is no exception: `d.Dispose` over a captured owned `d` is [§27.6](../../Bezel_Language_Spec.md#sec-method-references)'s formation error, as it is over every receiver.

An owned local is, for this rule, one that its declaring body gives an owned value anywhere: by its initializer, by any assignment (*Adoption* above), as an `out owned` recipient, as an owned iteration variable ([§29.2](../../Bezel_Language_Spec.md#sec-desugaring-of-for)), or as an owning-match arm binding ([§35.5](../../Bezel_Language_Spec.md#sec-owning-match)), whether before or after the closure is formed.

The closure can run at any point after its formation, so the test does not follow the flow. Inside the closure, a `ref` or `out` argument that names the binding counts as an assignment to it.

A closure creates no obligation in a captured local either. Inside a closure, storing an owned value — any owned production (*Producers* above), a marked transfer, an `out owned` result — in a captured local or parameter is a compile error whatever the local's state: the obligation would arise where no body-local liveness can see it, as the consume above would end one.

```bezel
var o: Object? := 1;
var f := lambda() => do o := 4; end;         // ERROR: the body makes `o` owned below
o := new Item();

var last: Item? := null;
var g := lambda() => do last := new Item(); end;   // ERROR: a closure cannot give `last` an owned value
var h := lambda() => do last := cached; end;       // OK: a borrow; `last` carries `cached`'s sources
```

The remedy is to return the value from the closure under an `owned` return type and store it in the declaring body.

- Where the callback's type returns nothing, store it in an `owned` field of a captured object instead: a second run then disposes the first value on overwrite ([§28.7](../../Bezel_Language_Spec.md#sec-reassigning-owned-fields)).

Every other assignment to a captured local is unaffected ([§27.5](../../Bezel_Language_Spec.md#sec-closures)): at a local its declaring body never makes owned, a closure may store a value, a runtime-managed value, `null` or a borrow, whose sources the captured local then carries (*Borrow lifetime rules* below, provenance clause 1).

- A callback that must genuinely consume a value takes an `owned` parameter and is invoked with the value transferred from outside ([§28.9](../../Bezel_Language_Spec.md#sec-runtime-managed-types)).

### 38.3 Ownership transfer

`owned` may appear on a parameter or return type to mark ownership transfer across method boundaries. When a parameter is `owned`, the caller relinquishes ownership and may not use the argument after the call ([K3.3](../../Bezel_Language_Spec.md#sec-kernel-k3)); when a return type is `owned`, the caller receives ownership and is responsible for disposal ([K3.2](../../Bezel_Language_Spec.md#sec-kernel-k3)).

```bezel
public method TakeOwnership(owned resource: Stream)
  _resource := resource;     // moves into owned field; the previous
                             // _resource is disposed by the assignment (§28.7)
end TakeOwnership;

public static method NewBuffer(size: int): owned Array<byte>
  return new Array<byte>(size, 0);   // sized ctor (stdlib §4.4); owned by virtue of new, returned as owned
end NewBuffer;
```

The owned-field assignment in `TakeOwnership` drop-on-overwrites the displaced value ([§28.7](../../Bezel_Language_Spec.md#sec-reassigning-owned-fields)): a replacement method needs no explicit dispose-first step — the assignment alone suffices:

```bezel
public method ReplaceResource(owned resource: Stream)
  _resource := resource;   // previous _resource disposed here, implicitly (§28.7)
end ReplaceResource;
```

Moving an owned field's contents out of the field uses the `move` expression form ([§28.8.1](../../Bezel_Language_Spec.md#sec-the-move-expression); [K9.1](../../Bezel_Language_Spec.md#sec-kernel-k9)–[K9.2](../../Bezel_Language_Spec.md#sec-kernel-k9): the replacing `move` stores a replacement in the step that takes, so the field is never left empty). The pattern for "atomically take this field's contents and return them as owned" is:

```bezel
public method ReplaceAndReturn(): owned Stream
  return move _resource with new FileStream(_path, FileMode.Open);   // one step: store the fresh stream, yield the old
end ReplaceAndReturn;
```

A `new` expression produces an owned value ([K1.5](../../Bezel_Language_Spec.md#sec-kernel-k1)). Its result either reaches an owned location (`owned` field, `using var`, `owned` parameter, `owned` return) or is explicitly disposed within the same method, or — if bound to a plain `var` that is neither moved nor disposed — is auto-dropped at the end of its scope with the plain-`var` must-use warning ([K3.14](../../Bezel_Language_Spec.md#sec-kernel-k3); [§28.3](../../Bezel_Language_Spec.md#sec-owned-local-discharge-requirement)). The obligation is satisfied on every path; the warning, not a hard error, marks an implicit drop.

Implicit boxing ([§8.6](../../Bezel_Language_Spec.md#sec-boxing)) is not subject to this rule. When a value type is boxed to be used where `Object` or an interface is expected, the boxed wrapper is a runtime-managed value ([§28.9](../../Bezel_Language_Spec.md#sec-runtime-managed-types); [K1.6](../../Bezel_Language_Spec.md#sec-kernel-k1)), not an owned `new`-result. The boxing itself is not a `new` expression and produces no disposal obligation; `Console.WriteLine(42)` does not need to discharge anything.

### 38.4 Reassigning owned fields and locals — drop-on-overwrite

**Assignment to an owned field or owned local disposes the displaced value (derives: [K3.11](../../Bezel_Language_Spec.md#sec-kernel-k3)).**

The right-hand side is evaluated first; then, if the previous value is live (non-null — and, for a binding, not moved-from), it is disposed; then the new value is stored. The disposal is null-guarded and dynamically dispatched, exactly the machinery scope-end disposal already uses.

A null location, or a moved-from binding, therefore stores without disposal — and the replacing `move` ([§28.8.1](../../Bezel_Language_Spec.md#sec-the-replacing-move)) is not an overwrite at all: its exchange displaces nothing that is disposed — and with overwrite covered, the [§28.3](../../Bezel_Language_Spec.md#sec-local-variables-ownership-and-borrows) claim — every owned value is disposed exactly once on every path — holds without qualification.

Both move-only value kinds ([§15.3](../../Bezel_Language_Spec.md#sec-move-only-value-types)) take this rule at whole-value reassignment: an owning-classified choice as a single value ([§35.4](../../Bezel_Language_Spec.md#sec-choice-classification) — it has no partial states), and an owning inline array per live slot, in reverse slot order — [§15.3](../../Bezel_Language_Spec.md#sec-move-only-value-types)'s Whole-value reassignment rule is the definition site for the per-slot details, the moved-from-slot accounting and the local self-assignment no-op included.

The one overwrite location outside this rule is unchanged in kind, not a carve on it: an admitted mutable static never takes drop-on-overwrite — [§22.13](../../Bezel_Language_Spec.md#sec-static-initialization-order)'s static-overwrite posture; a fresh owned value stored into one is discharged into process lifetime, so no admitted mutable static holds a referent under a disposal obligation ([§22.12](../../Bezel_Language_Spec.md#sec-static-members) rule 2's *Ownership* bullet).

Scope: every owned location ([K3.11](../../Bezel_Language_Spec.md#sec-kernel-k3)) — an `owned` field, an `owned` parameter, a plain-`var` owned local, an `out owned` callee slot ([§22.4](../../Bezel_Language_Spec.md#sec-inline-out-declarations)), and an owning-collection or owning-inline-array slot ([§28.11](../../Bezel_Language_Spec.md#sec-collection-element-ownership), [§15.1.1](../../Bezel_Language_Spec.md#sec-owning-inline-arrays)) — and, for whole-value reassignment, a move-only value local or instance field; `using var` locals are not reassignable at all ([§28.10](../../Bezel_Language_Spec.md#sec-using-var)).

```bezel
public method Resize(newSize: int)
  _buffer := new Array<byte>(newSize, 0);   // sized ctor (stdlib §4.4); previous _buffer disposed here, implicitly
end Resize;
```

An explicit `field.Dispose();` before the assignment remains legal and behavior-preserving — `Dispose` is idempotent ([§28.2](../../Bezel_Language_Spec.md#sec-the-idisposable-contract)), so the implicit disposal of an already-disposed value is a no-op — and the store is the disposed block's release point, where [§28.2](../../Bezel_Language_Spec.md#sec-checked-disposal)'s compiler-inserted free reclaims it; an explicitly-disposed owned local that is reassigned takes the same free at the store ([§28.3](../../Bezel_Language_Spec.md#sec-ownership-state-of-locals) State match on reassignment).

**Overwrite while borrowed.** Reassigning a plain-`var` owned local while a live local borrow of its current value exists is rejected by the consume-site freeze ([K5.2](../../Bezel_Language_Spec.md#sec-kernel-k5); [§28.3](../../Bezel_Language_Spec.md#sec-consume-site-freeze)) — the implicit disposal would silently invalidate the borrow.

A local whose value was already killed — explicitly disposed or discarded, or moved from — is outside the freeze: its reassignment disposes nothing ([K5.2](../../Bezel_Language_Spec.md#sec-kernel-k5)), and a borrow that survived the earlier kill still names the value that kill took, not the new one — a use of it that an explicit disposal dominates being [§28.2](../../Bezel_Language_Spec.md#sec-checked-disposal)'s compile error (*Use after a dominating explicit disposal*).

Reassigning an owned field or collection slot is not statically frozen ([K5.6](../../Bezel_Language_Spec.md#sec-kernel-k5); the consume table's frozen column, [§28.3](../../Bezel_Language_Spec.md#sec-consume-table)); a borrow of the displaced value is invalidated at the overwrite, caught as `DisposedAccessException` in checked disposal mode and undefined unchecked — the same runtime-checked posture as explicit `Dispose()` (rationale [§5.1](../../Bezel_Design_Rationale.md#sec-owned-not-borrows)).

**Ordering and exceptions.** A throwing RHS leaves the field/local untouched and still-owned ([K9.5](../../Bezel_Language_Spec.md#sec-kernel-k9); it is disposed later by the normal unwinding rules): the implicit path has no exception-unsafe window, unlike the manual dispose-then-assign pattern's hazard of a disposed field holding a dangling reference while the constructor throws.

Disposers themselves are still expected not to throw ([§28.4](../../Bezel_Language_Spec.md#sec-the-destructor)); a throwing disposer during overwrite propagates after the store is abandoned, leaving the new value an unbound owned temporary disposed by [§28.3](../../Bezel_Language_Spec.md#sec-unbound-owned-temporaries)'s unbound-temporary rule — on this exception edge, during the unwind.

The abandoned store abandons the reclamation with it. The location keeps the displaced value, now logically disposed with its flag set — a non-nullable location is never emptied ([K9.2](../../Bezel_Language_Spec.md#sec-kernel-k9)), and the block is not freed, since the store that would have been its release point did not complete ([§28.2](../../Bezel_Language_Spec.md#sec-checked-disposal)'s compiler-inserted free) — and a binding so overwritten stays owned.

The value is then what an explicitly disposed field or slot is ([§28.6](../../Bezel_Language_Spec.md#sec-who-may-dispose)): the holder keeps its reference and its obligation, a later read of it is [K4.1](../../Bezel_Language_Spec.md#sec-kernel-k4)'s backstop (`DisposedAccessException` in checked disposal mode, undefined unchecked), and the location's next release point — the containing object's cascade, the scope end, the collection's cascade or removing operation, or the next overwrite — issues [§28.2](../../Bezel_Language_Spec.md#sec-the-idisposable-contract)'s no-op `Dispose()` and frees the block, once.

For the owning inline array the composition is stated rather than derived: the per-slot pass is a multi-value cleanup in [§28.4](../../Bezel_Language_Spec.md#sec-the-destructor)'s sense — a slot disposer that throws does not stop the pass, the remaining live slots are still disposed, and a later throw supersedes an earlier one under [§31.2](../../Bezel_Language_Spec.md#sec-try-catch-finally)'s ordinary rule — after which the store is abandoned exactly as above: the RHS value (its own slots intact) is the unbound owned temporary the unwind disposes, and every slot the pass disposed keeps its logically disposed object — an owning choice's payloads likewise ([§35.4](../../Bezel_Language_Spec.md#sec-choice-classification)) — so [§15.1.1](../../Bezel_Language_Spec.md#sec-owning-inline-arrays)'s slot invariant holds unchanged, each such slot is live by [§15.3](../../Bezel_Language_Spec.md#sec-move-only-value-types)'s test, and the array's next release point — its scope end, its holder's teardown, or a later whole-value reassignment whose pass meets the set flag — frees each slot object exactly once, as on the normal edge.

### 38.5 The `move` expression

`move x.f` is the one owned read of an owned field ([K9.1](../../Bezel_Language_Spec.md#sec-kernel-k9)): it transfers the field's current value to the read site and, in the same step, stores a replacement into the field — the replacing `move`, below.

`move coll[i]` is the analogous form for an owned-element collection slot ([§28.11](../../Bezel_Language_Spec.md#sec-collections-do-not-own-elements)); the rules below are written for the field case and apply to the collection-slot case with "field" read as "slot."

The identifier-operand form `move x` — `x` a named local binding, an `owned` parameter, or the bare in-scope spelling of an `owned` field of the enclosing instance (`move _resource`, which is `move this._resource`, a field form) — is the same verb at a named operand: [K3.4](../../Bezel_Language_Spec.md#sec-kernel-k3)'s marked transfer (*Move semantics for owned locals*, [§28.3](../../Bezel_Language_Spec.md#sec-move-semantics-for-owned-locals)).

Its admitted positions — with each consume position's marker spelling and freeze status — are the consume table's rows ([§28.3](../../Bezel_Language_Spec.md#sec-consume-table)); elsewhere it is rejected (axiom [A7](../../Bezel_Language_Spec.md#sec-axiom-register)), as it is at marker-free positions (positions whose target or keyword already announces the consume, [§28.3](../../Bezel_Language_Spec.md#sec-move-semantics-for-owned-locals)).

A moved-from binding is unreadable until reassigned; a field or slot is never left in that state ([K9.2](../../Bezel_Language_Spec.md#sec-kernel-k9)). Static fields are not eligible ([K9.4](../../Bezel_Language_Spec.md#sec-kernel-k9)).

No other operand is admitted ([A.7](../../Bezel_Language_Spec.md#sec-expressions)): a fresh producer (a `new` expression, a call returning `owned T`, an owned operator result) needs no marker anywhere ([K3.13](../../Bezel_Language_Spec.md#sec-kernel-k3)) and takes none, so `move (new Cell(1))` is a compile error at every position, an `owned` argument and an owned-slot store alike; the remedy is to drop the `move`.

#### The replacing `move`

`move loc with e` — `loc` an owned field `x.f` or an owning slot `coll[i]`, `e` an expression — evaluates `loc`'s receiver and index, then `e`, and then, in one step with no intermediate state, stores `e`'s value into the location and yields the location's previous value, owned.

The replacement `e` is an owned value for the location's declared type: a fresh producer, a `move` result, a named owned binding — the position is marker-free, as every store into an owned location is ([K3.1](../../Bezel_Language_Spec.md#sec-kernel-k3): the binding is left moved-from, and the freeze applies) — or `null` where the location's declared type is nullable; a borrow is rejected, as it is at any store into an owned location ([§28.6](../../Bezel_Language_Spec.md#sec-leak-prevention)), and so is a `using var` (axiom [A5](../../Bezel_Language_Spec.md#sec-axiom-register)).

Where the location's declared type is nullable — read as declared: `T?`, a nullable slot type, and not a bare type parameter `T`, whatever its substitution — the `with` clause may be omitted: `move x.f` stores `null`.

Where it is not, the clause is required; its absence is a compile error naming the two remedies — `move x.f with fresh`, or a nullable declaration — and, at an `OwningArray<T>` or `OwningDictionary<K, V>` slot, the `PopAt`/`PopValue` forms ([§28.11](../../Bezel_Language_Spec.md#sec-move-on-a-collection-slot)); in a destructor body, at a field the destructor's class declares, the error names the field's explicit `Dispose()` as well (*Constructors and destructors* below).

The rule has no exemption: a destructor body takes its own object's fields under it as any other body does ([K9.3](../../Bezel_Language_Spec.md#sec-kernel-k9)).

The receiver, the index and the replacement are evaluated in that order ([K9.5](../../Bezel_Language_Spec.md#sec-kernel-k9)'s RHS-first order); the receiver and the index are operands of the `move`, evaluated before `e` and used at the exchange, so a consume of the holder binding inside `e` is frozen as at a call's receiver ([K5](../../Bezel_Language_Spec.md#sec-kernel-k5) clause 5).

The checks that read the location's current state — an owning indexer's bounds and key checks, and `!`'s null test (`move x.f!`, `move x.f! with e`, [§17.8](../../Bezel_Language_Spec.md#sec-the-null-forgiving-operator)) — run when `e` has been evaluated, immediately before the exchange, so nothing `e` does (a call that resizes the collection or empties the field, a suspension at an `await`) can invalidate them.

An exception raised while evaluating the receiver, the index or the replacement, or by one of those checks — an out-of-range index, a `KeyNotFoundException` at an absent dictionary key, `NullReferenceException` under `!` at a location holding `null`, a throwing constructor in `e` — leaves the location unchanged; a replacement already produced is an unbound owned temporary disposed by the unwind ([§28.3](../../Bezel_Language_Spec.md#sec-unbound-owned-temporaries)).

The exchange itself runs no user code and disposes nothing: the displaced value leaves as the result, so no destructor runs and the store is not a drop-on-overwrite ([§28.7](../../Bezel_Language_Spec.md#sec-reassigning-owned-fields)).

The result's static type is the location's declared type, its nullability stripped under `!`.

The result is owned and is discharged under [§28.3](../../Bezel_Language_Spec.md#sec-local-variables-ownership-and-borrows) like any other owned value: bound (`var old := move _r with fresh;`, `using var old := move _r;`), passed to an `owned` parameter (`Take(move _r with fresh)`), returned under an `owned` return (`return move _r with fresh;`), or left as an unbound temporary disposed at its full expression's end.

No location ever holds a hole ([K9.2](../../Bezel_Language_Spec.md#sec-kernel-k9)). A non-nullable owned field or slot holds a live value at every instant and a nullable one holds a live value or `null`; the moved-from state is a state of bindings only ([K1](../../Bezel_Language_Spec.md#sec-kernel-k1)).

Nothing therefore needs restoring after a `move`, no exit path carries an obligation, and no code — a callee, a continuation after an `await`, a constructor body, a destructor run at a scope end, an alias of the holder — can observe the location between the take and the store, because there is no between; the `move` may sit anywhere in a body, before or after a call, across an `await`, inside a `try`.

A nullable location a bare take leaves holding `null` is an ordinary null field: its holder's cascade disposes nothing through it, and a later read reads `null`.

A borrow of the displaced value taken before the exchange follows it to the taker: the `move` itself is not frozen, and a later transfer by the taker is, while the borrow lives ([§28.3.9](../../Bezel_Language_Spec.md#sec-field-paths) *Field paths*).

For a value taken out of a collection slot, and where the body does not show the take, the posture of every slot overwrite applies ([K5.6](../../Bezel_Language_Spec.md#sec-kernel-k5); the domain clause, [K4.3](../../Bezel_Language_Spec.md#sec-kernel-k4); [K4.1](../../Bezel_Language_Spec.md#sec-kernel-k4)'s backstop in checked mode).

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

A non-nullable field taken without a replacement is rejected at the `move`:

```bezel
public method Wrong(): owned Stream
  return move _resource;          // ERROR: `_resource` is non-nullable — write `move _resource with fresh`,
end Wrong;                        //        or declare it `Stream?`
```

The receiver `x` in `move x.f` is any object expression — `this`, a parameter, a local holder, an element borrow (`move pool[i].Child with fresh`) — whose field `f` is `owned` and accessible at the site ([§13](../../Bezel_Language_Spec.md#sec-visibility)), a borrowed parameter included, as v0.332 ruled for the take ([#5695](https://github.com/s8lap/bezel-lang/issues/5695)); the holder keeps its invariant whatever the receiver's own classification, and the taker owns what left. A `move` through a binding that is moved-from or explicitly disposed is a read of that binding and is rejected or warned as any read is ([§28.3](../../Bezel_Language_Spec.md#sec-ownership-state-of-locals), [§28.2](../../Bezel_Language_Spec.md#sec-checked-disposal)).

#### Constructors and destructors

Both bodies are [K9.3](../../Bezel_Language_Spec.md#sec-kernel-k9)'s cases. Inside a constructor body, the field has no value to move until it has been assigned: a `move x.f` before the field's first assignment is a definite-assignment violation, the same rule as for any other read of an unassigned non-nullable slot ([§7.9](../../Bezel_Language_Spec.md#sec-definite-assignment-for-non-nullable-fields)). After the first assignment, the replacing `move` is admitted as in any other body.

Inside a destructor body, the fields of the object being torn down are owned locations like any other: `move x.f with e` exchanges, `move x.f` at a nullable field stores `null`, and a non-nullable field is not taken bare — the compile error names, beside the two remedies above, the field's explicit `Dispose()` where the destructor's class declares the field.

A destructor that wants the value of a field its class declares released before the rest of its body runs disposes it in place — `_resource.Dispose();`, [§28.6](../../Bezel_Language_Spec.md#sec-who-may-dispose)'s early release point (an inherited field is a borrow receiver there, its declaring class's to dispose), after which the field holds its logically disposed value and the cascade's own call ([§28.4](../../Bezel_Language_Spec.md#sec-the-destructor) step 2) is [§28.2](../../Bezel_Language_Spec.md#sec-the-idisposable-contract)'s no-op; one that must hand the value onward declares the field nullable, or exchanges it.

The cascade therefore meets live values and nulls only, at every level of the hierarchy, whatever a derived class's destructor did first ([§28.4](../../Bezel_Language_Spec.md#sec-the-destructor)'s subclass-to-base order), and a base destructor's read of a `protected` field it declares meets a live value, `null` at a nullable field, or a value an explicit `Dispose()` left logically disposed ([K4.1](../../Bezel_Language_Spec.md#sec-kernel-k4)'s backstop) — never an empty non-nullable field.

A field of another object, and an owning slot, take the same rules in a destructor body as elsewhere.

#### Interaction with parameter passing

`move x.f with e` produces an owned value and is type-suitable as the argument to an `owned` parameter; the exchange completes during argument evaluation, before the call is entered, so the field holds its replacement on the call's normal edge and on its exception edge alike:

```bezel
public method TransferToHelper()
  TakeOwnership(move _resource with new FileStream(_path, FileMode.Open));   // owned argument; the field is never empty
end TransferToHelper;
```

#### The `with` clause beside the other two uses of `with`

`with` is also the record-update suffix ([§9.5](../../Bezel_Language_Spec.md#sec-non-destructive-update-with)) and the cancellation clause of `await for` ([§30.7](../../Bezel_Language_Spec.md#sec-asynchronous-programming-async-iterators)); [§9.5](../../Bezel_Language_Spec.md#sec-non-destructive-update-with)'s tie-break decides every spelling.

- A `with` followed by `(` and `Identifier :=` is the record-update suffix and binds to the operand: `move r with(X := 1)` is `move (r with(X := 1))`, a `move` of a record value, rejected by this section's operand rule, the diagnostic naming the replacing form with its replacement parenthesized, `move loc with (e)`.

- In an `await for` header the `with` after the source expression is the cancellation clause, so a replacing `move` used as the source is parenthesized: `await for var x in (move _src with fresh) with token do … end;`.

**A raise from the consuming call does not hand the obligation back.** The transfer of an `owned` argument completes when the call is entered: the argument expression's evaluation leaves a named operand moved-from ([K1](../../Bezel_Language_Spec.md#sec-kernel-k1)'s state 3, this section's identifier-operand form), and the callee's `owned` parameter is the value's new holder ([§28.3](../../Bezel_Language_Spec.md#sec-consume-table)'s row K3.3 — post-state moved-from, disposal moment “the callee's”).

If the call then raises — from the callee's body, or from a constructor's field initializers or body ([§22.9](../../Bezel_Language_Spec.md#sec-owned-fields-and-exception-safety)) — the caller's binding is moved-from on the exception edge exactly as on the normal one, and the value is discharged on the callee's side: as an undischarged `owned` parameter by [§28.3](../../Bezel_Language_Spec.md#sec-owned-local-discharge-requirement)'s exception-path discharge, or, once it has reached an `owned` field, by [§22.9](../../Bezel_Language_Spec.md#sec-owned-fields-and-exception-safety)'s construction unwinding.

Nothing leaks, and a `catch` arm may not dispose the argument a second time — the binding is unreadable there, as after any move.

The boundary's other side is [§28.3](../../Bezel_Language_Spec.md#sec-unbound-owned-temporaries)'s unbound-temporary rule: where the raise happens before the call is entered — a later argument's evaluation throwing — the already-produced temporary (a `move` result included, its named operand already moved-from) has not transferred and is disposed by the caller's unwinding pass.

One owner at every instant, on both edges (Appendix [C.3](../../Bezel_Language_Spec.md#sec-appendix-c)). A callee that must not take ownership on its failing paths announces that in its signature — a plain (borrowing) parameter, or a verdict-returning shape — rather than leaving the caller to recover a value the raise has not returned.
