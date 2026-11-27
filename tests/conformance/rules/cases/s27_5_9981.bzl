//! case: s27_5_9981
//! doc: spec
//! section: 27.5
//! title: a returned lambda that writes the captured parameter, called twice
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5
//! expect: run
//! stdout: 1600
//! notes: Harvested from the #9625 review (r43-rev-m256-9625, a7_lambda_writes_literal). `s` is a
//!   by-value parameter of Use: one variable for the whole call, written in a loop and captured by a
//!   lambda that is returned (the issue's shape). Each call of the returned lambda writes "wxyz" and
//!   returns its length 4, so f() + f() = 8 and the 200 calls total 1600.
module Conf;

public class Program
  public static method Use(s: string, n: int): () -> int
    for var i in 0 ..< n do
      s := "abc";
      if i = 1 then
        return lambda() => do
          s := "wxyz";
          return s.Length;
        end;
      end if;
    end for;
    return lambda() => 0;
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
