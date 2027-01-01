# Bezel Guide 1: Memory and Ownership

*A short, example-first guide. Companion to the Bezel Language Specification — re-validated against v0.359, with section numbers as of v0.374.*

Bezel has no garbage collector. Every heap object has exactly one owner, and the owner is responsible for disposing it. The compiler tracks ownership and guarantees that every object is disposed exactly once, so there are no leaks and no double-frees.

The model is affine. If you do not explicitly discharge an owned value, the compiler drops it at the end of its scope and warns that it went unused. The trivial-dispose classes of §2 are the exception: they draw no warning.

A use after disposal is caught at several levels (spec §37.1):

- A borrow that would outlive its local source is rejected at compile time.
- If an explicit disposal always precedes a use of the variable, or of a borrow of its value, the use is a compile error. A use of the variable itself after a disposal on only some paths is a compile error too.
- In the default, checked build, any member access through a disposed reference faults deterministically at run time.

This guide shows the everyday patterns. It does not restate the full rules, which are in spec §36 to §41.

For every class-typed value, the whole model comes down to one question: am I responsible for disposing this, or is someone else? Owned means yes. Borrowed means no.

---

## 1. The two declarations you will actually type

```bezel
using var conn := new Connection("db://localhost");  // owned, disposed at block end
var view := conn.View();                             // borrowed, disposes nothing
```

`using var` is the workhorse. It says: I own this, so dispose it when this block ends. Plain `var` takes whatever ownership the right-hand side produced. Here `View()` returns a borrow, so `view` is a borrow and carries no obligation.

You never declare a local as `owned`. A local's ownership comes from the way it is introduced. The keyword `owned` appears only on declarations of fields, parameters and return types (sections 5–7), where it says what obligation that location holds. The keyword `move` is the action. You write it when you hand an owned value on to something that takes it, either on the right-hand side (`var y := move x;`) or as a call argument (`M(move x)`). The same keyword also takes a value out of a field or slot (`move x.f`, §7). Wherever you see `move`, a named location is being emptied at that point (spec §38.1).

The disposal is automatic and ordered. At the end of the enclosing block, the compiler disposes `using var` values in reverse order of declaration, on the exception path too:

```bezel
method Import(path: string)
  using var file := new FileStream(path, FileMode.Open);  // disposed second
  using var parser := new Parser(file);    // disposed first, even if ReadAll throws
  parser.ReadAll();
end Import;
```

You write no cleanup code. If `ReadAll` throws, both values are disposed, innermost first. If the `Parser` constructor itself throws, `file` is still disposed, and `parser` is not, because it was never bound. A `using var` covers everything bound before the point where the exception was raised.

Notice that nothing above catches anything. Cleanup is not error handling: disposal runs on every exit, so `Import` handles no error and leaks nothing. A `catch` is for deciding what an exception means, at a place that can act on it ([Guide 2](Bezel_Guide_02_Errors_and_Nullability.md)). Cleanup belongs to owners: `using var`, owned fields and destructors. An undo that must run only when the rest of a method fails belongs to `ScopeGuard` (§10). Never write a `catch` or a `finally` where a `using var` fits. `finally` is left for the rare cleanup that is not a resource and has no owner (§10).

---

## 2. The four ways to dispose — and the habit to unlearn

There is really only one disposal mechanism: at the end of a scope, every owned value that is still live is disposed, on the normal path and the exception path alike. Everything else is a specialization of that rule. You will use four spellings:

- `using var x := …` is the default, for a value that lives and dies here.
- A plain `var x := …` is for a value whose ownership will move on: a factory result you return, an accumulator, the best-so-far in a loop.
- `x.Dispose();` is for an early or conditional release inside a longer scope.
- The discard `_ := x;` disposes an unwanted owned value immediately (§9).

They differ only in when disposal happens and whether the compiler nudges you. With a plain `var`, the must-use warning marks any path where the value does not move on, so a leak is never quiet. Spec §37.7 (Choosing a disposal form) and the code-generation reference's §4.2 (Disposal-form menu) tabulate them.

One kind of owned value takes neither discard form: the `Task` family (`Task`, `Task<T>` and `OwningTask<T>`). `_ := SomeAsync();` is a compile error. So is the anonymous binding `using var _ := SomeAsync();`, because nothing can await an unnamed binding, so it is the same abandonment one scope later. Disposing a task abandons a running operation. That is a decision about the operation, not cleanup of a value, so the language makes you say which decision you mean. `Task.FireAndForget(SomeAsync())` lets the task run to completion and logs any exception it raises. A named `using var t := SomeAsync();` drops it, unsupervised, at scope end (spec §17.13; stdlib §6.7). Every other owned value takes all four spellings.

That brings us to the habit to unlearn. In other languages, a trailing `foo.Dispose()` at the end of a block is the anti-pattern that `using` blocks exist to kill, because a thrown exception skips the call. In Bezel the unwinding edge always disposes live owned values, so a trailing `Dispose()` is exception-safe by construction. It never means cleanup plumbing, only "release this early". Auto-drop is the safety net under all four forms. You choose when a disposal happens and how loudly it is announced, never whether it happens. Loudness matters because disposing a resource is an effect: a file closes, a lock releases, a subscription unhooks. The spellings show where effects fire, and the must-use warning fires exactly where no spelling says so.

Some classes have nothing to dispose. A class is trivial-dispose when it has no destructor, no `owned` field of a non-trivial-dispose type, no field of a move-only value type (an owning inline array or an owning choice), and a trivial-dispose base. Its disposal runs no user code, so the compiler drops the ceremony: no `using var` is owed and no must-use warning fires. The exemption covers ceremony only, never lifetime. The compiler still tracks the instance: it has one owner, it is freed at that owner's release point, and every borrow rule in §3 applies to it (spec §37.8). The everyday case is an accumulator, `var sb := new StringBuilder(); … return sb.ToString();`, with no `using var` and no warning. Spec §37.8 and the code-generation reference's §4.1 and §4.5 explain where the exemption reaches, why the classification is part of a public class's contract, and why handing a fresh trivial-dispose value to a borrowing collection is still rejected.

---

## 3. Borrowing: the default for "just let me use it"

A method that only uses an object should borrow it, not own it. Borrowing is simply the absence of `owned`:

```bezel
method PrintSummary(account: BankAccount)        // borrows account
  Console.WriteLine(account.Balance.ToString());
end PrintSummary;                                // disposes nothing
```

The caller keeps ownership. `PrintSummary` cannot dispose `account` and cannot return it. It can store a reference in a plain, non-owned field (the back-reference pattern of §5), but it cannot take ownership. This is the common case: most methods borrow.

A stored reference is not proved safe, though. That the target outlives the holder is your promise, not something the compiler checks; §5 explains the trade, its run-time backstop, and `scoped`, the spelling the compiler checks statically. The promise does not cover a record or enum value stored in an `Object`- or interface-typed field or collection. Such a value is boxed, a box is runtime-managed, and the field or slot that refers to it keeps it alive (spec §37.8). Work to shrink this trust surface, through derived retention, weak references over owned objects and a strict mode, is ongoing: see the research notes [trust admissions by kind](research/trust-admissions-by-kind/README.md) and [the trust-report review](research/trust-report-review/REVIEW.md), and the open work package [#7509](https://github.com/s8lap/bezel-lang/issues/7509).

A borrow is valid only while its source stays alive. The compiler enforces this, so you cannot return a borrow that outlives what it points into:

```bezel
method Leak(): View
  using var c := new Connection("...");
  return c.View();        // ERROR: borrow of c, but c is disposed at block end
end Leak;
```

There are two fixes: return an owned value instead (§6), or let the caller, who owns the source, take the borrow itself. A method whose return type is a plain class type like `View` can hand out a borrow only of a source that every caller can re-establish. That means its receiver, or for an extension method the receiver parameter. So it cannot return a view of a borrowed parameter either (spec §39.1, Borrow lifetime rules).

Dispose a source after the last use of its borrows. Disposing a source early while a borrow of it exists is allowed: the `Dispose()` call is visible where it stands, and the disposed flag guards every later use. But if the disposal always precedes a use of the borrow, the compiler rejects that use (spec §39.3):

```bezel
var c := new Connection("...");
var v := c.View();
c.Dispose();
v.Show();               // ERROR: the disposal of `c` precedes this use of `v` on every path
```

Move the `Dispose()` after the last use of `v`, or make `c` a `using var` and drop the call. The same error applies to a use of `c` itself after `c.Dispose()`. Only a disposal the compiler cannot prove is left to run time, such as one in a single branch of an `if`, or one at the end of a loop body before the next iteration's use. There, a use through the borrow raises `DisposedAccessException` in the default, checked build.

---

## 4. How an expression's ownership is decided

You rarely think about this, but it is worth seeing once. The form of the right-hand side decides its ownership:

```bezel
using var a := new Buffer();          // new T(...)            -> owned
var b := source.OpenBuffer();         // returns owned Buffer   -> owned
var c := source.Buffer;               // field / property read  -> borrowed (source: source)
var d := registry.Find("key");        // returns Buffer (no owned) -> borrowed
var t := source.PrefetchAsync();      // returns Task<Buffer>  -> owned (task calls mint)
var q := xs.Where(p);                 // returns a lazy query  -> owned (calls mint)
var parts := line.Split(':');         // returns owned Array<string> -> owned (trivial-dispose: no ceremony, §2)
var e := move holder.slot with fresh; // takes the field's value, stores `fresh` in its place -> owned (§7)
```

The rule of thumb: `new`, and any method whose return type says `owned`, give you an owned value, which you must discharge. A plain field read is a borrow, and so is a plain (non-`owned`) return from an instance method, outside the mint-announcing families described below. You must not discharge a borrow. Three refinements cover the rest:

- A static method's unmarked class-typed return lends from its arguments: the result of `static method Longer(a: Item, b: Item): Item` borrows from both `a` and `b`. A static method that creates an object says `owned`, and one with no argument to lend from must say it. So a static signature always tells you whether you own the result.
- A call whose declared return type is mint-announcing is owned whatever the callee. The mint-announcing types are `Task`, `Task<T>` and `OwningTask<T>`, the iterable and enumerator interfaces, and lazy queries. Such calls mint a fresh frame, so no marker is needed. A stored task or collection view is exposed as a property instead, and reading a property is a borrow.
- A generic call returning bare `T` at a class or interface type argument, like `Math.Max(a, b)` over two class-typed values, is a borrow of its arguments.

`Split` is the producer people miss. Its result is owned, a fresh array rather than a borrow of the string, but `Array<T>` is trivial-dispose, so no ceremony is owed (§2). It also keeps every segment, empty ones included: `"a::b".Split(':')` is `["a", "", "b"]`. A tokenizer filters explicitly: `line.Split(':').Where(lambda(w) => w.Length > 0)` (stdlib §9.6).

When in doubt, the spec's producers table (§36.4) is exhaustive.

---

## 5. Owning fields: objects that hold other objects

A field marked `owned` belongs exclusively to its containing object and is disposed automatically with it:

```bezel
class BankAccount(owner: Customer)
  private owned _transactions: Array<Transaction> := new Array<Transaction>();
  private owned _cache: TransactionCache? := null;   // nullable owned
  private _owner: Customer := owner;                  // back-reference, NOT owned
end BankAccount;
```

There are three things to copy from this example. First, resources you create and control are `owned`. `_transactions` is disposed when the `BankAccount` is disposed, and no destructor is needed for that. Second, back-references are not `owned`. `_owner` points up to something that should outlive this object. This object did not create it and must not dispose it, and marking it `owned` would be a double-free waiting to happen. Third, a class whose only resources are `owned` fields needs no destructor. The compiler-generated cleanup disposes them in reverse declaration order. It null-checks a nullable field first, and a null field disposes nothing. Write a destructor only for native or foreign resources.

`owned` applies only to fields of class or interface type, or of a bare type parameter. `string` and function-typed fields are runtime-managed and cannot be `owned`; the compiler will tell you.

The compiler admits `_owner` above because it comes from a constructor parameter, and that is all it checks. A borrow of a local may never be stored in a field, because the local dies at scope end and the object outlives it. A borrow of a plain parameter or of `this` may be stored (spec §39.1). Whether the `Customer` really outlives the `BankAccount` is your promise, not the compiler's proof. It is a recorded trust clause (spec Appendix F.1, kernel K4.3). Checked mode's disposed flag backs it up (K4.1): if the guess is wrong, the default, checked build raises `DisposedAccessException` when the reference is used (spec §37.1), and only a build that explicitly selects unchecked disposal has undefined behavior. That is the right trade for most back-references, and this guide's examples make it. To see every place you make it, build with the compiler's `--report-trust-admissions` switch (spec §39.5). Each such store then draws a warning that names the source you are trusting and the static spellings that would replace the trust.

When you want the compiler to prove the lifetime instead, mark the parameter `scoped`, and mark the argument too:

```bezel
class Statement
  private _account: BankAccount;                       // a plain field, exactly as before
  public constructor(scoped account: BankAccount)
    _account := account;                               // OK: a plain field of the object being built
  end constructor;
  public method Print()
    Console.WriteLine(_account.Balance.ToString());
  end Print;
end Statement;

method PrintStatement(customer: Customer)
  using var acct := new BankAccount(customer);         // the source: declared BEFORE the holder
  using var stmt := new Statement(scoped acct);        // the marker at the call site, too (spec §22.3)
  stmt.Print();
end PrintStatement;                                    // stmt disposed first, then acct: the order the proof relies on
```

Three facts together make this static. The source must be declared before the holder. The source is frozen while the holder lives: no `move`, no reassignment, no `acct.Dispose()`. And locals are disposed in reverse declaration order. So `acct` provably outlives `stmt`, including `stmt`'s destructor. Spec §40.1 calls this bound fully static for the source's life.

The bound covers `acct` itself, not the objects its fields point at. Such a field can still be overwritten while `stmt` lives (though a value that `stmt` was given a borrow of may not be sent away in the same method, spec §39.2), so a borrow read out of it is checked at run time in the checked build, like every field borrow. One such case is caught at compile time. A local copy of a field (`var b := _w;`) is rejected at its use if the field was reassigned or explicitly disposed before the use, in the same straight run of code, with no call in between that could have moved the value out (spec §39.3, Use after a dominating field write). The same holds for a copy of that copy, and for a borrow whose value you moved into a local that has since been disposed or gone out of scope (Use after a certain end). Use the copy first, or take the value out with `move _w with …`.

The `scoped` keyword changes nothing about the field. It is the same plain back-reference, and storing a plain (non-`scoped`) parameter the way `BankAccount` does stays legal under the trust regime. A source that is itself a plain parameter of the enclosing method needs no freeze, because it already outlives every local.

The shortest spelling of the same holder is a primary constructor: `class Statement(scoped account: BankAccount) … end Statement;`. If the body reads `account`, the compiler synthesizes the plain back-reference field for it. The call site, the `using var` holder, the freeze and the disposal order stay exactly as above (spec §22.10).

The compiler rejects three shapes, each with a simple remedy (spec §40.1):

- `new Statement(scoped new BankAccount(customer))`: a fresh temporary dies at the end of the statement. Bind it to a `using var` first.
- `var stmt := new Statement(scoped acct)`: the holder must be a `using var` local (or `this`), so that the compiler has a lifetime to bound by. A plain `var` holder admits no borrow argument at all.
- Inside `Statement`, the scoped parameter may be stored in a plain field of `this` or forwarded to another `scoped` parameter on `this`. It may never be returned or stored in another object.

Reach for `scoped` on holders that are built and discarded next to their source: readers, cursors, views, guards. When the holder will outlive the scope it was built in, the freeze would have to outlive that scope too. Keep the plain form there and let checked mode back it up.

---

## 6. Returning ownership: factory and transfer methods

If a method creates something the caller must own, say so with an `owned` return type:

```bezel
method CloneBuffer(): owned Buffer
  var fresh := new Buffer();   // owned, because `new` produces an owned value
  fresh.CopyFrom(_source);
  return fresh;                // the owned value reaches the `owned` return: done
end CloneBuffer;
```

Note that this is plain `var`, not `using var`: the compiler tracks ownership on the value however the local is declared. An owned value should reach a discharge point before the method ends: an `owned` field, a `using var`, an `owned` parameter, an `owned` return, an explicit `.Dispose()`, or the discard `_ := …`. If it reaches none, it is dropped at scope end and the compiler warns (§2). (To transfer a named owned local into another local or a `using var`, you write the marker, `:= move x`; see §8.) Here, `return fresh` under the `owned` return type is the discharge point. Nothing is disposed. Ownership passes to the caller, who writes:

```bezel
using var s := factory.CloneBuffer();   // caller now owns it, disposes it
```

Why not `using var` in the factory? Because `using var` means scope-pinned: the value is disposed at this block's end and can never be moved out. `using var fresh := new Buffer(); … return fresh;` is a compile error ("cannot move out of `using var`"; spec §38.1). The factory idiom is plain `var`, and it is already exception-safe: if `CopyFrom` throws, the compiler disposes `fresh` during unwinding (spec §37.5), and a normal path that drops it draws the must-use warning (§2). So choose by intent: `using var` when the value should live and die in this scope, plain `var` when ownership will move on.

An `owned` return is the one legal way to transfer an owned value out to the caller. A method may also hand out a borrow of an owned field: returning a bare read of the field through a non-`owned` return type borrows the field (spec §37.3). The caller may read it but may not dispose it, store it as owned, or use it past the receiver's lifetime; the field's owner still disposes it. A dedicated borrowing view works the same way. To give the caller ownership, `move` the field out through an `owned` return type (§7):

```bezel
method GetTransactions(): Array<Transaction>
  return _transactions;       // OK: borrows the field. The caller may read
                              //   it but not dispose or store it as owned.
end GetTransactions;

method TakeTransactions(): owned Array<Transaction>
  return move _transactions with new Array<Transaction>();   // one step: the field holds the fresh array,
                                                             //   the caller owns the taken one (spec §38.4)
end TakeTransactions;
```

Returning a lazy pipeline is fine, as long as it runs over your own inputs. A method may build and return a lazy query, an iterator or a `Task` over its own parameters or receiver, even though the returned frame borrows them: `static method Evens(xs: Array<int>): IEnumerable<int> => xs.Where(IsEven);`. An instance or extension method has the same contract in the same unmarked spelling, because every iterable-family call mints whatever the callee kind; `owned` is admissible as emphasis (spec §36.5). The caller re-establishes the borrow against its own argument and must keep that argument alive while it enumerates, or, for a returned `Task`, until the task settles. The returned task is itself caller-owned (task calls mint), so the caller discharges it like any other owned value.

A pipeline over a fresh value is fine too, because the query takes that value over: `static method Words(path: string): IEnumerable<string> => File.ReadAllLines(path).Where(IsWord);`. Where the elements are objects, such a pipeline may not leave the method, since they may end with the query (spec §39.4).

What you may not return this way is a pipeline over a local created inside the method, because that borrow would dangle. Materialize it instead, but only where materializing actually gives the elements an owner:

- At a borrow-free value element type, return an `owned Array<T>`. A value element that holds a borrow, such as a span or a record over an object, is copied with its borrow, and the copy is checked where it lands, as the local's own `Add` was (spec §9.7).
- At a class or interface element type, `ToArray()` does not help. It returns a borrowing array whose slots still borrow the local's elements, so it dangles exactly as the pipeline did (stdlib §5). Hand the ownership out instead: build the elements into an owning collection and return it, or expose them through an owning enumeration (`IOwningEnumerable<T>`, or `Drain()` where the source is already an owning collection).

---

## 7. `move`: handing an owned field's contents away

To transfer an owned field out of its container, use `move`. A field is never left empty. `move _f with e` stores the owned replacement `e` into the field in the same step that takes the old value (spec §38.4, the replacing `move`). For a nullable owned field you may leave the replacement off, and `move _log` stores `null`:

```bezel
// Field declared nullable, so a bare `move` leaves null behind.
// private owned _log: Logfile?;
method DetachLog(): owned Logfile?
  return move _log;     // _log holds null afterwards
end DetachLog;
```

For a non-nullable field the replacement is required. The compiler evaluates the expression that builds it before the exchange, so a constructor that throws leaves the field exactly as it was:

```bezel
// A non-nullable owned field this time: private owned _log: Logfile;
method Rotate()
  using var old := move _log with new Logfile(NextName());   // take the old log, store the new one, in one step
  old.Flush();
end Rotate;                                                  // old disposed here
```

A borrow you read from the field earlier follows the value to its new holder. It stays usable while the taker keeps the value, and the compiler rejects handing the value on, as an `owned` argument or to another domain, while the borrow is still used (spec §39.2). Read the field again after the `move` to get a borrow of the replacement.

If you forget the replacement on a non-nullable field, you get a compile error that names the fix (`move _log with fresh`, or a `Logfile?` declaration), not a runtime surprise. There is also no "restore before exit" discipline to remember. Nothing is ever empty, so calls, `await`s and early returns after the `move` need no care.

The same form works on an owned field of any object you hold, such as a parameter or a local (`move h.item with fresh`), and `return move h.item with fresh;` is fine whatever `h` is. It also works on owning-collection slots (`move buffer[i]`, spec §41.1). A nullable buffer slot takes a bare `move`, while an `OwningArray<T>` slot needs `with`, or you can use `PopAt`. As the transfer marker, `move` also consumes named bindings (`move x`; §1, §8).

---

## 8. The one rule that will actually trip you: branch joins

This is the most common compile error newcomers hit. If two branches of an `if` leave the same variable in different ownership states, the compiler rejects the merge. One path has a disposal obligation the other does not, and silently dropping it would leak:

```bezel
var x: Buffer;
if useFresh then
  x := new Buffer();              // x is OWNED here
else
  x := registry.Buffer;           // x is BORROWED here
end;
// ERROR at the merge: x is owned on one branch, borrowed on the other
```

The compiler will not guess. You equalize the branches yourself, in one of two ways.

Pattern A makes both branches borrow a source that outlives the `if`. Here is a realistic method. A writer sends bytes either to a caller-supplied stream or, if none is given, to its own file-backed stream held in a field. Whichever is chosen must still be valid after the `if`, where the bytes are actually written.

```bezel
class ResponseWriter
  // Our own file-backed stream, owned for the lifetime of this writer.
  private owned _fallback: FileStream :=
      new FileStream("responses.log", FileMode.Append);

  // `dest` is borrowed: the caller keeps it alive for this call.
  // `_fallback` lives as long as this writer.
  public method Write(dest: Stream?, payload: Array<byte>)
    // Both sides are borrows, so `??` is well-formed (see below).
    var target: Stream := dest ?? _fallback;   // borrows whichever is chosen
    target.Write(payload, 0, payload.Count);
    target.Flush();
  end Write;
end ResponseWriter;
```

`dest ?? _fallback` uses `dest` if the caller supplied one, otherwise our `_fallback` field. Both are borrows of objects that outlive the method, so the result is a borrow and the use after the selection is sound. This is the form you would write in most languages, and here it is legal because the ownership matches.

The explicit `if` is equivalent. Write it when a branch needs more than a single selection, or when you want to document each branch's ownership in a comment:

```bezel
  public method Write(dest: Stream?, payload: Array<byte>)
    var target: Stream;
    if dest <> null then
      target := dest;          // borrows the caller's stream
    else
      target := _fallback;     // borrows our own field
    end;
    // Merge: `target` is a borrow on both branches, and both sources
    // (the caller's `dest`, or our `_fallback` field) outlive this point.
    target.Write(payload, 0, payload.Count);
    target.Flush();
  end Write;
```

Each branch only selects `target`, never binding it to a branch-local, so the borrow's source is still alive at the write after the merge.

The mistake to avoid is creating a short-lived owned stream in a branch and binding `target` to it. Here is the same method written wrongly. It parses and type-checks; only the borrow rule is violated:

```bezel
public method Write(dest: Stream?, payload: Array<byte>)
  var target: Stream;
  if dest <> null then
    target := dest;
  else
    using var probe := new FileStream("tmp", FileMode.Create);
    target := probe;       // probe is disposed at this branch's end...
  end;
  target.Write(payload, 0, payload.Count);   // ...so target dangles here: ERROR
  target.Flush();
end Write;
```

`probe` is disposed when the else-branch closes, so by the post-merge `target.Write(...)` the borrow's source is gone. The compiler reports this early, at `target := probe;`: a borrow may not be assigned to a variable whose scope outlives the borrow's source, and `target` lives for the whole method while `probe` lives only in the else-branch. The diagnostic names `probe` as the source that `target` would outlive. (The mixed owned/borrowed merge at the start of this section is the one reported at the merge point.) If a branch really needs a short-lived owned object, let it finish its work and be disposed inside the branch. Bind the post-merge variable from something longer-lived: a borrowed parameter, a field, or a value the caller owns.

Why not just write `target := dest ?? new FileStream(...)`? Because `dest` is a borrow and `new FileStream(...)` is owned, and `??` cannot produce "a borrow or an owned value, depending on which side ran". That is the rejected mixed-ownership merge again, written as an expression. Bezel makes you resolve the ambiguity that the operator would otherwise hide.

`??` is not broken, though. It is exactly right when both sides share ownership. The common case is a default for a runtime-managed value like `string`, which is never owned, so there is no ambiguity:

```bezel
var displayName: string := user?.Name ?? "Anonymous";   // both sides are string
```

`a ?? b` returns `a` when it is non-null, else `b`. The right side may be `T` or `T?`, and the result is nullable exactly when the right side is: `user?.Name ?? "Anonymous"` is a `string`, while `primary ?? fallback` over two `string?`s stays `string?`. Over a left side declared non-nullable, the right side must still convert to `T` or `T?` and the result is `T`, but the right side never runs, so the compiler warns (spec §7.7; for `??=`, the warning is that the assignment never happens, spec §6.6). The declared type decides: a `string?` that flow narrowing has made non-null draws no warning, and neither does an operand whose type is an unconstrained type parameter.

On ownership, `??` works whenever `a` and `b` agree: two `string`s, two borrows, or two owned values freshly produced in the operands. Two borrows need not share a source, and the result is a borrow you use while both stay live. Two named owned locals as the operands are not consumed. A named owned binding read as an operand is a borrow, so the result is a borrow merge. To coalesce two owned locals into one owned result, use an `if` expression with marked arms, `(if a <> null then move a else move b)`, or an explicit `if`/`else` with `move` transfers (Pattern B below). The marker is never written in a `??` operand (spec §36.4). So `??` is rejected only when its two sides disagree on ownership, which is the single rule this section is about. The `?.` (null-conditional) operator follows the same principle.

`??=` (assign-if-null) is an assignment, so its right side behaves like the right side of `:=`. `_cache ??= fresh;` stores the owned local `fresh` into the `owned` field `_cache` if that is null, without a marker. Whether the store happens is known only at run time, so you may not read `fresh` afterwards. It is disposed at the end of its scope if it was not stored (spec §7.7).

You can also fix the method without a field. All you need is for the owned fallback to be live at the point of use, so stop trying to make one `target` span the merge, and put the write inside the block where the fallback is in scope:

```bezel
public method Write(dest: Stream?, payload: Array<byte>)
  if dest <> null then
    dest.Write(payload, 0, payload.Count);   // borrow; caller still owns dest
    dest.Flush();
  else
    using var fallback := new FileStream("tmp", FileMode.Create);
    fallback.Write(payload, 0, payload.Count);
    fallback.Flush();
  end;   // fallback disposed here, on the only path where it exists
end Write;
```

With no merged `target` variable, there is no mixed-ownership merge to reject. The owned fallback is created and disposed entirely within the branch that needs it: it is opened only when `dest` was not supplied, and disposed exactly once.

If the post-merge logic is substantial and you do not want to duplicate it, move it into a helper that takes the destination as a borrowed parameter, and call the helper from each branch:

```bezel
public method Write(dest: Stream?, payload: Array<byte>)
  if dest <> null then
    Emit(dest, payload);                       // borrows the caller's stream
  else
    using var fallback := new FileStream("tmp", FileMode.Create);
    Emit(fallback, payload);                    // borrows the local fallback
  end;
end Write;

private method Emit(sink: Stream, payload: Array<byte>)
  sink.Write(payload, 0, payload.Count);
  sink.Flush();
end Emit;
```

`Emit` borrows `sink`, so it works the same whether the caller passes a borrowed parameter or a local `using var`. This is the idiomatic shape: the shared logic takes a borrow, and each call site supplies a destination whose lifetime it controls, instead of smuggling the ownership question through a merge or a `??`.

Pattern B makes both branches owned. When both possibilities are owned values of the same type, the `if` expression, `(if condition then trueValue else falseValue)`, is the idiomatic form and reads best:

```bezel
using var x := (if useFresh then new Buffer() else source.CloneBuffer());
x.Process();
// CloneBuffer returns `owned Buffer`, so both arms are owned Buffer and the
// expression is owned. `using var` discharges it at scope end.
```

This works because both arms are fresh owned producers: an `if` expression, like `??`, is well-formed only when its arms agree on ownership. Named owned locals behave as they do with `??`. Written as unmarked arms, they make the expression a borrow merge, and at a `using var` that is a compile error, because the declaration would say neither that it adopts the selected local nor that it views it (spec §37.4). To coalesce them into one owned result, mark the arms, as in `using var best := (if a.Score() > b.Score() then move a else move b);`, where each local is consumed only on the path that selects it. Or use the statement form below.

The statement form is equivalent, and you fall back to it when a branch needs more than one expression. It is an `if … then … else … end;` statement, not the expression above, so declare the variable first and assign it in each branch:

```bezel
var x: Buffer;
if useFresh then
  x := new Buffer();              // owned
else
  x := source.CloneBuffer();      // returns owned Buffer: also owned
end;
// x is owned on both branches, so the merge is fine.
// An owned var still carries the disposal obligation. Discharge it by
// binding it into a using var, returning it under an owned return type,
// or storing it into an owned field:
using var adopted := move x;      // adopt for scoped disposal (transfer marker)
adopted.Process();
```

Pick Pattern A when the value is short-lived and you only need to read it. Pick Pattern B when the value must outlive the `if`. An owned `var` that is not yet under a `using var` is still tracked, and one that is neither disposed nor transferred draws the must-use warning (§2). The mixed-ownership merge itself remains a hard error, and its message names the variable and the disagreeing branches.

---

## 9. More rules you'll meet: draining, yielding, discarding, capturing

A few everyday situations follow directly from the model, and each needs one habit.

The first is draining an owning collection. `Drain()` hands you owned elements, one per iteration. Adopt each one into a `using var` on the first line of the loop body:

```bezel
for var conn in pool.Drain() do
  using var c := move conn;       // adopt: disposed at end of this iteration
  c.Send(heartbeat);
end;
```

If you forget the adoption, the loop variable is dropped at the end of each iteration, and a per-iteration must-use warning points you at the missing `using var … := move …` line. A plain `for … in pool do …` without `Drain()` yields borrows, and the pool keeps its elements.

Yielding an owned local takes the same shape: adopt the named owned value, then yield it.

```bezel
using var l := move line;         // warning-free at the producer
yield return l;
```

In a borrowing iterator the bare `yield return line;` also compiles, because it re-borrows the value that lives in the frame, but it leaves the must-use warning on `line`. Both spellings give the element to the enumerator's frame, so a consumer's class-element terminal accessor (`First()`, `Last()` and so on) over such an iterator draws its own warning (Guide 5 §6; spec §29.11). In an owning iterator, the bare yield instead consumes `line`. The owning return type is the announcement (a marker-free position, spec §38.1), so no marker is needed.

An `owned` parameter of an iterator or async method is also adopted on entry. The frame disposes it at teardown, but at a non-trivial-dispose type the must-use warning still fires at the parameter. Writing `using var r := move reader;` on the first line declares the intent and silences the warning.

Consuming a `choice` outcome follows the same idea: match the fresh call and adopt the payload. A `case` directly over a call that returns an owning `choice` (spec §35) is an owning match. The selected arm's `owned` payload binding is yours, and the adopt idiom applies inside the arm. A `case` over a named binding, by contrast, only borrows. To consume a named binding, write `case move outcome of …`, the same marker as for every other transfer:

```bezel
case Connect(host) of                 // fresh call: owning match
  Ok(var c) => do
    using var conn := move c;         // adopt; disposed at block end
    conn.Send(payload);
  end,
  Error(var m) => Log(m)
end;
```

Finally, a callee may want to keep your lambda. A plain function-typed parameter is call-bounded: the callee may invoke it or pass it on, but may not store it, whether in a field, in a collection that outlives the call, or inside a returned closure. If you try, the diagnostic reads: parameter `cb` is call-bounded; declare it `scoped` to store it. The reason is that a closure is only valid as long as whatever it captured, and a plain signature says nothing about that. A `scoped` parameter does say it: I will keep this for as long as the object that stores it lives (spec §40.1):

```bezel
class Timer
  private scoped _onTick: (() -> ())?;               // a scoped field: this class may invoke, overwrite or clear it, never read it out
  public method OnTick(scoped handler: () -> ())
    _onTick := handler;                               // OK: a scoped field of the object being subscribed to
  end OnTick;
  public method Tick()
    _onTick?();                                       // invoke if set (spec §7.6): a mutable field never narrows
  end Tick;
end Timer;

using var conn := new Connection("...");             // the captured source: declared BEFORE the timer
using var timer := new Timer();
timer.OnTick(lambda() => conn.Send(heartbeat));      // bounding object: timer, the receiver
timer.Tick();
// conn is frozen while timer lives: no move, no reassignment, no conn.Dispose()
```

The admission is the one §5 states for a stored borrow, with the lambda's captures in place of the argument. The object that stores the callback must be a `using var` local (or `this`). Every captured class-typed source must be declared before it, and so must the source of every borrow carried by a captured span or borrow-bearing record. Those sources are frozen until the object is disposed. Swap the two `using var` lines above and the compiler rejects the `OnTick` call, naming `conn`. Bind the timer with a plain `var` and only capture-free lambdas are admitted.

Pass a lambda literal or a method reference, because those are the forms whose captures the compiler can read at the call site. A function-typed local, a plain function-typed parameter, a field read and a call result are not (spec §40.1). On the callee side the rules mirror §5's: store the callback only in a `scoped` field of the same object, or forward it to a `scoped` parameter on `this`. Never return it, bind it to a local, or store it in another object. A method that returns an `owned` handle, such as a `Subscribe` of your own, is stricter, because a caller may bound its captures by the handle or by your object. It may only return the forward, `=> _changed.Subscribe(h)`, and never keep `h` in a field of its own, not even with `_changed += h` (spec §40.1, *The callee's bound*). One obligation stays yours: if your class hands the callback to anything that could fire it after the class is disposed, such as a worker or a registry, sever that link at disposal. The stdlib's `EventSource` does so in its destructor.

You have already met this shape in the standard library. `IEvent<T>.Subscribe(scoped handler)` returns an owned `Subscription`, so `using var sub := button.Clicked.Subscribe(lambda(e) => …)` bounds the handler by `sub` (stdlib §6.5). `TaskScope.Spawn(scoped body)` bounds child captures by the scope (Guide 4 §4). And `ScopeGuard`'s constructor parameter is `scoped`, which is why its captures freeze (§10).

Three more rules round out the section. First, the discard `_ := x;` disposes `x` now and ends the binding; it is a marker-free consume. Afterward the compiler treats `x` exactly as after an explicit `.Dispose()`. A read that the discard always precedes, of `x` or of a borrow of its value, is a compile error (spec §39.3; §3). A second `_ := x;` does nothing and draws a warning. A read after a conditional discard, where one branch consumed `x` and another still owns it, is a compile error at the merge (Guide 2 §6).

Second, a closure may read a captured owned value but may never dispose it, reassign it or move it out. Nor may it store an owned value in any captured local: return the value instead. A callback that must consume a value takes an `owned` parameter, and a callee that must keep a callback declares the parameter `scoped` (above).

Third, `Dispose()` needs a receiver you own. Disposing a borrowed parameter, `this` or a borrowed element is always a compile error, because the owner disposes it. If a collection's elements are yours to dispose, say so in the type. An owning-family collection disposes its elements when it is disposed, and for selective cleanup you take elements out first (`Drain()`, `Pop*`, `move coll[i]`) into bindings you own.

---

## 10. Cleanup that must not run on the success path: `ScopeGuard`

Scope-end cleanup is automatic and needs no ceremony; owned locals and `using var` provide it (§2). What has no automatic form is undoing a side effect only if the rest of the method fails. A side effect is not a value and has no owner: a registration made, shared state changed, a handle given to a foreign library, a transaction begun. On success you keep it, and on failure you undo it. `finally` runs on both paths, so the undo needs a flag. This is correct, it composes, and it is what everyone writes:

```bezel
var committed := false;
try
  Register(id);
  DoWork();
  committed := true;
finally
  if not committed then
    Unregister(id);
  end;
end;
```

It also costs four extra lines and a mutable boolean at every site, and the `:= true` has to sit at exactly the right statement. A misplaced one is a bug you cannot see on the success path. `ScopeGuard` (stdlib §2.21) packages that flag. The method is the same, but the commit point becomes a call the reader can see. The compiler does not implement `ScopeGuard` yet ([#4669](https://github.com/s8lap/bezel-lang/issues/4669)); until it does, the flag form above is the spelling that compiles.

```bezel
Register(id);
using var g := new ScopeGuard(lambda() => Unregister(id));
DoWork();
g.Dismiss();             // success: keep the registration
```

The undo is the same `Unregister(id)` call the flag version put in its `finally`. `Unregister` returns unit, so the lambda is `() -> ()` by construction. On any throwing edge, disposing the guard runs the undo, since a `using var` covers every exit (§2). `Dismiss()` disarms the guard, and dismissing twice does nothing.

The `scoped` constructor parameter is what lets the guard store your lambda (§9; spec §40.1). That admission has a price you should know before it bites: the locals your lambda captures are frozen while the guard is live, so they may not be moved from, reassigned or disposed. As a result, the shape that builds a guard, commits, and then hands the resource out does not compile as written:

```bezel
public method Open(): owned Session
  var conn := Connect();
  using var g := new ScopeGuard(lambda() => conn.Rollback());
  Configure(conn);
  g.Dismiss();
  return conn;             // ERROR: conn is frozen while g is live (spec §40.1)
end Open;
```

The remedy is a `do … end` block, which exists to bound a local's lifetime more tightly than the method (spec §21.6). End the guard's scope first, then transfer:

```bezel
public method Open(): owned Session
  var conn := Connect();
  do
    using var g := new ScopeGuard(lambda() => conn.Rollback());
    Configure(conn);
    g.Dismiss();
  end;                     // g's scope ends; the freeze on conn lifts
  return conn;
end Open;
```

The freeze is what makes the capture sound: it prevents a stored callback from observing a moved-from or disposed source. There are two other idiomatic remedies. You can express the action as a method reference on `this`, `new ScopeGuard(this.RollbackPending)`, which captures the receiver and leaves locals unfrozen. Or you can keep the resource in a field and let the lambda read the field when it runs, `lambda() => _conn.Rollback()`, where the freeze does not reach. That trades the static bound for spec §39.1's field-held residual-trust regime, with checked disposal (spec §37.1) as the backstop. Copying the field into a local first does not help: the guard then holds that value, and handing it on is an error until the guard's scope ends.

Do not reach for `ScopeGuard` when the thing to undo is a value. A value has an owner, and the owner's disposal is the answer. `ScopeGuard` is for effects: registrations, foreign handles, transactions, counters. An effect undone on every exit, success included, such as ending a batch or restoring a flag, needs no flag and no guard to dismiss. Use a small class whose destructor ends it, held in a `using var` (Guide 2 §6's `BatchScope`), or, for a one-off not worth a type, `try … finally`.

If you come from a language with `defer` or `errdefer`, you may wonder where the keyword went. The value half is redundant under this guide's model, and the failure half would need an "are we unwinding?" primitive that Bezel deliberately lacks. Rationale §17.11 records the decision, its grounds and the bar for reopening it.

---

## 11. Quick reference

| You want to… | Write |
|---|---|
| Create something and clean it up here | `using var x := new T(...);` |
| Use something you don't own | take it as a plain (non-`owned`) parameter |
| Hold a resource inside an object | `private owned _f: T := ...;` |
| Point back at something that outlives you | `private _f: T := ...;` (no `owned`). The outliving is your promise, backed by checked mode (§5) |
| Point back at something that outlives you, compiler-proved | `constructor(scoped p: T) _f := p; end constructor;` and `new X(scoped p)`. The holder is a `using var`, and `p` is declared before it and frozen while it lives (§5) |
| Let a callee keep your lambda | declare the parameter `scoped`, store it in a `scoped` field; call it with a lambda literal (§9) |
| Hand a new object to the caller | return type `: owned T`, `return x;` |
| Hand an owned local to a method that takes it | `M(move x)` (marker required) |
| Take over an owned local or parameter for scope-end disposal | `using var y := move x;`. The unmarked `using var y := x;` over an owned `x` is an error. To look at `x` without taking it, write `var y := x;` or `const y := x;` |
| Move an owned field's contents out | `move _f with fresh`, or a bare `move _f` on a nullable field, which leaves `null` |
| Dispose an unwanted owned value now | `_ := x;` (or `x.Dispose();` for an early release); never on a `Task`-family value (§2) |
| Make a resource-free helper (no destructor, no `owned` fields of non-trivial-dispose type, no owning inline-array or owning-choice fields) | just `new` it: it is trivial-dispose, so no `using var` is needed (§2) |
| Drain an owning collection | `for var e in coll.Drain() do using var x := move e; … end;` |
| Merge branches with mixed ownership | equalize first (Pattern A or B, §8) |

Three habits cover almost everything. Reach for `using var` by default. Mark container-held resources `owned` and leave back-references plain. And when the compiler rejects a branch join, equalize the branches rather than fighting it, because the rejection is almost always finding a real leak. Everything else (the explicit `.Dispose()`, the discard, the `move` transfer marker) only chooses when a disposal happens. Auto-drop guarantees that it always does.
