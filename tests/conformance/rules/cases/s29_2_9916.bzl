//! case: s29_2_9916
//! doc: spec
//! section: 29.2
//! title: a for over a generic source whose GetEnumerator returns either of two enumerator classes
//! rule: When `source` is typed as `IEnumerable<T>` (or implements `IEnumerable<T>` through
//!   inheritance), the desugaring is
//! cites: 29.2, 14.1, 14.2
//! expect: run
//! output: 18
//!   27
//!   18
//!   27
//! issue: 9995
//! notes: Harvested from the #9995 review (rev-m27, probes p2_three_classes and p5_mixed; written fresh
//!   from 29.2). `Mix<T>.GetEnumerator` returns the class EnA<T> (two items) when k = 0 and EnB<T>
//!   (three items, a different layout with a long pad) otherwise. The desugaring drives the object
//!   GetEnumerator returned through its MoveNext and Current, whichever class that is, so the loop sums
//!   two items or three items of the same value.
module Conf;
// trace: Mix<long>(9, 0): EnA yields 9 while _i <= 2: two items, 18. Mix<long>(9, 1): EnB yields 9 while
// trace: _j <= 3: three items, 27. The loop over k = 0, 1 runs twice over an int source: Mix<int>(9, k): 18, 27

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

public class Mix<T>: IEnumerable<T>
  private _v: T;
  private _k: int;
  public constructor(v: T, k: int)
    _v := v;
    _k := k;
  end constructor;
  public method GetEnumerator(): owned IEnumerator<T>
    if _k = 0 then return new EnA<T>(_v); end if;
    return new EnB<T>(_v);
  end GetEnumerator;
end Mix;

public class Program
  public static method Main()
    for var k in 0 ..< 2 do
      using var m := new Mix<long>(9L, k);
      var s := 0L;
      for var x in m do
        s := s + x;
      end for;
      Console.WriteLine(s.ToString());
    end for;
    for var k in 0 ..< 2 do
      using var m := new Mix<int>(9, k);
      var s := 0;
      for var x in m do
        s := s + x;
      end for;
      Console.WriteLine(s.ToString());
    end for;
  end Main;
end Program;
