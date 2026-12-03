//! case: s8_6_5303
//! doc: spec
//! section: 8.6
//! title: a captured Object? local written inside the lambda body reads back as an int
//! rule: Boxed values are runtime-managed (§28.9).
//! cites: 28.9
//! expect: run
//! output: 20100
//! issue: 10160
//! notes: The lambda sets `o := 4` and returns `o is int` (true), so Work returns k
//!   + 1: the sum over k = 0..199 is 19900 + 200 = 20100.
module P4;
import System;
public class Program
  public static method Work(k: int): int
    var o: Object? := 3;
    var f := lambda(): bool => do o := 4; return o is int; end;
    var r := k;
    if f() then r := r + 1; end if;
    return r;
  end Work;
  public static method Main(): int
    var n := 0;
    for var k in 0..<200 do
      n := n + Work(k);
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
