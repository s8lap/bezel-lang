module LibB;
import System;
import System.Collections.Generic;
public class Ex: Exception
  public C: int := 2;
  public constructor(m: string)
    base(m);
  end constructor;
end Ex;
