//! case: s20_9967
//! doc: spec
//! section: 20
//! title: an if-expression of bound method references and a lambda, invoked with fresh receivers
//! rule: Conditions are evaluated in textual order; the first `true` condition selects its branch, the
//!   `else` branch is selected when none holds, and only the selected branch is evaluated.
//! cites: 20, 27.6
//! expect: run
//! output: 3457
//! issue: 9257
//! notes: c.M(5) = 8, d.M(5) = 10, g(5) = 35; the receivers are read again after the calls.
module Conf;

public class C
  public k: int;

  public constructor(k0: int)
    k := k0;
  end constructor;

  public method M(i: int): int => i + k;
end C;

public class Program
  public static method Main()
    var t := 0;
    for var i in 0 ..< 100 do
      var c := new C(3);
      var d := new C(5);
      var g := lambda(x: int) => x * 7;
      t := t + (if i mod 3 = 0 then c.M else (if i mod 3 = 1 then d.M else g))(5);
      t := t + (if i mod 2 = 0 then c.M else d.M)(5);
      t := t + c.k + d.k;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
