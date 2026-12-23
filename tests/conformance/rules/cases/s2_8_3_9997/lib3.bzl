module Lib;
import LibA;
import LibB;
import System;
import System.Collections.Generic;
public class Hold<T> where T: LibA.Ba
  public method G(t: T): int => t.V() + int(t.N);
end Hold;
