//! case: s36_3_6401
//! doc: spec
//! section: 36.3
//! title: a loop variable and a plain parameter take another borrow
//! rule: a borrowed-state LHS requires a borrow (or `null`) RHS
//! cites: 36.3, 29.2
//! expect: run
//! output: 9
//!   9
module Conf;

import System.Collections.Generic;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
end R;

public class Program
  static method Read(p: R, other: R): int
    p := other;
    return p.N;
  end Read;
  public static method Main()
    using var a := new R(1);
    using var b := new R(9);
    using var xs := new Array<R>();
    xs.Add(a);
    for var x in xs do
      x := b;
      Console.WriteLine(x.N);
    end for;
    Console.WriteLine(Read(a, b));
  end Main;
end Program;
