//! case: s20_9962
//! doc: spec
//! section: 20
//! title: a nested if-expression with a bare null inner arm binds a nullable function and tests it
//! rule: Conditions are evaluated in textual order; the first `true` condition selects its branch, the
//!   `else` branch is selected when none holds, and only the selected branch is evaluated.
//! cites: 20, 27.6, 7.1
//! expect: run
//! output: 33599
//! issue: 9257
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method R(i: int): int => i + 2;
  public static method Main()
    var t := 0;
    for var i in 0 ..< 100 do
      var f: ((int) -> int)? := (if i mod 3 = 0 then P else (if i mod 3 = 1 then Q else null));
      if f <> null then t := t + f(5); else t := t + 1000; end if;
      if (if i mod 3 = 0 then P else (if i mod 3 = 1 then Q else null)) = null then t := t + 7; end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
