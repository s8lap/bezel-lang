//! case: s36_6_6408
//! doc: spec
//! section: 36.6
//! title: a temporary lent through two calls may not outlive its expression
//! rule: an argument that is an unbound owned temporary (a fresh producer, a `move` result — `Math.Max(move box.f, b)`) bounds the result borrow to the same full expression
//! cites: 36.6, 37.6
//! expect: reject
//! diagnostic: temporary
module Conf;
import System.Collections.Generic;
import System.Collections.Linq;

public class Program
  static method Id<T>(x: T): T => x;

  static method Two(): IEnumerable<int>
    yield return 4;
    yield return 5;
  end Two;

  public static method Main()
    var kept := Id(Id(Two()));
    Console.WriteLine(kept.Count());
  end Main;
end Program;
