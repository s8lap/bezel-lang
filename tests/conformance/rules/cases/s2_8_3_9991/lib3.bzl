module Lib;
import LibA;
import LibB;
import System;
import System.Collections.Generic;
public class K: LibA.Ik, LibB.Ik
  public method A(): int => 1;
  public method B(): int => 2;
end K;
public class U
  public static method G<T>(t: T): int where T: LibB.Ik
    return t.B();
  end G;
end U;
