module Lib;
import System;
import System.Collections.Generic;

public class H
  public static method Sum(xs: IEnumerable<int>): int
    var t := 0;
    for var x in xs do t := t + x; end for;
    return t;
  end Sum;
end H;
