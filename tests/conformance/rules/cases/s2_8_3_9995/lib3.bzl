module Lib;
import LibA;
import LibB;
import System;
import System.Collections.Generic;
public class H
  public static method A(): LibA.Ou.In => new LibA.Ou.In(4);
  public static method B(): LibB.Ou.In => new LibB.Ou.In(5, "b");
  public static method TB(x: LibB.Ou.In): string => x.S;
end H;
