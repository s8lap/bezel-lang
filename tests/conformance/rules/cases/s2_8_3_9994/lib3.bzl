module Lib;
import LibA;
import LibB;
import System;
import System.Collections.Generic;
public class H
  public static method M(f: (LibB.Tx) -> LibA.Tx): int => f(new LibB.Tx(7, "s")).X;
  public F: (LibB.Tx?) -> int := lambda(t: LibB.Tx?) => 4;
end H;
