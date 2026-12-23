//! case: s38_4_0003
//! doc: spec
//! section: 38.4
//! title: move through a getter receiver stores null in the owned field
//! rule: The receiver `x` in `move x.f` is any object expression
//! cites: 38.4, 36.4
//! expect: run
//! output: end
//!   dtor I
//! issue: 11274
//! notes: issue 11274
module Conf;
import System;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class K
  public owned F: I? := new I();
end K;
public class Q
  private owned _k: K := new K();
  public property P: K => this._k;
end Q;
public class Program
  public static method Main(): int
    using var q := new Q();
    using var x := move q.P.F;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
