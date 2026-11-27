//! case: s27_5_9772
//! doc: spec
//! section: 27.5
//! title: an int local written in a loop and after it is one variable read by closures kept in an
//!   array
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 18600
//! notes: Control for #9652 (reviewer probe r22), green before and after.
module Conf;

public class Program
  public static method Use(s0: string, n: int): int
    var v := 0;
    using var fs := new Array<() -> int>();
    for var i in 0 ..< n do
      v := v + 10;
      fs.Add(lambda() => v);
    end for;
    v := v + 1;
    var t := 0;
    for var g in fs do
      t := t + g();
    end for;
    return t;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Program.Use("zz" + j.ToString(), 3);
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
