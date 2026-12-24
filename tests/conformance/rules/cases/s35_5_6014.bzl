//! case: s35_5_6014
//! doc: spec
//! section: 35.5
//! title: an owning match's transferred payload binding left owning is disposed at the arm's exit
//! rule: In
//!   an owning match, an `owned`-payload binding (`var r` above) is an owned
//!   local of the arm body's scope, and §37.5's standard rules apply to it on
//!   every arm-exit edge — the §29.2 owning-iteration-variable model: falling
//!   off the arm still owning the value auto-drops it with the must-use
//!   warning naming the binding and the standard remedies (`using var u :=
//!   move r;` adoption in a `do … end` arm, an owned-consuming call, an
//!   explicit `r.Dispose()`, `_ := r;`); exception edges discharge
//!   implicitly.
//! cites: 35.5, 37.5
//! expect: run
//! output: D1
//!   end
//! issue: 6014
//! notes: The
//!   issue's own program (#6014): the positional transferred binding `r` is
//!   bound and never used, and the payload's destructor never ran (the issue
//!   measured 1600 B / 100 allocations). It runs now, and it runs at the
//!   ARM's exit — before "end", so the order pins the edge and not merely the
//!   fact. The warning half of the sentence above ("with the must-use warning
//!   naming the binding") is a separate known divergence, carried by the
//!   corpus case s35_5_0031, so this case asserts the disposal and not the
//!   warning.

module Conf;

public class W
  public Id: int := 0;
  public constructor(id: int) Id := id; end constructor;
  destructor Console.WriteLine("D" + Id.ToString()); end destructor;
end W;

public choice C A(owned w: W, n: int), Z; end C;

public class Program
  public static method Main()
    var c := C.A(new W(1), 5);
    case move c of
      A(var r, var n) => (),
      _ => ()
    end case;
    Console.WriteLine("end");
  end Main;
end Program;
