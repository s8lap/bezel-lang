//! case: s29_2_9940
//! doc: spec
//! section: 29.2
//! title: a source may return a generic enumerator obtained from a helper method
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is:
//! cites: 29.2, 12.1
//! expect: run
//! output: 6
//!   6
//!   6
//! issue: 10897
//! notes: Harvested from the rv-10009 review (probe n1).
module Conf;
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
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: int => _i * 10;
end EnB;
public class EnT<T>: IEnumerator<int>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T) _v := v; end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end EnT;
public class Mk
  public static method M(): owned IEnumerator<int>
    return new EnT<int>(4);
  end M;
end Mk;
public class NSrc: IEnumerable<int>
  public constructor() end constructor;
  public virtual method GetEnumerator(): owned IEnumerator<int>
    return Mk.M();
  end GetEnumerator;
end NSrc;
public class Program
  public static method F(s: IEnumerable<int>): int
    var n := 0;
    for var x in s do n := n + x; end for;
    return n;
  end F;
  public static method Main()
    var a := new NSrc();
    var n_a := 0;
    for var x in a do n_a := n_a + x; end for;
    Console.WriteLine(n_a);
    Console.WriteLine(a.Sum());
    Console.WriteLine(F(a));
  end Main;
end Program;
