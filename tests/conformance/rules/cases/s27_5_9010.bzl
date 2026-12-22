//! case: s27_5_9010
//! doc: spec
//! section: 27.5
//! title: a returned lambda may use its own ref parameter
//! rule: A lambda may capture a `ref` or `out` parameter of an enclosing method, constructor or
//!   lambda
//! cites: 27.5, 22.3
//! expect: run
//! output: 8
//!   7
//! issue: 10890
//! notes: Harvested from the rv-9984 review (probe f01).
module Conf;
public class Program
  static method Mk(): (ref int) -> int => lambda(ref x: int) => x + 1;
  public static method Main(): int
    var a := 7;
    var g := Mk();
    Console.WriteLine(g(ref a));
    Console.WriteLine(a);
    return 0;
  end Main;
end Program;
