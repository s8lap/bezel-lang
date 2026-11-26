//! case: s20_9968
//! doc: spec
//! section: 20
//! title: an if-expression of static method references and a lambda, invoked directly in a loop
//! rule: Conditions are evaluated in textual order; the first `true` condition selects its branch, the
//!   `else` branch is selected when none holds, and only the selected branch is evaluated.
//! cites: 20, 27.6
//! expect: run
//! output: 2057
//! issue: 9257
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method R(i: int): int => i + 2;
  public static method Main()
    var t := 0;
    for var i in 0 ..< 100 do
      var g := lambda(x: int) => x * 7;
      t := t + (if i mod 2 = 0 then P else Q)(5);
      t := t + (if i mod 2 = 0 then Program.P else (if i mod 3 = 0 then Program.Q else g))(5);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
