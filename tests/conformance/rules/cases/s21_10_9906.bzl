//! case: s21_10_9906
//! doc: spec
//! section: 21.10
//! title: a local record declaration is not an expression and is rejected as a call argument
//! rule: `LocalTypeDecl` is admitted wherever a `Statement` is
//! cites: A.6
//! expect: reject
//! diagnostic: record
//! issue: 10144
module Conf;

import System;

public class Program
  public static method Main(): int
    Console.WriteLine(record R(x: int));
    return 0;
  end Main;
end Program;
