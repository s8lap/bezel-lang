//! case: s20_9961
//! doc: spec
//! section: 20
//! title: a directly invoked if-expression of lambdas, with and without a capture, in a 100-iteration loop
//! rule: Conditions are evaluated in textual order; the first `true` condition selects its branch, the
//!   `else` branch is selected when none holds, and only the selected branch is evaluated.
//! cites: 20, 27.3
//! expect: run
//! output: 5050
//! issue: 8892
//! notes: Even i adds 1 + i, odd i adds i + 1. Over i in 0..99 the sum is 5050.
module Conf;

public class Program
  public static method Main()
    var t := 0;
    for var i in 0 ..< 100 do
      var c: bool := i mod 2 = 0;
      var a: int := (if c then lambda(): int => 1 else lambda(): int => 0)();
      var k := i;
      t := t + a + (if c then lambda(): int => k else lambda(): int => k + 1)();
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
