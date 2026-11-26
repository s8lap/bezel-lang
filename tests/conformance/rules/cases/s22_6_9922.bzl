//! case: s22_6_9922
//! doc: spec
//! section: 22.6
//! title: a narrowed int? is an int at Random.Next's bound parameters
//! rule: so a narrowed `d: Dog?` is exact at a `Dog` parameter and converts to an `Animal` or
//!   a `Dog?` one
//! cites: 22.6, 7.4
//! expect: run
//! output: True
//!   True
//! issue: 2625
module Conf;

public class Program
  private static method Pick(f: bool, k: int): int?
    if f then return k; end;
    return null;
  end Pick;

  public static method Main()
    var n: int? := Pick(true, 5);
    if n = null then return; end;
    using var r := new Random();
    const v := r.Next(n);
    Console.WriteLine(v >= 0 and v < 5);
    const w := r.Next(n, n + 3);
    Console.WriteLine(w >= 5 and w < 8);
  end Main;
end Program;
