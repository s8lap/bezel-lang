//! case: s29_2_9814
//! doc: spec
//! section: 29.2
//! title: `using var y := move x` over a default iteration variable is rejected: the variable
//!   is a borrow
//! rule: default iteration is borrowing
//! cites: 29.2, 28.3.7, 28.3
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9697/#9698 review (r43-rev-c171-moveif). The adoption spelling of
//!   the same transfer: `for var x in xs` over an owned local iterates the borrowing path,
//!   so `x` cannot be adopted. Accepting twin: s29_2_9815.
module Conf;
import System;

public class Res
  public V: int;

  public constructor(v: int)
    this.V := v;
  end constructor;
end Res;

public class Program

  public static method Run(): int
    var s := 0;
    using var xs: OwningArray<Res> := [new Res(1), new Res(2)];
    for var x in xs do
      using var y := move x;
      s := s + y.V;
    end for;
    return s;
  end Run;

  public static method Main(): int
    Console.WriteLine(Run());
    return 0;
  end Main;
end Program;
