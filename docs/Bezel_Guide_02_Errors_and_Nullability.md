# Bezel Guide 2: Errors and Nullability

*For programmers who already know `T?`, `?.`, `??` and `try`/`catch` from C#, Kotlin or Swift. It covers only what Bezel does differently. Companion to the Bezel Language Specification, re-validated against v0.361.*

Bezel reports what went wrong by one rule, stdlib §1's failure-signal rule: **the form follows how the caller consumes the outcome.**

| The caller… | The operation offers | § |
|---|---|---|
| branches on an expected absence (no entry under the key, text that may not parse) | the non-throwing form: `…OrNull` returning `T?`, or `Try…(out x): bool` | 2 |
| branches on an error it decodes, whose payload is a plain value | `Result<T, E>` or a domain `choice` | 3 |
| does not branch: the condition is handled where the program can act, usually a boundary (a request loop, a job runner, `Main`, a supervisor) | the throwing form, a typed exception | 4 |
| must guarantee a precondition | a contract, `requires(...)`; a broken one is a bug, raised as `ContractViolationException` and fixed, not handled (Guide 6 §2) | — |

So most code returns a value or lets an exception pass through, and `catch` lives where the program can act. Two ownership rules break habits from garbage-collected languages: **a caught exception is a borrow** (§5), and **cleanup is not error handling** (§6).

---

## 1. Nullability: what differs

A plain type is non-nullable, and `T?` is nullable. `?.`, `??`, `??=` and the null-forgiving `!` behave as you expect; `!` raises `NullReferenceException` when it is wrong. These are the differences.

**`??` over a non-nullable operand warns.** The right operand is still type-checked, as if the left were nullable, and then the compiler tells you it never runs. The declared type decides, not the flow: `maybe ?? "x"` stays silent even where `maybe` is narrowed. A type-parameter operand counts as possibly null unless its constraints exclude null (`notnull`, `value`, `class` or a type bound; spec §7.7).

```bezel
var name: string := "Alice";
var shown := name ?? "Anonymous";  // warning: the right operand is never evaluated
name ??= "Bob";                    // warning: the assignment never happens
```

**Narrowing is by flow on locals, non-`ref` parameters and `readonly` fields.** It never applies to a mutable field, a property or a `ref` parameter, which a call, a closure or a continuation at an `await` could rewrite between the check and the use. Copy the value to a local and test that. A `readonly` field narrows like a local (one field off a tracked root: `this._f`, `TypeName._s`, `v._f`), except inside the declaring type's constructors and initializers (spec §7.4).

```bezel
var local := _field;               // a mutable field: copy it first
if local <> null then
  Use(local);                      // narrowed
end;
```

**A mutably captured local loses its narrowing** at the next call, function-value invocation or `await`. That is a local assigned, or passed by `ref`/`out`, inside any lambda in the method; the same copy-to-a-local remedy applies.

**Operators work through a narrowing.** An operator that a nullable operand would reject is admitted on a narrowed one, and a compound assignment keeps the narrowing standing:

```bezel
var n: int? := counts.GetOrNull(key);
if n <> null then
  n += 1;                          // admitted, and n stays narrowed
  Report(n);
end;
```

Outside a narrowing, `n += 1` is a compile error whose diagnostic names the three remedies: narrow first, `n := (n ?? 0) + 1;`, or `n := n! + 1;` (spec §6.6, §7.11).

---

## 2. Expected absence: `…OrNull` and `Try`

When the caller branches on whether a value is there, absence is a value, not a throw. Every stdlib `Parse` has a `ParseOrNull` returning null exactly where `Parse` would throw, and the dictionaries have `GetOrNull`, so one `??` covers every failure:

```bezel
var port     := int.ParseOrNull(raw) ?? 8080;
var greeting := config.GetOrNull("greeting") ?? "hello";
```

`T?` cannot tell "absent" from "present and null" (a dictionary whose value type is nullable, say). Use `ContainsKey` or the `Try` form there (stdlib §1, §4.8).

**Where the library has no non-throwing form,** that is a library gap ([#8516](https://github.com/s8lap/bezel-lang/issues/8516)), not a licence for a broad `catch`. Opening a file is one: there is no `OpenOrNull`. Don't test `File.Exists` first, because the file can vanish in between. Write the missing form once, catching the one class that means "not there":

```bezel
import System.IO;

method OpenSettingsOrNull(path: string): owned FileStream?
  try
    return new FileStream(path, FileMode.Open, FileAccess.Read);
  catch
    FileNotFoundException => return null;    // expected here: no settings file yet
  end;
end OpenSettingsOrNull;

method LoadSettings(path: string): Settings
  using var fs := OpenSettingsOrNull(path);
  if fs = null then
    return Settings.Defaults();
  end;
  return Settings.Read(fs);                  // narrowed; disposed on every exit
end LoadSettings;
```

A missing directory or a refused permission is not "no settings yet", so it propagates. The compiler does not raise these classes yet: a failed open yields a null handle ([#2286](https://github.com/s8lap/bezel-lang/issues/2286)), and `File.ReadAllText` of a missing file returns `""` ([#7057](https://github.com/s8lap/bezel-lang/issues/7057)). Write the arm anyway, as the spec requires.

**The `Try` form** fits when the value is owned. It returns `bool`, hands the value out through `out owned`, and states with `when true` that a `true` return means the value is non-null:

```bezel
private owned _cache: OwningDictionary<string, Connection>;

method TryPopCached(name: string, out owned conn: Connection? when true): bool
  if not _cache.ContainsKey(name) then
    conn := null;                  // every out path assigns (throw paths exempt)
    return false;
  end;
  conn := _cache.PopValue(name);   // takes ownership out of the cache
  return true;
end TryPopCached;

if pool.TryPopCached("primary", out using var c) then
  UseConnection(c);                // owned, and narrowed by `when true`
end;                               // c disposed at the end of the enclosing block
```

- **The name says whether you owe a disposal.** `Get`/`Peek` borrow and leave the entry; `Pop`/`Drain` remove it and transfer. A pair that differs only in ownership is never an overload pair, so the owning form gets its own name (spec §22.6, stdlib §1).
- **`out using var`** binds an owned, scope-disposed local, so a successful call cannot leak. Its scope is the enclosing block, not the `if`. It is accepted only against `out owned`.
- **Plain `out var`** adopts what the signature announces. Against `out owned`, it gives you an owned local that you discharge yourself.
- **Without `when true`** the `bool` alone does not narrow, and you would write `c!`.

---

## 3. Errors the caller branches on: `Result<T, E>` and choices

When the caller needs to know which error, a `choice` names every outcome and carries each one's data. `Result<T, E>` (stdlib §2.20) is the ready-made one, and a domain choice with named cases (`Fetched`/`NotModified`/`Failed`) is often better. A `case` over it needs no `_` arm (spec §19.6). In expression position a missing case draws a warning, so adding an outcome flags every such consumer.

```bezel
public method ParsePort(text: string): Result<int, string>
  if not int.TryParse(text, out var value) then
    return Error($"not a number: {text}");    // a bare case name: the declared
  end;                                        //   return type supplies the choice
  if value < 1 or value > 65535 then
    return Error($"out of range: {value}");
  end;
  return Ok(value);
end ParsePort;

case ParsePort(arg) of
  Ok(var p)    => Listen(p),
  Error(var m) => Console.WriteLine($"bad port: {m}")
end;
```

A bare case name (`Ok(value)`) constructs the declared result type's case in a `return`, an expression body, or a lambda with a return-type ascription (spec §35.3). `Result<int, string>.Ok(value)` works everywhere.

For value payloads, `UnwrapOr`, `Map`, `MapError` and `AndThen` fold and chain without a `case`:

```bezel
var port  := ParsePort(raw).UnwrapOr(8080);
var label := ParsePort(raw).Map(lambda(p) => $"listening on {p}").UnwrapOr($"bad port: {raw}");

public method WellKnownPort(text: string): Result<int, string>
  return ParsePort(text).AndThen(lambda(n): Result<int, string> => do
    if n > 1023 then return Error($"not a well-known port: {n}"); end;
    return Ok(n);
  end);
end WellKnownPort;
```

Two things to know:

- **Combinator arguments are eager.** They are evaluated before the call, so `.UnwrapOr($"bad port: {raw}")` builds the string on the `Ok` path too. `??` is the lazy one, and there is no `UnwrapOrElse`. Where the fallback is costly, compute it in the `Error` arm of a `case`.
- **An owning `Result`** (`Result<Connection, string>`) has no combinators, deliberately. Extracting it consumes it, which is the owning match's job (Guide 1 §9).

Choose a choice over an exception by where the error is consumed and whether its payload can be a plain value, never by how much information it carries.

---

## 4. The throwing form

Most code never catches. An exception propagates, disposing owned values on the way (§6), until it reaches code that can act. Arms are patterns with an optional `when` guard, tried top to bottom, and an arm for a class matches its subclasses. The habits that change are how many arms you write and what they answer.

**A boundary names what it can answer:**

```bezel
method Serve(request: Request): Response
  try
    return Dispatch(request);
  catch
    OperationCanceledException => throw,     // never answered: let it through
    var e: FormatException => do             // bad client input: expected here
      return Response.BadRequest(e.Message);
    end,
    var f: IFailure => do                    // the environment or an upstream peer
      return Response.BadGateway(f.Message);
    end,
    var ex: Exception => do                  // this loop must keep serving
      ReportBug(ex);
      return Response.InternalError();
    end
  end;
end Serve;
```

- **Name the types, and let the rest propagate.** An unmatched exception keeps going, and `catch` has no exhaustiveness check. So an arm that only re-raises, `Exception => throw` at the end, does nothing; leave it out. The one arm whose only job is to re-raise is the cancellation arm above a catch-all.
- **A catch-all belongs only at a boundary,** with `OperationCanceledException => throw` before it. Most boundaries need none: an uncaught exception ends the program with its report (spec §33.3).
- **Never catch a bug to carry on.** An `InvalidOperationException`, an `ArgumentException`, or the `NullReferenceException` of a wrong `!` is your program breaking a guarantee it owed. If you expected the condition at the call, use the non-throwing form (§2) or test first. Otherwise let it reach the boundary that reports it.

**`IFailure` says the outside world disagreed.** It marks the `IOException` family, `TimeoutException`, `ChannelClosedException`, `ChannelFullException` and `DomainFailedException`. An unmarked class makes no statement: a `FormatException` may be a user's typo or a bug in your own constant. `OperationCanceledException` is never taken by an `IFailure` arm. Keep three things apart: the class says who could have caused it, the call says whether you expected it, and the handler decides what happens next (spec §31.4, stdlib §1).

An `IFailure` binding is an `Exception` inside the arm (spec §31.2.1), so `f.Message` reads directly. The compiler still types it as `IFailure` ([#8415](https://github.com/s8lap/bezel-lang/issues/8415)); until that is fixed, write `(f as Exception)!.Message`. `DomainFailedException` does not resolve yet ([#8442](https://github.com/s8lap/bezel-lang/issues/8442)).

**Mark your own class** when its condition is the outside world's, or when your boundary's `IFailure` arm should take it:

```bezel
public class ConfigFileError(message: string): Exception(message), IFailure
end ConfigFileError;
```

Any base except `OperationCanceledException` may carry the marker, and a class deriving from a marked one is marked already. When you wrap, wrap a marked exception in a marked class, and let one you cannot vouch for propagate as it is.

**Throwing.** `throw new ArgumentException("Amount must be positive.", nameof(amount));`. Inside an arm, `throw;` re-raises with the original stack trace. Where a correct caller always guarantees the condition, write `requires(amount > 0m)` instead (Guide 6 §2). `ArgumentException` and `InvalidOperationException` are for checks no contract can state.

**Fatal conditions.** Stack overflow and out-of-memory terminate the process. No arm matches `StackOverflowException`, and there is no `OutOfMemoryException`.

**Across `await` and domains** the same arms work:
- A faulted task re-raises at its `await`. `Task.WhenAll` re-raises the first failing input's exception, in input order, and `TaskScope` re-raises one child's exception, never an aggregate.
- A domain join raises `DomainFaultedException`, or `DomainFailedException` when the original's class was `IFailure`-marked. A cancelled child domain joins as a plain `DomainFaultedException`, not as cancellation (stdlib §6.8).

Guide 4 teaches the concurrency side.

---

## 5. A caught exception is a borrow

The runtime owns a caught exception and disposes it when the arm completes. `ex` is a borrow for the arm's body: you may read it and pass it to calls, but you may not store it in an `owned` field, return it as `owned`, or capture it in a closure that outlives the arm.

```bezel
private _lastErrorText: string?;

method Handle()
  try
    Risky();
  catch
    var ex: FormatException => do
      _lastErrorText := ex.Message;          // a string: fine to keep
      Log($"{ex}\n{ex.StackTrace}");         // ToString(): type, message, both chains
    end
  end;
end Handle;
```

Copy out what you need: `ex.Message`, `ex.StackTrace`, or `ex.ToString()`, which renders the type name, the message, `CauseChain` and `SupersededChain` without the stack trace (spec §31.4). The rule is uniform, so a `catch` never has to ask whether an exception owns something.

The same holds inside exceptions you throw: don't put a borrow of a local in an exception's field. The unwind disposes the local before the handler runs, and in the checked build the handler's access faults as `DisposedAccessException`. That is why `new Exception(msg, cause)` snapshots the cause rather than pointing at it.

---

## 6. Cleanup is not error handling

Every owned local and `owned` parameter is disposed on every exit, exceptions included, innermost first. `using var` declares intent, not exception safety. What you stop writing is `try`/`finally` cleanup plumbing:

```bezel
method Import(path: string)
  using var fs := new FileStream(path, FileMode.Open);
  using var parser := new Parser(fs);
  parser.ReadAll();                // if this throws, parser then fs are disposed
end Import;
```

- **Cleanup that is an effect** (end a batch, release an external lock, restore global state) gets an owner: a small class whose destructor performs it, bound with `using var`.

  ```bezel
  public class BatchScope
    public constructor()
      Journal.BeginBatch();
    end constructor;

    destructor
      Journal.EndBatch();          // on every exit, exception included
    end destructor;
  end BatchScope;

  method Load(rows: Array<Row>)
    using var batch := new BatchScope();
    for var r in rows do
      Store(r);                    // may throw: the batch still ends
    end;
  end Load;
  ```

- **An undo that must run only on failure** is `ScopeGuard` (stdlib §2.21; Guide 1 §10). Arm it after the effect and `Dismiss()` it on success. The compiler does not have it yet ([#4669](https://github.com/s8lap/bezel-lang/issues/4669)), so until then write the commit-flag `try`/`finally` Guide 1 §10 shows. That, and the rare one-off cleanup that is neither a value nor worth a type, are what `finally` is left for. `return` inside `finally` is a compile error.
- **Half-built state is covered.** A constructor that throws disposes the `owned` fields it already set, and a call whose argument throws disposes the owned temporaries its earlier arguments made.
- **Cleanup that throws during an unwind supersedes the in-flight exception.** The new one propagates. The old one's type, message and stack trace go into the new one's `SupersededChain`, earliest first, and the uncaught report prints it (spec §31.2, §31.4). So the exception you see is the last one thrown, and the first, usually the real one, is in that chain.

Using a value after disposing it is a compile error on a straight line (spec §28.2) and at the merge after a conditional dispose (spec §28.3). Only a borrow of such a value is left to run time, where its use is a deterministic `DisposedAccessException` in the default checked build.

---

## 7. Choosing the form

| Situation | Use |
|---|---|
| A value that may legitimately be absent | `T?` (`ParseOrNull`, `GetOrNull`) with `?.`, `??` or narrowing |
| Absent, and the value would be owned | `bool` + `out owned T? when true`; the caller writes `out using var` |
| An expected absence the library has no form for | a small `…OrNull` helper catching the one class that means "not there"; never an `Exists` test first (#8516) |
| An error decoded at or near the call, with a plain-value payload | `Result<T, E>` or a domain choice; an exhaustive `case`, or the combinators for value payloads |
| A condition handled at a boundary, or a payload that cannot be a plain value | a typed exception, marked `IFailure` when the environment or a peer produced it |
| A boundary | arms for the classes it can answer and an `IFailure` arm; where it must keep running, `OperationCanceledException => throw` first and one `Exception` arm last |
| Code between the operation and the boundary | no `catch`, or arms only for what it can act on |
| A guarantee a correct caller provides | `requires(...)` (Guide 6 §2), never for input from outside the program |
| An argument or state check no contract can state | `ArgumentException` / `InvalidOperationException` |
| Cleanup on every exit | `using var`, or a small class whose destructor does the effect |
| Undo only on failure | `ScopeGuard` (the commit-flag `try`/`finally` until #4669) |
| Exception details past the arm | copy `Message`, `StackTrace` or `ToString()`; never the instance |

Branching program logic on caught exception types at an interior call is the signal that a non-throwing form is missing. Where the library lacks one, that is a gap to report, not a habit to adopt.
