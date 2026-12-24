//! case: s37_4_5002
//! doc: spec
//! section: 37.4
//! title: a `using var` over a borrow-state local in a getter block disposes nothing
//! rule: When the right-hand side of a `using var` declaration is a borrow rather
//!   than an owned value (a method call without an `owned` return … an indexer
//!   access, a field read, or an unmarked read of a borrow-state named binding
//!   (a plain parameter, a borrowing alias or loop variable, a captured owned
//!   binding inside a closure) …), the `using var` does not assume a disposal
//!   obligation (derives: [K2] — no obligation can be assumed from a borrow):
//!   at scope end, no `Dispose()` is called, because the value is not owned by
//!   this scope.
//! cites: 37.4, 36.3, 37.3
//! expect: run
//! output: 1
//!   1
//!   drop
//! notes: the field read lends, so the local is in borrow state and the `using var`
//!     assumes no obligation; the drop at the end is the owner's own; r49-11139
//!     corpus-candidates/cand_getter_using_borrow_local.bzl (its own section
//!     is §28.10 in the review's note, which v0.374 moved to §37.4).
module Conf;

public class I
  destructor
    Console.WriteLine("drop");
  end destructor;
end I;

public class C
  public owned L: OwningArray<I> := [new I()];
end C;

public class X
  public H: C;
  public constructor(h: C)
    this.H := h;
  end constructor;
  public property P: int get => do
    var y := this.H.L;
    using var z := y;
    return z.Count;
  end; end P;
end X;

public class Program
  public static method Main(): int
    using var c := new C();
    using var x := new X(c);
    Console.WriteLine(x.P);
    Console.WriteLine(x.P);
    return 0;
  end Main;
end Program;
