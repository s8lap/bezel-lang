//! case: s27_5_9841
//! doc: spec
//! section: 27.5
//! title: a closure capturing a `case` variable pattern over a string parameter across an await
//!   reads it later
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 27.5, 28.9, 30.1
//! expect: run
//! stdout: 21100
//! notes: Harvested from the #9706 (r43-rev-c177-9706) review (probes n_this_two_lambdas,
//!   n_this_typed, n_when_guard, n_strparam_twice_one, n_strparam_two_lambdas,
//!   n_strparam_inloop, a_async_strparam_await_between). Reg binds the string parameter t
//!   to a pattern variable u and a closure captures u; the string has 5 characters and the
//!   closures are called after every Reg call has returned (27.5). z is 1 after the await
//!   so z - 1 is 0. Trace: counts sum to 20100 and each closure returns 5 + 1 - 1 = 5, so
//!   1000 more. Total 21100. Measured on the parent of the #9706 fix: this row is red
//!   there (the base crashes at run time (exit -6)) and green on the tip.
module Conf;
import System;
public class Program
  public static async method Id(k: int): Task<int>
    return k;
  end Id;
  public static async method Reg(t: string, xs: Array<() -> int>): Task<int>
    case t of var u => do var z := await Id(1); xs.Add(lambda() => u.Length + z - 1); end end case;
    return xs.Count;
  end Reg;
  public static async method Main(): Task
    var fs := new Array<() -> int>();
    var i := 0;
    var total := 0;
    while i < 200 do
      total := total + await Reg("p" + (i + 1000).ToString(), fs);
      i := i + 1;
    end;
    for var f in fs do total := total + f(); end;
    Console.WriteLine(total);
  end Main;
end Program;
