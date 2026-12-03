//! case: s28_11_5301
//! doc: spec
//! section: 28.11
//! title: a string stored into an Array<string> slot keeps its reference when the source local is rebound
//! rule: The slot kind alone determines what every element operation does
//! cites: 28.9
//! expect: run
//! output: 3070
//! issue: 10188
//! notes: Element-slot table, store row, shared-reference slots: `stores the
//!   reference`; indexer-get row: `reference out`. a[0] keeps SSSS{k} after `s`
//!   is rebound; per iteration (4+L)+(2+L)+(2+L) with L the digit count of k,
//!   so 200*8+3*490 = 3070. Leak-only on the base (prints the same); the stdout
//!   pins the slot value.
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var t := 0;
    for var k in 0..<200 do
      var a: Array<string> := [$"x{k}", $"y{k}"];
      var s := $"SSSS{k}";
      a[0] := s;
      s := $"TT{k}";
      a[1] := s;
      t := t + a[0].Length + a[1].Length + s.Length;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
