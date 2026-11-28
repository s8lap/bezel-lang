//! case: s27_5_9838
//! doc: spec
//! section: 27.5
//! title: a closure using a `case` variable pattern over a string parameter two times reads it
//!   later
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 27.5, 28.9, 19.3
//! expect: run
//! stdout: 22100
//! notes: Harvested from the #9706 (r43-rev-c177-9706) review (probes n_this_two_lambdas,
//!   n_this_typed, n_when_guard, n_strparam_twice_one, n_strparam_two_lambdas,
//!   n_strparam_inloop, a_async_strparam_await_between). Reg binds the string parameter t
//!   to a pattern variable u and a closure captures u; the string has 5 characters and the
//!   closures are called after every Reg call has returned (27.5). Trace: one closure per
//!   call, counts sum to 20100, and each closure returns 5 + 5 = 10, so 2000 more. Total
//!   22100. Measured on the parent of the #9706 fix: this row is red there (the base
//!   crashes at run time (exit -6)) and green on the tip.
module Conf;
import System;
public class Program
  public static method Reg(t: string, xs: Array<() -> int>): int
    case t of var u => xs.Add(lambda() => u.Length + u.Length) end case;
    return xs.Count;
  end Reg;
  public static method Main()
    var fs := new Array<() -> int>();
    var i := 0;
    var total := 0;
    while i < 200 do
      total := total + Reg("p" + (i + 1000).ToString(), fs);
      i := i + 1;
    end;
    for var f in fs do total := total + f(); end;
    Console.WriteLine(total);
  end Main;
end Program;
