module Lib;
import LibA;
import LibB;
import System;
import System.Collections.Generic;
public class H
  public static method T(b: bool)
    if b then
      throw new LibA.Ex("a");
    end if;
    throw new LibB.Ex("b");
  end T;
  public static method Mk(): owned LibB.Ex => new LibB.Ex("mk");
end H;
