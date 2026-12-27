//! case: s36_6_6407
//! doc: spec
//! section: 36.6
//! title: a slice is fresh at an iterable return, and a lent temporary is read in its expression
//! rule: every return path of a non-`async`, non-iterator method or lambda with such a return type must supply a fresh or owned frame
//! cites: 36.4, 36.6, 37.6
//! expect: run
//! output: 3
//!   2
//!   4
module Conf;
import System.Collections.Generic;
import System.Collections.Linq;

public class Program
  static method Id<T>(x: T): T => x;

  static method Head(xs: Array<int>): IEnumerable<int> => xs[0..<2];

  static method Two(): IEnumerable<int>
    yield return 4;
    yield return 5;
  end Two;

  public static method Main()
    var xs: Array<int> := [1, 2, 3];
    var sum := 0;
    for var x in Head(xs) do sum := sum + x; end;
    Console.WriteLine(sum);
    Console.WriteLine(Id(Two()).Count());
    for var x in Id(Two()).Where(lambda(z) => z < 5) do Console.WriteLine(x); end;
  end Main;
end Program;
