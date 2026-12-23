module LibB;
import LibA;
import System;
import System.Collections.Generic;
public class Tx: LibA.Tx
  public M: long := 2;
  public override method V(): string => $"B{M}" + base.V();
end Tx;
