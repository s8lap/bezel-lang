//! case: s39_3_6404
//! doc: spec
//! section: 39.3
//! title: a comparer given to Sort uses what the closure it calls captures
//! rule: Passing such a closure — a local that holds it, or a lambda literal written as the
//!   argument — after the kill, with no such reassignment between them, is a use of the
//!   variable too, where the parameter is call-bounded
//! cites: 39.3, 40.1
//! expect: reject
//! diagnostic: captures
module Conf;

import System.Collections.Generic;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public class Program
  public static method Main()
    var item := new R(1);
    var compare := lambda(a: int, b: int): int => (a - b) * item.N;
    var numbers: Array<int> := [3, 1, 2];
    item.Dispose();
    numbers.Sort(lambda(a, b) => compare(a, b));
    Console.WriteLine(numbers[0]);
  end Main;
end Program;
