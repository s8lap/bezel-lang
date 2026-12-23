module LibE;
import LibA;
import LibB;
import System;
import System.Collections.Generic;
public extension LibA.Tx
  public method Who(): string => $"A{X}";
end extension;
public extension LibB.Tx
  public method Who(): string => $"B{S}";
end extension;
