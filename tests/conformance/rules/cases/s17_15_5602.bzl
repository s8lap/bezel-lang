//! case: s17_15_5602
//! doc: spec
//! section: 17.15
//! title: a binding-atom clause may capture an earlier function-typed binding in a
//!   lambda
//! rule: Each binding is initialized exactly once, at its clause, by ordinary
//!   evaluation in textual order
//! cites: 28.9
//! expect: run
//! output: 20100
//! issue: 9543
//! notes: (var g := Mk(i); var k := lambda() => g() + 1; k()) = i + 1. Sum 20100.
module Conf;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      sum := sum + (var g := Mk(i); var k := lambda() => g() + 1; k());
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
