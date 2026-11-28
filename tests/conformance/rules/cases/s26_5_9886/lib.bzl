module L4;
import System;
import System.Collections;

interface IMine: IEnumerable<int>
end IMine;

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

public class Big
  public A: int := 1;
end Big;

class Src: IMine
  private owned _p: Big := new Big();
  private _n: int;
  public constructor(n: int) _n := n; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return new En(_n);
  end GetEnumerator;
end Src;

class Sub: Src
  private _s: string := "sub";
  public constructor(n: int) base(n); end constructor;
end Sub;

public class Api
  private static method Get(i: int): owned IMine
    if i mod 2 = 0 then return new Src(i mod 7); end;
    return new Sub(i mod 5);
  end Get;

  public static method Run(): int
    var i := 0;
    var t := 0;
    while i < 200 do
      using var s := Get(i);
      t := t + s.Count() + s.Sum() + s.Where(lambda(x: int): bool => x > 1).Count();
      i := i + 1;
    end;
    return t;
  end Run;
end Api;
