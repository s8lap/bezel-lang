//! case: s27_5_9985
//! doc: spec
//! section: 27.5
//! title: two returned-path lambdas, one of which writes the captured parameter
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 17.2
//! expect: run
//! stdout: 4000
//! notes: Harvested from the #9625 review (r43-rev-m256-9625, a13_two_closures_one_writes). `s` is a
//!   by-value parameter of Use: one variable for the whole call, written in a loop and captured by a
//!   lambda that is returned (the issue's shape). In `a() + b()` the left operand runs first: a writes
//!   "wxyzq" and returns 5, and b then reads the same variable, 5 (visible outside the writing lambda,
//!   27.5): 10 per call of f. f() + f() = 20 and the 200 iterations total 4000.
module Conf;

public class Program
  public static method Use(s: string, n: int): () -> int
    var a: () -> int := lambda() => 0;
    var b: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "abc";
      if i = 0 then
        a := lambda() => do
          s := "wxyzq";
          return s.Length;
        end;
      end if;
      if i = 2 then
        b := lambda() => s.Length;
      end if;
    end for;
    return lambda() => a() + b();
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use("zz" + j.ToString(), 3);
      total := total + f() + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
