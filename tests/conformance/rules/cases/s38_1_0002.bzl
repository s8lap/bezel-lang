//! case: s38_1_0002
//! doc: spec
//! section: 38.1
//! title: a block lambda inside an expression-bodied method is checked for use after move
//! rule: it may not be read again until reassigned, and it has no disposal obligation
//! cites: 22.2
//! expect: reject
//! diagnostic: moved
//! issue: 11278
//! notes: issue 11278
module Conf;
import System;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class Program
  static method E(owned i: I) i.Dispose(); end E;
  static method Ap(f: () -> int): int => f();
  static method Run(): int => Ap(lambda() => do
    var i := new I();
    E(move i);
    return i.N;
  end);
  public static method Main(): int
    Console.WriteLine(Run());
    return 0;
  end Main;
end Program;
