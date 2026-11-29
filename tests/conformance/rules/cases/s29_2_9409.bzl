//! case: s29_2_9409
//! doc: spec
//! section: 29.2
//! title: the delegating source with a generic enumerator class also in scope: for-in reads each one's own
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is:
//! cites: 29.2, 28.2
//! expect: run
//! output: 6
//!   30
//!   6
//!   30
//! notes: Harvested from the #9858 review (r43-rev-c278-9858). EnA yields 1+2+3=6 and EnB yields
//!   10+20=30 through its own MoveNext/Current; Decoy is a third enumerator class in scope that
//!   yields nothing. GetEnumerator returns either class depending on a field, via delegation to
//!   an inner source's GetEnumerator, with an unused generic enumerator class GEn<T> declared as
//!   well. The for-in reads the returned object's own MoveNext and Current, so the sums are 6 and
//!   30. Base: heap-buffer-overflow or a wrong sum on the base; green on staging (fix #9858).
module Conf;
public class Decoy: IEnumerator<int>
  public constructor() end constructor;
  public method MoveNext(): bool return false; end MoveNext;
  public property Current: int => 999;
end Decoy;
public class EnA: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnA;
public class EnB: IEnumerator<int>
  private _i: int := 0;
  private _pad: string := "padpadpadpadpadpadpadpadpad";
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i * 10;
end EnB;
public class GEn<T>: IEnumerator<T>
  private _v: T;
  private _d: bool := false;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    if _d then return false; end;
    _d := true;
    return true;
  end MoveNext;
  public property Current: T => _v;
end GEn;
public class Inner: IEnumerable<int>
  private _b: bool;
  public constructor(b: bool) _b := b; end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    if _b then return new EnB(); end;
    return new EnA();
  end GetEnumerator;
end Inner;
public class Src: IEnumerable<int>
  private owned _s: Inner;
  public constructor(b: bool) _s := new Inner(b); end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    return _s.GetEnumerator();
  end GetEnumerator;
end Src;
public class Program
  public static method Main()
    using var a: IEnumerable<int> := new Src(false);
    using var b: IEnumerable<int> := new Src(true);
    var n := 0;
    for var x in a do n := n + x; end for;
    Console.WriteLine(n);
    n := 0;
    for var x in b do n := n + x; end for;
    Console.WriteLine(n);
    n := 0;
    for var x in new Src(false) do n := n + x; end for;
    Console.WriteLine(n);
    n := 0;
    for var x in new Src(true) do n := n + x; end for;
    Console.WriteLine(n);
  end Main;
end Program;
