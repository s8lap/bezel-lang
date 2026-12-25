module Lib;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class C
  public N: int := 1;
end C;
public class Bx
  private owned _t: OwningTask<C> := Task.FromOwnedResult<C>(new C());
  public property Value: OwningTask<C> => this._t;
end Bx;
