module L5;
import System;
import System.Collections;

public class En: IEnumerator<int>
  private _i: int := 0;
  private _n: int;
  public constructor(n: int) _n := n; end constructor;
  public method MoveNext(): bool
    if _i >= _n then return false; end;
    _i := _i + 1;
    return true;
  end MoveNext;
  public property Current: int => _i;
end En;

public class LBase
  public constructor() end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    return new En(4);
  end GetEnumerator;
end LBase;

public class LDer: LBase
  public constructor() base(); end constructor;
  public override method GetEnumerator(): owned IEnumerator<int>
    return new En(9);
  end GetEnumerator;
end LDer;
