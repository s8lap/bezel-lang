//! case: s36_3_0001
//! doc: spec
//! section: 36.3
//! title: a borrowed property read cannot be assigned into an owned local inside a lambda
//! rule: is state-matched: the RHS carries the LHS's classification.
//! cites: 36.4
//! expect: reject
//! diagnostic: borrow
//! issue: 8164
//! notes: rv-10903-r2 f_lam_varW
module Conf;
import System;
import System.Collections.Generic;
public class W
  private _n: int;
  public constructor(n: int) _n := n; end constructor;
  public property N: int => _n;
end W;
public class U
  private owned _w: W := new W(7);
  public property PW: W => _w;
end U;
public class Program
  public static method Main(): int
    using var u := new U();
    var f := lambda() => do
      var a := new W(1);
      a := u.PW;
      return a.N;
    end;
    Console.WriteLine(f());
    return 0;
  end Main;
end Program;
