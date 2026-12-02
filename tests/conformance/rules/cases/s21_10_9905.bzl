//! case: s21_10_9905
//! doc: spec
//! section: 21.10
//! title: a local record declared as a statement in a method body is admitted and used
//! rule: `LocalTypeDecl` is admitted wherever a `Statement` is
//! cites: A.6
//! expect: run
//! output: 1
//! issue: 10144
module Conf;

import System;

public class Program
  public static method Main(): int
    record R(x: int);
    var r := new R(1);
    Console.WriteLine(r.x);
    return 0;
  end Main;
end Program;
