//! case: s37_3_5001
//! doc: spec
//! section: 37.3
//! title: an expression body disposes an owned parameter
//! rule: Explicit disposal — `x.Dispose()`, the `x?.Dispose()` / `x!.Dispose()`
//!   spellings, a direct `DisposeAsync()` call in the same three spellings,
//!   awaited or not (§37.9), and the discard of a named owned binding (§17.13)
//!   — requires a receiver the disposer owns (derives: [K3.9]): an owned local
//!   or `owned` parameter, a `using var`, an unbound owned temporary (§37.6), a
//!   `move` result, or an `owned` field …
//! cites: 37.3, 38.4
//! expect: run
//! output: drop
//!   drop
//!   end
//! notes: an `owned` parameter is a receiver the disposer owns; r49-11139
//!     corpus-candidates/cand_exprbody_owned_param.bzl (its own section is
//!     §28.6 in the review's note, which v0.374 moved to §37.3).
module Conf;

public class I
  destructor
    Console.WriteLine("drop");
  end destructor;
end I;

public class C
  public static method X(owned p: I): () => p.Dispose();
  public static method Y(owned p: OwningArray<I>?): () => p?.Dispose();
end C;

public class Program
  public static method Main(): int
    C.X(new I());
    C.Y([new I()]);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
