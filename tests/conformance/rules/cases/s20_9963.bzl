//! case: s20_9963
//! doc: spec
//! section: 20
//! title: a depth-3 if-expression of method references and a nullable parameter arm, bound to a local
//! rule: Conditions are evaluated in textual order; the first `true` condition selects its branch, the
//!   `else` branch is selected when none holds, and only the selected branch is evaluated.
//! cites: 20, 27.6, 7.1
//! expect: run
//! output: 21260
//! issue: 9257
//! notes: i mod 5 selects P, Q, R, gq1 (x*9) or, at 4, a null gq: 5, 6, 7, 45, 1000 per block of five.
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method R(i: int): int => i + 2;
  static method Body(i: int, g: (int) -> int, gq: ((int) -> int)?): int
    var t := 0;
    var f: ((int) -> int)? := (if i mod 5 = 0 then P else (if i mod 5 = 1 then Q else (if i mod 5 = 2 then R else gq)));
    if f <> null then t := t + f(5); else t := t + 1000; end if;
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
