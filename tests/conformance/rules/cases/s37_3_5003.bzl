//! case: s37_3_5003
//! doc: spec
//! section: 37.3
//! title: `set(owned)` may dispose the value it receives
//! rule: Explicit disposal — `x.Dispose()`, the `x?.Dispose()` / `x!.Dispose()`
//!   spellings, a direct `DisposeAsync()` call in the same three spellings,
//!   awaited or not (§37.9), and the discard of a named owned binding (§17.13)
//!   — requires a receiver the disposer owns (derives: [K3.9]): an owned local
//!   or `owned` parameter, a `using var`, an unbound owned temporary (§37.6), a
//!   `move` result, or an `owned` field …
//! cites: 37.3, 23.3
//! expect: run
//! output: drop
//!   end
//!   drop
//! notes: the setter's `value` parameter is an `owned` parameter, because the
//!     spelling `set(owned)` takes the value owned (§23.3), and §37.3 admits
//!     an `owned` parameter as a receiver; r49-11139
//!     corpus-candidates/cand_set_owned_value_disposed.bzl.
module Conf;

public class I
  destructor
    Console.WriteLine("drop");
  end destructor;
end I;

public class X
  public owned Z: OwningArray<I> := [new I()];
  public property P: OwningArray<I>
    get => this.Z;
    set(owned) => value.Dispose();
  end P;
end X;

public class Program
  public static method Main(): int
    using var x := new X();
    x.P := [new I()];
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
