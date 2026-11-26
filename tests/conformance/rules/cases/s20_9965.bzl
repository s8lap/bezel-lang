//! case: s20_9965
//! doc: spec
//! section: 20
//! title: a nullable if-expression whose arms are themselves if-expressions, bound and tested
//! rule: Conditions are evaluated in textual order; the first `true` condition selects its branch, the
//!   `else` branch is selected when none holds, and only the selected branch is evaluated.
//! cites: 20, 27.6, 7.1
//! expect: run
//! output: 31385
//! issue: 9257
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method R(i: int): int => i + 2;
  static method Body(i: int, g: (int) -> int, gq: ((int) -> int)?): int
    var t := 0;
    var f: ((int) -> int)? := (if i mod 2 = 0 then (if i mod 4 = 0 then P else gq) else (if i mod 4 = 1 then Q else null));
    if f <> null then t := t + f(5); else t := t + 1000; end if;
    if (if i mod 2 = 0 then (if i mod 4 = 0 then P else gq) else (if i mod 4 = 1 then Q else null)) <> null then t := t + 3; end if;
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
