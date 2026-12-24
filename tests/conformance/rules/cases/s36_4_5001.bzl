//! case: s36_4_5001
//! doc: spec
//! section: 36.4
//! title: an expression body disposes a `??` over two owned collections
//! rule: The meet of the ownership states of `a` and `b` per [K7] — the same
//!   two-branch merge as the control-flow join above (K7.1–K7.3: owned ⊓ owned =
//!   owned, exactly one arm's value produced and discharged; borrowed ⊓ borrowed =
//!   borrowed with the union of sources; mixed = rejected — equalize the arms
//!   first).
//! cites: 36.4, 7.7, 37.3
//! expect: run
//! output: drop
//!   end
//! notes: both arms of the `??` are owned productions, so the meet is owned and
//!     the result is a receiver §37.3 admits; r49-11139
//!     corpus-candidates/cand_exprbody_coalesce_disposed.bzl.
module Conf;

public class I
  destructor
    Console.WriteLine("drop");
  end destructor;
end I;

public class V
  public static method Q(): owned OwningArray<I>? => [new I()];
  public static method Make(): owned OwningArray<I> => [new I()];
end V;

public class R
  public static method Run(f: () -> int): int => f();
end R;

public class X
  public static method M(): () => (V.Q() ?? V.Make())?.Dispose();
end X;

public class Program
  public static method Main(): int
    X.M();
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
