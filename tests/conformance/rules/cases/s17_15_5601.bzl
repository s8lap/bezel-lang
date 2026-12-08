//! case: s17_15_5601
//! doc: spec
//! section: 17.15
//! title: a binding-atom clause aliasing a function-typed local calls through the
//!   alias
//! rule: Each binding is initialized exactly once, at its clause, by ordinary
//!   evaluation in textual order
//! cites: 28.9
//! expect: run
//! output: 39800
//! issue: 9543
//! notes: (var g := g0; g()) = g0() = i; plus g0() = i. Per i: 2i; sum 39800.
module Conf;
import System;
public class Program
  public static method Mk(n: int): () -> int return lambda() => n; end Mk;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var g0 := Mk(i); sum := sum + (var g := g0; g()) + g0();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
