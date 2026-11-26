//! case: s20_9966
//! doc: spec
//! section: 20
//! title: an if-expression of capturing lambdas, a method reference and a parameter, invoked and bound
//! rule: Conditions are evaluated in textual order; the first `true` condition selects its branch, the
//!   `else` branch is selected when none holds, and only the selected branch is evaluated.
//! cites: 20, 27.3, 27.6
//! expect: run
//! output: 4256
//! issue: 9257
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method R(i: int): int => i + 2;
  static method Body(i: int, g: (int) -> int, gq: ((int) -> int)?): int
    var t := 0;
    var k := i;
    t := t + (if i mod 3 = 0 then lambda(x: int) => x + k else (if i mod 3 = 1 then lambda(x: int) => x - k else g))(5);
    var f := (if i mod 2 = 0 then lambda(x: int) => x + k else (if i mod 4 = 1 then P else g));
    t := t + f(1);
    return t;
  end Body;

  public static method Main()
    var t := 0;
    var g := lambda(x: int) => x * 7;
    var gq1: ((int) -> int)? := lambda(x: int) => x * 9;
    var gqn: ((int) -> int)? := null;
    for var i in 0 ..< 100 do
      if i mod 5 = 4 then t := t + Body(i, g, gqn); else t := t + Body(i, g, gq1); end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
