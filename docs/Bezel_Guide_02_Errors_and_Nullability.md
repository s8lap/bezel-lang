# Bezel Guide 2: Errors and Nullability

*This guide assumes you already know `T?`, `?.`, `??` and `try`/`catch` from C#, Kotlin or Swift, and covers only where Bezel differs. Companion to the Bezel Language Specification, re-validated against v0.361.*

How an operation reports what went wrong is decided by one rule, stdlib §1's failure-signal rule: the form follows how the caller will consume the outcome.

| The caller… | The operation offers | § |
|---|---|---|
| branches on an expected absence (no entry under the key, text that may not parse) | the non-throwing form: `…OrNull` returning `T?`, or `Try…(out x): bool` | 2 |
| branches on an error it decodes, whose payload is a plain value | `Result<T, E>` or a domain `choice` | 3 |
| does not branch: the condition is handled where the program can act, usually a boundary (a request loop, a job runner, `Main`, a supervisor) | the throwing form, a typed exception | 4 |
| must guarantee a precondition | a contract, `requires(...)`; a broken one is a bug, raised as `ContractViolationException` and fixed, not handled (Guide 6 §2) | — |

In practice, most code either returns a value or lets an exception pass through it, and `catch` appears only where the program can act. Two ownership rules will break habits from garbage-collected languages: a caught exception is a borrow (§5), and cleanup is not error handling (§6).

---

## 1. Nullability: what differs

Types are non-nullable unless written `T?`, and `?.`, `??`, `??=` and the null-forgiving `!` behave as you would expect (`!` raises `NullReferenceException` when it is wrong). The differences start with `??` over an operand that cannot be null. The compiler still type-checks the right side as if the left were nullable, and then warns that it never runs. It goes by the declared type, not the flow, so `maybe ?? "x"` stays silent even where `maybe` has been narrowed. An operand whose type is a type parameter counts as possibly null unless its constraints rule null out (`notnull`, `value`, `class` or a type bound; spec §7.7).

```bezel
var name: string := "Alice";
var shown := name ?? "Anonymous";  // warning: the right operand is never evaluated
name ??= "Bob";                    // warning: the assignment never happens
```

Flow narrowing applies to locals, non-`ref` parameters and `readonly` fields, and never to a mutable field, a property or a `ref` parameter. Any of those could be rewritten between the check and the use, by a call, a closure or another continuation at an `await`, so copy the value into a local and test the local. A `readonly` field narrows like a local wherever it is one field off a tracked root (`this._f`, `TypeName._s`, `v._f`), except inside the declaring type's own constructors and initializers (spec §7.4).

```bezel
var local := _field;               // a mutable field: copy it first
if local <> null then
  Use(local);                      // narrowed
end;
```

Even a local can lose its narrowing. If any lambda in the method assigns it, or passes it by `ref`/`out`, the narrowing ends at the next call, function-value invocation or `await`, and the remedy is again a plain copy.

Within a narrowing, operators that a nullable operand would reject are admitted, and a compound assignment leaves the narrowing in place:

```bezel
var n: int? := counts.GetOrNull(key);
if n <> null then
  n += 1;                          // admitted, and n stays narrowed
  Report(n);
end;
```

Outside a narrowing, `n += 1` is a compile error, and the diagnostic offers three remedies: narrow first, write `n := (n ?? 0) + 1;`, or write `n := n! + 1;` (spec §6.6, §7.11).

---

## 2. Expected absence: `…OrNull` and `Try`

When the caller is going to branch on whether a value is there, absence is returned as a value rather than thrown. Every stdlib `Parse` has a `ParseOrNull` that returns null exactly where `Parse` would throw, and the dictionaries have `GetOrNull`, so a single `??` covers every way the lookup can fail:

```bezel
var port     := int.ParseOrNull(raw) ?? 8080;
var greeting := config.GetOrNull("greeting") ?? "hello";
```

The one thing `T?` cannot do is tell "absent" from "present and null", as in a dictionary whose value type is itself nullable; use `ContainsKey` or the `Try` form there (stdlib §1, §4.8).

Sometimes the library has no non-throwing form. That is a gap in the library ([#8516](https://github.com/s8lap/bezel-lang/issues/8516)), not a licence for a broad `catch`. Opening a file is the common case, since there is no `OpenOrNull`. Testing `File.Exists` first doesn't help, because the file can vanish in between. Instead, write the missing form once, catching only the class that means "not there":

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

A missing directory or a refused permission doesn't mean "no settings yet", so those still propagate. (The compiler does not raise these classes yet: a failed open yields a null handle, [#2286](https://github.com/s8lap/bezel-lang/issues/2286), and `File.ReadAllText` of a missing file returns `""`, [#7057](https://github.com/s8lap/bezel-lang/issues/7057). Write the arm anyway, as the spec requires.)

When the value is owned, use the `Try` form instead. It returns `bool`, hands the value out through `out owned`, and declares with `when true` that a `true` return means the value is non-null:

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

The name tells the caller whether it now owes a disposal. `Get` and `Peek` borrow and leave the entry in place, while `Pop` and `Drain` remove it and transfer ownership. Two methods that differ only in ownership can never be overloads, so the owning one always gets its own name (spec §22.6, stdlib §1).

At the call site, `out using var` binds an owned local that is disposed at the end of the enclosing block (not just the `if`), so a successful call cannot leak; it is accepted only against an `out owned` parameter. A plain `out var` takes whatever the signature announces, which against `out owned` means an owned local you discharge yourself. And it is `when true` that does the narrowing: without it, the `bool` alone proves nothing and you would write `c!`.

---

## 3. Errors the caller branches on: `Result<T, E>` and choices

When the caller needs to know which error occurred, return a `choice` that names every outcome and carries each one's data. `Result<T, E>` (stdlib §2.20) is the ready-made one, though a domain choice with named cases (`Fetched`, `NotModified`, `Failed`) often reads better. A `case` over a choice needs no `_` arm (spec §19.6), and in expression position a missing case draws a warning, so adding an outcome later flags every consumer that doesn't handle it.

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

The bare case names work wherever the result type is declared: a `return`, an expression body, or a lambda with a return-type ascription (spec §35.3). Elsewhere, write the qualified `Result<int, string>.Ok(value)`.

When both payloads are plain values, `UnwrapOr`, `Map`, `MapError` and `AndThen` fold and chain results without a `case`:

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

Note that combinator arguments are evaluated eagerly, before the call, so `.UnwrapOr($"bad port: {raw}")` builds its string on the `Ok` path too. Unlike `??`, there is no lazy variant and no `UnwrapOrElse`; when the fallback is costly, compute it in the `Error` arm of a `case`. An owning `Result`, such as `Result<Connection, string>`, has no combinators at all, deliberately: extracting it consumes it, which is the owning match's job (Guide 1 §9).

What decides between a choice and an exception is where the error is consumed and whether its payload can be a plain value, never how much information it carries.

---

## 4. The throwing form

Most code never catches. An exception propagates, disposing owned values on the way (§6), until it reaches code that can act on it. The `catch` syntax holds no surprises: arms are patterns with an optional `when` guard, tried top to bottom, and an arm for a class also matches its subclasses. What changes is how many arms you write and what each one answers. A boundary names exactly the classes it can answer:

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

An exception that matches no arm keeps propagating, and `catch` has no exhaustiveness check, so an arm that only re-raises, such as `Exception => throw` at the end of the list, does nothing and should be left out. The only re-raising arm worth writing is the cancellation arm above a catch-all, which is there so that the catch-all doesn't swallow cancellation. A catch-all itself belongs only at a boundary like this one, which must keep serving; most boundaries need none, because an uncaught exception ends the program with its report (spec §33.3).

Never catch a bug in order to carry on. An `InvalidOperationException`, an `ArgumentException`, or the `NullReferenceException` of a wrong `!` means your program broke a guarantee it owed. If you expected the condition at the call, use the non-throwing form (§2) or test first; otherwise, let it reach the boundary that reports it.

The `IFailure` arm takes what the outside world did. `IFailure` is a marker interface, implemented by the `IOException` family, `TimeoutException`, `ChannelClosedException`, `ChannelFullException` and `DomainFailedException`, and an `IFailure` arm never takes `OperationCanceledException`. An unmarked class makes no statement either way: a `FormatException` may be a user's typo or a bug in one of your own constants. It helps to keep three things apart: the class says who could have caused the condition, the call says whether you expected it, and the handler decides what happens next (spec §31.4, stdlib §1).

Inside the arm, an `IFailure` binding is an `Exception` (spec §31.2.1), so `f.Message` reads directly. The compiler still types it as `IFailure` ([#8415](https://github.com/s8lap/bezel-lang/issues/8415)); until that is fixed, write `(f as Exception)!.Message`. `DomainFailedException` does not resolve yet either ([#8442](https://github.com/s8lap/bezel-lang/issues/8442)).

Mark a class of your own when its condition comes from the outside world, or whenever your boundary's `IFailure` arm should take it:

```bezel
public class ConfigFileError(message: string): Exception(message), IFailure
end ConfigFileError;
```

Any base except `OperationCanceledException` may carry the marker, and a class that derives from a marked one is marked already. When you wrap an exception, wrap a marked one in a marked class, and let one you cannot vouch for propagate as it is.

Throwing looks as you would expect: `throw new ArgumentException("Amount must be positive.", nameof(amount));`, with `throw;` inside an arm to re-raise and keep the original stack trace. But where a correct caller always guarantees the condition, a contract says it better: `requires(amount > 0m)` (Guide 6 §2). `ArgumentException` and `InvalidOperationException` are left for the checks no contract can state. Stack overflow and out-of-memory are not handled at all: they terminate the process, no arm matches `StackOverflowException`, and there is no `OutOfMemoryException`.

The same arms work across `await` and domains. A faulted task re-raises at its `await`; `Task.WhenAll` re-raises the first failing input's exception, in input order, and `TaskScope` re-raises one child's exception, never an aggregate. A domain join raises `DomainFaultedException`, or `DomainFailedException` when the original's class was `IFailure`-marked, and a cancelled child domain joins as a plain `DomainFaultedException` rather than as cancellation (stdlib §6.8). Guide 4 covers the concurrency side in full.

---

## 5. A caught exception is a borrow

The runtime owns a caught exception and disposes it when the arm completes, so `ex` is a borrow that lasts only as long as the arm's body. You may read it and pass it to calls, but you may not store it in an `owned` field, return it as `owned`, or capture it in a closure that outlives the arm.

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

Copy out what you need to keep: `ex.Message`, `ex.StackTrace`, or `ex.ToString()`, which renders the type name, the message, `CauseChain` and `SupersededChain` (but not the stack trace) as one string (spec §31.4). The rule applies to every exception alike, so a `catch` never has to ask whether a particular one owns anything.

The same discipline applies to exceptions you throw. Don't store a borrow of a local in an exception's field: the unwind disposes the local before the handler runs, and in the checked build the handler's access faults as `DisposedAccessException`. This is also why `new Exception(msg, cause)` snapshots the cause instead of pointing at it.

---

## 6. Cleanup is not error handling

In C#, `using` disposes the one variable it names, and everything else that holds a resource needs its own `using` or a `finally`. In Bezel every owned value is disposed on every exit, exceptions included, wherever it lives: in a local, in an `owned` field of an object being torn down, in an owning collection, or in a temporary that was never bound to a name. A `using var` declares where a value's lifetime ends; it is not what makes the cleanup happen on an exception. One `using var` at the root is enough here:

```bezel
public class Session
  private owned _conn: Connection;
  private owned _log: LogFile;

  public constructor(host: string)
    _conn := new Connection(host);
    _log := new LogFile($"{host}.log");    // if this throws, _conn is disposed
  end constructor;
end Session;

method Sync(hosts: Array<string>)
  using var sessions := new OwningArray<Session>();
  for var h in hosts do
    sessions.Add(new Session(h));          // the array owns each Session
  end;
  Upload(new Snapshot(sessions.Count));    // a temporary: disposed after the call
end Sync;
```

If the third `Session` fails to open its log, that session's connection is disposed as the constructor unwinds. Then, as the exception leaves `Sync`, the array disposes the two sessions it holds, last first, and each session disposes its log file and then its connection. No field, element or temporary needed a `using`, and the `try`/`finally` plumbing you may be used to has nothing left to do.

Cleanup that is an effect rather than a value, such as ending a batch, releasing an external lock or restoring global state, gets an owner of its own: a small class whose destructor performs the effect, bound with `using var`.

```bezel
public class BatchScope
  public constructor()
    Journal.BeginBatch();
  end constructor;

  destructor
    Journal.EndBatch();            // on every exit, exception included
  end destructor;
end BatchScope;

method Load(rows: Array<Row>)
  using var batch := new BatchScope();
  for var r in rows do
    Store(r);                      // may throw: the batch still ends
  end;
end Load;
```

An undo that must run only when the method fails is `ScopeGuard`'s job (stdlib §2.21; Guide 1 §10): arm it after the effect and `Dismiss()` it on success. The compiler does not have it yet ([#4669](https://github.com/s8lap/bezel-lang/issues/4669)), so for now write the commit-flag `try`/`finally` that Guide 1 §10 shows. That flag and the rare one-off cleanup that is neither a value nor worth a type are all `finally` is left for, and `return` inside a `finally` is a compile error.

Half-built calls are covered the same way: a call whose argument throws disposes the owned temporaries its earlier arguments produced.

If cleanup itself throws during an unwind, the new exception supersedes the one in flight and propagates instead. The old one is not lost: its type, message and stack trace go into the new one's `SupersededChain`, earliest first, and the uncaught report prints that chain (spec §31.2, §31.4). So the exception you see is always the last one thrown, and the first one, usually the real cause, is in the chain.

Finally, using a value after disposing it is a compile error, both on a straight line (spec §28.2) and at the merge after a conditional dispose (spec §28.3). Only a borrow of such a value is left to run time, where using it is a deterministic `DisposedAccessException` in the default checked build.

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

If you find yourself branching program logic on caught exception types somewhere in the middle of the program, a non-throwing form is missing. Where the library lacks one, that is a gap to report, not a habit to adopt.
