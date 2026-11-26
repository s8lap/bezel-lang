//! case: s20_9969
//! doc: spec
//! section: 20
//! title: an if-expression of function values across an await, invoked and null-tested in an async method
//! rule: Conditions are evaluated in textual order; the first `true` condition selects its branch, the
//!   `else` branch is selected when none holds, and only the selected branch is evaluated.
//! cites: 20, 27.6, 30.1
//! expect: run
//! output: 22343
//! issue: 9257
module Conf;

public class Program
  static method P(i: int): int => i;
  static method Q(i: int): int => i + 1;
  static method R(i: int): int => i + 2;
  static async method Run(i: int, g: (int) -> int, gq: ((int) -> int)?): Task<int>
    await Task.Delay(1);
    var r := (if i mod 3 = 0 then P else (if i mod 3 = 1 then Q else g))(5);
    var f: ((int) -> int)? := (if i mod 5 = 0 then P else (if i mod 5 = 1 then Q else gq));
    await Task.Delay(1);
    if f <> null then r := r + f(2); end if;
    if (if i mod 5 = 0 then P else (if i mod 5 = 1 then Q else gq)) = null then r := r + 1000; end if;
    return r;
  end Run;

  public static async method Main(): Task<int>
    var t := 0;
    var g := lambda(x: int) => x * 7;
    var gq1: ((int) -> int)? := lambda(x: int) => x * 9;
    var gqn: ((int) -> int)? := null;
    for var i in 0 ..< 100 do
      if i mod 5 = 4 then t := t + await Run(i, g, gqn); else t := t + await Run(i, g, gq1); end if;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
