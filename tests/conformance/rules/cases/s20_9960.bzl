//! case: s20_9960
//! doc: spec
//! section: 20
//! title: a directly invoked if-expression of two lambdas calls the selected arm
//! rule: Conditions are evaluated in textual order; the first `true` condition selects its branch, the
//!   `else` branch is selected when none holds, and only the selected branch is evaluated.
//! cites: 20, 27.3
//! expect: run
//! output: 1
//! issue: 8892
module Conf;

public class Program
  public static method Main()
    var c: bool := true;
    var a: int := (if c then lambda(): int => 1 else lambda(): int => 0)();
    Console.WriteLine(a);
  end Main;
end Program;
