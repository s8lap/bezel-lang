//! case: s27_5_9836
//! doc: spec
//! section: 27.5
//! title: a closure capturing a typed `var` pattern payload of `this` reads it after the
//!   receiver is gone
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 27.5, 28.9, 35.7
//! expect: run
//! stdout: 21100
//! notes: Harvested from the #9706 (r43-rev-c177-9706) review (probes n_this_two_lambdas,
//!   n_this_typed, n_when_guard, n_strparam_twice_one, n_strparam_two_lambdas,
//!   n_strparam_inloop, a_async_strparam_await_between). Each pass builds the string "p" +
//!   (i + 1000), which has 5 characters, and registers closures that capture the arm's
//!   payload binding of the receiver `this`; the closures are called after all the
//!   receivers are gone, and the binding is a variable the closure holds (27.5). Trace:
//!   one closure per pass, so the counts sum to 1 + ... + 200 = 20100 and the closures add
//!   5 * 200 = 1000. Total 21100. Measured on the parent of the #9706 fix: this row is red
//!   there (the base prints the right value and then aborts (exit -6)) and green on the
//!   tip.
module Conf;
import System;
public choice S2 C2(r: int), N2(n: string);
  public method RegN(xs: Array<() -> int>): int
    case this of
      N2(var n) => xs.Add(lambda() => n.Length),
      var w => xs.Add(lambda() => 1)
    end case;
    return xs.Count;
  end RegN;
end S2;
public class Program
  public static method Main()
    var fs := new Array<() -> int>();
    var i := 0;
    var total := 0;
    while i < 200 do
      var sh := S2.N2("p" + (i + 1000).ToString());
      total := total + sh.RegN(fs);
      i := i + 1;
    end;
    for var f in fs do total := total + f(); end;
    Console.WriteLine(total);
  end Main;
end Program;
