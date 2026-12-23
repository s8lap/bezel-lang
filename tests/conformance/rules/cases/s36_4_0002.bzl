//! case: s36_4_0002
//! doc: spec
//! section: 36.4
//! title: the result of a function value called with an owned local is a borrow that freezes the local
//! rule: The result is never owned.
//! cites: 39.2, 38.3, 36.5
//! expect: reject
//! diagnostic: borrow
//! issue: 11283
//! notes: issue 11283
module Conf;
import System;
public class W
  public N: int;
  public constructor(n: int) N := n; end constructor;
end W;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0..<50 do
      var k := new W(3);
      var f: (W) -> W := lambda(x) => x;
      using var c := f(k);
      k := new W(4);
      t := t + c.N;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
