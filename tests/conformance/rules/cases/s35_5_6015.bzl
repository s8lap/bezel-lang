//! case: s35_5_6015
//! doc: spec
//! section: 35.5
//! title: an owning match's transferred payload binding is disposed once per match, at the arm's exit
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
//! output: D0
//!   D1
//!   D2
//!   end
//! issue: 6014
//! notes: The
//!   other type and the other position of #6014's family: three owning
//!   matches in a loop, each with its own payload instance, each payload
//!   disposed exactly once at its own arm's exit — the destructor prints the
//!   payload's Id, so a double disposal or a missing one is visible in the
//!   order. (The range `0..2` yields three values, 0, 1 and 2 — an inclusive
//!   range.)

module Conf;

public class W
  public Id: int := 0;
  public constructor(id: int) Id := id; end constructor;
  destructor Console.WriteLine("D" + Id.ToString()); end destructor;
end W;

public choice C A(owned w: W, n: int), Z; end C;

public class Program
  public static method Main()
    for var i in 0..2 do
      var c := C.A(new W(i), 5);
      case move c of
        A(var r, var n) => (),
        _ => ()
      end case;
    end for;
    Console.WriteLine("end");
  end Main;
end Program;
