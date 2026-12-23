module LibA;
import System;
import System.Collections.Generic;
public class Tx
  public N: long := 1;
  public virtual method V(): string => $"A{N}";
end Tx;
