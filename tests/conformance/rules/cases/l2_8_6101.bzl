//! case: l2_8_6101
//! doc: stdlib
//! section: 2.8
//! title: CompareTo over non-nullable decimals returns a negative, zero or positive number
//! rule: `a.CompareTo(b)` returns a negative number if `a < b`, zero if equal, a positive number
//!   if `a > b`.
//! cites: 2.8, 4.4
//! expect: run
//! output: True
//!   True
//!   True
//! notes: Base-green control for #10683.
module Conf;
public class Program
  public static method Main()
    var a: decimal := 1.5m;
    var b: decimal := 1.5m;
    var c: decimal := 2.5m;
    Console.WriteLine(a.CompareTo(b) = 0);
    Console.WriteLine(a.CompareTo(c) < 0);
    Console.WriteLine(c.CompareTo(a) > 0);
  end Main;
end Program;
