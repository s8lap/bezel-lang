//! case: s28_11_5302
//! doc: spec
//! section: 28.11
//! title: a string read out of one Array<string> and stored into another is held by both slots
//! rule: The slot kind alone determines what every element operation does
//! cites: 28.9
//! expect: run
//! output: 1380
//! issue: 10188
//! notes: Indexer-get row `reference out` then store row `stores the reference`:
//!   b[1] and a[0] both read q{k}; per iteration 2*(1+L), so 400+2*490 = 1380.
//!   Leak-only on the base; the stdout pins the slot value.
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      var b: Array<string> := [$"p{k}", $"q{k}"];
      var a: Array<string> := [$"x{k}", $"y{k}"];
      var s := b[1];
      a[0] := s;
      t := t + a[0].Length + b[1].Length;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
