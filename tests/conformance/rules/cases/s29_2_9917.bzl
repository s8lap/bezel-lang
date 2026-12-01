//! case: s29_2_9917
//! doc: spec
//! section: 29.2
//! title: a for over a source returning a generic or a non-generic enumerator class drives the class it gets
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is
//! cites: 29.2, 14.1, 14.2
//! expect: run
//! output: 10
//!   410
//! issue: 9995
//! notes: Harvested from the #9995 review (rev-m27, probe p5_mixed; written fresh from 29.2). The source
//!   MixI returns the generic class EnA<int> (two items of 5) when k = 0 and the non-generic Plain
//!   (four items 101..104) otherwise; the loop drives whichever object was returned.
module Conf;
// trace: MixI(0): EnA<int>(5): two items of 5, sum 10. MixI(1): Plain: _n = 1..4 yields 101, 102, 103, 104,
// trace: sum 410

public class EnA<T>: IEnumerator<T>
  private _i: int := 0;
  private _v: T;
  public constructor(v: T)
    _v := v;
  end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 2;
  end MoveNext;
  public property Current: T => _v;
end EnA;

public class EnB<T>: IEnumerator<T>
  private _pad: long := 0L;
  private _v: T;
  private _j: int := 0;
  public constructor(v: T)
    _v := v;
  end constructor;
  public method MoveNext(): bool
    _j := _j + 1;
    return _j <= 3;
  end MoveNext;
  public property Current: T => _v;
end EnB;

public class Plain: IEnumerator<int>
  private _n: int := 0;
  private _pad: long := 0L;
  public method MoveNext(): bool
    _n := _n + 1;
    return _n <= 4;
  end MoveNext;
  public property Current: int => 100 + _n;
end Plain;

public class MixI: IEnumerable<int>
  private _k: int;
  public constructor(k: int)
    _k := k;
  end constructor;
  public method GetEnumerator(): owned IEnumerator<int>
    if _k = 0 then return new EnA<int>(5); end if;
    return new Plain();
  end GetEnumerator;
end MixI;

public class Program
  public static method Main()
    for var k in 0 ..< 2 do
      using var q := new MixI(k);
      var t := 0;
      for var x in q do
        t := t + x;
      end for;
      Console.WriteLine(t.ToString());
    end for;
  end Main;
end Program;
